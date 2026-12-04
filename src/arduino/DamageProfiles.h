#pragma once
#include "CircuitModelSupport.h"
#include "CircuitSolver.h"
#include <cmath>

namespace studio { namespace arduino {
// Educational envelopes, not a prediction of a particular unmarked part's life.
// All limits are internal; user-visible nominal settings retain their meaning.
struct DamageStress { double ratio = 0; double attack = .25; QString reason; };
struct DamageProfile {
    QString kind;
    QList<DamageStress> stress;
    bool applicable = true;
    bool validPins = true;
};
inline DamageProfile damageProfile(const CircuitModelContext &c, const QMap<QString,double> &pinAmps)
{
    DamageProfile profile;
    const QString m=c.definition.model, id=c.component.typeId;
    auto add=[&](double actual,double limit,const QString &reason,double attack=.25) {
        if(limit>0 && std::isfinite(actual)) profile.stress.append({std::abs(actual)/limit,attack,reason});
    };
    auto voltage=[&](const QString &a,const QString &b,double maximum,double reverse=-1.0) {
        if(!c.hasPin(a)||!c.hasPin(b)) {profile.validPins=false;return;}
        const double v=c.relative(a,b);
        if(reverse<0) add(v,maximum,QStringLiteral("Слишком высокое напряжение"),.02);
        else { add(std::max(0.0,v),maximum,QStringLiteral("Слишком высокое напряжение питания"),.02);
               add(std::max(0.0,-v),reverse,QStringLiteral("Перепутана полярность питания"),.02); }
    };
    double maxCurrent=0,power=0;
    for(auto it=pinAmps.begin();it!=pinAmps.end();++it) {
        maxCurrent=std::max(maxCurrent,std::abs(it.value())); power+=c.voltage(it.key())*it.value();
    }
    power=std::max(0.0,power);
    auto current=[&](double limit,double attack=.25) { add(maxCurrent,limit,QStringLiteral("Слишком большой ток"),attack); };
    auto watts=[&](double limit,double attack=1.0) { add(power,limit,QStringLiteral("Перегрев: превышена допустимая мощность"),attack); };
    auto supply=[&](const QString &vp,const QString &gp,double maximum,double amps=.035) {
        voltage(vp,gp,maximum,.5);
        add(pinAmps.value(vp),amps*2,QStringLiteral("Перегрузка питания микросхемы"));
        add(pinAmps.value(gp),amps*2,QStringLiteral("Превышен общий ток микросхемы"));
        const double vcc=std::max(0.0,c.relative(vp,gp));
        for(const auto &pin:c.definition.pins) {
            if(pin.id==vp||pin.id==gp||pin.label.contains("NC")||pin.label.contains(QStringLiteral("не используется"))) continue;
            add(pinAmps.value(pin.id),amps,QStringLiteral("Перегружен сигнальный вывод ")+pin.id);
            const double v=c.relative(pin.id,gp);
            add(std::max(0.0,v),vcc+.5,QStringLiteral("Напряжение сигнального вывода выше питания"),.03);
            add(std::max(0.0,-v),.5,QStringLiteral("Отрицательное напряжение сигнального вывода"),.03);
        }
    };
    if(m=="ground" || m=="peripheral-ir-remote") {
        profile.kind="reference-or-isolated-control"; profile.applicable=false; return profile;
    }
    if(m=="breadboard") { profile.kind="contact-strip"; return profile; } // Current evaluated on its individual ideal contact links.
    if(m=="resistor") {
        profile.kind="resistive-power";
        const double rating=c.number("powerRating",id=="photoresistor"?.1:id=="flex-sensor"?.05:.25);
        watts(rating); voltage("a","b",200); return profile;
    }
    if(m=="potentiometer") { profile.kind="track-and-wiper"; watts(.2); add(pinAmps.value("w"),.02,QStringLiteral("Перегрузка движка потенциометра"));voltage("a","b",100);return profile; }
    if(m=="capacitor") { profile.kind="capacitor-dielectric";voltage("p","n",c.flag("polarized")?16:50,c.flag("polarized")?.5:-1);return profile; }
    if(m=="inductor") { profile.kind="winding";current(.5,1);voltage("p","n",50);return profile; }
    if(m=="led" || m=="peripheral-led-rgb" || m=="peripheral-seven-segment") {
        profile.kind="led-junction"; current(.03,.05);
        if(m=="led") { add(std::max(0.0,-c.relative("p","n")),5,QStringLiteral("Пробой светодиода обратным напряжением"),.02); }
        else {
            const QString common=m=="peripheral-led-rgb"?"COM":"COM1";
            // The common terminal sums several branches: each LED channel has its own limit.
            profile.stress.clear();
            for(const auto &pin:c.definition.pins) if(pin.id!=common && !pin.id.startsWith("COM")) {
                add(pinAmps.value(pin.id),.03,QStringLiteral("Перегрузка светодиодного канала"),.05);
                const double v=(c.flag("commonAnode")?-1:1)*c.relative(pin.id,common);
                add(std::max(0.0,-v),5,QStringLiteral("Обратное напряжение светодиодного канала"),.02);
            }
        }
        return profile;
    }
    if(m=="diode"||m=="zener"||m=="peripheral-photodiode") {
        profile.kind="diode-junction";current(m=="peripheral-photodiode"?.03:.15);watts(m=="zener"?.5:.4);
        if(m!="zener") add(std::max(0.0,-c.relative("p","n")),m=="peripheral-photodiode"?30:50,QStringLiteral("Обратный пробой диода"),.02);
        return profile;
    }
    if(m=="switch"||m=="peripheral-slide-switch"||m.startsWith("peripheral-dip-switch-")||m=="peripheral-keypad-4x4") {
        profile.kind="switch-contacts";current(.2,.5);
        double low=1e100,high=-1e100;for(const auto &p:c.definition.pins){low=std::min(low,c.voltage(p.id));high=std::max(high,c.voltage(p.id));}
        add(high-low,30,QStringLiteral("Пробой изоляции контактов"),.05);return profile;
    }
    if(m=="voltage-source"||m=="analog-solar-cell") { profile.kind="source-overload";current(m=="analog-solar-cell"?.2:id=="battery-9v"?.2:id=="voltage-source"?5:1,1);if(id=="voltage-source")voltage("p","n",30);return profile; }
    if(m=="multimeter"||m=="ammeter"||m=="oscilloscope") {
        profile.kind="instrument-input";voltage("p","n",m=="oscilloscope"||c.parameters.value("mode")=="resistance"?30:600);if(m=="ammeter"||c.parameters.value("mode")=="current")current(1,.02);return profile;
    }
    if(m=="signal-generator") {profile.kind="generator-output";current(.1,1);voltage("p","n",30);return profile;}
    if(m=="arduino") {
        profile.kind="avr-board";voltage("5V","GND",5.5,.5);voltage("3V3","GND",3.6,.5);
        add(std::abs(pinAmps.value("5V")),.5,QStringLiteral("Перегрузка питания платы"),1);
        add(std::abs(pinAmps.value("3V3")),.05,QStringLiteral("Перегрузка выхода 3,3 В платы"),.5);
        double ioTotal=0;
        for(const auto &p:c.definition.pins) {
            if(p.id.startsWith('D')||p.id.startsWith('A')) {
                ioTotal+=std::abs(pinAmps.value(p.id));
                add(pinAmps.value(p.id),.04,QStringLiteral("Перегружен вывод ")+p.id,.25);
                voltage(p.id,"GND",5.5,.5);
            }
        }
        add(ioTotal,.2,QStringLiteral("Превышен общий ток выводов микроконтроллера"),.25);
        if(c.hasPin("VIN"))voltage("VIN","GND",20,.5);return profile;
    }
    if(m.startsWith("digital-")) {
        profile.kind="digital-ic";
        QString vcc,ground;
        for(const auto &p:c.definition.pins) {if(p.label.contains("VCC"))vcc=p.id;if(p.label.contains("GND"))ground=p.id;}
        supply(vcc,ground,m=="digital-cd4511"?18:7,m=="digital-cd4511"?.025:.035);watts(.5);return profile;
    }
    if(m.startsWith("logic-")) {profile.kind="logic-gate";supply("VCC","GND",7);watts(.5);return profile;}
    if(m=="analog-bjt-npn"||m=="analog-bjt-pnp"||m=="analog-darlington"||m=="peripheral-light-sensor") {
        profile.kind="bipolar-transistor";current(m=="analog-darlington"?5:m=="peripheral-light-sensor"?.05:.2);watts(m=="analog-darlington"?2:.5);
        voltage("C","E",m=="analog-darlington"?60:40);
        if(c.hasPin("B")) {const double v=(m=="analog-bjt-pnp"?-1:1)*c.relative("B","E");add(std::max(0.0,-v),5,QStringLiteral("Обратный пробой перехода база–эмиттер"),.02);}return profile;
    }
    if(m.startsWith("analog-mosfet-")) {profile.kind="mosfet";current(id.endsWith("depletion")?10:.2);watts(id.endsWith("depletion")?2:.5);voltage("G","S",20);voltage("D","S",60);return profile;}
    if(m.startsWith("analog-relay-")) {profile.kind="relay-coil-and-contacts";voltage("coil1","coil2",c.number("coilVoltage",5)*1.5);current(1);watts(2);return profile;}
    if(m=="analog-optocoupler") {profile.kind="optocoupler";add(pinAmps.value("1"),.06,QStringLiteral("Перегрузка светодиода оптрона"),.05);voltage("2","1",6);voltage("5","4",30);current(.1);watts(.5);return profile;}
    if(m=="analog-regulator") {profile.kind="regulator";voltage("IN","GND",35,.5);current(1);watts(2);return profile;}
    if(m=="analog-l293d") {profile.kind="motor-driver";voltage("16","4",7,.5);voltage("8","4",36,.5);for(const auto &pin:QStringList{"3","6","11","14"})add(pinAmps.value(pin),.6,QStringLiteral("Перегружен выход драйвера ")+pin);watts(2);return profile;}
    if(m=="analog-timer-555"||m=="analog-timer-556") {profile.kind="timer";voltage(m.endsWith("555")?"8":"14",m.endsWith("555")?"1":"7",18,.5);current(.2);watts(.6);return profile;}
    if(m=="analog-opamp") {profile.kind="opamp";voltage("7","4",36,.5);current(.025);watts(.5);return profile;}
    if(m.startsWith("analog-comparator-")) {profile.kind="comparator";voltage(m.endsWith("lm393")?"8":"3",m.endsWith("lm393")?"4":"12",36,.5);current(.02);watts(.5);return profile;}
    if(m=="peripheral-dc-motor"||m=="peripheral-gearmotor"||m=="peripheral-encoder-motor"||m=="peripheral-vibration-motor") {
        profile.kind="motor-winding";const double v=c.number("nominalVoltage",6);voltage("p","n",v*1.5);current(2*v/std::max(.01,c.number("windingResistance",20)),2);watts(2*v*v/std::max(.01,c.number("windingResistance",20)),2);
        if(c.hasPin("VCC")) {voltage("VCC","GND",6,.5);add(pinAmps.value("VCC"),.1,QStringLiteral("Перегрузка питания энкодера"));}return profile;
    }
    if(m=="stepper-unipolar"||m=="stepper-bipolar") {
        profile.kind="stepper-winding";
        if(m=="stepper-unipolar") {
            for(const auto &pin:QStringList{"A","B","C","D"}) {voltage("COM",pin,c.number("nominalVoltage",5)*1.3);add(pinAmps.value(pin),.13,QStringLiteral("Перегрузка полуобмотки шагового двигателя"),1);}
            watts(1.5,2);
        }else {
            voltage("A1","A2",c.number("ratedCurrent",1)*c.number("windingResistance",3)*1.5);
            voltage("B1","B2",c.number("ratedCurrent",1)*c.number("windingResistance",3)*1.5);
            current(c.number("ratedCurrent",1)*1.25,2);watts(2*c.number("ratedCurrent",1)*c.number("ratedCurrent",1)*c.number("windingResistance",3)*1.5,2);
        }return profile;
    }
    if(m=="stepper-uln2003") {
        profile.kind="stepper-darlington-driver";voltage("VCC","GND",12,.5);
        for(int n=1;n<=7;++n){const auto pin=QStringLiteral("IN%1").arg(n);voltage(pin,"GND",6,.5);add(pinAmps.value(pin),.01,QStringLiteral("Перегрузка входа драйвера"));}
        for(int n=1;n<=4;++n){const auto pin=QStringLiteral("OUT%1").arg(n);voltage(pin,"GND",50,.5);add(pinAmps.value(pin),.5,QStringLiteral("Перегружен выход ULN2003"));}
        watts(2,1);return profile;
    }
    if(m=="stepper-a4988"||m=="stepper-drv8825"||m=="stepper-s2210") {
        profile.kind="stepper-chopper-driver";
        const bool drv=m=="stepper-drv8825",tmc=m=="stepper-s2210";
        voltage(tmc?"VM":"VMOT","GND",tmc?36:drv?45:35,.5);
        if(!drv)voltage(tmc?"VIO":"VDD","GND",5.5,.5);
        const QStringList outputs=m=="stepper-a4988"?QStringList{"1A","1B","2A","2B"}:QStringList{"A1","A2","B1","B2"};
        for(const auto &pin:outputs)add(pinAmps.value(pin),tmc?3:drv?2.5:2,QStringLiteral("Перегружен выход шагового драйвера"),1);
        for(const auto &pin:c.definition.pins)if(pin.id=="STEP"||pin.id=="DIR"||pin.id=="EN"||pin.id.startsWith("MS")||pin.id.startsWith("M0")||pin.id.startsWith("M1")||pin.id.startsWith("M2")||pin.id.startsWith("CFG")||pin.id=="RESET"||pin.id=="SLEEP") {voltage(pin.id,"GND",5.5,.5);add(pinAmps.value(pin.id),.01,QStringLiteral("Перегрузка управляющего входа"));}
        watts(3,2);return profile;
    }
    if(m=="peripheral-lamp") {profile.kind="lamp-filament";voltage("p","n",c.number("nominalVoltage",6)*1.3);watts(c.number("power",1)*1.5,.2);return profile;}
    if(m=="peripheral-piezo") {profile.kind="piezo-dielectric";voltage("p","n",30);return profile;}
    if(m=="peripheral-impact-sensor") {profile.kind="force-film";watts(.05);voltage("a","b",10);return profile;}
    if(m=="peripheral-gas-sensor") {profile.kind="heater-and-film";voltage("H1","H2",5.5);voltage("A1","B1",24);watts(1.2);return profile;}
    if(m.startsWith("peripheral-microbit")) {profile.kind="microbit-board";supply("3V","GND",3.6,.09);for(const auto &p:c.definition.pins)if(p.id.startsWith('P'))add(pinAmps.value(p.id),.015,QStringLiteral("Перегружен вывод ")+p.id);return profile;}
    if(m=="peripheral-attiny-unspecified") {profile.kind="manual-8pin-board";supply(QString::number(int(c.number("powerPin",8))),QString::number(int(c.number("groundPin",4))),5.5,.04);return profile;}
    if(m=="peripheral-lcd-16x2") {profile.kind="lcd-logic";supply("VDD","VSS",6,.06);return profile;}
    if(m=="peripheral-temperature-tmp36") {profile.kind="temperature-ic";supply("VCC","GND",7,.01);return profile;}
    if(m=="peripheral-micro-servo") {profile.kind="servo-controller";supply("VCC","GND",6,.8);return profile;}
    if(m=="peripheral-ir-receiver"||m=="peripheral-ultrasonic-three-pin"||m=="peripheral-pir"||m=="peripheral-soil-moisture"||m=="peripheral-seven-segment-four"||m=="peripheral-lcd-16x2-i2c") {
        profile.kind="sensor-or-display-module";supply("VCC","GND",6,.1);return profile;
    }
    profile.kind="unavailable";profile.applicable=false;return profile;
}
inline bool updateDamage(CircuitModelMemory &memory,const DamageProfile &profile,double dt)
{
    if(memory.numbers.value("damage/failed")>0) return true;
    if(dt<=0||!profile.applicable)return false;
    double dose=memory.numbers.value("damage/dose")*std::exp(-dt/2.0),increase=0;
    QString reason;
    for(const auto &stress:profile.stress) if(stress.ratio>1) {
        const double amount=(stress.ratio*stress.ratio-1)*(-2*std::expm1(-dt/2.0))/std::max(.001,stress.attack);
        if(amount>increase){increase=amount;reason=stress.reason;}
    }
    dose+=increase;memory.numbers["damage/dose"]=dose;
    if(dose>=1) {memory.numbers["damage/failed"]=1;memory.strings["damage/reason"]=reason;return true;}
    return false;
}
}}
