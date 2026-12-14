#pragma once
#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QString>

namespace studio { namespace arduino {
inline constexpr char wireJunctionType[] = "wire-junction";
inline constexpr char wireJunctionPin[] = "j";

struct PinRef {
    QString componentId, pinId;
    QString key() const { return componentId + QLatin1Char(':') + pinId; }
    bool operator==(const PinRef &other) const { return componentId == other.componentId && pinId == other.pinId; }
};
struct CircuitComponent {
    QString id, typeId;
    int version = 1;
    QPointF position;
    double rotation = 0;
    QJsonObject parameters;
};
struct CircuitWire {
    QString id;
    PinRef from, to;
    QColor color = QColor(QStringLiteral("#dd3c40"));
    QList<QPointF> route;
    bool automaticColor = false;
};
class CircuitDocument {
public:
    QString boardId = QStringLiteral("uno");
    // New projects connect male component leads placed in breadboard holes.
    // Legacy v1 projects retain explicit-wire topology until the user opts in.
    bool physicalContactsEnabled = true;
    QMap<QString, QString> sources;
    QMap<QString, QString> libraries;
    QList<CircuitComponent> components;
    QList<CircuitWire> wires;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &json, CircuitDocument *document, QString *error = nullptr);
    bool save(const QString &path, QString *error = nullptr) const;
    static bool load(const QString &path, CircuitDocument *document, QString *error = nullptr);
    // Recognize old extensionless saves without treating arbitrary JSON as a circuit.
    static bool isCircuitFile(const QString &path);
    CircuitComponent *component(const QString &id);
    const CircuitComponent *component(const QString &id) const;
    QPointF pinPosition(const PinRef &pin) const;
    static bool validSourceName(const QString &name);
    static QString newId();
};
}}
