#pragma once

#include "EV3VmCompiler.h"
#include <QJsonArray>

namespace EV3PythonCompiler {

struct Result {
    QByteArray program;
    QString error;
    int line = 0;
    QString nativeSource{};
    QString nativeCommand{};
    QJsonObject robotConfiguration{};
};

// The host Python interpreter parses the source as an AST. Student code is never executed.
enum class Target { Brick, Simulation };
Result compile(const QString &source, const QJsonObject &robotConfiguration,
               const QString &pythonExecutable, Target target = Target::Brick);
QString sourceForPath(QString nativeSource, const QString &path);
QJsonArray editorDiagnostics(const QJsonArray &diagnostics);
QJsonArray commandCatalog();

}
