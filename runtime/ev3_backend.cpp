// Physical EV3 backend. Uses the stock-firmware c4ev3 API through a C ABI bridge.
// The simulator never compiles this file. Hardware validation is still required.
#ifdef EV3STUDIO_BRICK
#include "ev3.h"
#include "platform.h"
#include "brick/bridge.h"
#include "brick/sensor_extra.h"
#include "brick/display_bridge.h"
#include "device_config.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <climits>
#include <deque>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <cstring>
#include <fcntl.h>
#include <cerrno>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <sys/socket.h>
#include <unistd.h>
#include <signal.h>

namespace ev3studio {
namespace detail {
namespace {
volatile sig_atomic_t nativeStopSignal = 0;

void RecordNativeStopSignal(int signal) {
    // Signal handlers must not take C++ locks, touch drivers, allocate, or print.
    nativeStopSignal = signal;
}

int Hex(char c) {
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
}

std::string Encode(const std::string &value) {
    std::string out;
    const char *hex = "0123456789ABCDEF";
    for (unsigned char c : value)
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
            c == '-' || c == '.')
            out += char(c);
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    return out;
}

std::string Decode(const std::string &value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i)
        if (value[i] == '%' && i + 2 < value.size() && Hex(value[i + 1]) >= 0 && Hex(value[i + 2]) >= 0) {
            out += char(Hex(value[i + 1]) * 16 + Hex(value[i + 2]));
            i += 2;
        } else
            out += value[i];
    return out;
}

static bool FilePresent(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    return bool(file);
}

static std::string DefaultSensorMode(const std::string &type) {
    if (type == "color" || type == "nxt_light")
        return "reflected";
    if (type == "ultrasonic" || type == "nxt_ultrasonic")
        return "distanceCm";
    if (type == "gyro")
        return "angle";
    if (type == "touch")
        return "touch";
    if (type == "ir")
        return "proximity";
    if (type == "energy")
        return "voltageIn";
    if (type == "nxt_color")
        return "rgb";
    if (type == "nxt_sound")
        return "dB";
    if (type == "compass" || type == "nxt_compass")
        return "heading";
    return "normal";
}

static bool SensorModeAllowed(const std::string &type, const std::string &mode) {
    const std::map<std::string, std::vector<std::string>> modes{
        {"color", {"reflected", "ambient", "color", "reflectedRaw", "rgbRaw"}},
        {"ultrasonic", {"distanceCm", "listen", "distanceInches", "singleCm", "singleInches"}},
        {"gyro", {"angle", "rate", "angleAndRate"}},
        {"touch", {"touch", "bump"}},
        {"ir", {"proximity", "seeker", "remote", "remoteAdvanced"}},
        {"energy",
         {"voltageIn", "currentIn", "voltageOut", "currentOut", "joule", "wattsIn", "wattsOut", "all"}},
        {"i2c", {"normal", "9v"}},
        {"nxt_i2c", {"normal", "9v"}},
        {"nxt_color", {"rgb", "red", "green", "blue", "ambient"}},
        {"nxt_light", {"reflected", "ambient"}},
        {"nxt_sound", {"dB", "dBA"}},
        {"compass", {"heading"}},
        {"nxt_compass", {"heading"}},
        {"nxt_ultrasonic", {"distanceCm", "distanceInches"}}};
    auto found = modes.find(type);
    return found != modes.end() &&
           std::find(found->second.begin(), found->second.end(), mode) != found->second.end();
}

// This loader deliberately normalizes to the driver's actual 8000-Hz unsigned
// 8-bit PCM format. It validates chunks before the playback thread sees them.
static std::vector<unsigned char> LoadAudioSamples(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        throw std::runtime_error("Cannot open sound file: " + path);
    file.seekg(0, std::ios::end);
    const auto length = file.tellg();
    if (length < 8 || length > 16 * 1024 * 1024)
        throw std::runtime_error("Sound file must be 8 bytes..16 MiB");
    file.seekg(0);
    std::vector<unsigned char> bytes(static_cast<std::size_t>(length));
    if (!file.read(reinterpret_cast<char *>(bytes.data()), length))
        throw std::runtime_error("Cannot read complete sound file");
    auto le16 = [&](std::size_t p) { return unsigned(bytes[p]) | (unsigned(bytes[p + 1]) << 8); };
    auto le32 = [&](std::size_t p) { return std::uint32_t(le16(p)) | (std::uint32_t(le16(p + 2)) << 16); };
    auto be16 = [&](std::size_t p) { return unsigned(bytes[p + 1]) | (unsigned(bytes[p]) << 8); };
    std::size_t offset = 0, count = 0;
    unsigned bits = 8;
    if (bytes.size() >= 12 && std::memcmp(bytes.data(), "RIFF", 4) == 0 &&
        std::memcmp(bytes.data() + 8, "WAVE", 4) == 0) {
        bool format = false, data = false;
        for (std::size_t p = 12; p + 8 <= bytes.size();) {
            const std::size_t n = le32(p + 4);
            if (n > bytes.size() - p - 8)
                throw std::runtime_error("Truncated WAV chunk");
            if (std::memcmp(bytes.data() + p, "fmt ", 4) == 0) {
                if (n < 16 || le16(p + 8) != 1 || le16(p + 10) != 1 || le32(p + 12) != 8000)
                    throw std::runtime_error("EV3 playback needs mono PCM WAV at 8000 Hz; add the file as a "
                                             "project asset for conversion");
                bits = le16(p + 22);
                if ((bits != 8 && bits != 16) || le16(p + 20) != bits / 8 || le32(p + 16) != 8000 * bits / 8)
                    throw std::runtime_error("Invalid 8/16-bit PCM WAV layout");
                format = true;
            } else if (std::memcmp(bytes.data() + p, "data", 4) == 0) {
                offset = p + 8;
                count = n;
                data = true;
            }
            p += 8 + n + (n & 1);
        }
        if (!format || !data || count == 0 || count % (bits / 8))
            throw std::runtime_error("WAV needs valid fmt and data chunks");
    } else if (be16(0) == 0x0100) {
        if (be16(4) != 8000)
            throw std::runtime_error("Raw RSF playback needs 8000 Hz");
        offset = 8;
        count = be16(2);
        if (!count || count > bytes.size() - offset)
            throw std::runtime_error("Truncated raw RSF sound");
    } else if (be16(0) == 0x0101) {
        throw std::runtime_error(
            "ADPCM RSF playback is not supported by the stock native runtime; use a mono PCM WAV asset");
    } else
        throw std::runtime_error("Sound file must be PCM WAV or raw RSF");
    std::vector<unsigned char> samples;
    if (bits == 8)
        samples.assign(bytes.begin() + offset, bytes.begin() + offset + count);
    else {
        samples.reserve(count / 2);
        for (std::size_t i = offset; i < offset + count; i += 2) {
            const auto sample = static_cast<std::int16_t>(le16(i));
            samples.push_back(static_cast<unsigned char>((int(sample) + 32768) >> 8));
        }
    }
    if (samples.size() > 4800000)
        throw std::runtime_error("Sound duration exceeds 10 minutes");
    return samples;
}

struct Backend {
    ev3studio::platform::Mutex mutex, mailboxMutex, sendMutex, sampleMutex, audioMutex, connectionMutex;
    std::array<ev3studio::platform::Mutex, 4> sensorMutex;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    std::array<double, 4> gyroOffsets{}, motorPower{}, motorTargets{};
    std::array<bool, 4> gyroInitialized{}, reversed{};
    std::array<bool, 4> brakes{{true, true, true, true}};
    std::array<int, 4> colorModes{};
    std::array<std::string, 4> sensorTypes{}, sensorModes{};
    std::array<std::chrono::steady_clock::time_point, 4> lastPing{};
    std::map<std::string, std::deque<std::string>> mailboxes;
    std::atomic<int> peer{-1};
    ev3studio::platform::Thread receiver, sampler, audioWorker, lifecycleGuard;
    std::atomic<bool> sampleStopping{false}, audioRunning{false};
    std::atomic<unsigned> audioGeneration{0};
    std::array<std::atomic<bool>, 4> sampleTouch{};
    std::array<bool, 4> touchCandidate{}, touchStable{}, touchArmed{};
    std::array<int, 4> touchBumps{}, touchDebounce{{20, 20, 20, 20}};
    std::array<std::chrono::steady_clock::time_point, 4> touchSince{};
    std::array<int, 6> pressCount{}, releaseCount{};
    int syntheticButtons = 0, lastButtons = 0, soundVolume = 50;
    std::string audioError;
    std::chrono::steady_clock::time_point toneUntil{};
    bool initialized = false;
    std::atomic<bool> hardwareReady{false}, guardStopping{false}, nativeStopping{false};
    bool guardButtonsInitialized = false, handlersInstalled = false;
    struct sigaction oldTerm{}, oldInt{};

