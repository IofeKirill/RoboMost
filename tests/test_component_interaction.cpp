#include "arduino/ComponentInteraction.h"
#include "arduino/ComponentAppearance.h"

#include <QDebug>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSet>
#include <cmath>

using namespace studio::arduino;
namespace {
int checks = 0;
void check(bool value, const char *message) { ++checks; if (!value) qFatal("Component controls: %s", message); }
bool close(double a, double b, double relative=1e-8) { return std::abs(a-b) <= relative * std::max(1.0,std::max(std::abs(a),std::abs(b))); }
ComponentDefinition definition(const QString &id, const QJsonObject &defaults = {}) { ComponentDefinition result; result.id=id; result.defaults=defaults; return result; }
QPointF artworkPoint(const QString &id, double x, double y) { const auto rect=ComponentAppearance::bounds(id); return {rect.left()+x*rect.width(),rect.top()+y*rect.height()}; }
ComponentControl target(const QList<ComponentControl> &controls, const QPointF &point) { const auto n=ComponentInteraction::hitControl(controls,point); check(n>=0,"pictured input target is actually clickable"); return controls[n]; }
ComponentControl named(const QList<ComponentControl> &controls, const QString &id) { for(const auto &control:controls)if(control.id==id)return control; qFatal("Missing control %s",qPrintable(id)); }
QJsonObject applied(QJsonObject parameters,const QJsonObject &delta) { for(auto it=delta.begin();it!=delta.end();++it)parameters.insert(it.key(),it.value()); return parameters; }
QPointF sliderPoint(const ComponentControl &control,double fraction) { return {control.rect.left()+5+fraction*(control.rect.width()-10),control.rect.bottom()-7}; }
}

