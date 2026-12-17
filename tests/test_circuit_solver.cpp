#include "arduino/CircuitDocument.h"
#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include "arduino/CircuitConnectivity.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTransform>
#include <QLineF>
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace studio::arduino;
namespace {
void require(bool pass,const char *message) { if(!pass) { std::cerr<<"FAIL: "<<message<<'\n'; std::exit(1); } }
bool close(double a,double b,double tolerance=1e-5) { return std::abs(a-b)<tolerance; }
void add(CircuitDocument &d,const QString &id,const QString &type,const QJsonObject &p={}) { CircuitComponent c; c.id=id; c.typeId=type; c.parameters=p; c.position=QPointF(d.components.size()*1000,1000); d.components.append(c); }
void wire(CircuitDocument &d,const QString &a,const QString &ap,const QString &b,const QString &bp) { CircuitWire w; w.id=QString::number(d.wires.size()); w.from={a,ap}; w.to={b,bp}; d.wires.append(w); }
CircuitDocument divider() {
    CircuitDocument d; add(d,"s","voltage-source"); add(d,"r1","resistor"); add(d,"r2","resistor");
    wire(d,"s","p","r1","a"); wire(d,"r1","b","r2","a"); wire(d,"r2","b","s","n"); return d;
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv); CircuitSolver solver;
    for (auto id:QStringList{"battery-9v","battery-1v5","battery-3v"}) {
        CircuitDocument battery;
        add(battery,"b",id,{{"voltage",220}});
        add(battery,"m","multimeter");
        wire(battery,"b","p","m","p");wire(battery,"b","n","m","n");
        double nominal=ComponentCatalog::find(id)->defaults.value("voltage").toDouble();
        solver.reset();
        auto rated=solver.solve(battery);
        require(rated.success&&close(rated.states.value("m"),nominal),"battery nominal voltage enforced during calculation");
        auto json=battery.toJson();
        auto parts=json["components"].toArray();auto part=parts[0].toObject();
        require(part["parameters"].toObject()["voltage"].toDouble()==nominal,"store nominal battery");
        part["parameters"]=QJsonObject{{"voltage",220}};parts[0]=part;json["components"]=parts;
        CircuitDocument reopened;
        require(CircuitDocument::fromJson(json,&reopened)&&reopened.component("b")->parameters.value("voltage").toDouble()==nominal,"migrate invalid battery");
    }
    {
        CircuitDocument ac;
        add(ac,"ac","ac-source");add(ac,"m","multimeter",{{"mode","rms"}});
        wire(ac,"ac","p","m","p");wire(ac,"ac","n","m","n");
        solver.reset();
        for(int i=1;i<=80;++i){
            auto frame=solver.solve(ac,{},.0005);
            require(frame.success,"AC network");
            require(close(frame.states.value("ac/outputVolts"),220*std::sqrt(2.)*std::sin(i*3.141592653589793/20),.001),"50 Hz sine including sign");
            if(i%40==0)require(close(frame.states.value("m"),220,.001),"RMS meter at full periods");
        }
        ac.component("ac")->parameters.insert("rmsVoltage",221);
        require(!solver.solve(ac).success,"reject excess RMS");
        solver.reset();
    }
    {
        CircuitDocument pwm;
        add(pwm,"uno","arduino-uno");add(pwm,"q","transistor-npn");add(pwm,"r","resistor",{{"resistance",1000}});
        add(pwm,"lamp","lamp",{{"nominalVoltage",5},{"power",.25}});add(pwm,"bb","breadboard-full");
        wire(pwm,"uno","D9","r","a");wire(pwm,"r","b","q","B");wire(pwm,"q","E","uno","GND");
        wire(pwm,"q","C","lamp","n");wire(pwm,"lamp","p","uno","5V");
        solver.reset();double brightness=0;
        for(int i=0;i<980;++i){
            QMap<QString,double> out{{"uno:D9",i%2?0.:5.}};
            auto edge=solver.settle(pwm,out);
            auto frame=solver.solve(pwm,out,1./980);
            require(edge.success&&frame.success&&close(edge.states.value("lamp"),frame.states.value("lamp")),"PWM edge and hold");
            brightness+=frame.states.value("lamp")/980;
        }
        require(close(brightness,.46118,.0001),"PWM mean brightness at 50 percent duty");
        pwm.component("r")->parameters.insert("resistance",1000000.);
        require(solver.solve(pwm,{{"uno:D9",5}}).states.value("lamp")<.05,"invalidate on component edit");
        solver.reset();
    }
    const auto *imageFull = ComponentCatalog::find("breadboard-full");
    require(imageFull && imageFull->defaults.value("rows").toInt() == 64 &&
            imageFull->defaults.value("railHoles").toInt() == 50 &&
            imageFull->defaults.value("railSplitAt").toInt() == 26 && imageFull->pins.size() == 840,
            "full-board tests use measured supplied artwork geometry, not legacy fallback pins");
    auto d=divider(); auto r=solver.solve(d); require(r.success,"divider solves"); require(close(r.voltages.value("r1:b"),2.5),"divider actual network voltage"); require(close(r.currents.value("r1"),0.0025),"divider current");
    d.component("r2")->parameters.insert("resistance",3000); r=solver.solve(d); require(close(r.voltages.value("r1:b"),3.75),"parameter changes electrical result");
    d=divider(); d.components.removeLast(); d.wires.removeLast(); d.wires.removeLast(); r=solver.solve(d); require(r.success&&close(r.currents.value("r1"),0,1e-8),"open circuit carries no current");

