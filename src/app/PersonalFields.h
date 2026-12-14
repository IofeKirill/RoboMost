#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>

namespace studio { namespace PersonalFields {
struct Entry { QString title, path; };
QList<Entry> all();
bool remove(const QString &path, QString *error);
bool save(QJsonObject scene, const QString &existingPath, const QString &title,
          QString *savedPath, QJsonObject *savedScene, QString *error);
}}
