#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace EV3VmCompiler {

struct Result {
    QByteArray program;
    QString nativeReason;
};

// An empty program requests the normal ARM C++ compiler. It validates both
// unsupported language features and source errors with its usual diagnostics.
Result compile(const QString &source, const QJsonObject &robotConfiguration);

}
