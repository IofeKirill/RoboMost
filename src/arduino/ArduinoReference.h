#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QPair>

namespace studio { namespace arduino {

// Offline data are generated from the pinned SDK, never from a user's sketch.
// The catalogue describes an API; it does not claim every peripheral is modeled.
class ArduinoReference {
public:
    static QJsonArray commands();
    static const QList<QPair<QString, QStringList>> &basicGroups();
    static QJsonArray completionCommands();
    static QJsonObject find(const QString &id);
    static QJsonObject coverage();
    static QString helpHtml(const QJsonObject &command, bool light);
};

}}
