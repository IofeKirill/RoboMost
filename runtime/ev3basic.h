#pragma once

#include "ev3.h"
#include "extra_api.h"
#include "screen_api.h"
#include "sensor_api.h"
#include "device_config.h"

#include <algorithm>
#include <cmath>
#include <codecvt>
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <limits>
#include <locale>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace rm_basic {

struct EndProgram {};

enum class Error {
    InvalidRange, SmallStep, MotorPort, MissingMotor, SingleMotor, PairOfMotors,
    SensorPort, SensorMode, SensorIndex, SensorConfiguration, TextStyle, DivisionByZero,
    VectorSize, InvalidCharacter, InvalidLED, FileHandle, FileWrite, FileRead, InvalidNote, SensorUnknown, MailboxId
};

const char *errorText(Error code);

class Value {
public:
    using Elements = std::map<std::string, Value>;
    Value() = default;
    Value(double value) : number_(value) {}
    Value(int value) : Value(double(value)) {}
    Value(bool value) : Value(value ? "True" : "False") {}
    Value(const char *text) : Value(std::string(text)) {}
    Value(std::string text) : text_(std::move(text)), isText_(true) {}

    explicit Value(Elements elements) : array_(std::make_shared<Elements>(std::move(elements))) {}

    Value &at(const Value &index) {
        if (!array_) array_ = std::make_shared<Elements>();
        if (!array_.unique()) array_ = std::make_shared<Elements>(*array_);
        return (*array_)[index.text()];
    }

    Value element(const Value &index) const {
        if (!array_) return {};
        const auto item = array_->find(index.text());
        return item == array_->end() ? Value{} : item->second;
    }

    bool asNumber(double &result) const {
        if (array_) return false;
        if (!isText_) {
            result = number_;
            return true;
        }
        if (text_.empty()) return false;
        std::istringstream input(text_);
        input.imbue(std::locale::classic());
        input >> result;
        return !input.fail() && (input >> std::ws).eof();
    }

    double number() const {
        double result = 0;
        return asNumber(result) ? result : 0;
    }

    int integer() const {
        const double value = number();
        if (std::isnan(value)) return 0;
        return int(std::clamp(value, double(std::numeric_limits<int>::min()),
                             double(std::numeric_limits<int>::max())));
    }

    std::string text() const {
        if (array_) return {};
        if (isText_) return text_;
        std::ostringstream stream;
        stream.imbue(std::locale::classic());
        stream.precision(15);
        stream << number_;
        return stream.str();
    }

    bool truth() const {
        if (array_) return !array_->empty();
        if (!isText_) return number_ != 0;
        return text_ == "True" || text_ == "true" || text_ == "TRUE";
    }

private:
    double number_ = 0;
    std::string text_;
    bool isText_ = false;
    std::shared_ptr<Elements> array_;
};

inline Value add(const Value &a, const Value &b) {
    double left, right;
    if (a.asNumber(left) && b.asNumber(right)) return left + right;
    return a.text() + b.text();
}

inline int compare(const Value &a, const Value &b) {
    double left, right;
    if (a.asNumber(left) && b.asNumber(right))
        return (left > right) - (left < right);
    return a.text().compare(b.text());
}

class Range {
public:
    Range(const Value &first, const Value &last, const Value &step)
        : value_(first.number()), end_(last.number()), step_(step.number()) {
        if (!std::isfinite(value_) || !std::isfinite(end_) || !std::isfinite(step_) || step_ == 0)
            throw std::runtime_error(errorText(Error::InvalidRange));
    }

    bool next(Value &variable) {
        if (step_ > 0 ? value_ > end_ : value_ < end_) return false;
        variable = value_;
        const auto following = value_ + step_;
        if (following == value_)
            throw std::runtime_error(errorText(Error::SmallStep));
        value_ = following;
        return true;
    }

private:
    double value_;
    double end_;
    double step_;
};