int main(int argc,char **argv)
{
    QGuiApplication application(argc,argv);
    {
        const auto controls=ComponentInteraction::controls(definition("keypad-4x4",{{"pressedKey",""}}));check(controls.size()==16,"all sixteen pictured keypad keys are controls");
        const QString expected="123A456B789C*0#D";QSet<QString> ids;
        // Centers measured from the supplied 164×226 picture, independently
        // of the generated control rectangles.
        const double x[]{32.0/164,65.0/164,98.0/164,131.0/164},y[]{39.0/226,72.0/226,105.0/226,138.0/226};
        for(int row=0;row<4;++row)for(int column=0;column<4;++column){
            const auto point=artworkPoint("keypad-4x4",x[column],y[row]);const auto control=target(controls,point);ids.insert(control.id);
            const auto down=ComponentInteraction::press(control,{},point);check(down.value("pressedKey").toString()==QString(expected[row*4+column]),"each painted keypad legend closes its own matrix key");
            const auto up=ComponentInteraction::release(control,down);check(up.value("pressedKey").toString().isEmpty()&&up.size()==1,"releasing a keypad key opens the matrix without changing other parameters");
        }
        check(ids.size()==16,"keypad buttons do not accidentally share hit regions");
        check(ComponentInteraction::hitControl(controls,artworkPoint("keypad-4x4",.5,.9))<0,"keypad tail and plug remain draggable rather than acting as keys");
    }
    {
        const auto controls=ComponentInteraction::controls(definition("ir-remote",{{"address",7},{"command",69},{"transmitting",false}}));check(controls.size()==21,"all twenty-one pictured remote buttons are interactive");
        const int expected[]{69,70,71,68,64,67,7,21,9,22,25,13,12,24,94,8,28,90,66,82,74};const double xs[]{.207,.503,.793},ys[]{.112,.237,.366,.497,.626,.751,.883};QSet<int> commands;
        for(int n=0;n<21;++n){const auto point=artworkPoint("ir-remote",xs[n%3],ys[n/3]);const auto control=target(controls,point);const auto down=ComponentInteraction::press(control,{},point);
            check(down.value("command").toInt()==expected[n]&&down.value("transmitting").toBool(),"remote painted button sends the corresponding model NEC command");commands.insert(down.value("command").toInt());
            const auto held=applied({{"address",7}},down);check(ComponentInteraction::fraction(control,held)==1,"currently held remote button has a visible pressed state");
            const auto up=ComponentInteraction::release(control,held);check(!up.value("transmitting").toBool(true)&&!up.contains("command")&&!up.contains("address"),"remote release ends transmission and retains its address and selected command");
        }
        check(commands.size()==21,"remote command buttons are distinct");
    }
    {
        for(const auto id:QStringList{"dip-switch-2","dip-switch-4","dip-switch-6"}){
            const auto controls=ComponentInteraction::controls(definition(id,{{"switches",""}}));const int count=id=="dip-switch-2"?1:id=="dip-switch-4"?4:6;check(controls.size()==count,"DIP section count follows pictured sliders rather than terminal count");
            QJsonObject state{{"switches",""}};for(int n=0;n<count;++n){const double x=count==1?.5:count==4?.167+n*.22:.137+n*.146;const auto point=artworkPoint(id,x,count==1?.53:count==4?.54:.47);const auto control=target(controls,point);state=applied(state,ComponentInteraction::press(control,state,point));check(ComponentInteraction::fraction(control,state)==1,"each pictured DIP section closes independently");check(ComponentInteraction::release(control,state).isEmpty(),"DIP release preserves its latched switch position");}
            const auto first=controls.first();state=applied(state,ComponentInteraction::press(first,state,first.rect.center()));check(ComponentInteraction::fraction(first,state)==0,"second click opens only the selected DIP section");
            if(count>1)check(ComponentInteraction::fraction(controls.last(),state)==1,"toggling one DIP does not reset neighbouring sections");
        }
    }
    {
        const auto d=definition("signal-generator",{{"frequency",1000},{"amplitude",2.5},{"offset",0},{"waveform","sine"},{"enabled",true}});const auto controls=ComponentInteraction::controls(d);check(controls.size()==7,"generator has three waveform buttons, three knobs and its power button");
        const QStringList waves{"square","sine","triangle"};for(int n=0;n<3;++n){const auto point=artworkPoint(d.id,.65+n*.129,.165);const auto control=target(controls,point);const auto change=ComponentInteraction::press(control,d.defaults,point);check(change.value("waveform").toString()==waves[n],"generator pictured waveform button changes the actual waveform parameter");check(ComponentInteraction::release(control,change).isEmpty(),"waveform selection remains after button release");}
        const auto powerPoint=artworkPoint(d.id,.066,.925);const auto power=target(controls,powerPoint);auto state=applied(d.defaults,ComponentInteraction::press(power,d.defaults,powerPoint));check(!state.value("enabled").toBool(true),"generator pictured power button really changes enabled state");state=applied(state,ComponentInteraction::press(power,state,powerPoint));check(state.value("enabled").toBool(),"generator power can be switched on again");
        const QStringList knobs{"frequency","amplitude","offset"};const double knobY[]{42.0/254,111.0/254,180.0/254};for(int n=0;n<3;++n){const auto control=target(controls,artworkPoint(d.id,184.0/396,knobY[n]));check(control.kind==ComponentControlKind::Knob&&control.parameter==knobs[n],"each generator knob is hit at its independently measured picture center");}
        const auto frequency=named(controls,"generator/frequency");const auto center=frequency.rect.center();const double r=frequency.rect.width()*.35;
        check(close(ComponentInteraction::move(frequency,d.defaults,center+QPointF(-r,r)).value("frequency").toDouble(),1),"frequency knob reaches its printed one-hertz minimum");
        check(close(ComponentInteraction::move(frequency,d.defaults,center+QPointF(r,r)).value("frequency").toDouble(),1e6),"frequency knob reaches its printed one-megahertz maximum");
        check(close(ComponentInteraction::move(frequency,d.defaults,center+QPointF(0,-r)).value("frequency").toDouble(),1000),"frequency knob uses a usable logarithmic midpoint");
        const auto amplitude=named(controls,"generator/amplitude"),offset=named(controls,"generator/offset");
        check(close(ComponentInteraction::move(amplitude,d.defaults,amplitude.rect.center()+QPointF(-r,r)).value("amplitude").toDouble(),0)&&close(ComponentInteraction::move(amplitude,d.defaults,amplitude.rect.center()+QPointF(r,r)).value("amplitude").toDouble(),10),"generator amplitude knob covers zero through ten volts");
        check(close(ComponentInteraction::move(offset,d.defaults,offset.rect.center()+QPointF(-r,r)).value("offset").toDouble(),-5)&&close(ComponentInteraction::move(offset,d.defaults,offset.rect.center()+QPointF(r,r)).value("offset").toDouble(),5),"generator offset knob covers both printed negative and positive limits");
    }
    {
        const auto d=definition("voltage-source",{{"voltage",5}});const auto controls=ComponentInteraction::controls(d);check(controls.size()==3,"bench supply has both pictured knobs and its full power switch");
        const double y[]{43.0/184,112.0/184};const QStringList keys{"voltage","currentLimit"};
        for(int n=0;n<2;++n){const auto control=target(controls,artworkPoint(d.id,180.0/227,y[n]));check(control.kind==ComponentControlKind::Knob&&control.parameter==keys[n]&&!control.overlay,"each supply knob uses its actual picture center and a distinct model parameter");}
        const auto voltage=named(controls,"supply/voltage"),limit=named(controls,"supply/currentLimit");const double radius=voltage.rect.width()*.35;
        check(close(ComponentInteraction::move(voltage,{},voltage.rect.center()+QPointF(-radius,radius)).value("voltage").toDouble(),0)&&close(ComponentInteraction::move(voltage,{},voltage.rect.center()+QPointF(radius,radius)).value("voltage").toDouble(),30),"supply voltage knob reaches the printed zero and thirty volt limits");
        check(close(ComponentInteraction::move(limit,{},limit.rect.center()+QPointF(-radius,radius)).value("currentLimit").toDouble(),.001)&&close(ComponentInteraction::move(limit,{},limit.rect.center()+QPointF(radius,radius)).value("currentLimit").toDouble(),5),"current knob sets a positive current limit through the printed five ampere maximum");
        check(ComponentInteraction::valueText(limit,{})==QString::fromUtf8("2 А"),"legacy supply current limit defaults to two amperes without decimal tails");
        const auto powerPoint=artworkPoint(d.id,25.0/227,166.0/184);const auto power=target(controls,powerPoint);auto parameters=applied(d.defaults,ComponentInteraction::press(power,d.defaults,powerPoint));
        check(!parameters.value("enabled").toBool(true)&&parameters.value("voltage").toDouble()==5&&!parameters.contains("currentLimit"),"power switch disables an old supply without changing its voltage or inventing a stored current setting");
        parameters=applied(parameters,ComponentInteraction::press(power,parameters,powerPoint));check(parameters.value("enabled").toBool()&&ComponentInteraction::release(power,parameters).isEmpty(),"supply power stays latched when released and can be enabled again");
        check(ComponentInteraction::hitControl(controls,artworkPoint(d.id,59.0/227,166.0/184))>=0,"entire pictured supply power pill remains clickable");
        check(ComponentInteraction::hitControl(controls,artworkPoint(d.id,103.0/227,166.0/184))<0,"binding posts remain electrical targets rather than power controls");
    }
    {
        const auto d=definition("multimeter",{{"mode","voltage"}});const auto controls=ComponentInteraction::controls(d);check(controls.size()==3,"all three pictured meter mode buttons are controls");
        const QStringList modes{"voltage","current","resistance"};const double y[]{13.0/54,25.0/54,36.0/54};QSet<QString> ids;
        for(int n=0;n<3;++n){const auto point=artworkPoint(d.id,120.0/131,y[n]);const auto control=target(controls,point);ids.insert(control.id);const auto change=ComponentInteraction::press(control,d.defaults,point);
            check(control.kind==ComponentControlKind::Choice&&change.value("mode").toString()==modes[n]&&change.size()==1,"pictured V A and ohm buttons select their own actual measurement mode");check(ComponentInteraction::fraction(control,change)==1&&ComponentInteraction::release(control,change).isEmpty(),"meter mode stays visibly selected after release");}
        check(ids.size()==3,"meter buttons have distinct hit targets");check(ComponentInteraction::hitControl(controls,artworkPoint(d.id,.5,.45))<0,"meter display remains a movable body area");
    }
    {
        const auto controls=ComponentInteraction::controls(definition("potentiometer",{{"position",.5}}));check(controls.size()==1&&controls.first().kind==ComponentControlKind::Knob&&!controls.first().overlay,"potentiometer uses its pictured knob instead of a duplicate slider");const auto knob=controls.first();
        check(ComponentInteraction::hitControl(controls,{21,-20})<0,"potentiometer outer body remains available for dragging");
        check(ComponentInteraction::press(knob,{{"position",.75}},{10,-20}).isEmpty(),"grabbing the knob center does not jump the value");
        check(close(ComponentInteraction::move(knob,{},QPointF(4,-14)).value("position").toDouble(),0)&&close(ComponentInteraction::move(knob,{},QPointF(16,-14)).value("position").toDouble(),1),"potentiometer knob reaches both physical end positions");
        check(ComponentInteraction::valueText(knob,{{"position",.5}})==QString::fromUtf8("50 %"),"position readout has useful units without decimal tails");
    }
    {
        auto d=definition("temperature-tmp36",{{"temperature",25}});d.pins={{"VCC","VCC",{0,40}},{"OUT","OUT",{10,40}},{"GND","GND",{20,40}}};const auto controls=ComponentInteraction::controls(d);const auto control=controls.first();
        check(control.overlay&&control.rect.bottom()<ComponentAppearance::bounds(d.id).top(),"environmental slider and its readout are above the component");
        check(ComponentInteraction::hitControl(controls,control.rect.topLeft()+QPointF(20,4))<0&&ComponentInteraction::hitControl(controls,sliderPoint(control,.5))==0,"only the actual slider bar captures input, not its text label");
        check(ComponentInteraction::move(control,{},sliderPoint(control,0)).value("temperature").toDouble()==-40&&ComponentInteraction::move(control,{},sliderPoint(control,1)).value("temperature").toDouble()==125,"temperature slider reaches both model limits");
        const auto change=ComponentInteraction::move(control,{},sliderPoint(control,65.0/165));check(change.value("temperature").toDouble()==25,"temperature slider position maps to the human Celsius value");
        check(ComponentInteraction::valueText(control,d.defaults)==QString::fromUtf8("25 °C"),"temperature readout trims decimal zeros");
    }
    {
        const auto photo=ComponentInteraction::controls(definition("photoresistor",{{"resistance",10000}})).first();
        check(close(ComponentInteraction::fraction(photo,{{"resistance",10000}}),.5)&&ComponentInteraction::valueText(photo,{{"resistance",10000}})=="50 %","legacy photoresistor resistance restores a human light level");
        const auto dark=ComponentInteraction::move(photo,{},sliderPoint(photo,0)),bright=ComponentInteraction::move(photo,{},sliderPoint(photo,1));
        check(dark.value("lightLevel").toInt()==0&&close(dark.value("resistance").toDouble(),1e6)&&bright.value("lightLevel").toInt()==100&&close(bright.value("resistance").toDouble(),100),"light control changes both environment state and the resistor actually used by the solver");
        const auto bend=ComponentInteraction::controls(definition("flex-sensor",{{"resistance",10000}})).first();const auto bent=ComponentInteraction::move(bend,{},sliderPoint(bend,1));
        check(close(ComponentInteraction::fraction(bend,{{"resistance",10000}}),0)&&bent.value("bendAngle").toInt()==180&&close(bent.value("resistance").toDouble(),100000),"flex control shows degrees and updates physical resistance");
        const auto gas=ComponentInteraction::controls(definition("gas-sensor",{{"gasResistance",10000}})).first();const auto level=ComponentInteraction::move(gas,{},sliderPoint(gas,1));
        check(close(ComponentInteraction::fraction(gas,{{"gasResistance",10000}}),.5)&&level.value("gasLevel").toInt()==100&&close(level.value("gasResistance").toDouble(),100),"gas control retains the legacy network parameter while showing a gas level");
    }
    {
        const auto button=ComponentInteraction::controls(definition("button",{{"closed",false}})).first();check(ComponentInteraction::press(button,{},button.rect.center()).value("closed").toBool()&&!ComponentInteraction::release(button,{}).value("closed").toBool(true),"pictured push button is closed only while held");
        const auto pir=ComponentInteraction::controls(definition("pir",{{"motion",false}})).first();check(ComponentInteraction::press(pir,{},pir.rect.center()).value("motion").toBool()&&ComponentInteraction::release(pir,{}).isEmpty(),"motion environment toggle persists after release");
        const auto ir=ComponentInteraction::controls(definition("ir-receiver",{{"active",false}})).first();check(ComponentInteraction::press(ir,{},ir.rect.center()).value("active").toBool()&&!ComponentInteraction::release(ir,{}).value("active").toBool(true),"manual infrared stimulus is momentary");
        check(ComponentInteraction::hitControl({button},{std::nan(""),0})<0&&ComponentInteraction::move(button,{},QPointF()).isEmpty(),"invalid coordinates and dragging a discrete button do not invent parameter changes");
    }
    {
        const auto d=definition("temperature-tmp36",{{"temperature",25}});const auto controls=ComponentInteraction::controls(d);const auto bounds=controls.first().rect.adjusted(-1,-1,1,1);
        for(bool light:{false,true}){QImage image(110,34,QImage::Format_ARGB32);image.fill(Qt::transparent);QPainter painter(&image);painter.translate(-bounds.topLeft());ComponentInteraction::drawControls(&painter,controls,d.defaults,light);painter.end();int painted=0;for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x)painted+=qAlpha(image.pixel(x,y))>0;check(painted>500,"direct sensor control and value render visibly in each theme");}
    }
    qInfo()<<checks<<"component interaction checks passed";return 0;
}
