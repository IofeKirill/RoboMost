#include "CircuitDocument.h"
#include "ComponentCatalog.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTransform>
#include <QUuid>
#include <cmath>

namespace studio { namespace arduino {
namespace {
QJsonObject storedParameters(const CircuitComponent &component) {
    auto params = component.parameters;
    if (ComponentCatalog::fixedBattery(component.typeId))
        params["voltage"] = ComponentCatalog::find(component.typeId)->defaults.value("voltage");
    return params;
}
QJsonArray point(const QPointF &p) { return QJsonArray{p.x(), p.y()}; }
bool readPoint(const QJsonValue &v, QPointF *p) {
    const auto a = v.toArray();
    if (a.size() != 2 || !a[0].isDouble() || !a[1].isDouble() ||
        !std::isfinite(a[0].toDouble()) || !std::isfinite(a[1].toDouble())) return false;
    *p = QPointF(a[0].toDouble(), a[1].toDouble()); return true;
}
QJsonObject refJson(const PinRef &p) { return {{"component", p.componentId}, {"pin", p.pinId}}; }
PinRef readRef(const QJsonValue &v) { const auto o = v.toObject(); return {o.value("component").toString(), o.value("pin").toString()}; }
bool fail(QString *error, const QString &message) { if (error) *error = message; return false; }
bool validId(const QString &id) { return !id.isEmpty() && id.size() <= 128 && !id.contains(':') && !id.contains(QChar::Null); }
}
QString CircuitDocument::newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
bool CircuitDocument::validSourceName(const QString &name) {
    static const QRegularExpression re(QStringLiteral("^[\\p{L}\\p{N}_][\\p{L}\\p{N}_.-]*\\.(ino|cpp|c|h|hpp)$"));
    return name.size() <= 160 && re.match(name).hasMatch() && !name.contains(QStringLiteral(".."));
}
CircuitComponent *CircuitDocument::component(const QString &id) {
    for (auto &c : components) if (c.id == id) return &c;
    return nullptr;
}
const CircuitComponent *CircuitDocument::component(const QString &id) const {
    for (const auto &c : components) if (c.id == id) return &c;
    return nullptr;
}
QPointF CircuitDocument::pinPosition(const PinRef &p) const {
    const auto *c = component(p.componentId); if (!c) return {};
    const auto *d = ComponentCatalog::find(c->typeId); if (!d) return c->position;
    for (const auto &pin : d->pins) if (pin.id == p.pinId) {
        QTransform t; t.rotate(c->rotation); return c->position + t.map(pin.position);
    }
    return c->position;
}
QJsonObject CircuitDocument::toJson() const {
    QJsonObject sourceJson, libraryJson;
    for (auto it = sources.cbegin(); it != sources.cend(); ++it) sourceJson.insert(it.key(), it.value());
    for (auto it = libraries.cbegin(); it != libraries.cend(); ++it) libraryJson.insert(it.key(), it.value());
    QJsonArray cc, ww;
    for (const auto &c : components) cc.append(QJsonObject{{"id", c.id}, {"type", c.typeId},
        {"version", c.version}, {"position", point(c.position)}, {"rotation", c.rotation}, {"parameters", storedParameters(c)}});
    for (const auto &w : wires) {
        QJsonArray route; for (const auto &p : w.route) route.append(point(p));
        QJsonObject entry{{"id", w.id}, {"from", refJson(w.from)}, {"to", refJson(w.to)},
                          {"color", w.color.name(QColor::HexArgb)}, {"route", route}};
        if (w.automaticColor) entry.insert("automaticColor", true);
        ww.append(entry);
    }
    return {{"format", "robomost-arduino-circuit"}, {"formatVersion", 2}, {"board", boardId},
            {"physicalContacts", physicalContactsEnabled},
            {"sources", sourceJson}, {"libraries", libraryJson}, {"components", cc}, {"wires", ww}};
}
bool CircuitDocument::fromJson(const QJsonObject &json, CircuitDocument *document, QString *error) {
    if (!document) return fail(error, QStringLiteral("Не указан документ схемы."));
    const int formatVersion = json.value("formatVersion").toInt();
    if (json.value("format").toString() != QStringLiteral("robomost-arduino-circuit") || (formatVersion != 1 && formatVersion != 2))
        return fail(error, QStringLiteral("Неподдерживаемый формат или версия проекта Arduino."));
    CircuitDocument parsed;
    if (formatVersion == 2 && !json.value("physicalContacts").isBool())
        return fail(error, QStringLiteral("Повреждён режим контактов макетной платы."));
    parsed.physicalContactsEnabled = formatVersion == 2 && json.value("physicalContacts").toBool();
    parsed.boardId = json.value("board").toString();
    if (!QStringList{"uno", "nano", "nano-old", "mega"}.contains(parsed.boardId))
        return fail(error, QStringLiteral("Неизвестный профиль Arduino: ") + parsed.boardId);
    if (!json.value("sources").isObject() || !json.value("libraries").isObject() ||
        !json.value("components").isArray() || !json.value("wires").isArray())
        return fail(error, QStringLiteral("В проекте отсутствуют исходники, библиотеки или схема."));
    const auto sourcesJson = json.value("sources").toObject();
    for (auto it = sourcesJson.constBegin(); it != sourcesJson.constEnd(); ++it) {
        if (!validSourceName(it.key()) || !it.value().isString())
            return fail(error, QStringLiteral("Недопустимое имя исходного файла: ") + it.key());
        parsed.sources.insert(it.key(), it.value().toString());
    }
    const auto librariesJson = json.value("libraries").toObject();
    for (auto it = librariesJson.constBegin(); it != librariesJson.constEnd(); ++it) {
        if (it.key().trimmed().isEmpty() || !it.value().isString())
            return fail(error, QStringLiteral("Повреждён список библиотек проекта."));
        parsed.libraries.insert(it.key(), it.value().toString());
    }
    const auto componentsJson = json.value("components").toArray();
    const auto wiresJson = json.value("wires").toArray();
    if (componentsJson.size() > 5000 || wiresJson.size() > 20000)
        return fail(error, QStringLiteral("Превышен безопасный размер схемы."));
    QSet<QString> componentIds, wireIds;
    int totalKnownPins = 0;
    for (const auto &value : componentsJson) {
        if (!value.isObject()) return fail(error, QStringLiteral("Повреждён элемент схемы."));
        const auto o = value.toObject(); CircuitComponent c;
        c.id = o.value("id").toString(); c.typeId = o.value("type").toString(); c.version = o.value("version").toInt();
        c.rotation = o.value("rotation").toDouble(); c.parameters = o.value("parameters").toObject();
        if (!validId(c.id) || componentIds.contains(c.id) || c.typeId.isEmpty() || c.version < 1 ||
            !std::isfinite(c.rotation) || !readPoint(o.value("position"), &c.position) || !o.value("parameters").isObject())
            return fail(error, QStringLiteral("Повреждён или повторяется компонент: ") + c.id);
        const auto *definition = ComponentCatalog::find(c.typeId);
        c.parameters = storedParameters(c);
        if (formatVersion == 1 && c.typeId == QLatin1String("breadboard-full") && definition) {
            // The supplied full-board image has 64 terminal columns and two
            // 25-hole segments per rail. Old v1 projects used a 63/31+32 drawing.
            // Change only historical topology values; unsupported custom values
            // remain explicit and are rejected by the solver as before.
            for (const auto &entry : QList<QPair<QString, int>>{{"rows", 63}, {"railSplitAt", 32}})
                if (!c.parameters.contains(entry.first) || c.parameters.value(entry.first).toInt(-1) == entry.second)
                    c.parameters.insert(entry.first, definition->defaults.value(entry.first));
            if (definition->defaults.contains("railHoles")) c.parameters.insert("railHoles", definition->defaults.value("railHoles"));
        }
        if (definition) {
            totalKnownPins += definition->pins.size();
            if (totalKnownPins > 20000)
                return fail(error, QStringLiteral("Слишком много контактов схемы: предел 20000."));
        }
        componentIds.insert(c.id); parsed.components.append(c);
    }
    for (const auto &value : wiresJson) {
        const auto o = value.toObject(); CircuitWire w;
        w.id = o.value("id").toString(); w.from = readRef(o.value("from")); w.to = readRef(o.value("to"));
        if (formatVersion == 1) for (PinRef *pin : {&w.from, &w.to}) {
            const auto *c = parsed.component(pin->componentId);
            const auto *definition = c ? ComponentCatalog::find(c->typeId) : nullptr;
            if (!c || c->typeId != QLatin1String("breadboard-full") || !definition ||
                definition->defaults.value("railHoles").toInt() != 50) continue;
            static const QRegularExpression rail(QStringLiteral("^([LR][+-])(\\d+)$"));
            const auto match = rail.match(pin->pinId);
            if (!match.hasMatch()) continue;
            const int old = match.captured(2).toInt();
            if (old >= 1 && old <= 63) {
                const int current = old <= 31 ? 1 + qRound(double(old - 1) * 24 / 30)
                                              : 26 + qRound(double(old - 32) * 24 / 31);
                pin->pinId = match.captured(1) + QString::number(current);
            }
        }
        w.color = QColor(o.value("color").toString());
        w.automaticColor = o.value("automaticColor").toBool();
        if (!validId(w.id) || wireIds.contains(w.id) || !w.color.isValid() ||
            !componentIds.contains(w.from.componentId) || !componentIds.contains(w.to.componentId) ||
            w.from.pinId.isEmpty() || w.to.pinId.isEmpty() || !o.value("route").isArray())
            return fail(error, QStringLiteral("Повреждён провод или ссылка на контакт: ") + w.id);
        for(const auto &pin:QList<PinRef>{w.from,w.to}) {
            const auto *c=parsed.component(pin.componentId); const auto *definition=ComponentCatalog::find(c->typeId);
            if(definition&&definition->version==c->version) {
                bool found=false; for(const auto &known:definition->pins) if(known.id==pin.pinId) { found=true; break; }
                if(!found) return fail(error,QStringLiteral("Отсутствующий вывод компонента: ")+pin.key());
            }
        }
        const auto route = o.value("route").toArray();
        if (route.size() > 1000) return fail(error, QStringLiteral("Слишком длинный маршрут провода."));
        for (const auto &v : route) { QPointF p; if (!readPoint(v, &p)) return fail(error, QStringLiteral("Повреждён маршрут провода.")); w.route.append(p); }
        wireIds.insert(w.id); parsed.wires.append(w);
    }
    *document = parsed; if (error) error->clear(); return true;
}
bool CircuitDocument::save(const QString &path, QString *error) const {
    CircuitDocument validated;
    if (!fromJson(toJson(), &validated, error)) return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return fail(error, f.errorString());
    const auto bytes = QJsonDocument(toJson()).toJson(QJsonDocument::Indented);
    if (f.write(bytes) != bytes.size() || !f.commit()) return fail(error, f.errorString());
    if (error) error->clear();
    return true;
}
bool CircuitDocument::load(const QString &path, CircuitDocument *document, QString *error) {
    QFile f(path); if (!f.open(QIODevice::ReadOnly)) return fail(error, f.errorString());
    if (f.size() > 32 * 1024 * 1024) return fail(error, QStringLiteral("Файл схемы превышает 32 МиБ."));
    QJsonParseError e; const auto json = QJsonDocument::fromJson(f.readAll(), &e);
    if (e.error != QJsonParseError::NoError || !json.isObject()) return fail(error, QStringLiteral("Ошибка JSON проекта: ") + e.errorString());
    return fromJson(json.object(), document, error);
}
bool CircuitDocument::isCircuitFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 32 * 1024 * 1024) return false;
    QJsonParseError error;
    const auto json = QJsonDocument::fromJson(file.readAll(), &error);
    return error.error == QJsonParseError::NoError && json.isObject() &&
        json.object().value(QStringLiteral("format")).toString() == QStringLiteral("robomost-arduino-circuit");
}
}}
