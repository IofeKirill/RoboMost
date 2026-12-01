#pragma once

#include <QJsonValue>
#include <QJsonObject>
#include <QMap>
#include <QList>
#include <QString>
#include <QStringList>

namespace studio {

struct SensorModeInfo {
    QString id;
    QString title;
};

struct SensorTypeInfo {
    QString id;
    QString title;
    QList<SensorModeInfo> modes;
    QString settingsHint;
    bool external = false;
    bool physicalSupported = true;
};

// A single catalog for the port dialog, device picker and mode descriptions.
class SensorCatalog {
  public:
    static const QList<SensorTypeInfo> &all();
    static QList<SensorTypeInfo> forRobot(const QJsonObject &robot);
    static SensorTypeInfo find(const QString &type);
    static SensorTypeInfo find(const QString &type, const QString &platform);
    static SensorTypeInfo find(const QString &type, const QJsonObject &robot);
    static QString normaliseType(const QString &type);
    static QString normaliseMode(const QString &type, const QJsonValue &mode);
    static QString normaliseMode(const QString &type, const QJsonValue &mode, const QJsonObject &robot);
    static QJsonObject applyInitialModes(QJsonObject robot, const QJsonObject &modes);
    static QString imagePath(const QString &type, const QString &direction = QStringLiteral("down"));
    static QString aliasError(const QStringList &names);
    static bool isIdentifier(const QString &name);
    static QString validatePortNames(const QJsonObject &robot);
    static QMap<QString, QString> portAliases(const QJsonObject &robot);
};

} // namespace studio
