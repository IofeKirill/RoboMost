#pragma once

#include "SchematicDocument.h"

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
    QRectF bounds() const { return m_bounds; }
    void paint(QPainter &painter, const QColor &ink, const QColor &accent,
               const QString &selectedNet = {}) const;
    Anchor pinAt(QPointF point, double radius) const;
    QString partAt(QPointF point) const;
    QString netAt(QPointF point, double radius) const;
    QString netFor(const PinRef &pin) const;
    QPointF anchor(const PinRef &pin) const;
    bool exportSvg(const QString &path, QString *error = nullptr) const;
    bool exportPdf(const QString &path, QString *error = nullptr) const;

private:
    struct Stroke {
        QPainterPath path;
        QString net;
        bool filled = false;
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
    void stroke(const QPainterPath &path, const QString &net = {}, bool filled = false);
    void line(QPointF a, QPointF b, const QString &net = {});
    void label(QPointF baseline, const QString &text, int pixels, const QString &net = {});
    void labelRoute(const QString &text, const QString &net, const QList<QPolygonF> &wires,
                    QList<QRectF> &obstacles);
    void drawPart(const SchematicPart &part);
};
}
