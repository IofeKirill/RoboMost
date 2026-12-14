#include "app/EV3PythonCompiler.h"
#include <QCoreApplication>
#include <QFile>
#include <QDebug>
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc != 2) return 2;
    QFile src;
    if (!src.open(stdin, QIODevice::ReadOnly)) return 3;
    auto r=EV3PythonCompiler::compile(QString::fromUtf8(src.readAll()), {{"controller","EV3"}}, app.arguments().at(1));
    if (!r.error.isEmpty()) { qCritical().noquote() << r.line << r.error; return 1; }
    QFile out; out.open(stdout, QIODevice::WriteOnly);
    out.write(r.program.isEmpty() ? r.nativeSource.toUtf8() : r.program);
    return 0;
}
