#include "arduino/CircuitConnectivity.h"
#include "arduino/CircuitSolver.h"
#include "arduino/ComponentAppearance.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <QImage>
#include <QPainter>
#include <QTransform>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace studio::arduino;
namespace {
int checks=0;
void require(bool value,const char *message) {
    ++checks;
    if(!value){std::cerr<<"FAIL: "<<message<<'\n';std::exit(1);}
}
bool close(double a,double b,double tolerance=1e-6){return std::abs(a-b)<tolerance;}
bool close(const QPointF &a,const QPointF &b){return close(a.x(),b.x())&&close(a.y(),b.y());}
void add(CircuitDocument &document,const QString &id,const QString &type,const QPointF &position={}) {
    CircuitComponent component;component.id=id;component.typeId=type;component.position=position;
    document.components.append(component);
}
void wire(CircuitDocument &document,const QString &a,const QString &ap,const QString &b,const QString &bp) {
    CircuitWire w;w.id=QString::number(document.wires.size());w.from={a,ap};w.to={b,bp};document.wires.append(w);
}
QPointF localPin(const QString &type,const QString &id) {
    const auto *definition=ComponentCatalog::find(type);
    require(definition!=nullptr,"connector type exists");
    for(const auto &pin:definition->pins)if(pin.id==id)return pin.position;
    require(false,"connector's physical terminal exists");return {};
}
void align(CircuitDocument &document,const QString &motor="motor",const QString &driver="driver") {
    auto *plug=document.component(motor);const auto *socket=document.component(driver);
    QTransform rotation;rotation.rotate(plug->rotation);
    plug->position=document.pinPosition({driver,"OUT1"})-rotation.map(localPin(plug->typeId,"A"));
    require(close(plug->rotation,socket->rotation),"fixture uses keyed connector orientation");
}
CircuitDocument pair(double rotation=0) {
    CircuitDocument document;document.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";
    add(document,"driver","stepper-driver-uln2003",{160,120});
    add(document,"motor","stepper-28byj48");
    document.component("driver")->rotation=rotation;document.component("motor")->rotation=rotation;
    align(document);return document;
}
void checkMapping(const CircuitDocument &document,const QString &motor="motor",const QString &driver="driver") {
    const auto contacts=CircuitConnectivity::connectorContacts(document);
    const QStringList plug{"A","B","C","D","COM"},socket{"OUT1","OUT2","OUT3","OUT4","COM"};
    int found=0;
    for(const auto &link:contacts)if(link.first.componentId==motor&&link.second.componentId==driver) {
        const int pin=plug.indexOf(link.first.pinId);
        require(pin>=0&&link.second.pinId==socket[pin],"each coil/common pin mates with its matching keyed contact");
        require(close(document.pinPosition(link.first),document.pinPosition(link.second)),"mated terminal centres coincide in the shared scene geometry");
        ++found;
    }
    require(found==5,"all five motor contacts form one complete physical connector");
}
CircuitResult phase(CircuitSolver &solver,const CircuitDocument &document,int bits) {
    QMap<QString,double> outputs;
    for(int i=1;i<=7;++i)outputs[QStringLiteral("driver:IN%1").arg(i)]=(bits&(1<<(i-1)))?5.:0.;
    auto result=solver.solve(document,outputs,.0001);
    if(!result.success)std::cerr<<qPrintable(result.error)<<'\n';
    require(result.success,"physically plugged motor network solves");return result;
}
}

