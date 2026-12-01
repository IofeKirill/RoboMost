#pragma once
// Desktop execution adapter for the documented NXC language. NXC sources and
// port constants retain their firmware meanings; this file is never used for
// the physical NXT bytecode target (which is built by the original NBC compiler).
#include "../ev3.h"
#include "../color_math.h"
#include "../screen.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <initializer_list>
#include <limits>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace robomost::nxc {
using byte = std::uint8_t;
using int_t = std::int16_t; using short_t = std::int16_t; using long_t = std::int32_t; using char_t = std::int8_t;
using uint_t = std::uint16_t; using ushort_t = std::uint16_t; using ulong_t = std::uint32_t; using uchar_t = std::uint8_t;
using string = std::string;
using mutex = std::recursive_mutex;
// NXC output groups are firmware enumeration values, NOT bit masks.
inline constexpr int OUT_A=0, OUT_B=1, OUT_C=2, OUT_AB=3, OUT_AC=4, OUT_BC=5, OUT_ABC=6;
inline constexpr int IN_1=0, IN_2=1, IN_3=2, IN_4=3, S1=0, S2=1, S3=2, S4=3;
inline constexpr int BTNEXIT=0, BTNRIGHT=1, BTNLEFT=2, BTNCENTER=3, BTN1=0, BTN2=1, BTN3=2, BTN4=3;
inline constexpr int LCD_LINE1=56, LCD_LINE2=48, LCD_LINE3=40, LCD_LINE4=32,
 LCD_LINE5=24,LCD_LINE6=16,LCD_LINE7=8,LCD_LINE8=0;
inline constexpr int SENSOR_TYPE_NONE=0,SENSOR_TYPE_TOUCH=1,SENSOR_TYPE_LIGHT=3,
 SENSOR_TYPE_LIGHT_ACTIVE=5,SENSOR_TYPE_LIGHT_INACTIVE=6,SENSOR_TYPE_SOUND_DB=7,
 SENSOR_TYPE_SOUND_DBA=8,SENSOR_TYPE_LOWSPEED=10,SENSOR_TYPE_LOWSPEED_9V=11,
 SENSOR_TYPE_COLORFULL=13,SENSOR_TYPE_COLORRED=14,SENSOR_TYPE_COLORGREEN=15,
 SENSOR_TYPE_COLORBLUE=16,SENSOR_TYPE_COLORNONE=17;
inline constexpr int SENSOR_TOUCH=(1<<8)+32,SENSOR_LIGHT=(3<<8)+128,SENSOR_NXTLIGHT=(5<<8)+128,
 SENSOR_SOUND=(7<<8)+128,SENSOR_LOWSPEED=(10<<8),SENSOR_LOWSPEED_9V=(11<<8),
 SENSOR_COLORFULL=(13<<8),SENSOR_COLORRED=(14<<8)+128,SENSOR_COLORGREEN=(15<<8)+128,
 SENSOR_COLORBLUE=(16<<8)+128,SENSOR_COLORNONE=(17<<8)+128;
inline constexpr int SENSOR_MODE_RAW=0,SENSOR_MODE_BOOL=32,SENSOR_MODE_EDGE=64,
 SENSOR_MODE_PULSE=96,SENSOR_MODE_PERCENT=128,SENSOR_MODE_CELSIUS=160,
 SENSOR_MODE_FAHRENHEIT=192,SENSOR_MODE_ROTATION=224;
inline constexpr int OUT_REGMODE_IDLE=0,OUT_REGMODE_SPEED=1,OUT_REGMODE_SYNC=2;
inline constexpr int RESET_NONE=0,RESET_COUNT=8,RESET_BLOCK_COUNT=32,RESET_ROTATION_COUNT=64,RESET_ALL=104;
inline constexpr int OUT_RUNSTATE_IDLE=0,OUT_RUNSTATE_RAMPUP=16,OUT_RUNSTATE_RUNNING=32,OUT_RUNSTATE_RAMPDOWN=64;
inline constexpr int DRAW_OPT_NORMAL=0,DRAW_OPT_CLEAR_WHOLE_SCREEN=1,DRAW_OPT_CLEAR_EXCEPT_STATUS=2,
 DRAW_OPT_INVERT=4,DRAW_OPT_LOGICAL_COPY=0,DRAW_OPT_FILL_SHAPE=32;
