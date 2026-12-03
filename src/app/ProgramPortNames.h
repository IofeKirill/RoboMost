#pragma once

#include "PortDeclarations.h"
#include <QStringList>

namespace studio {

class CodeEditor;

namespace ProgramPortNames {
QJsonObject read(const CodeEditor *code, const QJsonObject &robot);
QStringList identifiers(const QJsonObject &names);
PortDeclarationUpdate prepare(const CodeEditor *code, const QJsonObject &robot, const QJsonObject &names);
void apply(CodeEditor *code, const PortDeclarationUpdate &update, const QJsonObject &names);
}

}
