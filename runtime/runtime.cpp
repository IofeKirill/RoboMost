#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif
#include "ev3.h"
#include "platform.h"
#include "color_math.h"
#include "device_config.h"
#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <limits>
#include <memory>
#include <map>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
#ifndef EV3STUDIO_BRICK
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#ifdef SendMessage
#undef SendMessage
#endif
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#endif

namespace ev3studio {
namespace detail {
struct Cancelled : std::exception {
    const char *what() const noexcept override {
        return "Task stopped";
    }
};

struct TaskState {
    std::atomic<bool> stop{false}, done{false};
    bool named = false, failureObserved = false;
    ev3studio::platform::Thread worker;
    std::exception_ptr failure;
    ev3studio::platform::Mutex mutex;
    ev3studio::platform::ConditionVariable changed;

    ~TaskState() {
        if (worker.joinable())
            worker.detach();
    }
};

static std::atomic<bool> stopping{false};
static thread_local TaskState *currentTask = nullptr;
static thread_local bool suppressTaskFailures = false;
static ev3studio::platform::Mutex tasksMutex;
static std::vector<TaskState *> tasks;
static std::atomic<bool> namedFailurePending{false};
// Protected by tasksMutex: shutdown cannot miss a newly published worker.
static bool tasksClosing = false;

void CheckCancelled() {
    if (stopping.load() || (currentTask && currentTask->stop.load()))
        throw Cancelled{};
    // Deliver background failures on the main thread at its next API/loop checkpoint.
    // Legacy Task failures retain their existing explicit WaitTask contract.
    if (!currentTask && !suppressTaskFailures && namedFailurePending.load())
        RethrowTaskFailures();
}

void RethrowTaskFailures() {
    std::exception_ptr failure;
    {
        std::lock_guard<ev3studio::platform::Mutex> registryLock(tasksMutex);
        namedFailurePending.store(false);
        for (const auto state : tasks) {
            if (!state->named)
                continue;
            std::lock_guard<ev3studio::platform::Mutex> stateLock(state->mutex);
            if (state->failure && !state->failureObserved) {
                if (!failure) {
                    failure = state->failure;
                    state->failureObserved = true;
                } else {
                    namedFailurePending.store(true);
                }
            }
        }
    }
    if (failure)
        std::rethrow_exception(failure);
}

std::string Number(double value) {
    if (!std::isfinite(value))
        throw std::invalid_argument("A finite number is required");
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(15) << value;
    return stream.str();
}
#ifndef EV3STUDIO_BRICK
static std::string Encode(const std::string &value) {
    const char *hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
            c == '_' || c == '.' || c == '~')
            out += char(c);
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

static int Hex(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

static std::string Decode(const std::string &value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size() && Hex(value[i + 1]) >= 0 && Hex(value[i + 2]) >= 0) {
            out += char(Hex(value[i + 1]) * 16 + Hex(value[i + 2]));
            i += 2;
        } else
            out += value[i];
    }
    return out;
}
#ifdef _WIN32
using Socket = SOCKET;
static constexpr Socket InvalidSocket = INVALID_SOCKET;

static void CloseSocket(Socket value) {
    closesocket(value);
}
#else
using Socket = int;
static constexpr Socket InvalidSocket = -1;

static void CloseSocket(Socket value) {
    close(value);
}
#endif
class Connection {
  public:
    // A thread polling Time() must not take the socket back before a
    // pending motor command or another task's field_clock request.
    class Turn;
    std::mutex gate;
    std::condition_variable changed;
    std::vector<const Turn*> line;
    class Turn {
        Connection &owner;
      public:
        explicit Turn(Connection &c): owner(c) {
            std::unique_lock<std::mutex> lock(c.gate);
            c.line.push_back(this);
            try {
                while (c.line.front()!=this) {
                    CheckCancelled();
                    c.changed.wait_for(lock,std::chrono::milliseconds(5));
                }
            } catch (...) {
                c.line.erase(std::find(c.line.begin(),c.line.end(),this));
                c.changed.notify_all();
                throw;
            }
        }
        Turn(const Turn&)=delete;
        Turn& operator=(const Turn&)=delete;
        ~Turn() {
            std::lock_guard<std::mutex> lock(owner.gate);
            owner.line.erase(owner.line.begin());
            if (!owner.line.empty()) owner.changed.notify_all();
        }
    };
    Socket socket = InvalidSocket;
    std::string buffer;

    ~Connection() {
        if (socket != InvalidSocket)
            CloseSocket(socket);
    }

    void Reset() noexcept {
        if (socket != InvalidSocket)
            CloseSocket(socket);
        socket = InvalidSocket;
        buffer.clear();
    }

    void WaitReady(bool writing, std::chrono::steady_clock::time_point deadline) {
        for (;;) {
            CheckCancelled();
            if (std::chrono::steady_clock::now() >= deadline)
                throw std::runtime_error("Simulator did not respond; program stopped");
            fd_set ready;
            FD_ZERO(&ready);
            FD_SET(socket, &ready);
            timeval interval{0, 20000};
            const int result = select(
#ifdef _WIN32
                0,
#else
                socket + 1,
#endif
                writing ? nullptr : &ready, writing ? &ready : nullptr, nullptr, &interval);
            if (result > 0)
                return;
            if (result < 0) {
#ifdef _WIN32
                if (WSAGetLastError() == WSAEINTR)
#else
                if (errno == EINTR)
#endif
                    continue;
                throw std::runtime_error("Connection to simulator lost");
            }
        }
    }

