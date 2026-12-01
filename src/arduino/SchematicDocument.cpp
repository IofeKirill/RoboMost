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

namespace studio::arduino {
namespace {
constexpr int MaxParts = 5000;
constexpr int MaxNets = 60000;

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
    return {};
}
QJsonObject pinJson(const PinRef &pin) { return {{"part", pin.componentId}, {"pin", pin.pinId}}; }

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
    const auto rows = rightOnly || part.type.isEmpty() ? part.pins.size() : (part.pins.size() + 1) / 2;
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
            if (!def) continue;
            if (def->model == "ground") name = "GND";
            if (def->model == "arduino" && (pin.pinId == "5V" || pin.pinId == "3V3" || pin.pinId == "GND") &&
                name.isEmpty()) name = pin.pinId;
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
        if (!def) continue;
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
                return rank(a) < rank(b);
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

bool SchematicDocument::connectPins(const PinRef &a, const PinRef &b) {
    if (a == b || nets.size() >= MaxNets) return false;
    const auto present = [&](const PinRef &pin) {
        return std::any_of(parts.cbegin(), parts.cend(), [&](const auto &p) {
            return p.id == pin.componentId && hasPin(p, pin.pinId);
        });
    };
    if (!present(a) || !present(b)) return false;
    const auto containing = [&](const PinRef &pin) {
        for (int i = 0; i < nets.size(); ++i) if (nets[i].pins.contains(pin)) return i;
        return -1;
    };
    const int first = containing(a), second = containing(b);
    if (first >= 0 && first == second) return false;
    if (first < 0 && second < 0) nets.append({nextNet(nets), {}, {a, b}});
    else if (first < 0) nets[second].pins.append(a);
    else if (second < 0) nets[first].pins.append(b);
    else {
        nets[first].pins.append(nets[second].pins);
        if (nets[first].name.isEmpty()) nets[first].name = nets[second].name;
        nets.removeAt(second);
    }
    return true;
}

void SchematicDocument::disconnectPin(const PinRef &pin) {
    for (int i = int(nets.size()) - 1; i >= 0; --i) {
        if (nets[i].pins.removeAll(pin) && nets[i].pins.size() < 2) nets.removeAt(i);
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
    struct Neighbor { int index; int priority; };
    QList<QList<Neighbor>> adjacent(parts.size());
    QHash<QString, int> index;
    for (int i = 0; i < parts.size(); ++i) index.insert(parts[i].id, i);
    for (const auto &net : nets) {
        int first = -1;
        QSet<int> found;
        const int priority = net.name == "5V" || net.name == "3V3" ? 0 : net.name.startsWith("GND") ? 2 : 1;
        for (const auto &pin : net.pins) {
            const auto part = index.value(pin.componentId, -1);
            if (part < 0 || found.contains(part)) continue;
            found.insert(part);
            if (first < 0) first = part;
            else {
                adjacent[first].append({part, priority});
                adjacent[part].append({first, priority});
            }
        }
    }
    for (auto &neighbors : adjacent) {
        std::sort(neighbors.begin(), neighbors.end(), [](auto a, auto b) {
            return std::pair(a.priority, a.index) < std::pair(b.priority, b.index);
        });
    }
    // Follow the graph to keep each circuit together. Starting at its board
    // and leaving ground returns for last makes the signal direction readable.
    QList<int> roots;
    for (int i = 0; i < parts.size(); ++i)
        if (schematicPinsOnRight(parts[i])) roots.append(i);
    for (int i = 0; i < parts.size(); ++i) roots.append(i);
    QList<int> order;
    QList<bool> placed(parts.size(), false);
    for (int root : roots) {
        QList<int> pending{root};
        while (!pending.isEmpty()) {
            const auto part = pending.takeLast();
            if (placed[part]) continue;
            placed[part] = true;
            order.append(part);
            for (auto it = adjacent[part].crbegin(); it != adjacent[part].crend(); ++it)
                if (!placed[it->index]) pending.append(it->index);
        }
    }

    const auto pinOffset = [](const auto &part) {
        return part.symbol == "module" ? 25. : schematicPartSize(part).height() / 2.;
    };
    const int columns = parts.size() <= 4 ? std::max(1, int(parts.size())) :
        std::clamp(int(std::ceil(std::sqrt(double(parts.size())))), 3, 6);
    double y = 100.;
    for (int base = 0; base < order.size(); base += columns) {
        double x = 96., baseline = y, bottom = y;
        const int end = std::min(base + columns, int(order.size()));
        for (int i = base; i < end; ++i) baseline = std::max(baseline, y + pinOffset(parts[order[i]]));
        baseline = std::ceil(baseline / 12.) * 12.;
        for (int i = base; i < end; ++i) {
            auto &part = parts[order[i]];
            const auto size = schematicPartSize(part);
            part.position = {x, baseline - pinOffset(part)};
            x += size.width() + 96.;
            bottom = std::max(bottom, part.position.y() + size.height());
        }
        y = bottom + 96.;
    }
}

QJsonObject SchematicDocument::toJson() const {
    QJsonArray symbols, edges;
    for (const auto &part : parts) {
        QJsonArray pins;
        for (const auto &pin : part.pins) pins.append(QJsonObject{{"id", pin.id}, {"label", pin.label}});
        symbols.append(QJsonObject{{"id", part.id}, {"type", part.type}, {"symbol", part.symbol},
            {"reference", part.reference}, {"label", part.label}, {"value", part.value},
            {"position", QJsonArray{part.position.x(), part.position.y()}}, {"pins", pins}});
    }
    for (const auto &net : nets) {
        QJsonArray pins;
        for (const auto &pin : net.pins) pins.append(pinJson(pin));
        edges.append(QJsonObject{{"id", net.id}, {"name", net.name}, {"pins", pins}});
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
        for (const auto &p : pins) {
            const auto pin = p.toObject();
            const auto pid = pin.value("id").toString();
            const auto key = PinRef{id, pid}.key();
            if (!validId(pid) || allowed.contains(key)) return fail(error, "Некорректный вывод компонента.");
            allowed.insert(key);
            part.pins.append({pid, pin.value("label").toString().left(90)});
        }
        parsed.parts.append(part);
    }
    QSet<QString> netIds, netNames;
    for (const auto &entry : nets) {
        const auto row = entry.toObject();
        const auto id = row.value("id").toString();
        const auto name = row.value("name").toString();
        auto net = SchematicNet{id, name, {}};
        const auto displayName = name.isEmpty() ? id : name;
        if (!validId(id) || name.size() > 40 || netIds.contains(id) || netNames.contains(displayName))
            return fail(error, "Повторяется имя электрической цепи.");
        netIds.insert(id);
        netNames.insert(displayName);
        for (const auto &p : row.value("pins").toArray()) {
            const auto pin = p.toObject();
            const PinRef ref{pin.value("part").toString(), pin.value("pin").toString()};
            if (!allowed.remove(ref.key())) return fail(error, "Вывод отсутствует или уже занят другой цепью.");
            net.pins.append(ref);
        }
        if (net.pins.size() < 2) return fail(error, "Цепь должна соединять хотя бы два вывода.");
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
