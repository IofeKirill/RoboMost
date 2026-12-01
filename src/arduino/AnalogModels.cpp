#include "CircuitModelSupport.h"
#include "CircuitSolver.h"
#include "ComponentAppearance.h"
#include <cmath>

namespace studio { namespace arduino {
namespace {
QString s(int number) { return QString::number(number); }
using Labels = QMap<QString, QString>;

ComponentDefinition &configure(QList<ComponentDefinition> &entries, const QString &id,
                               const QString &name, const QString &model,
                               const QList<PinDefinition> &pins, const QJsonObject &defaults = {})
{
    for (auto &entry : entries) if (entry.id == id) {
        entry.name = name; entry.model = model; entry.pins = pins;
        entry.defaults = defaults; entry.implemented = true; entry.insertable = true;
        entry.status = QStringLiteral("Учебная электрическая модель с огибающей повреждения; без паразитных эффектов");
        return entry;
    }
    ComponentDefinition entry;
    entry.id = id; entry.name = name; entry.model = model; entry.pins = pins;
    entry.defaults = defaults; entry.implemented = true; entry.insertable = true;
    entry.category = QStringLiteral("Силовые элементы");
    entry.status = QStringLiteral("Учебная электрическая модель с огибающей повреждения; без паразитных эффектов");
    entries.append(entry);
    return entries.last();
}

QList<PinDefinition> dip(const QString &id, int count, const Labels &labels)
{
    auto pins = ComponentAppearance::pins(id);
    if (pins.isEmpty()) for (int pin=1; pin<=count; ++pin) {
        const int column = pin<=count/2 ? pin-1 : count-pin;
        pins.append({s(pin),s(pin),QPointF(column*10,pin<=count/2?0:-30)});
    }
    for (auto &pin : pins) pin.label = pin.id + QStringLiteral(" — ") + labels.value(pin.id,QStringLiteral("не используется"));
    return pins;
}

QList<PinDefinition> three(const QStringList &ids, const QStringList &labels, bool power)
{
    QList<PinDefinition> result;
    for (int i=0;i<3;++i) result.append({ids[i],labels[i],QPointF(power?4.347826+i*10:3+i*10,40)});
    return result;
}

bool positive(CircuitModelContext &c, const QString &key, double fallback, bool allowZero=false)
{
    const auto value=c.parameters.value(key);
    const double number=value.toDouble(fallback);
    if ((!value.isUndefined()&&!value.isDouble()) || !std::isfinite(number) ||
        (allowZero?number<0:number<=0)) {
        c.result.error=QStringLiteral("Недопустимый параметр «%1» у детали «%2».").arg(key,c.definition.name);
        return false;
    }
    return true;
}

// Continuous piecewise-linear diode. The same linearization is used for
// standalone LEDs by the base solver; the transistor model adds controlled
// collector current and therefore reacts to its actual base circuit.
void diode(CircuitModelContext &c,const QString &anode,const QString &cathode,
           double vf=0.7,double ron=10.0)
{
    if(c.relative(anode,cathode)>vf) {
        c.conductance(anode,cathode,1/ron);
        c.current(anode,cathode,-vf/ron);
    } else c.resistor(anode,cathode,1e10);
}

double diodeCurrent(const CircuitModelContext &c,const QString &anode,const QString &cathode,
                    double vf=0.7,double ron=10.0)
{
    return std::max(0.0,(c.relative(anode,cathode)-vf)/ron);
}

void limitedCollector(CircuitModelContext &c,const QString &collector,const QString &emitter,
                      double demanded,double saturation=0.15,double ron=1.0,double sign=1.0)
{
    const double vce=sign*c.relative(collector,emitter);
    const double available=std::max(0.0,(vce-saturation)/ron);
    if(demanded>0 && demanded>=available) {
        c.conductance(collector,emitter,1/ron);
        c.current(collector,emitter,-sign*saturation/ron);
    } else if(demanded>0) c.current(collector,emitter,sign*demanded);
    else c.resistor(collector,emitter,1e10);
}

struct TimerPins { QString ground,supply,trigger,threshold,reset,control,discharge,output,key; };
QList<TimerPins> timers(const QString &model)
{
    if(model=="analog-timer-555") return {{"1","8","2","6","4","5","7","3","q"}};
    return {{"7","14","6","2","4","3","1","5","q1"},
            {"7","14","8","12","10","11","13","9","q2"}};
}

bool timerNext(const CircuitModelContext &c,const TimerPins &p)
{
    const double supply=c.relative(p.supply,p.ground);
    if(supply<4.5 || supply>16 || c.relative(p.reset,p.ground)<0.7) return false;
    const double control=c.relative(p.control,p.ground);
    if(c.relative(p.trigger,p.ground)<control*.5) return true;
    if(c.relative(p.threshold,p.ground)>control) return false;
    return c.memory.numbers.value(p.key,0)>0.5;
}

struct ComparatorPins { QString plus,minus,out; };
QList<ComparatorPins> comparators(const QString &model)
{
    if(model=="analog-comparator-lm393") return {{"3","2","1"},{"5","6","7"}};
    return {{"7","6","1"},{"5","4","2"},{"9","8","14"},{"11","10","13"}};
}

void bjts(CircuitModelContext &c)
{
    const bool pnp=c.definition.model=="analog-bjt-pnp";
    const bool darlington=c.definition.model=="analog-darlington";
    const double sign=pnp?-1:1, vf=darlington?1.3:0.65;
    const double beta=darlington?1000:100, rbe=10, saturation=darlington?.7:.15;
    const double vbe=sign*c.relative("B","E"),vce=sign*c.relative("C","E");
    diode(c,pnp?"E":"B",pnp?"B":"E",vf,rbe);
    diode(c,pnp?"C":"B",pnp?"B":"C",vf,rbe);
    c.resistor("C","E",1e9);
    const double ib=std::max(0.0,(vbe-vf)/rbe);
    const double active=beta*ib;
    const double available=std::max(0.0,(vce-saturation));
    if(ib>0 && vce>saturation) {
        if(active<available) {
            c.transconductance("C","E","B","E",beta/rbe);
            c.current("C","E",-sign*beta*vf/rbe);
        } else {
            c.conductance("C","E",1.0);
            c.current("C","E",-sign*saturation);
        }
    }
}

void mosfet(CircuitModelContext &c)
{
    const bool p=c.definition.model=="analog-mosfet-p";
    const bool power=c.definition.id.endsWith("-depletion"); // Stable legacy id; pictured device is enhancement G-D-S.
    const double sign=p?-1:1,threshold=2.0,k=power?1.0:.05;
    const double vgs=c.relative("G","S"),vds=c.relative("D","S");
    const double over=sign*vgs-threshold,drain=sign*vds;
    c.resistor("G","S",1e10);
    c.resistor("D","S",1e9);
    diode(c,p?"D":"S",p?"S":"D",.7,1);
    if(over<=0) return;
    double amps,gm,gds;
    if(drain<over) { amps=k*(over*drain-.5*drain*drain);gm=k*drain;gds=k*(over-drain); }
    else { amps=.5*k*over*over;gm=k*over;gds=1e-9; }
    c.conductance("D","S",gds);
    c.transconductance("D","S","G","S",gm);
    c.current("D","S",sign*amps-gm*vgs-gds*vds);
}
}

void configureAnalogModels(QList<ComponentDefinition> &entries)
{
    configure(entries,"timer-555",QStringLiteral("Таймер 555"),"analog-timer-555",
        dip("timer-555",8,{{"1","GND — общий"},{"2","TRIG — запуск"},{"3","OUT — выход"},{"4","RESET — сброс"},
                          {"5","CONT — порог"},{"6","THRES — порог выключения"},{"7","DISCH — разряд"},{"8","VCC — питание"}}));
    configure(entries,"timer-556",QStringLiteral("Двойной таймер 556"),"analog-timer-556",
        dip("timer-556",14,{{"1","DISCH1 — разряд"},{"2","THRES1 — порог"},{"3","CONT1 — управление"},{"4","RESET1 — сброс"},
                           {"5","OUT1 — выход"},{"6","TRIG1 — запуск"},{"7","GND — общий"},{"8","TRIG2 — запуск"},
                           {"9","OUT2 — выход"},{"10","RESET2 — сброс"},{"11","CONT2 — управление"},{"12","THRES2 — порог"},
                           {"13","DISCH2 — разряд"},{"14","VCC — питание"}}));
    auto &op=configure(entries,"opamp",QStringLiteral("Операционный усилитель (выводы 741)"),"analog-opamp",
        dip("opamp",8,{{"1","OFFSET — баланс"},{"2","IN− — инвертирующий вход"},{"3","IN+ — неинвертирующий вход"},
                       {"4","V− — минус питания"},{"5","OFFSET — баланс"},{"6","OUT — выход"},{"7","V+ — плюс питания"},{"8","NC — не подключён"}}));
    op.status=QStringLiteral("Выводы 741; усиление и ограничение по питанию. Баланс, полоса и скорость нарастания не моделируются");
    configure(entries,"comparator-lm339","LM339","analog-comparator-lm339",
        dip("comparator-lm339",14,{{"1","OUT1 — открытый коллектор"},{"2","OUT2 — открытый коллектор"},{"3","VCC — питание"},
             {"4","IN2−"},{"5","IN2+"},{"6","IN1−"},{"7","IN1+"},{"8","IN3−"},{"9","IN3+"},{"10","IN4−"},{"11","IN4+"},
             {"12","GND — общий"},{"13","OUT4 — открытый коллектор"},{"14","OUT3 — открытый коллектор"}}));
    configure(entries,"comparator-lm393","LM393","analog-comparator-lm393",
        dip("comparator-lm393",8,{{"1","OUT1 — открытый коллектор"},{"2","IN1−"},{"3","IN1+"},{"4","GND — общий"},
             {"5","IN2+"},{"6","IN2−"},{"7","OUT2 — открытый коллектор"},{"8","VCC — питание"}}));
    configure(entries,"optocoupler-4n35",QStringLiteral("Оптрон 4N35"),"analog-optocoupler",
        dip("optocoupler-4n35",6,{{"1","A — анод"},{"2","K — катод"},{"3","NC — не подключён"},
                                {"4","E — эмиттер"},{"5","C — коллектор"},{"6","B — база"}}));
    const QStringList bjtIds{"C","B","E"},bjtLabels{QStringLiteral("C — коллектор"),QStringLiteral("B — база"),QStringLiteral("E — эмиттер")};
    configure(entries,"transistor-npn",QStringLiteral("Транзистор NPN"),"analog-bjt-npn",three(bjtIds,bjtLabels,false));
    configure(entries,"transistor-pnp",QStringLiteral("Транзистор PNP"),"analog-bjt-pnp",three(bjtIds,bjtLabels,false));
    configure(entries,"darlington-tip120","TIP120","analog-darlington",
        three({"B","C","E"},{bjtLabels[1],bjtLabels[0],bjtLabels[2]},true));
    for(const auto &channel:QStringList{"n","p"}) {
        const QString type=channel=="n"?QStringLiteral("N"):QStringLiteral("P");
        configure(entries,"mosfet-"+channel,type+QStringLiteral("-канальный MOSFET"),"analog-mosfet-"+channel,
            three({"D","G","S"},{QStringLiteral("D — сток"),QStringLiteral("G — затвор"),QStringLiteral("S — исток")},false));
        auto &power=configure(entries,"mosfet-"+channel+"-depletion",type+QStringLiteral("-канальный MOSFET (силовой)"),"analog-mosfet-"+channel,
            three({"G","D","S"},{QStringLiteral("G — затвор"),QStringLiteral("D — сток"),QStringLiteral("S — исток")},true));
        power.status=QStringLiteral("Силовой MOSFET обогащённого типа, выводы G–D–S по изображению; исторический id сохранён");
    }
    auto &spdt=configure(entries,"relay-spdt",QStringLiteral("Однополюсное реле"),"analog-relay-spdt",
        {{"coil1",QStringLiteral("Катушка 1"),{7,7}},{"coil2",QStringLiteral("Катушка 2"),{7,37}},
         {"COM",QStringLiteral("COM — общий контакт"),{58.5,7}},{"NC",QStringLiteral("NC — замкнут без питания"),{17.5,7}},
         {"NO",QStringLiteral("NO — замкнут при включении"),{58.5,37}}},{{"coilVoltage",5.0},{"coilResistance",70.0}});
    spdt.insertable=false; // Functional case terminals, not an asserted manufacturer's breadboard footprint.
    auto &dpdt=configure(entries,"relay-dpdt",QStringLiteral("Двухполюсное реле"),"analog-relay-dpdt",
        {{"coil1",QStringLiteral("Катушка 1"),{4,4}},{"coil2",QStringLiteral("Катушка 2"),{4,38}},
         {"COM1",QStringLiteral("COM1 — общий контакт"),{40,7}},{"NC1",QStringLiteral("NC1 — замкнут без питания"),{50,7}},
         {"NO1",QStringLiteral("NO1 — замкнут при включении"),{60,7}},{"COM2",QStringLiteral("COM2 — общий контакт"),{40,35}},
         {"NC2",QStringLiteral("NC2 — замкнут без питания"),{50,35}},{"NO2",QStringLiteral("NO2 — замкнут при включении"),{60,35}}},
        {{"coilVoltage",5.0},{"coilResistance",100.0}});
    dpdt.insertable=false;
    for(const auto &id:QStringList{"regulator-5v","regulator-3v3"})
        configure(entries,id,id=="regulator-5v"?QStringLiteral("Стабилизатор 5 В"):QStringLiteral("Стабилизатор 3,3 В"),"analog-regulator",
            three({"IN","GND","OUT"},{QStringLiteral("IN — вход"),QStringLiteral("GND — общий"),QStringLiteral("OUT — выход")},true));
    configure(entries,"motor-driver-l293d","L293D","analog-l293d",
        dip("motor-driver-l293d",16,{{"1","EN1,2 — разрешение"},{"2","IN1"},{"3","OUT1"},{"4","GND"},{"5","GND"},
              {"6","OUT2"},{"7","IN2"},{"8","VCC2 — питание моторов"},{"9","EN3,4 — разрешение"},{"10","IN3"},
              {"11","OUT3"},{"12","GND"},{"13","GND"},{"14","OUT4"},{"15","IN4"},{"16","VCC1 — питание логики"}}));
    auto &solar=configure(entries,"solar-cell",QStringLiteral("Солнечная батарея"),"analog-solar-cell",
        {{"n",QStringLiteral("− — минус"),{73.2,9.6}},{"p",QStringLiteral("+ — плюс"),{77.6,9.6}}},
        {{"illumination",100.0},{"openCircuitVoltage",5.0},{"internalResistance",25.0}});
    solar.category=QStringLiteral("Питание");solar.insertable=false;
    auto &resistor=configure(entries,"resistor-power-5w",QStringLiteral("Резистор 5 Вт"),"resistor",
        {{"a",QStringLiteral("Вывод 1"),{0,0}},{"b",QStringLiteral("Вывод 2"),{50,0}}},
        {{"resistance",1000.0},{"powerRating",5.0}});
    resistor.category=QStringLiteral("Пассивные элементы");
}

bool stampAnalogModel(CircuitModelContext &c)
{
    const auto model=c.definition.model;
    if(!model.startsWith("analog-")) return false;
    if(model=="analog-solar-cell") {
        if(!positive(c,"openCircuitVoltage",5)||!positive(c,"internalResistance",25)||!positive(c,"illumination",100,true)) return true;
        const double light=std::clamp(c.number("illumination",100)/100,0.0,1.0);
        c.drive("p","n",c.number("openCircuitVoltage",5)*light,c.number("internalResistance",25));
    } else if(model.startsWith("analog-timer-")) {
        for(const auto &p:timers(model)) {
            c.resistor(p.supply,p.control,5000);c.resistor(p.control,p.ground,10000);
            const double supply=c.relative(p.supply,p.ground);
            const bool powered=supply>=4.5&&supply<=16;
            const bool state=powered&&c.memory.numbers.value(p.key,0)>.5;
            if(powered) c.drive(p.output,p.ground,state?std::max(0.0,supply-1.0):0.1,25);
            c.resistor(p.discharge,p.ground,!powered||state?1e10:10);
        }
    } else if(model=="analog-opamp") {
        c.resistor("7","4",1e7);
        c.resistor("3","4",1e8);c.resistor("2","4",1e8);
        const double supply=c.relative("7","4");
        if(supply>=3) {
            const double midpoint=supply*.5,span=std::max(.1,midpoint-1.0),gain=10000.0,g=.01;
            const double diff=c.relative("3","2"),t=std::tanh(gain*diff/span);
            const double target=midpoint+span*t,derivative=gain*(1-t*t);
            c.conductance("6","4",g);
            c.transconductance("6","4","3","2",-g*derivative);
            c.current("6","4",-g*(target-derivative*diff));
        }
    } else if(model.startsWith("analog-comparator-")) {
        const QString ground=model.endsWith("lm393")?"4":"12",supply=model.endsWith("lm393")?"8":"3";
        c.resistor(supply,ground,1e7);
        const double volts=c.relative(supply,ground);
        for(const auto &p:comparators(model)) {
            c.resistor(p.plus,ground,1e9);c.resistor(p.minus,ground,1e9);
            const bool sink=volts>=2&&c.relative(p.plus,p.minus)<0;
            c.resistor(p.out,ground,sink?10.0:1e10);
        }
    } else if(model=="analog-optocoupler") {
        diode(c,"1","2",1.2,10);diode(c,"6","4",.65,10);
        const double photocurrent=diodeCurrent(c,"1","2",1.2,10)+100*diodeCurrent(c,"6","4",.65,10);
        c.resistor("5","4",1e10);
        limitedCollector(c,"5","4",photocurrent,.2,5);
    } else if(model.startsWith("analog-bjt-")||model=="analog-darlington") bjts(c);
    else if(model.startsWith("analog-mosfet-")) mosfet(c);
    else if(model.startsWith("analog-relay-")) {
        if(!positive(c,"coilVoltage",5)||!positive(c,"coilResistance",70)) return true;
        c.resistor("coil1","coil2",c.number("coilResistance",70));
        const bool on=c.memory.numbers.value("closed",0)>.5;
        if(model.endsWith("spdt")) { c.resistor("COM","NC",on?1e10:.05);c.resistor("COM","NO",on?.05:1e10); }
        else for(const auto &index:QStringList{"1","2"}) { c.resistor("COM"+index,"NC"+index,on?1e10:.05);c.resistor("COM"+index,"NO"+index,on?.05:1e10); }
    } else if(model=="analog-regulator") {
        const double input=c.relative("IN","GND"),output=c.relative("OUT","GND");
        const double nominal=c.definition.id=="regulator-5v"?5:3.3;
        const double target=std::clamp(input-1.5,0.0,nominal),r=.1,limit=1.0;
        const double derivative=input>1.5&&input<nominal+1.5?1.0:0.0;
        if(input>0) {
            const double demanded=(target-output)/r;
            if(demanded>limit) {c.current("OUT","GND",-limit);c.current("IN","GND",limit+.005);}
            else {
                c.conductance("OUT","GND",1/r);
                c.transconductance("OUT","GND","IN","GND",-derivative/r);
                c.current("OUT","GND",-(target-derivative*input)/r);
                if(demanded>0) {
                    c.transconductance("IN","GND","OUT","GND",-1/r);
                    c.conductance("IN","GND",derivative/r);
                    c.current("IN","GND",(target-derivative*input)/r+.005);
                }
            }
        } else c.resistor("OUT","GND",1e9);
    } else if(model=="analog-l293d") {
        c.resistor("4","5",.01);c.resistor("4","12",.01);c.resistor("4","13",.01);
        c.resistor("16","4",1e7);c.resistor("8","4",1e7);
        const double logic=c.relative("16","4"),motor=c.relative("8","4");
        if(logic>=4 && motor>=2) {
            const QList<QStringList> channels{{"1","2","3"},{"1","7","6"},{"9","10","11"},{"9","15","14"}};
            for(const auto &p:channels) if(c.relative(p[0],"4")>2.0) {
                const bool high=c.relative(p[1],"4")>2.0;
                c.drive(p[2],"4",high?std::max(0.0,motor-1.2):.8,2.0);
            }
        }
    }
    return true;
}

void updateAnalogModel(CircuitModelContext &c)
{
    const auto model=c.definition.model;
    if(!model.startsWith("analog-")) return;
    if(model=="analog-solar-cell") {
        const double target=c.number("openCircuitVoltage",5)*std::clamp(c.number("illumination",100)/100,0.0,1.0);
        c.result.currents[c.component.id]=(c.relative("p","n")-target)/c.number("internalResistance",25);
        c.result.states[c.component.id]=std::clamp(c.number("illumination",100)/100,0.0,1.0);
    } else if(model.startsWith("analog-timer-")) {
        for(const auto &p:timers(model)) {
            c.memory.numbers[p.key]=timerNext(c,p)?1:0;
            c.result.states[c.component.id+"/"+p.output]=c.relative(p.output,p.ground)>.5*c.relative(p.supply,p.ground)?1:0;
        }
    } else if(model.startsWith("analog-relay-")) {
        const double voltage=std::abs(c.relative("coil1","coil2")),nominal=c.number("coilVoltage",5);
        bool on=c.memory.numbers.value("closed",0)>.5;
        if(voltage>=nominal*.7) on=true;else if(voltage<nominal*.2) on=false;
        c.memory.numbers["closed"]=on?1:0;
        c.result.currents[c.component.id]=c.relative("coil1","coil2")/c.number("coilResistance",70);
        c.result.states[c.component.id]=on?1:0;
    } else if(model=="analog-opamp") c.result.states[c.component.id]=c.relative("6","4");
    else if(model.startsWith("analog-comparator-")) {
        const QString ground=model.endsWith("lm393")?"4":"12";
        for(const auto &p:comparators(model)) c.result.states[c.component.id+"/"+p.out]=c.relative(p.out,ground);
    } else if(model=="analog-regulator") {
        const double nominal=c.definition.id=="regulator-5v"?5:3.3;
        const double target=std::clamp(c.relative("IN","GND")-1.5,0.0,nominal);
        const double current=std::clamp((target-c.relative("OUT","GND"))/.1,0.0,1.0);
        c.result.currents[c.component.id]=current;c.result.states[c.component.id]=c.relative("OUT","GND");
        if(current>.95)c.result.warnings.append(QStringLiteral("Стабилизатор: ток близок к пределу учебной модели 1 А."));
    } else if(model=="analog-optocoupler") {
        c.result.currents[c.component.id]=diodeCurrent(c,"1","2",1.2,10);
        c.result.states[c.component.id]=std::clamp(c.result.currents[c.component.id]/.01,0.0,1.0);
    } else if(model=="analog-l293d") {
        c.result.states[c.component.id]=c.relative("3","6");
        for(const auto &out:QStringList{"3","6","11","14"}) c.result.states[c.component.id+"/"+out]=c.relative(out,"4");
    } else if(model.startsWith("analog-bjt-")||model=="analog-darlington") {
        const bool pnp=model=="analog-bjt-pnp",darlington=model=="analog-darlington";
        const double sign=pnp?-1:1,vf=darlington?1.3:.65,saturation=darlington?.7:.15;
        const double base=std::max(0.0,(sign*c.relative("B","E")-vf)/10),limit=std::max(0.0,sign*c.relative("C","E")-saturation);
        c.result.currents[c.component.id]=sign*std::min(base*(darlington?1000:100),limit);
        c.result.states[c.component.id]=base>1e-8?1:0;
    } else if(model.startsWith("analog-mosfet-")) {
        const double sign=model.endsWith("-p")?-1:1,over=sign*c.relative("G","S")-2,drain=sign*c.relative("D","S");
        const bool power=c.definition.id.endsWith("-depletion");const double k=power?1:.05;
        const double amps=over<=0?0:drain<over?k*(over*drain-.5*drain*drain):.5*k*over*over;
        const double body=model.endsWith("-p")?diodeCurrent(c,"D","S",.7,1):-diodeCurrent(c,"S","D",.7,1);
        c.result.currents[c.component.id]=sign*amps+body;c.result.states[c.component.id]=over>0?1:0;
        if(std::abs(c.result.currents[c.component.id])>(power?5:.2)) c.result.warnings.append(QStringLiteral("Ток MOSFET превышает номинальный диапазон учебной модели; нагрев не рассчитывается."));
    }
}

}}
