#pragma once

#include <QJsonObject>
#include <QList>
#include <QStringList>

namespace studio::arduino {
struct UnoSignal {
    QString id, label, pin, constant, waterConstant;
    QStringList choices;
};
struct UnoDevice {
    QString key, label;
    QList<UnoSignal> connections;
};
const QList<UnoDevice> &unoDevices();
bool normalizeUnoPins(const QJsonValue &input, QJsonObject *pins, QString *error = nullptr);
QString unoPinsHeader(const QJsonObject &pins, bool water = false);
QString unoRobotStarter();
}