    void Write(const std::string &line) {
        std::size_t offset = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (offset < line.size()) {
            WaitReady(true, deadline);
            const auto chunk = std::min<std::size_t>(2048, line.size() - offset);
#ifdef _WIN32
            const int size = send(socket, line.data() + offset, int(chunk), 0);
#else
            const int size = int(send(socket, line.data() + offset, chunk, MSG_NOSIGNAL));
#endif
            if (size <= 0)
                throw std::runtime_error("Connection to simulator lost");
            offset += std::size_t(size);
        }
    }

    std::string Read() {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        for (;;) {
            const auto end = buffer.find('\n');
            if (end != std::string::npos) {
                std::string line = buffer.substr(0, end);
                buffer.erase(0, end + 1);
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                return line;
            }
            WaitReady(false, deadline);
            char bytes[2048];
            const int count = int(recv(socket, bytes, sizeof(bytes), 0));
            if (count <= 0)
                throw std::runtime_error("Simulator did not respond; program stopped");
            buffer.append(bytes, std::size_t(count));
            if (buffer.size() > 1048576)
                throw std::runtime_error("Simulator response is too large");
        }
    }

    void Connect() {
        if (socket != InvalidSocket)
            return;
#ifdef _WIN32
        static const bool initialized = [] {
            WSADATA data{};
            return WSAStartup(MAKEWORD(2, 2), &data) == 0;
        }();
        if (!initialized)
            throw std::runtime_error("Cannot initialize Windows sockets");
#endif
        const char *portString = std::getenv("EV3STUDIO_PORT");
        const char *token = std::getenv("EV3STUDIO_TOKEN");
        const char *robot = std::getenv("EV3STUDIO_ROBOT");
        if (!portString || !token)
            throw std::runtime_error("Start this program using EV3 Studio's simulator");
        int port = std::stoi(portString);
        if (port < 1 || port > 65535)
            throw std::runtime_error("Invalid simulator port");
        sockaddr_in target{};
        target.sin_family = AF_INET;
        target.sin_port = htons(static_cast<unsigned short>(port));
        // Simulator transport is intentionally restricted to the local computer.
        target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (socket == InvalidSocket)
            throw std::runtime_error("Cannot create simulator connection");
#ifdef _WIN32
        DWORD timeout = 10000;
        setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char *>(&timeout),
                   sizeof(timeout));
#else
        timeval timeout{10, 0};
        setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
        if (::connect(socket, reinterpret_cast<sockaddr *>(&target), sizeof(target)) != 0) {
            CloseSocket(socket);
            socket = InvalidSocket;
            throw std::runtime_error("Cannot connect to EV3 Studio simulator");
        }
        Write(std::string("HELLO\t") + token + "\t" + (robot ? robot : "0") + "\n");
        if (Read() != "OK")
            throw std::runtime_error("Simulator rejected connection");
    }
};

static Connection &Transport() {
    static Connection connection;
    return connection;
}

static std::string Exchange(const std::string &operation, const std::initializer_list<std::string> &args) {
    CheckCancelled();
    auto &connection = Transport();
    Connection::Turn turn(connection);
    CheckCancelled();
    try {
        connection.Connect();
        std::string line = operation;
        for (const auto &argument : args) {
            line += '\t';
            line += Encode(argument);
        }
        connection.Write(line + '\n');
        const auto answer = connection.Read();
        if (answer == "OK")
            return {};
        if (answer.compare(0, 3, "OK\t") == 0)
            return Decode(answer.substr(3));
        if (answer.compare(0, 4, "ERR\t") == 0)
            throw std::runtime_error(Decode(answer.substr(4)));
        throw std::runtime_error("Invalid simulator response");
    } catch (...) {
        // A cancelled read may leave a reply in flight. Reconnect next time so
        // another task cannot mistake that reply for its own operation.
        connection.Reset();
        throw;
    }
}

// An EV3 task may call Wait(1) thousands of times. Time is owned by the
// simulator. Between samples, pace short consecutive waits locally, using
// one cumulative deadline. A device access is always a synchronization point.
struct FieldWait {
    using Clock = std::chrono::steady_clock;
    using Millis = std::chrono::duration<double, std::milli>;
    Clock::time_point sampled{}, returned{};
    double model = 0., rate = 1., target = 0.;
    bool active = false;

    void sample() {
        const auto text = Exchange("field_clock", {});
        sampled = Clock::now();
        std::istringstream input(text);
        input.imbue(std::locale::classic());
        char separator;
        if (!(input >> model >> separator >> rate) || separator != ',' ||
            !std::isfinite(model) || !std::isfinite(rate) || rate <= 0.)
            throw std::runtime_error("Invalid field clock");
    }

    void pace(bool confirm) {
        while (target > model + 1e-6) {
            CheckCancelled();
            const double remaining = (target - model) / rate;
            const double elapsed = Millis(Clock::now() - sampled).count();
            if (elapsed < remaining && elapsed < 16.) {
                // Release the socket between samples so other tasks keep running.
                std::this_thread::sleep_for(Millis(std::min({remaining - elapsed, 16. - elapsed, 5.})));
                continue;
            }
            if (!confirm && elapsed < 16. && remaining <= 16.) break;
            sample();
        }
    }

    void wait(int ms) {
        if (!ms) {
            // Generated loop guard. Keep a heartbeat even for an empty
            // loop so closing the simulator still terminates the child.
            const auto now = Clock::now();
            if (now - sampled >= std::chrono::milliseconds(100))
                sample();
            // The visual editors insert a zero-wait guard on every lap.
            // A positive wait has just yielded. Do not lose a second CPU
            // timeslice; a loop with only guards must still yield.
            if (!active || now - returned >= std::chrono::milliseconds(1))
                std::this_thread::yield();
            return;
        }
        if (!active || Clock::now() - returned > std::chrono::milliseconds(2)) {
            if (active) pace(true);
            sample();
            target = model;
            active = true;
        }
        // Do not turn a long OS suspension into an unbounded burst of tasks.
        target = std::max(target, model - 100.) + ms;
        pace(ms >= 16);
        returned = Clock::now();
    }
};

