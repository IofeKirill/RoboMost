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

SchematicRouting::SchematicRouting(const QList<QRectF> &obstacles) {
    for (const auto &rect : obstacles) {
        const QPoint from(qCeil(rect.left() / Grid), qCeil(rect.top() / Grid));
        const QPoint to(qFloor(rect.right() / Grid), qFloor(rect.bottom() / Grid));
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

QList<QPoint> SchematicRouting::path(QPoint start, const QHash<QPoint, unsigned> &tree, int net) const {
    if (blocked(start) || m_terminals.value(start).net != net) return {};
    auto target = tree.cend();
    int bestDistance = std::numeric_limits<int>::max();
    for (auto it = tree.cbegin(); it != tree.cend(); ++it) {
        if (m_tracks.contains(it.key())) continue;
        const auto distance = (it.key() - start).manhattanLength();
        if (distance < bestDistance || (distance == bestDistance &&
            std::pair(it.key().y(), it.key().x()) < std::pair(target.key().y(), target.key().x()))) {
            target = it;
            bestDistance = distance;
        }
    }
    if (target == tree.cend()) return {};
    const auto goal = target.key();
    if (start == goal) return {start};
    const auto estimate = [goal](QPoint point) { return (point - goal).manhattanLength() * 10; };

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
    struct Visit { State previous; int cost; };
    const State origin{start, NoDirection};
    // A smaller search first keeps incremental redraws inexpensive. A wider
    // corridor handles detours around dense groups of symbols and wires.
    for (const auto &[margin, limit] : {std::pair(12, 4500), std::pair(40, 22000), std::pair(120, 48000)}) {
        const auto area = QRect(start, goal).normalized().adjusted(-margin, -margin, margin, margin);
        std::priority_queue<QueueEntry> queue;
        QHash<State, Visit> visits{{origin, Visit{origin, 0}}};
        queue.push({origin, 0, estimate(start), 0});
        int order = 1;
        for (int expanded = 0; !queue.empty() && expanded < limit;) {
            const auto current = queue.top();
            queue.pop();
            const auto &state = current.state;
            const auto cost = current.cost;
            if (visits.value(state).cost != cost) continue;
            ++expanded;
            const auto [point, heading] = state;
            const auto crossing = m_tracks.value(point);
            if (tree.contains(point) && crossing.mask == 0) {
                QList<QPoint> result;
                for (auto step = state; step != origin; step = visits.value(step).previous)
                    result.append(step.first);
                result.append(start);
                std::reverse(result.begin(), result.end());
                return result;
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
                if (!area.contains(next) || blocked(next)) continue;
                const auto entry = m_terminals.value(next);
                if (entry.net && (entry.net != net || Directions[direction].x() * entry.direction > 0)) continue;
                const auto occupied = m_tracks.value(next);
                if (occupied.nets[axis] ||
                    (occupied.mask && (occupied.mask & axisMask(1 - axis)) != axisMask(1 - axis))) continue;
                const int nextCost = cost + 10 + (heading != NoDirection && heading != direction ? 15 : 0)
                    + (occupied.mask ? 38 : 0);
                const State step{next, direction};
                const auto old = visits.constFind(step);
                if (old != visits.cend() && old->cost <= nextCost) continue;
                visits.insert(step, {state, nextCost});
                queue.push({step, nextCost, estimate(next), order++});
            }
        }
    }
    return {};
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
        tracks.mask |= directions;
        for (int axis = 0; axis < 2; ++axis) {
            if ((directions & axisMask(axis)) == 0) continue;
            tracks.nets[axis] = net;
            // Emit one continuous segment between bends or branch nodes.
            if (!(directions & bit(axis)) || directions == axisMask(axis)) continue;
            auto end = point + Directions[axis];
            while (tree.value(end) == axisMask(axis)) end += Directions[axis];
            result.wires.append(QPolygonF{QPointF(point * Grid), QPointF(end * Grid)});
        }
        if (qPopulationCount(directions) + leads.value(point) >= 3) result.junctions.append(point * Grid);
    }
    return result;
}
}
