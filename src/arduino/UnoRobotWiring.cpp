#include "UnoRobotWiring.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

namespace studio::arduino {
const QList<UnoDevice> &unoDevices() {
    static const auto devices = [] {
        QFile file(":/arduino/uno-robot-wiring.json");
        if (!file.open(QIODevice::ReadOnly)) qFatal("Missing Uno robot wiring resource");
        const auto data = QJsonDocument::fromJson(file.readAll()).object();
        QStringList digital, analog, pwm;
        for (int i = 0; i < 14; ++i) digital << "D" + QString::number(i);
        for (int i = 0; i < 6; ++i) analog << "A" + QString::number(i);
        for (const auto &entry : data.value("pwm").toArray()) pwm << entry.toString();
        QList<UnoDevice> result;
        for (const auto &entry : data.value("groups").toArray()) {
            const auto group = entry.toObject();
            UnoDevice device{group.value("key").toString(), group.value("label").toString(), {}};
            for (const auto &item : group.value("signals").toArray()) {
                const auto row = item.toObject();
                const auto mode = row.value("mode").toString();
                device.connections.append({row.value("id").toString(), row.value("label").toString(),
                    row.value("pin").toString(), row.value("constant").toString(), row.value("waterConstant").toString(),
                    mode == "pwm" ? pwm : mode == "line" ? analog + digital : digital + analog});
            }
            result.append(device);
        }
        if (result.isEmpty()) qFatal("Invalid Uno robot wiring resource");
        return result;
    }();
    return devices;
}

bool normalizeUnoPins(const QJsonValue &input, QJsonObject *pins, QString *error) {
    if (!input.isUndefined() && !input.isObject()) {
        if (error) *error = QStringLiteral("Некорректная таблица пинов Uno.");
        return false;
    }
    const auto source = input.toObject();
    QJsonObject result;
    QSet<QString> used;
    for (const auto &device : unoDevices()) for (const auto &signal : device.connections) {
        const auto value = source.value(signal.id);
        const auto pin = value.isUndefined() ? signal.pin : value.toString();
        if ((!value.isUndefined() && !value.isString()) || (!pin.isEmpty() && !signal.choices.contains(pin))) {
            if (error) *error = QStringLiteral("Проверь пин «%1» (%2).").arg(signal.label, device.label);
            return false;
        }
        if (!pin.isEmpty() && used.contains(pin)) {
            if (error) *error = QStringLiteral("Пин %1 уже занят.").arg(pin);
            return false;
        }
        if (!pin.isEmpty()) used.insert(pin);
        result.insert(signal.id, pin);
    }
    if (pins) *pins = result;
    return true;
}

QString unoPinsHeader(const QJsonObject &pins, bool water) {
    QJsonObject mapping;
    if (!normalizeUnoPins(pins, &mapping)) return {};
    QString header = QStringLiteral("#pragma once\n#include <Arduino.h>\n\nnamespace RoboMostPins {\n");
    for (const auto &device : unoDevices()) for (const auto &signal : device.connections) {
        const auto pin = mapping.value(signal.id).toString();
        const auto value = pin.isEmpty() ? QString("-1") : pin.startsWith('D') ? pin.mid(1) : pin;
        header += QStringLiteral("constexpr int %1 = %2;\n").arg(signal.constant, value);
        if (water && !signal.waterConstant.isEmpty())
            header += QStringLiteral("constexpr int %1 = %2;\n").arg(signal.waterConstant, signal.constant);
    }
    header += QStringLiteral("}\n");
    return header;
}

QString unoRobotStarter() {
    return QStringLiteral("#include \"RoboMostPins.h\"\nusing namespace RoboMostPins;\n\n"
                          "void setup() {\n}\n\nvoid loop() {\n}\n");
}
}
