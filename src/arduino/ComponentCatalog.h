#pragma once

#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QString>
#include <QStringList>

namespace studio { namespace arduino {

struct PinDefinition {
    QString id;
    QString label;
    QPointF position;
};

struct ComponentDefinition {
    QString id;
    QString name;
    QString category;
    QString model;
    int version = 1;
    QList<PinDefinition> pins;
    QJsonObject defaults;
    bool implemented = false;
    bool catalogVisible = true;
    bool insertable = false;
    QString status;
    QStringList libraries;
};

class ComponentCatalog {
public:
    static const QList<ComponentDefinition>& all();
    static const ComponentDefinition* find(const QString& id);
};

}}