// On a single 3D task the field can own the wait. Coalesce only adjacent
// delays. A request, a task launch or shutdown must first drain the delay.
// The 2D and legacy concurrent protocols continue to sample field_clock.
static bool stepRequested() {
    static const bool enabled = [] {
        const auto *v = std::getenv("EV3STUDIO_STEP_CLOCK");
        return v && std::string(v) == "1";
    }();
    return enabled;
}
static std::atomic<bool> parallelClock{false};
// NXC's launcher parks the calling thread and runs main in its first
// worker. Only starting a further task introduces concurrent user code.
static thread_local bool nxtMainPending = false;
static thread_local int bufferedMs = 0;
static void drainSteps() {
    if (!bufferedMs) return;
    const int duration = bufferedMs;
    bufferedMs = 0;
    Exchange("field_step", {std::to_string(duration)});
}
static void stepWait(int ms) {
    if (!ms) {
        static thread_local auto heartbeat = FieldWait::Clock::now();
        if (FieldWait::Clock::now() - heartbeat >= std::chrono::milliseconds(100)) {
            drainSteps();
            Exchange("field_step", {"0"});
            heartbeat = FieldWait::Clock::now();
        }
        if (!bufferedMs) std::this_thread::yield();
        return;
    }
    while (ms > 0) {
        CheckCancelled();
        const int portion = std::min(ms, 64 - bufferedMs);
        bufferedMs += portion;
        ms -= portion;
        if (bufferedMs >= 16) drainSteps();
    }
}
// A group may advance the field only while every running task is
// asleep or joining another one. One earliest deadline, one physics step.
// Do not serialize overlapping waits or include RPC latency in their sum.
struct SharedDeadlines {
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<int*> sleepers;
    std::vector<TaskState*> joins;
    std::atomic<bool> enabled{false};
    bool nxtLauncher = false;
    int pending = 0;
    unsigned revision = 0;
    void progress() {
        ++revision;
        changed.notify_all();
    }

    bool ready() {
        std::size_t active = nxtLauncher ? 0 : 1;
        std::lock_guard<ev3studio::platform::Mutex> guard(tasksMutex);
        for (auto *task : tasks) if (!task->done.load()) ++active;
        for (auto *task : joins) if (!task->done.load() && active) --active;
        return active == sleepers.size() &&
            std::all_of(sleepers.begin(),sleepers.end(),[](int *left){return *left>0;});
    }
    void flushLocked() {
        if (!pending) return;
        const int duration = pending;
        pending = 0;
        Exchange("field_step", {std::to_string(duration)});
    }
    void barrier() {
        if (!enabled.load() || parallelClock.load()) return;
        std::lock_guard<std::mutex> guard(mutex);
        flushLocked();
    }
    // A runnable task may wait by reading Time() in a loop. The field
    // returns both its clock and the exact part of the sleepers' interval
    // already simulated by this read. Never bill that part twice.
    std::string poll() {
        std::lock_guard<std::mutex> guard(mutex);
        if (parallelClock.load() || sleepers.empty()) return {};
        int limit=8;
        for (auto *left : sleepers) limit=std::min(limit,*left);
        if (!limit) return {};
        flushLocked();
        const auto text=Exchange("field_poll",{std::to_string(limit)});
        const auto split=text.find(',');
        if (split==std::string::npos) throw std::runtime_error("Invalid field poll");
        const int dt=std::stoi(text.substr(0,split));
        if (dt<0 || dt>limit) throw std::runtime_error("Invalid field interval");
        for (auto *left : sleepers) *left-=dt;
        progress();
        return text.substr(split+1);
    }
    void wait(int &left) {
        std::unique_lock<std::mutex> guard(mutex);
        sleepers.push_back(&left);
        auto leave = [&]{
            sleepers.erase(std::find(sleepers.begin(),sleepers.end(),&left));
            progress();
        };
        try {
            while (left && !parallelClock.load()) {
                CheckCancelled();
                const auto before=revision;
                if (ready()) {
                    int part = 64-pending;
                    for (auto *ms : sleepers) part=std::min(part,*ms);
                    for (auto *ms : sleepers) *ms-=part;
                    pending+=part;
                    if (pending>=16) flushLocked();
                    progress();
                // Do not mistake a descheduled or newly started worker
                // for a blocked user task. Allow one heartbeat before
                // handing the whole group back to the real-time clock.
                } else if (!changed.wait_for(guard,std::chrono::milliseconds(100),[&]{
                           return revision!=before || !left || parallelClock.load() || ready();
                       })) {
                    // A running task can be polling, computing or blocked in
                    // user code. Resume the ordinary clock without replaying
                    // the interval the group has already completed.
                    flushLocked();
                    Exchange("field_free", {});
                    parallelClock.store(true);
                    progress();
                }
            }
        } catch (...) { leave(); throw; }
        leave();
    }
};
static SharedDeadlines sharedDeadlines;

