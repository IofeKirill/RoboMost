#include "arduino/CircuitDocument.h"
#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <QSet>
#include <cmath>
#include <cstdlib>
#include <iostream>

// Primary pin/function references checked for these behavioral tests:
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT00.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT02.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT08.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT32.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT86.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT04.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT14.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT132.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT10.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT11.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT27.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC20.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC21.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC73.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT74.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC75.pdf
// https://www.ti.com/lit/ds/symlink/cd74hc93.pdf
// https://www.ti.com/lit/ds/symlink/cd74hc283.pdf
// https://www.ti.com/lit/ds/symlink/sn74hc595.pdf
// https://assets.nexperia.com/documents/data-sheet/74HC_HCT4017.pdf
// https://www.ti.com/lit/ds/symlink/cd4511b.pdf
// https://www.ti.com/lit/ds/symlink/pcf8574.pdf

using namespace studio::arduino;
namespace {
int assertions=0;
void require(bool condition,const QString &message)
{
    ++assertions;
    if(!condition){std::cerr<<"FAIL: "<<message.toStdString()<<'\n';std::exit(1);}
}
void add(CircuitDocument &d,const QString &id,const QString &type,const QJsonObject &parameters={})
{
    CircuitComponent c;c.id=id;c.typeId=type;c.parameters=parameters;c.position=QPointF(d.components.size()*1000,1000);d.components.append(c);
}
void wire(CircuitDocument &d,const QString &a,const QString &ap,const QString &b,const QString &bp)
{
    CircuitWire w;w.id=QString::number(d.wires.size());w.from={a,ap};w.to={b,bp};d.wires.append(w);
}
struct Device {
    CircuitDocument document;
    CircuitSolver solver;
    QMap<QString,double> drives;
    CircuitResult result;
    Device(const QString &type,int vcc=14,int ground=7) {
        document.physicalContactsEnabled=false;
        add(document,"s","voltage-source",{{"voltage",5}});add(document,"g",type);
        wire(document,"s","p","g",QString::number(vcc));wire(document,"s","n","g",QString::number(ground));
    }
    void input(int pin,bool high){drives.insert(QStringLiteral("g:%1").arg(pin),high?5.0:0.0);}
    void level(int pin,double voltage){drives.insert(QStringLiteral("g:%1").arg(pin),voltage);}
    double voltage(int pin)const{return result.voltages.value(QStringLiteral("g:%1").arg(pin));}
    bool high(int pin)const{return voltage(pin)>2.5;}
    void sample(int repetitions=1) {
        for(int i=0;i<repetitions;++i){result=solver.solve(document,drives,1e-5);require(result.success,result.error);}
    }
    void stable(){sample(2);}
    void pulse(int pin,bool active=true){input(pin,!active);stable();input(pin,active);stable();input(pin,!active);stable();}
};
void testGates()
{
    struct Case {QString id,operation;QList<QList<int>> inputs;QList<int> outputs;};
    const QList<QList<int>> quad{{1,2},{4,5},{9,10},{12,13}},triple{{1,2,13},{3,4,5},{9,10,11}},dual{{1,2,4,5},{9,10,12,13}},hex{{1},{3},{5},{9},{11},{13}};
    const QList<Case> cases{
        {"ic-74hc00","nand",quad,{3,6,8,11}},{"ic-74hc02","nor",{{2,3},{5,6},{8,9},{11,12}},{1,4,10,13}},
        {"ic-74hc08","and",quad,{3,6,8,11}},{"ic-74hc32","or",quad,{3,6,8,11}},{"ic-74hc86","xor",quad,{3,6,8,11}},
        {"ic-74hc04","not",hex,{2,4,6,8,10,12}},{"ic-74hc14","not",hex,{2,4,6,8,10,12}},
        {"ic-74hc132","nand",quad,{3,6,8,11}},{"ic-74hc10","nand",triple,{12,6,8}},
        {"ic-74hc11","and",triple,{12,6,8}},{"ic-74hc27","nor",triple,{12,6,8}},
        {"ic-74hc20","nand",dual,{6,8}},{"ic-74hc21","and",dual,{6,8}}
    };
    for(const auto &test:cases) {
        Device device(test.id);
        for(int gate=0;gate<test.inputs.size();++gate) {
            const auto pins=test.inputs[gate];
            for(int bits=0;bits<(1<<pins.size());++bits) {
                for(int i=0;i<pins.size();++i)device.input(pins[i],(bits&(1<<i))!=0);
                device.stable();
                const bool all=bits==((1<<pins.size())-1),any=bits!=0;
                int count=0;for(int n=bits;n;n>>=1)count+=n&1;
                const bool expected=test.operation=="nand"?!all:test.operation=="and"?all:test.operation=="nor"?!any:test.operation=="or"?any:test.operation=="xor"?(count%2)!=0:!any;
                require(device.high(test.outputs[gate])==expected,test.id+QStringLiteral(" truth table gate %1 pattern %2").arg(gate).arg(bits));
            }
        }
        device.document.component("s")->parameters.insert("voltage",0);
        device.stable();
        for(int pin:test.outputs)require(std::abs(device.voltage(pin))<1e-5,test.id+" does not create output power without supply");
    }
    Device schmitt("ic-74hc14");
    schmitt.level(1,0);schmitt.stable();require(schmitt.high(2),"Schmitt low input inverts high");
    schmitt.level(1,2.5);schmitt.stable();require(schmitt.high(2),"Schmitt rising middle band retains old low input");
    schmitt.level(1,4);schmitt.stable();require(!schmitt.high(2),"Schmitt input crossing upper threshold switches");
    schmitt.level(1,2.5);schmitt.stable();require(!schmitt.high(2),"Schmitt falling middle band retains old high input");
    schmitt.level(1,1);schmitt.stable();require(schmitt.high(2),"Schmitt below lower threshold switches back");

    Device loaded("ic-74hc08");loaded.input(1,true);loaded.input(2,true);
    add(loaded.document,"r","resistor",{{"resistance",1000}});
    wire(loaded.document,"g","3","r","a");wire(loaded.document,"r","b","s","n");loaded.stable();
    require(std::abs(loaded.result.currents.value("r")-5.0/1025)<1e-6,"digital high output includes finite source resistance and external load");
    require(std::abs(loaded.result.currents.value("s"))>0.004,"digital output load current is supplied through IC VCC, not synthesized separately");
    Device missingGround("ic-74hc08");missingGround.input(1,true);missingGround.input(2,true);missingGround.document.wires.removeLast();missingGround.stable();
    require(!missingGround.high(3)&&!missingGround.result.warnings.isEmpty(),"floating IC ground settles as unpowered instead of creating a source or failing iteration");
}
void testFlipFlops()
{
    Device jk("ic-74hc73",4,11);
    jk.input(2,false);jk.input(6,false);jk.input(1,true);jk.input(5,true);jk.input(14,true);jk.input(3,true);jk.stable();
    require(!jk.high(12)&&jk.high(13),"JK asynchronous active-low reset has complementary outputs");
    jk.input(2,true);jk.stable();jk.input(1,false);jk.stable();require(jk.high(12),"JK toggles on falling clock");
    jk.stable();require(jk.high(12),"JK holds when clock remains low");jk.pulse(1,false);require(!jk.high(12),"JK second falling clock toggles off");
    jk.input(3,false);jk.pulse(1,false);require(jk.high(12),"JK J-only sets output");
    jk.input(14,false);jk.input(3,true);jk.pulse(1,false);require(!jk.high(12),"JK K-only resets output");
    jk.input(6,true);jk.input(7,true);jk.input(10,false);jk.pulse(5,false);require(jk.high(9)&&!jk.high(8),"JK second channel uses its separate physical pins");
    Device d("ic-74hc74");d.input(1,true);d.input(4,true);d.input(13,true);d.input(10,true);d.input(3,false);d.input(2,true);d.stable();
    d.input(3,true);d.sample();require(d.result.warnings.isEmpty(),"a newly latched state does not create a spurious output overcurrent warning");d.sample();require(d.high(5)&&!d.high(6),"D flip-flop captures on rising clock");
    d.input(2,false);d.stable();require(d.high(5),"D flip-flop holds while data changes without clock edge");
    d.input(1,false);d.stable();require(!d.high(5)&&d.high(6),"D asynchronous clear overrides clock");
    d.input(1,true);d.input(4,false);d.stable();require(d.high(5)&&!d.high(6),"D asynchronous preset sets output");
    d.input(1,false);d.stable();require(d.high(5)&&d.high(6)&&!d.result.warnings.isEmpty(),"D invalid simultaneous preset/clear is represented and warned");
    d.input(1,true);d.input(4,true);d.input(12,true);d.input(11,false);d.stable();d.input(11,true);d.stable();require(d.high(9)&&!d.high(8),"D second channel uses its separate physical pins");
    Device latch("ic-74hc75",5,12);latch.input(13,true);latch.input(4,true);latch.input(2,true);latch.input(3,false);latch.input(6,true);latch.input(7,false);latch.stable();
    require(latch.high(16)&&!latch.high(15)&&latch.high(10)&&!latch.high(9),"four transparent latches follow correct input/output pins");
    latch.input(13,false);latch.input(2,false);latch.input(3,true);latch.input(6,false);latch.stable();
    require(latch.high(16)&&!latch.high(15)&&!latch.high(10),"latch groups have independent enables and retain data");
}
void testCountersAndAdder()
{
    Device counter("ic-74hc93",5,10);counter.input(2,true);counter.input(3,true);counter.input(14,true);counter.input(1,true);counter.stable();
    counter.input(2,false);counter.stable();counter.input(14,false);counter.stable();
    require(counter.high(12)&&!counter.high(9),"HC93 divide-two section has its own falling clock");
    counter.input(1,false);counter.stable();require(counter.high(9)&&!counter.high(8)&&!counter.high(11),"HC93 divide-eight section advances separately");
    for(int i=0;i<6;++i)counter.pulse(1,false);
    require(counter.high(9)&&counter.high(8)&&counter.high(11),"HC93 divide-eight reaches binary seven");
    counter.pulse(1,false);require(!counter.high(9)&&!counter.high(8)&&!counter.high(11),"HC93 divide-eight wraps after eight edges");
    counter.input(2,true);counter.input(3,true);counter.stable();require(!counter.high(12),"HC93 asynchronous reset clears independent sections");
    Device cascaded("ic-74hc93",5,10);cascaded.input(2,true);cascaded.input(3,true);cascaded.input(14,true);
    wire(cascaded.document,"g","12","g","1");cascaded.stable();cascaded.input(2,false);cascaded.stable();
    for(int count=1;count<=16;++count){cascaded.pulse(14,false);cascaded.sample();const int actual=(cascaded.high(12)?1:0)|(cascaded.high(9)?2:0)|(cascaded.high(8)?4:0)|(cascaded.high(11)?8:0);require(actual==count%16,"HC93 actual Q0-to-CP1 wire forms a divide-by-16 counter");}
    Device decade("ic-74hc4017",16,8);decade.input(15,true);decade.input(14,false);decade.input(13,false);decade.stable();
    decade.input(15,false);decade.stable();const int qp[]{3,2,4,7,10,1,5,6,9,11};
    for(int count=0;count<11;++count) {
        for(int i=0;i<10;++i)require(decade.high(qp[i])==(i==count%10),"4017 decoded outputs are one-hot in pin order");
        require(decade.high(12)==((count%10)<5),"4017 carry is high for first half of cycle");decade.pulse(14);
    }
    decade.input(13,true);decade.stable();const bool before=decade.high(4);decade.pulse(14);require(decade.high(4)==before,"4017 clock inhibit blocks CP0");
    decade.input(15,true);decade.stable();decade.input(15,false);decade.input(14,true);decade.stable();decade.input(13,false);decade.stable();require(decade.high(2),"4017 CP1 falling edge counts when CP0 is high");
    Device adder("ic-74hc283",16,8);const int ap[]{5,3,14,12},bp[]{6,2,15,11},sp[]{4,1,13,10};
    for(int a=0;a<16;++a)for(int b=0;b<16;++b)for(int carry=0;carry<2;++carry) {
        for(int i=0;i<4;++i){adder.input(ap[i],(a&(1<<i))!=0);adder.input(bp[i],(b&(1<<i))!=0);}adder.input(7,carry!=0);adder.sample();
        int actual=adder.high(9)?16:0;for(int i=0;i<4;++i)if(adder.high(sp[i]))actual|=1<<i;
        require(actual==a+b+carry,"HC283 all four-bit additions including carry");
    }
}
void testShiftAndDisplayDecoder()
{
    Device shift("ic-74hc595",16,8);shift.input(10,false);shift.input(11,false);shift.input(12,false);shift.input(13,false);shift.stable();
    shift.input(10,true);shift.stable();
    for(int bit=7;bit>=0;--bit){shift.input(14,(0xa5&(1<<bit))!=0);shift.pulse(11);}
    const int outputs[]{15,1,2,3,4,5,6,7};
    for(int pin:outputs)require(!shift.high(pin),"595 shift register does not change storage output without latch");
    require(shift.high(9),"595 serial output reflects shift bit seven");shift.pulse(12);
    for(int i=0;i<8;++i)require(shift.high(outputs[i])==((0xa5&(1<<i))!=0),"595 storage latch maps every output bit to physical pins");
    shift.input(10,false);shift.stable();for(int i=0;i<8;++i)require(shift.high(outputs[i])==((0xa5&(1<<i))!=0),"595 asynchronous shift clear leaves output storage intact");
    shift.input(13,true);shift.level(15,0);shift.stable();require(shift.voltage(15)<1e-5,"595 OE releases high output instead of fighting external low drive");
    shift.level(1,5);shift.stable();require(shift.voltage(1)>4.999,"595 OE also releases low output instead of driving low");
    Device simultaneous("ic-74hc595",16,8);simultaneous.input(10,true);simultaneous.input(13,false);simultaneous.input(14,true);simultaneous.input(11,false);simultaneous.input(12,false);simultaneous.stable();
    simultaneous.input(11,true);simultaneous.input(12,true);simultaneous.stable();require(!simultaneous.high(15),"595 simultaneous shift/latch edges capture the previous shift contents");
    simultaneous.pulse(12);require(simultaneous.high(15),"595 later latch edge captures the shifted data");
    Device decoder("ic-cd4511",16,8);decoder.input(3,true);decoder.input(4,true);decoder.input(5,false);
    const int dp[]{7,1,2,6},sp[]{13,12,11,10,9,15,14},segments[]{0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    for(int digit=0;digit<16;++digit){for(int i=0;i<4;++i)decoder.input(dp[i],(digit&(1<<i))!=0);decoder.stable();for(int i=0;i<7;++i)require(decoder.high(sp[i])==((digit<10?segments[digit]:0)&(1<<i)?true:false),"4511 BCD decoding and invalid-code blanking");}
    for(int i=0;i<4;++i)decoder.input(dp[i],(2&(1<<i))!=0);decoder.stable();decoder.input(5,true);
    for(int i=0;i<4;++i)decoder.input(dp[i],false);decoder.stable();require(decoder.high(14)&&!decoder.high(11),"4511 latch holds digit two after input changes");
    decoder.input(4,false);decoder.stable();for(int pin:sp)require(!decoder.high(pin),"4511 blanking overrides stored digit");
    decoder.input(3,false);decoder.stable();for(int pin:sp)require(decoder.high(pin),"4511 lamp test illuminates all segments");
}
struct PcfBus {
    Device device{"ic-pcf8574",16,8};
    PcfBus() {
        device.input(1,false);device.input(2,false);device.input(3,false);
        add(device.document,"pull","resistor",{{"resistance",4700}});wire(device.document,"s","p","pull","a");wire(device.document,"pull","b","g","15");
        add(device.document,"intpull","resistor",{{"resistance",4700}});wire(device.document,"s","p","intpull","a");wire(device.document,"intpull","b","g","13");
        line(true,true);line(true,true);
    }
    bool line(bool scl,bool release) {device.input(14,scl);if(release)device.drives.remove("g:15");else device.input(15,false);device.stable();return device.high(15);}
    void start(){line(true,true);line(true,false);line(false,false);}
    void stop(){line(false,false);line(true,false);line(true,true);}
    bool write(int data){for(int bit=7;bit>=0;--bit){const bool release=(data&(1<<bit))!=0;line(false,release);line(true,release);line(false,release);}line(false,true);const bool ack=!line(true,true);line(false,true);return ack;}
    int read(bool ack){int value=0;for(int i=0;i<8;++i){line(false,true);value=(value<<1)|int(line(true,true));line(false,true);}line(false,!ack);line(true,!ack);line(false,!ack);line(false,true);return value;}
};
void testPcf8574()
{
    PcfBus bus;const int io[]{4,5,6,7,9,10,11,12};
    for(int pin:io)require(bus.device.high(pin),"PCF8574 powers on with quasi ports high");
    bus.start();require(!bus.write(0x42),"PCF8574 ignores a different I2C address");bus.stop();
    bus.start();require(bus.write(0x40),"PCF8574 ACKs actual pin-selected write address");require(bus.write(0xa5),"PCF8574 ACKs port byte");bus.stop();
    require(bus.device.voltage(13)>4.9,"PCF8574 output changes caused by a write do not assert input interrupt");
    for(int i=0;i<8;++i)require(bus.device.high(io[i])==((0xa5&(1<<i))!=0),"PCF8574 received byte drives actual port pins");
    bus.start();require(bus.write(0x41),"PCF8574 ACKs read address");require(bus.read(false)==0xa5,"PCF8574 read samples electrical port state");bus.stop();
    bus.start();require(bus.write(0x40)&&bus.write(0xff),"PCF8574 can release all quasi-bidirectional ports");bus.stop();
    bus.device.level(4,0);bus.device.stable();require(bus.device.voltage(4)<0.01,"PCF8574 high latch weak source allows external input to pull low");
    require(bus.device.voltage(13)<0.1,"PCF8574 input change asserts open-drain INT");
    bus.start();require(bus.write(0x41),"PCF8574 read after interrupt is addressed");require(bus.read(false)==0xfe,"PCF8574 input read reports externally pulled low bit");bus.stop();
    require(bus.device.voltage(13)>4.9,"PCF8574 read clears INT and pullup restores its level");
    bus.device.input(1,true);bus.device.stable();bus.start();require(!bus.write(0x40),"PCF8574 old address stops responding after address-pin change");bus.stop();bus.start();require(bus.write(0x42),"PCF8574 address pins select new address");bus.stop();
}
void testHardwareI2cRouting()
{
    for(const QString &board:QStringList{"uno","mega"}) {
        CircuitDocument document;document.physicalContactsEnabled=false;document.boardId=board;
        add(document,"board",board=="mega"?"arduino-mega":"arduino-uno");add(document,"io","ic-pcf8574");
        wire(document,"board","5V","io","16");wire(document,"board","GND","io","8");
        wire(document,"board",board=="mega"?"D20":"A4","io","15");
        wire(document,"board",board=="mega"?"D21":"A5","io","14");
        CircuitSolver solver;auto result=solver.solve(document,{},1e-5);require(result.success,"hardware I2C routing fixture solves");
        require(solver.transferI2c(document,"board",{{"condition","start"},{"address",0x20},{"read",false}}).value("ack").toBool(),board+" hardware TWI reaches powered physically wired PCF8574");
        require(!solver.transferI2c(document,"board",{{"condition","start"},{"address",0x21},{"read",false}}).value("ack").toBool(),"hardware TWI does not ACK another address");
        require(solver.transferI2c(document,"board",{{"condition","write"},{"address",0x20},{"data",0x5a}}).value("ack").toBool(),"hardware TWI writes actual PCF port latch");
        const auto immediate=solver.transferI2c(document,"board",{{"condition","read"},{"address",0x20},{"read",true}});
        require(immediate.value("ack").toBool()&&immediate.value("data").toInt()==0x5a,"hardware TWI immediate read sees just-written ports without an intervening timed solve");
        result=solver.solve(document,{},1e-5);require(result.success,"hardware TWI written latch is solved electrically");
        const int io[]{4,5,6,7,9,10,11,12};for(int i=0;i<8;++i)require((result.voltages.value(QStringLiteral("io:%1").arg(io[i]))>2.5)==((0x5a&(1<<i))!=0),"hardware TWI latch drives PCF electrical ports");
        const auto read=solver.transferI2c(document,"board",{{"condition","read"},{"address",0x20},{"read",true}});
        require(read.value("ack").toBool()&&read.value("data").toInt()==0x5a,"hardware TWI reads converged electrical PCF ports");
        document.wires.removeLast();require(!solver.transferI2c(document,"board",{{"condition","start"},{"address",0x20}}).value("ack").toBool(),"missing actual SCL wire prevents TWI address acknowledgement");
        wire(document,"board",board=="mega"?"D21":"A5","io","14");
        document.component("board")->parameters.insert("usbPowered",false);
        result=solver.solve(document,{},1e-5);require(result.success,"unpowered I2C network solves without synthetic sources");
        require(!solver.transferI2c(document,"board",{{"condition","start"},{"address",0x20}}).value("ack").toBool(),"unpowered PCF8574 does not ACK hardware I2C");
    }
}
}
int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    for(const QString &id:QStringList{"ic-74hc73","ic-74hc75","ic-74hc93","ic-74hc595","ic-pcf8574"}) {
        const auto *entry=ComponentCatalog::find(id);require(entry&&entry->implemented&&entry->insertable,"configured digital catalog model is usable");
        QSet<QString> ids;for(const auto &pin:entry->pins){require(!ids.contains(pin.id),"digital pin IDs unique");ids.insert(pin.id);require(pin.label.contains(QLatin1Char(':')),"digital pin labels include physical number and function");}
    }
    testGates();testFlipFlops();testCountersAndAdder();testShiftAndDisplayDecoder();testPcf8574();testHardwareI2cRouting();
    std::cout<<"PASS: "<<assertions<<" digital circuit assertions\n";
}
