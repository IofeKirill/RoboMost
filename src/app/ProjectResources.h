#pragma once
#include <QJsonObject>
#include <QMap>
#include <QStringList>

namespace studio {
class ProjectResources {
  public:
    static bool writePortHeader(const QJsonObject &robot, const QString &path, QString *error = nullptr);
    static bool writeDeviceConfig(const QJsonObject &robot, const QString &path, QString *error = nullptr);
    static bool stageAssets(const QString &projectDirectory, const QStringList &assets,
                            const QString &buildDirectory, QString *error = nullptr);
    static QMap<QString, QString> stagedFiles(const QString &buildDirectory);
    static bool safeRelativePath(const QString &path);
};
} // namespace studio