struct JoiningTask {
    TaskState *target;
    explicit JoiningTask(TaskState *task): target(nullptr) {
        if (!sharedDeadlines.enabled.load() || parallelClock.load() || task->done.load()) return;
        std::lock_guard<std::mutex> lock(sharedDeadlines.mutex);
        sharedDeadlines.joins.push_back(task);
        target=task;
        sharedDeadlines.progress();
    }
    ~JoiningTask() {
        if (!target) return;
        std::lock_guard<std::mutex> lock(sharedDeadlines.mutex);
        auto &joins=sharedDeadlines.joins;
        joins.erase(std::find(joins.begin(),joins.end(),target));
        sharedDeadlines.progress();
    }
};
static void enableParallelClock() {
    if (!stepRequested() || parallelClock.load()) return;
    drainSteps();
    if (nxtMainPending) {
        nxtMainPending = false;
        sharedDeadlines.nxtLauncher = true;
        return;
    }
    sharedDeadlines.barrier();
    sharedDeadlines.enabled.store(true);
}
static thread_local FieldWait fieldWait;
static bool usesFieldClock() {
    static const bool enabled = [] {
        const char *v = std::getenv("EV3STUDIO_FIELD_CLOCK");
        return v && std::string(v) == "1";
    }();
    return enabled;
}

std::string Request(const std::string &operation, const std::initializer_list<std::string> &args) {
    drainSteps();
    if (sharedDeadlines.enabled.load() && !parallelClock.load() &&
            (operation=="time" || operation=="vex_time") && !args.size()) {
        auto sample=sharedDeadlines.poll();
        if (!sample.empty()) return sample;
    }
    sharedDeadlines.barrier();
    if (stepRequested() && operation == "nxt_power" && !currentTask)
        nxtMainPending = args.size() == 1 && *args.begin() == "on";
    if (!fieldWait.active) return Exchange(operation,args);
    // Keep an absolute deadline through adjacent, synchronous motor commands.
    // Always finish the preceding wait before touching a device. A blocking
    // request, a clock read or unrelated code starts a new timing interval.
    using Timer = FieldWait::Clock;
    const bool chain = Timer::now()-fieldWait.returned <= std::chrono::milliseconds(2)
        && (operation=="motor_speed_percent" || operation=="motor_speed_pair"
            || operation=="motor_speed" || operation=="motor_stop" || operation=="motor");
    fieldWait.active = false;
    const bool resampled = fieldWait.target > fieldWait.model + 1e-6;
    fieldWait.pace(true);
    if (resampled && operation=="time" && args.size()==0)
        return Number(fieldWait.model);
    const auto sent = Timer::now();
    auto result = Exchange(operation,args);
    const auto done = Timer::now();
    if (chain && done-sent <= std::chrono::milliseconds(4)
            && done-fieldWait.sampled <= std::chrono::milliseconds(8)) {
        fieldWait.active = true;
        fieldWait.returned = done;
    }
    return result;
}
#endif
void Shutdown() noexcept {
    std::vector<TaskState *> copy;
    {
        std::lock_guard<ev3studio::platform::Mutex> lock(tasksMutex);
        tasksClosing = true;
        copy = tasks;
    }
    for (const auto &task : copy)
        task->stop.store(true);
    suppressTaskFailures = true;
    try {
        StopAllMotors();
    } catch (...) {
    }
    stopping.store(true);
    for (const auto &task : copy) {
        // Student loops and runtime waits are cancellation checkpoints. Join every
        // worker before its captured objects and the runtime can be destroyed.
        // Arbitrary blocking third-party C++ must supply its own cancellation.
        while (!task->done.load())
            ev3studio::platform::SleepMs(1);
        std::unique_lock<ev3studio::platform::Mutex> lock(task->mutex);
        if (task->worker.joinable())
            task->worker.join();
    }
    suppressTaskFailures = false;
}
} // namespace detail
} // namespace ev3studio

namespace {
std::string Port(MotorPort port) {
    const int count = ev3studio::detail::MotorPortCount();
    if (int(port) < 0 || int(port) >= count)
        throw std::invalid_argument("Motor port must be A.." + std::string(1, char('A' + count - 1)));
    return std::string(1, char('A' + int(port)));
}

std::string Port(SensorPort port) {
    const int count = ev3studio::detail::SensorPortCount();
    if (int(port) < 1 || int(port) > count)
        throw std::invalid_argument("Sensor port must be S1..S" + std::to_string(count));
    return std::to_string(int(port));
}

double ReadNumberOp(const std::string &op, const std::initializer_list<std::string> &args) {
    const std::string result = ev3studio::detail::Request(op, args);
    try {
        return std::stod(result);
    } catch (...) {
        throw std::runtime_error("Non-numeric response for " + op + ": " + result);
    }
}

using ev3studio::detail::Number;
using ev3studio::detail::Request;

std::istringstream SensorValues(const std::string &op, SensorPort port, int channel = 0) {
    std::string value =
        channel ? Request(op, {Port(port), std::to_string(channel)}) : Request(op, {Port(port)});
    std::replace(value.begin(), value.end(), ',', ' ');
    return std::istringstream(value);
}

struct ColorCalibration {
    bool initialized = false;
    RGB black;
    RGB white{1020, 1020, 1020, 0};
};

ColorCalibration colorCalibration[ev3studio::detail::SensorPortCapacity];
ev3studio::platform::Mutex calibrationMutex;

void ValidateChannel(int channel) {
    if (channel < 1 || channel > 4)
        throw std::invalid_argument("IR channel must be 1..4");
}

void ValidateMotorPorts(std::initializer_list<MotorPort> ports) {
    if (ports.size() == 0 || ports.size() > 4)
        throw std::invalid_argument("Choose one to four EV3 motor ports A..D");
    unsigned int mask = 0;
    for (const auto port : ports) {
        if (port < A || port > D)
            throw std::invalid_argument("The motor list accepts EV3 ports A..D");
        const auto bit = 1u << static_cast<unsigned int>(port);
        if (mask & bit)
            throw std::invalid_argument("Choose distinct EV3 motor ports");
        mask |= bit;
        Port(port);
    }
}
} // namespace