    ~Backend() {
        StopGuard();
        sampleStopping.store(true);
        if (sampler.joinable())
            sampler.join();
        if (initialized)
            StopAudio();
        const int connection = peer.exchange(-1);
        if (connection >= 0) {
            ::shutdown(connection, SHUT_RDWR);
            es_disconnect(connection);
        }
        es_bluetooth_exit();
        if (receiver.joinable())
            receiver.join();
        if (initialized)
            es_exit();
        if (guardButtonsInitialized)
            es_guard_buttons_exit();
        if (handlersInstalled) {
            sigaction(SIGTERM, &oldTerm, nullptr);
            sigaction(SIGINT, &oldInt, nullptr);
        }
    }

    void BrakeImmediately() noexcept {
        // No backend mutex: a sensor operation may currently be blocked in a driver.
        // hardwareReady is published only after initialization, before any motor command.
        if (hardwareReady.load())
            es_emergency_brake();
    }

    [[noreturn]] void StopNativeProcess() noexcept {
        nativeStopping.store(true);
        BrakeImmediately();
        if (hardwareReady.load()) {
            audioGeneration.fetch_add(1);
            es_sound_stop();
        }
        std::atomic<bool> cleanupDone{false};
        try {
            ev3studio::platform::Thread cleanup([&cleanupDone] {
                Shutdown();
                cleanupDone.store(true);
            });
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
            std::unique_lock<ev3studio::platform::Mutex> freezeCommands(mutex, std::defer_lock);
            while (std::chrono::steady_clock::now() < deadline) {
                if (!freezeCommands.owns_lock())
                    (void)freezeCommands.try_lock();
                BrakeImmediately();
                if (cleanupDone.load() && freezeCommands.owns_lock())
                    break;
                ev3studio::platform::SleepMs(10);
            }
            if (cleanupDone.load())
                cleanup.join();
            else
                cleanup.detach();
            // Keep the command gate closed through the final brake and _exit.
            // Releasing a successful lock would let an old, already waiting request run.
            if (freezeCommands.owns_lock())
                freezeCommands.release();
        } catch (...) {
            // Even resource exhaustion must not prevent the final driver brake and process exit.
        }
        BrakeImmediately();
        if (hardwareReady.load())
            es_sound_stop();
        // main() may be an arbitrary CPU loop. Running C++ static destructors while it
        // still uses the backend would be unsafe; the OS closes remaining descriptors.
        const int signal = nativeStopSignal;
        ::_exit(signal ? 128 + signal : 0);
    }

    void StartGuard() {
        if (lifecycleGuard.joinable())
            return;
        if (!es_guard_buttons_init())
            throw std::runtime_error("Cannot initialize EV3 Back button monitoring (/dev/lms_ui)");
        guardButtonsInitialized = true;
        if (!handlersInstalled) {
            struct sigaction action{};
            action.sa_handler = RecordNativeStopSignal;
            sigemptyset(&action.sa_mask);
            action.sa_flags = SA_RESTART;
            if (sigaction(SIGTERM, &action, &oldTerm) != 0)
                throw std::runtime_error("Cannot install EV3 stop signal handler");
            if (sigaction(SIGINT, &action, &oldInt) != 0) {
                sigaction(SIGTERM, &oldTerm, nullptr);
                throw std::runtime_error("Cannot install EV3 interrupt signal handler");
            }
            handlersInstalled = true;
        }
        nativeStopSignal = 0;
        guardStopping.store(false);
        lifecycleGuard = ev3studio::platform::Thread([this] {
            while (!guardStopping.load()) {
                if (nativeStopSignal || (es_buttons() & int(Back)))
                    StopNativeProcess();
                ev3studio::platform::SleepMs(10);
            }
        });
    }

