#include "device_config.h"
#include "ev3.h"
#include "platform.h"
#include "file_path.h"
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <array>

namespace ev3studio {
namespace detail {
namespace {
struct Settings {
    std::map<std::string, std::string> values;
    std::array<bool, MotorPortCapacity> brakes{};
    platform::Mutex mutex;

    Settings() {
        brakes.fill(true);
        const auto path = EnvironmentUtf8("EV3STUDIO_CONFIG");
        std::ifstream file(NativePathUtf8(path.empty() ? "studio-config.txt" : path));
        std::string line;
        while (std::getline(file, line)) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (line.empty() || line[0] == '#')
                continue;
            auto at = line.find('=');
            if (at != std::string::npos)
                values[line.substr(0, at)] = line.substr(at + 1);
        }
        for (int p = 0; p < MotorPortCapacity; ++p) {
            auto at = values.find("motor." + std::string(1, char('A' + p)) + ".brake");
            if (at != values.end())
                brakes[p] = at->second != "0";
        }
    }
};

Settings &settings() {
    static Settings s;
    return s;
}
} // namespace

std::string DeviceSetting(const std::string &key, const std::string &fallback) {
    auto &s = settings();
    auto it = s.values.find(key);
    return it == s.values.end() ? fallback : it->second;
}

int MotorPortCount() {
#ifdef EV3STUDIO_BRICK
    return 4;
#else
    const auto controller = DeviceSetting("controller", "EV3");
    return controller == "SPIKE" ? 6 : controller == "NXT" ? 3 : 4;
#endif
}

int SensorPortCount() {
#ifdef EV3STUDIO_BRICK
    return 4;
#else
    return DeviceSetting("controller", "EV3") == "SPIKE" ? 6 : 4;
#endif
}

bool MotorBrakeSetting(int port) {
    auto &s = settings();
    std::lock_guard<platform::Mutex> lock(s.mutex);
    return port >= 0 && port < MotorPortCount() ? s.brakes[port] : true;
}

void SetMotorBrakeSetting(int port, bool brake) {
    auto &s = settings();
    std::lock_guard<platform::Mutex> lock(s.mutex);
    if (port >= 0 && port < MotorPortCount())
        s.brakes[port] = brake;
}
} // namespace detail
} // namespace ev3studio
