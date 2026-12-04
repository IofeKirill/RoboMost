#include "ev3.h"
#include "platform.h"
#include "device_config.h"
#include "file_path.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif
namespace {
using ev3studio::detail::Number;
using ev3studio::detail::Request;

std::string port(MotorPort p) {
    const int count = ev3studio::detail::MotorPortCount();
    if (int(p) < 0 || int(p) >= count)
        throw std::invalid_argument("Motor port must be A.." + std::string(1, char('A' + count - 1)));
    return std::string(1, char('A' + int(p)));
}

std::string button(BrickButton p) {
    int n = int(p);
    if (n < 1 || n > 32 || (n & (n - 1)))
        throw std::invalid_argument("A single brick button is required");
    return std::to_string(n);
}

double read(const std::string &op, const std::initializer_list<std::string> &a = {}) {
    return std::stod(Request(op, a));
}

void pair(MotorPort a, MotorPort b, double ratio) {
    port(a);
    port(b);
    if (a == b || !std::isfinite(ratio) || ratio < -100 || ratio > 100)
        throw std::invalid_argument("Sync needs two different ports and ratio -100..100");
}

struct Tone {
    int hz, ms, volume;
};

struct Sounds {
    ev3studio::platform::Mutex mutex;
    std::deque<Tone> queue;
    Task worker;
    unsigned generation = 0;
    int volume = 50;
};

Sounds &sounds() {
    static Sounds s;
    return s;
}

void mkdirs(const std::string &path) {
    for (std::size_t i = 1; i < path.size(); ++i)
        if (path[i] == '/' || path[i] == '\\') {
#ifdef _WIN32
            _wmkdir(ev3studio::detail::WideUtf8(path.substr(0, i)).c_str());
#else
            ::mkdir(path.substr(0, i).c_str(), 0755);
#endif
        }
}

std::string join(const std::string &a, const std::string &b) {
    return a.empty() ? b : a + (a.back() == '/' || a.back() == '\\' ? "" : "/") + b;
}

bool absolute(const std::string &p) {
    return !p.empty() && (p[0] == '/' || p[0] == '\\' || (p.size() > 1 && p[1] == ':'));
}
} // namespace

void SetMotorTarget(MotorPort p, double position, double speed, bool wait) {
    Request("motor_target", {port(p), Number(position), Number(speed),
                             ev3studio::detail::MotorBrakeSetting(int(p)) ? "1" : "0"});
    if (wait)
        WaitUntilMotorStop(p);
}

double GetMotorTarget(MotorPort p) {
    return read("motor_target_get", {port(p)});
}

void SetMotorReversed(MotorPort p, bool value) {
    Request("motor_reverse_set", {port(p), value ? "1" : "0"});
}

bool GetMotorReversed(MotorPort p) {
    return read("motor_reverse_get", {port(p)}) != 0;
}

void SetMotorBrakeMode(MotorPort p, bool value) {
    Request("motor_brake_set", {port(p), value ? "1" : "0"});
    ev3studio::detail::SetMotorBrakeSetting(int(p), value);
}

bool GetMotorBrakeMode(MotorPort p) {
    return read("motor_brake_get", {port(p)}) != 0;
}

double GetMotorRPM(MotorPort p) {
    return GetMotorSpeed(p) / 6.;
}

void WaitUntilMotorStop(MotorPort p) {
    while (IsMotorBusy(p))
        Wait(2);
}

void SetMotorSync(MotorPort a, MotorPort b, double ratio, double speed) {
    pair(a, b, ratio);
    Request("motor_sync", {port(a), port(b), Number(ratio), Number(speed), "continuous", "0"});
}

void SetMotorSyncTime(MotorPort a, MotorPort b, double ratio, int ms, double speed) {
    pair(a, b, ratio);
    if (ms < 0)
        throw std::invalid_argument("Motor duration cannot be negative");
    if (ms == 0 || speed == 0) {
        StopMotor(a);
        StopMotor(b);
        return;
    }
    Request("motor_sync", {port(a), port(b), Number(ratio), Number(speed), "time", std::to_string(ms)});
    Wait(ms);
    StopMotor(a);
    StopMotor(b);
}

void SetMotorSyncEncoder(MotorPort a, MotorPort b, double ratio, double degrees, double speed, bool wait) {
    pair(a, b, ratio);
    if (degrees == 0 || speed == 0) {
        StopMotor(a);
        StopMotor(b);
        return;
    }
    Request("motor_sync", {port(a), port(b), Number(ratio), Number(speed), "encoder", Number(degrees)});
    if (wait) {
        while (IsMotorBusy(a) || IsMotorBusy(b))
            Wait(2);
    }
}

int GetButtonPressCount(BrickButton b, bool reset) {
    return int(read("button_press_count", {button(b), reset ? "1" : "0"}));
}

int GetButtonReleaseCount(BrickButton b, bool reset) {
    return int(read("button_release_count", {button(b), reset ? "1" : "0"}));
}

BrickButton WaitForButtonPress(int mask) {
    if (mask < 1 || mask > 63)
        throw std::invalid_argument("Button mask must be 1..63");
    for (;;) {
        int current = int(read("buttons")) & mask;
        if (current) {
            for (int bit = 1; bit <= 32; bit <<= 1)
                if (current & bit)
                    return BrickButton(bit);
        }
        Wait(5);
    }
}

