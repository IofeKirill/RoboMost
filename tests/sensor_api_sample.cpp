#include "ev3.h"
#include <cmath>
#include <stdexcept>

namespace {
void Check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void Near(double actual, double expected, const char *message) {
    Check(std::abs(actual - expected) < 0.000001, message);
}

template <class F> void Invalid(F function) {
    bool caught = false;
    try {
        function();
    } catch (const std::invalid_argument &) {
        caught = true;
    }
    Check(caught, "Expected invalid_argument");
}

void CheckHSV(double hue, double saturation, double value) {
    const auto hsv = GetColorHSV(S1);
    Near(hsv.hue, hue, "HSV hue");
    Near(hsv.saturation, saturation, "HSV saturation");
    Near(hsv.value, value, "HSV value");
}
} // namespace

int ev3_user_main() {
    SetMotorPower(B, -25);
    Near(GetMotorPower(B), -25, "Requested motor power");
    SetMotorSpeed(C, 42);
    Near(GetMotorPower(C), 42, "Requested regulated percentage");
    Near(GetMotorSpeed(C), 441, "Nominal Large motor degrees per second");
    Near(GetMotorEncoder(B), 123, "Motor encoder");
    ResetMotorEncoder(B);
    SetMotorDegrees(C, 35, -90, false, true);
    Check(!IsMotorBusy(C), "Motor busy");
    SetMotorTime(B, -20, 10, false);
    StopMotor(A, false);
    StopAllMotors(false);

    SetColorSensorMode(S1, ColorSensorMode::RGBRaw);
    Check(GetColorSensorMode(S1) == ColorSensorMode::RGBRaw, "Explicit color mode");
    Check(GetColorReflected(S1) == 42, "Reflected light");
    Check(GetColorSensorMode(S1) == ColorSensorMode::Reflected, "Reflected mode selection");
    Check(GetColorAmbient(S1) == 17, "Ambient light");
    Check(GetColorSensorMode(S1) == ColorSensorMode::Ambient, "Ambient mode selection");
    Check(GetColor(S1) == RedColor, "Color identifier");
    Check(GetColorSensorMode(S1) == ColorSensorMode::Color, "Color identifier mode selection");
    const auto reflection = GetColorReflectionRaw(S1);
    Check(reflection.light == 317 && reflection.background == 701, "Raw reflection pair");
    Check(GetColorSensorMode(S1) == ColorSensorMode::ReflectedRaw, "Raw reflection mode selection");
    const auto rgb = GetColorRGBRaw(S1);
    Check(rgb.red == 73 && rgb.green == 211 && rgb.blue == 509 && rgb.background == 37,
          "Four independent raw RGB channels");
    Check(GetColorSensorMode(S1) == ColorSensorMode::RGBRaw, "Raw RGB mode selection");

    CheckHSV(0, 100, 100);   // Default-calibration red.
    CheckHSV(120, 100, 100); // Green.
    CheckHSV(240, 100, 100); // Blue.
    CheckHSV(300, 100, 100); // Negative intermediate hue wraps to 300 degrees.
    const RGB black{100, 200, 300, 99}, white{900, 1000, 1100, 150};
    SetColorCalibration(S1, black, white);
    CheckHSV(0, 0, 0);     // Calibrated black, including division-by-zero avoidance.
    CheckHSV(0, 0, 100);   // Calibrated white.
    CheckHSV(0, 0, 50);    // Calibrated grey.
    CheckHSV(0, 0, 0);     // All channels below black are clamped.
    CheckHSV(0, 100, 100); // Above-white red and below-black green are clamped.
    Near(GetColorHue(S1), 120, "Hue helper");
    Near(GetColorSaturation(S1), 100, "Saturation helper");
    Near(GetColorValue(S1), 50, "Value helper");
    Invalid([&] { SetColorCalibration(S1, black, {100, 1000, 1100}); });
    Invalid([&] { SetColorCalibration(S1, black, {900, 200, 1100}); });
    Invalid([&] { SetColorCalibration(S1, black, {900, 1000, 299}); });
    Invalid([] { SetColorCalibration(static_cast<SensorPort>(0), {}, {1, 1, 1}); });
    Invalid([] { SetColorSensorMode(S1, static_cast<ColorSensorMode>(5)); });
    ResetColorCalibration(S1);
    CheckHSV(0, 0, 50); // Restored default white=1020 rather than previous calibration.

    Near(GetUltrasonicDistance(S2), 31.75, "Ultrasonic centimetres");
    Near(GetUltrasonicDistanceInches(S2), 12.5, "Ultrasonic inches");
    Near(GetUltrasonicSingleDistance(S2), 40.64, "Single ping centimetres");
    Near(GetUltrasonicSingleDistanceInches(S2), 16, "Single ping inches");
    Check(GetUltrasonicListen(S2), "Ultrasonic listening");
    Check(GetTouch(S4), "Touch state");
    Near(GetGyroAngle(S3), 45, "Gyro angle");
    Near(GetGyroRate(S3), -12.5, "Gyro rate");
    auto gyro = GetGyroAngleAndRate(S3);
    Near(gyro.angle, 45, "Combined gyro angle");
    Near(gyro.rate, -12.5, "Combined gyro rate");
    ResetGyro(S3);
    gyro = GetGyroAngleAndRate(S3);
    Near(gyro.angle, 0, "Reset gyro angle");
    Near(gyro.rate, -12.5, "Reset preserves gyro rate");
    Check(GetIRProximity(S4) == 60, "IR proximity");
    const auto beacon = GetIRBeacon(S4);
    Check(beacon.detected && beacon.heading == -17 && beacon.distance == 63, "IR channel one beacon");
    const auto absent = GetIRBeacon(S4, 4);
    Check(!absent.detected && absent.heading == 0 && absent.distance == 128, "Missing beacon sentinel");
    Check(GetIRRemote(S4) == 9 && GetIRRemote(S4, 4) == 11, "IR remote channels");
    Invalid([] { GetIRBeacon(S4, 0); });
    Invalid([] { GetIRBeacon(S4, 5); });
    Invalid([] { GetIRRemote(S4, 0); });
    Invalid([] { GetIRRemote(S4, 5); });

    // Previous programs keep their old operation names and units.
    Motor(A, 15);
    MotorSpeed(A, 210);
    Near(Encoder(A), 123, "Legacy encoder");
    ResetEncoder(A);
    Check(ReadColorLight(S1) == 42 && ReadAmbientLight(S1) == 17 && ReadColor(S1) == RedColor,
          "Legacy color readings");
    const auto legacyRGB = ReadRGB(S1);
    Check(legacyRGB.red == 10 && legacyRGB.green == 20 && legacyRGB.blue == 30, "Legacy RGB response");
    Near(ReadUltrasonic(S2), 31.75, "Legacy ultrasonic");
    Check(ReadTouch(S4) && ReadIR(S4) == 60, "Legacy touch and IR");
    Near(ReadGyro(S3), 0, "Legacy gyro angle");
    Near(ReadGyroRate(S3), -12.5, "Legacy gyro rate");
    Print("sensor-api-ok");
    return 0;
}
