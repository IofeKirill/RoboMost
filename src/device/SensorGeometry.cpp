#include "SensorGeometry.h"
#include "SensorCatalog.h"
#include "../app/VexIQ.h"
#include "../sim/ZMSensorArtwork.h"
#include <QTransform>
#include <algorithm>
#include <cmath>

namespace studio {
namespace SensorGeometry {

QString kind(const QJsonObject &sensor) {
    if (sensor.value("platform") == "vex" && VexIQ::sensorDevice(sensor) == "distance") return "laser";
    auto type = SensorCatalog::normaliseType(sensor.value("type").toString());
    if (type == "light" || type == "nxt_light" || type == "nxt_color")
        return "color";
    if (type == "nxt_ultrasonic")
        return "ultrasonic";
    if (type == "nxt_touch")
        return "touch";
    return type;
}

PhysicalSize physicalSize(const QJsonObject &sensor) {
    if (sensor.value("platform")=="vex") {
        const auto dimensions=VexIQ::hardware(VexIQ::sensorDevice(sensor)).value("size").toArray();
        return dimensions.size()==2 ? PhysicalSize{dimensions.at(0).toDouble(26),0,0,dimensions.at(1).toDouble(26)}
                                    : PhysicalSize{26,0,0,26};
    }
    if (sensor.value("platform").toString() == "zmrobo") {
        const auto r = ZMSensorArtwork::bodyRect(sensor);
        return {r.height(), 0, 0, r.width()};
    }
    if (sensor.value("controller").toString() == "SPIKE") {
        const auto s = sprite(sensor);
        QTransform rotation; rotation.rotate(s.artworkRotation);
        const auto r = rotation.mapRect(s.artworkRect);
        return {r.height(), 0, 0, r.width()};
    }
    const auto type = kind(sensor);
    if (type == "ultrasonic" || type == "ir")
        // Only the two plan dimensions were measured for the distance cases.
        return {55.3, 0, 0, 47.2};
    return {};
}

SpriteSpec sprite(const QJsonObject &sensor) {
    if (sensor.value("platform")=="vex") {
        const auto device = VexIQ::sensorDevice(sensor);
        const auto artwork = VexIQ::fieldArtwork().value("sensors").toObject().value(device).toObject()
            .value(direction(sensor)).toObject();
        if (!artwork.isEmpty())
            return {QStringLiteral(":/vex/field/") + artwork.value("image").toString(),
                    VexIQ::artworkRect(artwork), 0, {}};
        const auto dimensions=physicalSize(sensor);
        return {QStringLiteral(":/vex/device/%1.png").arg(device),
                {-dimensions.lengthMm/2,-dimensions.widthMm/2,dimensions.lengthMm,dimensions.widthMm},0,{}};
    }
    if (sensor.value("platform").toString() == "zmrobo") {
        const auto s = ZMSensorArtwork::sprite(sensor);
        return {s.resource, s.target, s.rotation, s.source};
    }
    const auto type = kind(sensor);
    if (sensor.value("controller").toString() == "SPIKE") {
        if (type == "color")
            return {direction(sensor) == "down" ? ":/images/spike_sensor_color_down.png"
                                                 : ":/images/spike_sensor_color_forward.png",
                     direction(sensor) == "down" ? QRectF(-12,-12,24,24) : QRectF(0,-12,40,24),
                     180., {}};
        if (type == "ultrasonic")
            return {":/images/spike_sensor_distance.png", {-28,0,56,32}, 90, {}};
        if (type == "touch")
            return {{}, {-24,-12,24,24}, 0, {}};
    }
    const auto size = physicalSize(sensor);
    SpriteSpec result{SensorCatalog::imagePath(sensor.value("type").toString(), direction(sensor)),
                      QRectF(-size.lengthMm / 2, -size.widthMm / 2, size.lengthMm, size.widthMm), 0, {}};
    if (type == "color") {
        const bool down = direction(sensor) == "down";
        result.artworkRotation = down ? 180 : 0;
        result.artworkRect = down ? QRectF(-10, -12, size.totalHeightMm, size.widthMm)
                                  : QRectF(-size.lengthMm, -12, size.lengthMm, size.widthMm);
    } else if (type == "ultrasonic" || type == "ir" || type == "touch")
        result.artworkRect = QRectF(-size.lengthMm, -size.widthMm / 2, size.lengthMm, size.widthMm);
    return result;
}

QRectF bodyRect(const QJsonObject &sensor) {
    return bodyPath(sensor).boundingRect();
}

QPainterPath bodyPath(const QJsonObject &sensor) {
    if (sensor.value("platform")=="vex") {
        QPainterPath body;
        body.addRect(sprite(sensor).artworkRect);
        return body;
    }
    if (sensor.value("platform").toString() == "zmrobo")
        return ZMSensorArtwork::bodyPath(sensor);
    if (sensor.value("controller").toString() == "SPIKE") {
        const auto s = sprite(sensor);
        QPainterPath body;
        body.addRect(s.artworkRect);
        QTransform rotation; rotation.rotate(s.artworkRotation);
        return rotation.map(body);
    }
    QPainterPath body;
    body.setFillRule(Qt::WindingFill);
    if (kind(sensor) == "color" && direction(sensor) == "down") {
        // The connector is a narrow tab behind the 24 x 21.65 mm face. Its
        // empty corners must stay empty for placement and size constraints.
        body.addRect(QRectF(-11.65, -12, 21.65, 24));
        body.addRect(QRectF(-21.25, -4, 9.6, 8));
    } else
        body.addRect(sprite(sensor).artworkRect);
    return body;
}

QPainterPath mountedBody(const QJsonObject &sensor) {
    const auto body = bodyPath(sensor);
    QTransform mount;
    mount.translate(sensor.value("x").toDouble(), sensor.value("y").toDouble());
    mount.rotate(mountAngle(sensor));
    return mount.map(body);
}

double mountAngle(const QJsonObject &sensor) {
    return sensor.value("angle").toDouble();
}

double rangeHalfAngle(const QJsonObject &sensor) {
    return kind(sensor) == "ultrasonic" ? 15.0 : 0.0;
}

QPointF sensingOrigin(const QJsonObject &sensor) {
    if (kind(sensor) == "touch")
        return {bodyRect(sensor).right(), 0};
    return {};
}

int heightModules(const QJsonObject &sensor) {
    if (sensor.contains("heightModules"))
        return std::max(1, std::min(5, sensor.value("heightModules").toInt(1)));
    const double module = sensor.value("platform").toString() == "zmrobo" ? 10 : moduleMm;
    const double legacy = sensor.value("height").toDouble(module);
    if (!std::isfinite(legacy))
        return 1;
    return int(std::max(1.0, std::min(5.0, std::round(legacy / module))));
}

double heightMm(const QJsonObject &sensor) {
    if (sensor.value("platform") == "vex" && sensor.value("height").isDouble())
        return std::max(0., sensor.value("height").toDouble());
    return heightModules(sensor) * (sensor.value("platform").toString() == "zmrobo" ? 10 : moduleMm);
}

QString direction(const QJsonObject &sensor) {
    return sensor.value("direction").toString() == "forward" ? "forward" : "down";
}

double footprintRadius(const QJsonObject &sensor) {
    return heightMm(sensor);
}

double sensitivity(const QJsonObject &sensor) {
    return (6 - heightModules(sensor)) / 5.0;
}

} // namespace SensorGeometry
} // namespace studio
