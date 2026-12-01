#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QPainterPath>
#include <QPainterPathStroker>

namespace studio::FieldGeometry {
inline bool isCurve(const QString &type) { return type == "curve" || type == "curvedWall"; }
inline QPointF point(const QJsonValue &v) {
    const auto a = v.toArray();
    return {a[0].toDouble(), a[1].toDouble()};
}
// The cubic centerline and its round solid stroke are shared by editor, physics,
// picking and sensors. Scene distances and thickness are millimetres.
inline QPainterPath curvePath(const QJsonObject &o) {
    QPainterPath p;
    const auto a = o["points"].toArray();
    if (a.size() == 4) {
        p.moveTo(point(a[0]));
        p.cubicTo(point(a[1]), point(a[2]), point(a[3]));
    } else {
        const double x = o["x"].toDouble(), y = o["y"].toDouble();
        const double x2 = o["x2"].toDouble(), y2 = o["y2"].toDouble();
        p.moveTo(x, y);
        p.cubicTo(o["cx1"].toDouble(x + 100), o["cy1"].toDouble(y - 100),
                  o["cx2"].toDouble(x2 - 100), o["cy2"].toDouble(y2 + 100), x2, y2);
    }
    return p;
}
inline QPainterPath curvedWallSolid(const QJsonObject &o) {
    QPainterPathStroker s;
    s.setWidth(o["strokeWidth"].toDouble(o["width"].toDouble(20)));
    s.setCapStyle(Qt::RoundCap);
    s.setJoinStyle(Qt::RoundJoin);
    return s.createStroke(curvePath(o));
}
} // namespace studio::FieldGeometry