    void StopGuard() noexcept {
        guardStopping.store(true);
        if (lifecycleGuard.joinable())
            lifecycleGuard.join();
        // Leave signal handlers installed through normal Shutdown. A late stop request
        // must not interrupt its motor brake; the destructor restores them afterward.
    }

    void UpdateButtons(int physical) {
        const int current = physical | syntheticButtons;
        for (int i = 0; i < 6; ++i) {
            const int bit = 1 << i;
            if ((current & bit) && !(lastButtons & bit) && pressCount[i] < INT_MAX)
                ++pressCount[i];
            if (!(current & bit) && (lastButtons & bit) && releaseCount[i] < INT_MAX)
                ++releaseCount[i];
        }
        lastButtons = current;
    }

    void Sample() {
        const int physical = es_buttons();
        std::array<int, 4> touches{{-1, -1, -1, -1}};
        for (int p = 0; p < 4; ++p)
            if (sampleTouch[p].load()) {
                std::lock_guard<ev3studio::platform::Mutex> portLock(sensorMutex[p]);
                if (sampleTouch[p].load()) {
                    int result[4]{};
                    if (es_sensor(p, 8, 0, result))
                        touches[p] = result[0] != 0;
                }
            }
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<ev3studio::platform::Mutex> lock(sampleMutex);
        UpdateButtons(physical);
        for (int p = 0; p < 4; ++p)
            if (touches[p] >= 0) {
                const bool value = touches[p] != 0;
                if (value != touchCandidate[p]) {
                    touchCandidate[p] = value;
                    touchSince[p] = now;
                }
                if (value != touchStable[p] &&
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - touchSince[p]).count() >=
                        touchDebounce[p]) {
                    touchStable[p] = value;
                    if (value)
                        touchArmed[p] = true;
                    else if (touchArmed[p]) {
                        if (touchBumps[p] < INT_MAX)
                            ++touchBumps[p];
                        touchArmed[p] = false;
                    }
                }
            }
    }

    void Init() {
        if (initialized)
            return;
        if (!es_init())
            throw std::runtime_error(
                "Cannot initialize stock EV3 hardware (/dev/lms_pwm); use compatible stock firmware");
        initialized = true;
        for (int p = 0; p < 4; ++p) {
            const std::string motor = "motor." + std::string(1, char('A' + p)) + ".",
                              sensor = "sensor." + std::to_string(p + 1) + ".";
            reversed[p] = DeviceSetting(motor + "reverse", "0") != "0";
            brakes[p] = DeviceSetting(motor + "brake", "1") != "0";
            sensorTypes[p] = DeviceSetting(sensor + "type", "");
            sensorModes[p] = DeviceSetting(sensor + "mode", DefaultSensorMode(sensorTypes[p]));
            const std::string debounce =
                DeviceSetting(sensor + "debounceMs", DeviceSetting(sensor + "touchDebounceMs", "20"));
            touchDebounce[p] = std::max(0, std::min(1000, std::stoi(debounce)));
            touchSince[p] = std::chrono::steady_clock::now();
            sampleTouch[p].store(sensorTypes[p] == "touch");
            if (sensorTypes[p] == "color") {
                const std::vector<std::string> modes{"reflected", "ambient", "color", "reflectedRaw",
                                                     "rgbRaw"};
                auto it = std::find(modes.begin(), modes.end(), sensorModes[p]);
                colorModes[p] = it == modes.end() ? 0 : int(it - modes.begin());
            }
            const int encoder = es_encoder(p, 0);
            motorTargets[p] = encoder == INT_MIN ? 0 : encoder;
            if (sampleTouch[p].load()) {
                int v[4]{};
                es_sensor(p, 8, 0, v);
            }
        }
        sampler = ev3studio::platform::Thread([this] {
            while (!sampleStopping.load()) {
                try {
                    Sample();
                } catch (...) {
                }
                ev3studio::platform::SleepMs(10);
            }
        });
        hardwareReady.store(true);
    }

    void StopAudio() {
        {
            std::lock_guard<ev3studio::platform::Mutex> lock(audioMutex);
            audioGeneration.fetch_add(1);
            es_sound_stop();
            audioError.clear();
            toneUntil = {};
        }
        if (audioWorker.joinable())
            audioWorker.join();
        audioRunning.store(false);
    }

