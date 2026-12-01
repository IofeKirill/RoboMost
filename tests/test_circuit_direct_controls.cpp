// Actual canvas mouse dispatch and live-input lifecycle. The public running
// flag is enabled without starting an MCU clock; no serial device is accessed.
#include "arduino/CircuitWorkspace.h"
#include "arduino/ComponentAppearance.h"
#include "arduino/ComponentCatalog.h"
#include "arduino/ComponentInteraction.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QAction>
#include <QDir>
#include <QFile>
#include <QFocusEvent>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QJsonDocument>
#include <QJsonArray>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPixmap>
#include <QSettings>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTransform>
#include <QUndoStack>
#include <QDebug>
#include <cmath>

using namespace studio::arduino;
namespace {
int checks = 0;
void check(bool condition, const char *message) { ++checks; if (!condition) qFatal("Direct circuit controls: %s", message); }
void settle() { QApplication::processEvents(); QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete); QApplication::processEvents(); }
bool close(double a,double b,double tolerance=1e-6) { return std::abs(a-b)<=tolerance; }
QGraphicsItem *graphic(QGraphicsView *view,const QString &kind,const QString &id={}) {
    for(auto *item:view->scene()->items())if(item->data(0).toString()==kind&&(id.isEmpty()||item->data(1).toString()==id))return item;
    return nullptr;
}
void mouse(QGraphicsView *view,QEvent::Type type,const QPointF &point,Qt::MouseButton button,Qt::MouseButtons buttons,Qt::KeyboardModifiers modifiers=Qt::NoModifier) {
    const auto pixel=view->mapFromScene(point);QMouseEvent event(type,QPointF(pixel),button,buttons,modifiers);QApplication::sendEvent(view->viewport(),&event);settle();
}
void press(QGraphicsView *view,QPointF point) { mouse(view,QEvent::MouseButtonPress,point,Qt::LeftButton,Qt::LeftButton); }
void move(QGraphicsView *view,QPointF point,Qt::KeyboardModifiers modifiers=Qt::NoModifier) { mouse(view,QEvent::MouseMove,point,Qt::NoButton,Qt::LeftButton,modifiers); }
void release(QGraphicsView *view,QPointF point,Qt::KeyboardModifiers modifiers=Qt::NoModifier) { mouse(view,QEvent::MouseButtonRelease,point,Qt::LeftButton,Qt::NoButton,modifiers); }

struct Fixture {
    CircuitWorkspace workspace;
    QGraphicsView *view = nullptr;
    QTabWidget *tabs = nullptr;
    int stops = 0;
    const QString source=QStringLiteral("// Persistent user source\nvoid setup(){pinMode(13,OUTPUT);}\nvoid loop(){digitalWrite(13,HIGH);}\n");
    QPointF originalPosition;
    double originalRotation = 0;
    Fixture() {
        workspace.resize(1400,950);workspace.show();settle();view=workspace.findChild<QGraphicsView*>("circuitView");tabs=workspace.findChild<QTabWidget*>("arduinoSectionTabs");
        check(view&&tabs,"public workspace exposes its assembly view");QObject::connect(&workspace,&CircuitWorkspace::stopSimulationRequested,&workspace,[this]{++stops;});
    }
    void load(const QString &type,double rotation=0,bool breadboard=false,QPointF position={}) {
        CircuitDocument document;document.physicalContactsEnabled=breadboard;document.sources["sketch.ino"]=source;
        if(breadboard){CircuitComponent board;board.id="bb";board.typeId="breadboard-mini";board.parameters=ComponentCatalog::find(board.typeId)->defaults;document.components.append(board);}
        const auto *definition=ComponentCatalog::find(type);check(definition&&definition->implemented,"fixture uses an implemented component model");
        CircuitComponent component;component.id="controlled";component.typeId=type;component.position=position;component.rotation=rotation;component.parameters=definition->defaults;document.components.append(component);
        QString error;check(workspace.setDocument(document,&error),"direct-control project loads through the public document API");tabs->setCurrentIndex(1);settle();
        view->resetTransform();view->scale(2,2);auto *part=graphic(view,"circuitPart","controlled");check(part,"component has an actual scene graphic");view->centerOn(part->sceneBoundingRect().center());settle();
        originalPosition=position;originalRotation=rotation;stops=0;
    }
    QJsonObject parameters() const { return workspace.document().component("controlled")->parameters; }
    ComponentControl control(const QString &id) const {
        const auto document=workspace.document();const auto *component=document.component("controlled");const auto *definition=ComponentCatalog::find(component->typeId);
        for(const auto &control:ComponentInteraction::controls(*definition,component->parameters))if(control.id==id)return control;
        qFatal("Missing direct control %s",qPrintable(id));
    }
    QList<ComponentControl> controls() const {
        const auto document=workspace.document();const auto *component=document.component("controlled");return ComponentInteraction::controls(*ComponentCatalog::find(component->typeId),component->parameters);
    }
    QPointF scene(QPointF local) const { auto *part=graphic(view,"circuitPart","controlled");check(part,"active component graphic remains alive");return part->mapToScene(local); }
    void running() { workspace.setSimulationRunning(true);stops=0; }
    void unchanged() {
        const auto document=workspace.document();const auto *component=document.component("controlled");
        check(stops==0,"direct controls do not stop the active model");check(document.sources.value("sketch.ino")==source,"live component input does not alter the user's source buffer");
        check(component&&QLineF(component->position,originalPosition).length()<1e-9&&close(component->rotation,originalRotation),"direct input does not move or rotate the physical component");
        check(!graphic(view,"wirePreview"),"component controls cannot accidentally begin a wire");
    }
    void click(const ComponentControl &control) { const auto point=scene(control.rect.center());press(view,point);release(view,point);unchanged(); }
};
}