void SetMotorPower(MotorPort port, double percent) {
    Motor(port, percent);
}

void SetMotorPower(MotorPort first, MotorPort second, double percent) {
    SetMotorPower({first, second}, percent);
}

void SetMotorPower(std::initializer_list<MotorPort> ports, double percent) {
    ValidateMotorPorts(ports);
    for (const auto port : ports)
        SetMotorPower(port, percent);
}

void SetMotorSpeed(MotorPort port, double percent) {
    Request("motor_speed_percent", {Port(port), Number(percent)});
}

void SetMotorSpeed(MotorPort first, MotorPort second, double percent) {
    SetMotorSpeed({first, second}, percent);
}

void SetMotorSpeed(std::initializer_list<MotorPort> ports, double percent) {
    ValidateMotorPorts(ports);
    for (const auto port : ports)
        SetMotorSpeed(port, percent);
}

void SetMotorSpeedPair(MotorPort first, double firstPercent, MotorPort second, double secondPercent) {
    ValidateMotorPorts({first, second});
    const auto firstValue = Number(firstPercent);
    const auto secondValue = Number(secondPercent);
#ifdef EV3STUDIO_BRICK
    Request("motor_speed_percent", {Port(first), firstValue});
    Request("motor_speed_percent", {Port(second), secondValue});
#else
    Request("motor_speed_pair", {Port(first), firstValue, Port(second), secondValue});
#endif
}

void SetMotorDegrees(MotorPort port, double speed, double degrees, bool brake, bool wait) {
    MotorDegrees(port, speed, degrees, brake, wait);
}

void SetMotorDegrees(MotorPort first, MotorPort second, double speed, double degrees, bool brake, bool wait) {
    SetMotorDegrees({first, second}, speed, degrees, brake, wait);
}

void SetMotorDegrees(std::initializer_list<MotorPort> ports, double speed, double degrees, bool brake, bool wait) {
    ValidateMotorPorts(ports);
    for (const auto port : ports)
        SetMotorDegrees(port, speed, degrees, brake, false);
    if (wait)
        while (std::any_of(ports.begin(), ports.end(), IsMotorBusy))
            Wait(1);
}

void SetMotorTime(MotorPort port, double speed, int ms, bool brake) {
    if (ms < 0)
        throw std::invalid_argument("Motor duration cannot be negative");
    if (ms == 0) {
        StopMotor(port, brake);
        return;
    }
    SetMotorSpeed(port, speed);
    Wait(ms);
    StopMotor(port, brake);
}

void SetMotorTime(MotorPort first, MotorPort second, double speed, int ms, bool brake) {
    SetMotorTime({first, second}, speed, ms, brake);
}

void SetMotorTime(std::initializer_list<MotorPort> ports, double speed, int ms, bool brake) {
    if (ms < 0)
        throw std::invalid_argument("Motor duration cannot be negative");
    if (ms > 0) {
        SetMotorSpeed(ports, speed);
        Wait(ms);
    }
    StopMotor(ports, brake);
}

bool IsMotorBusy(MotorPort port) {
    return MotorBusy(port);
}

double GetMotorEncoder(MotorPort port) {
    return Encoder(port);
}

void ResetMotorEncoder(MotorPort port) {
    ResetEncoder(port);
}

double GetMotorSpeed(MotorPort port) {
    return ReadNumberOp("motor_actual_speed", {Port(port)});
}

double GetMotorPower(MotorPort port) {
    return ReadNumberOp("motor_power", {Port(port)});
}

int GetColorReflected(SensorPort port) {
    return ReadColorLight(port);
}

int GetColorAmbient(SensorPort port) {
    return ReadAmbientLight(port);
}

int GetColor(SensorPort port) {
    return ReadColor(port);
}

RawReflection GetColorReflectionRaw(SensorPort port) {
    auto in = SensorValues("color_reflection_raw", port);
    RawReflection result;
    if (!(in >> result.light >> result.background))
        throw std::runtime_error("Invalid raw reflection response");
    return result;
}

RGB GetColorRGBRaw(SensorPort port) {
    auto in = SensorValues("color_rgb_raw", port);
    RGB result;
    if (!(in >> result.red >> result.green >> result.blue >> result.background))
        throw std::runtime_error("Invalid raw RGB response");
    return result;
}

void SetColorCalibration(SensorPort port, const RGB &black, const RGB &white) {
    Port(port);
    if (white.red <= black.red || white.green <= black.green || white.blue <= black.blue)
        throw std::invalid_argument("White calibration must exceed black on every RGB channel");
    std::lock_guard<ev3studio::platform::Mutex> lock(calibrationMutex);
    colorCalibration[int(port) - 1] = {true, black, white};
}

void ResetColorCalibration(SensorPort port) {
    SetColorCalibration(port, {}, {1020, 1020, 1020, 0});
}