    d=CircuitDocument(); add(d,"s","voltage-source"); add(d,"r","resistor",{{"resistance",220}}); add(d,"l","led");
    wire(d,"s","p","r","a"); wire(d,"r","b","l","p"); wire(d,"l","n","s","n");
    r=solver.solve(d); require(r.success&&close(r.currents.value("l"),3.0/230.0),"LED nonlinear resistor network"); require(r.states.value("l")>0.5,"LED brightness follows current");
    d.wires[1].to.pinId="n"; d.wires[2].from.pinId="p"; r=solver.solve(d); require(r.success&&r.states.value("l")==0,"LED reverse polarity stays dark");

    d=divider(); add(d,"bb","breadboard-half"); d.wires.clear();
    wire(d,"s","p","bb","A1"); wire(d,"bb","E1","r1","a"); wire(d,"r1","b","r2","a"); wire(d,"r2","b","s","n");
    r=solver.solve(d); require(r.success&&close(r.voltages.value("r2:a"),2.5),"breadboard A-E group conducts");
    d.wires[1].from.pinId="F1"; r=solver.solve(d); require(r.success&&close(r.voltages.value("r2:a"),0),"breadboard center channel isolates groups");
    d=divider(); add(d,"bb","breadboard-full"); d.wires.clear();
    wire(d,"s","p","bb","L+1"); wire(d,"bb",QStringLiteral("L+")+QString::number(ComponentCatalog::find("breadboard-full")->defaults.value("railSplitAt").toInt()-1),"r1","a"); wire(d,"r1","b","r2","a"); wire(d,"r2","b","s","n");
    r=solver.solve(d); require(r.success&&close(r.voltages.value("r2:a"),2.5),"breadboard power rail conducts within segment");
    d.wires[1].from.pinId=QStringLiteral("L+")+QString::number(ComponentCatalog::find("breadboard-full")->defaults.value("railSplitAt").toInt()); r=solver.solve(d); require(r.success&&close(r.voltages.value("r2:a"),0),"breadboard split power rail stays isolated");

    d=CircuitDocument(); add(d,"s","voltage-source"); add(d,"r","resistor"); add(d,"c","capacitor");
    wire(d,"s","p","r","a"); wire(d,"r","b","c","p"); wire(d,"c","n","s","n");
    solver.reset(); r=solver.solve(d,{},0.001); require(r.success&&close(r.voltages.value("c:p"),2.5),"backward Euler RC first step");
    r=solver.solve(d,{},0.001); require(r.success&&close(r.voltages.value("c:p"),3.75),"capacitor retains charge across steps");
    solver.reset(); r=solver.solve(d,{},0.001); require(close(r.voltages.value("c:p"),2.5),"reset restores initial capacitor state");