    void StartAudio(const std::vector<unsigned char> &samples) {
        StopAudio();
        const unsigned generation = audioGeneration.load();
        const int volume = soundVolume;
        audioRunning.store(true);
        audioWorker = ev3studio::platform::Thread([this, samples, generation, volume] {
            int fd = -1;
            try {
                fd = ::open("/dev/lms_sound", O_WRONLY | O_NONBLOCK);
                if (fd < 0)
                    throw std::runtime_error("Cannot open stock sound device");
                {
                    std::lock_guard<ev3studio::platform::Mutex> lock(audioMutex);
                    if (generation != audioGeneration.load()) {
                        ::close(fd);
                        audioRunning.store(false);
                        return;
                    }
                    const unsigned char start[2] = {2, static_cast<unsigned char>(volume * 8 / 100)};
                    if (::write(fd, start, 2) < 0)
                        throw std::runtime_error("Cannot start PCM sound");
                }
                std::size_t at = 0;
                auto stalled = std::chrono::steady_clock::now();
                while (at < samples.size() && generation == audioGeneration.load()) {
                    unsigned char packet[251];
                    packet[0] = 4;
                    const std::size_t n = std::min<std::size_t>(250, samples.size() - at);
                    std::copy_n(samples.data() + at, n, packet + 1);
                    ssize_t accepted;
                    {
                        std::lock_guard<ev3studio::platform::Mutex> lock(audioMutex);
                        if (generation != audioGeneration.load())
                            break;
                        accepted = ::write(fd, packet, n + 1);
                    }
                    // Stock d_sound SERVICE returns sample bytes, excluding the command byte.
                    if (accepted > 0) {
                        if (static_cast<std::size_t>(accepted) > n)
                            throw std::runtime_error("Invalid sound driver byte count");
                        at += static_cast<std::size_t>(accepted);
                        stalled = std::chrono::steady_clock::now();
                    } else {
                        if (accepted < 0 && errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
                            throw std::runtime_error("PCM sound write failed");
                        if (std::chrono::steady_clock::now() - stalled > std::chrono::seconds(2))
                            throw std::runtime_error("PCM sound driver stopped accepting data");
                        ev3studio::platform::SleepMs(1);
                    }
                }
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                while (generation == audioGeneration.load() && es_sound_active()) {
                    if (std::chrono::steady_clock::now() > deadline)
                        throw std::runtime_error("PCM sound did not finish");
                    ev3studio::platform::SleepMs(5);
                }
            } catch (const std::exception &error) {
                std::lock_guard<ev3studio::platform::Mutex> lock(audioMutex);
                if (generation == audioGeneration.load()) {
                    audioError = error.what();
                    es_sound_stop();
                }
            }
            if (fd >= 0)
                ::close(fd);
            audioRunning.store(false);
        });
    }

    void Connect(const std::string &name) {
        std::unique_lock<ev3studio::platform::Mutex> connectionLock(connectionMutex, std::defer_lock);
        while (!connectionLock.try_lock()) {
            CheckCancelled();
            ev3studio::platform::SleepMs(1);
        }
        CheckCancelled();
        if (peer.load() >= 0)
            throw std::runtime_error("A robot is already connected");
        int connection = -1;
        if (name == "*") {
            do {
                CheckCancelled();
                connection = es_accept_poll(50);
            } while (connection == -2);
        } else {
            CheckCancelled();
            connection = es_connect(name.c_str());
            CheckCancelled();
        }
        if (connection < 0)
            throw std::runtime_error(
                "Bluetooth robot connection failed; pair the bricks first and check the name/address");
        if (receiver.joinable())
            receiver.join();
        peer.store(connection);
        receiver = ev3studio::platform::Thread([this, connection] {
            char bytes[1024];
            std::string pending;
            while (peer.load() == connection) {
                const auto size = ::read(connection, bytes, sizeof(bytes));
                if (size <= 0)
                    break;
                pending.append(bytes, std::size_t(size));
                if (pending.size() > 65536)
                    break;
                std::size_t end;
                while ((end = pending.find('\n')) != std::string::npos) {
                    const auto line = pending.substr(0, end);
                    pending.erase(0, end + 1);
                    const auto a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
                    if (a == std::string::npos || b == std::string::npos)
                        continue;
                    const auto box = Decode(line.substr(0, a)), value = Decode(line.substr(b + 1));
                    std::lock_guard<ev3studio::platform::Mutex> lock(mailboxMutex);
                    auto &queue = mailboxes[box];
                    if (queue.size() >= 1024)
                        queue.pop_front();
                    queue.push_back(value);
                }
            }
        });
    }

    void Send(const std::string &box, const std::string &type, const std::string &value) {
        const int connection = peer.load();
        if (connection < 0)
            throw std::runtime_error("ConnectRobot or WaitForRobot must be called first");
        const std::string frame = Encode(box) + '\t' + type + '\t' + Encode(value) + '\n';
        std::lock_guard<ev3studio::platform::Mutex> lock(sendMutex);
        std::size_t offset = 0;
        while (offset < frame.size()) {
            const auto count = ::send(connection, frame.data() + offset, frame.size() - offset, MSG_NOSIGNAL);
            if (count <= 0)
                throw std::runtime_error("Bluetooth connection lost");
            offset += std::size_t(count);
        }
    }
};

Backend &Brick() {
    static Backend backend;
    return backend;
}
} // namespace

void StartBrickRuntimeGuard() {
    Brick().StartGuard();
}

void StopBrickRuntimeGuard() noexcept {
    Brick().StopGuard();
}

