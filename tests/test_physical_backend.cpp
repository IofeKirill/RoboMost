// Native tests of the actual stock backend with a controlled C hardware boundary.
// No physical EV3, root permissions or network is required. Compile with pthread.
#define EV3STUDIO_BRICK 1
#include "../runtime/ev3_backend.cpp"
#include <atomic>
#include <iostream>
#include <iomanip>
#include <map>
#include <cmath>
#include <cstdio>
#include <sys/wait.h>

namespace {
std::map<std::string, std::string> config;
std::array<std::atomic<int>, 4> encoder{};
std::array<std::atomic<bool>, 4> touch{};
std::atomic<int> physicalButtons{0}, lastKind{-1}, lastPort{-1}, lastReverse{-1}, stopCount{0};
std::atomic<double> lastPower{0}, lastDegrees{0};
int syncA = -1, syncB = -1, syncKind = -1;
double syncRatio = 0, syncAmount = 0;
std::atomic<int> measuredRate{0};
std::chrono::steady_clock::time_point rateStart;
std::vector<unsigned char> capturedFrame;
int extraChannel = 0, extraAddress = 0, extraRegister = 0;
std::string extraType, extraMode;
int checks = 0;
std::atomic<int> hardwareInitCount{0}, guardInitCount{0}, emergencyBrakeCount{0};
std::atomic<bool> shutdownBlocked{false};
int lifecycleEvents = -1;

void event(char value) {
    if (lifecycleEvents >= 0)
        (void)::write(lifecycleEvents, &value, 1);
}

void check(bool ok, const char *message) {
    ++checks;
    if (!ok)
        throw std::runtime_error(message);
}

template <class Action> void rejects(Action action, const char *message) {
    bool rejected = false;
    try {
        action();
    } catch (const std::exception &) {
        rejected = true;
    }
    check(rejected, message);
}

void pause(int ms) {
    ev3studio::platform::SleepMs(ms);
}
} // namespace

namespace ev3studio {
namespace detail {
void CheckCancelled() {}

void Shutdown() noexcept {
    event('S');
    if (shutdownBlocked.load())
        ev3studio::platform::SleepMs(2000);
}

std::string Number(double n) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(15) << n;
    return out.str();
}

std::string DeviceSetting(const std::string &key, const std::string &fallback) {
    auto i = config.find(key);
    return i == config.end() ? fallback : i->second;
}
} // namespace detail
} // namespace ev3studio

