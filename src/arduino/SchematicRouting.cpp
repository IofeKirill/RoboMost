#include "SchematicRouting.h"

#include <QtMath>
#include <algorithm>
#include <limits>
#include <queue>
#include <tuple>

namespace studio::arduino {
namespace {
constexpr int Grid = 12;
constexpr int TileSize = 16;
constexpr int NoDirection = 4;
constexpr int StepCost = 10;
constexpr int BendCost = 30;
constexpr int CrossingCost = 160;
const std::array<QPoint, 4> Directions{QPoint(1, 0), QPoint(0, 1), QPoint(-1, 0), QPoint(0, -1)};

int opposite(int direction) { return (direction + 2) % 4; }
unsigned bit(int direction) { return 1U << direction; }
unsigned axisMask(int axis) { return bit(axis) | bit(opposite(axis)); }
QPoint tile(QPoint point) {
    const auto index = [](int position) { return (position < 0 ? position - TileSize + 1 : position) / TileSize; };
    return {index(point.x()), index(point.y())};
}

QPoint exitPoint(const SchematicRouting::Terminal &terminal) {
    const auto outside = (terminal.point.x() + terminal.direction * 3) / Grid;
    return {terminal.direction < 0 ? qFloor(outside) : qCeil(outside), qRound(terminal.point.y() / Grid)};
}

using State = QPair<QPoint, int>;
}

SchematicRouting::SchematicRouting(const QList<QRectF> &obstacles) : m_exactObstacles(obstacles) {
    for (const auto &rect : obstacles) {
        const QPoint from(qCeil(rect.left() / Grid), qCeil(rect.top() / Grid));
        const QPoint to(qFloor(rect.right() / Grid), qFloor(rect.bottom() / Grid));
        // A narrow label can fall between grid points while still blocking
        // the line between them.
        if (from.x() > to.x()) {
            for (int y = from.y(); y <= to.y(); ++y) {
                m_obstacleEdges[{to.x(), y}] |= bit(0);
                m_obstacleEdges[{from.x(), y}] |= bit(2);
            }
            continue;
        }
        if (from.y() > to.y()) {
            for (int x = from.x(); x <= to.x(); ++x) {
                m_obstacleEdges[{x, to.y()}] |= bit(1);
                m_obstacleEdges[{x, from.y()}] |= bit(3);
            }
            continue;
        }
        const QRect bounds(from, to);
        const auto first = tile(from), last = tile(to);
        for (int y = first.y(); y <= last.y(); ++y)
            for (int x = first.x(); x <= last.x(); ++x)
                m_obstacles[QPoint(x, y)].append(bounds);
    }
}

bool SchematicRouting::blocked(QPoint point) const {
    const auto it = m_obstacles.constFind(tile(point));
    return it != m_obstacles.cend() &&
        std::any_of(it->cbegin(), it->cend(), [point](const auto &rect) { return rect.contains(point); });
}

void SchematicRouting::reserve(const Terminal &terminal, int net) {
    auto &existing = m_terminals[exitPoint(terminal)];
    if (!existing.net) existing = {net, terminal.direction};
    else if (existing.net != net) existing = {-1, 0};
    else if (existing.direction != terminal.direction) existing.direction = 0;
}

void SchematicRouting::reserveWires(const QList<QPolygonF> &wires, int net) {
    const auto toGrid = [](QPointF p) { return QPoint(qRound(p.x() / Grid), qRound(p.y() / Grid)); };
    for (const auto &wire : wires) for (qsizetype i = 1; i < wire.size(); ++i) {
        const auto start = toGrid(wire[i - 1]), end = toGrid(wire[i]);
        const auto delta = end - start;
        const int length = delta.manhattanLength();
        if (!length || length > 48000 || (delta.x() && delta.y())) continue;
        const int direction = delta.x() > 0 ? 0 : delta.y() > 0 ? 1 : delta.x() < 0 ? 2 : 3;
        const int axis = direction % 2;
        for (int step = 0; step <= length; ++step) {
            auto &track = m_tracks[start + Directions[direction] * step];
            track.nets[axis] = net;
            if (step > 0) track.mask |= bit(opposite(direction));
            if (step < length) track.mask |= bit(direction);
        }
    }
}

QList<QPoint> SchematicRouting::path(QPoint start, const QHash<QPoint, unsigned> &tree, int net) const {
    if (blocked(start) || m_terminals.value(start).net != net) return {};
    auto target = tree.cend();
    int bestDistance = std::numeric_limits<int>::max();
    QRect treeBounds;
    for (auto it = tree.cbegin(); it != tree.cend(); ++it) {
        if (m_tracks.contains(it.key())) continue;
        treeBounds |= QRect(it.key(), QSize(1, 1));
        const auto distance = (it.key() - start).manhattanLength();
        if (target == tree.cend() || distance < bestDistance || (distance == bestDistance &&
            std::pair(it.key().y(), it.key().x()) < std::pair(target.key().y(), target.key().x()))) {
            target = it;
            bestDistance = distance;
        }
    }
    if (target == tree.cend()) return {};
    const auto goal = target.key();
    if (start == goal) return {start};

    struct QueueEntry {
        State state;
        int cost;
        int estimate;
        int order;
        bool operator<(const QueueEntry &other) const {
            return std::tuple(cost + estimate, estimate, order) >
                   std::tuple(other.cost + other.estimate, other.estimate, other.order);
        }
    };
    struct Visit { State previous; int cost; int crossings; };
    struct Path { QList<QPoint> points; int cost; int crossings; };
    const int terminalHeading = m_terminals.value(start).direction;
    const State origin{start, terminalHeading > 0 ? 0 : terminalHeading < 0 ? 2 : NoDirection};
    Path best{{}, std::numeric_limits<int>::max(), 0};
    // Keep an inexpensive corridor for most branches. A path through an
    // existing wire is a candidate, and may improve when we widen the search.
    for (const auto &[margin, limit] : {std::pair(12, 6500), std::pair(40, 20000), std::pair(120, 48000)}) {
        const auto area = QRect(start, goal).normalized().adjusted(-margin, -margin, margin, margin);
        const auto targets = treeBounds.intersected(area);
        const auto estimate = [targets](QPoint point) {
            const QPoint near(std::clamp(point.x(), targets.left(), targets.right()),
                              std::clamp(point.y(), targets.top(), targets.bottom()));
            return (point - near).manhattanLength() * StepCost;
        };
        std::priority_queue<QueueEntry> queue;
        QHash<State, Visit> visits{{origin, Visit{origin, 0, 0}}};
        queue.push({origin, 0, estimate(start), 0});
        int order = 1;
        for (int expanded = 0; !queue.empty() && expanded < limit;) {
            const auto current = queue.top();
            queue.pop();
            const auto &state = current.state;
            const auto cost = current.cost;
            if (cost + current.estimate >= best.cost) break;
            const auto checked = visits.value(state);
            if (checked.cost != cost) continue;
            ++expanded;
            const auto [point, heading] = state;
            const auto crossing = m_tracks.value(point);
            if (tree.contains(point) && crossing.mask == 0) {
                QList<QPoint> result;
                for (auto step = state; step != origin; step = visits.value(step).previous)
                    result.append(step.first);
                result.append(start);
                std::reverse(result.begin(), result.end());
                best = {std::move(result), cost, checked.crossings};
                break;
            }
            const auto exit = m_terminals.value(point);
            for (int direction = 0; direction < int(Directions.size()); ++direction) {
                const int axis = direction % 2;
                // At an intersection with an unrelated wire both wires must
                // continue straight. A turn or a joint there would short them.
                if (heading != NoDirection && (direction == opposite(heading) ||
                    (crossing.mask && heading != direction))) continue;
                if (Directions[direction].x() * exit.direction < 0) continue;
                const auto next = point + Directions[direction];
                if (!area.contains(next) || blocked(next) || (m_obstacleEdges.value(point) & bit(direction))) continue;
                const auto entry = m_terminals.value(next);
                if (entry.net && (entry.net != net || Directions[direction].x() * entry.direction > 0)) continue;
                const auto occupied = m_tracks.value(next);
                if (occupied.nets[axis] ||
                    (occupied.mask && (tree.contains(next) ||
                    (occupied.mask & axisMask(1 - axis)) != axisMask(1 - axis)))) continue;
                const int crossingCount = checked.crossings + (occupied.mask != 0);
                const int nextCost = cost + StepCost + (heading != NoDirection && heading != direction ? BendCost : 0)
                    + (occupied.mask ? CrossingCost : 0);
                const State step{next, direction};
                const auto old = visits.constFind(step);
                if (old != visits.cend() &&
                    std::pair(old->cost, old->crossings) <= std::pair(nextCost, crossingCount)) continue;
                visits.insert(step, {state, nextCost, crossingCount});
                queue.push({step, nextCost, estimate(next), order++});
            }
        }
        if (!best.points.isEmpty() && best.crossings == 0) break;
    }
    return best.points;
}

SchematicRouting::Route SchematicRouting::connect(const QList<Terminal> &terminals, int net) {
    if (terminals.size() < 2) return {};
    const auto root = exitPoint(terminals.first());
    if (blocked(root) || m_terminals.value(root).net != net) return {};
    QHash<QPoint, unsigned> tree{{root, 0}};
    QHash<QPoint, int> leads;
    Route result;
    for (const auto &terminal : terminals) {
        const auto port = exitPoint(terminal);
        if (port != root) {
            const auto branch = path(port, tree, net);
            if (branch.isEmpty()) return {};
            for (qsizetype i = 1; i < branch.size(); ++i) {
                const auto from = branch[i - 1], to = branch[i];
                const int direction = int(std::find(Directions.begin(), Directions.end(), to - from) - Directions.begin());
                tree[from] |= bit(direction);
                tree[to] |= bit(opposite(direction));
            }
        }
        ++leads[port];
        const QPointF onGrid = port * Grid;
        const QPointF turn(onGrid.x(), terminal.point.y());
        QPolygonF lead{terminal.point, turn};
        if (turn != onGrid) lead.append(onGrid);
        result.wires.append(lead);
    }

    auto points = tree.keys();
    std::sort(points.begin(), points.end(), [](QPoint a, QPoint b) {
        return std::pair(a.y(), a.x()) < std::pair(b.y(), b.x());
    });
    for (const auto &point : points) {
        const auto directions = tree.value(point);
        auto &tracks = m_tracks[point];
        if (tracks.mask && directions) ++result.crossings;
        if (qPopulationCount(directions) == 2 && directions != axisMask(0) && directions != axisMask(1))
            ++result.bends;
        tracks.mask |= directions;
        for (int axis = 0; axis < 2; ++axis) {
            if ((directions & axisMask(axis)) == 0) continue;
            tracks.nets[axis] = net;
            // Terminal leads can branch from an otherwise straight grid run.
            // Preserve those vertices so the drawn route is an editable tree.
            if (!(directions & bit(axis)) || (directions == axisMask(axis) && !leads.contains(point))) continue;
            auto end = point + Directions[axis];
            while (tree.value(end) == axisMask(axis) && !leads.contains(end)) end += Directions[axis];
            result.wires.append(QPolygonF{QPointF(point * Grid), QPointF(end * Grid)});
        }
        if (qPopulationCount(directions) + leads.value(point) >= 3) result.junctions.append(point * Grid);
    }
    if (terminals.size() == 2) {
        const auto first = terminals.first(), last = terminals.last();
        const auto dx = last.point.x() - first.point.x();
        const auto y = first.point.y();
        // The symbol's routing margin extends two units past its pin.
        const auto left = std::min(first.point.x(), last.point.x()) + 3.;
        const auto right = std::max(first.point.x(), last.point.x()) - 3.;
        // A straight grid run between level pins can stay on their exact row.
        // Check the real obstacles there before dropping the grid lead jogs.
        if (left < right && qFuzzyCompare(y, last.point.y()) && dx * first.direction > 0. && dx * last.direction < 0. &&
            std::all_of(points.cbegin(), points.cend(), [root](QPoint p) { return p.y() == root.y(); }) &&
            std::none_of(m_exactObstacles.cbegin(), m_exactObstacles.cend(), [&](const QRectF &rect) {
                return y >= rect.top() && y <= rect.bottom() && right >= rect.left() && left <= rect.right();
            })) {
            result.wires = {QPolygonF{first.point, last.point}};
            result.bends = 0;
        }
    }
    return result;
}
}
