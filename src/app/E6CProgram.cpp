#include "E6CProgram.h"

#include "ApplicationPaths.h"
#include "Localization.h"
#include "PythonRuntime.h"
#include <QFile>
#include <QJsonDocument>
#include <QProcess>

namespace studio::E6CProgram {
namespace {
QString helper(const QStringList &arguments, const QByteArray &input, QString *error, int timeout) {
    if (error) error->clear();
    QString details;
    const auto python = PythonRuntime::executable(&details);
    if (python.isEmpty()) {
        if (error) *error = details;
        return {};
    }
    const auto script = ApplicationPaths::dataDirectory() + "/runtime/zmrobo/e6c/builder.py";
    if (!QFile::exists(script)) {
        if (error) *error = Localization::text("В комплекте отсутствует компилятор C/C++ для ZMROBO.");
        return {};
    }
    QProcess process;
    process.setProcessEnvironment(PythonRuntime::environment());
    process.start(python, QStringList{"-I", "-B", "-X", "utf8", script} + arguments);
    if (!process.waitForStarted(4000)) {
        if (error) *error = process.errorString();
        return {};
    }
    process.write(input);
    process.closeWriteChannel();
    if (!process.waitForFinished(timeout)) {
        process.kill();
        process.waitForFinished(2000);
        if (error) *error = Localization::text("Компиляция C/C++ для ZMROBO заняла слишком много времени.");
        return {};
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        if (error) {
            *error = QString::fromUtf8(process.readAllStandardError()).trimmed();
            if (error->isEmpty()) *error = Localization::text("Ошибка компиляции C/C++ для ZMROBO.");
        }
        return {};
    }
    return QString::fromUtf8(process.readAllStandardOutput());
}
}

QString debugSource(const QString &path, const QString &language, QString *error) {
    return helper({"play", path, "--board", "E6", "--language", language}, {}, error, 15000).replace("\r\n", "\n");
}

QString starter() {
    return QStringLiteral("#define _TASK_1_ 1\n#include \"zmrobo.h\"\n\nvoid task1(void) {\n}\n");
}

QJsonArray commands(const QString &board) {
    QFile file(ApplicationPaths::dataDirectory() + "/runtime/zmrobo/e6c/boards/" + board + "/commands.json");
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).array();
}

QString convert(const QString &python, QString *error, const QString &board) {
    return helper({"visual", "--board", board}, python.toUtf8(), error, 5000);
}

QString simulatorLauncher(const QString &path, const QString &source, QString *error, const QString &board, const QString &language) {
    QStringList args{"launcher", path, "--board", board};
    if (!language.isEmpty()) args << "--language" << language;
    return helper(args, source.toUtf8(), error, 5000);
}

QByteArray build(const QString &path, const QString &output, QString *error, const QString &board) {
    if (helper({"brick", path, output, "--board", board}, {}, error, 120000).isEmpty()) return {};
    QFile file(output);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return {};
    }
    return file.readAll();
}
}