std::string Request(const std::string &operation, const std::initializer_list<std::string> &arguments) {
    CheckCancelled();
    std::vector<std::string> args(arguments);
    auto arg = [&](std::size_t index) -> const std::string & {
        if (index >= args.size())
            throw std::invalid_argument("Missing argument for " + operation);
        return args[index];
    };
    auto number = [&](std::size_t index) {
        std::size_t used = 0;
        const double result = std::stod(arg(index), &used);
        if (used != arg(index).size() || !std::isfinite(result))
            throw std::invalid_argument("Invalid numeric value");
        return result;
    };
    auto sensor = [&] {
        const double raw = number(0);
        const int p = int(raw);
        if (p < 1 || p > 4 || raw != p)
            throw std::invalid_argument("Sensor port must be 1..4");
        return p - 1;
    };
    auto &backend = Brick();
    if (backend.nativeStopping.load())
        throw std::runtime_error("EV3 program is stopping");
    if (operation == "time")
        return Number(double(std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - backend.started)
                                 .count()));
    if (operation == "watch") {
        std::cout << arg(0) << " = " << arg(1) << std::endl;
        return {};
    }
    if (operation == "mail_available" || operation == "mail_read") {
        std::lock_guard<ev3studio::platform::Mutex> lock(backend.mailboxMutex);
        auto &queue = backend.mailboxes[arg(0)];
        if (operation == "mail_available")
            return queue.empty() ? "0" : "1";
        if (queue.empty())
            throw std::runtime_error("Mailbox is empty: " + arg(0));
        const auto value = queue.front();
        queue.pop_front();
        return value;
    }
    std::unique_lock<ev3studio::platform::Mutex> lock(backend.mutex, std::defer_lock);
    while (!lock.try_lock()) {
        CheckCancelled();
        ev3studio::platform::SleepMs(1);
    }
    CheckCancelled();
    if (operation == "motor_stop" && !backend.initialized) {
        const auto &port = arg(0);
        if (port.size() != 1 || port[0] < 'A' || port[0] > 'D')
            throw std::invalid_argument("Motor port must be A..D");
        return {}; // A CPU-only program must not initialize motors merely to shut down.
    }
    backend.Init();
    CheckCancelled();
    if (backend.nativeStopping.load())
        throw std::runtime_error("EV3 program is stopping");
    if (operation == "mail_connect") {
        lock.unlock();
        backend.Connect(arg(0));
        return {};
    }
    if (operation == "mail_send") {
        lock.unlock();
        backend.Send(arg(0), arg(1), arg(2));
        return {};
    }
    auto motorPort = [&](std::size_t index) {
        const auto &p = arg(index);
        if (p.size() != 1 || p[0] < 'A' || p[0] > 'D')
            throw std::invalid_argument("Motor port must be A..D");
        const int port = p[0] - 'A';
        if (operation != "motor_stop" && DeviceSetting("motor." + p + ".type", "") == "none")
            throw std::runtime_error("No motor configured on port " + p);
        return port;
    };
    auto requireSensor = [&](int port, const std::string &wanted) {
        auto &type = backend.sensorTypes[port];
        if (type.empty()) {
            type = wanted;
            backend.sensorModes[port] = DefaultSensorMode(type);
        }
        if (type != wanted)
            throw std::runtime_error("Sensor type on S" + std::to_string(port + 1) + " is " + type +
                                     ", expected " + wanted);
        if (wanted != "touch")
            backend.sampleTouch[port].store(false);
    };
    auto settingInt = [&](const std::string &key, int fallback) {
        const auto text = DeviceSetting(key, std::to_string(fallback));
        std::size_t used = 0;
        const int value = std::stoi(
            text, &used, text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X') ? 16 : 10);
        if (used != text.size())
            throw std::runtime_error("Invalid integer setting: " + key);
        return value;
    };
    auto settingDouble = [&](const std::string &key, double fallback) {
        const auto text = DeviceSetting(key, Number(fallback));
        std::size_t used = 0;
        double value = std::stod(text, &used);
        if (used != text.size() || !std::isfinite(value))
            throw std::runtime_error("Invalid numeric setting: " + key);
        return value;
    };
    auto initializeGyro = [&](int port, double rawAngle) {
        if (!backend.gyroInitialized[port]) {
            const auto prefix = "sensor." + std::to_string(port + 1) + ".";
            backend.gyroOffsets[port] = (DeviceSetting(prefix + "zeroAtStart", "0") != "0" ? rawAngle : 0) -
                                        settingDouble(prefix + "offset", 0);
            backend.gyroInitialized[port] = true;
        }
    };
    auto readGeneric = [&](int port, int overrideChannel) -> std::vector<double> {
        const std::string type = backend.sensorTypes[port], mode = backend.sensorModes[port],
                          prefix = "sensor." + std::to_string(port + 1) + ".";
        if (!SensorModeAllowed(type, mode))
            throw std::runtime_error("Configure a supported sensor and mode on S" + std::to_string(port + 1));
        if (type == "touch" && mode == "bump") {
            backend.Sample();
            std::lock_guard<ev3studio::platform::Mutex> events(backend.sampleMutex);
            return {double(backend.touchBumps[port])};
        }
        const int channel = overrideChannel > 0
                                ? overrideChannel
                                : (mode == "remoteAdvanced" ? 1 : settingInt(prefix + "channel", 1));
        const bool standard =
            type == "color" || type == "ultrasonic" || type == "gyro" || type == "touch" || type == "ir";
        std::lock_guard<ev3studio::platform::Mutex> sensorLock(backend.sensorMutex[port]);
        if (!standard)
            es_sensor_invalidate(port);
        if (type == "touch")
            backend.sampleTouch[port].store(true);
        double data[32]{};
        const int count = es_sensor_extra(
            port, type.c_str(), mode.c_str(),
            settingInt(prefix + "i2cAddress7bit", settingInt(prefix + "i2cAddress", 1)),
            settingInt(prefix + "i2cRegister", 0), settingInt(prefix + "i2cReadLength", 1),
            DeviceSetting(prefix + "i2cFormat", "bytes").c_str(),
            mode == "9v" || DeviceSetting(prefix + "powered9v", "0") != "0",
            DeviceSetting(prefix + "i2cWrite", DeviceSetting(prefix + "i2cWriteHEX", "")).c_str(), channel,
            data, 32);
        if (count < 0)
            throw std::runtime_error("S" + std::to_string(port + 1) + ": " + es_sensor_extra_error());
        std::vector<double> values(data, data + count);
        if (type == "gyro" && (mode == "angle" || mode == "angleAndRate") && !values.empty()) {
            initializeGyro(port, values[0]);
            values[0] -= backend.gyroOffsets[port];
        }
        if (type == "nxt_light" && !values.empty()) {
            const double black = settingDouble(prefix + "blackLevel", 0),
                         white = settingDouble(prefix + "whiteLevel", 100);
            if (white <= black)
                throw std::runtime_error("NXT light white calibration must exceed black");
            values[0] = std::max(0., std::min(100., (values[0] - black) * 100 / (white - black)));
        }
        if (type == "ultrasonic" && mode != "listen" && !values.empty()) {
            const double maximum = settingDouble(prefix + "maxDistance", 255) *
                                   (mode == "distanceInches" || mode == "singleInches" ? 1 / 2.54 : 1);
            if (maximum <= 0)
                throw std::runtime_error("Ultrasonic maximum distance must be positive");
            values[0] = std::min(values[0], maximum);
        }
        if (type == "color") {
            const std::vector<std::string> keys{"reflected", "ambient", "color", "reflectedRaw", "rgbRaw"};
            backend.colorModes[port] = int(std::find(keys.begin(), keys.end(), mode) - keys.begin());
        }
        return values;
    };
    auto serialize = [&](const std::vector<double> &values) {
        std::string result;
        for (double value : values) {
            if (!result.empty())
                result += ',';
            result += Number(value);
        }
        return result;
    };
    if (operation == "screen_frame") {
        const auto &hex = arg(0);
        if (hex.size() != 5888)
            throw std::invalid_argument("Screen frame must contain 2944 packed bytes");
        std::array<unsigned char, 2944> bytes{};
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            const int a = Hex(hex[i * 2]), b = Hex(hex[i * 2 + 1]);
            if (a < 0 || b < 0)
                throw std::invalid_argument("Screen frame must be hexadecimal");
            bytes[i] = static_cast<unsigned char>(a * 16 + b);
        }
        if (studio_screen_present(bytes.data(), bytes.size()) != 0)
            throw std::runtime_error("EV3 framebuffer update failed");
        return {};
    }
    if (operation == "sensor_mode" || operation == "sensor_mode_set" || operation == "sensor_values") {
        const int port = sensor();
        if (backend.sensorTypes[port].empty() || backend.sensorTypes[port] == "none")
            throw std::runtime_error("Configure a sensor on S" + std::to_string(port + 1));
        if (operation == "sensor_mode")
            return backend.sensorModes[port];
        if (operation == "sensor_mode_set") {
            if (!SensorModeAllowed(backend.sensorTypes[port], arg(1)))
                throw std::invalid_argument("Mode is not available for this sensor type");
            backend.sensorModes[port] = arg(1);
            if (backend.sensorTypes[port] == "color") {
                const std::vector<std::string> keys{"reflected", "ambient", "color", "reflectedRaw",
                                                    "rgbRaw"};
                backend.colorModes[port] = int(std::find(keys.begin(), keys.end(), arg(1)) - keys.begin());
            }
            // The new mode is applied on the next read; selecting I2C mode must not issue a write
            // transaction.
            return {};
        }
        return serialize(readGeneric(port, 0));
    }
    if (operation == "touch_bumps" || operation == "touch_bumps_reset") {
        const int port = sensor();
        requireSensor(port, "touch");
        if (!backend.sampleTouch[port].load()) {
            std::lock_guard<ev3studio::platform::Mutex> sensorLock(backend.sensorMutex[port]);
            int data[4]{};
            if (!es_sensor(port, 8, 0, data))
                throw std::runtime_error("Touch sensor read failed");
            backend.sampleTouch[port].store(true);
        }
        backend.Sample();
        backend.sensorModes[port] = "bump";
        std::lock_guard<ev3studio::platform::Mutex> events(backend.sampleMutex);
        if (operation == "touch_bumps_reset") {
            backend.touchBumps[port] = 0;
            backend.touchArmed[port] = false;
            return {};
        }
        return Number(backend.touchBumps[port]);
    }
    if (operation == "ir_remote_advanced") {
        const int port = sensor();
        requireSensor(port, "ir");
        backend.sensorModes[port] = "remoteAdvanced";
        const int channel = args.size() > 1 ? int(number(1)) : 1;
        return serialize(readGeneric(port, channel));
    }
    if (operation == "motor_reverse_get" || operation == "motor_reverse_set" ||
        operation == "motor_brake_get" || operation == "motor_brake_set" || operation == "motor_target_get") {
        const int port = motorPort(0);
        if (operation == "motor_reverse_set") {
            backend.reversed[port] = number(1) != 0;
            return {};
        }
        if (operation == "motor_brake_set") {
            backend.brakes[port] = number(1) != 0;
            return {};
        }
        if (operation == "motor_reverse_get")
            return backend.reversed[port] ? "1" : "0";
        if (operation == "motor_brake_get")
            return backend.brakes[port] ? "1" : "0";
        return Number(backend.motorTargets[port]);
    }
    if (operation == "motor_sync") {
        const int a = motorPort(0), b = motorPort(1);
        const double ratio = number(2), speed = number(3), amount = number(5);
        const auto &kind = arg(4);
        if (a == b || ratio < -100 || ratio > 100 || !std::isfinite(speed) || std::abs(speed) > 100 ||
            (kind != "continuous" && kind != "time" && kind != "encoder") || (kind == "time" && amount < 0))
            throw std::invalid_argument("Invalid synchronized motor command");
        if (kind != "continuous" && std::abs(amount) > INT_MAX)
            throw std::invalid_argument("Sync duration/angle exceeds the stock command range");
        if ((kind != "continuous" && amount == 0) || speed == 0) {
            es_motor(a, 3, 0, 0, backend.brakes[a]);
            es_motor(b, 3, 0, 0, backend.brakes[b]);
            backend.motorPower[a] = backend.motorPower[b] = 0;
            return {};
        }
        if (!es_motor_reverse(a, backend.reversed[a]) || !es_motor_reverse(b, backend.reversed[b]))
            throw std::runtime_error("Motor polarity configuration failed");
        const double fa = (ratio < 0 ? 1 + ratio / 50. : 1) * (backend.reversed[a] ? -1 : 1),
                     fb = (ratio > 0 ? 1 - ratio / 50. : 1) * (backend.reversed[b] ? -1 : 1);
        const double signedSpeed = speed * (kind == "encoder" && amount < 0 ? -1 : 1);
        if (kind == "encoder") {
            const int ea = es_encoder(a, 0), eb = es_encoder(b, 0);
            if (ea == INT_MIN || eb == INT_MIN)
                throw std::runtime_error("Motor encoder read failed");
            backend.motorTargets[a] = ea + std::abs(amount) * fa * (signedSpeed < 0 ? -1 : 1);
            backend.motorTargets[b] = eb + std::abs(amount) * fb * (signedSpeed < 0 ? -1 : 1);
        }
        if (!es_motor_sync(a, b, ratio, speed,
                           kind == "time"      ? 1
                           : kind == "encoder" ? 2
                                               : 0,
                           amount, backend.brakes[a] && backend.brakes[b]))
            throw std::runtime_error("Synchronized motor command failed");
        backend.motorPower[a] = signedSpeed * fa;
        backend.motorPower[b] = signedSpeed * fb;
        return {};
    }
    if (operation == "motor_target") {
        const int port = motorPort(0);
        const double target = number(1), speed = std::min(100., std::abs(number(2)));
        const int current = es_encoder(port, 0);
        if (current == INT_MIN)
            throw std::runtime_error("Motor encoder read failed");
        if (std::abs(target) > INT_MAX)
            throw std::invalid_argument("Motor target exceeds the stock encoder range");
        const double delta = target - current;
        if (std::abs(delta) > INT_MAX)
            throw std::invalid_argument("Motor travel exceeds the stock command range");
        backend.motorTargets[port] = target;
        if (!es_motor_reverse(port, 0))
            throw std::runtime_error("Motor polarity reset failed");
        if (std::abs(delta) < .5 || speed == 0) {
            if (!es_motor(port, 3, 0, 0, number(3) != 0))
                throw std::runtime_error("Motor stop failed");
            backend.motorPower[port] = 0;
            return {};
        }
        if (!es_motor(port, 2, speed, delta, number(3) != 0))
            throw std::runtime_error("Absolute motor target failed");
        backend.motorPower[port] = ::copysign(speed, delta);
        return {};
    }
    if (operation == "motor" || operation == "motor_speed" || operation == "motor_speed_percent" ||
        operation == "motor_degrees" || operation == "motor_stop") {
        const int port = motorPort(0);
        const int kind = operation == "motor"           ? 0
                         : operation == "motor_degrees" ? 2
                         : operation == "motor_stop"    ? 3
                                                        : 1;
        const bool brake = kind == 2 ? number(3) != 0 : kind == 3 ? number(1) != 0 : backend.brakes[port];
        double power = kind == 3 ? 0 : number(1);
        if (operation == "motor_speed") {
            const bool medium =
                DeviceSetting("motor." + std::string(1, char('A' + port)) + ".type", "large") == "medium";
            power /= medium ? 15. : 10.5;
        }
        power = std::max(-100., std::min(100., power));
        if (backend.reversed[port])
            power = -power;
        const double degrees = kind == 2 ? number(2) * (backend.reversed[port] ? -1 : 1) : 0;
        if (!es_motor_reverse(port, 0))
            throw std::runtime_error("Motor polarity reset failed");
        if (kind == 2 && std::abs(degrees) > INT_MAX)
            throw std::invalid_argument("Motor travel exceeds the stock command range");
        if (kind == 2) {
            const int encoder = es_encoder(port, 0);
            if (encoder == INT_MIN)
                throw std::runtime_error("Motor encoder read failed");
            backend.motorTargets[port] = encoder + degrees;
        }
        if (kind == 2 && (std::abs(degrees) < .5 || power == 0)) {
            if (!es_motor(port, 3, 0, 0, brake))
                throw std::runtime_error("Motor stop failed");
            backend.motorPower[port] = 0;
            return {};
        }
        if (!es_motor(port, kind, power, degrees, brake))
            throw std::runtime_error("Motor command failed");
        backend.motorPower[port] = kind == 2 ? ::copysign(std::abs(power), degrees) : power;
        return {};
    }
    if (operation == "motor_power")
        return Number(backend.motorPower[motorPort(0)]);
    if (operation == "motor_actual_speed") {
        const int port = motorPort(0), first = es_encoder(port, 0);
        if (first == INT_MIN)
            throw std::runtime_error("Motor speed encoder read failed");
        const auto begin = std::chrono::steady_clock::now();
        ev3studio::platform::SleepMs(20);
        const int last = es_encoder(port, 0);
        if (last == INT_MIN)
            throw std::runtime_error("Motor speed encoder read failed");
        const double seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        const std::uint32_t difference = static_cast<std::uint32_t>(last) - static_cast<std::uint32_t>(first);
        return Number(static_cast<std::int32_t>(difference) / seconds);
    }
    if (operation == "encoder" || operation == "encoder_reset") {
        const int port = motorPort(0), previous = es_encoder(port, 0);
        if (previous == INT_MIN)
            throw std::runtime_error("Encoder read failed");
        if (operation == "encoder_reset") {
            if (es_encoder(port, 1) == INT_MIN)
                throw std::runtime_error("Encoder reset failed");
            backend.motorTargets[port] -= previous;
            return "0";
        }
        return Number(previous);
    }
    if (operation == "motor_busy") {
        const int result = es_busy(motorPort(0));
        if (result < 0)
            throw std::runtime_error("Motor status read failed");
        return Number(result);
    }
    if (operation == "stop_all") {
        for (int p = 0; p < 4; ++p) {
            es_motor(p, 3, 0, 0, backend.brakes[p]);
            backend.motorPower[p] = 0;
        }
        return {};
    }
    const std::map<std::string, int> sensors{{"color_reflected", 0},
                                             {"color_ambient", 1},
                                             {"color_id", 2},
                                             {"color_rgb", 3},
                                             {"ultrasonic", 4},
                                             {"gyro_angle", 5},
                                             {"gyro_rate", 6},
                                             {"gyro_reset", 7},
                                             {"touch", 8},
                                             {"ir_proximity", 9},
                                             {"color_reflection_raw", 10},
                                             {"color_rgb_raw", 3},
                                             {"ultrasonic_inches", 11},
                                             {"ultrasonic_listen", 12},
                                             {"ultrasonic_single", 13},
                                             {"ultrasonic_single_inches", 14},
                                             {"gyro_combined", 15},
                                             {"ir_beacon", 16},
                                             {"ir_remote", 17}};
    if (operation == "color_mode" || operation == "color_mode_set") {
        const int port = sensor();
        requireSensor(port, "color");
        if (operation == "color_mode")
            return Number(backend.colorModes[port]);
        const int mode = int(number(1));
        if (mode < 0 || mode > 4)
            throw std::invalid_argument("Color sensor mode must be 0..4");
        const int kinds[5] = {0, 1, 2, 10, 3};
        int values[4]{};
        std::lock_guard<ev3studio::platform::Mutex> sensorLock(backend.sensorMutex[port]);
        if (!es_sensor(port, kinds[mode], 0, values))
            throw std::runtime_error("Color mode selection failed");
        backend.colorModes[port] = mode;
        backend.sensorModes[port] =
            std::vector<std::string>{"reflected", "ambient", "color", "reflectedRaw", "rgbRaw"}[mode];
        return {};
    }
    if (sensors.count(operation)) {
        int values[4]{};
        const int port = sensor();
        const int kind = sensors.at(operation);
        const std::string wanted = kind <= 3 || kind == 10                   ? "color"
                                   : kind == 4 || (kind >= 11 && kind <= 14) ? "ultrasonic"
                                   : (kind >= 5 && kind <= 7) || kind == 15  ? "gyro"
                                   : kind == 8                               ? "touch"
                                                                             : "ir";
        requireSensor(port, wanted);
        std::lock_guard<ev3studio::platform::Mutex> sensorLock(backend.sensorMutex[port]);
        if (kind == 8)
            backend.sampleTouch[port].store(true);

        int channel = 0;
        if (kind == 16 || kind == 17) {
            channel = args.size() > 1 ? int(number(1)) - 1 : 0;
            if (channel < 0 || channel > 3)
                throw std::invalid_argument("IR channel must be 1..4");
        }
        if (kind == 13 || kind == 14) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - backend.lastPing[port])
                                     .count();
            if (elapsed < 250)
                ev3studio::platform::SleepMs(int(250 - elapsed));
            backend.lastPing[port] = std::chrono::steady_clock::now();
        }
        if (!es_sensor(port, kind, channel, values))
            throw std::runtime_error("Sensor read failed on S" + std::to_string(port + 1));
        if (kind <= 3 || kind == 10) {
            backend.colorModes[port] = kind == 3 ? 4 : kind == 10 ? 3 : kind;
            backend.sensorModes[port] = std::vector<std::string>{
                "reflected", "ambient", "color", "reflectedRaw", "rgbRaw"}[backend.colorModes[port]];
        } else {
            const std::map<int, std::string> modes{
                {4, "distanceCm"},    {11, "distanceInches"}, {12, "listen"},   {13, "singleCm"},
                {14, "singleInches"}, {5, "angle"},           {6, "rate"},      {7, "angle"},
                {15, "angleAndRate"}, {8, "touch"},           {9, "proximity"}, {16, "seeker"},
                {17, "remote"}};
            backend.sensorModes[port] = modes.at(kind);
        }
        if (operation == "color_rgb")
            return Number(values[0]) + ',' + Number(values[1]) + ',' + Number(values[2]);
        if (operation == "color_rgb_raw")
            return Number(values[0]) + ',' + Number(values[1]) + ',' + Number(values[2]) + ',' +
                   Number(values[3]);
        if (kind == 10 || kind == 16)
            return Number(values[0]) + ',' + Number(values[1]);
        if (kind == 5 || kind == 15)
            initializeGyro(port, values[0]);
        if (kind == 15)
            return Number(values[0] - backend.gyroOffsets[port]) + ',' + Number(values[1]);
        if (kind == 7) {
            backend.gyroOffsets[port] = values[0];
            backend.gyroInitialized[port] = true;
            return "0";
        }
        if (kind == 5)
            return Number(values[0] - backend.gyroOffsets[port]);
        if (kind == 4 || kind == 11 || kind == 13 || kind == 14)
            return Number(values[0] / 10.0);
        return Number(values[0]);
    }
    if (operation == "buttons" || operation == "button_press_count" || operation == "button_release_count" ||
        operation == "button_clear" || operation == "button_generate") {
        backend.Sample();
        std::lock_guard<ev3studio::platform::Mutex> events(backend.sampleMutex);
        if (operation == "buttons")
            return Number(backend.lastButtons);
        if (operation == "button_clear") {
            backend.pressCount = {};
            backend.releaseCount = {};
            return {};
        }
        const int bit = int(number(0));
        int index = 0;
        while (index < 6 && (1 << index) != bit)
            ++index;
        if (index >= 6)
            throw std::invalid_argument("A single brick button is required");
        if (operation == "button_generate") {
            if (number(1) != 0)
                backend.syntheticButtons |= bit;
            else
                backend.syntheticButtons &= ~bit;
            backend.UpdateButtons(es_buttons());
            return {};
        }
        int &count =
            operation == "button_press_count" ? backend.pressCount[index] : backend.releaseCount[index];
        const int result = count;
        if (args.size() > 1 && number(1) != 0)
            count = 0;
        return Number(result);
    }
    if (operation == "led") {
        const int pattern = int(number(0));
        if (pattern < 0 || pattern > 9)
            throw std::invalid_argument("LED pattern must be 0..9");
        es_led(pattern);
        return {};
    }
    if (operation == "sound_volume")
        return Number(backend.soundVolume);
    if (operation == "sound_volume_set") {
        const int value = int(number(0));
        if (value < 0 || value > 100)
            throw std::invalid_argument("Sound volume must be 0..100");
        backend.soundVolume = value;
        return {};
    }
    if (operation == "sound_stop") {
        backend.StopAudio();
        return {};
    }
    if (operation == "sound_active") {
        {
            std::lock_guard<ev3studio::platform::Mutex> audio(backend.audioMutex);
            if (!backend.audioError.empty())
                throw std::runtime_error(backend.audioError);
        }
        return backend.audioRunning.load() || std::chrono::steady_clock::now() < backend.toneUntil ||
                       es_sound_active()
                   ? "1"
                   : "0";
    }
    if (operation == "sound_file") {
        std::string path = arg(0);
        if (FilePresent(path + ".ev3.wav"))
            path += ".ev3.wav";
        backend.StartAudio(LoadAudioSamples(path));
        return {};
    }
    if (operation == "battery_voltage" || operation == "battery_current") {
        double voltage = 0, current = 0;
        if (!es_battery(&voltage, &current))
            throw std::runtime_error("Cannot read the EV3 battery ADC");
        return Number(operation == "battery_voltage" ? voltage : current);
    }
    if (operation == "power_timer" || operation == "power_timer_set")
        throw std::runtime_error("The stock native runtime cannot control the firmware's sleep timer; use "
                                 "the brick Settings/Sleep menu");
    if (operation == "screen_clear") {
        es_screen(1, 0, 0, "");
        return {};
    }
    if (operation == "screen_text") {
        es_screen(0, int(number(0)), int(number(1)), arg(2).c_str());
        return {};
    }
    if (operation == "tone") {
        const int hz = int(number(0)), ms = int(number(1)), volume = int(number(2));
        if (ms < 0 || ms > 60000 || volume < 0 || volume > 100 || (hz != 0 && (hz < 250 || hz > 10000)))
            throw std::invalid_argument(
                "Stock EV3 tone requires 250..10000 Hz (or 0 for silence), 0..60000 ms and volume 0..100");
        backend.StopAudio();
        backend.toneUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        if (hz > 0 && ms > 0 && volume > 0)
            es_tone(hz, ms, volume);
        return {};
    }
    throw std::runtime_error("Unsupported EV3 operation: " + operation);
}
} // namespace detail
} // namespace ev3studio
#endif
