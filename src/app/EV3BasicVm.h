#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMap>

namespace EV3VmSyntax { struct Program; }

namespace studio::EV3BasicCompiler {
QByteArray compileVm(const EV3VmSyntax::Program &syntax, const QMap<QString, QString> &aliases,
                     const QJsonObject &devices);
}
