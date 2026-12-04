#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace studio::arduino;
namespace {
int checks=0;
void require(bool pass,const char *message) { ++checks;if(!pass){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);} }
void add(CircuitDocument &d,const QString &id,const QString &type,const QJsonObject &parameters={})
{ CircuitComponent c;c.id=id;c.typeId=type;c.parameters=parameters;c.position={double(d.components.size()*1000),1000};d.components.append(c); }
void wire(CircuitDocument &d,const QString &a,const QString &pa,const QString &b,const QString &pb)
{ CircuitWire w;w.id=QString::number(d.wires.size());w.from={a,pa};w.to={b,pb};d.wires.append(w); }
CircuitResult solve(CircuitSolver &solver,const CircuitDocument &d,double dt=0)
{ auto result=solver.solve(d,{},dt);if(!result.success)std::cerr<<result.error.toStdString()<<'\n';return result; }
double v(const CircuitResult &r,const QString &pin){return r.voltages.value(pin);}
CircuitDocument supply(double volts=5)
{ CircuitDocument d;d.physicalContactsEnabled=false;add(d,"s","voltage-source",{{"voltage",volts}});return d; }
void ground(CircuitDocument &d,const QString &id,const QString &pin){wire(d,"s","n",id,pin);}
void power(CircuitDocument &d,const QString &id,const QString &pin){wire(d,"s","p",id,pin);}
}

