#pragma once

#include "../sim/ZMRobotData.h"
#include <QRegularExpression>

namespace studio::ZmVisualController {

// The native bridge supplies a canonical Blockly snapshot after flush(). Change
// only the start block's device selector. Literal strings in user code stay intact.
inline QJsonObject projectFor(QJsonObject project, const QString &target, const QJsonObject &configuration) {
    const auto board = project.value("controller").toString();
    project["controller"] = target;
    auto devices = configuration;
    devices["controller"] = target;
    project["deviceConfiguration"] = devices;
    auto workspace = project.value("workspace").toObject();
    if (workspace.value("xml").isString()) {
        auto xml = workspace.value("xml").toString();
        const auto device = [](const QString &model) {
            return QStringLiteral("<field name=\"DEVICE\">%1RCU</field>").arg(model);
        };
        xml.replace(device(board), device(target));
        workspace["xml"] = xml;
        project["workspace"] = workspace;
    }
    return project;
}

// Keep device settings separate from program data. Never silently rewrite a
// number in a command, a variable, a comment or a subprogram to fit a port.
inline QJsonObject devicesFor(QJsonObject cfg, const QString &target, QStringList &warnings) {
    cfg["controller"] = target;
    const int motors = ZMRobotData::motorCount(cfg), sensors = ZMRobotData::sensorCount(cfg);
    const auto unsupported = [&](const QJsonValue &value, bool sensor = false) {
        auto port = value.toVariant().toString().toUpper();
        if (port.size() > 1 && port.front() == (sensor ? 'P' : 'M')) port.remove(0, 1);
        const int n = sensor ? port.toInt() : ZMRobotData::motorIndex(port) + 1;
        if (n <= (sensor ? sensors : motors)) return false;
        warnings << (sensor ? "P" : "M") + QString::number(n);
        return true;
    };
    for (const auto *key : {"sensors", "motorDevices"}) {
        if (!cfg.value(key).isArray()) continue;
        QJsonArray next;
        const bool sensor = QString::fromLatin1(key) == "sensors";
        for (const auto item : cfg.value(key).toArray())
            if (!unsupported(item.toObject().value("port"), sensor)) next.append(item);
        cfg[key] = next;
    }
    for (const auto *key : {"leftPort", "rightPort"})
        if (unsupported(cfg.value(key))) cfg.remove(key);
    for (const auto *key : {"motorTypes", "motorReverse", "driveMotorReverse"}) {
        if (!cfg.value(key).isObject()) continue;
        auto map = cfg.value(key).toObject();
        for (const auto &port : map.keys()) if (unsupported(port)) map.remove(port);
        cfg[key] = map;
    }
    return cfg;
}
} // namespace studio::ZmVisualController
