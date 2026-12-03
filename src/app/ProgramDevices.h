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

inline QRegularExpressionMatch pythonRecord(const QString &source) {
    auto records = record().globalMatch(source);
    int cursor = 0;
    int quoteLength = 0;
    QChar quote;
    while (records.hasNext()) {
        const auto candidate = records.next();
        if (source.at(candidate.capturedStart()) != '#') continue;
        // A look-alike line may be part of a Python multiline string.
        while (cursor < candidate.capturedStart()) {
            const auto character = source.at(cursor++);
            const bool triple = cursor + 1 < source.size() && source.at(cursor) == character &&
                                source.at(cursor + 1) == character;
            if (quoteLength) {
                if (character == '\\') ++cursor;
                else if (character == quote && (quoteLength == 1 || triple)) {
                    if (quoteLength == 3) cursor += 2;
                    quoteLength = 0;
                } else if (character == '\n' && quoteLength == 1) {
                    quoteLength = 0;
                }
            } else if (character == '#') {
                const auto newline = source.indexOf('\n', cursor);
                cursor = newline < 0 ? source.size() : newline + 1;
            } else if (character == '\'' || character == '"') {
                quote = character;
                quoteLength = triple ? 3 : 1;
                if (triple) cursor += 2;
            }
        }
        // A saved program can end inside an unfinished string; a final record
        // still identifies the controller when that program is reopened.
        if (!quoteLength || source.mid(candidate.capturedEnd()).trimmed().isEmpty())
            return candidate;
    }
    return {};
}

inline QJsonObject readText(const QString &source, bool python = false) {
    const auto found = python ? pythonRecord(source) : record().match(source);
    return found.hasMatch()
        ? extract(QJsonDocument::fromJson(found.captured(1).toUtf8()).object())
        : QJsonObject{};
}

inline QJsonObject takePythonRecord(QString &source) {
    const auto found = pythonRecord(source);
    if (!found.hasMatch()) return {};
    const auto configuration = extract(QJsonDocument::fromJson(found.captured(1).toUtf8()).object());
    if (configuration.value("controller").toString().isEmpty()) return {};
    auto end = found.capturedEnd();
    if (end < source.size() && source.at(end) == '\n') ++end;
    source.remove(found.capturedStart(), end - found.capturedStart());
    return configuration;
}

inline QString writeText(QString source, const QString &path, const QJsonObject &configuration) {
    const auto newline = source.contains(QStringLiteral("\r\n")) ? QStringLiteral("\r\n") : QStringLiteral("\n");
    const bool python = path.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive);
    const auto marker = python ? QStringLiteral("#") : QStringLiteral("//");
    const auto line = marker + QStringLiteral(" RoboMost devices: ")
        + QString::fromUtf8(QJsonDocument(extract(configuration)).toJson(QJsonDocument::Compact));
    const auto existing = python ? pythonRecord(source) : record().match(source);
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
    return readText(QString::fromUtf8(bytes), path.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive));
}
}