HSV GetColorHSV(SensorPort port) {
    const auto rgb = GetColorRGBRaw(port);
    std::lock_guard<ev3studio::platform::Mutex> lock(calibrationMutex);
    auto &c = colorCalibration[int(port) - 1];
    if (!c.initialized) {
        const std::string prefix = "sensor." + std::to_string(int(port)) + ".";
        auto parse = [](std::string text, RGB fallback) {
            if (text.empty())
                return fallback;
            std::replace(text.begin(), text.end(), ',', ' ');
            std::istringstream in(text);
            RGB value;
            if (!(in >> value.red >> value.green >> value.blue))
                return fallback;
            return value;
        };
        c.black = parse(ev3studio::detail::DeviceSetting(prefix + "black"), {});
        c.white = parse(ev3studio::detail::DeviceSetting(prefix + "white"), {1020, 1020, 1020, 0});
        if (c.white.red <= c.black.red || c.white.green <= c.black.green || c.white.blue <= c.black.blue)
            throw std::invalid_argument("Invalid project color calibration");
        c.initialized = true;
    }
    const auto hsv = ev3studio::ColorHSV(double(rgb.red - c.black.red) / (c.white.red - c.black.red),
                                         double(rgb.green - c.black.green) / (c.white.green - c.black.green),
                                         double(rgb.blue - c.black.blue) / (c.white.blue - c.black.blue));
    return {hsv[0], hsv[1], hsv[2]};
}

double GetColorHue(SensorPort port) {
    return GetColorHSV(port).hue;
}

double GetColorSaturation(SensorPort port) {
    return GetColorHSV(port).saturation;
}

double GetColorValue(SensorPort port) {
    return GetColorHSV(port).value;
}

void SetColorSensorMode(SensorPort port, ColorSensorMode mode) {
    if (int(mode) < 0 || int(mode) > 4)
        throw std::invalid_argument("Color sensor mode must be 0..4");
    Request("color_mode_set", {Port(port), std::to_string(int(mode))});
}

ColorSensorMode GetColorSensorMode(SensorPort port) {
    return static_cast<ColorSensorMode>(int(ReadNumberOp("color_mode", {Port(port)})));
}

double GetUltrasonicDistance(SensorPort port) {
    return ReadUltrasonic(port);
}

double GetUltrasonicDistanceInches(SensorPort port) {
    return ReadNumberOp("ultrasonic_inches", {Port(port)});
}

double GetUltrasonicSingleDistance(SensorPort port) {
    return ReadNumberOp("ultrasonic_single", {Port(port)});
}

double GetUltrasonicSingleDistanceInches(SensorPort port) {
    return ReadNumberOp("ultrasonic_single_inches", {Port(port)});
}

bool GetUltrasonicListen(SensorPort port) {
    return ReadNumberOp("ultrasonic_listen", {Port(port)}) != 0;
}

bool GetTouch(SensorPort port) {
    return ReadTouch(port);
}

double GetGyroAngle(SensorPort port) {
    return ReadGyro(port);
}

double GetGyroRate(SensorPort port) {
    return ReadGyroRate(port);
}

GyroReading GetGyroAngleAndRate(SensorPort port) {
    auto in = SensorValues("gyro_combined", port);
    GyroReading result;
    if (!(in >> result.angle >> result.rate))
        throw std::runtime_error("Invalid combined gyro response");
    return result;
}

int GetIRProximity(SensorPort port) {
    return ReadIR(port);
}

IRBeacon GetIRBeacon(SensorPort port, int channel) {
    ValidateChannel(channel);
    auto in = SensorValues("ir_beacon", port, channel);
    IRBeacon result;
    if (!(in >> result.heading >> result.distance))
        throw std::runtime_error("Invalid IR beacon response");
    result.detected = result.distance >= 0 && result.distance < 128;
    return result;
}

int GetIRRemote(SensorPort port, int channel) {
    ValidateChannel(channel);
    return int(ReadNumberOp("ir_remote", {Port(port), std::to_string(channel)}));
}

void Motor(MotorPort port, double power) {
    Request("motor", {Port(port), Number(power)});
}

void MotorSpeed(MotorPort port, double speed) {
    Request("motor_speed", {Port(port), Number(speed)});
}

void MotorDegrees(MotorPort port, double power, double degrees, bool brake, bool wait) {
    Request("motor_degrees", {Port(port), Number(std::abs(power)), Number(degrees), brake ? "1" : "0"});
    if (wait)
        while (MotorBusy(port))
            Wait(1);
}

void MotorTime(MotorPort port, double power, int ms, bool brake) {
    if (ms < 0)
        throw std::invalid_argument("Motor duration cannot be negative");
    if (ms == 0) {
        StopMotor(port, brake);
        return;
    }
    Motor(port, power);
    Wait(ms);
    StopMotor(port, brake);
}

void StopMotor(MotorPort port) {
    StopMotor(port, ev3studio::detail::MotorBrakeSetting(int(port)));
}

void StopMotor(MotorPort port, bool brake) {
    Request("motor_stop", {Port(port), brake ? "1" : "0"});
}

void StopMotor(MotorPort first, MotorPort second) {
    StopMotor({first, second});
}

void StopMotor(MotorPort first, MotorPort second, bool brake) {
    StopMotor({first, second}, brake);
}

void StopMotor(std::initializer_list<MotorPort> ports) {
    ValidateMotorPorts(ports);
    for (const auto port : ports)
        StopMotor(port);
}

void StopMotor(std::initializer_list<MotorPort> ports, bool brake) {
    ValidateMotorPorts(ports);
    for (const auto port : ports)
        StopMotor(port, brake);
}

void StopAllMotors() {
    for (int p = 0; p < ev3studio::detail::MotorPortCount(); ++p)
        StopMotor(static_cast<MotorPort>(p));
}

void StopAllMotors(bool brake) {
    for (int p = 0; p < ev3studio::detail::MotorPortCount(); ++p)
        StopMotor(static_cast<MotorPort>(p), brake);
}

bool MotorBusy(MotorPort port) {
    return ReadNumberOp("motor_busy", {Port(port)}) != 0;
}

