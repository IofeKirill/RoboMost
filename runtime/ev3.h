#pragma once
// EV3 Studio student API. This header is injected by the IDE during compilation.
#include <atomic>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <type_traits>

enum MotorPort { A = 0, B = 1, C = 2, D = 3
#ifndef EV3STUDIO_BRICK
    , E = 4, F = 5
#endif
};

// SPIKE's six shared sockets use A..F for motors and IN1..IN6 for
// sensor calls. The transport keeps its numeric sensor-port representation.
enum SensorPort { S1 = 1, S2 = 2, S3 = 3, S4 = 4,
                  IN1 = S1, IN2 = S2, IN3 = S3, IN4 = S4
#ifndef EV3STUDIO_BRICK
    , S5 = 5, S6 = 6, IN5 = S5, IN6 = S6
#endif
};

enum BrickButton { Up = 1, Enter = 2, Down = 4, Right = 8, Left = 16, Back = 32 };

enum LEDColor {
    Off = 0,
    Green = 1,
    Red = 2,
    Orange = 3,
    GreenFlash = 4,
    RedFlash = 5,
    OrangeFlash = 6,
    GreenPulse = 7,
    RedPulse = 8,
    OrangePulse = 9
};

enum ColorID {
    NoColor = 0,
    Black = 1,
    Blue = 2,
    GreenColor = 3,
    Yellow = 4,
    RedColor = 5,
    White = 6,
    Brown = 7
};

struct RGB {
    int red = 0, green = 0, blue = 0, background = 0;
};

struct RawReflection {
    int light = 0, background = 0;
};

struct HSV {
    double hue = 0, saturation = 0, value = 0;
};

struct GyroReading {
    double angle = 0, rate = 0;
};

struct IRBeacon {
    int heading = 0, distance = 128;
    bool detected = false;
};
enum class ColorSensorMode { Reflected = 0, Ambient = 1, Color = 2, ReflectedRaw = 3, RGBRaw = 4 };

namespace ev3studio {
namespace detail {
#ifdef EV3STUDIO_BRICK
inline constexpr int MotorPortCapacity = 4, SensorPortCapacity = 4;
#else
inline constexpr int MotorPortCapacity = 6, SensorPortCapacity = 6;
#endif
struct TaskState;
std::string Request(const std::string &operation, const std::initializer_list<std::string> &arguments = {});
void CheckCancelled();
void Shutdown() noexcept;
// Reports an unobserved named-task error, including errors produced during shutdown.
void RethrowTaskFailures();
std::string Number(double value);
} // namespace detail
} // namespace ev3studio

void SetMotorPower(MotorPort port, double percent); // unregulated, -100..100
void SetMotorPower(std::initializer_list<MotorPort> ports, double percent);
void SetMotorPower(MotorPort first, MotorPort second, double percent);
inline void SetMotorPower(MotorPort a, MotorPort b, MotorPort c, double percent) {
    SetMotorPower({a, b, c}, percent);
}
inline void SetMotorPower(MotorPort a, MotorPort b, MotorPort c, MotorPort d, double percent) {
    SetMotorPower({a, b, c, d}, percent);
}
void SetMotorSpeed(MotorPort port, double percent); // regulated, -100..100
void SetMotorSpeed(std::initializer_list<MotorPort> ports, double percent);
void SetMotorSpeed(MotorPort first, MotorPort second, double percent);
void SetMotorSpeedPair(MotorPort first, double firstPercent, MotorPort second, double secondPercent);
inline void SetMotorSpeed(MotorPort a, MotorPort b, MotorPort c, double percent) {
    SetMotorSpeed({a, b, c}, percent);
}
inline void SetMotorSpeed(MotorPort a, MotorPort b, MotorPort c, MotorPort d, double percent) {
    SetMotorSpeed({a, b, c, d}, percent);
}
void SetMotorDegrees(MotorPort port, double speed, double degrees, bool brake = true, bool wait = true);
void SetMotorDegrees(std::initializer_list<MotorPort> ports, double speed, double degrees,
                     bool brake = true, bool wait = true);
void SetMotorDegrees(MotorPort first, MotorPort second, double speed, double degrees, bool brake = true,
                     bool wait = true);