int main(int argc,char **argv)
{
    QApplication application(argc,argv);QTemporaryDir temporary;check(temporary.isValid(),"private settings directory is available");
    application.setOrganizationName("RoboMostDirectControlTests");application.setApplicationName("CircuitDirectControls");QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temporary.path());QStandardPaths::setTestModeEnabled(true);
    studio::Theme::apply(false);Fixture fixture;

    fixture.load("button");fixture.running();{
        const auto control=fixture.control("button/press");const auto point=fixture.scene(control.rect.center());press(fixture.view,point);check(fixture.parameters().value("closed").toBool(),"pressing the pictured push button closes its contacts");fixture.unchanged();
        check(graphic(fixture.view,"circuitPart","controlled")->isSelected()&&graphic(fixture.view,"circuitRotationHandle","controlled"),"a pictured control also selects its component and gives the rotation arrow the correct owner");
        const auto outside=fixture.scene(control.rect.center()+QPointF(65,35));move(fixture.view,outside);check(fixture.parameters().value("closed").toBool(),"moving off a held button retains its pressed state until release");release(fixture.view,outside);check(!fixture.parameters().value("closed").toBool(true),"releasing outside the button still opens its contacts");fixture.unchanged();
    }

    fixture.load("keypad-4x4");fixture.running();{
        const auto controls=fixture.controls();check(controls.size()==16,"the GUI has all sixteen keypad input regions");
        for(const auto &control:controls){const auto point=fixture.scene(control.rect.center());press(fixture.view,point);check(fixture.parameters().value("pressedKey")==control.choice,"each pictured keypad button reaches its own solver matrix parameter");fixture.unchanged();release(fixture.view,point);check(fixture.parameters().value("pressedKey").toString().isEmpty(),"each keypad release clears the held matrix key");fixture.unchanged();}
    }

    fixture.load("ir-remote");fixture.running();{
        const auto controls=fixture.controls();check(controls.size()==21,"the GUI has every pictured remote button");
        for(const auto &control:controls){const auto point=fixture.scene(control.rect.center());press(fixture.view,point);const auto parameters=fixture.parameters();check(parameters.value("transmitting").toBool()&&parameters.value("command")==control.choice,"each remote button starts the selected model command");fixture.unchanged();release(fixture.view,point);check(!fixture.parameters().value("transmitting").toBool(true),"releasing the remote button ends transmission");fixture.unchanged();}
    }

    for(const auto &type:QStringList{"button","keypad-4x4","ir-remote"})for(int lostCapture=0;lostCapture<3;++lostCapture){
        fixture.load(type);fixture.running();const auto control=fixture.controls().first();const auto point=fixture.scene(control.rect.center());
        auto *stop=fixture.workspace.findChild<QAction*>("circuitStop");check(stop&&stop->isEnabled(),"momentary-input fixture starts with the virtual model running");
        press(fixture.view,point);check(ComponentInteraction::fraction(control,fixture.parameters())==1,"momentary control is held before capture-loss events");fixture.unchanged();
        QFocusEvent focusOut(QEvent::FocusOut,Qt::OtherFocusReason);QApplication::sendEvent(fixture.view,&focusOut);settle();
        check(ComponentInteraction::fraction(control,fixture.parameters())==1,"ordinary canvas focus changes do not release a held button or key");fixture.unchanged();
        QEvent cancelled(lostCapture==2?QEvent::WindowDeactivate:QEvent::UngrabMouse);
        QObject *recipient=lostCapture==2?static_cast<QObject*>(fixture.workspace.window()):lostCapture==1?static_cast<QObject*>(fixture.view):static_cast<QObject*>(fixture.view->viewport());
        QApplication::sendEvent(recipient,&cancelled);settle();
        check(ComponentInteraction::fraction(control,fixture.parameters())==0,"losing canvas capture or deactivating the window releases momentary input");
        if(type=="keypad-4x4")check(fixture.parameters().value("pressedKey").toString().isEmpty(),"capture loss opens the actual keypad matrix key");
        else if(type=="ir-remote")check(!fixture.parameters().value("transmitting").toBool(true)&&fixture.parameters().value("command")==control.choice,"capture loss stops IR transmission and keeps the selected command");
        else check(!fixture.parameters().value("closed").toBool(true),"capture loss opens the actual push-button contacts");
        check(stop->isEnabled(),"capture loss releases input while keeping the model's stop action available");fixture.unchanged();
        const auto afterCancel=fixture.parameters();const auto undoIndex=fixture.workspace.undoStack()->index();release(fixture.view,point);
        check(fixture.parameters()==afterCancel&&fixture.workspace.undoStack()->index()==undoIndex,"a late mouse release after capture loss is harmless and creates no duplicate undo entry");fixture.unchanged();
    }

    for(const auto &type:QStringList{"dip-switch-2","dip-switch-4","dip-switch-6"}){
        fixture.load(type);fixture.running();const auto controls=fixture.controls();
        for(const auto &control:controls){fixture.click(control);check(ComponentInteraction::fraction(control,fixture.parameters())==1,"a pictured DIP slider closes that section and remains latched");}
        fixture.click(controls.first());check(ComponentInteraction::fraction(controls.first(),fixture.parameters())==0,"a second DIP click opens its selected section");if(controls.size()>1)check(ComponentInteraction::fraction(controls.last(),fixture.parameters())==1,"other DIP sections retain their settings");
    }

    fixture.load("signal-generator");fixture.running();{
        for(const auto &wave:QStringList{"square","sine","triangle"}){fixture.click(fixture.control("generator/"+wave));check(fixture.parameters().value("waveform").toString()==wave,"pictured waveform buttons change the live generator signal");}
        fixture.click(fixture.control("generator/enabled"));check(!fixture.parameters().value("enabled").toBool(true),"pictured generator switch disables its source");fixture.click(fixture.control("generator/enabled"));check(fixture.parameters().value("enabled").toBool(),"generator switch can enable its source again");
        const auto knob=fixture.control("generator/frequency");const auto center=knob.rect.center();const double radius=knob.rect.width()*.35;const auto from=fixture.scene(center+QPointF(0,-radius));const auto to=fixture.scene(center+QPointF(.5*radius,.8660254038*radius));press(fixture.view,from);move(fixture.view,to);release(fixture.view,to);check(fixture.parameters().value("frequency").toDouble()>999000,"dragging the generator frequency knob reaches the actual maximum parameter");fixture.unchanged();
    }

    fixture.load("voltage-source");fixture.running();{
        fixture.click(fixture.control("supply/enabled"));check(!fixture.parameters().value("enabled").toBool(true),"bench supply pictured power switch disables its source");fixture.click(fixture.control("supply/enabled"));check(fixture.parameters().value("enabled").toBool(),"bench supply pictured power switch enables its source again");
        for(const auto &key:QStringList{"voltage","currentLimit"}){const auto knob=fixture.control("supply/"+key);const double radius=knob.rect.width()*.35;const auto from=fixture.scene(knob.rect.center()+QPointF(0,-radius)),to=fixture.scene(knob.rect.center()+QPointF(.5*radius,.8660254038*radius));press(fixture.view,from);move(fixture.view,to);release(fixture.view,to);check(close(fixture.parameters().value(key).toDouble(),knob.maximum,.02),"each bench supply pictured knob changes its actual bounded source parameter");fixture.unchanged();}
    }

    fixture.load("multimeter");fixture.running();{
        for(const auto &mode:QStringList{"voltage","current","resistance"}){fixture.click(fixture.control("meter/"+mode));check(fixture.parameters().value("mode").toString()==mode,"each pictured multimeter V A or ohm button selects its actual measurement mode");}
    }

    fixture.load("potentiometer",90);fixture.running();{
        const auto control=fixture.control("potentiometer/position");const auto center=control.rect.center();const double radius=control.rect.width()*.4;const auto from=fixture.scene(center+QPointF(0,-radius)),to=fixture.scene(center+QPointF(.5*radius,.8660254038*radius));press(fixture.view,from);move(fixture.view,to);release(fixture.view,to);check(fixture.parameters().value("position").toDouble()>.999,"a rotated potentiometer knob still changes its actual wiper position");fixture.unchanged();
        const auto lead=fixture.workspace.document().pinPosition({"controlled","a"});press(fixture.view,lead);release(fixture.view,lead);check(graphic(fixture.view,"wirePreview"),"direct knob controls leave the component's own electrical pins available for wiring");QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(fixture.view,&escape);settle();fixture.unchanged();
    }

    for(const auto &type:QStringList{"temperature-tmp36","photoresistor","flex-sensor","gas-sensor","soil-moisture","ultrasonic-three-pin"}){
        fixture.load(type);fixture.running();const auto control=fixture.controls().first();check(control.overlay,"sensor fixture exposes an on-canvas environmental control");
        // Aim inside the endpoint cap: integer viewport pixels can round a
        // fractional scene coordinate just short of the exact track endpoint.
        const auto left=fixture.scene({control.rect.left()+4,control.rect.bottom()-7}),right=fixture.scene({control.rect.right()-4,control.rect.bottom()-7});press(fixture.view,left);move(fixture.view,right);release(fixture.view,right);const auto parameters=fixture.parameters();
        check(parameters.value(control.parameter).toDouble()>control.maximum-.01,"dragging an environmental slider updates the live human parameter");
        if(type=="photoresistor")check(close(parameters.value("resistance").toDouble(),100,.01),"light slider also updates the physical resistor equivalent");
        else if(type=="flex-sensor")check(close(parameters.value("resistance").toDouble(),100000,.1),"bend slider also updates the physical resistor equivalent");
        else if(type=="gas-sensor")check(close(parameters.value("gasResistance").toDouble(),100,.01),"gas slider also updates the physical sensor resistance");
        fixture.unchanged();
    }

    fixture.load("pir");fixture.running();{const auto control=fixture.controls().first();fixture.click(control);check(fixture.parameters().value("motion").toBool(),"motion stimulus stays enabled after a click");fixture.click(control);check(!fixture.parameters().value("motion").toBool(true),"a second click clears the motion stimulus");}

    fixture.load("resistor",0,true);{
        // On this supplied mini board, A3 is directly under the resistor body,
        // while the component's own leads are at A1/A6. The covered breadboard
        // hole must not steal the press and begin a wire.
        const auto before=fixture.workspace.document();const auto point=before.pinPosition({"bb","A3"});press(fixture.view,point);check(!graphic(fixture.view,"wirePreview"),"a covered breadboard pin does not steal the component body press");check(graphic(fixture.view,"circuitPart","controlled")->isSelected(),"body press selects the overlying resistor");
        const auto moved=point+QPointF(20,20);move(fixture.view,moved);release(fixture.view,moved);check(QLineF(fixture.workspace.document().component("controlled")->position,QPointF(20,20)).length()<.01,"body drag above breadboard holes moves the component");fixture.workspace.undoStack()->undo();settle();check(fixture.workspace.document().component("controlled")->position==QPointF(),"one undo restores the body move");
    }

    fixture.load("dc-motor",0,true,{0,-50});{
        // The enlarged motor housing covers this genuine breadboard socket.
        // Its image body must win the press, while its own leads stay usable.
        const auto before=fixture.workspace.document();const auto point=before.pinPosition({"bb","A7"});const auto *part=graphic(fixture.view,"circuitPart","controlled");check(part->contains(part->mapFromScene(point)),"motor fixture places an opaque housing region over an actual breadboard hole");
        press(fixture.view,point);check(!graphic(fixture.view,"wirePreview")&&graphic(fixture.view,"circuitPart","controlled")->isSelected(),"motor housing above a board hole selects the motor instead of starting a board wire");
        const auto destination=point+QPointF(20,20);move(fixture.view,destination);release(fixture.view,destination);check(QLineF(fixture.workspace.document().component("controlled")->position,QPointF(20,-30)).length()<.01,"enlarged motor housing remains draggable above covered board sockets");check(fixture.workspace.document().component("bb")->position==QPointF(),"dragging the overlying motor leaves its breadboard in place");
        fixture.originalPosition=fixture.workspace.document().component("controlled")->position;fixture.running();const auto lead=fixture.workspace.document().pinPosition({"controlled","p"});press(fixture.view,lead);release(fixture.view,lead);check(graphic(fixture.view,"wirePreview"),"the motor's own electrical lead still begins a wire");check(fixture.stops==0,"starting a wire at a motor lead does not stop the running model");QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);QApplication::sendEvent(fixture.view,&escape);settle();fixture.unchanged();
    }

    for(const auto mode:{Qt::ControlModifier,Qt::ShiftModifier}){
        fixture.load("resistor");auto *part=graphic(fixture.view,"circuitPart","controlled");part->setSelected(true);settle();auto *handle=graphic(fixture.view,"circuitRotationHandle","controlled");check(handle,"selection exposes a rotation arrow handle");
        const auto localCenter=ComponentAppearance::shape("resistor").boundingRect().center();const auto center=part->mapToScene(localCenter);const auto start=handle->scenePos();QTransform turn;turn.rotate(mode==Qt::ControlModifier?40:77);const auto end=center+turn.map(start-center);
        auto *popup=fixture.workspace.findChild<QWidget*>("componentPopover");check(!popup->isVisible()||!popup->geometry().contains(fixture.view->mapFromScene(start)),"the rotation handle is not covered by the parameter popup");
        press(fixture.view,start);move(fixture.view,end,mode);release(fixture.view,end,mode);const auto expected=mode==Qt::ControlModifier?45:90;const auto rotated=fixture.workspace.document();check(close(rotated.component("controlled")->rotation,expected),"rotation handle applies Ctrl45 or Shift90 degree snapping");
        part=graphic(fixture.view,"circuitPart","controlled");check(QLineF(part->mapToScene(localCenter),center).length()<.01,"rotation preserves the actual body center instead of globally snapping it away");check(rotated.sources.value("sketch.ino")==fixture.source,"rotation preserves the source buffer");
        fixture.workspace.undoStack()->undo();settle();check(close(fixture.workspace.document().component("controlled")->rotation,0)&&fixture.workspace.document().component("controlled")->position==QPointF(),"one undo restores the exact pre-rotation pose");fixture.workspace.undoStack()->redo();settle();check(close(fixture.workspace.document().component("controlled")->rotation,expected),"redo restores the snapped rotation");
    }

    const auto screenshotDirectory=qEnvironmentVariable("STUDIO_TEST_SCREENSHOTS");
    if(!screenshotDirectory.isEmpty()){
        check(QDir().mkpath(screenshotDirectory),"optional direct-control screenshot directory exists");QJsonArray captures;
        for(const auto size:{QSize(1400,950),QSize(1120,820)})for(bool light:{false,true}){
            studio::Theme::apply(light);fixture.workspace.setLightTheme(light);fixture.workspace.resize(size);fixture.load("photoresistor");fixture.workspace.setSimulationRunning(false);
            auto *part=graphic(fixture.view,"circuitPart","controlled");part->setSelected(true);fixture.view->centerOn(part->sceneBoundingRect().center());settle();
            auto *runControls=fixture.workspace.findChild<QWidget*>("arduinoRunControls");check(runControls,"each screenshot includes the run control panel");
            check(runControls->parentWidget()==fixture.view->viewport(),"each assembly screenshot parents the run controls to its canvas viewport");
            qInfo()<<"Run control bounds before capture"<<"requested"<<size<<"actual"<<fixture.workspace.size()<<"light"<<light
                   <<"dock"<<runControls->geometry()<<"sizeHint"<<runControls->sizeHint()<<"minimumSizeHint"<<runControls->minimumSizeHint()
                   <<"host"<<fixture.view->viewport()->rect()<<"hostGeometry"<<fixture.view->viewport()->geometry();
            check(fixture.view->viewport()->rect().contains(runControls->geometry()),"run controls fit entirely inside the viewport before every screenshot including the first theme polish");
            const auto filename=QStringLiteral("arduino-direct-%1-%2.png").arg(size.width()).arg(light?"light":"dark");check(fixture.workspace.grab().save(QDir(screenshotDirectory).filePath(filename)),"selected sensor canvas screenshot saves for visual review");
            captures.append(QJsonObject{{"file",filename},{"requestedWidth",size.width()},{"requestedHeight",size.height()},{"actualWidth",fixture.workspace.width()},{"actualHeight",fixture.workspace.height()},{"light",light}});
        }
        QFile proof(QDir(screenshotDirectory).filePath("arduino-direct-capture-sizes.json"));check(proof.open(QIODevice::WriteOnly),"optional screenshot actual-size proof opens");proof.write(QJsonDocument(captures).toJson());
    }
    qInfo()<<checks<<"direct circuit-control checks passed";return 0;
}