double Encoder(MotorPort port) {
    return ReadNumberOp("encoder", {Port(port)});
}

void ResetEncoder(MotorPort port) {
    Request("encoder_reset", {Port(port)});
}

int ReadColorLight(SensorPort port) {
    return int(ReadNumberOp("color_reflected", {Port(port)}));
}

int ReadAmbientLight(SensorPort port) {
    return int(ReadNumberOp("color_ambient", {Port(port)}));
}

int ReadColor(SensorPort port) {
    return int(ReadNumberOp("color_id", {Port(port)}));
}

RGB ReadRGB(SensorPort port) {
    std::string value = Request("color_rgb", {Port(port)});
    std::replace(value.begin(), value.end(), ',', ' ');
    std::istringstream in(value);
    RGB result;
    if (!(in >> result.red >> result.green >> result.blue))
        throw std::runtime_error("Invalid RGB response");
    return result;
}

double ReadUltrasonic(SensorPort port) {
    return ReadNumberOp("ultrasonic", {Port(port)});
}

bool ReadTouch(SensorPort port) {
    return ReadNumberOp("touch", {Port(port)}) != 0;
}

double ReadGyro(SensorPort port) {
    return ReadNumberOp("gyro_angle", {Port(port)});
}

void ResetGyro(SensorPort port) {
    Request("gyro_reset", {Port(port)});
}

double ReadGyroRate(SensorPort port) {
    return ReadNumberOp("gyro_rate", {Port(port)});
}

int ReadIR(SensorPort port) {
    return int(ReadNumberOp("ir_proximity", {Port(port)}));
}

std::int64_t Time() {
    return std::int64_t(ReadNumberOp("time", {}));
}

void Wait(int milliseconds) {
    if (milliseconds < 0)
        throw std::invalid_argument("Wait duration cannot be negative");
    ev3studio::detail::CheckCancelled();
#ifndef EV3STUDIO_BRICK
    if (ev3studio::detail::usesFieldClock()) {
        if (ev3studio::detail::stepRequested() && !ev3studio::detail::parallelClock.load()) {
            if (!milliseconds || !ev3studio::detail::sharedDeadlines.enabled.load()) {
                ev3studio::detail::stepWait(milliseconds);
                return;
            }
            ev3studio::detail::sharedDeadlines.wait(milliseconds);
            if (!milliseconds) return;
        }
        ev3studio::detail::fieldWait.wait(milliseconds);
        return;
    }
#endif
    const auto start = Time();
    while (Time() - start < milliseconds) {
        ev3studio::detail::CheckCancelled();
        ev3studio::platform::SleepMs(1);
    }
}

bool ButtonPressed(BrickButton button) {
    return (int(ReadNumberOp("buttons", {})) & int(button)) != 0;
}

void SetLED(LEDColor color) {
    if (int(color) < 0 || int(color) > 9)
        throw std::invalid_argument("LED pattern must be 0..9");
    Request("led", {std::to_string(int(color))});
}

void PlayTone(int frequency, int milliseconds, int volume) {
    if (volume == -1)
        volume = ev3studio::detail::DefaultSoundVolume();
    if (frequency < 0 || frequency > 10000 || (frequency > 0 && frequency < 250) || milliseconds < 0 ||
        milliseconds > 60000 || volume < 0 || volume > 100)
        throw std::invalid_argument(
            "Tone requires frequency 0 (silent) or 250..10000 Hz, duration 0..60000 ms and volume 0..100");
    Request("tone", {std::to_string(frequency), std::to_string(milliseconds), std::to_string(volume)});
}

void ConnectRobot(const std::string &peer) {
    Request("mail_connect", {peer});
}

void SendMessage(const std::string &mailbox, const std::string &value) {
    Request("mail_send", {mailbox, "text", value});
}

void SendMessage(const std::string &mailbox, double value) {
    Request("mail_send", {mailbox, "number", Number(value)});
}

void SendMessage(const std::string &mailbox, bool value) {
    Request("mail_send", {mailbox, "bool", value ? "1" : "0"});
}

bool MessageAvailable(const std::string &mailbox) {
    return ReadNumberOp("mail_available", {mailbox}) != 0;
}

std::string ReadMessage(const std::string &mailbox) {
    return Request("mail_read", {mailbox});
}

double ReadNumber(const std::string &mailbox) {
    return std::stod(ReadMessage(mailbox));
}

bool ReadBoolean(const std::string &mailbox) {
    const auto value = ReadMessage(mailbox);
    return value == "1" || value == "true";
}

static ev3studio::detail::TaskState *StartTaskState(std::function<void()> function, bool named) {
    ev3studio::detail::CheckCancelled();
#ifndef EV3STUDIO_BRICK
    ev3studio::detail::enableParallelClock();
#endif
    auto owner = std::unique_ptr<ev3studio::detail::TaskState>(new ev3studio::detail::TaskState);
    auto state = owner.get();
    state->named = named;
    {
        // Publish only while holding the registry lock through construction.
        // Shutdown must never observe an unassigned std::thread/pthread handle.
        std::lock_guard<ev3studio::platform::Mutex> lock(ev3studio::detail::tasksMutex);
        if (ev3studio::detail::tasksClosing || ev3studio::detail::stopping.load() ||
            (ev3studio::detail::currentTask && ev3studio::detail::currentTask->stop.load()))
            throw ev3studio::detail::Cancelled{};
        ev3studio::detail::tasks.push_back(state);
        try {
            state->worker = ev3studio::platform::Thread([state, function = std::move(function)] {
                ev3studio::detail::currentTask = state;
                try {
                    function();
#ifndef EV3STUDIO_BRICK
                    ev3studio::detail::drainSteps();
#endif
                } catch (const ev3studio::detail::Cancelled &) {
                } catch (...) {
                    std::lock_guard<ev3studio::platform::Mutex> lock(state->mutex);
                    state->failure = std::current_exception();
                    if (state->named)
                        ev3studio::detail::namedFailurePending.store(true);
                }
                state->done.store(true);
#ifndef EV3STUDIO_BRICK
                if (ev3studio::detail::sharedDeadlines.enabled.load())
                    ev3studio::detail::sharedDeadlines.changed.notify_all();
#endif
                state->changed.notify_all();
                ev3studio::detail::currentTask = nullptr;
            });
        } catch (...) {
            ev3studio::detail::tasks.pop_back();
            throw;
        }
        owner.release();
    }
    return state;
}

