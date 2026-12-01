#pragma once
#include "PortDeclarations.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace studio {
class NXCCompiler {
  public:
    static QString starter();
    static QJsonArray catalog();
    static QString runtimeDirectory();
    static QString prepareSource(const QString &source, const QString &directory,
                                 const QJsonObject &robot, QString *error = nullptr);
    static QString prepareText(const QString &text, const QString &filename, const QString &directory,
                               const QJsonObject &robot, QString *error = nullptr);
    static PortDeclarationUpdate synchronizeAliases(const QString &source, const QJsonObject &robot, bool programOwned = false);
    static QString executable(QString *error = nullptr);
    static QString brickCompiler(QString *error = nullptr) { return executable(error); }
    static QStringList brickArguments(const QString &source, const QString &output, bool enhancedFirmware = false);
    static bool compileBrick(const QString &source, const QString &directory,
                             QString *binary, QString *diagnostics = nullptr);
};
} // namespace studio
