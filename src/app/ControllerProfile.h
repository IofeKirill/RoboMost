#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QRegularExpression>
namespace studio::ControllerProfile {
inline bool arduino(const QJsonObject &robot) {
    return robot.value("platform") == "arduino" && robot.value("controller") == "UNO";
}
inline QString sourceKind(const QString &path) {
    if (path.endsWith(".ino", Qt::CaseInsensitive) || path.endsWith(".rmcircuit", Qt::CaseInsensitive)) return "ino";
    if (path.endsWith(".py", Qt::CaseInsensitive)) return "python";
    if (path.endsWith(".nxc", Qt::CaseInsensitive)) return "nxc";
    return "cpp";
}
inline QString language(const QJsonObject &robot) {
    if (arduino(robot)) return "ino";
    if (robot.value("platform").toString() == "zmrobo" || robot.value("controller").toString() == "SPIKE") return "python";
    return robot.value("controller").toString() == "NXT" ? QStringLiteral("nxc") : QStringLiteral("cpp");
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
inline bool pythonCompatible(const QJsonObject &robot, QString source) {
    // Only explicit controller API imports establish a family. Plain Python
    // and general-purpose helpers remain usable on either Python controller.
    source.replace(QRegularExpression(R"py('''[\s\S]*?'''|"""[\s\S]*?"""|'(?:\\.|[^'\\\n])*'|"(?:\\.|[^"\\\n])*"|#[^\n]*)py"), " ");
    bool zmrobo = false, spike = false;
    auto modules = QRegularExpression("(?:^|[;\\n])[ \\t]*(?:from[ \\t]+([A-Za-z_][A-Za-z0-9_]*)[^;\\n]*|import[ \\t]+([^;\\n]+))").globalMatch(source);
    while (modules.hasNext()) {
        const auto match = modules.next();
        const auto names = match.captured(1).isEmpty() ? match.captured(2).split(',') : QStringList{match.captured(1)};
        for (auto module : names) {
            module = module.trimmed().section(QRegularExpression("[ \\t.]"), 0, 0);
            zmrobo |= module == "rcu";
            // Both ZMROBO and SPIKE expose a module named motor.
            spike |= QStringList{"hub", "spike", "pybricks", "motor_pair", "runloop", "color_sensor", "distance_sensor", "force_sensor"}.contains(module);
        }
    }
    if (zmrobo && spike) return false;
    if (robot["controller"] == "SPIKE") return !zmrobo;
    if (robot["platform"] == "zmrobo") return !spike;
    return true;
}
inline QString title(const QJsonObject &robot) {
    if (arduino(robot)) return "Arduino Uno";
    return robot.value("platform").toString() == "zmrobo" ? "ZMROBO" : robot.value("controller").toString("EV3");
}
}
