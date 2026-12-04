#pragma once
#include <QJsonObject>
#include <QPainterPath>
#include <QRectF>
#include <QString>
#include <QTransform>

namespace studio::ZMSensorArtwork {
// Exact rectangles from the extension's sensorArt table, converted cm -> mm.
// Keeping transparent canvas margins out of the target avoids changing the
// sensor's size or moving its mounting origin when artwork is replaced.
struct Sprite {
    QString resource;
    QRectF source, target;
    double rotation = 0;
};
inline Sprite sprite(const QJsonObject &sensor) {
    const auto kind = sensor.value("type").toString();
    if (kind == "light" || kind == "color")
        return {":/images/zm_device_light.png", {241,376,540,377}, {-20,-10,30,20}, 0};
    if (kind == "laser")
        return {":/images/zm_device_laser.png", {300,90,469,927}, {-10,-20,20,30}, -90};
    if (kind == "sonar" || kind == "ultrasonic")
        return {":/images/zm_device_sonar.png", {94,112,866,765}, {-30,-25,60,50}, -90};
    if (kind == "led")
        return {":/images/zm_device_led.png", {254,196,571,798}, {-10,-10,20,30}, 90};
    if (kind == "touch")
        return {":/images/zm_device_touch.png", {563,329,856,408}, {-15,-10,32.1,20}, 0};
    if (kind == "ir")
        return {":/images/zm_device_ir.png", {139,331,802,408}, {-15,-10,30,20}, 0};
    if (kind == "gyro")
        return {":/images/zm_device_gyro.png", {261,46,511,1014}, {-10,-15,20,30}, 90};
    if (kind == "line")
        return {":/images/zm_device_line.png", {74,550,1772,149}, {-65,-5,130,10}, 90};
    if (kind == "eye")
        return {":/images/zm_device_eye.png", {123,122,817,818}, {-20,-20,40,40}, 0};
    return {{}, {}, {-15,-15,30,30}, 0};
}
inline QPainterPath bodyPath(const QJsonObject &sensor) {
    const auto spec = sprite(sensor);
    QPainterPath p;
    p.addRect(spec.target);
    QTransform t;
    t.rotate(spec.rotation);
    return t.map(p);
}
inline QRectF bodyRect(const QJsonObject &sensor) {
    return bodyPath(sensor).boundingRect();
}
} // namespace studio::ZMSensorArtwork
