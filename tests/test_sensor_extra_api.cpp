#include "sensor_api.h"
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
int checks = 0;
std::string reply;
std::string operation;
std::vector<std::string> arguments;

void check(bool value, const char *message) {
    ++checks;
    if (!value)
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
} // namespace

namespace ev3studio {
namespace detail {
std::string Request(const std::string &op, const std::initializer_list<std::string> &args) {
    operation = op;
    arguments.assign(args);
    return reply;
}
} // namespace detail
} // namespace ev3studio

int main() {
    try {
        reply = "1,-2.5,3.75";
        auto values = GetSensorValues(S3);
        check(values.size() == 3 && values[0] == 1 && values[1] == -2.5 && values[2] == 3.75,
              "all signed/fractional channels preserved");
        check(operation == "sensor_values" && arguments == std::vector<std::string>{"3"},
              "generic query routes actual requested port");
        check(GetSensorValue(S3, 1) == -2.5, "indexed value selects correct channel");
        rejects([] { GetSensorValue(S3, -1); }, "negative value index rejected");
        rejects([] { GetSensorValue(S3, 3); }, "unavailable value index rejected");
        rejects([] { GetSensorValues(static_cast<SensorPort>(0)); }, "port zero rejected");
        rejects([] { GetSensorValues(static_cast<SensorPort>(5)); }, "port five rejected");
        for (const auto &bad :
             std::vector<std::string>{"", "abc", "1 garbage", "1 1e1000", "nan", "1 nan", "inf", "1.2oops"}) {
            reply = bad;
            rejects([] { GetSensorValues(S1); }, "malformed/nonfinite sensor data rejected");
        }
        reply = "1\t2;3";
        check(GetSensorValues(S1) == std::vector<double>({1, 2, 3}), "transport separators decoded");
        reply = std::string(65, '1');
        reply.clear();
        for (int i = 0; i < 33; ++i)
            reply += "1 ";
        rejects([] { GetSensorValues(S1); }, "oversized sensor vector rejected");
        reply = "";
        SetSensorMode(S2, "angleAndRate");
        check(operation == "sensor_mode_set" && arguments == std::vector<std::string>({"2", "angleAndRate"}),
              "mode setter forwards stable mode key");
        rejects([] { SetSensorMode(S1, ""); }, "empty mode rejected");
        rejects([] { SetSensorMode(S1, "angle\nrate"); }, "control characters in mode rejected");
        rejects([] { SetSensorMode(S1, std::string(65, 'a')); }, "oversized mode rejected");
        reply = "bump";
        check(GetSensorMode(S4) == "bump" && operation == "sensor_mode" && arguments[0] == "4",
              "mode read returns configured key");
        reply = "17";
        check(GetTouchBumps(S1) == 17 && operation == "touch_bumps", "bump counter forwarded");
        ResetTouchBumps(S1);
        check(operation == "touch_bumps_reset", "bump reset forwarded");
        reply = "497";
        check(GetIRRemoteAdvanced(S4) == std::vector<int>{497} && operation == "ir_remote_advanced" &&
                  arguments == std::vector<std::string>({"4", "1"}),
              "IR Advanced raw 16bit channel1 preserved");
        rejects([] { GetIRRemoteAdvanced(S4, 2); }, "unsupported IRadvanced remote channel rejected");
        reply = "65536";
        rejects([] { GetIRRemoteAdvanced(S4); }, "IRraw overflow rejected");
        reply = "-1";
        rejects([] { GetIRRemoteAdvanced(S4); }, "IRraw negative rejected");
        reply = "12.5";
        rejects([] { GetIRRemoteAdvanced(S4); }, "IRraw fractional rejected");
        std::cout << checks << " sensor API checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
