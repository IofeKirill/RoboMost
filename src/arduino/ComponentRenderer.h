#pragma once
#include <QJsonObject>
#include <QRectF>
#include <QString>

class QPainter;
namespace studio { namespace arduino {
struct ComponentDefinition;
// Additional drawable area for the burning effect. It never changes the
// component's physical body, electrical contact positions or hit shape.
QRectF componentFailureBounds(const QString &typeId);
// Draws the body, identification and leads. Interactive contacts remain the
// workspace's own child items at the unmodified catalog coordinates.
void drawComponent(QPainter *painter, const ComponentDefinition *definition,
                   const QJsonObject &parameters, const QRectF &bounds,
                   bool light, double state, bool selected);
}}