int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);CircuitSolver solver;CircuitResult r;
    // This isolated photovoltaic source must establish its own reference and
    // change both voltage and load current when illumination changes.
    CircuitDocument d;d.physicalContactsEnabled=false;
    add(d,"solar","solar-cell",{{"internalResistance",25.0}});add(d,"load","resistor",{{"resistance",25.0}});
    wire(d,"solar","p","load","a");wire(d,"solar","n","load","b");
    r=solve(solver,d);require(r.success&&std::abs(v(r,"solar:p")-2.5)<1e-5,"solar-cell loaded operating point");
    require(std::abs(r.currents.value("load")-.1)<1e-6,"solar load current is computed electrically");
    d.component("solar")->parameters["illumination"]=50.0;r=solve(solver,d);
    require(r.success&&std::abs(v(r,"solar:p")-1.25)<1e-5,"solar illumination changes output");
    d.component("solar")->parameters["internalResistance"]=0.0;r=solver.solve(d);
    require(!r.success,"zero solar resistance rejected rather than producing NaN");

    d=supply(9);add(d,"r","resistor-power-5w",{{"resistance",10.0}});power(d,"r","a");ground(d,"r","b");
    r=solve(solver,d);require(r.success&&std::abs(r.currents.value("r")-.9)<1e-6,"5W resistor has actual resistance and load current");
    require(!r.warnings.isEmpty(),"5W resistor warns when calculated dissipation exceeds its rating");

    for(const auto &type:QStringList{"transistor-npn","darlington-tip120"}) {
        d=supply();add(d,"q",type);add(d,"load","resistor",{{"resistance",1000.0}});add(d,"base","resistor",{{"resistance",10000.0}});
        power(d,"load","a");wire(d,"load","b","q","C");ground(d,"q","E");power(d,"base","a");wire(d,"base","b","q","B");
        solver.reset();r=solve(solver,d);
        require(r.success&&v(r,"q:C")<(type=="darlington-tip120"?.9:.3),"base current switches collector load");
        require(r.currents.value("load")>.004,"transistor collector supplies actual load current");
        d.wires[d.wires.size()-2].from.pinId="n";r=solve(solver,d);
        require(r.success&&v(r,"q:C")>4.99,"zero base drive releases collector load");
    }
    d=supply();add(d,"q","transistor-pnp");add(d,"load","resistor");add(d,"base","resistor",{{"resistance",10000.0}});
    power(d,"q","E");wire(d,"q","C","load","a");ground(d,"load","b");ground(d,"base","a");wire(d,"base","b","q","B");
    solver.reset();r=solve(solver,d);require(r.success&&v(r,"q:C")>4.7,"PNP high-side collector current");

    for(const auto &type:QStringList{"mosfet-n","mosfet-n-depletion"}) {
        d=supply();add(d,"q",type);add(d,"load","resistor");power(d,"load","a");wire(d,"load","b","q","D");ground(d,"q","S");power(d,"q","G");
        solver.reset();r=solve(solver,d);require(r.success&&v(r,"q:D")<.1,"NMOS actual gate drive switches drain load");
        d.wires.last().from.pinId="n";r=solve(solver,d);require(r.success&&v(r,"q:D")>4.99,"NMOS gate low blocks forward channel");
        const auto *q=ComponentCatalog::find(type);
        require(q&&q->pins.size()==3&&q->pins[0].id==(type.endsWith("depletion")?"G":"D"),"MOS pin order follows pictured DGS/GDS markings");
    }
    for(const auto &type:QStringList{"mosfet-p","mosfet-p-depletion"}) {
        d=supply();add(d,"q",type);add(d,"load","resistor");power(d,"q","S");wire(d,"q","D","load","a");ground(d,"load","b");ground(d,"q","G");
        solver.reset();r=solve(solver,d);require(r.success&&v(r,"q:D")>4.9,"PMOS high-side actual gate drive");
        d.wires.last().from.pinId="p";r=solve(solver,d);require(r.success&&v(r,"q:D")<.01,"PMOS gate at source blocks channel");
    }

    for(const auto &type:QStringList{"regulator-5v","regulator-3v3"}) {
        d=supply(9);add(d,"u",type);add(d,"load","resistor");power(d,"u","IN");ground(d,"u","GND");wire(d,"u","OUT","load","a");ground(d,"load","b");
        solver.reset();r=solve(solver,d);const double target=type=="regulator-5v"?5:3.3;
        require(r.success&&std::abs(v(r,"u:OUT")-target)<.002,"regulator actual loaded output");
        d.component("s")->parameters["voltage"]=3.0;r=solve(solver,d);
        require(r.success&&v(r,"u:OUT")<1.51,"regulator cannot create nominal voltage without input headroom");
    }

    // Open collector must pull low and must not source a high without its
    // external pull-up. This distinguishes comparator behavior from a logic gate.
    for(const auto &type:QStringList{"comparator-lm393","comparator-lm339"}) {
        d=supply();add(d,"u",type);add(d,"pull","resistor",{{"resistance",10000.0}});
        const bool quad=type.endsWith("339");power(d,"u",quad?"3":"8");ground(d,"u",quad?"12":"4");
        power(d,"u",quad?"7":"3");ground(d,"u",quad?"6":"2");power(d,"pull","a");wire(d,"pull","b","u","1");
        solver.reset();r=solve(solver,d);require(r.success&&v(r,"u:1")>4.99,"comparator open collector releases pullup");
        d.wires[2].from.pinId="n";d.wires[3].from.pinId="p";r=solve(solver,d);
        require(r.success&&v(r,"u:1")<.01,"comparator inverted differential sinks pullup");
        d.wires.removeLast();d.wires[2].from.pinId="p";d.wires[3].from.pinId="n";r=solve(solver,d);
        require(r.success&&v(r,"u:1")<.01,"comparator alone never sources an output high");
        d.wires[2].from.pinId="n";d.wires[3].from.pinId="p";wire(d,"pull","b","u","1");d.wires.removeAt(1);
        r=solve(solver,d);require(r.success&&v(r,"u:1")>4.99,"comparator missing supply return cannot operate its output transistor");
    }

    d=supply();add(d,"u","optocoupler-4n35");add(d,"ledR","resistor",{{"resistance",220.0}});add(d,"pull","resistor",{{"resistance",10000.0}});
    power(d,"ledR","a");wire(d,"ledR","b","u","1");ground(d,"u","2");power(d,"pull","a");wire(d,"pull","b","u","5");ground(d,"u","4");
    solver.reset();r=solve(solver,d);require(r.success&&v(r,"u:5")<.3,"optocoupler illuminated phototransistor sinks external pullup");
    d.wires[0].from.pinId="n";r=solve(solver,d);require(r.success&&v(r,"u:5")>4.99,"unlit optocoupler releases isolated collector");

    for(const auto &type:QStringList{"relay-spdt","relay-dpdt"}) {
        d=supply();add(d,"r",type);add(d,"load","resistor");power(d,"r","coil1");ground(d,"r","coil2");
        const QString common=type.endsWith("spdt")?"COM":"COM1",no=type.endsWith("spdt")?"NO":"NO1";
        power(d,"r",common);wire(d,"r",no,"load","a");ground(d,"load","b");solver.reset();
        r=solve(solver,d,.001);r=solve(solver,d,.001);
        require(r.success&&v(r,"load:a")>4.99,"energized relay transfers NO contact");
        d.wires[0].from.pinId="n";r=solve(solver,d,.001);r=solve(solver,d,.001);
        require(r.success&&v(r,"load:a")<.01,"relay drops out without coil supply");
    }

    d=supply();add(d,"u","motor-driver-l293d");add(d,"load","resistor",{{"resistance",100.0}});
    power(d,"u","16");power(d,"u","8");ground(d,"u","4");power(d,"u","1");power(d,"u","2");ground(d,"u","7");
    wire(d,"u","3","load","a");wire(d,"u","6","load","b");solver.reset();r=solve(solver,d);
    require(r.success&&v(r,"u:3")-v(r,"u:6")>2.5,"L293D enabled bridge produces a loaded motor voltage");
    d.wires[3].from.pinId="n";r=solve(solver,d);require(r.success&&std::abs(v(r,"u:3")-v(r,"u:6"))<.01,"disabled bridge is high impedance");

    // The 555 uses its real trigger/threshold/control/reset/discharge pins.
    // State is sampled once per converged time step, not per Newton iteration.
    for(const auto &type:QStringList{"timer-555","timer-556"}) {
        d=supply();add(d,"u",type);const bool dual=type.endsWith("556");
        power(d,"u",dual?"14":"8");ground(d,"u",dual?"7":"1");power(d,"u","4");ground(d,"u",dual?"6":"2");ground(d,"u",dual?"2":"6");
        solver.reset();r=solve(solver,d,.001);r=solve(solver,d,.001);
        const QString out=dual?"5":"3",discharge=dual?"1":"7";
        require(r.success&&v(r,"u:"+out)>3.9,"timer low trigger sets output latch");
        d.wires[2].from.pinId="n";r=solve(solver,d,.001);r=solve(solver,d,.001);
        require(r.success&&v(r,"u:"+out)<.2&&v(r,"u:"+discharge)<.01,"timer reset dominates trigger and enables discharge");
    }

    const auto oscillatorTransitions=[&](double capacitance) {
        auto network=supply();add(network,"u","timer-555");add(network,"ra","resistor",{{"resistance",1000.0}});
        add(network,"rb","resistor",{{"resistance",1000.0}});add(network,"cap","capacitor",{{"capacitance",capacitance}});
        power(network,"u","8");power(network,"u","4");ground(network,"u","1");power(network,"ra","a");
        wire(network,"ra","b","u","7");wire(network,"u","7","rb","a");wire(network,"rb","b","u","2");
        wire(network,"u","2","u","6");wire(network,"u","6","cap","p");ground(network,"cap","n");
        solver.reset();int transitions=0;bool previous=false;
        for(int step=0;step<1000;++step) {
            const auto sample=solver.solve(network,{},.0002);
            require(sample.success,"555 external RC oscillator converges each step");
            const bool state=v(sample,"u:3")>2.5;if(state!=previous)++transitions;previous=state;
        }
        return transitions;
    };
    const int faster=oscillatorTransitions(10e-6),slower=oscillatorTransitions(20e-6);
    require(faster>=12&&slower>=6&&faster>slower*1.5,"555 oscillator timing follows its connected physical RC network");

    d=supply(9);add(d,"input","voltage-source",{{"voltage",2.5}});ground(d,"input","n");add(d,"u","opamp");
    power(d,"u","7");ground(d,"u","4");wire(d,"input","p","u","3");wire(d,"u","6","u","2");
    add(d,"load","resistor");wire(d,"u","6","load","a");ground(d,"load","b");solver.reset();r=solve(solver,d);
    require(r.success&&std::abs(v(r,"u:6")-2.5)<.02,"opamp negative-feedback voltage follower converges with load");
    require(ComponentCatalog::find("opamp")->pins.size()==8,"opamp complete physical DIP8 pins");
    d.wires.removeAt(2);solver.reset();r=solve(solver,d);
    require(r.success&&std::abs(v(r,"u:6"))<1e-4,"opamp missing ground return does not create output power");

    std::cout<<"PASS: "<<checks<<" analog electrical assertions\n";
}
