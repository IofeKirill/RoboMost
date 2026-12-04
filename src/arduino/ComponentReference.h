#pragma once

#include <QJsonObject>
#include <QStringList>

namespace studio { namespace arduino {

// Content for the same right-hand help pane used by the code command browser.
// Pin identities always come from the live electrical catalog.
class ComponentReference {
public:
    static QJsonObject entry(const QString &typeId);
    static QString helpHtml(const QString &typeId, bool light);
    static QStringList allIds();
};

}}