inline void SetMotorDegrees(MotorPort a, MotorPort b, MotorPort c, double speed, double degrees,
                            bool brake = true, bool wait = true) {
    SetMotorDegrees({a, b, c}, speed, degrees, brake, wait);
}
inline void SetMotorDegrees(MotorPort a, MotorPort b, MotorPort c, MotorPort d, double speed,
                            double degrees, bool brake = true, bool wait = true) {
    SetMotorDegrees({a, b, c, d}, speed, degrees, brake, wait);
}
void SetMotorTime(MotorPort port, double speed, int milliseconds, bool brake = true);
void SetMotorTime(std::initializer_list<MotorPort> ports, double speed, int milliseconds, bool brake = true);
void SetMotorTime(MotorPort first, MotorPort second, double speed, int milliseconds, bool brake = true);
inline void SetMotorTime(MotorPort a, MotorPort b, MotorPort c, double speed, int milliseconds,
                         bool brake = true) {
    SetMotorTime({a, b, c}, speed, milliseconds, brake);
}
inline void SetMotorTime(MotorPort a, MotorPort b, MotorPort c, MotorPort d, double speed,
                         int milliseconds, bool brake = true) {
    SetMotorTime({a, b, c, d}, speed, milliseconds, brake);
}
bool IsMotorBusy(MotorPort port);
double GetMotorEncoder(MotorPort port);
void ResetMotorEncoder(MotorPort port);
double GetMotorSpeed(MotorPort port); // measured encoder degrees/second
double GetMotorPower(MotorPort port); // last requested power/speed percentage
int GetColorReflected(SensorPort port);
int GetColorAmbient(SensorPort port);
int GetColor(SensorPort port);
RawReflection GetColorReflectionRaw(SensorPort port);
RGB GetColorRGBRaw(SensorPort port);
HSV GetColorHSV(SensorPort port); // H: degrees; S,V: 0..100; derived from calibrated raw RGB
double GetColorHue(SensorPort port);
double GetColorSaturation(SensorPort port);
double GetColorValue(SensorPort port);
void SetColorCalibration(SensorPort port, const RGB &black, const RGB &white);
void ResetColorCalibration(SensorPort port); // default black=0, white=1020 per channel
void SetColorSensorMode(SensorPort port, ColorSensorMode mode);
ColorSensorMode GetColorSensorMode(SensorPort port);
double GetUltrasonicDistance(SensorPort port); // centimetres
double GetUltrasonicDistanceInches(SensorPort port);
double GetUltrasonicSingleDistance(SensorPort port); // each call triggers a ping
double GetUltrasonicSingleDistanceInches(SensorPort port);
bool GetUltrasonicListen(SensorPort port);
bool GetTouch(SensorPort port);
double GetGyroAngle(SensorPort port);
double GetGyroRate(SensorPort port);
GyroReading GetGyroAngleAndRate(SensorPort port);
int GetIRProximity(SensorPort port);
IRBeacon GetIRBeacon(SensorPort port, int channel = 1); // channel 1..4
int GetIRRemote(SensorPort port, int channel = 1);      // firmware button code 0..11

// Compatibility names retained for existing projects.
void Motor(MotorPort port, double power);
void MotorSpeed(MotorPort port, double degreesPerSecond);
void MotorDegrees(MotorPort port, double power, double degrees, bool brake = true, bool wait = true);
void MotorTime(MotorPort port, double power, int milliseconds, bool brake = true);
void StopMotor(MotorPort port);
void StopMotor(MotorPort port, bool brake);
void StopMotor(std::initializer_list<MotorPort> ports);
void StopMotor(std::initializer_list<MotorPort> ports, bool brake);
void StopMotor(MotorPort first, MotorPort second);
void StopMotor(MotorPort first, MotorPort second, bool brake);
inline void StopMotor(MotorPort a, MotorPort b, MotorPort c) { StopMotor({a, b, c}); }
inline void StopMotor(MotorPort a, MotorPort b, MotorPort c, bool brake) { StopMotor({a, b, c}, brake); }
inline void StopMotor(MotorPort a, MotorPort b, MotorPort c, MotorPort d) { StopMotor({a, b, c, d}); }
inline void StopMotor(MotorPort a, MotorPort b, MotorPort c, MotorPort d, bool brake) {
    StopMotor({a, b, c, d}, brake);
}
void StopAllMotors();
void StopAllMotors(bool brake);
bool MotorBusy(MotorPort port);
double Encoder(MotorPort port);
void ResetEncoder(MotorPort port);
int ReadColorLight(SensorPort port);
int ReadAmbientLight(SensorPort port);
int ReadColor(SensorPort port);
RGB ReadRGB(SensorPort port);
double ReadUltrasonic(SensorPort port); // centimetres
bool ReadTouch(SensorPort port);
double ReadGyro(SensorPort port); // degrees
void ResetGyro(SensorPort port);
double ReadGyroRate(SensorPort port); // degrees/second
int ReadIR(SensorPort port);          // proximity, 0..100
std::int64_t Time();                  // milliseconds since runtime launch
void Wait(int milliseconds);
void ClearScreen();
void ScreenText(int x, int y, const std::string &text);
bool ButtonPressed(BrickButton button);
void SetLED(LEDColor color);
void PlayTone(int frequency, int milliseconds, int volume = -1);

