#pragma once
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QStringList>

namespace studio::ProjectImport {
struct Prepared {
    QJsonObject scene;
    QString directory;
    QString title;
    QStringList sourceFiles;
    QStringList assetFiles;
    QMap<int, QString> programs;
    QMap<int, QString> kinds;
    QMap<int, QString> sourceRoots;
    QMap<int, QJsonObject> blocks;
    QMap<int, QString> blockFiles;
    QList<int> addedRobots;
};

struct SceneMerge {
    QJsonObject scene;
    QMap<int, int> robotIds;
    QList<int> addedRobots;
};

// Merge participants while retaining the current field and existing robot
// placement. A known source identity may reuse previously assigned global IDs.
bool mergeRobots(const QJsonObject &currentScene, const QJsonObject &incomingScene,
                 const QMap<int, int> &knownIds, SceneMerge *result, QString *error = nullptr);

// Prepare an independent copy. Failure never changes the current scene or an
// existing file. On success the caller owns directory and may remove it if the
// final UI commit fails.
bool prepare(const QString &path, const QString &projectDirectory,
             const QJsonObject &currentScene, Prepared *result, QString *error = nullptr);
}