inline MotorPort motorPort(char name) {
    if (name >= 'a' && name <= 'd') name -= 'a' - 'A';
    if (name < 'A' || name > 'D') throw std::runtime_error(errorText(Error::MotorPort));
    return MotorPort(name - 'A');
}

inline std::vector<MotorPort> motorPorts(const Value &value) {
    std::vector<MotorPort> ports;
    for (const char name : value.text()) {
        const auto port = motorPort(name);
        if (std::find(ports.begin(), ports.end(), port) == ports.end()) ports.push_back(port);
    }
    if (ports.empty()) throw std::runtime_error(errorText(Error::MissingMotor));
    return ports;
}

inline MotorPort oneMotor(const Value &value) {
    const auto ports = motorPorts(value);
    if (ports.size() != 1) throw std::runtime_error(errorText(Error::SingleMotor));
    return ports.front();
}

inline Value motorSpeedPercent(const Value &port) {
    const auto output = oneMotor(port);
    const auto type = ev3studio::detail::DeviceSetting("motor." + std::string(1, char('A' + output)) + ".type", "large");
    return std::clamp(GetMotorSpeed(output) / (type == "medium" ? 15.0 : 10.5), -100., 100.);
}

inline SensorPort sensorPort(const Value &value) {
    const auto port = value.integer();
    if (port < 1 || port > 4 || value.number() != port)
        throw std::runtime_error(errorText(Error::SensorPort));
    return SensorPort(port);
}

inline Task scheduledMotors[4];

inline void cancelSchedule(MotorPort port) {
    auto &task = scheduledMotors[int(port)];
    if (task.Valid()) {
        StopTask(task);
        WaitTask(task);
        task = Task{};
    }
}

inline void cancelSchedules(const std::vector<MotorPort> &ports) {
    for (const auto port : ports) cancelSchedule(port);
}

inline void schedule(const Value &ports, const Value &speed, const Value &startDegrees,
                     const Value &steadyDegrees, const Value &stopDegrees, const Value &brake, bool regulated) {
    const auto motors = motorPorts(ports);
    cancelSchedules(motors);
    const auto strength = std::clamp(speed.number(), -100., 100.);
    const auto a = std::abs(startDegrees.number()), b = std::abs(steadyDegrees.number());
    const auto c = std::abs(stopDegrees.number()), distance = a + b + c;
    if (!std::isfinite(distance)) throw std::runtime_error(errorText(Error::InvalidRange));
    for (const auto port : motors) {
        if (strength == 0 || distance == 0) {
            StopMotor(port, brake.truth());
            continue;
        }
        const auto initial = GetMotorEncoder(port);
        scheduledMotors[int(port)] = StartTask([=] {
            while (!TaskShouldStop()) {
                const auto traveled = std::abs(GetMotorEncoder(port) - initial);
                if (traveled >= distance) {
                    StopMotor(port, brake.truth());
                    return;
                }
                const auto rise = a > 0 ? traveled / a : 1.;
                const auto fall = c > 0 ? (distance - traveled) / c : 1.;
                const auto fraction = std::clamp(std::min(rise, fall), .08, 1.);
                if (regulated) SetMotorSpeed(port, strength * fraction);
                else SetMotorPower(port, strength * fraction);
                Wait(5);
            }
        });
    }
}
inline void start(const Value &ports, const Value &speed) {
    const auto motors = motorPorts(ports);
    cancelSchedules(motors);
    for (const auto port : motors) SetMotorSpeed(port, speed.number());
}
inline void startPower(const Value &ports, const Value &power) {
    const auto motors = motorPorts(ports);
    cancelSchedules(motors);
    for (const auto port : motors) SetMotorPower(port, power.number());
}
inline std::vector<MotorPort> pairedMotors(const Value &ports) {
    auto pair = motorPorts(ports);
    if (pair.size() != 2) throw std::runtime_error(errorText(Error::PairOfMotors));
    std::sort(pair.begin(), pair.end());
    return pair;
}
inline std::pair<double, double> tankParameters(const Value &first, const Value &second) {
    const auto left = std::clamp(first.number(), -100.0, 100.0);
    const auto right = std::clamp(second.number(), -100.0, 100.0);
    if (left == 0 && right == 0) return {0, 0};
    if (std::abs(left) >= std::abs(right)) return {left, 50 * (1 - right / left)};
    return {right, -50 * (1 - left / right)};
}
inline void startSync(const Value &ports, const Value &first, const Value &second) {
    const auto pair = pairedMotors(ports);
    cancelSchedules(pair);
    const auto [speed, turn] = tankParameters(first, second);
    SetMotorSync(pair[0], pair[1], turn, speed);
}
inline void steerStart(const Value &ports, const Value &speed, const Value &turn) {
    const auto pair = pairedMotors(ports);
    cancelSchedules(pair);
    SetMotorSync(pair[0], pair[1], turn.number(), std::clamp(speed.number(), -100., 100.));
}
inline void steerDegrees(const Value &ports, const Value &speed, const Value &turn, const Value &degrees,
                         const Value &brake, bool wait) {
    const auto pair = pairedMotors(ports);
    cancelSchedules(pair);
    const bool left = GetMotorBrakeMode(pair[0]), right = GetMotorBrakeMode(pair[1]);
    SetMotorBrakeMode(pair[0], brake.truth());
    SetMotorBrakeMode(pair[1], brake.truth());
    SetMotorSyncEncoder(pair[0], pair[1], turn.number(), std::abs(degrees.number()),
                        std::clamp(speed.number(), -100., 100.), wait);
    SetMotorBrakeMode(pair[0], left);
    SetMotorBrakeMode(pair[1], right);
}
inline void syncDegrees(const Value &ports, const Value &left, const Value &right, const Value &degrees,
                        const Value &brake, bool wait) {
    const auto [speed, turn] = tankParameters(left, right);
    steerDegrees(ports, speed, turn, degrees, brake, wait);
}
inline void invertMotors(const Value &ports) {
    for (const auto port : motorPorts(ports)) SetMotorReversed(port, true);
}

