#include "arduino/ComponentAppearance.h"
#include "arduino/ComponentRenderer.h"
#include "arduino/ComponentInteraction.h"
#include <QApplication>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QPainterPathStroker>
#include <QtMath>
#include <cstdio>

using namespace studio::arduino;

namespace {
int failures = 0;
void check(bool condition, const char *message) {
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}
struct Rendered { QImage image; QRectF rect; int padding = 10; double scale = 3; };
Rendered render(const ComponentDefinition &definition, const QJsonObject &parameters = {}, bool selected = false, double state = 0, bool light = false, bool sensorControls = false) {
    Rendered result; result.rect = ComponentAppearance::visualBounds(definition.id);
    if(parameters.value("_failed").toBool()||parameters.value("_failed").toDouble()>0)
        result.rect=result.rect.united(componentFailureBounds(definition.id));
    result.rect=result.rect.adjusted(-2, -2, 2, 2);
    const auto controls=ComponentInteraction::controls(definition,parameters);
    if(sensorControls)for(const auto &control:controls)if(control.overlay)result.rect=result.rect.united(control.rect.adjusted(-2,-12,2,2));
    result.image = QImage(qCeil(result.rect.width()*result.scale)+result.padding*2,
                          qCeil(result.rect.height()*result.scale)+result.padding*2, QImage::Format_ARGB32_Premultiplied);
    result.image.fill(QColor(light?"#f0f3ee":"#101921"));
    QPainter painter(&result.image);painter.translate(result.padding,result.padding);painter.scale(result.scale,result.scale);
    painter.translate(-result.rect.left(),-result.rect.top());
    drawComponent(&painter,&definition,parameters,result.rect,light,state,selected);
    if(sensorControls)ComponentInteraction::drawControls(&painter,controls,parameters,light);
    return result;
}
QPoint canvasPoint(const Rendered &r, const QPointF &point) {
    return QPoint(qRound((point.x()-r.rect.left())*r.scale)+r.padding,
                  qRound((point.y()-r.rect.top())*r.scale)+r.padding);
}
void selectionHasNoInteriorSeams(const ComponentDefinition &definition, const QString &output) {
    const auto unselected = render(definition);
    const auto selected = render(definition,{},true);
    QImage mask(selected.image.size(),QImage::Format_ARGB32_Premultiplied);mask.fill(Qt::transparent);
    {QPainter painter(&mask);painter.translate(selected.padding,selected.padding);painter.scale(selected.scale,selected.scale);
     painter.translate(-selected.rect.left(),-selected.rect.top());painter.setPen(Qt::NoPen);painter.setBrush(Qt::white);
     painter.drawPath(ComponentAppearance::shape(definition.id));}
    const int width=mask.width(),height=mask.height(),infinity=width+height;
    QVector<int> depth(width*height,infinity);
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        const int index=y*width+x;
        if(qAlpha(mask.pixel(x,y))<200)depth[index]=0;
        else {if(x)depth[index]=qMin(depth[index],depth[index-1]+1);if(y)depth[index]=qMin(depth[index],depth[index-width]+1);}
    }
    for(int y=height-1;y>=0;--y)for(int x=width-1;x>=0;--x){
        const int index=y*width+x;
        if(x+1<width)depth[index]=qMin(depth[index],depth[index+1]+1);
        if(y+1<height)depth[index]=qMin(depth[index],depth[index+width]+1);
    }
    int changed=0,interior=0;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)if(selected.image.pixel(x,y)!=unselected.image.pixel(x,y)){
        ++changed;if(depth[y*width+x]>7)++interior;
    }
    check(changed>20,"Selecting a board must produce a visible outline");
    check(interior==0,"Selection must not draw scanline seams inside an opaque board");
    const auto image=ComponentAppearance::image(definition.id);const auto rect=ComponentAppearance::bounds(definition.id);
    const auto shape=ComponentAppearance::shape(definition.id);
    int mismatch=0;
    for(int y=1;y<image.height();y+=7)for(int x=1;x<image.width();x+=7){
        const QPointF point(rect.left()+(x+.5)*rect.width()/image.width(),rect.top()+(y+.5)*rect.height()/image.height());
        if(shape.contains(point)!=(qAlpha(image.pixel(x,y))>40))++mismatch;
    }
    check(mismatch==0,"Silhouette hit testing must match the actual image alpha mask");
    if(!output.isEmpty())selected.image.save(QDir(output).filePath(definition.id+"-selected.png"));
    std::printf("%s: selection pixels=%d, interior seams=%d, mask mismatches=%d\n",qPrintable(definition.id),changed,interior,mismatch);
}
}

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    const QString output=qEnvironmentVariable("ROBOMOST_TEST_ARTIFACT_DIR");
    if(!output.isEmpty())QDir().mkpath(output);
    for(const auto &id:QStringList{"arduino-uno","arduino-mega","arduino-nano","led"}){
        ComponentDefinition definition;definition.id=id;definition.model=id=="led"?"led":"arduino";
        definition.pins=ComponentAppearance::pins(id);definition.defaults=ComponentAppearance::defaults(id);
        check(ComponentAppearance::has(id),"Required user artwork must load");
        selectionHasNoInteriorSeams(definition,output);
    }
    ComponentDefinition led;led.id="led";led.model="led";led.pins=ComponentAppearance::pins("led");
    const auto red=render(led,{{"color","#e44141"}}),blue=render(led,{{"color","#347de8"}});
    const QPoint body=canvasPoint(blue,{3.8,-24});
    check(blue.image.pixelColor(body).blue()>blue.image.pixelColor(body).red(),"Chosen LED colour must recolour the unlit visible resin body");
    const QPoint leg=canvasPoint(blue,{0,-2});
    check(red.image.pixel(leg)==blue.image.pixel(leg),"Recolouring an LED must preserve its metal legs");
    if(!output.isEmpty()){red.image.save(QDir(output).filePath("led-red.png"));blue.image.save(QDir(output).filePath("led-blue.png"));}
    ComponentDefinition potentiometer;potentiometer.id="potentiometer";potentiometer.model="potentiometer";
    potentiometer.pins=ComponentAppearance::pins("potentiometer");
    const auto pot=render(potentiometer);
    check(potentiometer.pins.size()==3,"Potentiometer must retain its three electrical contacts");
    for(int x:{0,10,20}){
        const QPoint point=canvasPoint(pot,{double(x),-3});
        const QColor metal=pot.image.pixelColor(point);
        check(metal.red()>80&&qAbs(metal.red()-metal.blue())<35,"All three potentiometer legs must be visibly drawn below the body");
        check(ComponentAppearance::shape("potentiometer").contains({double(x),-1}),"Potentiometer contact leads must participate in hit testing");
    }
    if(!output.isEmpty())pot.image.save(QDir(output).filePath("potentiometer-visible-leads.png"));
    for(const auto &id:QStringList{"timer-555","timer-556","ic-74hc595","ic-cd4511"}){
        const auto pins=ComponentAppearance::pins(id);check(pins.size()>=6,"DIP chip artwork must expose all physical contacts");
        for(const auto &pin:pins){
            check(qAbs(pin.position.x()/10-qRound(pin.position.x()/10))<1e-6,"DIP lead pitch must match the 10-unit breadboard grid");
            check(qAbs(pin.position.y())<1e-6||qAbs(pin.position.y()+30)<1e-6,"Both DIP rows must fit the 30-unit breadboard centre gap");
        }
    }
    for(const auto &id:QStringList{"seven-segment","attiny-unspecified","dip-switch-2","dip-switch-4","dip-switch-6"}){
        const auto image=ComponentAppearance::image(id);const auto body=ComponentAppearance::bounds(id);
        check(qAbs(body.width()/body.height()-double(image.width())/image.height())<1e-5,"Fitting a package to the hole grid must preserve the supplied artwork aspect ratio");
    }
    {
        ComponentDefinition display;display.id="seven-segment";display.model="peripheral-seven-segment";
        const auto body=ComponentAppearance::bounds(display.id);const auto center=body.center();
        for(int i=0;i<5;++i)for(int side:{-1,1})display.pins.append({QString::number(i)+QString::number(side),"",{center.x()+(i-2)*10,center.y()+side*30}});
        const auto visible=render(display);
        for(const auto &pin:display.pins){
            const auto at=canvasPoint(visible,pin.position);check(visible.image.rect().contains(at),"Every display terminal must lie inside its drawable bounds");
            const QColor metal=visible.image.pixelColor(at);
            check(metal.red()>75&&qAbs(metal.red()-metal.blue())<50,"All ten bare-display terminals must have visible metal leads");
        }
        if(!output.isEmpty())visible.image.save(QDir(output).filePath("seven-segment-visible-leads.png"));
    }
    const QList<QPair<QString,QJsonObject>> displays{
        {"lcd-16x2",{{"_displayText","Hello Arduino\nCounter: 42"}}},
        {"lcd-16x2-i2c",{{"_displayText","I2C display\nReady"}}},
        {"seven-segment",{}},
        {"seven-segment-four",{{"_digit0",6},{"_digit1",91},{"_digit2",79},{"_digit3",102},{"_colon",1}}},
        {"led-rgb",{{"_r",0.0},{"_g",1.0},{"_b",0.0}}},
        {"micro-servo",{}},
    };
    for(const auto &item:displays){
        ComponentDefinition definition;definition.id=item.first;definition.model=item.first;
        definition.pins=ComponentAppearance::pins(item.first);
        const auto blank=render(definition),active=render(definition,item.second,false,item.first=="seven-segment"?6:90);
        int difference=0;
        for(int y=0;y<active.image.height();++y)for(int x=0;x<active.image.width();++x)
            if(active.image.pixel(x,y)!=blank.image.pixel(x,y))++difference;
        check(difference>20,"Live device outputs must visibly change their artwork readout");
        if(!output.isEmpty())active.image.save(QDir(output).filePath(item.first+"-active.png"));
    }
    // Moving outputs must change mechanical pixels away from the numerical
    // readout while housing/cable terminals remain fixed between frames.
    for(const auto &id:QStringList{"dc-motor","gearmotor","encoder-motor","vibration-motor"}){
        ComponentDefinition definition;definition.id=id;definition.model="peripheral-"+id;
        const auto first=render(definition,{{"_shaftAngleDegrees",0.}},false,200);
        const auto next=render(definition,{{"_shaftAngleDegrees",57.}},false,200);
        const auto body=ComponentAppearance::bounds(id);int movement=0,stationaryChange=0;
        const double movingBottom=id=="dc-motor"?.70:id=="encoder-motor"?.45:id=="gearmotor"?.30:.35;
        for(int y=0;y<first.image.height();++y)for(int x=0;x<first.image.width();++x)if(first.image.pixel(x,y)!=next.image.pixel(x,y)){
            const double sceneY=first.rect.top()+(y-first.padding)/first.scale;
            if(sceneY>=body.top()&&sceneY<body.top()+body.height()*movingBottom)++movement;
            else ++stationaryChange;
        }
        check(movement>10,"Motor phase must visibly rotate its physical output, beyond changing RPM text");
        check(stationaryChange==0,"Motor animation must keep its housing/terminal region and readout stationary");
        if(!output.isEmpty()){
            first.image.save(QDir(output).filePath(id+"-phase0.png"));
            next.image.save(QDir(output).filePath(id+"-phase57.png"));
        }
    }
    {
        ComponentDefinition definition;definition.id="micro-servo";definition.model="peripheral-micro-servo";
        const auto a=render(definition,{},false,0),b=render(definition,{},false,90),c=render(definition,{},false,180);
        const auto body=ComponentAppearance::bounds(definition.id);
        int mechanicalDifference=0,terminalDifference=0;
        for(int y=0;y<a.image.height();++y)for(int x=0;x<a.image.width();++x){
            const double sceneY=a.rect.top()+(y-a.padding)/a.scale;
            if(a.image.pixel(x,y)!=b.image.pixel(x,y)){
                if(sceneY>body.top()+body.height()*.25)++mechanicalDifference;
                else if(sceneY>=body.top()&&sceneY<body.top()+body.height()*.12)++terminalDifference;
            }
        }
        check(mechanicalDifference>200,"Servo horn itself must turn to the actual signal-derived angle");
        check(terminalDifference==0,"Servo connector and fixed housing must not rotate with its horn");
        check(a.image!=c.image,"Servo 0 and 180 degree outputs must remain visibly distinguishable");
        check(ComponentAppearance::visualBounds(definition.id).width()>body.width()*1.7,"Servo swept horn must fit inside its declared drawable bounds");
        const auto neutralShape=ComponentAppearance::movingShape(definition.id,90),turnedShape=ComponentAppearance::movingShape(definition.id,0);
        check(neutralShape.boundingRect().height()>neutralShape.boundingRect().width(),"Neutral servo hit shape follows its long vertical horn");
        check(turnedShape.boundingRect().width()>turnedShape.boundingRect().height(),"Turned servo hit shape follows the actual horizontal horn");
        check(ComponentAppearance::visualBounds(definition.id).contains(turnedShape.boundingRect()),"Servo live hit shape fits inside the redraw bounds");
        if(!output.isEmpty())render(definition,{},true,0).image.save(QDir(output).filePath("servo-0-selected.png"));
        if(!output.isEmpty()){a.image.save(QDir(output).filePath("servo-0.png"));b.image.save(QDir(output).filePath("servo-90.png"));c.image.save(QDir(output).filePath("servo-180.png"));}
    }
    {
        ComponentDefinition definition;definition.id="resistor";definition.model="resistor";
        const auto intact=render(definition),failed=render(definition,{{"_failed",true}});
        check(intact.image!=failed.image,"Failed components must show a visible physical failure mark");
        if(!output.isEmpty())failed.image.save(QDir(output).filePath("resistor-failed.png"));
    }
    const QList<QPair<QString,QJsonObject>> controls{
        {"button",{{"closed",true}}},{"slide-switch",{{"position",1}}},
        {"dip-switch-4",{{"switches","1,3"}}},{"keypad-4x4",{{"pressedKey","5"}}},
        {"ir-remote",{{"command",12},{"transmitting",true}}},
        {"signal-generator",{{"frequency",1000},{"amplitude",5},{"offset",-2},{"waveform","triangle"},{"enabled",false}}},
        {"voltage-source",{{"voltage",24},{"currentLimit",1.2},{"enabled",false},{"_outputVolts",0},{"_currentAmperes",0}}},
        {"multimeter",{{"mode","resistance"}}}
    };
    for(bool light:{false,true})for(const auto &item:controls){
        ComponentDefinition definition;definition.id=item.first;definition.model=item.first;
        const auto normal=render(definition,{},false,0,light),active=render(definition,item.second,false,0,light);
        int changed=0;for(int y=0;y<active.image.height();++y)for(int x=0;x<active.image.width();++x)
            if(active.image.pixel(x,y)!=normal.image.pixel(x,y))++changed;
        check(changed>20,"Pressing a pictured control must change that component visibly in both themes");
        if(!output.isEmpty())active.image.save(QDir(output).filePath(item.first+(light?"-controls-light.png":"-controls-dark.png")));
    }
    {
        ComponentDefinition generator;generator.id="signal-generator";generator.model="signal-generator";
        const auto normal=render(generator),active=render(generator,{{"frequency",1000},{"amplitude",5},{"offset",-2}});
        const auto screen=ComponentAppearance::readoutBounds(generator.id);const auto body=ComponentAppearance::bounds(generator.id);
        for(int row=0;row<3;++row){
            const auto box=screen.translated(0,body.height()*.27*row);const auto from=canvasPoint(active,box.topLeft()),to=canvasPoint(active,box.bottomRight());int changed=0;
            for(int y=from.y();y<=to.y();++y)for(int x=from.x();x<=to.x();++x)
                if(active.image.rect().contains(x,y)&&active.image.pixel(x,y)!=normal.image.pixel(x,y))++changed;
            check(changed>15,"All three generator LCDs must show their actual frequency/amplitude/offset parameter");
        }
    }
    {
        ComponentDefinition bench;bench.id="voltage-source";bench.model="voltage-source";bench.defaults={{"voltage",12},{"currentLimit",5},{"enabled",true}};
        const auto desired=render(bench,{{"_outputVolts",12},{"_currentAmperes",.01}}),limited=render(bench,{{"_outputVolts",3},{"_currentAmperes",1},{"_currentLimited",1}});
        const auto screen=ComponentAppearance::readoutBounds(bench.id),body=ComponentAppearance::bounds(bench.id);
        for(int row=0;row<2;++row){
            const auto box=screen.translated(0,body.height()*.375*row);const auto from=canvasPoint(limited,box.topLeft()),to=canvasPoint(limited,box.bottomRight());int changed=0;
            for(int y=from.y();y<=to.y();++y)for(int x=from.x();x<=to.x();++x)
                if(limited.image.rect().contains(x,y)&&limited.image.pixel(x,y)!=desired.image.pixel(x,y))++changed;
            check(changed>15,"Bench supply LCDs must show actual terminal voltage and current, including current-limited operation");
        }
        if(!output.isEmpty())limited.image.save(QDir(output).filePath("voltage-source-current-limited.png"));
    }
    {
        ComponentDefinition meter;meter.id="multimeter";meter.model="multimeter";meter.defaults={{"mode","voltage"}};
        const QList<QPair<QString,QJsonObject>> modes{{"voltage",{}},{"current",{{"mode","current"}}},{"resistance",{{"mode","resistance"}}},{"open",{{"mode","resistance"},{"_overrange",1}}},{"invalid",{{"mode","resistance"},{"_measurementInvalid",1}}}};
        const double readings[]{12,.025,2200,0,0};QImage previous;
        for(int n=0;n<modes.size();++n){
            const auto frame=render(meter,modes[n].second,false,readings[n]);
            if(n)check(frame.image!=previous,"Meter mode, open-circuit and invalid measurements must have distinct readable displays");
            previous=frame.image;
            if(!output.isEmpty())frame.image.save(QDir(output).filePath("multimeter-"+modes[n].first+".png"));
        }
        const auto invalidVolts=render(meter,{{"mode","voltage"},{"_measurementInvalid",1}},false,5),invalidAmps=render(meter,{{"mode","current"},{"_measurementInvalid",1}},false,5);
        const auto validVolts=render(meter,{{"mode","voltage"}},false,5),validAmps=render(meter,{{"mode","current"}},false,5);
        check(invalidVolts.image!=validVolts.image&&invalidAmps.image!=validAmps.image,"A paused meter cannot relabel stale volts as amps after a mode change");
        if(!output.isEmpty()){invalidVolts.image.save(QDir(output).filePath("multimeter-invalid-voltage.png"));invalidAmps.image.save(QDir(output).filePath("multimeter-invalid-current.png"));}
    }
    for(bool light:{false,true}){
        ComponentDefinition temperature;temperature.id="temperature-tmp36";temperature.model="peripheral-temperature-tmp36";temperature.defaults={{"temperature",25}};
        const auto controls=ComponentInteraction::controls(temperature);
        check(controls.size()==1&&controls.first().overlay&&controls.first().rect.bottom()<ComponentAppearance::bounds(temperature.id).top(),"Sensor's direct environmental control must be visibly above its body");
        const auto room=render(temperature,{{"temperature",25}},true,0,light,true),hot=render(temperature,{{"temperature",100}},true,0,light,true);
        check(room.image!=hot.image,"Sensor control must show its actual environmental setting in both themes");
        if(!output.isEmpty()){
            room.image.save(QDir(output).filePath(light?"temperature-controls-light.png":"temperature-controls-dark.png"));
            hot.image.save(QDir(output).filePath(light?"temperature-hot-controls-light.png":"temperature-hot-controls-dark.png"));
        }
        ComponentDefinition photo;photo.id="photoresistor";photo.model="photoresistor";photo.defaults={{"resistance",10000}};
        const auto bright=render(photo,{{"lightLevel",75}},true,0,light,true);
        if(!output.isEmpty())bright.image.save(QDir(output).filePath(light?"light-controls-light.png":"light-controls-dark.png"));
    }
    // New stepper assets share their electrical contact geometry with the
    // renderer and retain a transparent cutout in both application themes.
    for(const auto &id:QStringList{"stepper-28byj48","stepper-nema17","stepper-driver-uln2003",
            "stepper-driver-a4988","stepper-driver-drv8825","stepper-driver-s2210"}){
        ComponentDefinition definition;definition.id=id;definition.model=id;
        definition.pins=ComponentAppearance::pins(id);definition.defaults=ComponentAppearance::defaults(id);
        const auto asset=ComponentAppearance::image(id);
        check(ComponentAppearance::has(id)&&!asset.isNull(),"Every new stepper component has a decodable asset");
        check(!definition.pins.isEmpty(),"Every stepper component has explicit electrical contacts");
        bool transparent=false,opaque=false;
        for(int y=0;y<asset.height();y+=5)for(int x=0;x<asset.width();x+=5){
            transparent|=qAlpha(asset.pixel(x,y))<10;opaque|=qAlpha(asset.pixel(x,y))>240;
        }
        check(transparent&&opaque,"Stepper cutouts preserve transparency and a solid body");
        for(bool light:{false,true}){
            const auto normal=render(definition,{},false,0,light);
            const auto selected=render(definition,{},true,0,light);
            check(normal.image!=selected.image,"New stepper components have a visible selection in both themes");
            if(!output.isEmpty())selected.image.save(QDir(output).filePath(id+(light?"-light.png":"-dark.png")));
        }
        if(id=="stepper-28byj48"||id=="stepper-nema17"){
            const auto first=render(definition,{{"_shaftAngleDegrees",0.},{"_stepCount",0.}},false,0);
            const auto next=render(definition,{{"_shaftAngleDegrees",57.},{"_stepCount",0.}},false,0);
            const auto body=ComponentAppearance::bounds(id);
            int motion=0;
            for(int y=0;y<first.image.height();++y)for(int x=0;x<first.image.width();++x){
                const QPointF point(first.rect.left()+(x-first.padding)/first.scale,
                                    first.rect.top()+(y-first.padding)/first.scale);
                if(body.contains(point)&&first.image.pixel(x,y)!=next.image.pixel(x,y))++motion;
            }
            check(motion>20,"Stepper shaft movement changes its actual body artwork");
            for(const auto &pin:definition.pins){
                const auto center=canvasPoint(first,pin.position);
                for(int dy=-2;dy<=2;++dy)for(int dx=-2;dx<=2;++dx){
                    const auto at=center+QPoint(dx,dy);
                    if(first.image.rect().contains(at))check(first.image.pixel(at)==next.image.pixel(at),
                        "Stepper animation never moves the electrical terminals");
                }
            }
            check(ComponentAppearance::visualBounds(id).contains(ComponentAppearance::movingShape(id,57.).boundingRect()),
                "Stepper moving selection stays inside its declared drawing bounds");
            if(!output.isEmpty()){
                first.image.save(QDir(output).filePath(id+"-phase0.png"));
                next.image.save(QDir(output).filePath(id+"-phase57.png"));
            }
        }
    }
    // Failure is drawn as an independently animated physical fire. Animation
    // must not alter the pin contacts, component geometry or saved parameters.
    for(const auto &id:QStringList{"resistor","led","arduino-uno","stepper-driver-a4988"}){
        ComponentDefinition definition;definition.id=id;definition.model=id=="resistor"?"resistor":id;
        definition.pins=ComponentAppearance::pins(id);definition.defaults=ComponentAppearance::defaults(id);
        const auto pins=definition.pins;
        const auto physical=ComponentAppearance::shape(id);
        const QJsonObject parameters{{"_failed",true},{"_failureAnimationTime",0.0},
                                     {"resistance",1000.0},{"_shaftAngleDegrees",37.0}};
        for(bool light:{false,true}){
            const auto first=render(definition,parameters,false,0,light);
            auto nextParameters=parameters;nextParameters["_failureAnimationTime"]=.73;
            const auto next=render(definition,nextParameters,false,0,light);
            const auto repeated=render(definition,parameters,false,0,light);
            check(first.image==repeated.image,"The same fire time paints deterministically without advancing hidden state");
            check(parameters.value("resistance").toDouble()==1000.0&&parameters.value("_shaftAngleDegrees").toDouble()==37.,
                  "Drawing fire preserves electrical settings and simulated mechanical state");
            check(ComponentAppearance::shape(id)==physical,"Fire never expands the component's physical hit silhouette");
            check(first.rect.contains(componentFailureBounds(id)),"The full fire/smoke extent is included in the redraw bounds");
            const auto body=ComponentAppearance::bounds(id);
            int changing=0,warm=0;
            for(int y=0;y<first.image.height();++y)for(int x=0;x<first.image.width();++x){
                const QPointF point(first.rect.left()+(x-first.padding)/first.scale,
                                    first.rect.top()+(y-first.padding)/first.scale);
                if(point.y()<body.top())changing+=first.image.pixel(x,y)!=next.image.pixel(x,y);
                const auto color=first.image.pixelColor(x,y);
                if(point.y()<body.center().y())warm+=color.red()>150&&color.red()>color.green()*1.1&&color.green()>color.blue()*1.5;
            }
            check(changing>30,"Flame and smoke animate visibly above the real component body in both themes");
            check(warm>20,"Failure has warm coloured flame pixels rising from its body rather than a failure pictogram");
            // Render an intact part in the same fire-sized canvas for exact
            // pixel comparison at the electrical contact centres.
            QImage intact(first.image.size(),QImage::Format_ARGB32_Premultiplied);
            intact.fill(QColor(light?"#f0f3ee":"#101921"));
            {QPainter painter(&intact);painter.translate(first.padding,first.padding);painter.scale(first.scale,first.scale);
             painter.translate(-first.rect.left(),-first.rect.top());
             auto ordinary=parameters;ordinary.remove("_failed");
             drawComponent(&painter,&definition,ordinary,first.rect,light,0,false);}
            for(const auto &pin:pins){
                const auto at=canvasPoint(first,pin.position);
                if(first.image.rect().contains(at))check(first.image.pixel(at)==intact.pixel(at)&&next.image.pixel(at)==intact.pixel(at),
                    "Animated failure keeps each actual electrical contact centre readable and stationary");
            }
            if(!output.isEmpty()){
                first.image.save(QDir(output).filePath(id+(light?"-fire-light-0.png":"-fire-dark-0.png")));
                next.image.save(QDir(output).filePath(id+(light?"-fire-light-1.png":"-fire-dark-1.png")));
            }
        }
    }
    // Pin overlays are useful only when they coincide with a real terminal.
    // These measured cases cover formerly detached points, narrow female
    // cavities, gold headers and bare metal over the supplied blue lead tips.
    for(const auto &id:QStringList{"capacitor","led-rgb","vibration-motor","encoder-motor","piezo",
        "battery-9v","multimeter","oscilloscope","dc-motor","zener","seven-segment-four","lcd-16x2","lcd-16x2-i2c"}){
        ComponentDefinition definition;definition.id=id;definition.pins=ComponentAppearance::pins(id);
        check(!definition.pins.isEmpty(),"Audited terminal geometry must come from the shared manifest");
        QPainterPathStroker stroke;stroke.setWidth(2.4);stroke.setCapStyle(Qt::RoundCap);
        const auto leads=ComponentAppearance::leadExtensions(id,definition.pins);
        const auto physical=ComponentAppearance::shape(id).united(stroke.createStroke(leads));
        for(bool light:{false,true}){
            const auto visible=render(definition,{},false,0,light);
            for(const auto &pin:definition.pins){
                check(physical.contains(pin.position),"Every corrected contact lies on the actual housing terminal or connected bare lead");
                const auto point=canvasPoint(visible,pin.position);
                check(visible.image.rect().contains(point),"Every corrected terminal is inside the drawable bounds");
                if(!visible.image.rect().contains(point))continue;
                const auto color=visible.image.pixelColor(point);
                check(color.red()>15&&qAbs(color.red()-color.blue())<60,
                      "Corrected contacts must land on visible neutral metal or connector cavities in both themes");
            }
            if(!output.isEmpty())visible.image.save(QDir(output).filePath(id+(light?"-terminals-light.png":"-terminals-dark.png")));
        }
        if(id=="capacitor"||id=="led-rgb"||id=="piezo"){
            for(int n=1;n<definition.pins.size();++n)
                check(qAbs(definition.pins[n].position.x()-definition.pins[n-1].position.x()-10)<1e-6,
                      "Correcting radial terminals preserves their established 10-unit breadboard pitch");
        }
        if(id=="capacitor"||id=="led-rgb"){
            const auto body=ComponentAppearance::bounds(id);const auto art=ComponentAppearance::image(id);
            check(qAbs(body.width()/body.height()-double(art.width())/art.height())<1e-6,
                  "Measured contact fitting keeps the supplied radial artwork aspect ratio");
        }
    }
    std::printf("%s: %d failures\n",failures?"FAIL":"PASS",failures);
    return failures?1:0;
}
