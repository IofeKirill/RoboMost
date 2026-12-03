#pragma once

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace studio::ProgramDevices {
inline QJsonObject extract(const QJsonObject &robot) {
    QJsonObject result;
    for (const auto *key : {"controller", "leftPort", "rightPort", "reverseLeft", "reverseRight",
                            "motorTypes", "motorDevices", "motorReverse", "sensors",
                            "driveMotorPorts", "driveMotorReverse"})
        if (robot.contains(key)) result[key] = robot.value(key);
    for (const auto *key : {"sensors", "motorDevices"}) {
        if (!result.value(key).isArray()) continue;
        auto devices = result.value(key).toArray();
        for (int i = 0; i < devices.size(); ++i) {
            auto device = devices.at(i).toObject();
            device.remove("name");
            devices.replace(i, device);
        }
        result[key] = devices;
    }
    return result;
}

inline QJsonObject apply(QJsonObject robot, const QJsonObject &configuration) {
    if (configuration.isEmpty() || configuration.value("controller") != robot.value("controller"))
        return robot;
    auto devices = extract(configuration);
    devices.remove("controller");
    // Model aliases and structure remain owned by the robot.
    const auto previous = robot.value("sensors").toArray();
    if (devices.contains("sensors")) {
        auto sensors = devices.value("sensors").toArray();
        for (int i = 0; i < sensors.size(); ++i) {
            auto sensor = sensors.at(i).toObject();
            for (const auto &old : previous) {
                const auto existing = old.toObject();
                if (existing.value("port") != sensor.value("port")) continue;
                if (existing.contains("name")) sensor["name"] = existing.value("name");
                break;
            }
            sensors.replace(i, sensor);
        }
        devices["sensors"] = sensors;
    }
    for (auto value = devices.constBegin(); value != devices.constEnd(); ++value)
        robot[value.key()] = value.value();
    auto drive = robot.value("drive").toObject();
    if (drive.value("type") == "car" && devices.contains("leftPort") && devices.contains("rightPort")) {
        const bool zm = robot.value("platform") == "zmrobo";
        drive["steeringPort"] = devices.value(zm ? "leftPort" : "rightPort");
        drive["tractionPort"] = devices.value(zm ? "rightPort" : "leftPort");
        robot["drive"] = drive;
    }
    return robot;
}

inline const QRegularExpression &record() {
    static const QRegularExpression expression(
        QStringLiteral(R"(^(?:#|//) RoboMost devices: (\{[^\r\n]*\})[ \t]*\r?$)"),
        QRegularExpression::MultilineOption);
    return expression;
}

inline QJsonObject readText(const QString &source) {
    const auto found = record().match(source);
    return found.hasMatch()
        ? extract(QJsonDocument::fromJson(found.captured(1).toUtf8()).object())
        : QJsonObject{};
}

inline QString writeText(QString source, const QString &path, const QJsonObject &configuration) {
    const auto newline = source.contains(QStringLiteral("\r\n")) ? QStringLiteral("\r\n") : QStringLiteral("\n");
    const auto marker = path.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive) ? QStringLiteral("#") : QStringLiteral("//");
    const auto line = marker + QStringLiteral(" RoboMost devices: ")
        + QString::fromUtf8(QJsonDocument(extract(configuration)).toJson(QJsonDocument::Compact));
    const auto existing = record().match(source);
    if (existing.hasMatch()) {
        auto length = existing.capturedLength();
        if (source[existing.capturedStart() + length - 1] == '\r') --length;
        source.replace(existing.capturedStart(), length, line);
    } else {
        if (!source.isEmpty() && !source.endsWith('\n')) source += newline;
        source += line + newline;
    }
    return source;
}

inline QJsonObject readFile(const QString &path) {
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly) || input.size() > 2 * 1024 * 1024) return {};
    const auto bytes = input.readAll();
    if (path.endsWith(QStringLiteral(".rmdiagram"), Qt::CaseInsensitive) ||
        path.endsWith(QStringLiteral(".zmblocks"), Qt::CaseInsensitive))
        return extract(QJsonDocument::fromJson(bytes).object().value("deviceConfiguration").toObject());
    return readText(QString::fromUtf8(bytes));
}
}