inline void stop(const Value &ports, const Value &brake) {
    const auto motors = motorPorts(ports);
    cancelSchedules(motors);
    for (const auto port : motors) StopMotor(port, brake.truth());
}
inline bool busy(const Value &ports) {
    bool running = false;
    for (const auto port : motorPorts(ports)) {
        auto &task = scheduledMotors[int(port)];
        if (TaskRunning(task)) {
            running = true;
            continue;
        }
        cancelSchedule(port);
        if (IsMotorBusy(port)) running = true;
    }
    return running;
}
inline void waitMotor(const Value &ports) {
    while (busy(ports)) Wait(5);
}
inline void move(const Value &ports, const Value &speed, const Value &degrees, const Value &brake) {
    const auto motors = motorPorts(ports);
    cancelSchedules(motors);
    for (const auto port : motors) {
        if (speed.number() == 0 || degrees.number() == 0)
            StopMotor(port, brake.truth());
        else
            SetMotorDegrees(port, std::abs(speed.number()),
                            ::copysign(degrees.number(), speed.number()), brake.truth(), false);
    }
    waitMotor(ports);
}

inline void movePower(const Value &ports, const Value &power, const Value &degrees, const Value &brake) {
    schedule(ports, power, 0, degrees, 0, brake, false);
    waitMotor(ports);
}
inline void resetCount(const Value &ports) {
    for (const auto port : motorPorts(ports)) ResetMotorEncoder(port);
}

inline int sensorModes[4]{-1, -1, -1, -1};
inline void setSensorMode(const Value &port, const Value &mode) {
    const int next = mode.integer();
    if (next < 0 || next > 7 || mode.number() != next)
        throw std::runtime_error(errorText(Error::SensorMode));
    sensorModes[int(sensorPort(port)) - 1] = next;
}

inline Value compassHeading(const Value &port, const Value &type) {
    if (type.text() != "compass" && type.text() != "nxt_compass")
        throw std::runtime_error(errorText(Error::SensorConfiguration));
    return GetSensorValue(sensorPort(port));
}

