#include "arduino/ArduinoToolchain.h"
#include "arduino/AvrSimulator.h"
#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <functional>

using namespace studio::arduino;
namespace {
bool await(const std::function<void(QEventLoop &,bool &)> &start,int timeoutMs=15000)
{
    QEventLoop loop;QTimer deadline;bool success=false;
    deadline.setSingleShot(true);QObject::connect(&deadline,&QTimer::timeout,&loop,&QEventLoop::quit);
    deadline.start(timeoutMs);start(loop,success);if(!success)loop.exec();return success;
}
bool writeFile(const QString &path,const QByteArray &bytes)
{
    QFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size();
}
void add(CircuitDocument &document,const QString &id,const QString &type,const QJsonObject &parameters={})
{
    CircuitComponent c;c.id=id;c.typeId=type;c.parameters=parameters;c.position={double(document.components.size())*1000,1000};document.components.append(c);
}
void wire(CircuitDocument &document,const QString &from,const QString &fromPin,const QString &to,const QString &toPin)
{
    CircuitWire w;w.id=QString::number(document.wires.size());w.from={from,fromPin};w.to={to,toPin};document.wires.append(w);
}
QMap<QString,double> values(const QJsonObject &object)
{
    QMap<QString,double> result;for(auto it=object.begin();it!=object.end();++it)if(it.value().isDouble())result.insert(it.key(),it.value().toDouble());return result;
}
QMap<QString,double> boardValues(const QMap<QString,double> &pins)
{
    QMap<QString,double> result;for(auto it=pins.begin();it!=pins.end();++it)result.insert("board:"+it.key(),it.value());return result;
}
CircuitDocument circuit(const QString &board)
{
    CircuitDocument d;d.boardId=board;d.physicalContactsEnabled=false;
    add(d,"board",board=="mega"?"arduino-mega":"arduino-uno");add(d,"pcf","ic-pcf8574");add(d,"shift","ic-74hc595");add(d,"lcd","lcd-16x2");
    wire(d,"board","5V","pcf","16");wire(d,"board","GND","pcf","8");
    for(const QString &pin:QStringList{"1","2","3"})wire(d,"board","GND","pcf",pin);
    wire(d,"board",board=="mega"?"D20":"A4","pcf","15");
    wire(d,"board",board=="mega"?"D21":"A5","pcf","14");
    for(int i=0;i<2;++i){const QString id=QStringLiteral("pull%1").arg(i);add(d,id,"resistor",{{"resistance",4700}});wire(d,"board","5V",id,"a");wire(d,id,"b","pcf",i==0?"14":"15");}
    wire(d,"board","5V","shift","16");wire(d,"board","GND","shift","8");
    wire(d,"board","5V","shift","10");wire(d,"board","GND","shift","13");
    wire(d,"board","D2","shift","14");wire(d,"board","D3","shift","11");wire(d,"board","D4","shift","12");
    wire(d,"board","5V","lcd","VDD");wire(d,"board","GND","lcd","VSS");wire(d,"board","GND","lcd","VO");wire(d,"board","GND","lcd","RW");
    wire(d,"board","D5","lcd","RS");wire(d,"board","D6","lcd","E");
    for(int bit=0;bit<4;++bit)wire(d,"board",QStringLiteral("D%1").arg(7+bit),"lcd",QStringLiteral("D%1").arg(4+bit));
    if(board=="uno") {
        add(d,"lcdI2c","lcd-16x2-i2c");wire(d,"board","5V","lcdI2c","VCC");wire(d,"board","GND","lcdI2c","GND");
        wire(d,"board","A4","lcdI2c","SDA");wire(d,"board","A5","lcdI2c","SCL");
    }
    return d;
}
}

