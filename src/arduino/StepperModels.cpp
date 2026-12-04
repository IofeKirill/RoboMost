#include "CircuitModelSupport.h"
#include "CircuitSolver.h"
#include <QStringList>
#include <cmath>

namespace studio { namespace arduino {
namespace {
using C = CircuitModelContext;
constexpr double Pi = 3.14159265358979323846;
bool isMotor(const C &c) { return c.definition.model == "stepper-unipolar" || c.definition.model == "stepper-bipolar"; }
bool isDriver(const C &c) { return c.definition.model == "stepper-a4988" || c.definition.model == "stepper-drv8825" || c.definition.model == "stepper-s2210"; }
bool tmc(const C &c) { return c.definition.model == "stepper-s2210"; }
bool drv(const C &c) { return c.definition.model == "stepper-drv8825"; }
double number(C &c, const char *key, double fallback, double minimum, double maximum)
{
    const auto value = c.parameters.value(QLatin1String(key));
    const double n = value.toDouble(fallback);
    if ((!value.isUndefined() && !value.isDouble()) || !std::isfinite(n) || n < minimum || n > maximum)
        c.result.error = QStringLiteral("Недопустимый параметр «%1» детали «%2».").arg(QLatin1String(key), c.definition.name);
    return std::clamp(n, minimum, maximum);
}
double logicVoltage(const C &c) { return tmc(c) ? c.relative("VIO", "GND") : drv(c) ? 3.3 : c.relative("VDD", "GND"); }
double motorVoltage(const C &c) { return c.relative(tmc(c) ? "VM" : "VMOT", "GND"); }
bool high(const C &c, const QString &pin) { return c.relative(pin, "GND") > (drv(c) ? 1.6 : .5 * std::max(2.2, logicVoltage(c))); }
bool ready(const C &c)
{
    const double v = motorVoltage(c), logic = logicVoltage(c);
    return v >= (tmc(c) ? 4.5 : drv(c) ? 8.2 : 8.0) && v <= (tmc(c) ? 36.0 : drv(c) ? 45.0 : 35.0) &&
           (drv(c) || (logic >= (tmc(c) ? 2.2 : 3.0) && logic <= 5.5));
}
int microsteps(const C &c)
{
    if (tmc(c)) return 8 << ((high(c, "CFG0") ? 1 : 0) + (high(c, "CFG1") ? 2 : 0));
    const QString a = drv(c) ? "M0" : "MS1", b = drv(c) ? "M1" : "MS2", d = drv(c) ? "M2" : "MS3";
    const int bits = (high(c,a) ? 1 : 0) | (high(c,b) ? 2 : 0) | (high(c,d) ? 4 : 0);
    if (drv(c)) { const int resolutions[]{1,2,4,8,16,32,32,32}; return resolutions[bits]; }
    const int resolutions[]{1,2,4,8,1,1,1,16}; return resolutions[bits]; // Undefined A4988 combinations are not promised as extra modes.
}
struct DriverState { double fullSteps = 0; bool step = false, reset = false, awake = false, enabled = false, rising = false; int division = 1; };
DriverState projected(const C &c)
{
    DriverState state;
    state.division = microsteps(c);
    state.fullSteps = c.memory.numbers.value("stepper/fullSteps");
    state.step = high(c,"STEP");
    state.reset = !tmc(c) && !high(c,"RESET");
    state.awake = ready(c) && (tmc(c) || high(c,"SLEEP"));
    state.enabled = state.awake && !state.reset && (tmc(c) ? c.relative("EN","GND") < logicVoltage(c) * .7 : !high(c,"EN"));
    if (!ready(c) || state.reset) state.fullSteps = 0;
    state.rising = state.awake && !state.reset && state.step && !c.memory.numbers.value("stepper/stepHigh");
    if (state.rising) state.fullSteps += (high(c,"DIR") ? 1.0 : -1.0) * (tmc(c) ? -1.0 : 1.0) / state.division;
    return state;
}
// Average current regulation, with a finite voltage compliance. The smooth
// transition has a positive Jacobian and remains passive at a clamped output.
// No chopping waveform, winding inductance, load inertia or exact driver loss
// is claimed. Electrical output power is drawn from the actual motor supply.
struct BridgePower { double watts=0, outputSlope=0, supplySlope=0; };
BridgePower bridge(C &c, const QString &a, const QString &b, double target, double targetSlope, double supply)
{
    const double v = c.relative(a,b), sign = target >= 0 ? 1.0 : -1.0;
    const double limit = std::max(0.0, supply - .6), width = .20;
    const double z = std::clamp((sign * v - limit) / width, -30.0, 30.0);
    const double tangent = std::tanh(z), factor = .5 * (1.0 - tangent);
    const double transition = .5 / width * (1.0 - tangent*tangent);
    const double current = -target * factor + v * 1e-8;
    const double g = std::abs(target) * transition + 1e-8;
    const double gs = -targetSlope * factor - target * transition;
    c.conductance(a,b,g);
    const auto vm=tmc(c)?QStringLiteral("VM"):QStringLiteral("VMOT");
    c.transconductance(a,b,vm,"GND",gs);
    c.current(a,b,current - g*v - gs*supply);
    // Common mode only; no appreciable current can enter an open winding.
    c.resistor(a,"GND",1e8); c.resistor(b,"GND",1e8);
    const double power=-current*v;
    return power>0?BridgePower{power,-current-v*g,-v*gs}:BridgePower{};
}
QString compactNumber(double value,int decimals)
{
    if(std::abs(value)<.5*std::pow(10.0,-decimals))value=0;
    auto text=QString::number(value,'f',decimals);
    while(text.endsWith('0'))text.chop(1);
    if(text.endsWith('.'))text.chop(1);
    return text;
}
void readout(C &c)
{
    const auto &m=c.memory.numbers;
    const double steps=m.value("stepper/motorSteps"), perRev=c.number("stepsPerRevolution",c.definition.model=="stepper-unipolar"?2048:200);
    const double angle=steps*360.0/std::max(1.0,perRev);
    double wrapped=std::fmod(angle,360.0); if(wrapped<0)wrapped+=360.0;
    c.result.states[c.component.id]=angle;
    c.result.states[c.component.id+"/shaftAngleDegrees"]=wrapped;
    c.result.states[c.component.id+"/stepCount"]=steps;
    c.result.texts[c.component.id]=QStringLiteral("%1° · %2 шаг.").arg(compactNumber(angle,2),compactNumber(steps,6));
}
ComponentDefinition &component(QList<ComponentDefinition> &entries,const QString &id,const QString &name,const QString &model,const QJsonObject &defaults,const QStringList &pins)
{
    ComponentDefinition d; d.id=id;d.name=name;
    d.category=id.startsWith("stepper-driver-")?QStringLiteral("Силовые элементы"):QStringLiteral("Выходы");
    d.model=model;d.defaults=defaults;d.implemented=true;d.insertable=false;
    for(int i=0;i<pins.size();++i)d.pins.append({pins[i],pins[i],QPointF((i/8)*70,(i%8)*10)});
    d.status=QStringLiteral("Учебная электрическая модель шагового привода; положение по токам обмоток");
    d.libraries=QStringList{"Stepper","AccelStepper","GyverStepper"};
    entries.append(d);return entries.last();
}
}

void configureStepperModels(QList<ComponentDefinition> &entries)
{
    auto &small=component(entries,"stepper-28byj48",QStringLiteral("Шаговый двигатель 28BYJ-48"),"stepper-unipolar",{{"stepsPerRevolution",2048.0},{"windingResistance",50.0},{"nominalVoltage",5.0}}, {"COM","A","B","C","D"});
    small.status=QStringLiteral("5 В, четыре полуобмотки и общий вывод; номинально 2048 полных шага на оборот (редуктор 64:1)");
    auto &nema=component(entries,"stepper-nema17",QStringLiteral("Шаговый двигатель NEMA 17"),"stepper-bipolar",{{"stepsPerRevolution",200.0},{"windingResistance",3.0},{"ratedCurrent",1.0}}, {"A1","A2","B1","B2"});
    nema.status=QStringLiteral("Учебный биполярный двигатель: 200 полных шагов/об., две обмотки; NEMA 17 задаёт размер корпуса");
    auto &uln=component(entries,"stepper-driver-uln2003",QStringLiteral("Драйвер ULN2003"),"stepper-uln2003",{}, {"IN1","IN2","IN3","IN4","IN5","IN6","IN7","VCC","GND","OUT1","OUT2","OUT3","OUT4","COM"});
    uln.status=QStringLiteral("Семь входов Дарлингтона; OUT1…OUT4 и общий COM в разъёме 28BYJ-48");
    component(entries,"stepper-driver-a4988","A4988","stepper-a4988",{{"currentLimit",.5}}, {"EN","MS1","MS2","MS3","RESET","SLEEP","STEP","DIR","VMOT","GND_M","2B","2A","1A","1B","VDD","GND"});
    component(entries,"stepper-driver-drv8825","DRV8825","stepper-drv8825",{{"currentLimit",.5}}, {"EN","M0","M1","M2","RESET","SLEEP","STEP","DIR","VMOT","GND_M","B2","B1","A1","A2","FAULT","GND"});
    auto &s=component(entries,"stepper-driver-s2210",QStringLiteral("S2210 (TMC2210)"),"stepper-s2210",{{"currentLimit",.65}}, {"EN","CFG0","CFG1","CFG2","CFG5","NC","STEP","DIR","VM","GND_M","B1","B2","A2","A1","VIO","GND","INDEX","ERROR"});
    s.status=QStringLiteral("STEP/DIR, настройка CFG; по умолчанию 1/8 шага; без UART/SPI, направление противоположно A4988/DRV8825");
}

bool stampStepperModel(C &c)
{
    if(isMotor(c)) {
        const double r=number(c,"windingResistance",c.definition.model=="stepper-unipolar"?50:3,.1,10000);
        number(c,"stepsPerRevolution",c.definition.model=="stepper-unipolar"?2048:200,4,100000);
        if(c.definition.model=="stepper-unipolar")for(const auto &pin:QStringList{"A","B","C","D"})c.resistor("COM",pin,r);
        else {c.resistor("A1","A2",r);c.resistor("B1","B2",r);}
        return true;
    }
    if(c.definition.model=="stepper-uln2003") {
        c.resistor("COM","VCC",.01);
        for(int n=1;n<=7;++n) {
            const QString in=QStringLiteral("IN%1").arg(n),out=QStringLiteral("OUT%1").arg(n);
            c.resistor(in,"GND",1e6);
            if(c.relative(in,"GND")>1.2)c.drive(in,"GND",1.2,2700);
            if(n>4)continue;
            if(c.relative(in,"GND")>2.0 && c.relative(out,"GND")>.8)c.drive(out,"GND",.8,.8);
            if(c.relative("VCC",out)>2.0) {c.resistor("VCC",out,1000);c.current("VCC",out,-.002);}
        }
        return true;
    }
    if(!isDriver(c))return false;
    c.resistor("GND_M","GND",.01);
    const QString vm=tmc(c)?"VM":"VMOT";
    c.resistor(vm,"GND",1e6);
    for(const auto &pin:QStringList{"STEP","DIR"})c.resistor(pin,"GND",100000);
    if(tmc(c)) {
        for(const auto &pin:QStringList{"CFG0","CFG1"})c.resistor(pin,"GND",100000);
        for(const auto &pin:QStringList{"CFG2","CFG5"})c.resistor(pin,"VIO",100000);
        c.resistor("EN","GND",100000);c.resistor("EN","VIO",100000);
        c.resistor("VIO","GND",1000);
    }else {
        for(const auto &pin:drv(c)?QStringList{"EN","M0","M1","M2","RESET","SLEEP"}:QStringList{"EN","MS1","MS2","MS3"})c.resistor(pin,"GND",pin=="SLEEP"?1e6:100000);
        if(drv(c))c.resistor("FAULT","SLEEP",10000);
        else {c.resistor("SLEEP","VDD",100000);c.resistor("VDD","GND",1000);}
    }
    const auto state=projected(c);
    const double limit=number(c,"currentLimit",tmc(c)?.65:.5,.01,tmc(c)?3.0:drv(c)?2.5:2.0);
    // Continuous quiescent load also below UVLO avoids an on/off DC solve loop.
    c.resistor(vm,"GND",2400);
    if(state.enabled) {
        double amplitude=limit;
        if(tmc(c)) {
            amplitude*=.75; // Onboard CFG4 is pulled low.
            if(!high(c,"CFG2"))amplitude*=11.75/24.0;
            const double lastStep=state.rising?c.time:c.memory.numbers.value("stepper/lastStepTime",c.time);
            if(c.time-lastStep>.10)amplitude*=.5; // Onboard CFG6 high/CFG7 low hold reduction.
        }
        const double phase=Pi*.25+state.fullSteps*Pi*.5, supply=motorVoltage(c);
        const double minimum=tmc(c)?4.5:drv(c)?8.2:8.0;
        // Average restart duty near UVLO; the real fast restart/chopping is
        // deliberately replaced by this continuous educational envelope.
        const double margin=supply-minimum, factor=std::clamp(margin/.8,0.0,1.0);
        const double slope=margin>0 && margin<.8?amplitude/.8:0;
        amplitude*=factor;
        const QString a1=drv(c)||tmc(c)?"A1":"1A",a2=drv(c)||tmc(c)?"A2":"1B";
        const QString b1=drv(c)||tmc(c)?"B1":"2A",b2=drv(c)||tmc(c)?"B2":"2B";
        const auto pa=bridge(c,a1,a2,amplitude*std::cos(phase),slope*std::cos(phase),supply);
        const auto pb=bridge(c,b1,b2,amplitude*std::sin(phase),slope*std::sin(phase),supply);
        const double power=pa.watts+pb.watts, inputCurrent=power/supply;
        const double ga=pa.outputSlope/supply,gb=pb.outputSlope/supply;
        const double gs=(pa.supplySlope+pb.supplySlope)/supply-power/(supply*supply);
        c.conductance(vm,"GND",gs);
        c.transconductance(vm,"GND",a1,a2,ga);c.transconductance(vm,"GND",b1,b2,gb);
        c.current(vm,"GND",inputCurrent-gs*supply-ga*c.relative(a1,a2)-gb*c.relative(b1,b2));
    }
    if(tmc(c)) {
        if(!ready(c))c.resistor("ERROR","GND",20);
        if(ready(c)&&std::abs(std::remainder(state.fullSteps,4.0))<.5/state.division)c.resistor("INDEX","GND",20);
    }
    return true;
}

void updateStepperModel(C &c)
{
    if(isDriver(c)) {
        const auto state=projected(c);
        c.memory.numbers["stepper/fullSteps"]=state.fullSteps;
        c.memory.numbers["stepper/stepHigh"]=state.step?1:0;
        if(state.rising||!c.memory.numbers.contains("stepper/lastStepTime"))c.memory.numbers["stepper/lastStepTime"]=c.time;
        c.result.states[c.component.id]=state.enabled?1:0;
        c.result.states[c.component.id+"/stepCount"]=state.fullSteps;
        c.result.states[c.component.id+"/microsteps"]=state.division;
        c.result.texts[c.component.id]=!ready(c)?QStringLiteral("Проверь питание"):state.enabled?QStringLiteral("1/%1 шага").arg(state.division):QStringLiteral("Выходы отключены");
        return;
    }
    if(c.definition.model=="stepper-uln2003") {
        int bits=0;for(int n=1;n<=4;++n)if(c.relative(QStringLiteral("IN%1").arg(n),"GND")>2)bits|=1<<(n-1);
        c.result.states[c.component.id]=bits;
        for(int n=1;n<=4;++n)c.result.states[c.component.id+QStringLiteral("/channel%1").arg(n)]=(bits&(1<<(n-1)))?1:0;
        return;
    }
    if(!isMotor(c))return;
    const double resistance=c.number("windingResistance",c.definition.model=="stepper-unipolar"?50:3);
    double a=0,b=0;
    if(c.definition.model=="stepper-unipolar") {
        const double ia=c.relative("COM","A")/resistance,ib=c.relative("COM","B")/resistance,ic=c.relative("COM","C")/resistance,id=c.relative("COM","D")/resistance;
        a=ia-ic;b=ib-id;
        c.result.currents[c.component.id]=std::abs(ia)+std::abs(ib)+std::abs(ic)+std::abs(id);
    }else {
        a=c.relative("A1","A2")/resistance;b=c.relative("B1","B2")/resistance;
        c.result.currents[c.component.id]=std::max(std::abs(a),std::abs(b));
    }
    auto &memory=c.memory.numbers;
    const double magnitude=std::hypot(a,b);
    if(magnitude>.005) {
        const double phase=std::atan2(b,a);
        if(memory.value("stepper/fieldValid")) {
            const double delta=std::remainder(phase-memory.value("stepper/fieldPhase"),2*Pi);
            // A half-turn field reversal has no defined torque direction. One
            // open winding must not manufacture revolutions from +/-A alone.
            if(std::abs(delta)<Pi-.01)memory["stepper/motorSteps"]+=delta/(Pi*.5);
        }
        memory["stepper/fieldPhase"]=phase;memory["stepper/fieldValid"]=1;
    }else memory["stepper/fieldValid"]=0;
    readout(c);
}
}}