Task StartTask(std::function<void()> function) {
    return Task(StartTaskState(std::move(function), false));
}

void StopTask(const Task &task) {
    if (task.state_)
        task.state_->stop.store(true);
}

void WaitTask(const Task &task) {
    if (!task.state_)
        return;
    if (ev3studio::detail::currentTask == task.state_)
        throw std::logic_error("A task cannot wait for itself");
#ifndef EV3STUDIO_BRICK
    ev3studio::detail::JoiningTask joining(task.state_);
#endif
    while (!task.state_->done.load()) {
        ev3studio::detail::CheckCancelled();
        ev3studio::platform::SleepMs(1);
    }
    std::lock_guard<ev3studio::platform::Mutex> lock(task.state_->mutex);
    // Reclaim the native stack promptly. Repeated short task starts otherwise
    // retain every joinable worker until program exit, exhausting a 32-bit EV3.
    // This mutex also serializes concurrent WaitTask callers and Shutdown.
    if (task.state_->worker.joinable())
        task.state_->worker.join();
    if (task.state_->failure && (!task.state_->named || !task.state_->failureObserved)) {
        task.state_->failureObserved = true;
        std::rethrow_exception(task.state_->failure);
    }
}

bool TaskRunning(const Task &task) {
    return task.state_ && !task.state_->done.load();
}

bool TaskShouldStop() {
    return ev3studio::detail::stopping.load() ||
           (ev3studio::detail::currentTask && ev3studio::detail::currentTask->stop.load());
}

namespace {
ev3studio::platform::Mutex namedTasksMutex;
std::map<void (*)(), Task> namedTasks;

Task NamedTask(void (*function)()) {
    std::lock_guard<ev3studio::platform::Mutex> lock(namedTasksMutex);
    const auto found = namedTasks.find(function);
    return found == namedTasks.end() ? Task{} : found->second;
}
} // namespace

Task startTask(void (*function)()) {
    if (!function)
        throw std::invalid_argument("A task function is required");
    ev3studio::detail::CheckCancelled();
    std::lock_guard<ev3studio::platform::Mutex> lock(namedTasksMutex);
    auto &previous = namedTasks[function];
    if (TaskRunning(previous))
        return previous;
    // Join a completed invocation and surface its error before replacing it.
    WaitTask(previous);
    previous = Task(StartTaskState(function, true));
    return previous;
}

void startTask(std::initializer_list<void (*)()> functions) {
    using Function = void (*)();
    std::vector<Function> unique;
    for (auto function : functions) {
        if (!function) throw std::invalid_argument("A task function is required");
        if (std::find(unique.begin(), unique.end(), function) == unique.end()) unique.push_back(function);
    }
    ev3studio::detail::CheckCancelled();
    // This gate belongs to the runtime. Every new hat observes all published
    // handles before it can stop, wait for or restart another hat in the group.
    struct Gate { std::atomic<bool> open{false}, abandoned{false}; };
    const auto gate = std::make_shared<Gate>();
    std::vector<std::pair<Function, Task>> created;
    created.reserve(unique.size());
    std::lock_guard<ev3studio::platform::Mutex> lock(namedTasksMutex);
    for (auto function : unique) {
        const auto previous = namedTasks[function];
        if (!TaskRunning(previous)) WaitTask(previous);
    }
    try {
        for (auto function : unique) {
            auto &previous = namedTasks[function];
            if (TaskRunning(previous)) continue;
            const auto replaced = previous;
            const Task next(StartTaskState([gate, function] {
                while (!gate->open.load()) {
                    ev3studio::detail::CheckCancelled();
                    ev3studio::platform::SleepMs(1);
                }
                if (!gate->abandoned.load()) function();
            }, true));
            previous = next;
            created.push_back({function, replaced});
        }
    } catch (...) {
        gate->abandoned.store(true);
        for (const auto &entry : created) StopTask(namedTasks[entry.first]);
        gate->open.store(true);
        for (const auto &entry : created) {
            const auto task = namedTasks[entry.first];
            // All these workers are still inside the gate and cannot request
            // the named registry. Joining here cannot wait on this mutex.
            try { WaitTask(task); } catch (...) {}
            namedTasks[entry.first] = entry.second;
        }
        throw;
    }
    gate->open.store(true);
}

Task taskHandle(void (*function)()) {
    return NamedTask(function);
}

void stopTask(void (*function)()) {
    const Task task = NamedTask(function);
    StopTask(task);
    // CheckCancelled turns self-stop into stack unwinding. For another task,
    // wait until that invocation has actually left its body before returning.
    ev3studio::detail::CheckCancelled();
    WaitTask(task);
}

void waitTask(void (*function)()) {
    WaitTask(NamedTask(function));
}

bool taskRunning(void (*function)()) {
    return TaskRunning(NamedTask(function));
}
