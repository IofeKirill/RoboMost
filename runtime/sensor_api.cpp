#include "sensor_api.h"
#include "device_config.h"
#include <cmath>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace {
std::string portArgument(SensorPort port) {
    const int value = static_cast<int>(port);
    const int count = ev3studio::detail::SensorPortCount();
    if (value < 1 || value > count)
        throw std::invalid_argument("Sensor port must be S1..S" + std::to_string(count));
    return std::to_string(value);
}

std::vector<double> parseValues(std::string text) {
    for (char &c : text)
        if (c == ',' || c == ';' || c == '\t')
            c = ' ';
    std::istringstream stream(text);
    stream.imbue(std::locale::classic());
    std::vector<double> values;
    std::string token;
    while (stream >> token) {
        std::istringstream number(token);
        number.imbue(std::locale::classic());
        double value = 0;
        if (!(number >> value) || !number.eof() || !std::isfinite(value))
            throw std::runtime_error("Sensor returned invalid or non-finite values");
        if (values.size() >= 32)
            throw std::runtime_error("Sensor returned more than 32 channels");
        values.push_back(value);
    }
    if (values.empty())
        throw std::runtime_error("Sensor returned no values");
    return values;
}
} // namespace

std::vector<double> GetSensorValues(SensorPort port) {
    return parseValues(ev3studio::detail::Request("sensor_values", {portArgument(port)}));
}

double GetSensorValue(SensorPort port, int index) {
    if (index < 0)
        throw std::out_of_range("Sensor value index must be non-negative");
    const auto values = GetSensorValues(port);
    if (static_cast<std::size_t>(index) >= values.size())
        throw std::out_of_range("Sensor value index exceeds the current mode's channels");
    return values[static_cast<std::size_t>(index)];
}

void SetSensorMode(SensorPort port, const std::string &mode) {
    if (mode.empty() || mode.size() > 64 ||
        mode.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") !=
            std::string::npos)
        throw std::invalid_argument("Sensor mode must be a mode key from the port settings");
    ev3studio::detail::Request("sensor_mode_set", {portArgument(port), mode});
}

std::string GetSensorMode(SensorPort port) {
    return ev3studio::detail::Request("sensor_mode", {portArgument(port)});
}

int GetTouchBumps(SensorPort port) {
    return std::stoi(ev3studio::detail::Request("touch_bumps", {portArgument(port)}));
}

void ResetTouchBumps(SensorPort port) {
    ev3studio::detail::Request("touch_bumps_reset", {portArgument(port)});
}

std::vector<int> GetIRRemoteAdvanced(SensorPort port, int channel) {
    if (channel != 1)
        throw std::invalid_argument("The EV3 IR Advanced mode supports remote channel 1 only");
    const auto data = parseValues(
        ev3studio::detail::Request("ir_remote_advanced", {portArgument(port), std::to_string(channel)}));
    std::vector<int> values;
    for (double value : data) {
        if (value < 0 || value > 65535 || std::floor(value) != value)
            throw std::runtime_error("IR Advanced returned an invalid raw 16-bit value");
        values.push_back(static_cast<int>(value));
    }
    return values;
}
