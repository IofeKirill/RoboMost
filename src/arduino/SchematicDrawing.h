#pragma once

#include "SchematicDocument.h"

#include <QColor>
#include <QHash>
#include <QPainterPath>
#include <QRectF>

class QPainter;

namespace studio::arduino {
class SchematicDrawing {
public:
    explicit SchematicDrawing(const SchematicDocument &document);
    struct Anchor {
        PinRef pin;
        QPointF point;
        int direction;
    };
    struct RouteHit {
        QString net;
        int index = -1;
        QPointF point;
    };
    QRectF bounds() const { return m_bounds; }
    void paint(QPainter &painter, const QColor &ink, const QColor &accent,
               const QString &selectedNet = {}) const;
    Anchor pinAt(QPointF point, double radius) const;
    QString partAt(QPointF point) const;
    QString netAt(QPointF point, double radius) const;
    QString netFor(const PinRef &pin) const;
    QPointF anchor(const PinRef &pin) const;
    SchematicRoute routeFor(const QString &net) const { return m_routes.value(net); }
    RouteHit routePointAt(QPointF point, double radius, const QString &net) const;
    RouteHit routeSegmentAt(QPointF point, double radius, const QString &preferredNet = {}) const;
    bool exportSvg(const QString &path, QString *error = nullptr) const;
    bool exportPdf(const QString &path, QString *error = nullptr) const;

private:
    struct Stroke {
        QPainterPath path;
        QString net;
        bool filled = false;
        QColor fillColor;
    };
    struct Label {
        QPointF point;
        QString text;
        int pixels;
        QString net;
    };
    QRectF m_bounds;
    QString m_title;
    QList<Stroke> m_strokes;
    QList<Label> m_labels;
    QHash<QString, Anchor> m_anchors;
    QList<QPair<QString, QRectF>> m_parts;
    QHash<QString, QString> m_pinNets;
    QHash<QString, SchematicRoute> m_routes;
    SchematicRoute resolveRoute(const SchematicRoute &stored) const;
    void stroke(const QPainterPath &path, const QString &net = {}, bool filled = false, const QColor &fillColor = {});
    void line(QPointF a, QPointF b, const QString &net = {});
    void label(QPointF baseline, const QString &text, int pixels, const QString &net = {});
    void labelRoute(const QString &text, const QString &net, const QList<QPolygonF> &wires,
                    QList<QRectF> &obstacles);
    bool markGround(const QString &text, const QString &net, const QList<QPolygonF> &wires,
                    QList<QRectF> &obstacles);
    void drawPart(const SchematicPart &part);
};
}