inline Value readSensor(const Value &port, const Value &type, const Value &index, bool percent) {
    const auto input = sensorPort(port);
    const auto selectedMode = sensorModes[int(input) - 1];
    const auto mode = std::max(0, selectedMode);
    const auto sensor = type.text();
    const auto channel = index.integer();
    if (channel < 0) throw std::runtime_error(errorText(Error::SensorIndex));
    if (sensor == "color" || sensor == "light" || sensor == "nxt_light") {
        switch (mode) {
        case 0: return GetColorReflected(input);
        case 1: return GetColorAmbient(input);
        case 2: return GetColor(input);
        case 4: {
            const auto rgb = GetColorRGBRaw(input);
            if (channel == 0) return rgb.red;
            if (channel == 1) return rgb.green;
            if (channel == 2) return rgb.blue;
            break;
        }
        }
    } else if (sensor == "touch" || sensor == "nxt_touch") {
        if (mode == 0) return GetTouch(input) ? (percent ? 100 : 1) : 0;
    } else if (sensor == "gyroscope" || sensor == "gyro") {
        if (mode == 0 || (mode == 3 && channel == 0)) return GetGyroAngle(input);
        if (mode == 1 || (mode == 3 && channel == 1)) return GetGyroRate(input);
    } else if (sensor == "ultrasonic" || sensor == "sonar" || sensor == "nxt_ultrasonic") {
        if (mode == 0) {
            const auto distance = GetUltrasonicDistance(input);
            return percent ? std::clamp(distance * 100.0 / 255.0, 0.0, 100.0) : distance;
        }
        if (mode == 1) return GetUltrasonicDistanceInches(input);
    } else if (sensor == "infrared" || sensor == "ir") {
        if (mode == 0) return GetIRProximity(input);
    } else if (sensor == "compass" || sensor == "nxt_compass") {
        if (mode == 0 && channel == 0) {
            const double degrees = compassHeading(port, type).number();
            return percent ? degrees * 100.0 / 360.0 : degrees;
        }
    } else if (sensor == "i2c" || sensor == "nxt_i2c") {
        if ((mode == 0 || mode == 1) && !percent) {
            if (selectedMode >= 0) SetSensorMode(input, mode == 1 ? "9v" : "normal");
            return GetSensorValue(input, channel);
        }
    }
    throw std::runtime_error(errorText(Error::SensorConfiguration));
}

inline void delay(const Value &milliseconds) { Wait(std::max(0, milliseconds.integer())); }
inline void tone(const Value &volume, const Value &frequency, const Value &duration) {
    PlayTone(frequency.integer(), duration.integer(), volume.integer());
}
inline void waitTone() {
    while (IsSoundPlaying()) Wait(5);
}
inline void lcdText(const Value &ink, const Value &x, const Value &y, const Value &font, const Value &text) {
    const auto face = font.integer();
    if (face < 0 || face > 3 || (ink.integer() != 0 && ink.integer() != 1))
        throw std::runtime_error(errorText(Error::TextStyle));
    const auto previous = GetScreenFont();
    SelectFont(static_cast<ScreenFont>(face));
    if (ink.integer()) ScreenText(x.integer(), y.integer(), text.text());
    else ScreenInverseText(x.integer(), y.integer(), text.text());
    SelectFont(previous);
}

inline Value modulo(const Value &a, const Value &b) {
    if (b.number() == 0) throw std::runtime_error(errorText(Error::DivisionByZero));
    return std::fmod(a.number(), b.number());
}
inline Value divide(const Value &a, const Value &b) {
    if (b.number() == 0) throw std::runtime_error(errorText(Error::DivisionByZero));
    return a.number() / b.number();
}
inline std::u16string decodeText(const Value &value) {
    std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> converter;
    try {
        return converter.from_bytes(value.text());
    } catch (const std::range_error &) {
        throw std::runtime_error(errorText(Error::InvalidCharacter));
    }
}

inline Value encodeText(const std::u16string &value) {
    std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> converter;
    try {
        return converter.to_bytes(value);
    } catch (const std::range_error &) {
        throw std::runtime_error(errorText(Error::InvalidCharacter));
    }
}