extern "C" {
int es_init(void) {
    hardwareInitCount.fetch_add(1);
    event('H');
    return 1;
}

void es_exit(void) {}

int es_motor(int p, int kind, double power, double degrees, int) {
    lastPort = p;
    lastKind = kind;
    lastPower = power;
    lastDegrees = degrees;
    if (kind == 2)
        encoder[p].fetch_add(static_cast<int>(degrees));
    return 1;
}

int es_encoder(int p, int reset) {
    if (reset) {
        encoder[p] = 0;
        return 0;
    }
    if (measuredRate.load() != 0)
        return encoder[p].load() +
               static_cast<int>(
                   std::chrono::duration<double>(std::chrono::steady_clock::now() - rateStart).count() *
                   measuredRate.load());
    return encoder[p].load();
}

int es_busy(int) {
    return 0;
}

int es_motor_speed(int) {
    return 0;
}

int es_sensor(int p, int kind, int, int *out) {
    for (int i = 0; i < 4; ++i)
        out[i] = 0;
    if (kind == 8)
        out[0] = touch[p].load();
    else if (kind == 5 || kind == 7)
        out[0] = 45;
    else if (kind == 15) {
        out[0] = 45;
        out[1] = 7;
    } else if (kind == 4)
        out[0] = 1230;
    else
        out[0] = 42;
    return 1;
}

int es_buttons(void) {
    return physicalButtons.load();
}

int es_guard_buttons_init(void) {
    guardInitCount.fetch_add(1);
    event('I');
    return 1;
}

void es_guard_buttons_exit(void) {
    event('E');
}

void es_emergency_brake(void) {
    emergencyBrakeCount.fetch_add(1);
    lastPower.store(0);
    event('B');
}

void es_led(int pattern) {
    lastKind = 100 + pattern;
}

void es_screen(int, int, int, const char *) {}

void es_tone(int, int, int) {
    lastKind = 777;
}

int es_connect(const char *) {
    return -1;
}

int es_accept_poll(int) {
    return -1;
}

int es_accept(void) {
    return -1;
}

void es_bluetooth_exit(void) {}

void es_disconnect(int) {}

int es_motor_reverse(int p, int reversed) {
    lastPort = p;
    lastReverse = reversed;
    return 1;
}

int es_motor_sync(int a, int b, double ratio, double, int kind, double amount, int) {
    syncA = a;
    syncB = b;
    syncRatio = ratio;
    syncKind = kind;
    syncAmount = amount;
    return 1;
}

int es_sound_active(void) {
    return 0;
}

void es_sound_stop(void) {
    ++stopCount;
}

void es_sound_file(const char *, int) {}

int es_battery(double *v, double *a) {
    *v = 7.65;
    *a = .32;
    return 1;
}

void es_sensor_invalidate(int) {}

int studio_screen_present(const unsigned char *bytes, size_t size) {
    capturedFrame.assign(bytes, bytes + size);
    return 0;
}

int es_sensor_extra(int, const char *type, const char *mode, int address, int reg, int, const char *, int,
                    const char *, int channel, double *out, int) {
    extraType = type;
    extraMode = mode;
    extraAddress = address;
    extraRegister = reg;
    extraChannel = channel;
    out[0] = 123;
    out[1] = 456;
    return 2;
}

const char *es_sensor_extra_error(void) {
    return "fixture failure";
}
}

namespace {
void lifecycleCase(int mode, const char *message) {
    int pipefd[2];
    check(::pipe(pipefd) == 0, "lifecycle event pipe created");
    const auto child = ::fork();
    check(child >= 0, "lifecycle subprocess started");
    if (child == 0) {
        ::close(pipefd[0]);
        lifecycleEvents = pipefd[1];
        physicalButtons = 0;
        try {
            ev3studio::detail::StartBrickRuntimeGuard();
            if (hardwareInitCount.load() != 0)
                ::_exit(70);
            if (mode == 0) {
                // Synthetic Back is a user input event, not a physical emergency stop.
                ev3studio::detail::Request("button_generate", {"32", "1"});
                pause(40);
                if (ev3studio::detail::Request("buttons", {}) != "32")
                    ::_exit(71);
                if (emergencyBrakeCount.load() != 0)
                    ::_exit(72);
                ev3studio::detail::Request("button_generate", {"32", "0"});
                physicalButtons = 1;
                pause(30);
                if (ev3studio::detail::Request("button_press_count", {"1", "0"}) != "1" ||
                    ev3studio::detail::Request("button_press_count", {"1", "0"}) != "1")
                    ::_exit(75);
                physicalButtons = 0;
                ev3studio::detail::StopBrickRuntimeGuard();
                physicalButtons = 32;
                pause(30);
                if (emergencyBrakeCount.load() != 0)
                    ::_exit(73);
                event('N');
                ::_exit(0);
            }
            if (mode >= 2)
                ev3studio::detail::Request("motor", {"A", "50"});
            if (mode == 3)
                shutdownBlocked.store(true);
            if (mode == 2 || mode == 3)
                ::raise(SIGTERM);
            else if (mode == 4)
                ::raise(SIGINT);
            else
                physicalButtons = 32;
            // Represents a user's uncooperative main loop with no API/cancellation calls.
            for (;;)
                pause(5);
        } catch (...) {
            ::_exit(74);
        }
    }
    ::close(pipefd[1]);
    const auto started = std::chrono::steady_clock::now();
    int status = 0;
    bool ended = false;
    while (std::chrono::steady_clock::now() - started < std::chrono::seconds(1)) {
        if (::waitpid(child, &status, WNOHANG) == child) {
            ended = true;
            break;
        }
        pause(5);
    }
    if (!ended) {
        ::kill(child, SIGKILL);
        ::waitpid(child, &status, 0);
    }
    std::string events;
    char buffer[128];
    ssize_t count;
    while ((count = ::read(pipefd[0], buffer, sizeof(buffer))) > 0)
        events.append(buffer, std::size_t(count));
    ::close(pipefd[0]);
    check(ended, message);
    check(WIFEXITED(status), "lifecycle exits normally rather than crashing");
    const int expected = (mode == 2 || mode == 3) ? 128 + SIGTERM : mode == 4 ? 128 + SIGINT : 0;
    check(WEXITSTATUS(status) == expected, "lifecycle preserves Back/signal exit reason");
    check(!events.empty() && events[0] == 'I', "button-only guard initializes before hardware");
    if (mode == 0)
        check(events.find('N') != std::string::npos && events.find('S') == std::string::npos,
              "normal guard stop joins without running Shutdown");
    else {
        check(events.find('S') != std::string::npos, "watchdog requests graceful runtime Shutdown");
        if (mode == 1)
            check(events.find('H') == std::string::npos && events.find('B') == std::string::npos,
                  "CPU-only Back never initializes motor drivers");
        else
            check(events.find('B') < events.find('S') && events.back() == 'B',
                  "physical motor brake precedes Shutdown and is repeated before exit");
    }
}
} // namespace

