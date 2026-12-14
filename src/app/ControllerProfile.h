#pragma once
#include "VexIQ.h"
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QRegularExpression>
namespace studio::ControllerProfile {
inline bool arduino(const QJsonObject &robot) {
    return robot.value("platform") == "arduino" && robot.value("controller") == "UNO";
}
inline bool basicSource(const QString &path) {
    return path.endsWith(".bas", Qt::CaseInsensitive) || path.endsWith(".sb", Qt::CaseInsensitive) ||
           path.endsWith(".bp", Qt::CaseInsensitive);
}
inline QString sourceKind(const QString &path) {
    if (path.endsWith(".c", Qt::CaseInsensitive)) return "c";
    if (path.endsWith(".ino", Qt::CaseInsensitive) || path.endsWith(".rmcircuit", Qt::CaseInsensitive)) return "ino";
    if (path.endsWith(".py", Qt::CaseInsensitive)) return "python";
    if (path.endsWith(".nxc", Qt::CaseInsensitive)) return "nxc";
    return basicSource(path) ? QStringLiteral("basic") : QStringLiteral("cpp");
}
inline QString language(const QJsonObject &robot) {
    if (arduino(robot)) return "ino";
    if (robot.value("platform").toString() == "zmrobo" || robot.value("controller").toString() == "SPIKE") return "python";
    return robot.value("controller").toString() == "NXT" ? QStringLiteral("nxc") : QStringLiteral("cpp");
}
inline bool zmDevice(const QString &id) {
    return id == "E6" || id == "M6" || id == "E7";
}
inline bool zmNative(const QString &id, const QString &kind) {
    return zmDevice(id) && (kind == "c" || kind == "cpp");
}
inline bool acceptsText(const QJsonObject &robot, const QString &kind) {
    return kind == language(robot) ||
           (kind == "python" && VexIQ::matches(robot) && robot.value("controller") == "IQ2") ||
           zmNative(robot.value("controller").toString(), kind) ||
           (kind == "c" && robot.value("controller").toString("EV3") == "EV3") ||
           ((kind == "basic" || kind == "python") && robot.value("controller").toString("EV3") == "EV3");
}
inline QString resourceGroup(const QJsonObject &robot) {
    if (robot.value("platform").toString() == "zmrobo") return "zmrobo";
    const auto controller = robot.value("controller").toString("EV3");
    if (controller == "SPIKE") return QStringLiteral("spike");
    if (controller == "NXT") return QStringLiteral("nxt");
    // EV3 commands come from the compiled native catalogue, not a JSON file.
    return {};
}
inline QString extension(const QJsonObject &robot) {
    const auto lang = language(robot); return lang == "python" ? ".py" : lang == "nxc" ? ".nxc" : lang == "ino" ? ".ino" : ".cpp";
}
inline QString spikeProfile(const QJsonObject &robot) {
    if (robot.value("spikeModel") == "Essential") return QStringLiteral("pybricks-essential");
    if (robot.value("spikeFirmware") == "pybricks") return QStringLiteral("pybricks-prime");
    return QStringLiteral("lego-prime");
}
inline void setSpikeProfile(QJsonObject &robot, const QString &profile) {
    robot["spikeModel"] = profile == "pybricks-essential" ? "Essential" : "Prime";
    robot["spikeFirmware"] = profile.startsWith("pybricks-") ? "pybricks" : "lego";
}
inline bool pybricks(const QJsonObject &robot) {
    return robot.value("controller") == "SPIKE" && spikeProfile(robot) != "lego-prime";
}
inline bool python(const QJsonObject &robot) { return language(robot) == "python"; }
inline bool ev3Python(const QJsonObject &robot, const QString &path) {
    return robot.value("controller").toString() == "EV3" && sourceKind(path) == "python";
}
inline QStringList pythonImports(QString source) {
    // Explicit controller API imports establish the family of an unbound file.
    source.replace(QRegularExpression(R"py('''[\s\S]*?'''|"""[\s\S]*?"""|'(?:\\.|[^'\\\n])*'|"(?:\\.|[^"\\\n])*"|#[^\n]*)py"), " ");
    QStringList imports;
    auto modules = QRegularExpression("(?:^|[;\\n])[ \\t]*(?:from[ \\t]+([A-Za-z_][A-Za-z0-9_]*)[^;\\n]*|import[ \\t]+([^;\\n]+))").globalMatch(source);
    while (modules.hasNext()) {
        const auto match = modules.next();
        const auto names = match.captured(1).isEmpty() ? match.captured(2).split(',') : QStringList{match.captured(1)};
        for (const auto &module : names)
            imports.append(module.trimmed().section(QRegularExpression("[ \\t.]"), 0, 0));
    }
    return imports;
}
inline bool pythonCompatible(const QJsonObject &robot, const QString &source) {
    const auto imports = pythonImports(source);
    const bool zmrobo = imports.contains("rcu"), ev3 = imports.contains("ev3");
    const bool vex = imports.contains("vex");
    if (VexIQ::matches(robot)) return robot["controller"] == "IQ2" && !zmrobo && !ev3;
    if (vex) return false;
    bool spike = false;
    // Both ZMROBO and SPIKE expose a module named motor.
    for (const auto &name : {"hub", "spike", "pybricks", "motor_pair", "runloop", "color_sensor", "distance_sensor", "force_sensor"})
        spike |= imports.contains(QLatin1String(name));
    if (ev3) return !zmrobo && !spike && robot["controller"] == "EV3";
    if (robot["controller"] == "EV3") return !zmrobo && !spike;
    if (zmrobo && spike) return false;
    if (robot["controller"] == "SPIKE") return !zmrobo;
    if (robot["platform"] == "zmrobo") return !spike;
    return true;
}
inline QString title(const QJsonObject &robot) {
    if (arduino(robot)) return "Arduino Uno";
    if (VexIQ::matches(robot)) return VexIQ::title(robot.value("controller").toString());
    return robot.value("platform").toString() == "zmrobo" ? "ZMROBO" : robot.value("controller").toString("EV3");
}
}
