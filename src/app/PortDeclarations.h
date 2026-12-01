#pragma once

#include <QJsonObject>
#include <QString>

namespace studio {

struct PortDeclarationUpdate {
    QString text;
    QString error;
    bool changed = false;
};

class PortDeclarations {
  public:
    static PortDeclarationUpdate synchronize(const QString &source, const QJsonObject &robot, bool programOwned = false);
    static QJsonObject readNames(const QString &source, bool programOnly = false);
    static QJsonObject programConfiguration(const QString &source, const QJsonObject &robot);
    // Shared by the visible source block and the forced include used by every translation unit.
    static QString guardedDeclarations(const QJsonObject &robot, QString *error = nullptr);
};

} // namespace studio
