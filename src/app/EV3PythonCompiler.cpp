#include "EV3PythonCompiler.h"
#include "EV3VmSyntax.h"
#include "ApplicationPaths.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>

namespace EV3PythonCompiler {
namespace {

using EV3VmSyntax::Expression;
using EV3VmSyntax::Statement;

QString translated(const char *text) {
    return QCoreApplication::translate("EV3Python", text);
}

QString resource(const QString &name) {
    const auto relative = QStringLiteral("/runtime/ev3-python/") + name;
    const auto installed = studio::ApplicationPaths::dataDirectory() + relative;
#ifdef STUDIO_SOURCE_DIR
    if (!QFileInfo::exists(installed))
        return QStringLiteral(STUDIO_SOURCE_DIR) + relative;
#endif
    return installed;
}

Expression readExpression(const QJsonObject &json) {
    using Kind = Expression::Kind;
    static const QHash<QString, Kind> kinds{
        {"number", Kind::Number}, {"boolean", Kind::Boolean}, {"string", Kind::String}, {"name", Kind::Name},
        {"call", Kind::Call}, {"unary", Kind::Unary}, {"binary", Kind::Binary},
        {"cast", Kind::Cast}, {"comparison", Kind::Comparison}
    };
    Expression result;
    result.kind = kinds.value(json.value("kind").toString(), Kind::None);
    result.text = json.value("text").toString();
    result.line = json.value("line").toInt();
    for (const auto &operand : json.value("children").toArray())
        result.operands.append(readExpression(operand.toObject()));
    return result;
}

QList<Statement> readStatements(const QJsonArray &json) {
    using Kind = Statement::Kind;
    static const QHash<QString, Kind> kinds{
        {"declare", Kind::Declare}, {"assign", Kind::Assign}, {"expression", Kind::Expression},
        {"if", Kind::If}, {"while", Kind::While}, {"for", Kind::For}, {"break", Kind::Break},
        {"continue", Kind::Continue}, {"return", Kind::Return}
    };
    QList<Statement> statements;
    statements.reserve(json.size());
    for (const auto &entry : json) {
        const auto row = entry.toObject();
        Statement statement;
        statement.kind = kinds.value(row.value("kind").toString(), Kind::Block);
        statement.name = row.value("name").toString();
        statement.type = row.value("type").toString();
        statement.line = row.value("line").toInt();
        statement.expression = readExpression(row.value("expression").toObject());
        statement.body = readStatements(row.value("body").toArray());
        statement.otherwise = readStatements(row.value("otherwise").toArray());
        statement.setup = readStatements(row.value("setup").toArray());
        statement.update = readStatements(row.value("update").toArray());
        statements.append(statement);
    }
    return statements;
}

QJsonObject configureSensors(QJsonObject robot, const QJsonObject &sensorsUsed) {
    auto sensors = robot.value("sensors").toArray();
    QSet<int> configured;
    for (const auto &sensor : sensors)
        configured.insert(sensor.toObject().value("port").toInt());
    for (auto sensor = sensorsUsed.constBegin(); sensor != sensorsUsed.constEnd(); ++sensor) {
        const int port = sensor.key().toInt();
        if (!configured.contains(port))
            sensors.append(QJsonObject{{"port", port}, {"type", sensor.value()}});
    }
    robot["sensors"] = sensors;
    return robot;
}

QString diagnosticMessage(const QJsonObject &error) {
    const auto key = error.value("message").toString().toUtf8();
    auto message = translated(key.constData());
    // Insert the arguments in one replacement pass so names and syntax errors
    // containing percent characters are preserved verbatim.
    const auto arguments = error.value("arguments").toArray();
    const auto arg = [&](int index) { return arguments.at(index).toVariant().toString(); };
    switch (arguments.size()) {
    case 1: message = message.arg(arg(0)); break;
    case 2: message = message.arg(arg(0), arg(1)); break;
    case 3: message = message.arg(arg(0), arg(1), arg(2)); break;
    }
    return message;
}

}

Result compile(const QString &source, const QJsonObject &robotConfiguration,
               const QString &pythonExecutable, Target target) {
    constexpr int maxSourceBytes = 256 * 1024;
    const auto bytes = source.toUtf8();
    if (bytes.size() > maxSourceBytes)
        return {{}, translated("Исходник Python для EV3 превышает 256 КиБ.")};
    if (pythonExecutable.isEmpty())
        return {{}, translated("Для сборки Python на EV3 выбери Python 3 на компьютере в настройках программы.")};

    const auto script = resource(QStringLiteral("lower.py"));
    if (!QFileInfo::exists(script))
        return {{}, translated("Не найден модуль сборки Python для EV3.")};

    QProcess parser;
    QStringList arguments{"-I", "-B", script};
    if (target == Target::Simulation) arguments.append(QStringLiteral("--native"));
    parser.start(pythonExecutable, arguments);
    if (!parser.waitForStarted(2000))
        return {{}, translated("Не удалось запустить Python: %1").arg(parser.errorString())};
    parser.write(bytes);
    parser.closeWriteChannel();
    if (!parser.waitForFinished(4000)) {
        parser.kill();
        parser.waitForFinished(1000);
        return {{}, translated("Разбор программы Python для EV3 превысил время ожидания.")};
    }
    const auto response = QJsonDocument::fromJson(parser.readAllStandardOutput()).object();
    const auto error = response.value("error").toObject();
    if (!error.isEmpty())
        return {{}, diagnosticMessage(error), error.value("line").toInt()};
    const auto nativeSource = response.value("cpp").toString();
    if (parser.exitStatus() != QProcess::NormalExit || parser.exitCode() ||
        (!response.value("main").isArray() && nativeSource.isEmpty()))
        return {{}, translated("Модуль сборки Python для EV3 вернул некорректный ответ.")};

    const auto robot = configureSensors(robotConfiguration, response.value("sensors").toObject());
    if (!nativeSource.isEmpty()) {
        const auto native = response.value("native").toObject();
        return {{}, {}, native.value("line").toInt(), nativeSource,
                native.value("reason").toString(), robot};
    }
    EV3VmSyntax::Program program;
    program.main = readStatements(response.value("main").toArray());
    const auto functions = response.value("functions").toObject();
    for (auto value = functions.constBegin(); value != functions.constEnd(); ++value) {
        const auto function = value.value().toObject();
        program.functions.insert(function.value("name").toString(),
                                 {function.value("type").toString(),
                                  readStatements(function.value("parameters").toArray()),
                                  readStatements(function.value("body").toArray())});
    }
    const auto bytecode = EV3VmCompiler::compilePythonSyntax(program, robot);
    return {bytecode.program, bytecode.nativeReason, bytecode.line, {}, {}, robot};
}

QJsonArray commandCatalog() {
    static const auto catalog = [] {
        QFile input(resource(QStringLiteral("commands.json")));
        return input.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(input.readAll()).array() : QJsonArray{};
    }();
    return catalog;
}

QJsonArray editorDiagnostics(const QJsonArray &diagnostics) {
    QJsonArray localized;
    for (const auto &value : diagnostics) {
        auto entry = value.toObject();
        entry["message"] = diagnosticMessage(entry);
        localized.append(entry);
    }
    return localized;
}

QString sourceForPath(QString nativeSource, const QString &path) {
    auto filename = QDir::fromNativeSeparators(QFileInfo(path).absoluteFilePath());
    filename.replace('\\', "\\\\").replace('"', "\\\"").replace('\n', "\\n").replace('\r', "\\r");
    // Replace the #line filename only, so a student string with this spelling stays intact.
    static const QRegularExpression sourceDirective(QStringLiteral(R"cpp((?m)(^#line +\d+ )"ROBOMOST_PYTHON_SOURCE")cpp"));
    auto matches = sourceDirective.globalMatch(nativeSource);
    QList<qsizetype> offsets;
    while (matches.hasNext()) offsets.prepend(matches.next().capturedEnd(1));
    for (const auto offset : offsets)
        nativeSource.replace(offset, qsizetype(sizeof("\"ROBOMOST_PYTHON_SOURCE\"") - 1), '"' + filename + '"');
    return nativeSource;
}

}
