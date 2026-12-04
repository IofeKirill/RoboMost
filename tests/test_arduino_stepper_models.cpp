#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace studio::arduino;
namespace {
int checks=0;
void require(bool ok,const char *what){++checks;if(!ok){std::cerr<<"FAIL: "<<what<<'\n';std::exit(1);}}
bool close(double a,double b,double tolerance=1e-4){return std::abs(a-b)<tolerance;}
void add(CircuitDocument &d,const QString &id,const QString &type,const QJsonObject &p={}){CircuitComponent c;c.id=id;c.typeId=type;c.parameters=p;c.position={1000.0*d.components.size(),1000};d.components.append(c);}
void wire(CircuitDocument &d,const QString &a,const QString &ap,const QString &b,const QString &bp){CircuitWire w;w.id=QString::number(d.wires.size());w.from={a,ap};w.to={b,bp};d.wires.append(w);}
CircuitResult solve(CircuitSolver &s,const CircuitDocument &d,const QMap<QString,double> &v={},double dt=.0001){auto r=s.solve(d,v,dt);if(!r.success)std::cerr<<qPrintable(r.error)<<'\n';require(r.success,"stepper circuit converges");return r;}
CircuitDocument bipolar(const QString &driver){CircuitDocument d;d.physicalContactsEnabled=false;add(d,"s","voltage-source",{{"voltage",12}});add(d,"l","voltage-source",{{"voltage",5}});add(d,"x",driver);add(d,"m","stepper-nema17");wire(d,"s","n","l","n");wire(d,"s","p","x",driver.endsWith("s2210")?"VM":"VMOT");wire(d,"s","n","x","GND_M");wire(d,"l","n","x","GND");if(!driver.endsWith("drv8825"))wire(d,"l","p","x",driver.endsWith("s2210")?"VIO":"VDD");const bool a=driver.endsWith("a4988");wire(d,"x",a?"1A":"A1","m","A1");wire(d,"x",a?"1B":"A2","m","A2");wire(d,"x",a?"2A":"B1","m","B1");wire(d,"x",a?"2B":"B2","m","B2");return d;}
QMap<QString,double> controls(const QString &driver){QMap<QString,double>v{{"x:STEP",0},{"x:DIR",5},{"x:EN",0}};if(!driver.endsWith("s2210")){v["x:RESET"]=5;v["x:SLEEP"]=5;}return v;}
CircuitResult pulse(CircuitSolver &s,const CircuitDocument &d,QMap<QString,double> &v){v["x:STEP"]=0;solve(s,d,v);v["x:STEP"]=5;return solve(s,d,v);}
}
int main(int argc,char **argv){QCoreApplication app(argc,argv);
 for(const auto &type:QStringList{"stepper-driver-a4988","stepper-driver-drv8825","stepper-driver-s2210"}){
  auto d=bipolar(type);auto v=controls(type);CircuitSolver s;auto r=solve(s,d,v);require(close(r.states.value("m/stepCount"),0),"initial energizing aligns without invented steps");
  const double factor=type.endsWith("s2210")?-.125:1;
  for(int n=0;n<16;++n)r=pulse(s,d,v);
  require(close(r.states.value("m/stepCount"),16*factor),"electrical phase currents move fullsteps/microsteps");
  require(close(r.states.value("x/stepCount"),16*factor),"translator counts once per rising edge");
  for(int n=0;n<5;++n)r=solve(s,d,v);require(close(r.states.value("m/stepCount"),16*factor),"held STEP does not repeat motion");
  r=s.settle(d,v);require(r.success&&close(r.states.value("m/stepCount"),16*factor),"zero-time settling does not duplicate an edge");
  require(std::abs(r.currents.value("s"))>.01,"actual motor power loads VMOT supply");
  v["x:DIR"]=0;for(int n=0;n<16;++n)r=pulse(s,d,v);require(close(r.states.value("m/stepCount"),0),"DIR reversal returns shaft");
  v["x:EN"]=5;r=solve(s,d,v);const double before=r.states.value("m/stepCount");for(int n=0;n<8;++n)r=pulse(s,d,v);require(close(r.states.value("m/stepCount"),before),"EN disables winding motion");
  require(std::abs(r.currents.value("s"))<.01,"disabled bridges release motor supply load");
  auto disconnected=bipolar(type);disconnected.component("s")->parameters["enabled"]=false;s.reset();v=controls(type);solve(s,disconnected,v);for(int n=0;n<8;++n)r=pulse(s,disconnected,v);require(close(r.states.value("m/stepCount"),0),"unpowered driver cannot rotate motor");
  for(const double sourceLimit:{.001,.005,.01,.02,.05,.1,.5,2.0}) {
   d=bipolar(type);d.component("s")->parameters["currentLimit"]=sourceLimit;s.reset();v=controls(type);r=solve(s,d,v);
   require(std::abs(r.currents.value("s"))<=sourceLimit+1e-6,"all current-limit midpoints solve with bounded supply current");
   require(r.states.value("s/outputVolts")<=12.000001,"CC solution never exceeds the supply voltage setting");
   require(close(r.states.value("m/stepCount"),0),"weak supply initial field cannot invent motor travel");
  }
  d=bipolar(type);d.wires.removeLast();s.reset();v=controls(type);solve(s,d,v);for(int n=0;n<32;++n)r=pulse(s,d,v);require(std::abs(r.states.value("m/stepCount"))<2,"one open winding cannot invent continuous revolutions");
 }
 // Both drivers have hardware microstep tables, not an arbitrary software angle knob.
 for(const auto &type:QStringList{"stepper-driver-a4988","stepper-driver-drv8825"}){auto d=bipolar(type);auto v=controls(type);v[type.endsWith("a4988")?"x:MS1":"x:M0"]=5;CircuitSolver s;solve(s,d,v);auto r=pulse(s,d,v);require(close(r.states.value("m/stepCount"),.5),"mode pin selects halfstep");v["x:RESET"]=0;r=solve(s,d,v);require(close(r.states.value("x/stepCount"),0),"RESET returns translator to home");}
 // The highest hardware subdivision preserves the actual fractional movement.
 for(const auto &type:QStringList{"stepper-driver-a4988","stepper-driver-drv8825","stepper-driver-s2210"}) {
  auto d=bipolar(type);auto v=controls(type);const bool tmc=type.endsWith("s2210"),drv=type.endsWith("drv8825");
  const QStringList modePins=tmc?QStringList{"CFG0","CFG1"}:drv?QStringList{"M0","M1","M2"}:QStringList{"MS1","MS2","MS3"};
  for(const auto &pin:modePins)v["x:"+pin]=5;
  const double subdivision=tmc?64:drv?32:16,expected=(tmc?-1.0:1.0)/subdivision;
  CircuitSolver solver;solve(solver,d,v);const auto result=pulse(solver,d,v);
  require(close(result.states.value("x/microsteps"),subdivision),"highest hardware microstep table selects 1/16, 1/32 or 1/64");
  require(close(result.states.value("m/stepCount"),expected,1e-6),"highest microstep moves actual winding field by the expected fraction");
  if(tmc) {
   require(result.texts.value("m").contains("-0.015625"),"1/64 step readout preserves all six fractional digits");
   require(!result.texts.value("m").contains("0.0156250"),"fractional step readout has no artificial trailing zero");
  }
 }
 // Shared motor supplies choose the low-voltage branch independently of the
 // order of heterogeneous drivers, whose UVLO thresholds are different.
 for(const bool tmcFirst:{false,true})for(const double limit:{.05,.08}) {
  const QString first=tmcFirst?"stepper-driver-s2210":"stepper-driver-a4988";
  const QString second=tmcFirst?"stepper-driver-a4988":"stepper-driver-s2210";
  auto d=bipolar(first);auto v=controls(first);d.component("s")->parameters["currentLimit"]=limit;
  add(d,"y",second);add(d,"n","stepper-nema17");const bool a=second.endsWith("a4988");
  wire(d,"s","p","y",a?"VMOT":"VM");wire(d,"s","n","y","GND_M");
  wire(d,"l","n","y","GND");wire(d,"l","p","y",a?"VDD":"VIO");
  wire(d,"y",a?"1A":"A1","n","A1");wire(d,"y",a?"1B":"A2","n","A2");
  wire(d,"y",a?"2A":"B1","n","B1");wire(d,"y",a?"2B":"B2","n","B2");
  v["y:STEP"]=0;v["y:DIR"]=5;v["y:EN"]=0;
  if(a){v["y:RESET"]=5;v["y:SLEEP"]=5;}
  CircuitSolver solver;const auto result=solve(solver,d,v);
  require(std::abs(result.currents.value("s"))<=limit+1e-6,"shared mixed-driver source respects its actual current limit in both component orders");
  require(result.states.value("s/outputVolts")<=12.000001,"mixed-driver CC solution never exceeds the source setting");
 }
 // Four real half-windings and the module's common connector.
 CircuitDocument d;d.physicalContactsEnabled=false;add(d,"s","voltage-source");add(d,"x","stepper-driver-uln2003");add(d,"m","stepper-28byj48");wire(d,"s","p","x","VCC");wire(d,"s","n","x","GND");wire(d,"x","COM","m","COM");for(int n=0;n<4;++n)wire(d,"x",QStringLiteral("OUT%1").arg(n+1),"m",QString(QChar('A'+n)));
 CircuitSolver s;QMap<QString,double>v;CircuitResult r;const int sequence[]{1,3,2,6,4,12,8,9};auto phase=[&](int bits){for(int n=1;n<=7;++n)v[QStringLiteral("x:IN%1").arg(n)]=(bits&(1<<(n-1)))?5:0;r=solve(s,d,v);};
 phase(sequence[0]);for(int n=1;n<=16;++n)phase(sequence[n%8]);require(close(r.states.value("m/stepCount"),8),"28BYJ halfstep electrical sequence gives eight fullstep equivalents");require(close(r.states.value("m"),8*360.0/2048),"nominal 64:1 gearbox determines output angle");
 for(int n=15;n>=0;--n)phase(sequence[n%8]);require(close(r.states.value("m/stepCount"),0),"reverse coil sequence returns geared shaft");
 require(ComponentCatalog::find("stepper-driver-uln2003")->pins.size()==14,"all seven ULN inputs and actual five-pin motor connector exist");
 std::cout<<"PASS arduino_stepper_models_tests "<<checks<<" checks\n";
}
