#include "SchematicDocument.h"

#include "CircuitConnectivity.h"
#include "ComponentCatalog.h"
#include "UnoRobotWiring.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>
#include <utility>

namespace studio::arduino {
namespace {
constexpr int MaxParts = 5000;
constexpr int MaxNets = 60000;
constexpr int MaxRoutePoints = 60000;

bool fail(QString *error, const QString &text) {
    if (error) *error = text;
    return false;
}
bool validId(const QString &id) {
    return !id.isEmpty() && id.size() <= 128 && !id.contains(':') && !id.contains(QChar::Null);
}
bool validPosition(const QPointF &p) {
    return std::isfinite(p.x()) && std::isfinite(p.y()) &&
           std::abs(p.x()) <= 100000000. && std::abs(p.y()) <= 100000000.;
}
bool hasPin(const SchematicPart &part, const QString &id) {
    return std::any_of(part.pins.cbegin(), part.pins.cend(), [&](const auto &pin) { return pin.id == id; });
}
QString symbolFor(const QString &model) {
    static const QSet<QString> symbols{"resistor", "capacitor", "inductor", "diode", "zener", "led",
        "switch", "potentiometer", "ground", "battery", "dc-motor", "light-resistor"};
    return symbols.contains(model) ? model : QStringLiteral("module");
}
QString designator(const QString &symbol) {
    if (symbol == "resistor" || symbol == "potentiometer" || symbol == "light-resistor") return "R";
    if (symbol == "capacitor") return "C";
    if (symbol == "inductor") return "L";
    if (symbol == "led" || symbol == "diode" || symbol == "zener") return "VD";
    if (symbol == "switch") return "S";
    if (symbol == "dc-motor") return "M";
    if (symbol == "ground" || symbol == "battery") return "P";
    return "U";
}
QString nextReference(const QList<SchematicPart> &parts, const QString &symbol) {
    const auto prefix = designator(symbol);
    QSet<QString> used;
    for (const auto &part : parts) used.insert(part.reference);
    for (int i = 1; ; ++i) {
        const auto reference = prefix + QString::number(i);
        if (!used.contains(reference)) return reference;
    }
}
QString nextNet(const QList<SchematicNet> &nets, const QString &hint = {}) {
    QSet<QString> used;
    for (const auto &net : nets) {
        used.insert(net.id);
        if (!net.name.isEmpty()) used.insert(net.name);
    }
    if (!hint.isEmpty() && !used.contains(hint)) return hint;
    for (int i = hint.isEmpty() ? 1 : 2; ; ++i) {
        const auto name = hint.isEmpty() ? "N" + QString::number(i) : hint + "_" + QString::number(i);
        if (!used.contains(name)) return name;
    }
}
QString componentValue(const QString &symbol, const QJsonObject &params) {
    const auto format = [&](const QString &key, double factor, const QString &unit) -> QString {
        return params.contains(key) ? QString::number(params.value(key).toDouble() * factor, 'g', 6) + " " + unit : QString();
    };
    if (symbol == "resistor" || symbol == "potentiometer" || symbol == "light-resistor") return format("resistance", 1, "Ом");
    if (symbol == "capacitor") return format("capacitance", 1e6, "мкФ");
    if (symbol == "inductor") return format("inductance", 1e3, "мГн");
    if (symbol == "battery") return format("voltage", 1, "В");
    if (symbol == "led") return params.value("color").toString();
    return {};
}
QJsonObject pinJson(const PinRef &pin) { return {{"part", pin.componentId}, {"pin", pin.pinId}}; }
PinRef readPin(const QJsonValue &value) {
    const auto pin = value.toObject();
    return {pin.value("part").toString(), pin.value("pin").toString()};
}

bool containsPin(const QList<SchematicPart> &parts, const PinRef &pin) {
    return std::any_of(parts.cbegin(), parts.cend(), [&](const auto &part) {
        return part.id == pin.componentId && hasPin(part, pin.pinId);
    });
}

int containingNet(const QList<SchematicNet> &nets, const PinRef &pin) {
    for (int i = 0; i < nets.size(); ++i) if (nets[i].pins.contains(pin)) return i;
    return -1;
}

SchematicRoute terminalRoute(const SchematicNet &net) {
    if (!net.route.isEmpty()) return net.route;
    SchematicRoute route;
    for (const auto &pin : net.pins) {
        if (!route.points.isEmpty()) route.segments.append({0, int(route.points.size())});
        route.points.append({{}, pin});
    }
    return route;
}

void extendRoute(SchematicNet &net, const PinRef &anchor, const PinRef &pin) {
    if (net.route.isEmpty()) return;
    net.route.segments.append({net.route.terminalIndex(anchor), int(net.route.points.size())});
    net.route.points.append({{}, pin});
}

void joinRoutes(SchematicNet &first, const SchematicNet &second, const PinRef &a, const PinRef &b) {
    if (first.route.isEmpty() && second.route.isEmpty()) return;
    auto route = terminalRoute(first);
    const auto extra = terminalRoute(second);
    const int offset = int(route.points.size());
    route.segments.append({route.terminalIndex(a), offset + extra.terminalIndex(b)});
    route.points.append(extra.points);
    for (const auto &edge : extra.segments) route.segments.append({offset + edge.first, offset + edge.second});
    first.route = std::move(route);
}

QJsonObject routeJson(const SchematicRoute &route) {
    QJsonArray points, segments;
    for (const auto &point : route.points) {
        QJsonObject row{{"position", QJsonArray{point.position.x(), point.position.y()}}};
        if (!point.terminal.componentId.isEmpty()) row.insert("terminal", pinJson(point.terminal));
        points.append(row);
    }
    for (const auto &segment : route.segments) segments.append(QJsonArray{segment.first, segment.second});
    return {{"points", points}, {"segments", segments}};
}

bool readRoute(const QJsonValue &value, SchematicNet &net) {
    const auto route = value.toObject();
    const auto points = route.value("points").toArray();
    const auto segments = route.value("segments").toArray();
    if (points.size() < net.pins.size() || points.size() > MaxRoutePoints || segments.size() != points.size() - 1)
        return false;
    QSet<QString> remaining;
    for (const auto &pin : net.pins) remaining.insert(pin.key());
    for (const auto &entry : points) {
        const auto row = entry.toObject();
        const auto pos = row.value("position").toArray();
        if (pos.size() != 2 || !pos[0].isDouble() || !pos[1].isDouble()) return false;
        const QPointF position(pos[0].toDouble(), pos[1].toDouble());
        if (!validPosition(position)) return false;
        const auto pin = readPin(row.value("terminal"));
        if (row.contains("terminal") && !remaining.remove(pin.key())) return false;
        net.route.points.append({position, pin});
    }
    if (!remaining.isEmpty()) return false;
    QList<QList<int>> adjacent(points.size());
    for (const auto &entry : segments) {
        const auto row = entry.toArray();
        if (row.size() != 2) return false;
        const int first = row[0].toInt(-1), second = row[1].toInt(-1);
        if (first < 0 || first >= points.size() || second < 0 || second >= points.size() || first == second)
            return false;
        net.route.segments.append({first, second});
        adjacent[first].append(second);
        adjacent[second].append(first);
    }
    QSet<int> visited{0};
    QList<int> pending{0};
    for (qsizetype i = 0; i < pending.size(); ++i) {
        for (const int next : adjacent[pending[i]]) if (!visited.contains(next)) {
            pending.append(next);
            visited.insert(next);
        }
    }
    return pending.size() == points.size();
}

void pruneRoute(SchematicRoute &route) {
    QList<QList<int>> adjacent(route.points.size());
    for (const auto &edge : std::as_const(route.segments)) {
        adjacent[edge.first].append(edge.second);
        adjacent[edge.second].append(edge.first);
    }
    QVector<int> degree(route.points.size());
    QList<int> dangling;
    for (int i = 0; i < route.points.size(); ++i) {
        degree[i] = int(adjacent[i].size());
        if (degree[i] <= 1 && route.points[i].terminal.componentId.isEmpty()) dangling.append(i);
    }
    for (qsizetype i = 0; i < dangling.size(); ++i) {
        const int point = dangling[i];
        degree[point] = -1;
        for (const int neighbor : adjacent[point])
            if (degree[neighbor] > 0 && --degree[neighbor] == 1 && route.points[neighbor].terminal.componentId.isEmpty())
                dangling.append(neighbor);
    }
    SchematicRoute kept;
    QVector<int> indices(route.points.size(), -1);
    for (int i = 0; i < route.points.size(); ++i) if (degree[i] >= 0) {
        indices[i] = int(kept.points.size());
        kept.points.append(route.points[i]);
    }
    for (const auto &edge : std::as_const(route.segments))
        if (indices[edge.first] >= 0 && indices[edge.second] >= 0)
            kept.segments.append({indices[edge.first], indices[edge.second]});
    route = std::move(kept);
}

class Nets {
public:
    void join(const CircuitConnectivity::Link &link) {
        const auto a = add(link.first), b = add(link.second);
        parent[root(b)] = root(a);
    }
    QMap<int, QList<PinRef>> groups() {
        QMap<int, QList<PinRef>> result;
        for (int i = 0; i < pins.size(); ++i) result[root(i)].append(pins[i]);
        return result;
    }
private:
    QList<int> parent;
    QList<PinRef> pins;
    QHash<QString, int> indices;
    int add(const PinRef &pin) {
        const auto found = indices.constFind(pin.key());
        if (found != indices.cend()) return found.value();
        const int index = int(pins.size());
        indices.insert(pin.key(), index);
        pins.append(pin);
        parent.append(index);
        return index;
    }
    int root(int i) {
        while (i != parent[i]) {
            parent[i] = parent[parent[i]];
            i = parent[i];
        }
        return i;
    }
};
}

bool schematicPinsOnRight(const SchematicPart &part) {
    return part.symbol == "module" && part.pins.size() <= 16 &&
        (part.type == "arduino-uno" || part.type == "arduino-nano" || part.type == "arduino-mega");
}

QSizeF schematicPartSize(const SchematicPart &part) {
    int label = int(part.reference.size() + part.label.size()) + 2;
    const bool rightOnly = schematicPinsOnRight(part);
    for (const auto &pin : part.pins) label = std::max(label, int(pin.label.size()) * (rightOnly ? 1 : 2) + 7);
    int rows = int(rightOnly || part.type.isEmpty() ? part.pins.size() : (part.pins.size() + 1) / 2);
    for (const auto &pin : part.pins) rows = std::max(rows, pin.row + 1);
    return {std::clamp(28. + 7.8 * label, 146., 580.),
            part.symbol != "module" ? 90. : std::max(78., 46. + 24. * rows)};
}

SchematicPart SchematicDocument::catalogPart(const QString &type, const QString &id) {
    const auto *def = ComponentCatalog::find(type);
    if (!def) return {};
    auto symbol = type == "photoresistor" ? QString("light-resistor") : symbolFor(def->model);
    if ((symbol == "switch" && def->pins.size() != 2) || def->pins.size() > 4) symbol = "module";
    SchematicPart part{id, type, symbol, {}, def->name, componentValue(symbol, def->defaults), {}, {}};
    if (def->model == "breadboard") {
        // A strip is a single terminal on a schematic. Its sockets remain
        // individually available in the assembly that supplies the netlist.
        const int rows = def->defaults.value("rows").toInt();
        const int split = def->defaults.value("railSplitAt").toInt();
        for (int row = 1; row <= rows; ++row) {
            const auto suffix = QString::number(row);
            for (const auto &range : {QString("ABCDE"), QString("FGHIJ")})
                part.pins.append({range.left(1) + suffix, range + suffix});
        }
        for (const auto &rail : {QString("L+"), QString("L-"), QString("R+"), QString("R-")}) {
            part.pins.append({rail + "1", rail + (split > 1 ? " 1" : "")});
            if (split > 1) part.pins.append({rail + QString::number(split), rail + " 2"});
        }
    } else {
        for (const auto &pin : def->pins) part.pins.append({pin.id, pin.label.isEmpty() ? pin.id : pin.label});
    }
    return part;
}

SchematicDocument SchematicDocument::fromCircuit(const CircuitDocument &circuit) {
    SchematicDocument result;
    QSet<QString> touched;
    QHash<QString, const ComponentDefinition *> definitions;
    for (const auto &component : circuit.components)
        definitions.insert(component.id, ComponentCatalog::find(component.typeId));
    const auto mark = [&](const PinRef &pin) { touched.insert(pin.key()); };
    for (const auto &wire : circuit.wires) { mark(wire.from); mark(wire.to); }
    for (const auto &link : CircuitConnectivity::physicalContacts(circuit)) { mark(link.first); mark(link.second); }

    Nets topology;
    for (const auto &link : CircuitConnectivity::conductiveLinks(circuit)) topology.join(link);
    QHash<QString, QSet<QString>> pinsUsed;
    QHash<QString, int> namedNets;
    for (const auto &group : topology.groups()) {
        if (std::none_of(group.cbegin(), group.cend(), [&](const auto &pin) { return touched.contains(pin.key()); }))
            continue;
        QList<PinRef> endpoints, socketPins;
        QString name;
        for (const auto &pin : group) {
            const auto *def = definitions.value(pin.componentId);
            if (!def || def->id == QLatin1String(wireJunctionType)) continue;
            if (def->model == "ground") name = "GND";
            if (def->model == "arduino" && name.isEmpty()) {
                if (pin.pinId.startsWith("GND")) name = "GND";
                else if (pin.pinId == "5V" || pin.pinId == "3V3") name = pin.pinId;
            }
            if (!touched.contains(pin.key()) && def->model != "ground") continue;
            if (def->model == "breadboard") socketPins.append(pin);
            else endpoints.append(pin);
        }
        // Retain physical board endpoints on otherwise dangling nets and
        // on jumpers joining two strips of the same breadboard.
        if (endpoints.size() < 2) endpoints += socketPins;
        if (endpoints.size() < 2) continue;
        for (const auto &pin : endpoints) pinsUsed[pin.componentId].insert(pin.pinId);
        if (!name.isEmpty()) {
            const int count = ++namedNets[name];
            if (count > 1) name += "_" + QString::number(count);
        }
        result.nets.append({"N" + QString::number(result.nets.size() + 1), name, endpoints});
    }
    for (const auto &component : circuit.components) {
        const auto *def = definitions.value(component.id);
        if (!def || def->id == QLatin1String(wireJunctionType)) continue;
        auto part = catalogPart(component.typeId, component.id);
        const auto used = pinsUsed.value(component.id);
        if (def->model == "breadboard") {
            if (used.isEmpty()) continue;
            part.pins.clear();
            for (const auto &pin : def->pins)
                if (used.contains(pin.id)) part.pins.append({pin.id, pin.id});
        } else if (part.symbol == "module" && part.pins.size() > 8 && !used.isEmpty()) {
            // Keep the graphic legible even for a Mega or a large connector.
            for (int i = int(part.pins.size()) - 1; i >= 0; --i)
                if (!used.contains(part.pins[i].id)) part.pins.removeAt(i);
        }
        if (schematicPinsOnRight(part)) {
            const auto rank = [](const auto &pin) {
                if (pin.id == "5V" || pin.id == "3V3") return 0;
                return pin.id.startsWith("GND") ? 2 : 1;
            };
            std::stable_sort(part.pins.begin(), part.pins.end(), [&](const auto &a, const auto &b) {
                const int ra = rank(a), rb = rank(b);
                if (ra != rb) return ra < rb;
                if (ra != 1) return false;
                bool aNumber = false, bNumber = false;
                const int ai = a.id.mid(1).toInt(&aNumber), bi = b.id.mid(1).toInt(&bNumber);
                return std::tuple(a.id.left(1), !aNumber, ai, a.id) <
                       std::tuple(b.id.left(1), !bNumber, bi, b.id);
            });
        }
        part.value = componentValue(part.symbol, component.parameters);
        part.reference = nextReference(result.parts, part.symbol);
        result.parts.append(part);
    }
    result.arrange();
    return result;
}

SchematicDocument SchematicDocument::fromUno(const QJsonObject &pins) {
    QJsonObject mapping;
    normalizeUnoPins(pins, &mapping);
    SchematicDocument result;
    result.title = QStringLiteral("Arduino Uno · подключение устройств робота");
    result.note = QStringLiteral("Сигналы модели. Питание и земля не заданы.");
    SchematicPart uno{"uno", "arduino-uno", "module", "U1", "Arduino Uno", {}, {}, {}};
    for (const auto &device : unoDevices()) {
        const auto motor = device.key.startsWith("drive:");
        const auto id = motor ? QString("driver") : "device-" + QString::number(result.parts.size());
        if (device.key != "drive:1") {
            const auto name = motor ? QString("Драйвер L298N") : device.label;
            result.parts.append({id, {}, "module", "U" + QString::number(result.parts.size() + 2), name, {}, {}, {}});
        }
        auto found = std::find_if(result.parts.begin(), result.parts.end(), [&](const auto &p) { return p.id == id; });
        for (const auto &signal : device.connections) {
            const auto pin = mapping.value(signal.id).toString();
            found->pins.append({signal.id, signal.label});
            if (pin.isEmpty()) continue;
            uno.pins.append({pin, pin + " · " + signal.constant});
            result.nets.append({nextNet(result.nets), signal.constant,
                                {{uno.id, pin}, {id, signal.id}}});
        }
    }
    result.parts.prepend(uno);
    result.arrange();
    return result;
}

bool SchematicDocument::addPart(const QString &type, QPointF position) {
    if (parts.size() >= MaxParts || !validPosition(position)) return false;
    auto part = catalogPart(type, CircuitDocument::newId());
    if (part.id.isEmpty()) return false;
    part.position = position;
    part.reference = nextReference(parts, part.symbol);
    parts.append(part);
    return true;
}

int SchematicRoute::terminalIndex(const PinRef &pin) const {
    for (int i = 0; i < points.size(); ++i) if (points[i].terminal == pin) return i;
    return -1;
}

void SchematicRoute::removePoint(int index) {
    QList<int> neighbors;
    for (int i = int(segments.size()) - 1; i >= 0; --i) {
        auto &edge = segments[i];
        if (edge.first == index || edge.second == index) {
            const int neighbor = edge.first == index ? edge.second : edge.first;
            neighbors.append(neighbor - (neighbor > index));
            segments.removeAt(i);
        } else {
            if (edge.first > index) --edge.first;
            if (edge.second > index) --edge.second;
        }
    }
    if (neighbors.size() == 2) segments.append({neighbors[0], neighbors[1]});
    points.removeAt(index);
}

bool SchematicDocument::connectPins(const PinRef &a, const PinRef &b) {
    if (a == b || !containsPin(parts, a) || !containsPin(parts, b)) return false;
    const int first = containingNet(nets, a), second = containingNet(nets, b);
    if (first >= 0 && first == second) return false;
    if (first < 0 && second < 0) {
        if (nets.size() >= MaxNets) return false;
        nets.append({nextNet(nets), {}, {a, b}, {}});
    } else if (first < 0) {
        extendRoute(nets[second], b, a);
        nets[second].pins.append(a);
    } else if (second < 0) {
        extendRoute(nets[first], a, b);
        nets[first].pins.append(b);
    } else {
        joinRoutes(nets[first], nets[second], a, b);
        nets[first].pins.append(nets[second].pins);
        if (nets[first].name.isEmpty()) nets[first].name = nets[second].name;
        nets.removeAt(second);
    }
    return true;
}

bool SchematicDocument::reconnectPin(const PinRef &from, const PinRef &to) {
    if (from == to || !containsPin(parts, to)) return false;
    const int first = containingNet(nets, from), second = containingNet(nets, to);
    if (first < 0 || first == second) return false;
    if (second >= 0) {
        if (!connectPins(from, to)) return false;
        disconnectPin(from);
        return true;
    }
    auto &net = nets[first];
    net.pins[net.pins.indexOf(from)] = to;
    const int point = net.route.terminalIndex(from);
    if (point >= 0) net.route.points[point].terminal = to;
    return true;
}

void SchematicDocument::disconnectPin(const PinRef &pin) {
    for (int i = int(nets.size()) - 1; i >= 0; --i) {
        auto &net = nets[i];
        if (!net.pins.removeAll(pin)) continue;
        if (net.pins.size() < 2) {
            nets.removeAt(i);
            continue;
        }
        auto &route = net.route;
        const int point = route.terminalIndex(pin);
        if (point < 0) continue;
        route.points[point].terminal = {};
        // Remove the dangling end up to its nearest branch, keeping all
        // fixed points that still carry a connection between two pins.
        pruneRoute(route);
    }
}

void SchematicDocument::removePart(const QString &id) {
    for (int i = int(parts.size()) - 1; i >= 0; --i) if (parts[i].id == id) {
        for (const auto &pin : parts[i].pins) disconnectPin({id, pin.id});
        parts.removeAt(i);
        return;
    }
}

void SchematicDocument::arrange() {
    enum class NetRole { Signal, Supply, Ground };
    struct Terminal { int part, pin; };
    struct Edge {
        QList<Terminal> terminals;
        NetRole role = NetRole::Signal;
        bool sourceReturn = false;
    };
    constexpr int unplaced = -1;
    constexpr int sampleLimit = 16;
    constexpr double pinStep = 24.;
    const auto onGrid = [](double value) { return std::ceil(value / 24.) * 24.; };
    const auto board = [](const SchematicPart &part) {
        return part.type == "arduino-uno" || part.type == "arduino-nano" || part.type == "arduino-mega";
    };
    if (parts.isEmpty()) return;

    QHash<QString, Terminal> terminals;
    QList<QList<int>> connections(parts.size());
    for (int i = 0; i < parts.size(); ++i) {
        auto &part = parts[i];
        connections[i].fill(unplaced, part.pins.size());
        for (int j = 0; j < part.pins.size(); ++j) {
            auto &pin = part.pins[j];
            terminals.insert(PinRef{part.id, pin.id}.key(), {i, j});
            pin.side = 0;
            pin.row = -1;
        }
    }
    QList<Edge> edges(nets.size());
    for (int i = 0; i < nets.size(); ++i) {
        const auto &net = nets[i];
        auto &edge = edges[i];
        if (net.name.startsWith("GND")) edge.role = NetRole::Ground;
        else if (net.name == "5V" || net.name.startsWith("5V_") || net.name == "3V3" || net.name.startsWith("3V3_"))
            edge.role = NetRole::Supply;
        for (const auto &pin : net.pins) {
            const auto mapped = terminals.constFind(pin.key());
            if (mapped == terminals.cend()) continue;
            const auto &part = parts[mapped->part];
            const auto *model = ComponentCatalog::find(part.type);
            const bool source = model && model->model == "voltage-source";
            if (source && pin.pinId == "n") edge.sourceReturn = true;
            if (part.type == "ground" || edge.sourceReturn || (board(part) && pin.pinId.startsWith("GND")))
                edge.role = NetRole::Ground;
            else if (edge.role != NetRole::Ground && source && pin.pinId == "p")
                edge.role = NetRole::Supply;
            edge.terminals.append(*mapped);
            connections[mapped->part][mapped->pin] = i;
        }
    }
    const auto isSignal = [&](int edge) { return edge != unplaced && edges[edge].role == NetRole::Signal; };
    const auto hasSignal = [&](int part) {
        return std::any_of(connections[part].cbegin(), connections[part].cend(), isSignal);
    };
    const auto rankRoot = [&](int index) {
        const auto &part = parts[index];
        if (board(part)) return 0;
        if (part.type.startsWith("dip-switch") || part.type == "button" || part.type == "switch") return 1;
        return part.symbol == "module" && part.pins.size() > 2 ? 2 : 3;
    };

    // Order layers along signal paths. Supply and return nets have large fan-outs
    // but do not describe the order in which the circuit processes its signals.
    QList<int> roots;
    for (int i = 0; i < parts.size(); ++i) if (hasSignal(i)) roots.append(i);
    std::stable_sort(roots.begin(), roots.end(), [&](int a, int b) { return rankRoot(a) < rankRoot(b); });
    QList<int> columns(parts.size(), unplaced);
    QList<bool> visited(nets.size(), false);
    QList<QList<QList<int>>> groups;
    for (const int root : roots) {
        if (columns[root] != unplaced) continue;
        groups.append(QList<QList<int>>{});
        auto &layers = groups.last();
        QList<int> queue{root};
        columns[root] = 0;
        for (qsizetype i = 0; i < queue.size(); ++i) {
            const int here = queue[i], column = columns[here];
            while (layers.size() <= column) layers.append(QList<int>{});
            layers[column].append(here);
            for (const int edge : std::as_const(connections[here])) {
                if (!isSignal(edge) || visited[edge]) continue;
                visited[edge] = true;
                for (const auto &next : edges[edge].terminals) if (columns[next.part] == unplaced) {
                    columns[next.part] = column + 1;
                    queue.append(next.part);
                }
            }
        }
    }

    const auto legacySide = [&](const SchematicPart &part, int pin) {
        if (part.type.isEmpty()) return -1;
        if (board(part)) return 1;
        return pin < (part.pins.size() + 1) / 2 ? -1 : 1;
    };
    const auto nominalOffset = [&](const SchematicPart &part, int pin) {
        if (part.symbol != "module") return schematicPartSize(part).height() / 2.;
        return 25. + pinStep * pin;
    };
    QList<bool> positioned(parts.size(), false);
    QList<bool> soleInColumn(parts.size(), false);
    QVector<double> groupBottoms(parts.size());
    QVector<QList<double>> precedingAnchors(nets.size());
    double nextTop = 216., right = 96., bottom = nextTop;
    for (const auto &layers : std::as_const(groups)) {
        double x = 96., groupBottom = nextTop;
        for (const auto &layer : layers) {
            double nextY = nextTop, width = 0.;
            for (const int member : layer) {
                auto &part = parts[member];
                QList<double> candidates;
                for (int pin = 0; pin < part.pins.size(); ++pin) {
                    const int edge = connections[member][pin];
                    if (!isSignal(edge)) continue;
                    const auto &previous = precedingAnchors[edge];
                    const double offset = nominalOffset(part, pin);
                    if (previous.size() > sampleLimit)
                        candidates.append(previous[previous.size() / 2] - offset);
                    else for (const double y : previous) candidates.append(y - offset);
                }
                std::sort(candidates.begin(), candidates.end());
                const double offset = part.symbol == "module" ? 25. : schematicPartSize(part).height() / 2.;
                const double ideal = candidates.isEmpty() ? nextY : candidates[candidates.size() / 2];
                part.position = {x, onGrid(std::max(nextY, ideal) + offset) - offset};
                positioned[member] = true;
                soleInColumn[member] = layer.size() == 1;
                const auto extent = schematicPartSize(part);
                width = std::max(width, extent.width());
                groupBottom = std::max(groupBottom, part.position.y() + extent.height());
                nextY = part.position.y() + extent.height() + 76.;
            }
            QSet<int> updated;
            for (const int member : layer) {
                const auto &part = parts[member];
                for (int pin = 0; pin < part.pins.size(); ++pin) {
                    const int edge = connections[member][pin];
                    if (!isSignal(edge)) continue;
                    precedingAnchors[edge].append(part.position.y() + nominalOffset(part, pin));
                    updated.insert(edge);
                }
            }
            for (const int edge : updated) if (precedingAnchors[edge].size() > sampleLimit)
                std::sort(precedingAnchors[edge].begin(), precedingAnchors[edge].end());
            x += width + 140.;
        }
        for (const auto &layer : layers)
            for (const int member : layer) groupBottoms[member] = groupBottom;
        right = std::max(right, x);
        bottom = std::max(bottom, groupBottom);
        nextTop = onGrid(groupBottom + 144.);
    }

    // Keep power-only sources and decoupling components above the signal
    // area, and common returns below it. A circuit without signal nets is
    // still presented as a compact sheet.
    double supplyX = 96., groundX = std::max(96., right - 148.), extraX = 96.;
    const bool shortChain = groups.size() == 1 && roots.size() <= 3 &&
        std::all_of(groups.first().cbegin(), groups.first().cend(), [](const auto &layer) { return layer.size() == 1; });
    for (int i = 0; i < parts.size(); ++i) {
        if (positioned[i]) continue;
        auto &part = parts[i];
        const auto size = schematicPartSize(part);
        const auto &links = connections[i];
        if (part.type == "ground") {
            part.position = {groundX, onGrid(bottom + 120. + size.height() / 2.) - size.height() / 2.};
            groundX += size.width() + 120.;
        } else if (std::any_of(links.cbegin(), links.cend(), [&](int link) {
                       return link != unplaced && edges[link].role == NetRole::Supply;
                   })) {
            const double offset = nominalOffset(part, 0);
            const auto *model = ComponentCatalog::find(part.type);
            const bool sharedReturn = std::any_of(links.cbegin(), links.cend(), [&](int link) {
                return link != unplaced && edges[link].sourceReturn && edges[link].terminals.size() > 2;
            });
            if (shortChain && sharedReturn && model && model->model == "voltage-source") {
                // In a short chain the last symbol leaves a free aisle for
                // the source and for the shared return below it.
                part.position = {right, onGrid(144. + offset) - offset};
                right += size.width() + 140.;
            } else {
                part.position = {supplyX, onGrid(64. + offset) - offset};
                supplyX += size.width() + 120.;
            }
        } else {
            const double row = groups.isEmpty() ? 216. : bottom + 216.;
            part.position = {extraX, onGrid(row + size.height() / 2.) - size.height() / 2.};
            extraX += size.width() + 120.;
        }
    }

    // Large buses only need their overall spread and central row for pin
    // placement. Summarize them once so large fan-outs remain inexpensive.
    struct Projection { QList<double> x, y; };
    QVector<Projection> projections(edges.size());
    for (int i = 0; i < edges.size(); ++i) {
        const auto &link = edges[i];
        if (link.terminals.size() <= sampleLimit) continue;
        auto &projection = projections[i];
        for (const auto &end : link.terminals) {
            const auto &part = parts[end.part];
            projection.x.append(part.position.x());
            projection.y.append(part.position.y() + nominalOffset(part, end.pin));
        }
        std::sort(projection.x.begin(), projection.x.end());
        std::sort(projection.y.begin(), projection.y.end());
    }
    struct PinSpot { int index; int order; double y; };
    for (int i = 0; i < parts.size(); ++i) {
        auto &part = parts[i];
        if (part.symbol != "module" || part.pins.isEmpty()) continue;
        const auto localReturn = [&](int edge) {
            return edge != unplaced && edges[edge].sourceReturn && edges[edge].terminals.size() == 2;
        };
        const bool hasLocalReturn = std::any_of(connections[i].cbegin(), connections[i].cend(), localReturn);
        QList<PinSpot> sides[2];
        for (int n = 0; n < part.pins.size(); ++n) {
            const int edge = connections[i][n];
            int direction = legacySide(part, n);
            int order = 1;
            double y = part.position.y() + nominalOffset(part, n);
            if (edge != unplaced) {
                const auto &link = edges[edge];
                int left = 0, right = 0;
                const auto &projection = projections[edge];
                if (!projection.x.isEmpty()) {
                    const auto x = part.position.x();
                    left = int(std::lower_bound(projection.x.cbegin(), projection.x.cend(), x - 1.) - projection.x.cbegin());
                    right = int(projection.x.cend() - std::upper_bound(projection.x.cbegin(), projection.x.cend(), x + 1.));
                    y = projection.y[projection.y.size() / 2];
                } else {
                    QList<double> targetY;
                    for (const auto &other : link.terminals) {
                        if (other.part == i) continue;
                        const auto &peer = parts[other.part];
                        const double dx = peer.position.x() - part.position.x();
                        left += dx < -1.;
                        right += dx > 1.;
                        targetY.append(peer.position.y() + nominalOffset(peer, other.pin));
                    }
                    std::sort(targetY.begin(), targetY.end());
                    if (!targetY.isEmpty()) y = targetY[targetY.size() / 2];
                }
                if (!board(part) && left != right) direction = left > right ? -1 : 1;
                if (link.role == NetRole::Supply) {
                    order = 0;
                    if (!hasLocalReturn) y = part.position.y() + 25.;
                }
                if (link.role == NetRole::Ground) {
                    if (localReturn(edge)) {
                        order = 0;
                    } else {
                        order = 2;
                        y = (positioned[i] ? groupBottoms[i] : bottom) + 72.;
                    }
                }
            } else {
                order = 3;
            }
            part.pins[n].side = direction;
            sides[direction > 0].append({n, order, y});
        }
        for (auto &side : sides) {
            std::stable_sort(side.begin(), side.end(), [&](const auto &a, const auto &b) {
                if (board(part) && a.order == 1 && b.order == 1) return a.index < b.index;
                return std::pair(a.order, a.y) < std::pair(b.order, b.y);
            });
            int row = -1;
            const bool stretch = soleInColumn[i] && (board(part) || sides[0].isEmpty() || sides[1].isEmpty());
            const int stretchRoom = std::max(0, 850 - int(side.size()));
            for (int j = 0; j < side.size(); ++j) {
                const auto &pin = side[j];
                const int target = stretch && pin.order != 3
                    ? std::clamp(int(std::lround((pin.y - part.position.y() - 25.) / pinStep)),
                                 0, std::min(8 * int(side.size()), stretchRoom + j)) : 0;
                row = std::max(row + 1, target);
                part.pins[pin.index].row = row;
            }
        }
    }
    // A module receiving an ordered bundle of point-to-point signals from
    // the same driver can line up all its pins at once. This keeps those
    // wires straight, for example between a stepper driver and its motor.
    for (int i = 0; i < parts.size(); ++i) {
        auto &part = parts[i];
        if (!positioned[i] || part.symbol != "module") continue;
        int source = unplaced, commonPins = 0;
        double delta = 0.;
        for (int n = 0; n < part.pins.size(); ++n) {
            const int edge = connections[i][n];
            if (!isSignal(edge)) continue;
            const auto &ends = edges[edge].terminals;
            if (ends.size() != 2) { commonPins = 0; break; }
            const auto &other = ends[ends.first().part == i ? 1 : 0];
            const auto &peer = parts[other.part];
            if (peer.position.x() >= part.position.x() || peer.pins[other.pin].row < 0 ||
                (source != unplaced && source != other.part)) { commonPins = 0; break; }
            const double shift = peer.position.y() - part.position.y() +
                pinStep * (peer.pins[other.pin].row - part.pins[n].row);
            if (commonPins && std::abs(shift - delta) > .1) { commonPins = 0; break; }
            source = other.part;
            delta = shift;
            ++commonPins;
        }
        if (commonPins >= 2) part.position.ry() += delta;
    }
    // Expanded pin rows must leave room for nearby symbols and the other
    // signal groups. Keep each symbol's anchors aligned to the routing grid.
    double availableTop = 0., finalBottom = 0.;
    for (const auto &layers : std::as_const(groups)) {
        double groupTop = std::numeric_limits<double>::max(), groupBottom = 0.;
        for (const auto &layer : layers) {
            double minimumY = 0.;
            for (const int member : layer) {
                auto &part = parts[member];
                const double offset = nominalOffset(part, 0);
                double desiredY = part.position.y();
                // A two-terminal symbol can be level with its upstream
                // connection whenever the layer has enough space.
                if (part.symbol != "module" && part.pins.size() == 2 && isSignal(connections[member][0])) {
                    const auto &ends = edges[connections[member][0]].terminals;
                    if (ends.size() == 2) {
                        const auto &peer = ends[ends.first().part == member ? 1 : 0];
                        const auto &source = parts[peer.part];
                        if (columns[peer.part] >= 0 && columns[peer.part] < columns[member]) {
                            const auto row = source.pins[peer.pin].row;
                            const double peerOffset = row >= 0 ? 25. + row * pinStep : nominalOffset(source, peer.pin);
                            desiredY = source.position.y() + peerOffset - offset;
                        }
                    }
                }
                part.position.setY(onGrid(std::max(desiredY, minimumY) + offset) - offset);
                groupTop = std::min(groupTop, part.position.y());
                groupBottom = std::max(groupBottom, part.position.y() + schematicPartSize(part).height());
                minimumY = part.position.y() + schematicPartSize(part).height() + 76.;
            }
        }
        const double shift = onGrid(std::max(0., availableTop - groupTop));
        if (shift > 0.) for (const auto &layer : layers)
            for (const int member : layer) parts[member].position.ry() += shift;
        finalBottom = groupBottom + shift;
        availableTop = finalBottom + 144.;
    }
    if (finalBottom > bottom) {
        const double shift = onGrid(finalBottom - bottom);
        for (int i = 0; i < parts.size(); ++i)
            if (!positioned[i] && parts[i].position.y() > bottom) parts[i].position.ry() += shift;
    }
}

QJsonObject SchematicDocument::toJson() const {
    QJsonArray symbols, edges;
    for (const auto &part : parts) {
        QJsonArray pins;
        for (const auto &pin : part.pins) {
            QJsonObject entry{{"id", pin.id}, {"label", pin.label}};
            if (pin.side) entry.insert("side", pin.side);
            if (pin.row >= 0) entry.insert("row", pin.row);
            pins.append(entry);
        }
        symbols.append(QJsonObject{{"id", part.id}, {"type", part.type}, {"symbol", part.symbol},
            {"reference", part.reference}, {"label", part.label}, {"value", part.value},
            {"position", QJsonArray{part.position.x(), part.position.y()}}, {"pins", pins}});
    }
    for (const auto &net : nets) {
        QJsonArray pins;
        for (const auto &pin : net.pins) pins.append(pinJson(pin));
        QJsonObject row{{"id", net.id}, {"name", net.name}, {"pins", pins}};
        if (!net.route.isEmpty()) row.insert("route", routeJson(net.route));
        edges.append(row);
    }
    return {{"format", "robomost-schematic"}, {"version", 1}, {"title", title}, {"note", note},
            {"parts", symbols}, {"nets", edges}};
}

bool SchematicDocument::fromJson(const QJsonObject &json, SchematicDocument *document, QString *error) {
    if (!document || json.value("format") != "robomost-schematic" || json.value("version") != 1 ||
        !json.value("parts").isArray() || !json.value("nets").isArray())
        return fail(error, "Неподдерживаемый формат принципиальной схемы.");
    SchematicDocument parsed;
    parsed.title = json.value("title").toString().left(160);
    parsed.note = json.value("note").toString().left(350);
    const auto parts = json.value("parts").toArray();
    const auto nets = json.value("nets").toArray();
    if (parts.size() > MaxParts || nets.size() > MaxNets) return fail(error, "Слишком большая схема.");
    QSet<QString> ids, allowed;
    for (const auto &entry : parts) {
        const auto row = entry.toObject();
        const auto id = row.value("id").toString();
        const auto pos = row.value("position").toArray();
        const auto pins = row.value("pins").toArray();
        if (!validId(id) || ids.contains(id) || pos.size() != 2 || !pos[0].isDouble() || !pos[1].isDouble() ||
            !validPosition({pos[0].toDouble(), pos[1].toDouble()}) || !row.value("pins").isArray() || pins.size() > 850)
            return fail(error, "Некорректный компонент на схеме.");
        ids.insert(id);
        const auto symbol = row.value("symbol").toString();
        SchematicPart part{id, row.value("type").toString().left(128), symbolFor(symbol),
            row.value("reference").toString().left(18), row.value("label").toString().left(100),
            row.value("value").toString().left(80), {pos[0].toDouble(), pos[1].toDouble()}, {}};
        if (part.symbol != "module" && pins.size() > 4) part.symbol = "module";
        QSet<int> pinLocations;
        for (const auto &p : pins) {
            const auto pin = p.toObject();
            const auto pid = pin.value("id").toString();
            const auto key = PinRef{id, pid}.key();
            if (!validId(pid) || allowed.contains(key)) return fail(error, "Некорректный вывод компонента.");
            allowed.insert(key);
            const int side = pin.value("side").toInt(), row = pin.value("row").toInt(-1);
            if (pin.contains("side") || pin.contains("row")) {
                if (part.symbol != "module" || (side != -1 && side != 1) || row < 0 || row >= 850)
                    return fail(error, "Некорректный вывод компонента.");
                const int location = 2 * row + (side > 0);
                if (pinLocations.contains(location)) return fail(error, "Некорректный вывод компонента.");
                pinLocations.insert(location);
            }
            part.pins.append({pid, pin.value("label").toString().left(90), side, row});
        }
        parsed.parts.append(part);
    }
    QSet<QString> netIds, netNames;
    for (const auto &entry : nets) {
        const auto row = entry.toObject();
        const auto id = row.value("id").toString();
        const auto name = row.value("name").toString();
        auto net = SchematicNet{id, name, {}, {}};
        const auto displayName = name.isEmpty() ? id : name;
        if (!validId(id) || name.size() > 40 || netIds.contains(id) || netNames.contains(displayName))
            return fail(error, "Повторяется имя электрической цепи.");
        netIds.insert(id);
        netNames.insert(displayName);
        for (const auto &p : row.value("pins").toArray()) {
            const auto ref = readPin(p);
            if (!allowed.remove(ref.key())) return fail(error, "Вывод отсутствует или уже занят другой цепью.");
            net.pins.append(ref);
        }
        if (net.pins.size() < 2) return fail(error, "Цепь должна соединять хотя бы два вывода.");
        if (row.contains("route") && !readRoute(row.value("route"), net))
            return fail(error, "Некорректный маршрут провода.");
        parsed.nets.append(net);
    }
    *document = parsed;
    return true;
}

bool SchematicDocument::save(const QString &path, QString *error) const {
    QSaveFile file(path);
    const auto bytes = QJsonDocument(toJson()).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return fail(error, file.errorString());
    return true;
}

bool SchematicDocument::load(const QString &path, SchematicDocument *document, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return fail(error, file.errorString());
    if (file.size() > 40 * 1024 * 1024) return fail(error, "Схема превышает 40 МБ.");
    QJsonParseError parse;
    const auto json = QJsonDocument::fromJson(file.readAll(), &parse);
    if (parse.error != QJsonParseError::NoError) return fail(error, parse.errorString());
    return fromJson(json.object(), document, error);
}

}
