#include "blocks_runtime.h"
#include "device_config.h"
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(bool value, const char *message) {
    if (!value) throw std::runtime_error(message);
}
template<class Action> void rejects(Action action) {
    bool rejected = false;
    try { action(); } catch (const std::invalid_argument &) { rejected = true; }
    check(rejected, "Out-of-profile port was not rejected before transport");
}
#ifdef EV3STUDIO_BRICK
std::vector<std::vector<std::string>> requests;
#endif
}

int ev3_user_main() {
    using namespace ev3studio::detail;
    const auto controller = DeviceSetting("controller", "EV3");
#ifdef EV3STUDIO_BRICK
    const int motors = 4, sensors = 4;
    static_assert(MotorPortCapacity == 4 && SensorPortCapacity == 4, "Physical EV3 port capacity changed");
    rejects([] { Motor(static_cast<MotorPort>(4), 20); });
    rejects([] { GetColorHSV(static_cast<SensorPort>(5)); });
    bool invalid = false;
    try { RoboMost::MotorPortValue(4); } catch (const std::out_of_range &) { invalid = true; }
    check(invalid, "Block conversion accepted fifth physical EV3 output");
#else
    const int motors = controller == "SPIKE" ? 6 : controller == "NXT" ? 3 : 4;
    const int sensors = controller == "SPIKE" ? 6 : 4;
    static_assert(E == 4 && F == 5 && IN1 == S1 && IN6 == S6, "Shared-port enum mapping changed");
    static_assert(MotorPortCapacity == 6 && SensorPortCapacity == 6, "Host does not support six ports");
    check(RoboMost::MotorPortValue(5) == F && RoboMost::SensorPortValue(6) == IN6,
          "Dynamic block conversion lost a shared port");
    if (controller == "SPIKE") {
        SetMotorSpeed(E, 25);
        SetMotorPower(F, 30);
        SetColorCalibration(IN5, {10, 20, 30, 0}, {1010, 1020, 1030, 0});
        check(std::abs(GetColorHSV(IN5).value - 0) < .00001, "Fifth-port calibration did not persist");
    }
#endif
    check(MotorPortCount() == motors && SensorPortCount() == sensors, "Controller port counts differ");
    const auto motor = static_cast<MotorPort>(motors - 1);
    const auto sensor = static_cast<SensorPort>(sensors);
    SetMotorSpeed(motor, 50);
    SetMotorTarget(motor, 90, 40, false);
    SetMotorSync(A, motor, 0, 35);
    check(!MotorBrakeSetting(motors - 1), "Last-port project brake setting was not loaded");
    SetMotorBrakeMode(motor, true);
    check(MotorBrakeSetting(motors - 1), "Last-port brake update did not persist");
    SetMotorBrakeMode(motor, false);
    check(!MotorBrakeSetting(motors - 1), "Last-port brake reset did not persist");
    StopMotor(motor);
    check(GetMotorEncoder(motor) == 123, "Last motor encoder query failed");
    SetColorCalibration(sensor, {0, 0, 0, 0}, {10, 20, 30, 0});
    check(std::abs(GetColorHSV(sensor).value - 100) < .00001, "Last-port HSV calibration failed");
    ResetColorCalibration(sensor);
    SetSensorMode(sensor, "RGBRaw");
    check(GetSensorValues(sensor) == std::vector<double>({1, 2}), "Generic last-port sensor query failed");
    if (controller == "EV3") {
        SetMotorTime(B, C, 25, 1, false);
        SetMotorDegrees(B, C, 40, 90, true, true);
        StopMotor(B, C);
        SetMotorTime(A, B, C, D, 26, 1, true);
        SetMotorDegrees(A, B, C, D, 45, 180);
        SetMotorPower(A, C, D, 42);
        SetMotorSpeed(A, C, D, 43);
        StopMotor(A, C, D);
        rejects([] { SetMotorSpeed(B, B, 20); });
        rejects([] { SetMotorPower(A, B, C, A, 20); });
    }
    rejects([&] { SetMotorSpeed(static_cast<MotorPort>(motors), 20); });
    rejects([&] { SetMotorTarget(static_cast<MotorPort>(motors), 90, 30, false); });
    rejects([&] { GetColorHSV(static_cast<SensorPort>(sensors + 1)); });
    rejects([&] { GetSensorValues(static_cast<SensorPort>(sensors + 1)); });
    StopAllMotors(false);
    Print(std::string("PORT_PROFILE_OK ") + std::to_string(motors) + " " + std::to_string(sensors));
    return 0;
}

#ifdef EV3STUDIO_BRICK
namespace ev3studio { namespace detail {
std::string Request(const std::string &operation, const std::initializer_list<std::string> &arguments) {
    requests.emplace_back(std::vector<std::string>{operation});
    requests.back().insert(requests.back().end(), arguments);
    if (operation == "color_rgb_raw") return "10,20,30,0";
    if (operation == "encoder") return "123";
    if (operation == "sensor_values") return "1,2";
    if (operation == "motor_busy") return "0";
    return "";
}
}}
int main() {
    try {
        ev3_user_main();
        for (const auto &row : requests)
            if (row[0] == "motor" || row[0] == "motor_stop" || row[0] == "motor_target")
                check(row[1] >= "A" && row[1] <= "D", "Fifth port reached physical transport");
        return 0;
    } catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 1; }
}
#endif