int main(int argc,char **argv)
{
    QCoreApplication application(argc,argv);
    QCoreApplication::setOrganizationName("RoboMostTests");QCoreApplication::setApplicationName("AvrCircuitProtocolTests");
    QTextStream out(stdout),err(stderr);int failures=0;
    const auto expect=[&](bool condition,const QString &message){if(!condition){++failures;err<<"FAIL: "<<message<<'\n';err.flush();}};
    const QString sdk=qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");
    ArduinoToolchain tool;AvrSimulator simulator;
    if(sdk.isEmpty()||!simulator.available()){out<<"SKIP: official Arduino SDK and AVR helper are required.\n";return 77;}
    expect(tool.configureSdk(sdk),"configure official offline SDK");
    QTemporaryDir temporary;expect(temporary.isValid(),"create temporary protocol sketch directory");
    const QString sketch=temporary.filePath("wire_and_shift_probe");QDir().mkpath(sketch);
    // This is compiled by the official Arduino toolchain and executed by an AVR
    // CPU. The host handles actual TWI/GPIO events, never parses these statements.
    const QByteArray firmware=R"INO(#include <Wire.h>
#include <LiquidCrystal.h>
#include <LiquidCrystal_I2C.h>
LiquidCrystal lcd(5, 6, 7, 8, 9, 10);
#if !defined(__AVR_ATmega2560__)
LiquidCrystal_I2C lcdI2c(0x27, 16, 2);
#endif
void setup() {
  Serial.begin(115200);
  Wire.begin();
  Wire.beginTransmission(0x20);
  Wire.write((byte)0xA5);
  byte error = Wire.endTransmission();
  // Deliberately no delay: read must see the just-written electrical ports.
  byte count = Wire.requestFrom((byte)0x20, (byte)1);
  int received = Wire.available() ? Wire.read() : -1;
  Serial.print("WIRE="); Serial.print(error);
  Serial.print(",N="); Serial.print(count);
  Serial.print(",DATA="); Serial.println(received);
  Wire.beginTransmission(0x21);
  Wire.write((byte)0x55);
  Serial.print("MISSING="); Serial.println(Wire.endTransmission());
  pinMode(2, OUTPUT); pinMode(3, OUTPUT); pinMode(4, OUTPUT);
  digitalWrite(2, LOW); digitalWrite(3, LOW); digitalWrite(4, LOW);
  shiftOut(2, 3, MSBFIRST, (byte)0x96);
  digitalWrite(4, HIGH);
  Serial.println("SHIFT=done");
  lcd.begin(16, 2);
  lcd.print("RoboMost");
  lcd.setCursor(0, 1);
  lcd.print("Arduino");
  Serial.println("LCD=done");
#if !defined(__AVR_ATmega2560__)
  lcdI2c.init();
  lcdI2c.backlight();
  lcdI2c.print("RoboMost");
  Serial.println("LCDI2C=done");
#endif
}
void loop() { delay(100); }
)INO";
    expect(writeFile(QDir(sketch).filePath("wire_and_shift_probe.ino"),firmware),"write actual Wire/shiftOut firmware");
    for(const QString &board:QStringList{"uno","mega"}) {
        QJsonObject compilation;
        const bool compiled=await([&](QEventLoop &loop,bool &success){
            QObject::connect(&tool,&ArduinoToolchain::completed,&loop,[&](const QString &operation,bool ok,const QJsonObject &result){if(operation=="compile"){compilation=result;success=ok;loop.quit();}});
            tool.compile(sketch,board,temporary.filePath("build-"+board));
        },180000);
        expect(compiled,board+" actual Wire/shiftOut compilation: "+compilation.value("error").toString());
        if(!compiled){tool.stop();continue;}
        auto document=circuit(board);CircuitSolver solver;auto electrical=solver.solve(document,{},0.000001);
        expect(electrical.success,board+" powered PCF8574/595 circuit solves: "+electrical.error);
        QByteArray serial;QString error;int ioEvents=0,twiEvents=0;quint64 simulatedCycles=0;
        const auto serialConnection=QObject::connect(&simulator,&AvrSimulator::serialData,&application,[&](const QByteArray &bytes){serial+=bytes;});
        const auto errorConnection=QObject::connect(&simulator,&AvrSimulator::failed,&application,[&](const QString &message){error=message;});
        const auto inputs=[&] {
            QJsonObject result;
            const auto *definition=ComponentCatalog::find(document.component("board")->typeId);
            for(const auto &pin:definition->pins)if(pin.id.startsWith('A')||pin.id.startsWith('D'))result.insert(pin.id,electrical.voltages.value("board:"+pin.id));
            return result;
        };
        simulator.setI2cHandler([&](const QJsonObject &request){++twiEvents;return solver.transferI2c(document,"board",request);});
        simulator.setIoHandler([&](const QJsonObject &request){
            ++ioEvents;
            const auto drives=boardValues(values(request.value("outputs").toObject()));
            const auto pulls=boardValues(values(request.value("pullups").toObject()));
            const double dt=request.value("cycles").toDouble()/16000000.0;
            electrical=solver.solve(document,drives,dt,pulls);
            if(!electrical.success)error=electrical.error;
            return QJsonObject{{"inputs",inputs()}};
        });
        const bool started=await([&](QEventLoop &loop,bool &success){
            QObject::connect(&simulator,&AvrSimulator::ready,&loop,[&]{success=true;loop.quit();});
            QObject::connect(&simulator,&AvrSimulator::failed,&loop,[&](const QString &){loop.quit();});
            simulator.start(compilation.value("elf").toString(),board);
        });
        expect(started,board+" starts real AVR protocol firmware: "+error);
        if(started) {
            const QByteArray finishMarker=board=="uno"?QByteArray("LCDI2C=done"):QByteArray("LCD=done");
            // The supplied LiquidCrystal_I2C library deliberately waits one
            // second during init. GPIO edges remain reactive inside larger CPU
            // batches, including LiquidCrystal's one-microsecond E pulse.
            const quint64 stepCycles=board=="uno"?160000:16000;
            for(int frame=0;frame<200&&simulator.running()&&!serial.contains(finishMarker);++frame) {
                const bool stepped=await([&](QEventLoop &loop,bool &success){
                    QObject::connect(&simulator,&AvrSimulator::stepped,&loop,[&](const QMap<QString,double> &outputs,quint64 cycles){
                        simulatedCycles+=cycles;
                        if(cycles>0)electrical=solver.solve(document,boardValues(outputs),double(cycles)/16000000.0,boardValues(simulator.pullups()));
                        success=electrical.success;if(!success)error=electrical.error;loop.quit();
                    });
                    QObject::connect(&simulator,&AvrSimulator::failed,&loop,[&](const QString &){loop.quit();});
                    QMap<QString,double> voltages;const auto object=inputs();for(auto it=object.begin();it!=object.end();++it)voltages.insert(it.key(),it.value().toDouble());
                    simulator.advance(stepCycles,voltages);
                });
                if(!stepped){expect(false,board+" advances real protocol CPU: "+error);break;}
            }
            expect(serial.contains("WIRE=0,N=1,DATA=165"),board+" actual Wire writes and immediately reads physical PCF8574 ports: "+QString::fromLatin1(serial));
            expect(serial.contains("MISSING=2"),board+" actual Wire endTransmission reports unconnected address NACK");
            expect(serial.contains("SHIFT=done"),board+" actual Arduino shiftOut returns and prints serial marker");
            expect(serial.contains("LCD=done"),board+" official LiquidCrystal initializes and prints through actual GPIO E/RS/data edges");
            const QString display=electrical.texts.value("lcd");
            expect(display==QStringLiteral("RoboMost        \nArduino         "),board+" HD44780 model receives two rows from actual LiquidCrystal firmware: "+display);
            if(board=="uno") {
                expect(serial.contains("LCDI2C=done"),"supplied LiquidCrystal_I2C library initializes and prints through real Wire transactions");
                expect(electrical.texts.value("lcdI2c")==QStringLiteral("RoboMost        \n                "),"PCF8574 LCD backpack receives the real library's enable/data writes: "+electrical.texts.value("lcdI2c"));
            }
            expect(twiEvents>=5,board+" firmware generated real TWI bus transactions");
            expect(ioEvents>=24,board+" fast shiftOut GPIO transitions are observed between CPU step boundaries");
            const int ports[]{4,5,6,7,9,10,11,12},shiftPins[]{15,1,2,3,4,5,6,7};
            for(int bit=0;bit<8;++bit) {
                expect((electrical.voltages.value(QStringLiteral("pcf:%1").arg(ports[bit]))>2.5)==((0xa5&(1<<bit))!=0),board+QStringLiteral(" PCF output bit %1 is solved electrically").arg(bit));
                expect((electrical.voltages.value(QStringLiteral("shift:%1").arg(shiftPins[bit]))>2.5)==((0x96&(1<<bit))!=0),board+QStringLiteral(" real shiftOut/latch drives 595 bit %1").arg(bit));
            }
            expect(error.isEmpty(),board+" no protocol/runtime/electrical errors: "+error);
            out<<"AVR circuit protocols "<<board<<": TWI="<<twiEvents<<", GPIO events="<<ioEvents<<", tail cycles="<<simulatedCycles<<", serial="<<QString::fromLatin1(serial).trimmed()<<'\n';out.flush();
        }
        simulator.stop();simulator.setIoHandler({});simulator.setI2cHandler({});QObject::disconnect(serialConnection);QObject::disconnect(errorConnection);
    }
    out<<(failures?"FAILED: ":"PASS: ")<<failures<<" failures\n";
    return failures?1:0;
}