inline Value subText(const Value &text, const Value &start, int length) {
    const auto value = decodeText(text);
    const auto offset = static_cast<std::size_t>(std::max(1, start.integer()) - 1);
    if (length <= 0 || offset >= value.size()) return "";
    return encodeText(value.substr(offset, static_cast<std::size_t>(length)));
}

inline Value textIndex(const Value &text, const Value &pattern) {
    const auto offset = decodeText(text).find(decodeText(pattern));
    return offset == std::u16string::npos ? 0 : static_cast<int>(offset + 1);
}

inline Value textCharacter(const Value &code) {
    const auto point = code.integer();
    if (point < 0 || point > 0x10ffff || (point >= 0xd800 && point <= 0xdfff))
        throw std::runtime_error(errorText(Error::InvalidCharacter));
    if (point <= 0xffff) return encodeText({static_cast<char16_t>(point)});
    return encodeText({static_cast<char16_t>(0xd800 + ((point - 0x10000) >> 10)),
                       static_cast<char16_t>(0xdc00 + ((point - 0x10000) & 0x3ff))});
}

inline Value textCharacterCode(const Value &text) {
    const auto units = decodeText(text);
    if (units.empty()) return 0;
    const auto first = units.front();
    if (units.size() >= 2 && first >= 0xd800 && first <= 0xdbff)
        return 0x10000 + ((first - 0xd800) << 10) + (units[1] - 0xdc00);
    return static_cast<int>(first);
}

inline Value textCase(const Value &text, bool upper) {
    auto units = decodeText(text);
    for (auto &character : units) {
        // ASCII, Latin-1 and Cyrillic cover the case pairs used in EV3 projects.
        if (character == u'ё' && upper) character = u'Ё';
        else if (character == u'Ё' && !upper) character = u'ё';
        else if (upper && ((character >= u'a' && character <= u'z') ||
                          (character >= u'а' && character <= u'я') ||
                          (character >= 0xe0 && character <= 0xfe && character != 0xf7)))
            character -= 32;
        else if (!upper && ((character >= u'A' && character <= u'Z') ||
                           (character >= u'А' && character <= u'Я') ||
                           (character >= 0xc0 && character <= 0xde && character != 0xd7)))
            character += 32;
    }
    return encodeText(units);
}

inline bool endsWith(const Value &text, const Value &suffix) {
    const auto value = text.text(), ending = suffix.text();
    return value.size() >= ending.size() && value.compare(value.size() - ending.size(), ending.size(), ending) == 0;
}

inline Value parseByte(const Value &value, int base) {
    const auto input = value.text();
    if (input.empty()) return 0;
    int result = 0;
    for (const unsigned char character : input) {
        const auto digit = character >= '0' && character <= '9' ? character - '0' :
                           character >= 'A' && character <= 'F' ? character - 'A' + 10 :
                           character >= 'a' && character <= 'f' ? character - 'a' + 10 : -1;
        if (digit < 0 || digit >= base) return 0;
        result = (result * base + digit) & 255;
    }
    return result;
}

inline int byte(const Value &value) { return value.integer() & 255; }
inline Value byteFormat(const Value &value, int radix, int digits) {
    std::string text(static_cast<std::size_t>(digits), '0');
    auto number = byte(value);
    for (int i = digits - 1; i >= 0; --i) {
        text[static_cast<std::size_t>(i)] = "0123456789ABCDEF"[number % radix];
        number /= radix;
    }
    return text;
}

inline Value randomNumber(const Value &maximum) {
    static std::mt19937 engine(std::random_device{}());
    if (maximum.integer() < 1) return 0;
    return std::uniform_int_distribution<int>(1, maximum.integer())(engine);
}

inline void requireTrue(bool condition, const Value &description) {
    if (!condition) throw std::runtime_error(description.text());
}