void WaitForButtonRelease(BrickButton b) {
    button(b);
    while (ButtonPressed(b))
        Wait(5);
}

void ClearButtonEvents() {
    Request("button_clear");
}

void GenerateButtonPress(BrickButton b) {
    Request("button_generate", {button(b), "1"});
}

void GenerateButtonRelease(BrickButton b) {
    Request("button_generate", {button(b), "0"});
}

void SetSoundVolume(int value) {
    if (value < 0 || value > 100)
        throw std::invalid_argument("Volume must be 0..100");
    auto &s = sounds();
    std::lock_guard<ev3studio::platform::Mutex> lock(s.mutex);
    s.volume = value;
    Request("sound_volume_set", {std::to_string(value)});
}

int GetSoundVolume() {
    return int(read("sound_volume"));
}

void PlayImmediateTone(int hz, int ms, int volume) {
    StopSound();
    if (volume < 0)
        volume = GetSoundVolume();
    PlayTone(hz, ms, volume);
}

void QueueTone(int hz, int ms, int volume) {
    if (volume < 0)
        volume = GetSoundVolume();
    if (hz < 0 || hz > 10000 || (hz > 0 && hz < 250) || ms < 0 || ms > 60000 || volume < 0 || volume > 100)
        throw std::invalid_argument("Invalid tone");
    auto &s = sounds();
    std::lock_guard<ev3studio::platform::Mutex> lock(s.mutex);
    s.queue.push_back({hz, ms, volume});
    if (TaskRunning(s.worker))
        return;
    const unsigned generation = s.generation;
    s.worker = StartTask([generation] {
        for (;;) {
            Tone tone{};
            bool hasTone = false;
            {
                auto &s = sounds();
                std::lock_guard<ev3studio::platform::Mutex> lock(s.mutex);
                if (generation != s.generation)
                    return;
                if (!s.queue.empty()) {
                    tone = s.queue.front();
                    s.queue.pop_front();
                    hasTone = true;
                }
            }
            if (!hasTone) {
                Wait(5);
                continue;
            }
            while (IsSoundPlaying())
                Wait(2);
            PlayTone(tone.hz, tone.ms, tone.volume);
            Wait(tone.ms);
        }
    });
}

void StopSound() {
    auto &s = sounds();
    Task worker;
    {
        std::lock_guard<ev3studio::platform::Mutex> lock(s.mutex);
        ++s.generation;
        s.queue.clear();
        worker = s.worker;
        s.worker = Task{};
        if (TaskRunning(worker))
            StopTask(worker);
    }
    Request("sound_stop");
    if (worker.Valid())
        WaitTask(worker);
}

void ClearSounds() {
    StopSound();
}

bool IsSoundPlaying() {
    return read("sound_active") != 0;
}

void PlaySoundFile(const std::string &name, bool wait) {
    const auto path = RuntimeResourcePath(name);
    Request("sound_file", {path});
    if (wait)
        while (IsSoundPlaying())
            Wait(5);
}

double GetBatteryVoltage() {
    return read("battery_voltage");
}

double GetBatteryCurrent() {
    return read("battery_current");
}

int GetPowerDownTimer() {
    return int(read("power_timer"));
}

void SetPowerDownTimer(int minutes) {
    if (minutes < 0 || minutes > 120)
        throw std::invalid_argument("Power timer must be 0..120 minutes");
    Request("power_timer_set", {std::to_string(minutes)});
}

std::string RuntimeResourcePath(const std::string &name) {
    if (name.empty())
        throw std::invalid_argument("Resource path cannot be empty");
    if (absolute(name))
        return name;
    const auto base = ev3studio::detail::EnvironmentUtf8("EV3STUDIO_ASSET_DIR");
    if (!base.empty()) {
        auto p = join(base, name);
        if (FileExists(p))
            return p;
    }
    return name;
}

std::string FileDataPath(const std::string &name) {
    if (name.empty() || absolute(name) || name.find("..") != std::string::npos)
        throw std::invalid_argument("Data file name must be relative and contain no '..'");
    const auto base = ev3studio::detail::EnvironmentUtf8("EV3STUDIO_DATA_DIR");
    return join(base.empty() ? "data" : base, name);
}

bool FileExists(const std::string &path) {
    std::ifstream in(ev3studio::detail::NativePathUtf8(path), std::ios::binary);
    return bool(in);
}

std::string ReadTextFile(const std::string &path) {
    std::ifstream in(ev3studio::detail::NativePathUtf8(path), std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot read file: " + path);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void WriteTextFile(const std::string &path, const std::string &text, bool append) {
    mkdirs(path);
    std::ofstream out(ev3studio::detail::NativePathUtf8(path),
                      std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    if (!out || !(out << text))
        throw std::runtime_error("Cannot write file: " + path);
}

double DegreesToRadians(double value) {
    return value * 3.14159265358979323846 / 180.;
}

double RadiansToDegrees(double value) {
    return value * 180. / 3.14159265358979323846;
}

double SinDegrees(double value) {
    return std::sin(DegreesToRadians(value));
}

double CosDegrees(double value) {
    return std::cos(DegreesToRadians(value));
}

int Sign(double value) {
    return (value > 0) - (value < 0);
}

namespace ev3studio {
namespace detail {
int DefaultSoundVolume() {
    auto &s = sounds();
    std::lock_guard<platform::Mutex> lock(s.mutex);
    return s.volume;
}
} // namespace detail
} // namespace ev3studio
