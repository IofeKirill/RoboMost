#pragma once
#include "ComponentCatalog.h"
#include <QImage>
#include <QPainterPath>
#include <QPixmap>
#include <QRectF>

namespace studio { namespace arduino {
// Exact user-supplied artwork. Geometry is expressed in circuit scene units;
// one 2.54 mm breadboard pitch is 10 units. Catalog pin IDs stay electrical IDs.
class ComponentAppearance {
public:
    static bool has(const QString &typeId);
    static QImage image(const QString &typeId);
    static QImage stationaryImage(const QString &typeId);
    static QImage movingImage(const QString &typeId);
    // The same manifest pivot is used for painting and mechanical hit geometry.
    static QPointF movingPivot(const QString &typeId);
    // Mechanical output at its actual pose, for selection and hit testing.
    static QPainterPath movingShape(const QString &typeId, double state);
    static QRectF bounds(const QString &typeId);
    // Includes space swept by moving output parts and the live readout.
    // Electrical pins and source artwork keep the body bounds above.
    static QRectF visualBounds(const QString &typeId);
    static QRectF readoutBounds(const QString &typeId);
    static QList<PinDefinition> pins(const QString &typeId);
    static QJsonObject defaults(const QString &typeId);
    static QPainterPath shape(const QString &typeId);
    // Visible metal extensions for leaded parts normalized to the hole grid.
    // This never changes the electrical contact locations.
    static QPainterPath leadExtensions(const QString &typeId, const QList<PinDefinition> &pins);
    static QPixmap thumbnail(const QString &typeId, const QSize &size = QSize(96, 72));
};
}}