inline int vectorSize(const Value &size) {
    const int count = size.integer();
    if (count < 0 || count > 32768 || count != size.number())
        throw std::runtime_error(errorText(Error::VectorSize));
    return count;
}

template <class Element> inline Value makeVector(int count, Element valueAt) {
    Value::Elements elements;
    for (int i = 0; i < count; ++i) elements.emplace(std::to_string(i), valueAt(i));
    return Value(std::move(elements));
}

inline Value sortVector(const Value &size, const Value &source) {
    const auto count = vectorSize(size);
    std::vector<double> numbers;
    for (int i = 0; i < count; ++i) numbers.push_back(source.element(i).number());
    std::stable_sort(numbers.begin(), numbers.end(), [](double a, double b) {
        return !std::isnan(a) && (std::isnan(b) || a < b);
    });
    return makeVector(count, [&](int i) { return numbers[static_cast<std::size_t>(i)]; });
}

inline Value multiplyVector(const Value &rows, const Value &columns, const Value &common,
                            const Value &left, const Value &right) {
    const auto r = vectorSize(rows), c = vectorSize(columns), k = vectorSize(common);
    if (r * std::int64_t(c) > 32768 || r * std::int64_t(c) * k > 2000000)
        throw std::runtime_error(errorText(Error::VectorSize));
    return makeVector(r * c, [&](int index) {
        double result = 0;
        for (int i = 0; i < k; ++i)
            result += left.element((index / c) * k + i).number() * right.element(i * c + index % c).number();
        return result;
    });
}

inline constexpr std::pair<BrickButton, char> ButtonCodes[] = {
    {Up, 'U'}, {Down, 'D'}, {Left, 'L'}, {Right, 'R'}, {Enter, 'E'}
};

inline Value buttonLetters(bool clicks) {
    std::string letters;
    for (const auto &button : ButtonCodes) {
        const bool active = clicks ? GetButtonPressCount(button.first, true) > 0 : ButtonPressed(button.first);
        if (active) letters += button.second;
    }
    return letters;
}

inline void waitForClick() {
    for (const auto &button : ButtonCodes)
        if (GetButtonPressCount(button.first) > 0) return;
    WaitForButtonPress(Up | Down | Left | Right | Enter);
}

inline void ledColor(const Value &color, const Value &effect) {
    const auto colorName = textCase(color, true).text();
    const auto effectName = textCase(effect, true).text();
    if (colorName == "OFF") { SetLED(static_cast<LEDColor>(0)); return; }
    const auto colorValue = colorName == "GREEN" ? 1 : colorName == "RED" ? 2 : colorName == "ORANGE" ? 3 : 0;
    const auto effectValue = effectName == "NORMAL" ? 0 : effectName == "FLASH" ? 3 : effectName == "PULSE" ? 6 : -1;
    if (!colorValue || effectValue < 0) throw std::runtime_error(errorText(Error::InvalidLED));
    SetLED(static_cast<LEDColor>(colorValue + effectValue));
}

inline void lcdRect(const Value &ink, const Value &x, const Value &y, const Value &w, const Value &h, bool filled) {
    if (ink.integer()) {
        (filled ? FillRect : DrawRect)(x.integer(), y.integer(), w.integer(), h.integer());
    } else if (filled) {
        EraseRect(x.integer(), y.integer(), w.integer(), h.integer());
    } else if (w.integer() > 0 && h.integer() > 0) {
        const auto x0 = x.integer(), y0 = y.integer();
        const int right = Value(double(x0) + w.integer() - 1).integer();
        const int bottom = Value(double(y0) + h.integer() - 1).integer();
        EraseLine(x0, y0, right, y0); EraseLine(x0, bottom, right, bottom);
        EraseLine(x0, y0, x0, bottom); EraseLine(right, y0, right, bottom);
    }
}