int main(int argc,char **argv) {
    QCoreApplication application(argc,argv);
    require(CircuitConnectivity::isConnectorPair("stepper-28byj48","stepper-driver-uln2003"),"motor plug recognizes its ULN2003 socket");
    require(CircuitConnectivity::isConnectorPair("stepper-driver-uln2003","stepper-28byj48"),"dragging either connector member is supported");
    require(!CircuitConnectivity::isConnectorPair("dc-motor","stepper-driver-uln2003"),"body overlap cannot mate an unrelated motor");

    auto document=pair();
    require(document.wires.isEmpty(),"mating does not create stored artificial wires");
    require(CircuitConnectivity::physicalContacts(document).size()==5,"connector contacts work without a breadboard");
    checkMapping(document);
    const auto original=document.component("motor")->position;
    const QPointF near=original+QPointF(4,-3);
    document.component("motor")->position=original+QPointF(180,0);
    require(close(CircuitConnectivity::snapPlacement(document,"motor",near),original),"nearby motor placement snaps all five contacts together");
    require(close(CircuitConnectivity::snapPlacement(document,"motor",original+QPointF(30,20)),original+QPointF(30,20)),"distant placement does not pull a motor into its socket");
    document.component("motor")->position=original;
    const auto driverPosition=document.component("driver")->position;
    document.component("driver")->position+=QPointF(200,0);
    require(close(CircuitConnectivity::snapPlacement(document,"driver",driverPosition+QPointF(-2,3)),driverPosition),"moving the driver can mate with the stationary motor plug");

    for(const double angle:{0.,90.,180.,270.,37.5}) {
        document=pair(angle);checkMapping(document);
        const auto target=document.component("motor")->position;
        document.component("motor")->position=target+QPointF(150,0);
        require(close(CircuitConnectivity::snapPlacement(document,"motor",target+QPointF(2,3)),target),"connector snapping uses full rotated scene geometry");
        document.component("motor")->rotation+=180;
        QTransform reversed;reversed.rotate(document.component("motor")->rotation);
        const auto reversedPosition=document.pinPosition({"driver","OUT1"})-reversed.map(localPin("stepper-28byj48","A"));
        document.component("motor")->position=reversedPosition;
        require(CircuitConnectivity::connectorContacts(document).isEmpty(),"a reversed keyed plug never connects only its touching terminals");
        require(close(CircuitConnectivity::snapPlacement(document,"motor",reversedPosition),reversedPosition),"snapping does not silently reverse the motor connector");
    }
    document=pair();document.component("motor")->position+=QPointF(0,20);
    require(CircuitConnectivity::physicalContacts(document).isEmpty(),"partial three-pin overlap does not connect any contact");
    document=pair();document.component("motor")->position+=QPointF(2,0);
    require(CircuitConnectivity::physicalContacts(document).isEmpty(),"separated plug and socket have no implicit electrical connection");
    document=pair();document.component("motor")->position+=QPointF(.6,0);
    require(CircuitConnectivity::physicalContacts(document).size()==5,"the ordinary contact tolerance applies to the complete connector");
    require(CircuitConnectivity::connectorContacts(document,0).isEmpty(),"invalid physical tolerance does not create contacts");

    // A header and a plug each accept one partner, independently of the stored
    // component order. Additional overlapped drawings cannot short motors.
    document=pair();auto second=*document.component("motor");second.id="second-motor";document.components.append(second);
    require(CircuitConnectivity::connectorContacts(document).size()==5,"one physical socket cannot connect two overlapping motor plugs");
    const auto contacts=CircuitConnectivity::connectorContacts(document);
    std::reverse(document.components.begin(),document.components.end());
    require(CircuitConnectivity::connectorContacts(document)==contacts,"mate selection is deterministic when component order changes");
    const auto blocked=second.position+QPointF(3,2);
    require(close(CircuitConnectivity::snapPlacement(document,"second-motor",blocked),blocked),"an occupied header does not attract a second motor");
    document=pair();auto driver=*document.component("driver");driver.id="second-driver";document.components.append(driver);
    require(CircuitConnectivity::connectorContacts(document).size()==5,"one motor plug cannot connect two overlapping driver headers");
    require(close(CircuitConnectivity::snapPlacement(document,"second-driver",driver.position+QPointF(2,3)),driver.position+QPointF(2,3)),"a plug already seated in another driver cannot be stolen by nearby snapping");

    document=pair();add(document,"breadboard","breadboard-mini",{1000,1000});add(document,"resistor","resistor");
    document.component("resistor")->position=document.pinPosition({"breadboard","A1"})-localPin("resistor","a");
    require(CircuitConnectivity::physicalContacts(document).size()==7,"five connector contacts coexist with the existing breadboard insertion contacts");
    const auto resistorPosition=document.component("resistor")->position;
    require(close(CircuitConnectivity::snapPlacement(document,"resistor",resistorPosition+QPointF(.5,.4)),resistorPosition),"normal breadboard placement still snaps its physical leads");
    CircuitDocument restored;QString error;
    require(CircuitDocument::fromJson(document.toJson(),&restored,&error),"a physically plugged assembly serializes as a normal circuit");
    require(restored.toJson()==document.toJson()&&restored.wires.isEmpty(),"roundtrip preserves geometry and has no synthetic connector wires");
    require(CircuitConnectivity::physicalContacts(restored).size()==7,"physical connector topology is derived again after loading");
    document.physicalContactsEnabled=false;
    require(CircuitConnectivity::physicalContacts(document).isEmpty(),"legacy explicit-wire mode disables all implicit mating");
    const auto disabled=original+QPointF(2,2);
    require(close(CircuitConnectivity::snapPlacement(document,"motor",disabled),disabled),"legacy mode never changes position to insert a connector");

    // The same derived contacts feed the actual electrical solver: only the
    // driver's two supply wires are stored; the five motor leads are plugged.
    document=pair();add(document,"supply","voltage-source",{-500,-400});
    wire(document,"supply","p","driver","VCC");wire(document,"supply","n","driver","GND");
    CircuitSolver solver;const int sequence[]{1,3,2,6,4,12,8,9};
    auto result=phase(solver,document,sequence[0]);
    for(int i=1;i<=16;++i)result=phase(solver,document,sequence[i%8]);
    require(close(result.states.value("motor/stepCount"),8),"real coil currents rotate a plugged motor without five explicit wires");
    require(document.wires.size()==2,"electrical simulation never rewrites a plug into stored wires");
    const auto steps=result.states.value("motor/stepCount");
    document.component("motor")->position+=QPointF(80,0);
    require(CircuitConnectivity::connectorContacts(document).isEmpty(),"dragging the motor away disconnects its plug");
    for(int i=17;i<=32;++i)result=phase(solver,document,sequence[i%8]);
    require(close(result.states.value("motor/stepCount"),steps),"an unplugged motor stops despite continued real GPIO phase changes");
    document=pair();add(document,"supply","voltage-source",{-500,-400});
    wire(document,"supply","p","driver","VCC");wire(document,"supply","n","driver","GND");
    document.physicalContactsEnabled=false;solver.reset();result=phase(solver,document,sequence[0]);
    for(int i=1;i<=16;++i)result=phase(solver,document,sequence[i%8]);
    require(close(result.states.value("motor/stepCount"),0),"overlapping pictures in legacy mode cannot power a motor");
    const QStringList plug{"A","B","C","D","COM"},socket{"OUT1","OUT2","OUT3","OUT4","COM"};
    for(int i=0;i<5;++i)wire(document,"motor",plug[i],"driver",socket[i]);
    solver.reset();result=phase(solver,document,sequence[0]);
    for(int i=1;i<=16;++i)result=phase(solver,document,sequence[i%8]);
    require(close(result.states.value("motor/stepCount"),8),"explicit motor wires remain fully supported when physical insertion is disabled");

    const auto preview=qEnvironmentVariable("ROBOMOST_CONNECTOR_PREVIEW");
    if(!preview.isEmpty()) {
        const auto plugged=pair();const auto motor=*plugged.component("motor"),driver=*plugged.component("driver");
        auto bounds=ComponentAppearance::bounds(driver.typeId).translated(driver.position);
        bounds=bounds.united(ComponentAppearance::bounds(motor.typeId).translated(motor.position)).adjusted(-15,-15,15,15);
        QImage image(qCeil(bounds.width()*3),qCeil(bounds.height()*3),QImage::Format_ARGB32_Premultiplied);image.fill(QColor("#101921"));
        {QPainter painter(&image);painter.setRenderHint(QPainter::SmoothPixmapTransform);painter.scale(3,3);painter.translate(-bounds.topLeft());
         painter.drawImage(ComponentAppearance::bounds(driver.typeId).translated(driver.position),ComponentAppearance::image(driver.typeId));
         painter.drawImage(ComponentAppearance::bounds(motor.typeId).translated(motor.position),ComponentAppearance::image(motor.typeId));}
        require(image.save(preview),"joined connector preview is written");
    }
    std::cout<<"PASS connector_coupling_tests "<<checks<<" checks\n";
}