    d=CircuitDocument(); add(d,"s","voltage-source"); add(d,"r","resistor"); add(d,"l","inductor",{{"inductance",1.0}});
    wire(d,"s","p","r","a"); wire(d,"r","b","l","p"); wire(d,"l","n","s","n");
    solver.reset(); r=solver.solve(d,{},0.001); require(r.success&&close(r.currents.value("l"),0.0025),"backward Euler RL first step");
    r=solver.solve(d,{},0.001); require(r.success&&close(r.currents.value("l"),0.00375),"inductor retains current across steps");
    r=solver.solve(d); require(r.success&&close(r.currents.value("l"),0.005),"inductor DC operating point is short circuit");

    d=CircuitDocument(); add(d,"s","voltage-source",{{"voltage",9}}); add(d,"r","resistor"); add(d,"z","zener");
    wire(d,"s","p","r","a"); wire(d,"r","b","z","n"); wire(d,"z","p","s","n");
    r=solver.solve(d); require(r.success&&close(r.voltages.value("z:n"),9-(9-5.1)/1010*1000),"zener reverse breakdown stabilizes voltage");

    d=divider(); add(d,"m","multimeter"); wire(d,"m","p","r1","b"); wire(d,"m","n","s","n");
    r=solver.solve(d); require(r.success&&close(r.states.value("m"),5.0/(2.0+1000.0/1e7)),"voltmeter measurement includes actual10M input loading");
    d=CircuitDocument(); add(d,"s","voltage-source"); add(d,"r","resistor"); add(d,"m","ammeter");
    wire(d,"s","p","r","a"); wire(d,"r","b","m","p"); wire(d,"m","n","s","n");
    r=solver.solve(d); require(r.success&&close(r.states.value("m"),5.0/1000.01),"ammeter physically inserts shunt in series");
    d=CircuitDocument(); add(d,"g","signal-generator",{{"frequency",1},{"amplitude",5},{"offset",0},{"outputResistance",50}}); add(d,"scope","oscilloscope");
    wire(d,"g","p","scope","p"); wire(d,"g","n","scope","n");
    solver.reset(); r=solver.solve(d,{},0.25); require(r.success&&close(r.states.value("scope"),5*1e6/(1e6+50)),"sine generator quarterperiod and oscilloscope input loading");
    r=solver.solve(d,{},0.25); require(r.success&&close(r.states.value("scope"),0),"generator accumulates elapsed simulation time");
    solver.reset(); r=solver.solve(d,{},0.25); require(close(r.states.value("scope"),5*1e6/(1e6+50)),"generator reset restores phase");
    d.component("g")->parameters.insert("waveform","square"); solver.reset(); r=solver.solve(d,{},0.1); require(r.states.value("scope")>4.99,"square waveform high");
    r=solver.solve(d,{},0.5); require(r.states.value("scope")< -4.99,"square waveform low");

    d=CircuitDocument(); add(d,"s","voltage-source"); add(d,"g","logic-and");
    wire(d,"s","p","g","VCC"); wire(d,"s","n","g","GND"); wire(d,"s","p","g","A"); wire(d,"s","p","g","B");
    solver.reset(); r=solver.solve(d); require(r.success&&r.states.value("g")==1&&close(r.voltages.value("g:Y"),5),"AND uses real powered inputs");
    d.wires.last().from.pinId="n"; r=solver.solve(d); require(r.success&&r.states.value("g")==0,"AND low input changes output");
    d.wires.removeFirst(); solver.reset(); r=solver.solve(d); require(r.success&&!r.warnings.isEmpty()&&close(r.voltages.value("g:Y"),0),"unpowered gate does not generate output power");

    d=CircuitDocument(); add(d,"a","arduino-uno"); add(d,"l","led"); add(d,"r","resistor",{{"resistance",220}});
    wire(d,"a","D13","r","a"); wire(d,"r","b","l","p"); wire(d,"l","n","a","GND");
    r=solver.solve(d,{{"a:D13",5}}); require(r.success&&r.states.value("l")>0.5,"AVR drive reaches LED via actual wire/resistor");
    r=solver.solve(d,{{"a:D13",0}}); require(r.success&&r.states.value("l")==0,"AVR drive low turns LED off");
    r=solver.solve(d,{},0,{{"a:D13",5}}); require(r.success&&r.currents.value("l")<0.0002,"AVR input pullup is weak 30k source");
    d.boardId="mega"; r=solver.solve(d); require(!r.success,"board mismatch rejected");

