#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace EV3VmSyntax { struct Program; }

namespace EV3VmCompiler {

struct Result {
    QByteArray program;
    QString nativeReason;
    int line = 0;
};

// An empty program requests the normal ARM C++ compiler. It validates both
// unsupported language features and source errors with its usual diagnostics.
Result compile(const QString &source, const QJsonObject &robotConfiguration);
Result compilePythonSyntax(const EV3VmSyntax::Program &syntax, const QJsonObject &robotConfiguration);
Result compileBasicSyntax(const EV3VmSyntax::Program &syntax, const QJsonObject &robotConfiguration);

}