inline constexpr int NO_ERR=0,TRUE=1,FALSE=0;
inline constexpr int INPUT_BLACKCOLOR=1,INPUT_BLUECOLOR=2,INPUT_GREENCOLOR=3,
 INPUT_YELLOWCOLOR=4,INPUT_REDCOLOR=5,INPUT_WHITECOLOR=6;
inline constexpr double PI=3.14159265358979323846;

struct ProgramStopped {};
struct TaskStopped {};
struct TaskRestart {};
inline thread_local std::vector<mutex*> heldMutexes;
inline std::recursive_mutex execution;
inline thread_local std::unique_lock<std::recursive_mutex> *executionLock=nullptr;
inline thread_local void (*currentTask)()=nullptr;
inline std::map<void(*)(),::Task> tasks;
inline bool stopping=false;
struct Execution {
    std::unique_lock<std::recursive_mutex> lock{execution};
    std::unique_lock<std::recursive_mutex> *previous=executionLock;
    Execution(){executionLock=&lock;}
    ~Execution(){executionLock=previous;}
};
struct YieldExecution {
    std::unique_lock<std::recursive_mutex> *lock=executionLock;
    bool held=lock&&lock->owns_lock();
    YieldExecution(){if(held)lock->unlock();}
    ~YieldExecution(){if(held)lock->lock();}
};
inline void CheckSleep();
inline void Checkpoint(){
    ev3studio::detail::CheckCancelled();
    if(stopping)throw ProgramStopped{};
    if(executionLock){YieldExecution yield;std::this_thread::yield();}
    ev3studio::detail::CheckCancelled();
    if(stopping)throw ProgramStopped{};
    CheckSleep();
}
inline bool Condition(bool value){Checkpoint();return value;}
inline void Wait(long milliseconds){
    if(milliseconds<0||milliseconds>2147483647L)throw std::invalid_argument("NXC Wait: длительность должна быть 0..2147483647 мс");
    Checkpoint();YieldExecution yield;::Wait(int(milliseconds));
}
inline void Yield(){Wait(0);}
inline long CurrentTick(){Checkpoint();return long(::Time());}
inline long FirstTick(){return 0;}
inline void StartTask(void(*function)()){
    Checkpoint();if(function==currentTask)throw TaskRestart{};
    auto previous=tasks.find(function);
    if(previous!=tasks.end()&&::TaskRunning(previous->second)){::StopTask(previous->second);YieldExecution yield;::WaitTask(previous->second);}
    tasks[function]=::StartTask([function]{Execution context;currentTask=function;
        struct Cleanup {~Cleanup(){while(!heldMutexes.empty()){heldMutexes.back()->unlock();heldMutexes.pop_back();}currentTask=nullptr;}} cleanup;
        for(;;){try{Checkpoint();function();break;}catch(const TaskRestart&){continue;}catch(const TaskStopped&){break;}catch(const ProgramStopped&){break;}}
    });
}
inline void StopTask(void(*function)()){
    Checkpoint();if(function==currentTask)throw TaskStopped{};
    auto found=tasks.find(function);if(found!=tasks.end()){::StopTask(found->second);YieldExecution yield;::WaitTask(found->second);}
}
inline void StopAllTasks(){
    stopping=true;for(auto &entry:tasks)::StopTask(entry.second);throw ProgramStopped{};
}
inline void Stop(bool condition){if(condition)StopAllTasks();}
inline void Acquire(mutex &value){Checkpoint();while(!value.try_lock())Wait(1);heldMutexes.push_back(&value);}
inline void Release(mutex &value){auto found=std::find(heldMutexes.rbegin(),heldMutexes.rend(),&value);if(found==heldMutexes.rend())throw std::logic_error("NXC: Release без Acquire");heldMutexes.erase(std::next(found).base());value.unlock();Checkpoint();}
inline int Run(void(*mainFunction)()){
    Execution context;stopping=false;tasks.clear();::ev3studio::detail::Request("nxt_power",{"on"});StartTask(mainFunction);
    for(;;){
        const auto snapshot=tasks;bool active=false;
        for(const auto &entry:snapshot){if(::TaskRunning(entry.second))active=true;else {YieldExecution yield;::WaitTask(entry.second);}}
        if(!active)break;
        {YieldExecution yield;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
    }
    ::StopAllMotors();return 0;
}
inline int outputMask(int outputs){
    static constexpr int masks[]={1,2,4,3,5,6,7};
    if(outputs<0||outputs>6)throw std::invalid_argument("NXC: выход должен быть OUT_A/OUT_B/OUT_C или OUT_AB/OUT_AC/OUT_BC/OUT_ABC");
    return masks[outputs];
}
inline ::MotorPort motorPort(int output){if(output<0||output>2)throw std::invalid_argument("NXC: нужен один выход OUT_A..OUT_C");return static_cast<::MotorPort>(output);}
inline ::SensorPort inputPort(int input){if(input<0||input>3)throw std::invalid_argument("NXC: вход должен быть IN_1..IN_4");return static_cast<::SensorPort>(input+1);}
inline std::array<double,3> blockOrigins{},rotationOrigins{};
inline std::array<int,4> inputTypes{},inputModes{{SENSOR_MODE_PERCENT,SENSOR_MODE_PERCENT,SENSOR_MODE_PERCENT,SENSOR_MODE_PERCENT}};
inline void reset(int outputs,int flags){
    const int mask=outputMask(outputs);
    for(int p=0;p<3;++p)if(mask&(1<<p)){
        const auto port=motorPort(p);
        if(flags&RESET_COUNT){::ResetMotorEncoder(port);blockOrigins[p]=rotationOrigins[p]=0;}
        if(flags&RESET_BLOCK_COUNT)blockOrigins[p]=::GetMotorEncoder(port);
        if(flags&RESET_ROTATION_COUNT)rotationOrigins[p]=::GetMotorEncoder(port);
    }
}
inline void OnFwdEx(int outputs,double power,int flags){Checkpoint();reset(outputs,flags);const int mask=outputMask(outputs);for(int p=0;p<3;++p)if(mask&(1<<p))::SetMotorPower(motorPort(p),std::clamp(power,-100.,100.));}
inline void OnFwd(int outputs,double power){OnFwdEx(outputs,power,RESET_BLOCK_COUNT);}
inline void OnRevEx(int outputs,double power,int flags){OnFwdEx(outputs,-power,flags);}
inline void OnRev(int outputs,double power){OnRevEx(outputs,power,RESET_BLOCK_COUNT);}
inline void OffEx(int outputs,int flags){Checkpoint();const int mask=outputMask(outputs);for(int p=0;p<3;++p)if(mask&(1<<p))::StopMotor(motorPort(p),true);reset(outputs,flags);}
inline void Off(int outputs){OffEx(outputs,RESET_BLOCK_COUNT);}
inline void CoastEx(int outputs,int flags){Checkpoint();const int mask=outputMask(outputs);for(int p=0;p<3;++p)if(mask&(1<<p))::StopMotor(motorPort(p),false);reset(outputs,flags);}
inline void Coast(int outputs){CoastEx(outputs,RESET_BLOCK_COUNT);}
inline void Float(int outputs){Coast(outputs);}
inline void OnFwdRegEx(int outputs,double power,int mode,int flags){
    if(mode!=OUT_REGMODE_IDLE&&mode!=OUT_REGMODE_SPEED)throw std::invalid_argument("NXC: для синхронизации используй OnFwdSync");
    if(mode==OUT_REGMODE_IDLE){OnFwdEx(outputs,power,flags);return;}
    Checkpoint();reset(outputs,flags);const int mask=outputMask(outputs);for(int p=0;p<3;++p)if(mask&(1<<p))::SetMotorSpeed(motorPort(p),std::clamp(power,-100.,100.));
}
inline void OnFwdReg(int outputs,double power,int mode){OnFwdRegEx(outputs,power,mode,RESET_BLOCK_COUNT);}
inline void OnRevReg(int outputs,double power,int mode){OnFwdReg(outputs,-power,mode);}
inline void OnRevRegEx(int outputs,double power,int mode,int flags){OnFwdRegEx(outputs,-power,mode,flags);}
inline std::array<int,2> pair(int outputs){const int mask=outputMask(outputs);std::array<int,2> ports{};int count=0;for(int p=0;p<3;++p)if(mask&(1<<p)){if(count==2)throw std::invalid_argument("NXC: синхронизация требует ровно два мотора");ports[count++]=p;}if(count!=2)throw std::invalid_argument("NXC: синхронизация требует два мотора");return ports;}
inline void OnFwdSyncEx(int outputs,double power,double turn,int flags){Checkpoint();const auto ports=pair(outputs);reset(outputs,flags);::SetMotorSync(motorPort(ports[0]),motorPort(ports[1]),turn,power);}
inline void OnFwdSync(int outputs,double power,double turn){OnFwdSyncEx(outputs,power,turn,RESET_BLOCK_COUNT);}
inline void OnRevSync(int outputs,double power,double turn){OnFwdSync(outputs,-power,turn);}
inline void OnRevSyncEx(int outputs,double power,double turn,int flags){OnFwdSyncEx(outputs,-power,turn,flags);}
inline void RotateMotorEx(int outputs,double power,double angle,double turn,bool sync,bool stop){
    Checkpoint();if(angle==0)return;if(sync){const auto p=pair(outputs);::SetMotorSyncEncoder(motorPort(p[0]),motorPort(p[1]),turn,angle,power,false);}
    else{const int mask=outputMask(outputs);for(int p=0;p<3;++p)if(mask&(1<<p))::SetMotorDegrees(motorPort(p),std::abs(power),angle*(power<0?-1:1),stop,false);}
    const int mask=outputMask(outputs);for(;;){bool busy=false;for(int p=0;p<3;++p)if(mask&(1<<p))busy|=::IsMotorBusy(motorPort(p));if(!busy)break;Wait(1);}
    if(stop)OffEx(outputs,RESET_NONE);else CoastEx(outputs,RESET_NONE);
}
inline void RotateMotor(int outputs,double power,double angle){RotateMotorEx(outputs,power,angle,0,false,true);}
inline long MotorTachoCount(int output){Checkpoint();return long(std::llround(::GetMotorEncoder(motorPort(output))));}
inline long MotorRotationCount(int output){return long(std::llround(MotorTachoCount(output)-rotationOrigins.at(output)));}
inline long MotorBlockTachoCount(int output){return long(std::llround(MotorTachoCount(output)-blockOrigins.at(output)));}
inline int MotorPower(int output){Checkpoint();return int(std::llround(::GetMotorPower(motorPort(output))));}
inline int MotorActualSpeed(int output){Checkpoint();const double max=170.*6.;return int(std::clamp(std::llround(::GetMotorSpeed(motorPort(output))*100/max),-100LL,100LL));}
inline int MotorRunState(int output){Checkpoint();return ::IsMotorBusy(motorPort(output))?OUT_RUNSTATE_RUNNING:OUT_RUNSTATE_IDLE;}
inline void ResetTachoCount(int outputs){reset(outputs,RESET_COUNT);}
inline void ResetRotationCount(int outputs){reset(outputs,RESET_ROTATION_COUNT);}
inline void ResetBlockTachoCount(int outputs){reset(outputs,RESET_BLOCK_COUNT);}
inline void ResetAllTachoCounts(int outputs){reset(outputs,RESET_ALL);}

inline void SetSensorType(int input,int type){
    inputPort(input);std::string mode;
    switch(type){case SENSOR_TYPE_NONE:break;case SENSOR_TYPE_TOUCH:mode="touch";break;
    case SENSOR_TYPE_LIGHT:case SENSOR_TYPE_LIGHT_ACTIVE:mode="reflected";break;case SENSOR_TYPE_LIGHT_INACTIVE:mode="ambient";break;
    case SENSOR_TYPE_SOUND_DB:mode="dB";break;case SENSOR_TYPE_SOUND_DBA:mode="dBA";break;
    case SENSOR_TYPE_LOWSPEED:case SENSOR_TYPE_LOWSPEED_9V:mode="distanceCm";break;
    case SENSOR_TYPE_COLORFULL:mode="rgb";break;case SENSOR_TYPE_COLORRED:mode="red";break;
    case SENSOR_TYPE_COLORGREEN:mode="green";break;case SENSOR_TYPE_COLORBLUE:mode="blue";break;
    case SENSOR_TYPE_COLORNONE:mode="ambient";break;default:throw std::invalid_argument("NXC: этот тип датчика пока не поддерживается в 2D");}
    Checkpoint();if(!mode.empty())::SetSensorMode(inputPort(input),mode);inputTypes[input]=type;
}
inline void SetSensorMode(int input,int mode){inputPort(input);if(mode!=SENSOR_MODE_RAW&&mode!=SENSOR_MODE_BOOL&&mode!=SENSOR_MODE_PERCENT)throw std::invalid_argument("NXC: в 2D поддерживаются RAW, BOOL и PERCENT; счётчики фронтов и температурные режимы пока недоступны");inputModes[input]=mode;}
inline void SetSensor(int input,int config){SetSensorType(input,(config>>8)&255);SetSensorMode(input,config&255);}
inline void SetSensorTouch(int input){SetSensorType(input,SENSOR_TYPE_TOUCH);SetSensorMode(input,SENSOR_MODE_BOOL);}
inline void SetSensorLight(int input,bool active=true){SetSensorType(input,active?SENSOR_TYPE_LIGHT_ACTIVE:SENSOR_TYPE_LIGHT_INACTIVE);SetSensorMode(input,SENSOR_MODE_PERCENT);}
inline void SetSensorSound(int input,bool db=true){SetSensorType(input,db?SENSOR_TYPE_SOUND_DB:SENSOR_TYPE_SOUND_DBA);SetSensorMode(input,SENSOR_MODE_PERCENT);}
inline void SetSensorLowspeed(int input,bool power=true){SetSensorType(input,power?SENSOR_TYPE_LOWSPEED_9V:SENSOR_TYPE_LOWSPEED);SetSensorMode(input,SENSOR_MODE_RAW);}
inline void SetSensorUltrasonic(int input){SetSensorLowspeed(input);}
inline void SetSensorColorFull(int input){SetSensorType(input,SENSOR_TYPE_COLORFULL);SetSensorMode(input,SENSOR_MODE_RAW);}
inline void SetSensorColorRed(int input){SetSensorType(input,SENSOR_TYPE_COLORRED);SetSensorMode(input,SENSOR_MODE_PERCENT);}
inline void SetSensorColorGreen(int input){SetSensorType(input,SENSOR_TYPE_COLORGREEN);SetSensorMode(input,SENSOR_MODE_PERCENT);}
inline void SetSensorColorBlue(int input){SetSensorType(input,SENSOR_TYPE_COLORBLUE);SetSensorMode(input,SENSOR_MODE_PERCENT);}
inline void SetSensorColorNone(int input){SetSensorType(input,SENSOR_TYPE_COLORNONE);SetSensorMode(input,SENSOR_MODE_PERCENT);}
inline int classifyColor(int input){
    Checkpoint();const auto rgb=::GetSensorValues(inputPort(input));if(rgb.size()<3)throw std::runtime_error("NXC: для номера цвета настрой датчик NXT Color в полном режиме");
    const auto hsv=ev3studio::ColorHSV(rgb[0]/4095.,rgb[1]/4095.,rgb[2]/4095.);
    if(hsv[2]<15)return INPUT_BLACKCOLOR;if(hsv[1]<20)return INPUT_WHITECOLOR;
    if(hsv[0]<30||hsv[0]>=330)return INPUT_REDCOLOR;if(hsv[0]<80)return INPUT_YELLOWCOLOR;if(hsv[0]<165)return INPUT_GREENCOLOR;return INPUT_BLUECOLOR;
}
inline int SensorUS(int input){Checkpoint();return int(std::lround(::GetSensorValue(inputPort(input))));}
inline int SensorRaw(int input){Checkpoint();const double v=::GetSensorValue(inputPort(input));if(inputTypes[input]>=SENSOR_TYPE_COLORRED&&inputTypes[input]<=SENSOR_TYPE_COLORNONE)return int(std::lround(std::clamp(v*1023./4095.,0.,1023.)));return int(std::lround(inputTypes[input]==SENSOR_TYPE_TOUCH?(v!=0?50:1023):std::clamp(1023.*(1-v/100.),0.,1023.)));}
// The 2D world models calibrated percentages, so ADC readings are reconstructed
// without electrical noise or per-device factory calibration.
inline int SensorNormalized(int input){return SensorRaw(input);}
inline int SensorScaled(int input){inputPort(input);if(inputTypes[input]==SENSOR_TYPE_COLORFULL)return classifyColor(input);if(inputModes[input]==SENSOR_MODE_RAW)return SensorRaw(input);Checkpoint();double value=::GetSensorValue(inputPort(input));if(inputTypes[input]>=SENSOR_TYPE_COLORRED&&inputTypes[input]<=SENSOR_TYPE_COLORNONE)value=value*100./4095.;if(inputModes[input]==SENSOR_MODE_BOOL)value=(inputTypes[input]==SENSOR_TYPE_TOUCH?value!=0:value>=50)?1:0;return int(std::lround(value));}
inline int Sensor(int input){return SensorScaled(input);}
inline int SensorType(int input){inputPort(input);return inputTypes[input];}
inline int SensorMode(int input){inputPort(input);return inputModes[input];}
inline void ResetSensor(int input){inputPort(input);}
inline bool ButtonPressed(int button,bool reset){
    if(button<0||button>3)throw std::invalid_argument("NXC: кнопка должна быть BTNEXIT/BTNRIGHT/BTNLEFT/BTNCENTER");
    static constexpr int bits[]={::Back,::Right,::Left,::Enter};Checkpoint();if(reset)::GetButtonPressCount(static_cast<::BrickButton>(bits[button]),true);return ::ButtonPressed(static_cast<::BrickButton>(bits[button]));
}
inline int BatteryLevel(){Checkpoint();return int(std::lround(::GetBatteryVoltage()*1000));}
inline ev3studio::display::Framebuffer screen;
inline void presentScreen(){
    static constexpr char hex[]="0123456789abcdef";string frame;frame.reserve(1600);
    for(int page=0;page<8;++page)for(int x=0;x<100;++x){unsigned int value=0;for(int bit=0;bit<8;++bit)if(screen.pixel(x,page*8+bit))value|=1u<<bit;frame.push_back(hex[value>>4]);frame.push_back(hex[value&15]);}
    ev3studio::detail::Request("nxt_screen_frame",{frame});
}
inline void ClearScreen(){Checkpoint();screen.clear();ev3studio::detail::Request("screen_clear");presentScreen();}
inline int TextOut(int x,int y,const string &text,int options=DRAW_OPT_NORMAL){
    Checkpoint();if(options&(DRAW_OPT_CLEAR_WHOLE_SCREEN|DRAW_OPT_CLEAR_EXCEPT_STATUS))ClearScreen();
    int column=x;const int top=56-y;
    for(std::size_t at=0;at<text.size();){
        const unsigned char lead=static_cast<unsigned char>(text[at]);const std::size_t count=lead<128?1:(lead&0xe0)==0xc0?2:(lead&0xf0)==0xe0?3:(lead&0xf8)==0xf0?4:1;
        ev3studio::display::Framebuffer glyph;glyph.text(0,0,text.substr(at,count),::ScreenFont::Tiny);at+=std::min(count,text.size()-at);
        for(int yy=0;yy<8;++yy)for(int xx=0;xx<6;++xx){
            const bool ink=xx<5&&yy<7&&glyph.pixel(xx,yy);const int px=column+xx,py=top+yy;
            if(px>=0&&px<100&&py>=0&&py<64)screen.pixel(px,py,(options&DRAW_OPT_INVERT)?(ink?ev3studio::display::Ink::Invert:ev3studio::display::Ink::White):(ink?ev3studio::display::Ink::Black:ev3studio::display::Ink::White));
        }
        column+=6;
    }
    presentScreen();ev3studio::detail::Request("screen_text",{std::to_string(x),std::to_string(top),text});return 0;
}
inline int PointOut(int x,int y,int options=DRAW_OPT_NORMAL){Checkpoint();if(options&3)ClearScreen();if(x>=0&&x<100&&y>=0&&y<64)screen.pixel(x,63-y,(options&DRAW_OPT_INVERT)?ev3studio::display::Ink::Invert:ev3studio::display::Ink::Black);presentScreen();return 0;}
inline int LineOut(int x1,int y1,int x2,int y2,int options=DRAW_OPT_NORMAL){Checkpoint();if(options&3)ClearScreen();screen.line(x1,63-y1,x2,63-y2,(options&DRAW_OPT_INVERT)?ev3studio::display::Ink::Invert:ev3studio::display::Ink::Black);presentScreen();return 0;}
inline int RectOut(int x,int y,int width,int height,int options=DRAW_OPT_NORMAL){Checkpoint();if(options&3)ClearScreen();screen.rectangle(x,64-y-height,width,height,(options&DRAW_OPT_FILL_SHAPE)!=0,(options&DRAW_OPT_INVERT)?ev3studio::display::Ink::Invert:ev3studio::display::Ink::Black);presentScreen();return 0;}
inline int CircleOut(int x,int y,int radius,int options=DRAW_OPT_NORMAL){Checkpoint();if(options&3)ClearScreen();screen.ellipse(x-radius,63-y-radius,radius*2+1,radius*2+1,(options&DRAW_OPT_FILL_SHAPE)!=0,(options&DRAW_OPT_INVERT)?ev3studio::display::Ink::Invert:ev3studio::display::Ink::Black);presentScreen();return 0;}
template<class T> inline int NumOut(int x,int y,const T &number,int options=DRAW_OPT_NORMAL){std::ostringstream out;out.imbue(std::locale::classic());out<<number;return TextOut(x,y,out.str(),options);}
inline int soundVolume=4;
inline ::Task soundWorker;
inline bool soundFile=false;
inline void cancelSoundWorker(){auto worker=soundWorker;soundWorker=::Task{};if(worker.Valid()){::StopTask(worker);::WaitTask(worker);}}
inline int PlayTone(int frequency,int duration){Checkpoint();cancelSoundWorker();soundFile=false;::PlayTone(frequency,duration,soundVolume*25);return 0;}
inline int PlayToneEx(int frequency,int duration,int volume,bool loop){if(volume<0||volume>4||duration<0||(loop&&duration==0))throw std::invalid_argument("NXC: неверная громкость или длительность тона");Checkpoint();cancelSoundWorker();soundFile=false;if(!loop){::PlayTone(frequency,duration,volume*25);return 0;}soundWorker=::StartTask([=]{for(;;){::PlayTone(frequency,duration,volume*25);::Wait(duration);}});return 0;}
inline int StopSound(){Checkpoint();cancelSoundWorker();::StopSound();return 0;}


inline string NumToStr(double value){std::ostringstream stream;stream.imbue(std::locale::classic());stream<<std::setprecision(12)<<value;return stream.str();}
inline double StrToNum(const string &value){char *end=nullptr;const double number=std::strtod(value.c_str(),&end);return end==value.c_str()?0:number;}
inline int StrLen(const string &value){return int(value.size());}
inline string SubStr(const string &value,int start,int length){if(start<0||length<0)return {};return std::size_t(start)>=value.size()?string():value.substr(std::size_t(start),std::size_t(length));}
inline string StrCat(){return {};}
template<class...Rest>string StrCat(const string &first,const Rest&...rest){return first+StrCat(rest...);}
inline int Random(unsigned int maximum=0){static std::mt19937 engine{0x4e5854};return maximum?int(engine()%maximum):int(engine()%65536)-32768;}
inline double abs(double x){return std::fabs(x);}inline double sqrt(double x){return std::sqrt(x);}
inline double sin(double x){return std::sin(x);}inline double cos(double x){return std::cos(x);}inline double tan(double x){return std::tan(x);}
inline double asin(double x){return std::asin(x);}inline double acos(double x){return std::acos(x);}inline double atan(double x){return std::atan(x);}
inline double log(double x){return std::log(x);}inline double log10(double x){return std::log10(x);}inline double exp(double x){return std::exp(x);}
inline double floor(double x){return std::floor(x);}inline double ceil(double x){return std::ceil(x);}inline long trunc(double x){return long(std::trunc(x));}
inline double pow(double x,double y){return std::pow(x,y);}
inline int sign(double x){return (x>0)-(x<0);}

template<class T>class Array {
    std::vector<T> values;
  public:
    using value_type=T;
    Array()=default;Array(std::initializer_list<T> init):values(init){checkSize(values.size());}
    explicit Array(std::size_t count):values(checkSize(count)){}
    static std::size_t checkSize(std::size_t count){if(count>65536)throw std::length_error("NXC: массив 2D не может содержать больше 65536 элементов");return count;}
    std::size_t size()const{return values.size();}
    typename std::vector<T>::reference operator[](long i){if(i<0||std::size_t(i)>=size())throw std::out_of_range("NXC: индекс массива за пределами его размера");return values[std::size_t(i)];}
    typename std::vector<T>::const_reference operator[](long i)const{if(i<0||std::size_t(i)>=size())throw std::out_of_range("NXC: индекс массива за пределами его размера");return values[std::size_t(i)];}
    void push(const T&value){checkSize(size()+1);values.push_back(value);}
    void assign(long count,const T&value){if(count<0)throw std::out_of_range("NXC: размер массива не может быть отрицательным");values.assign(checkSize(std::size_t(count)),value);}
};
template<class T>int ArrayLen(const Array<T>&a){return int(a.size());}
template<class T,class U>void append(Array<T>&out,const U&value){out.push(T(value));}
template<class T>void append(Array<T>&out,const Array<T>&value){for(std::size_t i=0;i<value.size();++i)out.push(value[long(i)]);}
template<class T,class...V>void ArrayBuild(Array<T>&out,const V&...values){Array<T> result;(append(result,values),...);out=std::move(result);}
template<class T,class U>void ArrayInit(Array<T>&out,const U&value,long count){out.assign(count,T(value));}
template<class T>void ArraySubset(Array<T>&out,const Array<T>&source,long start,long length){if(start<0||length<0||std::size_t(start)>source.size())throw std::out_of_range("NXC: неверный диапазон массива");Array<T> result;for(long i=start;i<start+length&&std::size_t(i)<source.size();++i)result.push(source[i]);out=std::move(result);}
} // namespace robomost::nxc

#include "nxc_extended.h"