    d=CircuitDocument(); add(d,"s","voltage-source"); add(d,"b","button"); add(d,"r","resistor");
    wire(d,"s","p","b","a"); wire(d,"b","a2","r","a"); wire(d,"r","b","s","n");
    r=solver.solve(d); require(r.success&&close(r.currents.value("r"),0.005),"physical button same-side contacts are always joined");
    d.wires[1].from.pinId="b2"; r=solver.solve(d); require(r.success&&close(r.currents.value("r"),0,1e-8),"open button isolates opposite side");
    d.component("b")->parameters.insert("closed",true); r=solver.solve(d); require(r.success&&r.currents.value("r")>0.0049,"pressed button closes network");

    // Real lead insertion uses the same graph as hover feedback and the solver.
    d=CircuitDocument(); add(d,"bb","breadboard-half"); d.component("bb")->position={0,0};
    add(d,"r1","resistor"); add(d,"r2","resistor"); add(d,"s","voltage-source");
    const auto placePin=[&](const QString &id,const QString &pin,const QPointF &target) {
        auto *part=d.component(id); const auto current=d.pinPosition({id,pin});
        part->position+=target-current;
    };
    placePin("r1","a",d.pinPosition({"bb","A2"}));
    placePin("r2","a",d.pinPosition({"r1","b"}));
    const auto socketFor=[&](const QString &id,const QString &pin) {
        for(const auto &contact:CircuitConnectivity::physicalContacts(d))
            if(contact.first==PinRef{id,pin})return contact.second;
        return PinRef{};
    };
    const auto first=socketFor("r1","a"),middle=socketFor("r1","b"),last=socketFor("r2","b");
    require(!first.pinId.isEmpty()&&!middle.pinId.isEmpty()&&!last.pinId.isEmpty(),"resistor leads actually enter three breadboard columns");
    wire(d,"s","p","bb",first.pinId);wire(d,"s","n","bb",last.pinId);
    solver.reset();r=solver.solve(d);
    require(r.success&&close(r.voltages.value("r1:b"),2.5),"inserted lead divider conducts without artificial component wires");
    const auto net=CircuitConnectivity::connectedPins(d,{"r1","b"});
    require(net.contains("r2:a")&&net.contains("bb:"+middle.pinId)&&!net.contains("s:p"),"highlight net follows shared inserted column and isolates resistor ends");
    const auto beforeMove=d.component("r2")->position;d.component("r2")->position+=QPointF(0,3);
    require(CircuitConnectivity::physicalContacts(d).size()==2,"moving leads away from holes breaks physical contacts");
    r=solver.solve(d);require(r.success&&close(r.currents.value("r1"),0,1e-8),"dislodged resistor opens actual network");
    const auto snapped=CircuitConnectivity::snapPlacement(d,"r2",beforeMove+QPointF(.6,.4));
    require(QLineF(snapped,beforeMove).length()<.8,"snap corrects placement to exact holes using lead geometry");
    d.component("r2")->position=snapped;r=solver.solve(d);
    require(r.success&&close(r.voltages.value("r1:b"),2.5),"snapped insertion restores electrical connection");
    d.physicalContactsEnabled=false;r=solver.solve(d);
    require(r.success&&close(r.currents.value("r1"),0,1e-8),"legacy explicit-wire mode does not infer inserted lead contacts");
    require(CircuitConnectivity::physicalContacts(d).isEmpty(),"legacy mode hover has no invented physical link");
    d.physicalContactsEnabled=true;
    d.component("bb")->rotation=90;d.component("r1")->rotation=90;d.component("r2")->rotation=90;
    placePin("r1","a",d.pinPosition({"bb","A2"}));placePin("r2","a",d.pinPosition({"r1","b"}));
    require(CircuitConnectivity::physicalContacts(d).size()==4,"rotating the whole assembly preserves transformed lead contacts");
    const auto explicitJson=d.toJson();CircuitDocument restored;
    require(CircuitDocument::fromJson(explicitJson,&restored)&&restored.physicalContactsEnabled&&restored.toJson()==explicitJson,"v2 roundtrip preserves enabled physical contacts");
    auto legacy=explicitJson;legacy["formatVersion"]=1;legacy.remove("physicalContacts");
    require(CircuitDocument::fromJson(legacy,&restored)&&!restored.physicalContactsEnabled,"v1 migration preserves explicit wiring without accidental new contact shorts");
    legacy=d.toJson();legacy["formatVersion"]=1;legacy.remove("physicalContacts");
    auto components=legacy.value("components").toArray();components[0]=QJsonObject{{"id","bb"},{"type","breadboard-full"},{"version",1},{"position",QJsonArray{0,0}},{"rotation",0},{"parameters",QJsonObject{{"rows",63},{"rails",true},{"railSplitAt",32}}}};legacy["components"]=components;
    QJsonArray legacyWires;legacyWires.append(QJsonObject{{"id","0"},{"from",QJsonObject{{"component","s"},{"pin","p"}}},{"to",QJsonObject{{"component","bb"},{"pin","L+31"}}},{"color","#ff0000"},{"route",QJsonArray{}}});
    legacyWires.append(QJsonObject{{"id","1"},{"from",QJsonObject{{"component","s"},{"pin","n"}}},{"to",QJsonObject{{"component","bb"},{"pin","L+32"}}},{"color","#000000"},{"route",QJsonArray{}}});legacy["wires"]=legacyWires;
    require(CircuitDocument::fromJson(legacy,&restored),"legacy full breadboard migration loads");
    const auto *full=ComponentCatalog::find("breadboard-full");
    if(full->defaults.value("railHoles").toInt()==50) {
        require(restored.wires[0].to.pinId=="L+25"&&restored.wires[1].to.pinId=="L+26","old rail boundary maps to two new rail segments");
        require(restored.component("bb")->parameters.value("rows")==full->defaults.value("rows"),"old board topology values migrate to image geometry");
    }
    const auto separate=CircuitConnectivity::connectedPins(restored,restored.wires[0].to);
    require(!separate.contains(restored.wires[1].to.key()),"legacy migration never joins split power rail halves");
    r=solver.solve(restored);require(r.success,"legacy wiring preserves distinct power segments after geometry migration");
    d=CircuitDocument();add(d,"r1","resistor");add(d,"r2","resistor");
    d.component("r2")->position=d.component("r1")->position;
    require(CircuitConnectivity::physicalContacts(d).isEmpty()&&
            !CircuitConnectivity::connectedPins(d,{"r1","a"}).contains("r2:a"),
            "overlapping two part bodies or leads outside a breadboard never invents a net");
    d=CircuitDocument();add(d,"bb","breadboard-half");add(d,"a","arduino-uno");
    const auto *uno=ComponentCatalog::find("arduino-uno");
    QString groundAlias;for(const auto &pin:uno->pins)if(pin.id.startsWith("GND")&&pin.id!="GND"){groundAlias=pin.id;break;}
    if(!groundAlias.isEmpty()) {
        const auto groundNet=CircuitConnectivity::connectedPins(d,{"a","GND"});
        require(groundNet.contains("a:"+groundAlias),"physical Arduino ground sockets share the same electrical node");
        add(d,"r","resistor");wire(d,"a","5V","r","a");wire(d,"r","b","a",groundAlias);
        r=solver.solve(d);require(r.success&&close(r.currents.value("r"),.005),"ground alias supports actual powered resistor current");
    }