inline void lcdCircle(const Value &ink, const Value &x, const Value &y, const Value &radius, bool filled) {
    const auto r = radius.integer();
    if (r < 0 || r > 4096) return;
    if (ink.integer()) {
        (filled ? FillCircle : DrawCircle)(x.integer(), y.integer(), r);
    } else if (filled) {
        EraseCircle(x.integer(), y.integer(), r);
    } else {
        const auto x0 = x.integer(), y0 = y.integer();
        const auto screen = GetScreenSize();
        for (int offset = 0; offset <= r; ++offset) {
            const auto across = int(::lround(std::sqrt(double(r) * r - double(offset) * offset)));
            for (const int vertical : {-1, 1})
                for (const int horizontal : {-1, 1}) {
                    const auto pixelX = std::int64_t(x0) + horizontal * across;
                    const auto pixelY = std::int64_t(y0) + vertical * offset;
                    if (pixelX >= 0 && pixelX < screen.width && pixelY >= 0 && pixelY < screen.height)
                        ClearPixel(int(pixelX), int(pixelY));
                }
        }
    }
}

inline void refreshLCD() { SetScreenAutoUpdate(true); UpdateScreen(); }

inline std::string mediaPath(const Value &filename, const std::string &extension) {
    auto name = filename.text();
    (void)FileDataPath(name);
    if (std::filesystem::u8path(name).extension().empty()) name += extension;
    const auto projectFile = RuntimeResourcePath(name);
    return FileExists(projectFile) ? projectFile : RuntimeResourcePath("Media/" + name);
}

inline void lcdImage(const Value &ink, const Value &x, const Value &y, const Value &filename) {
    const auto file = mediaPath(filename, ".rgf");
    if (std::filesystem::u8path(file).extension() != ".rgf") {
        DrawImage(x.integer(), y.integer(), file, ink.integer() == 0);
        return;
    }
    std::ifstream input(std::filesystem::u8path(file), std::ios::binary);
    const auto width = input.get(), height = input.get();
    if (width <= 0 || height <= 0) throw std::runtime_error(errorText(Error::FileRead));
    const auto lineBytes = (width + 7) / 8;
    std::vector<unsigned char> data(static_cast<std::size_t>(lineBytes * height));
    if (!input.read(reinterpret_cast<char *>(data.data()), data.size()))
        throw std::runtime_error(errorText(Error::FileRead));
    const auto canvas = GetScreenSize();
    BeginScreenUpdate();
    try {
        for (int row = 0; row < height; ++row)
            for (int column = 0; column < width; ++column) {
                const auto px = std::int64_t(x.integer()) + column, py = std::int64_t(y.integer()) + row;
                if (px >= 0 && px < canvas.width && py >= 0 && py < canvas.height) {
                    const bool marked = (data[row * lineBytes + column / 8] >> (column % 8)) & 1;
                    SetPixel(int(px), int(py), ink.integer() != 0 ? marked : !marked);
                }
            }
    } catch (...) {
        EndScreenUpdate();
        throw;
    }
    EndScreenUpdate();
}

inline void playSound(const Value &volume, const Value &filename) {
    const int previous = GetSoundVolume();
    SetSoundVolume(std::clamp(volume.integer(), 0, 100));
    try {
        PlaySoundFile(mediaPath(filename, ".rsf"));
    } catch (...) {
        SetSoundVolume(previous);
        throw;
    }
    SetSoundVolume(previous);
}

inline void playNote(const Value &volume, const Value &note, const Value &duration) {
    const auto name = textCase(note, true).text();
    const auto key = name.empty() ? std::string::npos : std::string("C D EF G A B").find(name.front());
    if (key == std::string::npos || (name.size() != 2 && name.size() != 3) ||
        (name.size() == 3 && name[1] != '#') || name.back() < '4' || name.back() > '7')
        throw std::runtime_error(errorText(Error::InvalidNote));
    const auto halfSteps = int(key) + (name.size() == 3 ? 1 : 0) + 12 * (name.back() - '4') - 9;
    tone(volume, static_cast<int>(::lround(440 * std::pow(2., halfSteps / 12.))), duration);
}

