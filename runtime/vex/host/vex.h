#pragma once

// RoboMost desktop simulation API for VEX IQ programs.
#include "ev3.h"
#include <algorithm>
#include <array>
#include <initializer_list>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace ev3studio::detail {
std::string Request(const std::string &, const std::initializer_list<std::string> &);
}

namespace vex {
enum directionType { forward, reverse };
enum turnType { left, right };
enum brakeType { coast, brake, hold };
enum rotationUnits { degrees, turns };
enum distanceUnits { mm, cm, inches };
enum timeUnits { msec, sec };
enum class percentUnits { pct };
enum class velocityUnits { pct, rpm, dps };
enum class rateUnits { dps, rps };
enum class axisType { xaxis, yaxis, zaxis };
enum class orientationType { roll, pitch, yaw };
enum class ledState { off, on };
enum class fadeType { off, slow, fast };
enum class cylinderType { cylinder1, cylinder2, cylinderAll=255 };
enum class colorType { none, red, green, blue, white, yellow, orange, purple, cyan, black };
enum { amp, watt, Nm };
constexpr auto cylinder1=cylinderType::cylinder1, cylinder2=cylinderType::cylinder2;
constexpr int PORT1=1, PORT2=2, PORT3=3, PORT4=4, PORT5=5, PORT6=6, PORT7=7, PORT8=8,
              PORT9=9, PORT10=10, PORT11=11, PORT12=12;

namespace iq_detail {
inline double call(const std::string &op, std::initializer_list<std::string> args = {}) {
    const auto value = ev3studio::detail::Request(op, args);
    if (value.empty() || value == "null" || value == "false") return 0;
    if (value == "true") return 1;
    return std::stod(value);
}
inline std::string number(double v) {
    if (!std::isfinite(v)) throw std::invalid_argument("VEX IQ requires finite arguments");
    return std::to_string(v);
}
inline double angle(double value, rotationUnits units) { return value * (units == turns ? 360 : 1); }
inline double mmValue(double value, distanceUnits units) { return value * (units == inches ? 25.4 : units==cm?10:1); }
inline double milliseconds(double value, timeUnits units) { return value * (units == sec ? 1000 : 1); }
inline double velocity(double value, velocityUnits units) { return units == velocityUnits::dps ? value / 6 : value; }
inline const char *stoppingMode(brakeType mode) {
    return mode == coast ? "coast" : mode == hold ? "hold" : "brake";
}
struct Event {
    std::function<double()> read;
    std::function<void()> callback;
    double previous;
    int edge;
};
inline std::vector<Event> &events() {
    static std::vector<Event> rows;
    return rows;
}
inline void subscribe(std::function<double()> read,std::function<void()> callback,int edge=0) {
    const auto value=read();
    events().push_back({std::move(read),std::move(callback),value,edge});
}
inline void poll() {
    static bool active=false;
    if (active) return;
    struct Guard { bool &flag; ~Guard(){flag=false;} } guard{active};
    active=true;
    for (size_t i=0,n=events().size();i<n;++i) {
        auto &event=events()[i];
        const auto next=event.read(), last=event.previous;
        const auto edge=event.edge;
        event.previous=next;
        if (next!=last && (edge==0 || bool(next)==(edge>0))) {
            const auto callback=event.callback;
            callback();
        }
    }
}
inline int rgb(colorType color) {
    constexpr int codes[]={0,0xFF0000,0x00FF00,0x0000FF,0xFFFFFF,0xFFFF00,0xFF8000,0x800080,0x00FFFF,0};
    return codes[int(color)];
}
}

inline void wait(double value, timeUnits units) {
    const auto elapsed = iq_detail::milliseconds(value, units);
    if (!std::isfinite(elapsed) || elapsed < 0 || elapsed > 3600000)
        throw std::invalid_argument("VEX IQ wait must be between 0 and 3600 seconds");
    Wait(int(elapsed));
    iq_detail::poll();
}
namespace this_thread {
inline void sleep_for(int ms) { wait(ms, msec); }
}

class motor {
    int port_;
    bool reverse_;
    double speed_ = 50;
    double offset_ = 0;
    double timeout_ = 0;
    brakeType stop_ = coast;
    double sign() const {
        return reverse_ == bool(iq_detail::call("vex_motor_mount_reverse",{iq_detail::number(port_)})) ? 1 : -1;
    }
  public:
    explicit motor(int port, bool reversed=false) : port_(port), reverse_(reversed) {}
    bool installed() const { return iq_detail::call("vex_motor_installed", {iq_detail::number(port_)}) != 0; }
    void setVelocity(double speed, percentUnits) { speed_=speed; }
    void setVelocity(double speed, velocityUnits unit) { speed_=iq_detail::velocity(speed,unit); }
    void setStopping(brakeType stop) { stop_=stop; }
    void setTimeout(double value, timeUnits unit) { timeout_=iq_detail::milliseconds(value,unit); }
    void spin(directionType direction) { spin(direction,speed_,percentUnits::pct); }
    void spin(directionType direction, double speed, velocityUnits unit) {
        spin(direction,iq_detail::velocity(speed,unit),percentUnits::pct);
    }
    void spin(directionType direction, double speed, percentUnits) {
        iq_detail::call("vex_motor",{iq_detail::number(port_),iq_detail::number((direction==reverse ? -1 : 1)*speed*sign())});
    }
    void stop() { stop(stop_); }
    void stop(brakeType mode) {
        iq_detail::call("vex_motor_stop", {iq_detail::number(port_), iq_detail::stoppingMode(mode)});
    }
    bool isDone() const { return !iq_detail::call("vex_motor_busy",{iq_detail::number(port_)}); }
    bool isSpinning() const { return std::abs(velocity(percentUnits::pct))>1.e-6; }
    void setMaxTorque(double value, percentUnits) {
        iq_detail::call("vex_motor_limit",{iq_detail::number(port_),iq_detail::number(value)});
    }
    double measurement(const std::string &key) const {
        return iq_detail::call("vex_motor_measurement",{iq_detail::number(port_),key});
    }
    double current(int=amp) const { return measurement("current"); }
    double temperature(percentUnits) const { return measurement("temperature"); }
    double power(int=watt) const { return measurement("power"); }
    double torque(int=Nm) const { return measurement("torque"); }
    double efficiency(percentUnits) const { return measurement("efficiency"); }
    double position(rotationUnits units=degrees) const {
        const double value=iq_detail::call("vex_encoder",{iq_detail::number(port_)})*sign()+offset_;
        return units==turns?value/360:value;
    }
    void setPosition(double value, rotationUnits units) { offset_ += iq_detail::angle(value,units)-position(); }
    void resetPosition() { setPosition(0,degrees); }
    double velocity(percentUnits) const { return velocity(velocityUnits::pct); }
    double velocity(velocityUnits unit) const {
        const auto value=iq_detail::call("vex_motor_velocity",{iq_detail::number(port_)})*sign();
        return unit==velocityUnits::dps?value:value/6;
    }
    bool waitForMotion() {
        const auto start=iq_detail::call("vex_time");
        while (!isDone()) {
            if (timeout_>0 && iq_detail::call("vex_time")-start>=timeout_) { stop(); return false; }
            wait(5,msec);
        }
        return true;
    }
    bool spinFor(directionType direction, double distance, rotationUnits units, bool blocking=true) {
        return spinFor(direction,distance,units,speed_,velocityUnits::pct,blocking);
    }
    bool spinFor(directionType direction, double distance, rotationUnits units,
                 double speed, velocityUnits speedUnit, bool blocking=true) {
        const auto angle=iq_detail::angle(distance,units)*sign()*(direction==reverse?-1:1);
        iq_detail::call("vex_motor_for",{iq_detail::number(port_),iq_detail::number(std::abs(iq_detail::velocity(speed,speedUnit))),
            iq_detail::number(angle), iq_detail::stoppingMode(stop_)});
        return !blocking || waitForMotion();
    }
    bool spinToPosition(double position, rotationUnits units, bool blocking=true) {
        return spinToPosition(position,units,speed_,velocityUnits::pct,blocking);
    }
    bool spinToPosition(double target, rotationUnits units, double speed, velocityUnits speedUnit, bool blocking=true) {
        return spinFor(forward,iq_detail::angle(target,units)-position(),degrees,speed,speedUnit,blocking);
    }
    void spinFor(directionType direction,double duration,timeUnits units,double speed,velocityUnits speedUnit) {
        spin(direction,speed,speedUnit); wait(duration,units); stop();
    }
};

class motor_group {
    std::vector<motor*> motors_;
  public:
    template<typename... Motors>
    motor_group(motor &first, Motors &... others): motors_{&first, &others...} {}
    void spin(directionType d,double v,percentUnits u) { for (auto *m:motors_) m->spin(d,v,u); }
    void setVelocity(double v,percentUnits u) { for (auto *m:motors_) m->setVelocity(v,u); }
    void setStopping(brakeType b) { for (auto *m:motors_) m->setStopping(b); }
    void setPosition(double v,rotationUnits u) { for (auto *m:motors_) m->setPosition(v,u); }
    void resetPosition() { for (auto *m:motors_) m->resetPosition(); }
    void setTimeout(double t,timeUnits u) { for (auto *m:motors_) m->setTimeout(t,u); }
    void setMaxTorque(double v,percentUnits u) { for (auto *m:motors_) m->setMaxTorque(v,u); }
    void stop() { for (auto *m:motors_) m->stop(); }
    void stop(brakeType b) { for (auto *m:motors_) m->stop(b); }
    bool spinFor(directionType d,double x,rotationUnits u,double v,velocityUnits s,bool blocking=true) {
        for (auto *m:motors_) m->spinFor(d,x,u,v,s,false);
        return !blocking || waitForMotion();
    }
    void spinFor(directionType d,double duration,timeUnits u,double v,velocityUnits s) {
        spin(d,iq_detail::velocity(v,s),percentUnits::pct); wait(duration,u); stop();
    }
    bool spinToPosition(double x,rotationUnits u,double v,velocityUnits s,bool blocking=true) {
        for (auto *m:motors_) m->spinToPosition(x,u,v,s,false);
        return !blocking || waitForMotion();
    }
    bool isDone() const {
        return std::all_of(motors_.begin(),motors_.end(),[](const auto *m){return m->isDone();});
    }
    bool isSpinning() const {
        return std::any_of(motors_.begin(),motors_.end(),[](const auto *m){return m->isSpinning();});
    }
    bool waitForMotion() {
        bool result=true;
        for (auto *m:motors_) result=m->waitForMotion()&&result;
        return result;
    }
    double position(rotationUnits u) const { return motors_.front()->position(u); }
    double velocity(percentUnits u) const {
        double result=0;
        for (auto *m:motors_) result+=m->velocity(u);
        return result/motors_.size();
    }
    double current(int u=amp) const { return motors_.front()->current(u); }
    double temperature(percentUnits u) const { return motors_.front()->temperature(u); }
    double power(int u=watt) const { return motors_.front()->power(u); }
    double torque(int u=Nm) const { return motors_.front()->torque(u); }
    double efficiency(percentUnits u) const { return motors_.front()->efficiency(u); }
};

class drivetrain {
    motor_group left_, right_;
    double travel_, track_, ratio_;
    double speed_=50, turnSpeed_=50;
    bool move(directionType a, directionType b, double angle, double velocity, bool blocking) {
        left_.spinFor(a,angle,degrees,velocity,velocityUnits::pct,false);
        right_.spinFor(b,angle,degrees,velocity,velocityUnits::pct,false);
        return !blocking || (left_.waitForMotion() && right_.waitForMotion());
    }
  public:
    drivetrain(motor_group a, motor_group b, double travel=200, double track=145.3966,
               double = 101.6, distanceUnits unit=mm, double ratio=1)
        : left_(a), right_(b), travel_(iq_detail::mmValue(travel,unit)), track_(iq_detail::mmValue(track,unit)), ratio_(ratio) {}
    void setDriveVelocity(double value, percentUnits) { speed_=value; }
    void setTurnVelocity(double value, percentUnits) { turnSpeed_=value; }
    void setStopping(brakeType value) { left_.setStopping(value); right_.setStopping(value); }
    void drive(directionType direction) { left_.spin(direction,speed_,percentUnits::pct); right_.spin(direction,speed_,percentUnits::pct); }
    void turn(turnType direction) {
        left_.spin(direction==right?forward:reverse,turnSpeed_,percentUnits::pct);
        right_.spin(direction==right?reverse:forward,turnSpeed_,percentUnits::pct);
    }
    void setTimeout(double value,timeUnits units) { left_.setTimeout(value,units); right_.setTimeout(value,units); }
    void stop() { left_.stop(); right_.stop(); }
    void stop(brakeType mode) { left_.stop(mode); right_.stop(mode); }
    bool driveFor(directionType dir, double distance, distanceUnits units, bool blocking=true) {
        return move(dir,dir,iq_detail::mmValue(distance,units)*360*ratio_/travel_,speed_,blocking);
    }
    bool turnFor(turnType dir, double amount, rotationUnits units, bool blocking=true) {
        return move(dir==right?forward:reverse,dir==right?reverse:forward,
                    iq_detail::angle(amount,units)*3.141592653589793*track_*ratio_/travel_,turnSpeed_,blocking);
    }
    bool isDone() const { return left_.isDone() && right_.isDone(); }
    bool isMoving() const { return left_.isSpinning() || right_.isSpinning(); }
    double velocity(percentUnits u) const { return (left_.velocity(u)+right_.velocity(u))/2; }
};

class sensor {
  protected:
    int port_;
    double read(const std::string &mode) const {
        return iq_detail::call("vex_sensor",{iq_detail::number(port_),mode});
    }
    void output(const std::string &mode,double value) const {
        iq_detail::call("vex_device_output",{iq_detail::number(port_),mode,iq_detail::number(value)});
    }
  public:
    explicit sensor(int port) : port_(port) {}
    bool installed() const { return iq_detail::call("vex_sensor_installed",{iq_detail::number(port_)})!=0; }
};
class optical : public sensor {
  public:
    using sensor::sensor;
    double brightness() const { return read("brightness"); }
    double hue() const { return read("hue"); }
    bool isNearObject() const { return read("detected")!=0; }
    colorType color() const {
        const int measured=int(read("rgb"));
        colorType best=colorType::black;
        long minimum=3L*255*255+1;
        for (const auto candidate : {colorType::red,colorType::green,colorType::blue,colorType::white,
             colorType::yellow,colorType::orange,colorType::purple,colorType::cyan,colorType::black}) {
            long distance=0;
            for (const int shift : {0,8,16}) {
                const int difference=((measured>>shift)&255)-((iq_detail::rgb(candidate)>>shift)&255);
                distance+=difference*difference;
            }
            if (distance<minimum) { minimum=distance; best=candidate; }
        }
        return best;
    }
    void setLight(ledState state) { output("light",state==ledState::on?100:0); }
    void setLightPower(double power,percentUnits=percentUnits::pct) { output("light",std::clamp(power,0.,100.)); }
    void integrationTime(double ms) { output("integration",ms); }
    void objectDetected(void (*f)()) { auto ref=*this;iq_detail::subscribe([ref]{return ref.isNearObject();},f,1); }
    void objectLost(void (*f)()) { auto ref=*this;iq_detail::subscribe([ref]{return ref.isNearObject();},f,-1); }
};
class colorsensor : public optical {
  public:
    using optical::optical;
    bool detects(colorType color) const { return this->color()==color; }
    colorType colorname() const { return this->color(); }
    colorType colorname12() const { return colorname(); }
    using optical::setLight;
    void setLight(double power,percentUnits units) { setLightPower(power,units); }
};
class sonar : public sensor {
  public:
    using sensor::sensor;
    double distance(distanceUnits units=mm) const { return read("distance")/iq_detail::mmValue(1,units); }
    bool foundObject() const { return read("detected")!=0; }
    void setMaximum(double value,distanceUnits units) { output("maximum",iq_detail::mmValue(value,units)); }
    void objectDetected(void (*f)()) { auto ref=*this;iq_detail::subscribe([ref]{return ref.foundObject();},f,1); }
};
class distance : public sonar {
  public:
    using sonar::sonar;
    double objectDistance(distanceUnits units=mm) const { return sonar::distance(units); }
    bool isObjectDetected() const { return foundObject(); }
    double objectVelocity() const { return read("distanceVelocity"); }
    int objectSize() const { return int(read("objectSize")); }
    int objectRawSize() const { return objectSize(); }
    void changed(void (*f)()) { auto ref=*this;iq_detail::subscribe([ref]{return std::round(ref.objectDistance());},f); }
};
class bumper : public sensor {
  public:
    using sensor::sensor;
    bool pressing() const { return read("touch")!=0; }
    void pressed(void (*f)()) { auto ref=*this;iq_detail::subscribe([ref]{return ref.pressing();},f,1); }
    void released(void (*f)()) { auto ref=*this;iq_detail::subscribe([ref]{return ref.pressing();},f,-1); }
};
class touchled : public bumper {
  public:
    using bumper::bumper;
    void setColor(colorType color) { output("led",iq_detail::rgb(color)); }
    void on(colorType color) { setColor(color); }
    void off() { setColor(colorType::black); }
    void setBrightness(double value) { output("brightness",std::clamp(value,0.,100.)); }
    void setFade(fadeType mode) { output("fade",int(mode)); }
    void setBlink(colorType color,double on=0.25,double off=0.25) {
        setColor(color); output("blinkOn",on); output("blinkOff",off);
    }
};
class pneumatic : public sensor {
  public:
    using sensor::sensor;
    void extend(cylinderType id) { output("extend",int(id)); }
    void retract(cylinderType id) { output("retract",int(id)); }
    void pump(bool state) { output("pump",state); }
    void pumpOn() { pump(true); }
    void pumpOff() { pump(false); }
};
class inertial : public sensor {
    bool internal_;
    double headingZero_=0, rotationZero_=0;
    turnType direction_=right;
    double angle() const { return (direction_==right?1:-1)*(internal_?iq_detail::call("vex_heading"):read("gyro")); }
  public:
    explicit inertial(int port=0) : sensor(port), internal_(port==0) {}
    explicit inertial(turnType direction) : sensor(0), internal_(true), direction_(direction) {}
    bool installed() const { return internal_ || sensor::installed(); }
    double rotation(rotationUnits units=degrees) const { return (angle()-rotationZero_)/(units==turns?360:1); }
    double heading(rotationUnits units=degrees) const {
        const auto period=units==turns?1:360;
        const auto value=(angle()-headingZero_)/(units==turns?360:1);
        return std::fmod(std::fmod(value,period)+period,period);
    }
    void setHeading(double value,rotationUnits units) { headingZero_=angle()-iq_detail::angle(value,units); }
    void setRotation(double value,rotationUnits units) { rotationZero_=angle()-iq_detail::angle(value,units); }
    void resetHeading() { setHeading(0,degrees); }
    void resetRotation() { setRotation(0,degrees); }
    void calibrate() { headingZero_=rotationZero_=angle(); }
    void startCalibration() { calibrate(); }
    bool isCalibrating() const { return false; }
    void setTurnType(turnType dir) { direction_=dir; }
    turnType getTurnType() const { return direction_; }
    double rate(rateUnits units=rateUnits::dps) const {
        const auto value=internal_?gyroRate(axisType::zaxis,velocityUnits::dps):read("gyroRate");
        return (direction_==right?value:-value)/(units==rateUnits::rps?360:1);
    }
    double gyroRate(axisType axis,velocityUnits units) const {
        const auto value=iq_detail::call("vex_imu_rate",{iq_detail::number(int(axis))});
        return units==velocityUnits::dps?value:value/6;
    }
    double orientation(orientationType axis,rotationUnits units) const {
        return iq_detail::call("vex_imu_orientation",{iq_detail::number(int(axis))})/(units==turns?360:1);
    }
    double acceleration(axisType axis) const { return iq_detail::call("vex_imu_acceleration",{iq_detail::number(int(axis))}); }
    void changed(void (*f)()) { iq_detail::subscribe([this]{return std::round(heading()*10);},f); }
    void collision(void (*f)(axisType,double,double,double)) {
        iq_detail::subscribe([this]{return std::hypot(acceleration(axisType::xaxis),acceleration(axisType::yaxis))>2;},
            [this,f]{
                const auto x=acceleration(axisType::xaxis), y=acceleration(axisType::yaxis), z=acceleration(axisType::zaxis);
                f(std::abs(x)>std::abs(y)?axisType::xaxis:axisType::yaxis,x,y,z);
            },1);
    }
};
using gyro=inertial;

class smartdrive : public drivetrain {
    inertial &sensor_;
  public:
    smartdrive(motor_group l,motor_group r,inertial &sensor,double travel=200,double track=145.3966,
               double base=101.6,distanceUnits unit=mm,double ratio=1)
        : drivetrain(l,r,travel,track,base,unit,ratio), sensor_(sensor) {}
    double heading(rotationUnits u=degrees) const { return sensor_.heading(u); }
    double rotation(rotationUnits u=degrees) const { return sensor_.rotation(u); }
    bool turnToHeading(double target,rotationUnits u,bool blocking=true) {
        const auto delta=std::remainder(iq_detail::angle(target,u)-heading(),360.);
        return turnFor(delta<0?left:right,std::abs(delta),degrees,blocking);
    }
    bool turnToRotation(double target,rotationUnits u,bool blocking=true) {
        const auto delta=iq_detail::angle(target,u)-rotation();
        return turnFor(delta<0?left:right,std::abs(delta),degrees,blocking);
    }
};

class controller {
    struct input {
        std::string name;
        int position() const { return int(iq_detail::call("vex_controller",{name})); }
        bool pressing() const { return position()!=0; }
        void pressed(void (*f)()) { auto ref=*this;iq_detail::subscribe([ref]{return ref.pressing();},f,1); }
        void released(void (*f)()) { auto ref=*this;iq_detail::subscribe([ref]{return ref.pressing();},f,-1); }
    };
  public:
    input AxisA{"axisA"},AxisB{"axisB"},AxisC{"axisC"},AxisD{"axisD"};
    input ButtonEUp{"buttonEUp"},ButtonEDown{"buttonEDown"},ButtonFUp{"buttonFUp"},ButtonFDown{"buttonFDown"};
    input ButtonLUp{"buttonLUp"},ButtonLDown{"buttonLDown"},ButtonRUp{"buttonRUp"},ButtonRDown{"buttonRDown"};
    input ButtonL3{"buttonL3"},ButtonR3{"buttonR3"};
    bool installed() const { return iq_detail::call("vex_controller",{"installed"})!=0; }
};

class vision : public sensor {
  public:
    struct object {
        bool exists=false;
        int id=0, centerX=0, centerY=0, originX=0, originY=0, width=0, height=0, angle=0;
    };
    using sensor::sensor;
    int objectCount=0;
    object largestObject;
    std::array<object,24> objects{};
    bool setBrightness(int value) { output("brightness",value); return true; }
    int takeSnapshot(int signature) { return snapshot(iq_detail::number(signature)); }
  protected:
    int snapshot(const std::string &kind) {
        objectCount=std::clamp(int(iq_detail::call("vex_camera_snapshot",{iq_detail::number(port_),kind,"true"})),0,24);
        objects.fill({});
        for (int i=0;i<objectCount;++i) {
            const auto field=[&](const std::string &key) {
                return int(iq_detail::call("vex_camera_property",{iq_detail::number(port_),iq_detail::number(i),key}));
            };
            objects[i]={true,field("id"),field("centerX"),field("centerY"),field("originX"),
                field("originY"),field("width"),field("height"),field("angle")};
        }
        largestObject=objects[0];
        return objectCount;
    }
};

class aivision : public vision {
  public:
    using vision::vision;
    static constexpr const char *ALL_AIOBJS="ai", *ALL_TAGS="tags", *ALL_COLORS="colors", *ALL_CODES="codes";
    struct tagdesc { explicit tagdesc(int value):id(value){} int id; };
    int takeSnapshot(const char *mode) { return snapshot(mode); }
    int takeSnapshot(tagdesc tag) { return snapshot("tag:"+std::to_string(tag.id)); }
    void colorDetection(bool enabled) { output("detectColors",enabled); }
    void tagDetection(bool enabled) { output("detectTags",enabled); }
    void modelDetection(bool enabled) { output("detectModel",enabled); }
};

class brain {
  public:
    class screen {
      public:
        template<class... Args> void print(const char *format, Args... args) {
            char buffer[512]{};
            std::snprintf(buffer,sizeof(buffer),format,args...);
            std::cout << buffer << std::flush;
            iq_detail::call("vex_screen_print",{buffer});
        }
        void clearScreen() { iq_detail::call("vex_screen_clear"); }
        void newLine() { std::cout << std::endl; iq_detail::call("vex_screen_next"); }
        void setCursor(int row,int column) {
            iq_detail::call("vex_screen_cursor",{iq_detail::number(row),iq_detail::number(column)});
        }
        void setPenWidth(int width) { width_=std::max(1,width); }
        void clearLine(int row) { iq_detail::call("vex_screen_clear_row",{iq_detail::number(row)}); }
        void drawPixel(int x,int y) { drawLine(x,y,x,y); }
        void drawRectangle(int x,int y,int w,int h) {
            drawLine(x,y,x+w,y); drawLine(x+w,y,x+w,y+h); drawLine(x+w,y+h,x,y+h); drawLine(x,y+h,x,y);
        }
        void drawCircle(int x,int y,int radius) {
            for(double angle=0;angle<6.283;angle+=.14)
                drawPixel(x+std::lround(radius*std::cos(angle)),y+std::lround(radius*std::sin(angle)));
        }
        void drawLine(int x,int y,int x2,int y2) {
            iq_detail::call("vex_screen_line",{iq_detail::number(x),iq_detail::number(y),iq_detail::number(x2),
                iq_detail::number(y2),iq_detail::number(width_)});
        }
      private:
        int width_=1;
    } Screen;
    class timer {
        double zero_=0;
      public:
        void reset() { zero_=iq_detail::call("vex_time"); }
        double time(timeUnits units=msec) const { return (iq_detail::call("vex_time")-zero_)/(units==sec?1000:1); }
    } Timer;
    struct battery { double capacity() const { return 100; } } Battery;
    void playNote(int octave,int note,int ms) {
        iq_detail::call("vex_play_note",{iq_detail::number(octave),iq_detail::number(note),iq_detail::number(ms)});
    }
};
}
