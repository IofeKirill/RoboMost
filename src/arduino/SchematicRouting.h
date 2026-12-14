#pragma once

#include <QHash>
#include <QPolygonF>
#include <QRectF>
#include <array>

namespace studio::arduino {
// Internal routing on a regular grid. The visible endpoints stay at their
// exact symbol positions even when a manually placed symbol is off grid.
class SchematicRouting {
public:
    struct Terminal {
        QPointF point;
        int direction;
    };
    struct Route {
        QList<QPolygonF> wires;
        QList<QPointF> junctions;
        int crossings = 0;
        int bends = 0;
    };

    explicit SchematicRouting(const QList<QRectF> &obstacles);
    void reserve(const Terminal &terminal, int net);
    void reserveWires(const QList<QPolygonF> &wires, int net);
    Route connect(const QList<Terminal> &terminals, int net);

private:
    struct Tracks {
        std::array<int, 2> nets{};
        unsigned mask = 0;
    };
    struct Exit {
        int net = 0;
        int direction = 0;
    };
    QHash<QPoint, QList<QRect>> m_obstacles;
    QHash<QPoint, unsigned> m_obstacleEdges;
    QList<QRectF> m_exactObstacles;
    QHash<QPoint, Exit> m_terminals;
    QHash<QPoint, Tracks> m_tracks;
    bool blocked(QPoint point) const;
    QList<QPoint> path(QPoint start, const QHash<QPoint, unsigned> &tree, int net) const;
};
}
