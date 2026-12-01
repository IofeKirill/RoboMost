#pragma once

#include "CircuitDocument.h"

#include <QSizeF>

namespace studio::arduino {
struct SchematicPin {
    QString id, label;
};
struct SchematicPart {
    QString id, type, symbol, reference, label, value;
    QPointF position;
    QList<SchematicPin> pins;
};
struct SchematicNet {
    QString id, name;
    QList<PinRef> pins;
};

class SchematicDocument {
public:
    QString title = QStringLiteral("Принципиальная схема");
    QString note;
    QList<SchematicPart> parts;
    QList<SchematicNet> nets;

    static SchematicDocument fromCircuit(const CircuitDocument &circuit);
    static SchematicDocument fromUno(const QJsonObject &pins);
    static SchematicPart catalogPart(const QString &type, const QString &id);
    bool addPart(const QString &type, QPointF position);
    bool connectPins(const PinRef &a, const PinRef &b);
    void removePart(const QString &id);
    void disconnectPin(const PinRef &pin);
    void arrange();
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &json, SchematicDocument *document, QString *error = nullptr);
    bool save(const QString &path, QString *error) const;
    static bool load(const QString &path, SchematicDocument *document, QString *error);
};
QSizeF schematicPartSize(const SchematicPart &part);
bool schematicPinsOnRight(const SchematicPart &part);
}
