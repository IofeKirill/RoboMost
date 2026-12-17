#include "../app/ApplicationPaths.h"
#include "ComponentAppearance.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QPainterPathStroker>
#include <QPolygonF>
#include <QVector>
#include <QTransform>
#include <QtMath>
#include <cmath>

namespace studio { namespace arduino {
namespace {
struct Art { QJsonObject data; QString directory; QImage image; QPainterPath shape; bool shapeReady = false; };
QHash<QString, Art> &artwork() {
    static QHash<QString, Art> records = [] {
        QHash<QString, Art> result;
        QStringList paths{QDir(ApplicationPaths::dataDirectory()).filePath("resources/arduino/components"),
                          QDir::current().filePath("resources/arduino/components")};
#ifdef STUDIO_SOURCE_DIR
        paths.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/arduino/components");
#endif
        paths.append(QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()).filePath("../../resources/arduino/components"));
        for (const auto &path : paths) {
            QFile file(QDir(path).filePath("manifest.json"));
            if (!file.open(QIODevice::ReadOnly)) continue;
            const auto root = QJsonDocument::fromJson(file.readAll()).object();
            if (root.value("schemaVersion").toInt() != 1) continue;
            const auto components = root.value("components").toObject();
            for (auto it = components.begin(); it != components.end(); ++it) {
                Art art; art.data = it.value().toObject(); art.directory = path;
                const auto name = art.data.value("file").toString();
                if (!name.isEmpty() && QDir::isRelativePath(name) && !name.contains("..") && !name.contains('\\'))
                    art.image.load(QDir(path).filePath(name));
                result.insert(it.key(), art);
                if (it.key()=="voltage-source") result.insert("ac-source", art);
            }
            break;
        }
        return result;
    }();
    return records;
}
QRectF rectangle(const QJsonValue &value) {
    const auto a = value.toArray();
    return a.size() == 4 ? QRectF(a[0].toDouble(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble()) : QRectF();
}
QPainterPath fallbackShape(const QString &id) {
    QPainterPath body, leads;
    if (id == "resistor") {
        body.addRoundedRect(QRectF(14, -5, 22, 10), 3, 3);
        leads.moveTo(0, 0); leads.lineTo(14, 0); leads.moveTo(36, 0); leads.lineTo(50, 0);
    } else if (id == "potentiometer") {
        // Leave the three separate metal legs below the body. Their endpoints
        // deliberately retain the established electrical insertion coordinates.
        body.addEllipse(QPointF(10, -20), 12, 12);
        leads.moveTo(0, 0); leads.lineTo(0, -13); leads.moveTo(10, 0); leads.lineTo(10, -9); leads.moveTo(20, 0); leads.lineTo(20, -13);
    } else if (id == "switch") {
        body.addRoundedRect(QRectF(4, -5, 22, 10), 2, 2);
        leads.moveTo(0, 0); leads.lineTo(4, 0); leads.moveTo(26, 0); leads.lineTo(30, 0);
    } else if (id == "ground") {
        leads.moveTo(0, 0); leads.lineTo(0, 12);
        for (int n = 0; n < 3; ++n) { leads.moveTo(-9 + n * 3, 12 + n * 4); leads.lineTo(9 - n * 3, 12 + n * 4); }
    } else if (id.startsWith("logic-")) {
        body.addRoundedRect(QRectF(8, 6, 28, 28), 3, 3);
        leads.moveTo(0, 10); leads.lineTo(8, 10); if (id != "logic-not") { leads.moveTo(0, 30); leads.lineTo(8, 30); }
        leads.moveTo(36, 20); leads.lineTo(44, 20); leads.moveTo(14, 0); leads.lineTo(14, 6); leads.moveTo(30, 34); leads.lineTo(30, 40);
    }
    QPainterPathStroker pen; pen.setWidth(3.2); pen.setCapStyle(Qt::RoundCap);
    return body.united(pen.createStroke(leads));
}
QList<PinDefinition> fallbackPins(const QString &id) {
    if (id == "resistor") return {{"a", "1", {0, 0}}, {"b", "2", {50, 0}}};
    if (id == "ground") return {{"gnd", "GND", {0, 0}}};
    if (id == "switch") return {{"a", "1", {0, 0}}, {"b", "2", {30, 0}}};
    if (id == "potentiometer") return {{"a", "1", {0, 0}}, {"w", QStringLiteral("Движок"), {10, 0}}, {"b", "3", {20, 0}}};
    if (id.startsWith("logic-")) {
        QList<PinDefinition> result{{"A", "A", {0, 10}}, {"Y", "Y", {44, 20}}, {"VCC", "VCC", {14, 0}}, {"GND", "GND", {30, 40}}};
        if (id != "logic-not") result.insert(1, {"B", "B", {0, 30}});
        return result;
    }
    return {};
}

struct ServoLayers { QImage housing, horn; };
const ServoLayers &servoLayers() {
    static const ServoLayers layers = [] {
        ServoLayers result;
        const auto art = artwork().value("micro-servo");
        const auto load = [&](const QString &key) {
            const auto name = art.data.value(key).toString();
            if (name.isEmpty() || !QDir::isRelativePath(name) || name.contains("..") || name.contains('\\')) return QImage();
            return QImage(QDir(art.directory).filePath(name));
        };
        result.housing = load("stationaryFile");
        result.horn = load("movingFile");
        // The replacement technical artwork has explicit layers; no pixel-color
        // masks cut the cable, housing or perforated horn into fragments.
        if (result.housing.isNull()) result.housing = art.image;
        if (!result.horn.isNull() && result.horn.size() != result.housing.size()) result.horn = {};
        return result;
    }();
    return layers;
}
QPainterPath tracedSilhouette(const QImage &image, const QRectF &rect) {
    // Trace actual boundary edges instead of outlining one rectangle per image
    // scanline. Simplifying thousands of touching subpaths can leave horizontal
    // seams on Qt 6/Windows, which then get painted as selection stripes.
    const int width = image.width(), height = image.height();
    const double sx = rect.width() / width, sy = rect.height() / height;
    auto solid = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < width && y < height && qAlpha(image.pixel(x, y)) > 40;
    };
    auto key = [](int x, int y) { return (quint64(quint32(y)) << 32) | quint32(x); };
    // Direction order: right, down, left, up. The opaque area stays on the
    // right-hand side, so holes naturally receive the opposite winding.
    QHash<quint64, quint8> edges;
    auto add = [&](int x, int y, int direction) {
        const auto vertex = key(x, y);
        edges[vertex] = edges.value(vertex) | quint8(1 << direction);
    };
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) if (solid(x, y)) {
        if (!solid(x, y - 1)) add(x, y, 0);
        if (!solid(x + 1, y)) add(x + 1, y, 1);
        if (!solid(x, y + 1)) add(x + 1, y + 1, 2);
        if (!solid(x - 1, y)) add(x, y + 1, 3);
    }
    const int dx[] = {1, 0, -1, 0}, dy[] = {0, 1, 0, -1};
    QPainterPath path; path.setFillRule(Qt::WindingFill);
    while (!edges.isEmpty()) {
        const auto start = edges.constBegin().key();
        int x = int(quint32(start)), y = int(quint32(start >> 32));
        int incoming = -1;
        QPolygonF polygon;
        do {
            const auto vertex = key(x, y);
            const int available = edges.value(vertex);
            if (!available) break;
            int direction = -1;
            if (incoming < 0) {
                for (int d = 0; d < 4; ++d) if (available & (1 << d)) { direction = d; break; }
            } else {
                // At diagonal corner contacts keep contours separate by taking
                // the rightmost available turn, rather than crossing paths.
                for (int turn : {1, 0, 3, 2}) {
                    const int d = (incoming + turn) % 4;
                    if (available & (1 << d)) { direction = d; break; }
                }
            }
            if (direction < 0) break;
            if (incoming < 0 || direction != incoming)
                polygon.append({rect.left() + x * sx, rect.top() + y * sy});
            const int remaining = available & ~(1 << direction);
            if (remaining) edges[vertex] = quint8(remaining); else edges.remove(vertex);
            x += dx[direction]; y += dy[direction]; incoming = direction;
        } while (key(x, y) != start);
        if (polygon.size() >= 3) { path.addPolygon(polygon); path.closeSubpath(); }
    }
    return path;
}
}
bool ComponentAppearance::has(const QString &id) { return artwork().contains(id) && !artwork()[id].image.isNull(); }
QImage ComponentAppearance::image(const QString &id) { return artwork().value(id).image; }
QImage ComponentAppearance::stationaryImage(const QString &id) { return id=="micro-servo"?servoLayers().housing:image(id); }
QImage ComponentAppearance::movingImage(const QString &id) { return id=="micro-servo"?servoLayers().horn:QImage(); }
QPainterPath ComponentAppearance::movingShape(const QString &id,double state) {
    if(id == "stepper-28byj48" || id == "stepper-nema17") {
        const auto data=artwork().value(id).data;
        const auto center=data.value("shaftCenter").toArray();
        if(center.size()!=2)return {};
        const double radius=data.value("shaftRadius").toDouble();
        QPainterPath shaft;shaft.addEllipse(QPointF(center[0].toDouble(),center[1].toDouble()),radius,radius);
        return shaft;
    }
    if(id!="micro-servo")return {};
    const auto horn=movingImage(id);if(horn.isNull())return {};
    static const QPainterPath source=tracedSilhouette(horn,bounds(id));
    const QPointF pivot=movingPivot(id);
    QTransform transform;transform.translate(pivot.x(),pivot.y());transform.rotate(qBound(0.,state,180.)-90);transform.translate(-pivot.x(),-pivot.y());
    return transform.map(source);
}
QPointF ComponentAppearance::movingPivot(const QString &id) {
    const auto center=artwork().value(id).data.value("shaftCenter").toArray();
    return center.size()==2?QPointF(center[0].toDouble(),center[1].toDouble()):bounds(id).center();
}
QRectF ComponentAppearance::bounds(const QString &id) {
    if (artwork().contains(id)) return rectangle(artwork()[id].data.value("rect"));
    return fallbackShape(id).boundingRect().adjusted(-1, -1, 1, 1);
}
QRectF ComponentAppearance::visualBounds(const QString &id) {
    auto result = bounds(id);
    if (id == "micro-servo") {
        const auto pivot=movingPivot(id);
        const double radius=artwork().value(id).data.value("shaftRadius").toDouble();
        if(radius>0) result=result.united(QRectF(pivot-QPointF(radius,radius),QSizeF(radius*2,radius*2)));
    }
    if(id == "stepper-28byj48" || id == "stepper-nema17")
        result=result.united(readoutBounds(id));
    if (id == "micro-servo" || id == "dc-motor" || id == "gearmotor" || id == "encoder-motor" || id == "vibration-motor" || id == "piezo") {
        const auto body = bounds(id);
        const double height = qBound(8., body.height()*.13, 13.);
        const double width=id=="micro-servo"?body.width():qMax(65.,body.width());
        result = result.united(QRectF(body.center().x()-width/2, body.top()-height-3, width, height));
    }
    return result;
}
QList<PinDefinition> ComponentAppearance::pins(const QString &id) {
    if (!artwork().contains(id)) return fallbackPins(id);
    QList<PinDefinition> result;
    for (const auto &value : artwork()[id].data.value("pins").toArray()) {
        const auto pin = value.toObject(); const auto point = pin.value("position").toArray();
        if (point.size() == 2) result.append({pin.value("id").toString(), pin.value("label").toString(), {point[0].toDouble(), point[1].toDouble()}});
    }
    return result;
}
QRectF ComponentAppearance::readoutBounds(const QString &id) { return rectangle(artwork().value(id).data.value("readoutRect")); }
QJsonObject ComponentAppearance::defaults(const QString &id) { return artwork().value(id).data.value("topology").toObject(); }
QPainterPath ComponentAppearance::shape(const QString &id) {
    if (!has(id)) return fallbackShape(id);
    auto &art = artwork()[id];
    if (!art.shapeReady) {
        art.shape = tracedSilhouette(stationaryImage(id), bounds(id)); art.shapeReady = true;
    }
    return art.shape;
}
QPainterPath ComponentAppearance::leadExtensions(const QString &id, const QList<PinDefinition> &pins) {
    if (!has(id)) return {};
    const auto physicalLeads = artwork().value(id).data.value("terminalLeads").toArray();
    if (!physicalLeads.isEmpty()) {
        // Explicit, measured bare lead sections are attached to the pictured
        // legs/lugs. The endpoint always comes from the shared electrical pin,
        // so the visible tip, contact target and solver cannot drift apart.
        QPainterPath result;
        for (const auto &value : physicalLeads) {
            const auto lead = value.toObject();
            const auto pinId = lead.value("pin").toString();
            const auto points = lead.value("points").toArray();
            if (points.isEmpty()) continue;
            for (const auto &pin : pins) if (pin.id == pinId) {
                bool started = false;
                for (const auto &pointValue : points) {
                    const auto point = pointValue.toArray();
                    if (point.size() != 2) continue;
                    const QPointF position(point[0].toDouble(), point[1].toDouble());
                    if (!started) { result.moveTo(position); started = true; }
                    else result.lineTo(position);
                }
                if (started) result.lineTo(pin.position);
                break;
            }
        }
        return result;
    }
    if (id == "seven-segment" || id.startsWith("dip-switch-")) {
        // These supplied front-view pictures omit their underside terminals.
        // Show every catalog contact as a separate visible metal lead, without
        // stretching the picture to force the housing onto the hole grid.
        const auto rect = bounds(id); QPainterPath result;
        for (const auto &pin : pins) {
            const bool top = pin.position.y() < rect.center().y();
            const QPointF start(qBound(rect.left() + .7, pin.position.x(), rect.right() - .7),
                                top ? rect.top() + .5 : rect.bottom() - .5);
            result.moveTo(start); result.lineTo(pin.position);
        }
        return result;
    }
    const bool multiLeadPackage = id == "attiny-unspecified" || id == "gas-sensor";
    if ((!multiLeadPackage && pins.size() > 4) || pins.size() > 16 || id.startsWith("arduino-") || id.startsWith("breadboard-") ||
        id.startsWith("battery-") || id == "solar-cell" || id == "multimeter" || id == "ammeter" ||
        id == "ac-source" || id == "voltage-source" || id == "signal-generator" || id == "oscilloscope" ||
        id.startsWith("stepper-") || id.contains("motor") || id == "micro-servo" || id == "piezo" || id == "ultrasonic-three-pin") return {};
    QString cacheKey = id;
    for (const auto &pin : pins) cacheKey += '/' + pin.id + ':' + QString::number(pin.position.x(), 'g', 12) + ',' + QString::number(pin.position.y(), 'g', 12);
    static QHash<QString, QPainterPath> cache;
    if (cache.contains(cacheKey)) return cache.value(cacheKey);
    const auto image = ComponentAppearance::image(id);
    const auto rect = bounds(id);
    const double sx = rect.width() / image.width(), sy = rect.height() / image.height();
    QPainterPath result;
    for (const auto &pin : pins) {
        const int px = qRound((pin.position.x() - rect.left()) / sx), py = qRound((pin.position.y() - rect.top()) / sy);
        if (px >= 0 && py >= 0 && px < image.width() && py < image.height() && qAlpha(image.pixel(px, py)) > 100) continue;
        double best = 144.; QPointF nearest;
        const int rx = qCeil(12 / sx), ry = qCeil(12 / sy);
        for (int y = qMax(0, py - ry); y <= qMin(image.height() - 1, py + ry); ++y)
            for (int x = qMax(0, px - rx); x <= qMin(image.width() - 1, px + rx); ++x) {
                const auto pixel = image.pixel(x, y);
                const int low = qMin(qRed(pixel), qMin(qGreen(pixel), qBlue(pixel)));
                const int high = qMax(qRed(pixel), qMax(qGreen(pixel), qBlue(pixel)));
                if (qAlpha(pixel) <= 180 || high - low > 38 || high < 65 || low > 230) continue;
                const QPointF point(rect.left() + (x + .5) * sx, rect.top() + (y + .5) * sy);
                const QPointF delta = point - pin.position;
                const double distance = delta.x() * delta.x() + delta.y() * delta.y();
                if (distance < best) { best = distance; nearest = point; }
            }
        if (best > .4 && best < 144.) { result.moveTo(nearest); result.lineTo(pin.position); }
    }
    cache.insert(cacheKey, result); return result;
}
QPixmap ComponentAppearance::thumbnail(const QString &id, const QSize &size) {
    if (!has(id)) return {};
    return QPixmap::fromImage(image(id)).scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}
}}
