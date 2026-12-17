#include "ComponentRenderer.h"
#include "ComponentAppearance.h"
#include "ComponentCatalog.h"
#include "ComponentInteraction.h"
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>
#include <QRadialGradient>
#include <QHash>
#include <QtMath>
#include <cmath>

namespace studio { namespace arduino {
namespace {
void line(QPainter *p,QPointF a,QPointF b,const QColor &color,double width=1.5){p->setPen(QPen(color,width,Qt::SolidLine,Qt::RoundCap));p->drawLine(a,b);}
void resistor(QPainter *p,double value){
    const QColor metal("#8d969d");line(p,{0,0},{14,0},metal);line(p,{36,0},{50,0},metal);
    QLinearGradient gradient(0,-5,0,5);gradient.setColorAt(0,QColor("#f2d9ab"));gradient.setColorAt(.5,QColor("#d9b67a"));gradient.setColorAt(1,QColor("#b98b4a"));
    p->setPen(QPen(QColor("#775a35"),.7));p->setBrush(gradient);p->drawRoundedRect(QRectF(14,-5,22,10),2.8,2.8);
    const QColor colors[]={QColor("#181b1b"),QColor("#784626"),QColor("#db312c"),QColor("#ed7b22"),QColor("#f4d64b"),QColor("#3b8652"),QColor("#2768af"),QColor("#885ea9"),QColor("#999999"),QColor("#eeeeee")};
    if(!std::isfinite(value)||value<=0)value=1000;
    int exponent=qBound(-2,int(std::floor(std::log10(value)))-1,9);int digits=qRound(value/std::pow(10.,exponent));
    if(digits>=100){digits=10;++exponent;}digits=qBound(10,digits,99);
    const QColor multiplier=exponent==-1?QColor("#d0ad45"):exponent==-2?QColor("#bbc0c5"):colors[qBound(0,exponent,9)];
    const QColor bands[]={colors[digits/10],colors[digits%10],multiplier,QColor("#b5963e")};
    for(int n=0;n<4;++n){p->setPen(Qt::NoPen);p->setBrush(bands[n]);p->drawRect(QRectF(17+n*4.5,-4.6,1.7,9.2));}
}
QString number(double value){return QString::number(value,'g',5);}
QImage coloredLed(const QColor &color) {
    static QHash<QRgb, QImage> cache;
    const QRgb key = color.rgb();
    if (cache.contains(key)) return cache.value(key);
    QImage result = ComponentAppearance::image("led").convertToFormat(QImage::Format_ARGB32);
    const QColor reference("#e44141");
    for (int y = 0; y < result.height(); ++y) for (int x = 0; x < result.width(); ++x) {
        const QColor pixel = result.pixelColor(x, y);
        if (!pixel.alpha() || pixel.red() - pixel.green() < 24 || pixel.red() - pixel.blue() < 24) continue;
        // Recolour only the red resin. Keep the source alpha, metal legs and
        // light neutral details, and retain the original shading intensity.
        const double shade = pixel.redF() / reference.redF();
        const int r = qBound(0, qRound(color.red() * shade), 255);
        const int g = qBound(0, qRound(color.green() * shade), 255);
        const int b = qBound(0, qRound(color.blue() * shade), 255);
        result.setPixelColor(x, y, QColor(r, g, b, pixel.alpha()));
    }
    cache.insert(key, result); return result;
}
QRectF fraction(const QRectF &r, double x, double y, double width, double height) {
    return QRectF(r.left() + r.width() * x, r.top() + r.height() * y, r.width() * width, r.height() * height);
}
void segments(QPainter *p, const QRectF &r, int mask, const QColor &active) {
    const double w = r.width(), h = r.height(), t = qMin(w * .15, h * .075);
    const QPointF offset = r.topLeft();
    const QList<QLineF> bars{{{t,t},{w-t,t}},{{w-t,t*2},{w-t,h/2-t}},
                            {{w-t,h/2+t},{w-t,h-t*2}},{{t,h-t},{w-t,h-t}},
                            {{t,h/2+t},{t,h-t*2}},{{t,t*2},{t,h/2-t}},{{t,h/2},{w-t,h/2}}};
    p->save();p->translate(offset);p->setBrush(Qt::NoBrush);
    for (int i = 0; i < bars.size(); ++i) {
        p->setPen(QPen(mask & (1 << i) ? active : QColor("#3a4242"), t, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(bars[i]);
    }
    p->setPen(Qt::NoPen);p->setBrush(mask & 128 ? active : QColor("#3a4242"));
    p->drawEllipse(QPointF(w + t * .35, h - t), t * .65, t * .65);p->restore();
}
// Keep the moving output separate from the supplied or redrawn housing,
// mounting points and terminals. Rotation follows the committed model state.
void drawServo(QPainter *p, const QRectF &rect, double angle) {
    p->drawImage(rect,ComponentAppearance::stationaryImage("micro-servo"));
    const auto horn=ComponentAppearance::movingImage("micro-servo");
    if(horn.isNull()) return;
    const QPointF pivot=ComponentAppearance::movingPivot("micro-servo");
    p->save();p->translate(pivot);p->rotate(qBound(0.,angle,180.)-90);p->translate(-pivot);
    p->drawImage(rect,horn);p->restore();
}
void movingOutput(QPainter *p, const ComponentDefinition &d, const QJsonObject &values, const QRectF &rect) {
    const double degrees=values.value("_shaftAngleDegrees").toDouble();
    if (!std::isfinite(degrees)) return;
    const double radians=qDegreesToRadians(degrees);
    if(d.id == "stepper-28byj48" || d.id == "stepper-nema17") {
        // The same manifest geometry supplies rendering and the selection/hit
        // silhouette. The housing, mounting points and connectors remain fixed.
        const auto hub=ComponentAppearance::movingShape(d.id,degrees).boundingRect();
        const auto center=hub.center();const double radius=hub.width()/2;
        p->save();p->translate(center);
        const bool brass=d.id=="stepper-28byj48";
        p->setPen(QPen(brass?QColor("#958056"):QColor("#77848b"),.45));
        p->setBrush(brass?QColor("#cfb175"):QColor("#c9d1d4"));
        p->drawEllipse(QPointF(),radius,radius);
        p->rotate(degrees);
        // A real D-flat makes even slow single steps visible without rotating
        // the motor body. This overlay covers the source's zero-pose shaft.
        QPainterPath shaft;shaft.addEllipse(QPointF(),radius*.91,radius*.91);
        QPainterPath flat;flat.addRect(QRectF(-radius,-radius*1.1,radius*.38,radius*2.2));
        shaft=shaft.subtracted(flat);
        QLinearGradient finish(-radius,-radius,radius,radius);
        finish.setColorAt(0,brass?QColor("#f3d78e"):QColor("#eff3f3"));
        finish.setColorAt(1,brass?QColor("#b28f4a"):QColor("#919fa6"));
        p->setBrush(finish);p->drawPath(shaft);
        line(p,{radius*.2,-radius*.52},{radius*.2,radius*.52},brass?QColor("#96783e"):QColor("#7e8c93"),.7);
        p->restore();
    }else if(d.id=="dc-motor") {
        const auto hub=fraction(rect,.345,.295,.315,.315);
        const QPointF center=hub.center();
        p->save();p->translate(center);p->rotate(degrees);
        p->setPen(QPen(QColor("#9e8d1a"),.65));p->setBrush(QColor("#f3cf23"));
        QPainterPath gear;
        const double radius=hub.width()*.48;
        for(int i=0;i<40;++i){
            const double a=i*2*3.14159265358979323846/40, r=radius*((i%4==1||i%4==2)?1:.77);
            const QPointF point(r*std::sin(a),-r*std::cos(a));if(i)gear.lineTo(point);else gear.moveTo(point);
        }
        gear.closeSubpath();p->drawPath(gear);
        p->setPen(QPen(QColor("#89781b"),1.3,Qt::SolidLine,Qt::RoundCap));p->drawLine(QPointF(0.,0.),QPointF(0.,-radius*.72));
        p->setPen(QPen(QColor("#bba84f"),.8));p->setBrush(QColor("#e6d884"));p->drawEllipse(QPointF(),radius*.31,radius*.31);
        p->restore();
    }else if(d.id=="encoder-motor") {
        const auto hub=fraction(rect,.365,.245,.25,.16);
        p->save();p->translate(hub.center());p->rotate(degrees);
        p->setPen(QPen(QColor("#676e70"),.9));p->setBrush(QColor("#c9ced0"));p->drawEllipse(QPointF(),hub.width()*.46,hub.height()*.46);
        // An eccentric notch makes the otherwise round metal shaft readable.
        line(p,{0.,-hub.height()*.29},{hub.width()*.23,-hub.height()*.29},QColor("#434a4b"),1.8);
        p->restore();
    }else if(d.id=="gearmotor") {
        // The TT shaft is seen from the side. Its dark longitudinal mark moves
        // over the visible cylindrical surface, rather than rotating the box.
        const double y=rect.top()+rect.height()*(.226+.020*std::sin(radians));
        const QColor mark(70,91,105,qRound(100+110*(std::cos(radians)+1)/2));
        line(p,{rect.left()+rect.width()*.04,y},{rect.left()+rect.width()*.235,y},mark,1.4);
        line(p,{rect.left()+rect.width()*.77,y},{rect.left()+rect.width()*.955,y},mark,1.4);
    }else if(d.id=="vibration-motor") {
        const auto disc=fraction(rect,.10,.035,.80,.285);const auto center=disc.center();
        p->setPen(QPen(QColor("#777d7f"),.8));p->setBrush(QColor("#464b4e"));p->drawEllipse(disc);
        const double radius=disc.width()*.24;
        const QPointF weight=center+QPointF(std::sin(radians)*radius,-std::cos(radians)*radius);
        p->setPen(QPen(QColor("#b3b8b9"),.7));p->setBrush(QColor("#8c9295"));p->drawEllipse(weight,disc.width()*.17,disc.width()*.17);
        p->setPen(Qt::NoPen);p->setBrush(QColor("#cbd1d1"));p->drawEllipse(center,disc.width()*.055,disc.width()*.055);
    }
}
void picturedControls(QPainter *p,const ComponentDefinition &d,const QJsonObject &values,bool light){
    for(const auto &control:ComponentInteraction::controls(d,values)){
        if(control.overlay)continue;
        const double unit=ComponentInteraction::fraction(control,values);const auto rect=control.rect;
        if(control.kind==ComponentControlKind::Knob){
            if(d.id=="potentiometer")continue; // Its complete vector knob already follows position.
            p->setPen(Qt::NoPen);p->setBrush(QColor("#c4cbcc"));p->drawEllipse(rect.adjusted(rect.width()*.15,rect.height()*.15,-rect.width()*.15,-rect.height()*.15));
            const double angle=qDegreesToRadians(unit*270-135),radius=qMin(rect.width(),rect.height())*.32;
            line(p,rect.center()+QPointF(std::sin(angle),-std::cos(angle))*radius*.55,rect.center()+QPointF(std::sin(angle),-std::cos(angle))*radius,QColor("#3b4b4c"),1.4);
        }else if(d.id.startsWith("dip-switch-")){
            const double width=rect.width()*.9,height=rect.height()*.9;
            const QRectF slot(rect.center()-QPointF(width*.5,height*.5),QSizeF(width,height));
            p->setPen(QPen(QColor("#185e88"),.35));p->setBrush(QColor("#43aad4"));p->drawRect(slot);
            const QRectF thumb(slot.left(),unit>.5?slot.top():slot.center().y(),slot.width(),slot.height()*.5);
            p->setBrush(QColor("#f4f5f3"));p->drawRect(thumb);
        }else if(d.id=="slide-switch"){
            const auto slot=rect.adjusted(rect.width()*.04,rect.height()*.12,-rect.width()*.04,-rect.height()*.12);
            p->setPen(QPen(QColor("#777f81"),.6));p->setBrush(QColor("#292e30"));p->drawRoundedRect(slot,1.5,1.5);
            const double width=slot.width()*.42;const QRectF thumb(slot.left()+unit*(slot.width()-width),slot.top()+.6,width,slot.height()-1.2);
            p->setPen(QPen(QColor("#949d9e"),.5));p->setBrush(QColor("#d4d9da"));p->drawRoundedRect(thumb,1,1);
        }else if(d.id=="multimeter"&&control.kind==ComponentControlKind::Choice){
            p->setPen(QPen(QColor("#8a6824"),.5));p->setBrush(unit>.5?QColor("#77c4a0"):QColor("#f7c62b"));p->drawEllipse(rect.adjusted(.2,.2,-.2,-.2));
            QFont font=p->font();font.setPixelSize(qMax(3,qRound(rect.height()*.63)));font.setBold(false);p->setFont(font);p->setPen(QColor("#394939"));
            const auto mode=control.choice.toString();p->drawText(rect,Qt::AlignCenter,mode=="voltage"?QStringLiteral("V"):mode=="current"?QStringLiteral("A"):QString(QChar(0x03a9)));
        }else if(control.parameter=="enabled"&&control.kind==ComponentControlKind::Toggle){
            p->setPen(Qt::NoPen);p->setBrush(unit>.5?QColor("#439568"):QColor("#747e7d"));p->drawRoundedRect(rect,rect.height()*.45,rect.height()*.45);
            p->setBrush(QColor("#d7dedd"));p->drawEllipse(QPointF(rect.left()+rect.height()*.5+unit*(rect.width()-rect.height()),rect.center().y()),rect.height()*.38,rect.height()*.38);
        }else if(unit>.5&&d.id!="switch"){
            p->setPen(QPen(QColor(light?"#126f4c":"#7ce8bc"),.85));p->setBrush(QColor(32,175,125,80));
            if(d.id=="ir-remote"||d.id=="button"||d.id=="multimeter")p->drawEllipse(rect.adjusted(.5,.5,-.5,-.5));
            else p->drawRoundedRect(rect.adjusted(.4,.4,-.4,-.4),1.3,1.3);
        }
    }
}
struct FailureGeometry {
    QPointF origin;
    double unit = 4;
    QRectF bounds;
};
FailureGeometry failureGeometry(const QString &id) {
    const auto body=ComponentAppearance::bounds(id);
    // Compact parts get a readable small fire; boards and modules get a local
    // burning area rather than a flame scaled to every centimetre of PCB.
    const double unit=qBound(4.,std::sqrt(qMax(1.,body.width()*body.height()))*.13,19.);
    const QPointF origin(body.center().x(),body.top()+body.height()*.50);
    return {origin,unit,QRectF(origin.x()-3.8*unit,origin.y()-8.5*unit,7.6*unit,9.7*unit)};
}
QPainterPath flameTongue(double width,double height,double lean,double curl) {
    // Two unequal cubic edges give a tapered, curling tongue. The lower edge
    // remains embedded in the hot area instead of forming an icon-like outline.
    QPainterPath path;
    path.moveTo(-width*.55,0);
    path.cubicTo(-width*.88,-height*.22,-width*.43+curl,-height*.56,lean,-height);
    path.cubicTo(lean+width*.34+curl*.25,-height*.73,width*.78,-height*.27,width*.55,0);
    path.cubicTo(width*.25,height*.10,-width*.28,height*.09,-width*.55,0);
    path.closeSubpath();return path;
}
struct FailureMasks {QPainterPath body,effect;QList<QPointF> contacts;};
const FailureMasks &failureMasks(const ComponentDefinition &definition) {
    // Catalog geometry is immutable. In particular, do not subtract hundreds
    // of breadboard contacts again on every animation frame.
    static QHash<QString,FailureMasks> cache;
    auto found=cache.constFind(definition.id);
    if(found!=cache.cend()&&found->contacts.size()==definition.pins.size()) {
        bool matches=true;
        for(int i=0;i<definition.pins.size()&&matches;++i)matches=found->contacts[i]==definition.pins[i].position;
        if(matches)return found.value();
    }
    QPainterPath contacts;
    QList<QPointF> positions;
    for(const auto &pin:definition.pins){contacts.addEllipse(pin.position,2.4,2.4);positions.append(pin.position);}
    QPainterPath effect;effect.addRect(failureGeometry(definition.id).bounds);
    return cache.insert(definition.id,{ComponentAppearance::shape(definition.id).subtracted(contacts),
                                       effect.subtracted(contacts),positions}).value();
}
void failedOutput(QPainter *p,const ComponentDefinition &d,const QRectF &rect,
                  const QJsonObject &values,bool light) {
    double time=values.value("_failureAnimationTime").toDouble();
    if(!std::isfinite(time)||time<0)time=0;
    time=std::fmod(time,120.);
    const auto geometry=failureGeometry(d.id);
    const double u=geometry.unit;
    const auto origin=geometry.origin;
    const auto &masks=failureMasks(d);
    p->save();p->setPen(Qt::NoPen);
    // Charring follows the actual component body. Metal contact tips and the
    // separate pin items stay legible, even while the small component burns.
    p->save();p->setClipPath(masks.body);
    p->fillRect(rect,QColor(31,25,22,75));
    QRadialGradient scorch(origin,u*1.8);
    scorch.setColorAt(0,QColor(20,15,13,220));
    scorch.setColorAt(.5,QColor(45,29,20,165));
    scorch.setColorAt(1,QColor(40,28,20,0));
    p->setBrush(scorch);p->drawEllipse(origin,u*1.8,u*1.3);p->restore();

    p->setClipPath(masks.effect,Qt::IntersectClip);
    p->translate(origin);
    // Translucent drifting smoke sits behind the flame and disperses as it
    // rises. It is deterministic in animation time, with no state in paint().
    for(int i=0;i<6;++i) {
        const double phase=std::fmod(time*.23+i*.173,1.);
        const double radius=u*(.27+phase*.72);
        const QPointF center(u*(.35*std::sin(time*.9+i*1.7)+phase*.65),-u*(2.3+phase*4.6));
        QRadialGradient smoke(center,radius);
        const int alpha=qRound((1-phase)*(light?35:45));
        smoke.setColorAt(0,light?QColor(87,75,66,alpha):QColor(167,151,131,alpha));
        smoke.setColorAt(.65,light?QColor(91,79,69,alpha/2):QColor(146,137,123,alpha/2));
        smoke.setColorAt(1,QColor(108,96,82,0));
        p->setBrush(smoke);p->drawEllipse(center,radius,radius*.85);
    }
    const double pulse=.91+.09*std::sin(time*8.2)+.035*std::sin(time*16.7+1.3);
    QRadialGradient glow(QPointF(0,-u*.48),u*2.7);
    glow.setColorAt(0,QColor(255,170,53,qRound(95*pulse)));
    glow.setColorAt(.45,QColor(255,111,29,qRound(65*pulse)));
    glow.setColorAt(1,QColor(255,77,20,0));
    p->setBrush(glow);p->drawEllipse(QPointF(0,-u*.48),u*2.7,u*1.35);
    // Smaller offset tongues overlap a taller central flame. Vary their tips,
    // widths and curls independently so the whole fire never simply pulses as
    // a scaled pictogram.
    for(int i=0;i<5;++i) {
        const double side=i-2.;
        const double local=time*(5.5+i*.38)+i*1.73;
        const double height=u*((i==2?4.20:3.02-.24*std::abs(side))+.32*std::sin(local)+.12*std::sin(local*1.91));
        const double width=u*(i==2?1.55:1.15)*(.97+.08*std::sin(local*.87));
        const double lean=u*(.30*std::sin(local*.61)+.10*side);
        const double curl=u*.28*std::sin(local*1.15+1);
        p->save();p->translate(side*u*.43,0);
        QLinearGradient outer(0,-height,0,u*.1);
        outer.setColorAt(0,QColor(255,65,19,15));
        outer.setColorAt(.13,QColor(241,73,19,205));
        outer.setColorAt(.44,QColor(255,123,20,238));
        outer.setColorAt(.79,QColor(255,194,53,245));
        outer.setColorAt(1,QColor(255,224,114,250));
        p->setBrush(outer);p->drawPath(flameTongue(width,height,lean,curl));
        QLinearGradient inner(0,-height*.72,0,u*.1);
        inner.setColorAt(0,QColor(255,202,66,0));
        inner.setColorAt(.28,QColor(255,201,55,220));
        inner.setColorAt(.76,QColor(255,235,142,245));
        inner.setColorAt(1,QColor(255,248,205,250));
        p->setBrush(inner);p->drawPath(flameTongue(width*.48,height*.72,lean*.48,-curl*.25));
        p->restore();
    }
    // Hot rising particles complete the effect without covering adjacent parts.
    for(int i=0;i<7;++i) {
        const double phase=std::fmod(time*(.36+i*.014)+i*.147,1.);
        const double x=u*((i%2?1:-1)*(.13+phase*.75)+.21*std::sin(time*2.1+i*1.8));
        const double y=-u*(.7+phase*5.9);
        const int alpha=qRound((1-phase)*210);
        const double radius=qMax(.16,u*(.025+.018*std::sin(i+time)));
        p->setBrush(QColor(255,205,104,alpha));p->drawEllipse(QPointF(x,y),radius,radius*1.8);
    }
    p->restore();
}
void runtimeDisplay(QPainter *p, const ComponentDefinition &d, const QJsonObject &values, const QRectF &rect, double state, bool light) {
    if (d.id == "lcd-16x2" || d.id == "lcd-16x2-i2c") {
        if (!values.contains("_displayText")) return;
        const QRectF screen = fraction(rect, d.id == "lcd-16x2" ? .09 : .085, .28, .82, .45);
        p->fillRect(screen, QColor("#152b31"));
        QFont font("monospace");font.setStyleHint(QFont::TypeWriter);font.setPixelSize(qMax(3, qFloor(screen.height() / 2.55)));
        p->setFont(font);p->setPen(QColor("#a9e1ce"));
        const QStringList lines = values.value("_displayText").toString().split('\n');
        for (int row = 0; row < 2; ++row)
            p->drawText(QRectF(screen.left() + 2, screen.top() + row * screen.height() / 2, screen.width() - 4, screen.height() / 2),
                        Qt::AlignLeft | Qt::AlignVCenter, lines.value(row).left(16));
    } else if (d.id == "seven-segment") {
        const QRectF screen = fraction(rect, .14, .16, .69, .68);
        p->fillRect(screen.adjusted(-1, -1, 2, 1), QColor("#252b2c"));
        segments(p, screen, qRound(state), QColor("#ff4b35"));
    } else if (d.id == "seven-segment-four") {
        const QRectF screen = fraction(rect, .025, .22, .95, .55);
        p->fillRect(screen, QColor("#252b2c"));
        for (int digit = 0; digit < 4; ++digit) {
            const auto box = fraction(screen, digit * .25 + .01, .03, .20, .94);
            segments(p, box, values.value(QStringLiteral("_digit%1").arg(digit)).toInt(), QColor("#ff4b35"));
        }
        if (values.value("_colon").toBool() || values.value("_colon").toDouble() > .5) {
            p->setPen(Qt::NoPen);p->setBrush(QColor("#ff4b35"));
            const double radius = screen.height() * .035;
            for (double y : {.35, .65}) p->drawEllipse(QPointF(screen.center().x(), screen.top()+screen.height()*y),radius,radius);
        }
    } else if(d.id == "stepper-28byj48" || d.id == "stepper-nema17") {
        const auto box=ComponentAppearance::readoutBounds(d.id);
        QString text=values.value("_displayText").toString();
        if(text.isEmpty())text=number(values.value("_shaftAngleDegrees").toDouble())+QChar(0x00b0);
        p->fillRect(box,light?QColor(236,242,238,235):QColor(19,32,42,235));
        QFont font=p->font();font.setPixelSize(8);p->setFont(font);
        p->setPen(light?QColor("#194033"):QColor("#cae2eb"));
        p->drawText(box,Qt::AlignCenter,text);
    } else if (d.id == "micro-servo" || QStringList{"dc-motor","gearmotor","encoder-motor","vibration-motor"}.contains(d.id) || d.id == "piezo") {
        QString text;
        if (d.id == "micro-servo") text = QString::number(state, 'f', 0) + QChar(0x00b0);
        else if (d.id == "piezo") text = number(state) + QStringLiteral(" Гц");
        else text = QString::number(state, 'f', 0) + QStringLiteral(" об/мин");
        const double height = qBound(8., rect.height() * .13, 13.);
        const double width=d.id=="micro-servo"?rect.width():qMax(65.,rect.width());
        const QRectF box(rect.center().x()-width/2, rect.top()-height-3, width, height);
        p->fillRect(box, light ? QColor(236, 242, 238, 230) : QColor(19, 32, 42, 230));
        QFont font = p->font();font.setPixelSize(qMax(4, qFloor(height * .72)));p->setFont(font);
        p->setPen(light ? QColor("#194033") : QColor("#cae2eb"));p->drawText(box, Qt::AlignCenter, text);
    }
}
void readout(QPainter *p,const ComponentDefinition &d,const QJsonObject &v,const QRectF &rect,double state){
    // User instrument artwork has a physical LCD window. Render the current
    // numerical value inside that window, not in a separate selection card.
    if(d.id!="multimeter"&&d.id!="ammeter"&&d.id!="voltage-source"&&d.id!="ac-source"&&d.id!="signal-generator")return;
    QRectF screen=ComponentAppearance::readoutBounds(d.id);
    screen=screen.intersected(rect);
    if(screen.isEmpty())return;
    const auto amperes=[](double value){
        if(std::abs(value)<1e-9)value=0;
        return value!=0&&std::abs(value)<1?number(value*1000)+" mA":number(value)+" A";
    };
    QString text;
    if(d.id=="ac-source")text=number(v.value("enabled").toBool(true)?v.value("rmsVoltage").toDouble(220):0)+" V~";
    else if(d.id=="voltage-source")text=number(v.value("_outputVolts").toDouble(v.value("enabled").toBool(true)?v.value("voltage").toDouble(5):0))+" V";
    else if(d.id=="signal-generator")text=number(v.value("frequency").toDouble(1))+" Hz";
    else if(d.id=="multimeter"&&v.value("_measurementInvalid").toDouble()>0)text=QStringLiteral("—");
    else if(d.id=="ammeter"||v.value("mode").toString()=="current")text=amperes(state);
    else if(v.value("mode").toString()=="resistance"){
        if(v.value("_measurementInvalid").toDouble()>0||!std::isfinite(state)||state<0)text=QStringLiteral("—");
        else if(v.value("_overrange").toDouble()>0)text=QStringLiteral("Обрыв");
        else if(state>=1e6)text=number(state/1e6)+QStringLiteral(" МОм");
        else if(state>=1e3)text=number(state/1e3)+QStringLiteral(" кОм");
        else text=number(state)+QStringLiteral(" Ом");
    }else text=number(state)+(v.value("mode").toString()=="rms"?" V~":" V");
    p->setPen(d.id=="voltage-source"&&!v.value("enabled").toBool(true)?QColor("#788683"):QColor("#233234"));
    QFont font=p->font();font.setPixelSize(qMax(5,qRound(screen.height()*.58)));font.setBold(false);p->setFont(font);p->drawText(screen,Qt::AlignCenter,text);
    if(d.id=="ac-source")
        p->drawText(screen.translated(0,rect.height()*.375),Qt::AlignCenter,QStringLiteral("50 Hz"));
    if(d.id=="voltage-source"){
        p->drawText(screen.translated(0,rect.height()*.375),Qt::AlignCenter,amperes(v.value("_currentAmperes").toDouble()));
        const bool enabled=v.value("enabled").toBool(true),limited=v.value("_currentLimited").toDouble()>0;
        for(int lamp=0;lamp<2;++lamp){
            const QPointF center(rect.left()+rect.width()*.902,rect.top()+rect.height()*(lamp?.46:.084));
            p->setPen(QPen(QColor("#969e99"),.45));p->setBrush(enabled&&(limited==(lamp==1))?(lamp?QColor("#e79a2d"):QColor("#39a96e")):QColor("#b4bdb9"));
            p->drawEllipse(center,rect.width()*.011,rect.width()*.011);
        }
    }
    if(d.id=="signal-generator"){
        p->drawText(screen.translated(0,rect.height()*.27),Qt::AlignCenter,number(v.value("amplitude").toDouble(2.5))+" V");
        p->drawText(screen.translated(0,rect.height()*.54),Qt::AlignCenter,number(v.value("offset").toDouble(2.5))+" V");
    }
}
}
QRectF componentFailureBounds(const QString &typeId) {
    return failureGeometry(typeId).bounds;
}
void drawComponent(QPainter *p,const ComponentDefinition *d,const QJsonObject &parameters,const QRectF &,bool light,double state,bool selected){
    if(!d)return;
    p->save();p->setRenderHint(QPainter::Antialiasing);p->setRenderHint(QPainter::SmoothPixmapTransform);
    QJsonObject values=d->defaults;for(auto it=parameters.begin();it!=parameters.end();++it)values[it.key()]=it.value();
    const double pose=d->id=="micro-servo"?values.value("_servoAngleDegrees").toDouble(state):
        (d->id=="stepper-28byj48"||d->id=="stepper-nema17")?values.value("_shaftAngleDegrees").toDouble(state):state;
    const QColor ink(light?"#23362f":"#d8e6ee"),metal("#8d969d");
    const auto rect=ComponentAppearance::bounds(d->id);
    if(ComponentAppearance::has(d->id)){
        QColor chosen(values.value("color").toString("#e44141"));if(!chosen.isValid())chosen=QColor("#e44141");
        // Preserve the solver's current reading and make low forward currents
        // visible on the coloured lens at the scale of the circuit view.
        const double emission = d->model == "led" && state > .01 ? std::sqrt(qMin(1., state)) : 0.;
        const QPointF lens(rect.center().x(), rect.top() + rect.height() * .34);
        if (emission > 0.) {
            const double radius = rect.width() * .85;
            QRadialGradient halo(lens, radius);
            QColor lightColor = chosen.lighter(135);
            lightColor.setAlphaF(emission * .64);
            halo.setColorAt(0., lightColor);
            lightColor.setAlpha(0);
            halo.setColorAt(1., lightColor);
            p->setPen(Qt::NoPen);
            p->setBrush(halo);
            p->drawEllipse(lens, radius, radius);
        }
        if(d->id=="micro-servo")drawServo(p,rect,pose);
        else p->drawImage(rect,d->id=="led"?coloredLed(chosen):ComponentAppearance::image(d->id));
        movingOutput(p,*d,values,rect);
        // Lead tips of radial parts may differ by a couple of source pixels.
        // Extend only those tiny metal ends to the shared insertion plane so
        // both electrical contacts have visible physical tips on the hole grid.
        p->setPen(QPen(metal,1.4,Qt::SolidLine,Qt::RoundCap));p->setBrush(Qt::NoBrush);
        p->drawPath(ComponentAppearance::leadExtensions(d->id,d->pins));
        if (emission > 0.) {
            QRadialGradient glow(lens, rect.width() * .45);
            QColor core(Qt::white), tint = chosen.lighter(160);
            core.setAlphaF(emission * .98);
            tint.setAlphaF(emission * .86);
            glow.setColorAt(0., core);
            glow.setColorAt(.48, tint);
            tint.setAlpha(0);
            glow.setColorAt(1., tint);
            p->setPen(Qt::NoPen);
            p->setBrush(glow);
            p->drawEllipse(lens, rect.width() * .45, rect.height() * .22);
        }
        if(d->id=="led-rgb"){
            const double red=qBound(0.,values.value("_r").toDouble(),1.),green=qBound(0.,values.value("_g").toDouble(),1.),blue=qBound(0.,values.value("_b").toDouble(),1.);
            if(red+green+blue>.001){
                QColor glow=QColor::fromRgbF(red,green,blue,.8);p->setPen(Qt::NoPen);p->setBrush(glow);
                p->drawEllipse(fraction(rect,.31,.07,.39,.40));
            }
        }
        if(d->id=="lamp"&&state>.001){
            QColor glow("#ffe68b");glow.setAlphaF(qBound(0.,state*.7,.7));p->setBrush(glow);p->setPen(Qt::NoPen);
            p->drawEllipse(fraction(rect,.10,.03,.82,.55));
        }
        if(d->id=="stepper-driver-uln2003") {
            for(int channel=0;channel<4;++channel) {
                const double active=values.value(QStringLiteral("_channel%1").arg(channel+1)).toDouble();
                if(active<.5)continue;
                const auto center=QPointF(rect.left()+rect.width()*.881,
                    rect.top()+rect.height()*(.211+channel*.15));
                p->setPen(QPen(QColor("#a0b99a"),.55));p->setBrush(QColor("#ed644f"));
                p->drawEllipse(center,rect.width()*.037,rect.width()*.037);
                p->setPen(Qt::NoPen);p->setBrush(QColor(255,224,156,180));
                p->drawEllipse(center-QPointF(1.2,1.2),rect.width()*.012,rect.width()*.012);
            }
        }
        picturedControls(p,*d,values,light);
        readout(p,*d,values,rect,state);
        runtimeDisplay(p,*d,values,rect,pose,light);
    }else if(d->id=="resistor")resistor(p,values.value("resistance").toDouble(1000));
    else if(d->id=="ground"){
        line(p,{0,0},{0,12},ink);for(int n=0;n<3;++n)line(p,{-9.+n*3.,12.+n*4.},{9.-n*3.,12.+n*4.},ink);
    }else if(d->id=="switch"){
        line(p,{0,0},{7,0},metal);line(p,{23,0},{30,0},metal);
        line(p,{7,0},values.value("closed").toBool()?QPointF(23,0):QPointF(22,-6),ink,2);
        p->setPen(QPen(ink,1));p->setBrush(light?QColor("#e5ece4"):QColor("#253747"));p->drawEllipse(QPointF(7,0),1.8,1.8);p->drawEllipse(QPointF(23,0),1.8,1.8);
    }else if(d->id=="potentiometer"){
        for(int x:{0,10,20})line(p,{double(x),0},{double(x),x==10?-9.:-13.},metal,2.2);
        p->setPen(QPen(QColor("#315a72"),1));p->setBrush(QColor("#377d9f"));p->drawEllipse(QPointF(10,-20),12,12);p->setBrush(QColor("#cbd3d6"));p->drawEllipse(QPointF(10,-20),8,8);
        const double a=(values.value("position").toDouble(.5)*270-135)*3.141592653589793/180.;line(p,{10,-20},{10+6*std::sin(a),-20-6*std::cos(a)},QColor("#344955"),1.8);
    }else if(d->model.startsWith("logic-")){
        p->setPen(QPen(light?QColor("#4f665c"):QColor("#a3bccc"),1));p->setBrush(light?QColor("#e4eadf"):QColor("#273d4e"));p->drawRoundedRect(QRectF(8,6,28,28),3,3);
        for(const auto &pin:d->pins){const auto xy=pin.position;QPointF edge=xy;if(pin.id=="A"||pin.id=="B")edge.setX(8);else if(pin.id=="Y")edge.setX(36);else if(pin.id=="VCC")edge.setY(6);else if(pin.id=="GND")edge.setY(34);line(p,xy,edge,metal);}
        const QString symbol=d->id=="logic-and"?"&":d->id=="logic-nand"?QStringLiteral("&¬"):d->id=="logic-or"?QStringLiteral("≥1"):d->id=="logic-nor"?QStringLiteral("≥1¬"):d->id=="logic-xor"?"=1":QStringLiteral("¬");
        QFont font=p->font();font.setPixelSize(10);font.setBold(true);p->setFont(font);p->setPen(ink);p->drawText(QRectF(8,6,28,28),Qt::AlignCenter,symbol);
    }
    if(values.value("_failed").toBool() || values.value("_failed").toDouble()>0)failedOutput(p,*d,rect,values,light);
    if(selected){
        // Only the actual opaque silhouette is outlined. No selection rectangle
        // or translucent area covers nearby parts and breadboard contacts.
        p->setBrush(Qt::NoBrush);p->setPen(QPen(QColor(light?"#0b8059":"#6ed6ff"),1.3));p->drawPath(ComponentAppearance::shape(d->id).united(ComponentAppearance::movingShape(d->id,pose)));
    }
    p->restore();
}
}}