    // A hardware bus transaction can change a port between two timed steps.
    // Settling that new output must retain capacitor voltage and inductor current.
    d=CircuitDocument();add(d,"s","voltage-source");add(d,"r","resistor");add(d,"c","capacitor");
    wire(d,"s","p","r","a");wire(d,"r","b","c","p");wire(d,"c","n","s","n");
    solver.reset();r=solver.solve(d,{},.001);require(r.success&&close(r.voltages.value("c:p"),2.5),"RC starts at expected transient voltage");
    r=solver.settle(d);require(r.success&&close(r.voltages.value("c:p"),2.5),"zero-time bus settling retains capacitor charge");
    r=solver.solve(d,{},.001);require(r.success&&close(r.voltages.value("c:p"),3.75),"bus settling does not advance capacitor time");
    d.component("c")->parameters.insert("initialVoltage",3.0);solver.reset();
    r=solver.settle(d);require(r.success&&close(r.voltages.value("c:p"),3.0),"initial zero-time settling honours explicit capacitor charge");
    d=CircuitDocument();add(d,"s","voltage-source");add(d,"r","resistor");add(d,"l","inductor",{{"inductance",1.0}});
    wire(d,"s","p","r","a");wire(d,"r","b","l","p");wire(d,"l","n","s","n");
    solver.reset();r=solver.solve(d,{},.001);require(r.success&&close(r.currents.value("l"),.0025),"RL starts at expected transient current");
    r=solver.settle(d);require(r.success&&close(r.currents.value("l"),.0025)&&close(r.voltages.value("l:p"),2.5),"zero-time bus settling retains inductor current");
    r=solver.solve(d,{},.001);require(r.success&&close(r.currents.value("l"),.00375),"bus settling does not advance inductor time");

