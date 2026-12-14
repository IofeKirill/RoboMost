#pragma once
#include "PortDeclarations.h"
#include <QStringList>

namespace studio {
struct PythonCommandInsertion {
    QString snippet;
    int importOffset;
    QString imports;
};

class PythonPortDeclarations {
  public:
    static PortDeclarationUpdate synchronize(const QString &source, const QJsonObject &robot, bool programOwned = false);
    static QJsonObject readNames(const QString &source, const QJsonObject &robot);
    static QString validatePortNames(const QJsonObject &robot);
    static QString importCommandModule(const QString &source, const QJsonObject &robot, const QString &snippet);
    static PythonCommandInsertion commandInsertion(const QString &source, const QJsonObject &robot,
                                                    const QString &snippet, const QStringList &requiredImports = {});
};
} // namespace studio