// Names are local mailboxes; peer is another robot's numeric id in the model,
// or its Bluetooth name/address on a physical brick. See PROTOCOL.md.
void ConnectRobot(const std::string &peer);

inline void WaitForRobot() {
    ConnectRobot("*");
}

void SendMessage(const std::string &mailbox, const std::string &value);
void SendMessage(const std::string &mailbox, double value);
void SendMessage(const std::string &mailbox, bool value);

inline void SendMessage(const std::string &mailbox, const char *value) {
    SendMessage(mailbox, std::string(value ? value : ""));
}

template <class T, typename std::enable_if<std::is_arithmetic<T>::value && !std::is_same<T, bool>::value &&
                                               !std::is_same<T, double>::value,
                                           int>::type = 0>
void SendMessage(const std::string &mailbox, T value) {
    SendMessage(mailbox, double(value));
}

bool MessageAvailable(const std::string &mailbox);
std::string ReadMessage(const std::string &mailbox);
double ReadNumber(const std::string &mailbox);
bool ReadBoolean(const std::string &mailbox);

class Task {
  public:
    Task() = default;

    bool Valid() const {
        return bool(state_);
    }

  private:
    explicit Task(ev3studio::detail::TaskState *state) : state_(state) {}

    ev3studio::detail::TaskState *state_ = nullptr;
    friend Task StartTask(std::function<void()> function);
    friend void StopTask(const Task &task);
    friend void WaitTask(const Task &task);
    friend bool TaskRunning(const Task &task);
    friend Task startTask(void (*function)());
    friend void startTask(std::initializer_list<void (*)()> functions);
};

Task StartTask(std::function<void()> function);
void StopTask(const Task &task); // cooperative cancellation; never kills a C++ thread
void WaitTask(const Task &task);
bool TaskRunning(const Task &task);
bool TaskShouldStop();

// Student-facing named tasks: one active invocation for each task function.
// Starting an already running task is a no-op. A stopped or completed task may restart.
Task startTask(void (*function)());
// Multiple block start hats are published together before any new hat runs.
void startTask(std::initializer_list<void (*)()> functions);
Task taskHandle(void (*function)()); // compatibility for saved handle-based blocks
void stopTask(void (*function)()); // waits for cooperative cancellation; self-stop exits this task
void waitTask(void (*function)());
bool taskRunning(void (*function)());

template <class T> class SharedValue {
  public:
    SharedValue() noexcept : value_(T{}) {}

    explicit SharedValue(T value) noexcept : value_(value) {}

    SharedValue(const SharedValue &) = delete;
    SharedValue &operator=(const SharedValue &) = delete;

    T Get() const noexcept {
        return value_.load();
    }

    void Set(T value) noexcept {
        value_.store(value);
    }

    operator T() const noexcept {
        return Get();
    }

    SharedValue &operator=(T value) noexcept {
        Set(value);
        return *this;
    }

  private:
    std::atomic<T> value_;
};

template <class T> void Print(const T &value) {
    std::cout << value << std::endl;
}

inline void Print() {
    std::cout << std::endl;
}

template <class T> void Watch(const std::string &name, const T &value) {
    std::ostringstream stream;
    stream << value;
    ev3studio::detail::Request("watch", {name, stream.str()});
}

#include "extra_api.h"
#include "sensor_api.h"
#include "screen_api.h"
