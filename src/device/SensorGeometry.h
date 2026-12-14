#pragma once

#include <QJsonObject>
#include <QPointF>
#include <QPainterPath>
#include <QRectF>
#include <QString>

namespace studio {
namespace SensorGeometry {

constexpr double moduleMm = 8.0;

// Artwork and body use the same sensor-local frame: +X forward, +Y right.
// The sensor's x/y mounting point is its optical/acoustic origin; the touch
// contact probe is at the front plunger, as returned by sensingOrigin().
struct SpriteSpec {
    QString resourcePath;
    QRectF artworkRect;
    double artworkRotation = 0;
    QRectF sourceRect;
};

// The measured case dimensions are kept independently of the projection used
// on the field. A downward colour sensor shows its front face; a forward
// sensor shows its longitudinal 39.5 mm case, not the 31.25 mm case height.
struct PhysicalSize {
    double widthMm = 24;
    double caseHeightMm = 21.65;
    double totalHeightMm = 31.25;
    double lengthMm = 39.5;
};

QString kind(const QJsonObject &sensor);
PhysicalSize physicalSize(const QJsonObject &sensor);
SpriteSpec sprite(const QJsonObject &sensor);
QRectF bodyRect(const QJsonObject &sensor);
QPainterPath bodyPath(const QJsonObject &sensor);
QPainterPath mountedBody(const QJsonObject &sensor);
double mountAngle(const QJsonObject &sensor);
double rangeHalfAngle(const QJsonObject &sensor);
QPointF sensingOrigin(const QJsonObject &sensor);
int heightModules(const QJsonObject &sensor);
double heightMm(const QJsonObject &sensor);
QString direction(const QJsonObject &sensor);
double footprintRadius(const QJsonObject &sensor);
double sensitivity(const QJsonObject &sensor);

} // namespace SensorGeometry
} // namespace studio
