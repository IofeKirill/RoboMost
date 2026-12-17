#include <cmath>
#include "arduino/ArduinoToolchain.h"
#include "arduino/AvrSimulator.h"
#include "arduino/AvrCircuitInputs.h"
#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <functional>
#include <cmath>
using namespace studio::arduino;
namespace {
bool waitFor(const std::function<void(QEventLoop&,bool&)> &start,int ms=15000) {
    QEventLoop loop;QTimer timer;bool ok=false;timer.setSingleShot(true);
    QObject::connect(&timer,&QTimer::timeout,&loop,&QEventLoop::quit);
    timer.start(ms);start(loop,ok);if(!ok)loop.exec();return ok;
}
void add(CircuitDocument &d,const QString &id,const QString &type,const QJsonObject &p={}) {
    CircuitComponent c;c.id=id;c.typeId=type;c.parameters=p;c.position={double(d.components.size())*1000,1000};d.components.append(c);
}
void wire(CircuitDocument &d,const QString &a,const QString &ap,const QString &b,const QString &bp) {
    CircuitWire w;w.id=QString::number(d.wires.size());w.from={a,ap};w.to={b,bp};d.wires.append(w);
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);QCoreApplication::setOrganizationName("RoboMostTests");QCoreApplication::setApplicationName("AvrSensorTimingTests");
    QTextStream out(stdout),err(stderr);int failures=0;
    auto expect=[&](bool ok,const QString &m){if(!ok){++failures;err<<"FAIL: "<<m<<'\n';err.flush();}};
    const auto sdk=qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");ArduinoToolchain tool;AvrSimulator sim;
    if(sdk.isEmpty()||!sim.available()){out<<"SKIP: official Arduino SDK/current AVR helper required.\n";return 77;}
    if(!tool.configureSdk(sdk)){err<<"FAIL: configure official SDK\n";return 1;}
    QTemporaryDir temp;expect(temp.isValid(),"temporary source directory");
    const QString sketch=temp.filePath("sensor_timing_probe");QDir().mkpath(sketch);QFile source(QDir(sketch).filePath("sensor_timing_probe.ino"));
    expect(source.open(QIODevice::WriteOnly),"create real Arduino sensor firmware");
    source.write(R"INO(#include <Servo.h>
Servo arm;
const byte pingPin=7;
int samples=0;
void setup(){
  Serial.begin(115200);
  arm.attach(9,1000,2000);
  arm.write(90);
  delay(25);
}
void loop(){
  pinMode(pingPin,OUTPUT);
  digitalWrite(pingPin,LOW);
  delayMicroseconds(2);
  digitalWrite(pingPin,HIGH);
  delayMicroseconds(5);
  digitalWrite(pingPin,LOW);
  pinMode(pingPin,INPUT);
  unsigned long echo=pulseIn(pingPin,HIGH,30000UL);
  Serial.print("PING=");Serial.println(echo);
  if(++samples==2)arm.write(0);
  if(samples==4)arm.write(180);
  delay(30);
}
)INO");source.close();
    QJsonObject build;
    const bool compiled=waitFor([&](QEventLoop &loop,bool &ok){
        QObject::connect(&tool,&ArduinoToolchain::completed,&loop,[&](const QString &op,bool success,const QJsonObject &result){if(op=="compile"){build=result;ok=success;loop.quit();}});
        tool.compile(sketch,"uno",temp.filePath("build"));
    },180000);
    expect(compiled,"compile official Uno/Servo firmware: "+build.value("error").toString());if(!compiled){tool.stop();return 1;}
    CircuitDocument d;d.physicalContactsEnabled=false;
    add(d,"board","arduino-uno");add(d,"ping","ultrasonic-three-pin",{{"distance",100}});add(d,"servo","micro-servo",{{"minimumPulse",1000},{"maximumPulse",2000}});
    wire(d,"board","5V","ping","VCC");wire(d,"board","GND","ping","GND");wire(d,"board","D7","ping","SIG");
    wire(d,"board","5V","servo","VCC");wire(d,"board","GND","servo","GND");wire(d,"board","D9","servo","SIG");
    CircuitSolver solver;CircuitResult last=solver.solve(d);expect(last.success,"initial actual sensor network");
    QByteArray serial;QString runtimeError,electricalError;quint64 elapsed=0,events=0,idle=0,servoRise=0,pingRise=0;
    bool servoHigh=false,pingHigh=false,saw90=false,saw0=false,saw180=false;double triggerUs=1e9;
    auto evaluate=[&](const QMap<QString,double>& outputs,const QMap<QString,double>& pullups,quint64 delta){
        elapsed+=delta;QMap<QString,double> drives,pulls;
        for(auto i=outputs.begin();i!=outputs.end();++i)drives["board:"+i.key()]=i.value();
        for(auto i=pullups.begin();i!=pullups.end();++i)pulls["board:"+i.key()]=i.value();
        last=solver.solve(d,drives,double(delta)/16000000.0,pulls);if(!last.success)electricalError=last.error;
        const bool high=outputs.value("D9",0)>2.5;
        if(high&&!servoHigh)servoRise=elapsed;
        if(!high&&servoHigh){const double width=double(elapsed-servoRise)/16.0,angle=last.states.value("servo",-1);
            saw90|=width>1480&&width<1520&&angle>85&&angle<95;
            saw0|=width>980&&width<1020&&angle>=0&&angle<5;
            saw180|=width>1980&&width<2020&&angle>175&&angle<=180;
        }servoHigh=high;
        const bool trigger=outputs.value("D7",0)>2.5;if(trigger&&!pingHigh)pingRise=elapsed;
        if(!trigger&&pingHigh)triggerUs=std::min(triggerUs,double(elapsed-pingRise)/16.0);pingHigh=trigger;
        QJsonObject inputs;for(const auto &p:ComponentCatalog::find("arduino-uno")->pins)
            if(p.id.startsWith('D')||p.id.startsWith('A'))inputs[p.id]=last.voltages.value("board:"+p.id,0);
        return inputs;
    };
    const bool adaptive=qEnvironmentVariableIsSet("ROBOMOST_TEST_ADAPTIVE_IO");
    auto quantum=[&](){return adaptive?int(std::min(160000.,std::ceil(last.nextInputSeconds*16000000.))):320;};
    sim.setIoQuantum(quantum());
    sim.setIoHandler([&](const QJsonObject &request){
        ++events;QMap<QString,double> outputs,pulls;const auto o=request.value("outputs").toObject(),p=request.value("pullups").toObject();
        for(auto i=o.begin();i!=o.end();++i)outputs[i.key()]=i.value().toDouble();
        for(auto i=p.begin();i!=p.end();++i)pulls[i.key()]=i.value().toDouble();
        const auto cycles=quint64(request.value("cycles").toDouble());if(cycles>=320)++idle;
        return QJsonObject{{"inputs",evaluate(outputs,pulls,cycles)},{"ioQuantumCycles",quantum()}};
    });
    QObject::connect(&sim,&AvrSimulator::serialData,&app,[&](const QByteArray&data){serial+=data;});
    QObject::connect(&sim,&AvrSimulator::failed,&app,[&](const QString&e){runtimeError=e;});
    const bool started=waitFor([&](QEventLoop&loop,bool&ok){
        QObject::connect(&sim,&AvrSimulator::ready,&loop,[&]{ok=true;loop.quit();});
        QObject::connect(&sim,&AvrSimulator::failed,&loop,[&](const QString&){loop.quit();});sim.start(build.value("elf").toString(),"uno");
    });expect(started,"start actual AVR CPU: "+runtimeError);
    const QRegularExpression pattern("PING=(\\d+)\\r?\\n");QList<int> widths;
    for(int n=0;n<40&&sim.running()&&electricalError.isEmpty();++n){
        const bool stepped=waitFor([&](QEventLoop&loop,bool&ok){
            QObject::connect(&sim,&AvrSimulator::stepped,&loop,[&](const QMap<QString,double>&o,quint64 tail){if(tail)evaluate(o,sim.pullups(),tail);ok=true;loop.quit();});
            QObject::connect(&sim,&AvrSimulator::failed,&loop,[&](const QString&){loop.quit();});sim.setIoQuantum(quantum());
            // Match CircuitWorkspace::tick. The trailing part of a batch may
            // contain a new input event even when there is no GPIO callback.
            sim.advance(160000, avrCircuitInputs(d, *d.component("board"), last.voltages));
        },30000);expect(stepped,"advance actual timed AVR: "+runtimeError);if(!stepped)break;
        widths.clear();auto match=pattern.globalMatch(QString::fromLatin1(serial));while(match.hasNext())widths<<match.next().captured(1).toInt();
        if(widths.size()>=5&&saw90&&saw0&&saw180)break;
    }sim.stop();
    expect(runtimeError.isEmpty(),"no AVR timing bridge error: "+runtimeError);expect(electricalError.isEmpty(),"no electrical solve error: "+electricalError);
    expect(triggerUs>=4&&triggerUs<30,"short real PING trigger survives actual MCU/circuit interleaving");
    expect((adaptive?(idle>4&&events<500):idle>100)&&events>idle,"both quiet-CPU timed samples and GPIO edges are processed");
    expect(widths.size()>=5,"pulseIn receives multiple autonomous echoes: "+QString::fromLatin1(serial));
    bool accurate=widths.size()>=5;for(int width:widths)accurate=accurate&&width>=5700&&width<=5960;
    expect(accurate,"100cm distance produces actual AVR pulseIn echo near5830us");
    expect(saw90&&saw0&&saw180,"official Servo pulses drive circuit-model angles90,0,180");
    out<<"AVR PING+Servo: cycles="<<elapsed<<",io="<<events<<",idle="<<idle<<",triggerUs="<<triggerUs<<",servo="<<saw90<<'/'<<saw0<<'/'<<saw180<<",serial="<<QString::fromLatin1(serial).trimmed()<<'\n';
    out<<(failures?"FAILED: ":"PASS: ")<<failures<<" failures\n";return failures?1:0;
}
