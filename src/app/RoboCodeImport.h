#pragma once

#include <QJsonObject>
#include <QList>
#include <QStringList>

namespace studio::RoboCodeImport {
bool supportedExtension(const QString &path);
bool load(const QString &path, QList<QJsonObject> *projects, QStringList *warnings, QString *error);
} // namespace studio::RoboCodeImport
