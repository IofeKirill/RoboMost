#pragma once

#include "PortDeclarations.h"
#include <QStringList>

namespace studio {

class CodeEditor;

namespace ProgramPortNames {
QJsonObject read(const CodeEditor *code, const QJsonObject &robot);
QStringList identifiers(const QJsonObject &names);
PortDeclarationUpdate prepare(const CodeEditor *code, const QJsonObject &robot, const QJsonObject &names);
PortDeclarationUpdate prepareDevices(const CodeEditor *code, const QJsonObject &robot,
                                     const QJsonObject &names, bool namesChanged);
void apply(CodeEditor *code, const PortDeclarationUpdate &update, const QJsonObject &names,
           const QJsonObject &configuration = {});
}

}