    d=divider(); d.sources.insert("sketch.ino", "void setup() {}\nvoid loop() {}\n"); d.sources.insert("helper.cpp", "int value() { return 7; }\n"); d.sources.insert("helper.h", "int value();\n"); d.libraries.insert("Servo","1.3.0");
    d.components[0].position=QPointF(-12.5,45.25); d.components[0].rotation=90; d.wires[0].color=QColor("#111111"); d.wires[0].route={QPointF(10,20),QPointF(30,40)};
    QTemporaryDir tmp; QString error; const auto path=tmp.filePath("circuit.robocircuit");
    require(d.save(path,&error),"portable document saves"); CircuitDocument loaded; require(CircuitDocument::load(path,&loaded,&error),"portable document loads"); require(loaded.toJson()==d.toJson(),"all source/library/geometry/wire parameters roundtrip exactly");
    const auto extensionless = tmp.filePath("TestArduino1");
    require(d.save(extensionless,&error)&&CircuitDocument::isCircuitFile(extensionless),
            "Historical extensionless circuit is recognized by its format marker");
    require(CircuitDocument::load(extensionless,&loaded,&error)&&loaded.toJson()==d.toJson(),
            "Extensionless circuit recovers all source and geometry without a rename");
    QFile unrelated(tmp.filePath("unrelated"));
    require(unrelated.open(QIODevice::WriteOnly)&&unrelated.write("{\"format\":\"ev3-studio-project\"}")>0,
            "Unrelated extensionless JSON fixture writes");unrelated.close();
    require(!CircuitDocument::isCircuitFile(unrelated.fileName())&&!CircuitDocument::isCircuitFile(tmp.filePath("missing")),
            "Recovery routing excludes unrelated JSON and unreadable paths");
    auto broken=d.toJson(); auto wires=broken.value("wires").toArray(); auto w=wires[0].toObject(); w["from"]=QJsonObject{{"component","missing"},{"pin","a"}}; wires[0]=w; broken["wires"]=wires;
    const auto before=loaded.toJson(); require(!CircuitDocument::fromJson(broken,&loaded,&error)&&loaded.toJson()==before,"invalid input is rejected atomically");
    require(!CircuitDocument::validSourceName("../../bad.cpp")&&!CircuitDocument::validSourceName("bad.txt"),"unsafe filenames rejected");

    d=divider(); d.component("r1")->parameters.insert("resistance",-1); require(!solver.solve(d).success,"negative resistance rejected");
    d=divider(); d.wires[0].from.pinId="missing"; require(!solver.solve(d).success,"missing physical pin rejected");
    d=divider(); add(d,"u","neopixel"); require(!solver.solve(d).success,"unimplemented component never pretends simulated");
    d=divider();d.component("s")->typeId="battery-9v";wire(d,"s","p","s","n");require(!solver.solve(d).success,"shorted unprotected battery is diagnosed in editing preview");
    d=divider(); add(d,"bb","breadboard-mini",{{"rows",2147483647}}); require(!solver.solve(d).success,"hostile breadboard dimensions rejected before looping");
    d=CircuitDocument(); for(int i=0;i<24;++i) add(d,QString::number(i),"breadboard-full"); require(!solver.solve(d).success,"large endpoint graph rejected before dense matrix allocation");
    const auto unchangedDocument=loaded.toJson();
    require(!CircuitDocument::fromJson(d.toJson(),&loaded,&error)&&loaded.toJson()==unchangedDocument,
            "oversized known pin graph rejected atomically before editor can allocate pin graphics");
    require(ComponentCatalog::all().size()>100,"full initial catalog retained");
    std::cout<<"Circuit document/network/analogue/digital/AVR boundary tests passed\n";
}