inline Value sensorTypeId(const Value &type) {
    const auto key = type.text();
    if (key == "touch") return 16;
    if (key == "color") return 29;
    if (key == "ultrasonic" || key == "sonar") return 30;
    if (key == "gyro" || key == "gyroscope") return 32;
    if (key == "infrared" || key == "ir") return 33;
    if (key == "nxt_touch") return 1;
    if (key == "nxt_light" || key == "light") return 2;
    if (key == "nxt_ultrasonic") return 5;
    if (key.empty() || key == "none") return 126;
    throw std::runtime_error(errorText(Error::SensorUnknown));
}

inline Value sensorArray(const Value &port, const Value &type, const Value &length) {
    const auto count = vectorSize(length);
    if (count == 0) return Value(Value::Elements{});
    const auto input = sensorPort(port);
    const auto mode = sensorModes[int(input) - 1];
    const auto key = type.text();
    std::vector<Value> channels;
    if (key == "color" && mode == 4) {
        const auto raw = GetColorRGBRaw(input);
        channels = {raw.red, raw.green, raw.blue};
    } else if ((key == "gyro" || key == "gyroscope") && mode == 3) {
        const auto raw = GetGyroAngleAndRate(input);
        channels = {raw.angle, raw.rate};
    } else {
        channels = {readSensor(port, type, 0, false)};
    }
    return makeVector(count, [&](int i) {
        return static_cast<std::size_t>(i) < channels.size() ? channels[static_cast<std::size_t>(i)] : Value{};
    });
}

inline std::map<int, std::string> mailboxes;
inline std::string currentPeer;
inline Value mailbox(const Value &name) {
    for (const auto &box : mailboxes)
        if (box.second == name.text()) return box.first;
    const int id = static_cast<int>(mailboxes.size()) + 1;
    mailboxes.emplace(id, name.text());
    return id;
}
inline std::string mailboxName(const Value &id) {
    const auto box = mailboxes.find(id.integer());
    if (box == mailboxes.end()) throw std::runtime_error(errorText(Error::MailboxId));
    return box->second;
}
inline void sendMail(const Value &peer, const Value &box, const Value &message, bool number) {
    if (currentPeer != peer.text()) {
        ConnectRobot(peer.text());
        currentPeer = peer.text();
    }
    if (number) SendMessage(box.text(), message.number());
    else SendMessage(box.text(), message.text());
}

inline std::map<int, std::fstream> openFiles;
inline Value openFile(const Value &filename, std::ios::openmode mode) {
    const auto path = std::filesystem::u8path(FileDataPath(filename.text()));
    if ((mode & std::ios::out) && !path.parent_path().empty())
        std::filesystem::create_directories(path.parent_path());
    std::fstream file(path, mode | std::ios::binary);
    if (!file) return 0;
    int id = 1;
    while (openFiles.count(id)) ++id;
    openFiles.emplace(id, std::move(file));
    return id;
}

inline std::fstream &fileFor(const Value &handle) {
    const auto file = openFiles.find(handle.integer());
    if (file == openFiles.end()) throw std::runtime_error(errorText(Error::FileHandle));
    return file->second;
}

inline Value fileLine(const Value &handle) {
    std::string result;
    std::getline(fileFor(handle), result);
    if (!result.empty() && result.back() == '\r') result.pop_back();
    return result;
}

inline void writeFileByte(const Value &handle, const Value &value) {
    if (!fileFor(handle).put(static_cast<char>(byte(value))))
        throw std::runtime_error(errorText(Error::FileWrite));
}

inline void writeFileLine(const Value &handle, const Value &value) {
    if (!(fileFor(handle) << value.text() << '\n'))
        throw std::runtime_error(errorText(Error::FileWrite));
}

inline Value tableLookup(const Value &name, const Value &width, const Value &row, const Value &column) {
    const auto stride = width.integer(), y = row.integer(), x = column.integer();
    if (stride <= 0 || y < 0 || x < 0 || x >= stride) return -1;
    std::ifstream file(std::filesystem::u8path(FileDataPath(name.text())), std::ios::binary);
    file.seekg(std::streamoff(y) * stride + x);
    return file ? file.get() : -1;
}

} // namespace rm_basic
