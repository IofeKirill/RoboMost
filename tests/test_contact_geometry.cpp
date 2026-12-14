#include "arduino/ComponentAppearance.h"
#include "arduino/ComponentCatalog.h"
#include "arduino/ComponentRenderer.h"
#include "arduino/CircuitDocument.h"
#include <QApplication>
#include <QImage>
#include <QLineF>
#include <QPainter>
#include <QtMath>
#include <cstdio>

using namespace studio::arduino;

namespace {
int failures = 0;
void check(bool condition, const QString &message) {
    if (!condition) { ++failures; std::fprintf(stderr, "FAIL: %s\n", qPrintable(message)); }
}
QPointF position(const QString &type, const QString &pin) {
    const auto *definition = ComponentCatalog::find(type);
    if (definition) for (const auto &contact : definition->pins) if (contact.id == pin) return contact.position;
    check(false, type + ':' + pin + QStringLiteral(" contact missing"));
    return {};
}
void expected(const QString &type, const QString &pin, double x, double y) {
    check(QLineF(position(type, pin), {x,y}).length() < 1e-5,
          type + ':' + pin + QStringLiteral(" must coincide with its visible physical terminal"));
}
bool visibleNear(const QImage &image, const QPoint &center) {
    // Two scene units at 4 px/unit includes the metal ring of a hollow socket.
    // No electrical dots or selection overlay are present in this render.
    for (int dy=-8;dy<=8;++dy) for (int dx=-8;dx<=8;++dx) {
        const QPoint at = center + QPoint(dx,dy);
        if (dx*dx+dy*dy<=64 && image.rect().contains(at) && qAlpha(image.pixel(at))>100) return true;
    }
    return false;
}
void inspect(const ComponentDefinition &definition) {
    auto bounds = ComponentAppearance::visualBounds(definition.id);
    for (const auto &pin : definition.pins)
        bounds = bounds.united(QRectF(pin.position-QPointF(4,4), QSizeF(8,8)));
    bounds = bounds.adjusted(-4,-4,4,4);
    constexpr double scale = 4;
    QImage image(qCeil(bounds.width()*scale)+1, qCeil(bounds.height()*scale)+1, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    { QPainter painter(&image); painter.setRenderHint(QPainter::Antialiasing);
      painter.scale(scale,scale); painter.translate(-bounds.left(),-bounds.top());
      drawComponent(&painter, &definition, definition.defaults, bounds, false, 0, false); }
    CircuitDocument document;
    CircuitComponent component; component.id="part"; component.typeId=definition.id; component.position={137,219};
    document.components.append(component);
    for (const auto &pin : definition.pins) {
        const QPoint at(qRound((pin.position.x()-bounds.left())*scale),qRound((pin.position.y()-bounds.top())*scale));
        check(visibleNear(image,at), definition.id + ':' + pin.id + QStringLiteral(" is detached from all visible artwork and metal leads"));
        for (int rotation : {0,90,180,270}) {
            document.components[0].rotation=rotation;
            const double x=pin.position.x(), y=pin.position.y();
            const QPointF rotated = rotation==0?QPointF(x,y):rotation==90?QPointF(-y,x):rotation==180?QPointF(-x,-y):QPointF(y,-x);
            check(QLineF(document.pinPosition({"part",pin.id}),component.position+rotated).length()<1e-5,
                  definition.id + ':' + pin.id + QStringLiteral(" wire anchor must rotate with the actual contact"));
        }
    }
}
}

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    int parts=0,pins=0;
    for (const auto &definition : ComponentCatalog::all()) if (definition.catalogVisible && definition.implemented) {
        ++parts; pins+=definition.pins.size(); inspect(definition);
    }
    check(parts==102,QStringLiteral("Audit must cover every one of the 102 visible component types"));
    check(pins==2270,QStringLiteral("Audit must cover all 2270 electrical contacts, including the sixth LU relay terminal"));
    expected("transistor-pnp","E",3,40); expected("transistor-pnp","B",13,40); expected("transistor-pnp","C",23,40);
    expected("mosfet-p","S",3,40); expected("mosfet-p","G",13,40); expected("mosfet-p","D",23,40);
    expected("regulator-3v3","GND",4.347826,40); expected("regulator-3v3","OUT",14.347826,40); expected("regulator-3v3","IN",24.347826,40);
    expected("ultrasonic-three-pin","GND",100.25,125.25); expected("ultrasonic-three-pin","VCC",110.25,125.25); expected("ultrasonic-three-pin","SIG",120.25,125.25);
    const auto pingImage=ComponentAppearance::image("ultrasonic-three-pin");
    const auto pingBounds=ComponentAppearance::bounds("ultrasonic-three-pin");
    check(qAbs(pingBounds.width()/pingBounds.height()-double(pingImage.width())/pingImage.height())<1e-6,
          QStringLiteral("PING artwork scale must remain uniform while its actual 12 px lead pitch becomes 10 scene units"));
    for (const auto &type : {"transistor-pnp","mosfet-p","regulator-3v3","ultrasonic-three-pin"}) {
        const auto *definition=ComponentCatalog::find(type); check(definition && definition->insertable,QString::fromLatin1(type)+QStringLiteral(" must retain breadboard insertion"));
        if (!definition) continue;
        const auto first=definition->pins.first().position;
        for(const auto &pin:definition->pins) check(qAbs((pin.position.x()-first.x())/10-qRound((pin.position.x()-first.x())/10))<1e-6,
            QString::fromLatin1(type)+QStringLiteral(" physical lead pitch must fit the breadboard grid"));
    }
    expected("relay-spdt","coil1",17.5,7); expected("relay-spdt","coil2",17.5,37);
    expected("relay-spdt","NC",7,7); expected("relay-spdt","NO",7,37);
    expected("relay-spdt","COM",58.5,7); expected("relay-spdt","COM2",58.5,37);
    expected("relay-dpdt","NO1",5.5,5.5); expected("relay-dpdt","NC1",26.5,5.5); expected("relay-dpdt","COM1",47,5.5); expected("relay-dpdt","coil1",77.5,5.5);
    expected("relay-dpdt","NO2",5.5,36); expected("relay-dpdt","NC2",26.5,36); expected("relay-dpdt","COM2",47,36); expected("relay-dpdt","coil2",77.5,36);
    std::printf("Contact geometry: %d types, %d contacts, %d failures\n",parts,pins,failures);
    return failures?1:0;
}
