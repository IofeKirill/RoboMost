#include "arduino/CircuitSolver.h"
#include "arduino/DamageProfiles.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <cstdlib>
#include <iostream>
using namespace studio::arduino;
namespace {
int checks=0;
void require(bool ok,const char *message){++checks;if(!ok){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}}
void add(CircuitDocument &d,const QString &id,const QString &type,const QJsonObject &p={}){CircuitComponent c;c.id=id;c.typeId=type;c.parameters=p;c.position={double(d.components.size())*1000,1000};d.components.append(c);}
void wire(CircuitDocument &d,const QString &a,const QString &ap,const QString &b,const QString &bp){CircuitWire w;w.id=QString::number(d.wires.size());w.from={a,ap};w.to={b,bp};d.wires.append(w);}
CircuitResult step(CircuitSolver &s,const CircuitDocument &d,double dt=.001,const QMap<QString,double> &drives={}){auto r=s.solve(d,drives,dt);if(!r.success)std::cerr<<qPrintable(r.error)<<'\n';require(r.success,"damage network converges");return r;}
CircuitDocument led(double resistance=0){CircuitDocument d;add(d,"s","voltage-source");add(d,"l","led");wire(d,"l","n","s","n");if(resistance){add(d,"r","resistor",{{"resistance",resistance}});wire(d,"s","p","r","a");wire(d,"r","b","l","p");}else wire(d,"s","p","l","p");return d;}
bool failed(const CircuitResult &r,const QString &id){return r.states.value(id+":failed")>0;}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);CircuitSolver solver;CircuitResult r;
    auto d=led();for(int n=0;n<10;++n)r=solver.solve(d);require(!failed(r,"l")&&r.states.value("l")>0,"DC editing does not accumulate heat");
    r=step(solver,d);require(failed(r,"l")&&r.states.value("l")==0,"unlimited 5V LED burns from actual current");require(std::abs(r.currents.value("l"))<1e-9,"burned LED is electrically open in same frame");require(!r.texts.value("l:failure").isEmpty(),"failure has a child readable cause");
    d=led(220);r=step(solver,d);require(failed(r,"l"),"adding resistor does not magically repair a failed LED during run");solver.reset();for(int n=0;n<100;++n)r=step(solver,d,.02);require(!failed(r,"l")&&r.states.value("l")>.1,"safe resistor LED survives and reset restores it");
    d=led();d.component("s")->parameters["voltage"]=1.5;solver.reset();for(int n=0;n<20;++n)r=step(solver,d,.1);require(!failed(r,"l"),"no resistor is not itself a failure trigger below forward voltage");
    d=led();d.component("s")->parameters["voltage"]=-12;solver.reset();r=step(solver,d,.02);require(failed(r,"l"),"reverse voltage causes LED failure even with negligible leakage");
    d=led();d.component("s")->parameters["voltage"]=2.4;solver.reset();r=step(solver,d,.001);require(!failed(r,"l"),"brief mild overcurrent does not instantly fail");for(int n=0;n<20&&!failed(r,"l");++n)r=step(solver,d,.01);require(failed(r,"l"),"sustained overcurrent accumulates thermal exposure");
    d=CircuitDocument();add(d,"s","voltage-source",{{"voltage",12}});add(d,"r","resistor",{{"resistance",100}});wire(d,"s","p","r","a");wire(d,"r","b","s","n");solver.reset();r=step(solver,d,.5);require(failed(r,"r")&&std::abs(r.currents.value("r"))<1e-9,"overheated quarter watt resistor opens");
    d.component("r")->typeId="resistor-power-5w";solver.reset();for(int n=0;n<10;++n)r=step(solver,d,.5);require(!failed(r,"r"),"same load does not burn 5W resistor");
    d=CircuitDocument();add(d,"s","voltage-source",{{"voltage",25}});add(d,"c","capacitor-polarized");wire(d,"s","p","c","p");wire(d,"s","n","c","n");solver.reset();r=step(solver,d,.1);require(failed(r,"c"),"electrolytic dielectric overload fails");
    d.component("s")->parameters["voltage"]=-5;solver.reset();r=step(solver,d,.001);require(failed(r,"c"),"electrolytic reverse polarity fails");
    d=CircuitDocument();add(d,"s","voltage-source",{{"voltage",12}});add(d,"x","ic-74hc00");wire(d,"s","p","x","14");wire(d,"s","n","x","7");solver.reset();r=step(solver,d,.05);require(failed(r,"x"),"HC chip supply overload fails");
    d.component("x")->typeId="ic-cd4511";d.wires[0].to.pinId="16";d.wires[1].to.pinId="8";solver.reset();r=step(solver,d,.1);require(!failed(r,"x"),"4000 family higher rated supply survives 12V");
    d=CircuitDocument();add(d,"s","voltage-source",{{"voltage",24}});add(d,"m","dc-motor");wire(d,"s","p","m","p");wire(d,"s","n","m","n");solver.reset();r=step(solver,d,.02);require(failed(r,"m")&&r.states.value("m")==0,"motor winding overload stops rotation");
    d=CircuitDocument();add(d,"a","arduino-uno");add(d,"l","led");wire(d,"a","D13","l","p");wire(d,"l","n","a","GND");solver.reset();for(int n=0;n<20;++n)r=step(solver,d,.001,{{"a:D13",5}});require(failed(r,"l")&&!failed(r,"a"),"LED fails first while brief GPIO overload does not automatically burn board");
    d=CircuitDocument();add(d,"a","arduino-uno");wire(d,"a","D13","a","GND");solver.reset();r=step(solver,d,.02,{{"a:D13",5}});require(failed(r,"a")&&std::abs(r.voltages.value("a:D13"))<1e-8,"shorted GPIO eventually fails board and external drive is removed");
    d=CircuitDocument();add(d,"a","arduino-uno");add(d,"r","resistor",{{"resistance",100}});wire(d,"a","3V3","r","a");wire(d,"r","b","a","GND");solver.reset();r=step(solver,d,.5);require(!failed(r,"a"),"33mA 3V3 load survives");d.components.removeLast();d.wires.clear();wire(d,"a","3V3","a","GND");solver.reset();r=step(solver,d,.001);require(failed(r,"a"),"3V3 output short fails its board instead of silently powering an unlimited short");
    d=CircuitDocument();add(d,"a","arduino-uno");add(d,"s","battery-9v");wire(d,"a","5V","s","p");wire(d,"a","GND","s","n");solver.reset();r=step(solver,d,0);require(r.error.isEmpty()&&std::abs(r.voltages.value("a:5V")-9)<.1,"external 9V rail solves before timed damage");r=step(solver,d,.1);require(failed(r,"a"),"9V connected to 5V burns Arduino instead of solver abort");
    d=CircuitDocument();add(d,"source/path","battery-9v");wire(d,"source/path","p","source/path","n");solver.reset();r=step(solver,d,.01);require(failed(r,"source/path"),"loaded IDs containing slash retain their measured source owner");
    d=CircuitDocument();add(d,"s","battery-9v");wire(d,"s","p","s","n");solver.reset();r=step(solver,d,.01);require(failed(r,"s"),"unprotected battery short circuit burns source in timed run");
    for(const QString board:QStringList{"breadboard-mini","breadboard-full"}) {
        d=CircuitDocument();add(d,"s","voltage-source",{{"voltage",4}});add(d,"r","resistor-power-5w",{{"resistance",2}});add(d,"b",board);
        wire(d,"s","p","b","A1");wire(d,"b","E1","r","a");wire(d,"r","b","s","n");solver.reset();r=step(solver,d,.1);require(!failed(r,"b"),"brief breadboard overload does not fail due to its unused strips");
        for(int n=0;n<10&&!failed(r,"b");++n)r=step(solver,d,.1);require(failed(r,"b")||failed(r,"wire:0")||failed(r,"wire:1"),"overloaded conductor opens before unlimited sustained current");
        solver.reset();r=step(solver,d,.4);require(failed(r,"b"),"one overloaded strip fails independently of the number of unused board strips");
    }
    d=CircuitDocument();add(d,"s","voltage-source",{{"voltage",6}});add(d,"x","seven-segment");wire(d,"s","p","x","COM1");wire(d,"s","n","x","e");solver.reset();r=step(solver,d,.1);require(failed(r,"x"),"seven segment reverse rating uses actual COM1/COM2 terminals");
    d=CircuitDocument();add(d,"g","signal-generator",{{"waveform","square"},{"enabled",false}});add(d,"r","resistor");wire(d,"g","p","r","a");wire(d,"g","n","r","b");solver.reset();r=step(solver,d,.01);require(std::abs(r.voltages.value("g:p")-r.voltages.value("g:n"))<1e-9,"generator pictured power switch disables electrical output");d.component("g")->parameters["enabled"]=true;r=step(solver,d,.01);require(r.voltages.value("g:p")-r.voltages.value("g:n")>4,"generator power switch restores waveform");
    // A failed data wire must also disappear from byte-level I2C routing.
    d=CircuitDocument();add(d,"a","arduino-uno");add(d,"x","ic-pcf8574");add(d,"s","voltage-source",{{"voltage",4}});add(d,"r","resistor-power-5w",{{"resistance",2}});
    wire(d,"a","5V","x","16");wire(d,"a","GND","x","8");wire(d,"a","A4","x","15");wire(d,"a","A5","x","14");wire(d,"s","p","a","A4");wire(d,"s","n","a","GND");wire(d,"x","15","r","a");wire(d,"r","b","a","GND");
    solver.reset();r=solver.solve(d);require(r.success,"I2C wire damage fixture preview converges");QJsonObject request{{"condition","start"},{"address",32},{"read",false},{"data",0}};
    require(solver.transferI2c(d,"a",request).value("ack").toBool(),"powered connected I2C device acknowledges before wire burnout");r=step(solver,d,.1);require(failed(r,"wire:2")&&!failed(r,"a")&&!failed(r,"x"),"only overloaded data wire opens while I2C devices survive");require(!solver.transferI2c(d,"a",request).value("ack").toBool(),"burned data wire prevents synthetic byte routing");
    // Failure re-settling keeps the end-of-step capacitor charge.
    d=led();add(d,"r","resistor",{{"resistance",1000}});add(d,"c","capacitor",{{"capacitance",.001}});wire(d,"s","p","r","a");wire(d,"r","b","c","p");wire(d,"c","n","s","n");solver.reset();r=step(solver,d,.001);require(failed(r,"l")&&r.voltages.value("c:p")>.0049&&r.voltages.value("c:p")<.0051,"same-frame LED failure preserves reactive end-of-step charge");
    DamageProfile exposure;exposure.kind="test";exposure.stress={{2,1,"test overload"}};CircuitModelMemory smallSteps,oneStep;for(int n=0;n<20;++n)updateDamage(smallSteps,exposure,.01);updateDamage(oneStep,exposure,.2);require(std::abs(smallSteps.numbers.value("damage/dose")-oneStep.numbers.value("damage/dose"))<1e-12,"thermal dose is independent of fixed exposure time step");
    d=CircuitDocument();add(d,"s","voltage-source");add(d,"b","breadboard-full");solver.reset();r=step(solver,d,.001,{{"b:A1",3.3}});require(std::abs(r.voltages.value("b:E1")-3.3)<1e-6&&std::abs(r.voltages.value("b:A2"))<1e-10,"unused-strip elimination retains explicitly driven sockets and their real groups");
    // Supplied bench supply: CV, CC, recovery, power switch, and protected short.
    d=CircuitDocument();add(d,"s","voltage-source",{{"voltage",5},{"currentLimit",.1}});add(d,"r","resistor",{{"resistance",100}});wire(d,"s","p","r","a");wire(d,"s","n","r","b");solver.reset();r=step(solver,d,.001);require(std::abs(r.states.value("s/outputVolts")-5)<1e-6&&std::abs(r.states.value("s/currentAmperes")-.05)<1e-6&&!r.states.value("s/currentLimited"),"bench voltage mode reports actual voltage and load current");
    d.component("r")->parameters["resistance"]=10;r=step(solver,d,.001);require(std::abs(r.states.value("s/outputVolts")-1)<1e-6&&std::abs(r.states.value("s/currentAmperes")-.1)<1e-6&&r.states.value("s/currentLimited"),"current knob reduces actual voltage and limits real resistor current");
    d.component("r")->parameters["resistance"]=100;r=step(solver,d,.001);require(std::abs(r.states.value("s/outputVolts")-5)<1e-6&&!r.states.value("s/currentLimited"),"bench returns to constant voltage after load is reduced");d.component("s")->parameters["enabled"]=false;r=step(solver,d,.001);require(std::abs(r.voltages.value("r:a")-r.voltages.value("r:b"))<1e-9&&!r.states.value("s"),"bench pictured power switch electrically disconnects output");
    d=CircuitDocument();add(d,"s","voltage-source");wire(d,"s","p","s","n");solver.reset();r=step(solver,d,.01);require(!failed(r,"s")&&std::abs(r.states.value("s/currentAmperes")-2)<1e-6&&r.states.value("s/currentLimited"),"default2A bench current limit protects a directly shorted output");
    d=CircuitDocument();add(d,"s","voltage-source",{{"currentLimit",.01}});add(d,"l","led");wire(d,"s","p","l","p");wire(d,"s","n","l","n");solver.reset();for(int n=0;n<5;++n)r=step(solver,d,.01);require(!failed(r,"l")&&std::abs(r.currents.value("l")-.01)<1e-6&&r.states.value("s/currentLimited"),"bench current limit protects LED through actual nonlinear operating point");
    // Ohmmeter has its own bounded battery and needs no separate power source.
    d=CircuitDocument();add(d,"m","multimeter",{{"mode","resistance"}});add(d,"r","resistor",{{"resistance",2200}});wire(d,"m","p","r","a");wire(d,"m","n","r","b");solver.reset();r=step(solver,d,.01);require(std::abs(r.states.value("m")-2200)<.01&&!r.states.value("m/overrange"),"ohmmeter measures actual 2.2k resistor using1mA Norton test source");require(std::abs(r.voltages.value("m:p")-r.voltages.value("m:n"))<=1.000001,"ohmmeter excitation remains bounded below1V");
    d.wires.clear();r=step(solver,d,.01);require(r.states.value("m/overrange")&&!r.states.value("m/measurementInvalid"),"ohmmeter open circuit reports OL rather than enormous fictional resistance");wire(d,"m","p","m","n");r=step(solver,d,.01);require(std::abs(r.states.value("m"))<1e-9&&!r.states.value("m/overrange"),"shorted ohmmeter probes read zero ohms");
    d=CircuitDocument();add(d,"m","multimeter",{{"mode","resistance"}});add(d,"r","resistor",{{"resistance",1000}});add(d,"s","voltage-source");wire(d,"m","p","r","a");wire(d,"m","n","r","b");wire(d,"s","p","r","a");wire(d,"s","n","r","b");solver.reset();r=step(solver,d,.01);require(r.states.value("m/measurementInvalid")&&r.states.value("m/overrange")&&!r.texts.value("m").isEmpty(),"ohmmeter refuses powered network with readable instruction");require(std::abs(r.currents.value("m"))<.000001,"powered circuit disables ohmmeter test battery and uses high impedance input");
    // Cover every implemented definition and expose the envelope family in proof.
    QJsonArray coverage;
    for(const auto &definition:ComponentCatalog::all())if(definition.implemented){
        CircuitComponent c;c.id="x";c.typeId=definition.id;CircuitModelMemory memory;CircuitResult result;
        CircuitModelContext context{c,definition,definition.defaults,0,0,memory,result,[](const QString&){return 0.0;},{},{},{},nullptr};
        const auto profile=damageProfile(context,{});require(profile.kind!="unavailable","every implemented catalog component has explicit damage classification");
        if(!profile.validPins)std::cerr<<qPrintable(definition.id)<<" invalid rated pins\n";
        require(profile.validPins,"damage rated terminals exist in every catalog definition");
        coverage.append(QJsonObject{{"id",definition.id},{"model",definition.model},{"profile",profile.kind},{"electricallyExposed",profile.applicable}});
    }
    if(const char *path=std::getenv("ROBOMOST_DAMAGE_REPORT")){QFile f(QString::fromLocal8Bit(path));require(f.open(QIODevice::WriteOnly),"coverage proof writes");f.write(QJsonDocument(QJsonObject{{"components",coverage},{"checks",checks}}).toJson());}
    std::cout<<"PASS arduino_damage_tests "<<checks<<" checks, "<<coverage.size()<<" classified models\n";
}