int main() {
    using ev3studio::detail::Request;
    try {
        // Fork before the ordinary backend tests start their sampler/audio threads.
        lifecycleCase(0, "stopped guard does not retain a live watcher");
        lifecycleCase(1, "physical Back stops an API-free main loop");
        lifecycleCase(2, "SIGTERM stops and brakes the owned native process");
        lifecycleCase(3, "blocked cleanup is bounded below one second");
        lifecycleCase(4, "SIGINT is handled outside the signal context");
        config = {{"motor.A.type", "medium"}, {"motor.B.type", "large"},     {"motor.B.reverse", "1"},
                  {"motor.D.type", "none"},   {"sensor.1.type", "color"},    {"sensor.1.mode", "rgbRaw"},
                  {"sensor.2.type", "gyro"},  {"sensor.2.zeroAtStart", "1"}, {"sensor.2.offset", "12"},
                  {"sensor.3.type", "ir"},    {"sensor.4.type", "touch"},    {"sensor.4.debounceMs", "20"}};
        check(Request("motor_reverse_get", {"B"}) == "1", "configured motor reverse loaded");
        Request("motor_speed_percent", {"B", "30"});
        check(lastKind == 1 && lastPower == -30 && lastReverse == 0,
              "regular reverse changes raw direction without persistent driver polarity");
        Request("motor_degrees", {"B", "30", "90", "1"});
        check(lastKind == 2 && lastDegrees == -90 && Request("motor_target_get", {"B"}) == "-90",
              "relative target respects reversal");
        Request("motor_target", {"B", "100", "30", "1"});
        check(lastDegrees == 190 && Request("encoder", {"B"}) == "100",
              "absolute target uses raw encoder coordinates");
        Request("motor_target", {"B", "100", "30", "1"});
        check(lastKind == 3, "same absolute target stops instead of starting infinite step zero");
        Request("motor_degrees", {"A", "30", "0", "1"});
        check(lastKind == 3, "relative zero angle stops");
        Request("motor_degrees", {"A", "0", "360", "1"});
        check(lastKind == 3, "zero-speed target stops");
        rejects([&] { Request("motor_target", {"A", "1e20", "30", "1"}); },
                "absolute target overflow rejected");
        Request("motor_brake_set", {"A", "0"});
        check(Request("motor_brake_get", {"A"}) == "0", "persistent brake setting roundtrips");
        rejects([&] { Request("motor_speed_percent", {"D", "20"}); }, "disconnected motor rejects movement");
        Request("motor_stop", {"D", "1"});
        check(lastKind == 3, "disconnected motor stop stays harmless");
        Request("motor_speed", {"A", "750"});
        check(lastPower == 50, "legacy degrees-per-second respects Medium nominal scale");
        encoder[0] = 0;
        rateStart = std::chrono::steady_clock::now();
        measuredRate = 1200;
        const double speed = std::stod(Request("motor_actual_speed", {"A"}));
        measuredRate = 0;
        check(speed > 1100 && speed < 1300,
              "actual speed measured from encoder/time rather than nominal PWM");
        Request("motor_sync", {"A", "B", "50", "40", "encoder", "360"});
        check(syncA == 0 && syncB == 1 && syncKind == 2 && syncRatio == 50 && syncAmount == 360,
              "synchronized relative movement dispatched");
        Request("motor_sync", {"A", "B", "0", "40", "time", "0"});
        check(lastKind == 3, "zero-duration synchronized movement stops");
        rejects([&] { Request("motor_sync", {"A", "A", "0", "40", "continuous", "0"}); },
                "sync requires distinct ports");
        check(Request("sensor_mode", {"1"}) == "rgbRaw", "configured per-type sensor mode loaded");
        Request("sensor_mode_set", {"1", "ambient"});
        check(Request("sensor_mode", {"1"}) == "ambient", "mode setting roundtrips");
        rejects([&] { Request("sensor_mode_set", {"1", "angle"}); }, "wrong sensor mode rejected");
        check(Request("sensor_values", {"1"}) == "123,456" && extraType == "color" && extraMode == "ambient",
              "generic read uses project type/mode");
        rejects([&] { Request("color_reflected", {"2"}); },
                "specific read rejects wrong configured sensor type");
        check(Request("gyro_angle", {"2"}) == "12", "project gyro zero and offset apply to physical reads");
        Request("gyro_reset", {"2"});
        check(Request("gyro_angle", {"2"}) == "0", "runtime gyro reset replaces project zero");
        Request("ir_remote_advanced", {"3", "1"});
        check(extraType == "ir" && extraMode == "remoteAdvanced" && extraChannel == 1,
              "IR Advanced selects actual mode and channel");
        std::string frame(5888, '0');
        frame[0] = '1';
        Request("screen_frame", {frame});
        check(capturedFrame.size() == 2944 && capturedFrame[0] == 0x10,
              "packed screen frame reaches physical bridge");
        rejects([&] { Request("screen_frame", {"xyz"}); }, "short framebuffer rejected");
        frame[1] = 'z';
        rejects([&] { Request("screen_frame", {frame}); }, "nonhex framebuffer rejected");
        check(std::abs(std::stod(Request("battery_voltage")) - 7.65) < 1e-9 &&
                  std::abs(std::stod(Request("battery_current")) - .32) < 1e-9,
              "battery uses hardware boundary readings");
        rejects([&] { Request("power_timer"); }, "unsupported live firmware sleep timer fails explicitly");
        Request("sound_volume_set", {"72"});
        check(Request("sound_volume") == "72", "sound volume state roundtrips");
        Request("tone", {"440", "25", "72"});
        check(Request("sound_active") == "1", "tone lifetime visible");
        pause(40);
        check(Request("sound_active") == "0", "tone lifetime expires");
        Request("tone", {"440", "0", "72"});
        check(Request("sound_active") == "0", "zero-duration tone cannot become infinite hardware tone");
        Request("led", {"9"});
        check(lastKind == 109, "pulse LED pattern supported");
        pause(30);
        physicalButtons = 1;
        pause(35);
        physicalButtons = 0;
        pause(35);
        check(Request("button_press_count", {"1", "0"}) == "1" &&
                  Request("button_release_count", {"1", "0"}) == "1",
              "background button sampler captures edges between queries");
        Request("button_clear");
        check(Request("button_press_count", {"1", "0"}) == "0", "button event clear resets counts");
        Request("button_generate", {"2", "1"});
        check(Request("buttons") == "2", "generated button press visible");
        Request("button_generate", {"2", "0"});
        check(Request("button_release_count", {"2", "0"}) == "1", "generated release recorded");
        touch[3] = true;
        pause(50);
        touch[3] = false;
        pause(50);
        check(Request("touch_bumps", {"4"}) == "1", "background sampler counts full touch cycle");
        touch[3] = true;
        pause(3);
        touch[3] = false;
        pause(45);
        check(Request("touch_bumps", {"4"}) == "1", "short touch bounce rejected");
        touch[3] = true;
        pause(50);
        Request("touch_bumps_reset", {"4"});
        touch[3] = false;
        pause(50);
        check(Request("touch_bumps", {"4"}) == "0", "reset while held cannot count stale release");
        char audioPath[] = "/tmp/ev3-backend-audio-XXXXXX";
        int temporary = ::mkstemp(audioPath);
        check(temporary >= 0, "temporary audio fixture created");
        ::close(temporary);
        auto saveAudio = [&](const std::vector<unsigned char> &data) {
            std::ofstream file(audioPath, std::ios::binary | std::ios::trunc);
            file.write(reinterpret_cast<const char *>(data.data()), data.size());
            if (!file)
                throw std::runtime_error("Cannot write audio fixture");
        };
        auto wave = [](const std::vector<unsigned char> &samples, int bits) {
            std::vector<unsigned char> data(44 + samples.size(), 0);
            auto put16 = [&](int at, unsigned n) {
                data[at] = n & 255;
                data[at + 1] = n >> 8;
            };
            auto put32 = [&](int at, unsigned n) {
                put16(at, n & 65535);
                put16(at + 2, n >> 16);
            };
            std::memcpy(data.data(), "RIFF", 4);
            put32(4, data.size() - 8);
            std::memcpy(data.data() + 8, "WAVEfmt ", 8);
            put32(16, 16);
            put16(20, 1);
            put16(22, 1);
            put32(24, 8000);
            put32(28, 8000 * bits / 8);
            put16(32, bits / 8);
            put16(34, bits);
            std::memcpy(data.data() + 36, "data", 4);
            put32(40, samples.size());
            std::copy(samples.begin(), samples.end(), data.begin() + 44);
            return data;
        };
        auto wav = wave({0, 127, 128, 255}, 8);
        saveAudio(wav);
        check(ev3studio::detail::LoadAudioSamples(audioPath) ==
                  std::vector<unsigned char>({0, 127, 128, 255}),
              "unsigned PCM samples preserved");
        wav = wave({0, 128, 0, 0, 255, 127}, 16);
        saveAudio(wav);
        check(ev3studio::detail::LoadAudioSamples(audioPath) == std::vector<unsigned char>({0, 128, 255}),
              "signed 16-bit PCM converted without wraparound");
        wav[22] = 2;
        saveAudio(wav);
        rejects([&] { ev3studio::detail::LoadAudioSamples(audioPath); },
                "stereo WAV fails explicitly before hardware playback");
        wav = wave({0, 127}, 8);
        wav.pop_back();
        saveAudio(wav);
        rejects([&] { ev3studio::detail::LoadAudioSamples(audioPath); }, "truncated WAV data rejected");
        saveAudio({1, 0, 0, 3, 0x1f, 0x40, 0, 0, 0, 127, 255});
        check(ev3studio::detail::LoadAudioSamples(audioPath) == std::vector<unsigned char>({0, 127, 255}),
              "raw RSF samples decoded");
        saveAudio({1, 1, 0, 1, 0x1f, 0x40, 0, 0, 0});
        rejects([&] { ev3studio::detail::LoadAudioSamples(audioPath); },
                "unsupported ADPCM RSF raises useful error");
        ::unlink(audioPath);
        std::cout << checks << " physical backend checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "Physical backend check failed: " << e.what() << '\n';
        return 1;
    }
}
