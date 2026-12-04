#include "CircuitModelSupport.h"
#include "CircuitSolver.h"
#include "I2cSlaveModel.h"
#include <QJsonArray>
#include <QSet>
#include <cmath>

namespace studio { namespace arduino {
namespace {
// Pin assignments are DIP/SO top-view assignments, not the order of the image
// leads. Sources: Nexperia 74HC/HCT data sheets and TI CD74HC283/CD74HC93,
// SN74HC595, CD4511B and PCF8574. Links are retained in the validation test.
struct Gate { QList<int> inputs; int output; };
struct Chip {
    QString id;
    int pinCount = 14, vcc = 14, ground = 7;
    QString operation;
    QList<Gate> gates;
    QMap<int, QString> functions;
};

const QList<Chip> &chips()
{
    static const QList<Chip> list = [] {
        QList<Chip> result;
        const QList<Gate> quad{{{1,2},3},{{4,5},6},{{9,10},8},{{12,13},11}};
        const QList<Gate> triple{{{1,2,13},12},{{3,4,5},6},{{9,10,11},8}};
        const QList<Gate> dual{{{1,2,4,5},6},{{9,10,12,13},8}};
        const QList<Gate> hex{{{1},2},{{3},4},{{5},6},{{9},8},{{11},10},{{13},12}};
        const auto gate = [&](const char *name, const char *operation, const QList<Gate> &bank) {
            Chip chip; chip.id=QStringLiteral("ic-")+QLatin1String(name); chip.operation=QLatin1String(operation); chip.gates=bank;
            int index=1;
            for (const auto &g:bank) {
                for (int n=0;n<g.inputs.size();++n)
                    chip.functions.insert(g.inputs[n], QString::number(index)+QChar('A'+n)+QStringLiteral(" — вход"));
                chip.functions.insert(g.output,QString::number(index)+QStringLiteral("Y — выход"));
                ++index;
            }
            result.append(chip);
        };
        gate("74hc00","nand",quad); gate("74hc02","nor",{{{2,3},1},{{5,6},4},{{8,9},10},{{11,12},13}});
        gate("74hc08","and",quad); gate("74hc32","or",quad); gate("74hc86","xor",quad);
        gate("74hc04","not",hex); gate("74hc14","schmitt-not",hex); gate("74hc132","schmitt-nand",quad);
        gate("74hc10","nand",triple); gate("74hc11","and",triple); gate("74hc27","nor",triple);
        gate("74hc20","nand",dual); gate("74hc21","and",dual);
        const auto sequential = [&](const char *name,int count,int vcc,int ground,const QMap<int,QString> &functions) {
            Chip chip; chip.id=QStringLiteral("ic-")+QLatin1String(name); chip.pinCount=count; chip.vcc=vcc; chip.ground=ground; chip.functions=functions; result.append(chip);
        };
        sequential("74hc73",14,4,11,{{1,"1CP — такт, спад"},{2,"/1R — сброс"},{3,"1K — вход"},{5,"2CP — такт, спад"},{6,"/2R — сброс"},{7,"2J — вход"},{8,"/2Q — инверсный выход"},{9,"2Q — выход"},{10,"2K — вход"},{12,"1Q — выход"},{13,"/1Q — инверсный выход"},{14,"1J — вход"}});
        sequential("74hc74",14,14,7,{{1,"/1CLR — сброс"},{2,"1D — данные"},{3,"1CLK — такт, фронт"},{4,"/1PRE — установка"},{5,"1Q — выход"},{6,"/1Q — инверсный выход"},{8,"/2Q — инверсный выход"},{9,"2Q — выход"},{10,"/2PRE — установка"},{11,"2CLK — такт, фронт"},{12,"2D — данные"},{13,"/2CLR — сброс"}});
        sequential("74hc75",16,5,12,{{1,"/1Q — инверсный выход"},{2,"1D — данные"},{3,"2D — данные"},{4,"LE34 — разрешение 3/4"},{6,"3D — данные"},{7,"4D — данные"},{8,"/4Q — инверсный выход"},{9,"4Q — выход"},{10,"3Q — выход"},{11,"/3Q — инверсный выход"},{13,"LE12 — разрешение 1/2"},{14,"/2Q — инверсный выход"},{15,"2Q — выход"},{16,"1Q — выход"}});
        sequential("74hc93",14,5,10,{{1,"CP1 — такт делителя 8, спад"},{2,"MR1 — сброс"},{3,"MR2 — сброс"},{8,"Q2 — выход"},{9,"Q1 — выход"},{11,"Q3 — выход"},{12,"Q0 — выход делителя 2"},{14,"CP0 — такт делителя 2, спад"}});
        sequential("74hc283",16,16,8,{{1,"S2 — сумма, бит 2"},{2,"B2 — вход, бит 2"},{3,"A2 — вход, бит 2"},{4,"S1 — сумма, бит 1"},{5,"A1 — вход, бит 1"},{6,"B1 — вход, бит 1"},{7,"C0 — перенос на входе"},{9,"C4 — перенос на выходе"},{10,"S4 — сумма, бит 4"},{11,"B4 — вход, бит 4"},{12,"A4 — вход, бит 4"},{13,"S3 — сумма, бит 3"},{14,"A3 — вход, бит 3"},{15,"B3 — вход, бит 3"}});
        sequential("74hc595",16,16,8,{{1,"QB — выход 1"},{2,"QC — выход 2"},{3,"QD — выход 3"},{4,"QE — выход 4"},{5,"QF — выход 5"},{6,"QG — выход 6"},{7,"QH — выход 7"},{9,"QH′ — последовательный выход"},{10,"/SRCLR — сброс сдвига"},{11,"SRCLK — такт сдвига"},{12,"RCLK — защёлкнуть выходы"},{13,"/OE — разрешить выходы"},{14,"SER — последовательный вход"},{15,"QA — выход 0"}});
        sequential("74hc4017",16,16,8,{{1,"Q5 — выход 5"},{2,"Q1 — выход 1"},{3,"Q0 — выход 0"},{4,"Q2 — выход 2"},{5,"Q6 — выход 6"},{6,"Q7 — выход 7"},{7,"Q3 — выход 3"},{9,"Q8 — выход 8"},{10,"Q4 — выход 4"},{11,"Q9 — выход 9"},{12,"/Q5–9 — перенос"},{13,"CP1 — запрет / такт по спаду"},{14,"CP0 — такт по фронту"},{15,"MR — сброс"}});
        sequential("cd4511",16,16,8,{{1,"B — BCD, бит 1"},{2,"C — BCD, бит 2"},{3,"/LT — проверка сегментов"},{4,"/BL — погасить сегменты"},{5,"LE — запомнить цифру"},{6,"D — BCD, бит 3"},{7,"A — BCD, бит 0"},{9,"e — сегмент"},{10,"d — сегмент"},{11,"c — сегмент"},{12,"b — сегмент"},{13,"a — сегмент"},{14,"g — сегмент"},{15,"f — сегмент"}});
        sequential("pcf8574",16,16,8,{{1,"A0 — адрес, бит 0"},{2,"A1 — адрес, бит 1"},{3,"A2 — адрес, бит 2"},{4,"P0 — вход/выход"},{5,"P1 — вход/выход"},{6,"P2 — вход/выход"},{7,"P3 — вход/выход"},{9,"P4 — вход/выход"},{10,"P5 — вход/выход"},{11,"P6 — вход/выход"},{12,"P7 — вход/выход"},{13,"/INT — прерывание, открытый сток"},{14,"SCL — такт I²C"},{15,"SDA — данные I²C"}});
        return result;
    }();
    return list;
}

const Chip *chipFor(const QString &id)
{
    for (const auto &chip:chips()) if(chip.id==id) return &chip;
    return nullptr;
}

QString p(int pin) { return QString::number(pin); }
double supply(CircuitModelContext &c,const Chip &chip) { return c.relative(p(chip.vcc),p(chip.ground)); }
bool powered(double volts,const Chip &chip)
{
    const double minimum=chip.id==QLatin1String("ic-cd4511")?3.0:chip.id==QLatin1String("ic-pcf8574")?2.5:2.0;
    const double maximum=chip.id==QLatin1String("ic-cd4511")?15.0:6.0;
    return std::isfinite(volts)&&volts>=minimum&&volts<=maximum;
}
bool input(CircuitModelContext &c,const Chip &chip,int pin,bool schmitt=false)
{
    const double v=c.relative(p(pin),p(chip.ground)),vcc=supply(c,chip);
    if(!schmitt) return v>vcc*0.5;
    // A sampled, ratio-based hysteresis model, not a voltage-accurate SPICE model.
    const bool old=c.memory.numbers.value(QStringLiteral("in%1").arg(pin),0)>0.5;
    return old ? v>vcc*0.35 : v>=vcc*0.65;
}
bool previousInput(const CircuitModelContext &c,int pin,bool current)
{
    return c.memory.numbers.value(QStringLiteral("in%1").arg(pin),current?1:0)>0.5;
}
void setOutput(CircuitModelContext &c,const Chip &chip,int pin,bool high,double resistance=25)
{
    // Switching the output to an actual supply node preserves load current and
    // prevents an unpowered IC from synthesizing a source referenced to ground.
    c.resistor(p(pin),p(high?chip.vcc:chip.ground),resistance);
}
bool stored(CircuitModelContext &c,const QString &name) { return c.memory.numbers.value(name,0)>0.5; }
int storedInt(CircuitModelContext &c,const QString &name,int fallback=0) { return int(c.memory.numbers.value(name,fallback)); }
void state(CircuitModelContext &c,const QString &name,double value)
{
    c.result.states.insert(c.component.id+QLatin1Char('/')+name,value);
}
int pcfPortValue(CircuitModelContext &c,const Chip &chip)
{
    const int io[]{4,5,6,7,9,10,11,12};int bits=0;
    for(int i=0;i<8;++i)if(input(c,chip,io[i]))bits|=1<<i;
    return bits;
}
int pcfAddress(CircuitModelContext &c,const Chip &chip)
{
    return 0x20|(input(c,chip,1)?1:0)|(input(c,chip,2)?2:0)|(input(c,chip,3)?4:0);
}
void pcfWrite(CircuitModelContext &c,quint8 value)
{
    c.memory.numbers.insert("pcf/latch",value);
    c.memory.numbers.insert("pcf/interrupt",0);
    // A port deliberately changed by the write is not an external input event.
    c.memory.numbers.insert("pcf/ignoreChange",1);
}
quint8 pcfRead(CircuitModelContext &c,const Chip &chip)
{
    const int value=pcfPortValue(c,chip);
    c.memory.numbers.insert("pcf/ports",value);
    c.memory.numbers.insert("pcf/interrupt",0);
    return quint8(value);
}

QMap<int,bool> outputs(CircuitModelContext &c,const Chip &chip)
{
    QMap<int,bool> result;
    const auto hi=[&](int pin) { return input(c,chip,pin); };
    if(!chip.gates.isEmpty()) {
        const bool schmitt=chip.operation.startsWith(QLatin1String("schmitt-"));
        for(const auto &g:chip.gates) {
            bool all=true,any=false,parity=false;
            for(const int pin:g.inputs) {const bool high=input(c,chip,pin,schmitt);all=all&&high;any=any||high;parity=parity!=high;}
            const bool value=chip.operation.endsWith(QLatin1String("nand"))?!all:chip.operation=="nor"?!any:
                chip.operation=="and"?all:chip.operation=="or"?any:chip.operation=="xor"?parity:!any;
            result.insert(g.output,value);
        }
    } else if(chip.id=="ic-74hc73") {
        const int reset[]{2,6},q[]{12,9},nq[]{13,8};
        for(int i=0;i<2;++i) { const bool value=hi(reset[i])&&stored(c,QStringLiteral("q%1").arg(i)); result.insert(q[i],value);result.insert(nq[i],!value); }
    } else if(chip.id=="ic-74hc74") {
        const int clear[]{1,13},preset[]{4,10},q[]{5,9},nq[]{6,8};
        for(int i=0;i<2;++i) {
            const bool clr=!hi(clear[i]),pre=!hi(preset[i]);
            const bool value=clr?false:pre?true:stored(c,QStringLiteral("q%1").arg(i));
            result.insert(q[i],pre||value);result.insert(nq[i],clr||!value);
        }
    } else if(chip.id=="ic-74hc75") {
        const int d[]{2,3,6,7},enable[]{13,13,4,4},q[]{16,15,10,9},nq[]{1,14,11,8};
        for(int i=0;i<4;++i) {const bool value=hi(enable[i])?hi(d[i]):stored(c,QStringLiteral("q%1").arg(i));result.insert(q[i],value);result.insert(nq[i],!value);}
    } else if(chip.id=="ic-74hc93") {
        const bool reset=hi(2)&&hi(3);
        const int a=reset?0:storedInt(c,"a"),b=reset?0:storedInt(c,"b");
        result.insert(12,a!=0);result.insert(9,(b&1)!=0);result.insert(8,(b&2)!=0);result.insert(11,(b&4)!=0);
    } else if(chip.id=="ic-74hc283") {
        const int ap[]{5,3,14,12},bp[]{6,2,15,11},sp[]{4,1,13,10}; int a=0,b=0;
        for(int i=0;i<4;++i) {if(hi(ap[i]))a|=1<<i;if(hi(bp[i]))b|=1<<i;}
        const int sum=a+b+(hi(7)?1:0);
        for(int i=0;i<4;++i)result.insert(sp[i],(sum&(1<<i))!=0);
        result.insert(9,sum>15);
    } else if(chip.id=="ic-74hc595") {
        const int latched=storedInt(c,"latch"),shift=hi(10)?storedInt(c,"shift"):0, qp[]{15,1,2,3,4,5,6,7};
        if(!hi(13)) for(int i=0;i<8;++i)result.insert(qp[i],(latched&(1<<i))!=0);
        result.insert(9,(shift&128)!=0);
    } else if(chip.id=="ic-74hc4017") {
        const int count=hi(15)?0:storedInt(c,"count")%10,qp[]{3,2,4,7,10,1,5,6,9,11};
        for(int i=0;i<10;++i)result.insert(qp[i],count==i);
        result.insert(12,count<5);
    } else if(chip.id=="ic-cd4511") {
        const int dp[]{7,1,2,6},sp[]{13,12,11,10,9,15,14}; int digit=0;
        for(int i=0;i<4;++i)if(hi(dp[i]))digit|=1<<i;
        if(hi(5))digit=storedInt(c,"digit");
        // Bits are a..g. Invalid BCD codes blank all segments, as specified.
        static const int segments[]{0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
        const int mask=!hi(3)?0x7f:!hi(4)?0:digit<10?segments[digit]:0;
        for(int i=0;i<7;++i)result.insert(sp[i],(mask&(1<<i))!=0);
    }
    return result;
}

void updateSequential(CircuitModelContext &c,const Chip &chip)
{
    const auto hi=[&](int pin) { return input(c,chip,pin); };
    const auto rise=[&](int pin) {const bool now=hi(pin);return now&&!previousInput(c,pin,now);};
    const auto fall=[&](int pin) {const bool now=hi(pin);return !now&&previousInput(c,pin,now);};
    if(chip.id=="ic-74hc73") {
        const int clock[]{1,5},reset[]{2,6},jp[]{14,7},kp[]{3,10};
        for(int i=0;i<2;++i) {
            const QString key=QStringLiteral("q%1").arg(i); bool value=stored(c,key);
            if(!hi(reset[i]))value=false;
            else if(fall(clock[i])) {const bool j=hi(jp[i]),k=hi(kp[i]);if(j&&k)value=!value;else if(j)value=true;else if(k)value=false;}
            c.memory.numbers.insert(key,value?1:0);
        }
    } else if(chip.id=="ic-74hc74") {
        const int clock[]{3,11},clear[]{1,13},preset[]{4,10},data[]{2,12};
        for(int i=0;i<2;++i) {
            const QString key=QStringLiteral("q%1").arg(i);bool value=stored(c,key);
            if(!hi(clear[i]))value=false;else if(!hi(preset[i]))value=true;else if(rise(clock[i]))value=hi(data[i]);
            c.memory.numbers.insert(key,value?1:0);
            if(!hi(clear[i])&&!hi(preset[i]))c.result.warnings.append(QStringLiteral("74HC74: одновременно активны установка и сброс; состояние после их снятия не определено реальной микросхемой."));
        }
    } else if(chip.id=="ic-74hc75") {
        const int data[]{2,3,6,7},enable[]{13,13,4,4};
        for(int i=0;i<4;++i)if(hi(enable[i]))c.memory.numbers.insert(QStringLiteral("q%1").arg(i),hi(data[i])?1:0);
    } else if(chip.id=="ic-74hc93") {
        if(hi(2)&&hi(3)){c.memory.numbers.insert("a",0);c.memory.numbers.insert("b",0);}
        else {if(fall(14))c.memory.numbers.insert("a",storedInt(c,"a")^1);if(fall(1))c.memory.numbers.insert("b",(storedInt(c,"b")+1)&7);}
    } else if(chip.id=="ic-74hc595") {
        const int oldShift=hi(10)?storedInt(c,"shift"):0;
        int shift=oldShift;
        if(hi(10)&&rise(11))shift=((shift<<1)|(hi(14)?1:0))&255;
        if(rise(12))c.memory.numbers.insert("latch",oldShift);
        c.memory.numbers.insert("shift",shift);
    } else if(chip.id=="ic-74hc4017") {
        if(hi(15))c.memory.numbers.insert("count",0);
        else if((rise(14)&&!hi(13))||(fall(13)&&hi(14)))c.memory.numbers.insert("count",(storedInt(c,"count")+1)%10);
    } else if(chip.id=="ic-cd4511"&&!hi(5)) {
        const int data[]{7,1,2,6};int digit=0;for(int i=0;i<4;++i)if(hi(data[i]))digit|=1<<i;c.memory.numbers.insert("digit",digit);
    }
    const bool schmitt=chip.operation.startsWith(QLatin1String("schmitt-"));
    for(int pin=1;pin<=chip.pinCount;++pin)if(pin!=chip.ground&&pin!=chip.vcc)
        c.memory.numbers.insert(QStringLiteral("in%1").arg(pin),input(c,chip,pin,schmitt)?1:0);
}

} // namespace

void configureDigitalModels(QList<ComponentDefinition> &entries)
{
    for(const auto &chip:chips()) {
        ComponentDefinition *entry=nullptr;
        for(auto &candidate:entries)if(candidate.id==chip.id){entry=&candidate;break;}
        if(!entry){ComponentDefinition created;created.id=chip.id;created.name=chip.id.mid(3).toUpper();created.category=QStringLiteral("Логика");entries.append(created);entry=&entries.last();}
        entry->model=QStringLiteral("digital-")+chip.id.mid(3);entry->implemented=true;entry->insertable=true;
        entry->pins.clear();
        for(int pin=1;pin<=chip.pinCount;++pin) {
            const int half=chip.pinCount/2;
            const QPointF position=pin<=half?QPointF((pin-1)*10,30):QPointF((chip.pinCount-pin)*10,0);
            const QString function=pin==chip.vcc?QStringLiteral("VCC — питание"):pin==chip.ground?QStringLiteral("GND — общий провод"):chip.functions.value(pin,QStringLiteral("NC — не подключать"));
            entry->pins.append({p(pin),QStringLiteral("%1: %2").arg(pin).arg(function),position});
        }
        entry->status=QStringLiteral("Питание и выводы корпуса; логика по таблице истинности. События считываются на шагах модели, задержки наносекунд и метастабильность не моделируются.");
        if(chip.gates.isEmpty()&&chip.id!="ic-74hc283"&&chip.id!="ic-pcf8574")
            entry->status+=QStringLiteral(" Начальное состояние модели — 0; реальная микросхема без сброса может запускаться в неопределённом состоянии.");
        if(chip.operation.startsWith("schmitt-"))entry->status+=QStringLiteral(" Гистерезис входов приближённый: 0,35/0,65 напряжения питания.");
        if(chip.id=="ic-pcf8574")entry->status=QStringLiteral("I²C, адрес 0x20 + A2…A0; восемь квазидвунаправленных выводов, открытый сток SDA/INT. Требуются подтяжки. Скорость ограничена шагом модели.");
        if(chip.id=="ic-pcf8574") {entry->defaults.insert("_i2cSda","15");entry->defaults.insert("_i2cScl","14");}
    }
}

bool stampDigitalModel(CircuitModelContext &c)
{
    const Chip *chip=chipFor(c.component.typeId);if(!chip)return false;
    const double volts=supply(c,*chip);
    c.resistor(p(chip->vcc),p(chip->ground),1e7);
    if(!powered(volts,*chip))return true;
    const double resistance=std::clamp(c.number("outputResistance",25),1.0,1000000.0);
    const auto values=outputs(c,*chip);
    for(auto out=values.constBegin();out!=values.constEnd();++out)setOutput(c,*chip,out.key(),out.value(),resistance);
    if(chip->id=="ic-pcf8574") {
        const int io[]{4,5,6,7,9,10,11,12};
        const int latch=storedInt(c,"pcf/latch",255)&255;
        for(int i=0;i<8;++i)setOutput(c,*chip,io[i],(latch&(1<<i))!=0,(latch&(1<<i))?50000.0:25.0);
        if(i2cSlavePullsLow(c.memory))setOutput(c,*chip,15,false,0.05);
        if(stored(c,"pcf/interrupt"))setOutput(c,*chip,13,false,25);
    }
    return true;
}

void updateDigitalModel(CircuitModelContext &c)
{
    const Chip *chip=chipFor(c.component.typeId);if(!chip)return;
    const double volts=supply(c,*chip);state(c,"powered",powered(volts,*chip)?1:0);
    if(!powered(volts,*chip)) {
        c.memory.numbers.clear();c.memory.bytes.clear();c.memory.strings.clear();
        c.result.warnings.append(QStringLiteral("%1: проверь питание и общий провод.").arg(c.definition.name));return;
    }
    if(chip->id=="ic-pcf8574") {
        const int io[]{4,5,6,7,9,10,11,12};
        const auto readPorts=[&] {int bits=0;for(int i=0;i<8;++i)if(input(c,*chip,io[i]))bits|=1<<i;return bits;};
        const int portValue=readPorts(),latch=storedInt(c,"pcf/latch",255)&255;
        const int oldPorts=storedInt(c,"pcf/ports",portValue);
        if(!stored(c,"pcf/ignoreChange")&&((oldPorts^portValue)&latch)!=0)c.memory.numbers.insert("pcf/interrupt",1);
        c.memory.numbers.insert("pcf/ignoreChange",0);
        c.memory.numbers.insert("pcf/ports",portValue);
        I2cSlaveCallbacks callbacks;
        callbacks.write=[&](quint8 value) {pcfWrite(c,value);return true;};
        callbacks.read=[&] {return pcfRead(c,*chip);};
        const int address=pcfAddress(c,*chip);
        updateI2cSlave(c.memory,input(c,*chip,14),input(c,*chip,15),address,callbacks);
        state(c,"latch",storedInt(c,"pcf/latch",255));state(c,"ports",portValue);state(c,"address",address);
        for(int i=0;i<8;++i)state(c,QStringLiteral("P%1").arg(i),(portValue&(1<<i))?1:0);
        c.result.states.insert(c.component.id,portValue);
        return;
    }
    const auto values=outputs(c,*chip);
    updateSequential(c,*chip);
    int bits=0,index=0;
    for(auto out=values.constBegin();out!=values.constEnd();++out) {
        const double voltage=c.relative(p(out.key()),p(chip->ground));
        state(c,QStringLiteral("pin%1").arg(out.key()),voltage>volts*0.5?1:0);
        if(out.value()&&index<30)bits|=1<<index;++index;
        const double target=out.value()?volts:0;
        const double current=(target-voltage)/std::clamp(c.number("outputResistance",25),1.0,1000000.0);
        if(std::abs(current)>0.025)c.result.warnings.append(QStringLiteral("%1, вывод %2: ток превышает 25 мА.").arg(c.definition.name).arg(out.key()));
    }
    c.result.states.insert(c.component.id,bits);
}

QJsonObject transferDigitalI2c(CircuitModelContext &c,const QJsonObject &request)
{
    const Chip *chip=chipFor(c.component.typeId);
    if(!chip||chip->id!=QLatin1String("ic-pcf8574"))return {};
    if(!powered(supply(c,*chip),*chip)||request.value("address").toInt(-1)!=pcfAddress(c,*chip))return {{"ack",false},{"data",255}};
    const QString condition=request.value("condition").toString();
    if(condition=="write")pcfWrite(c,quint8(request.value("data").toInt(255)&255));
    const int data=condition=="read"?pcfRead(c,*chip):255;
    if(!QStringList{"start","write","read","stop"}.contains(condition))return {{"ack",false},{"data",255}};
    return {{"ack",true},{"data",data}};
}

}}
