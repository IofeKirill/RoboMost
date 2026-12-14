#pragma once

#include "ApplicationPaths.h"
#include <QFile>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRectF>
#include <QString>
#include <QRegularExpression>

namespace studio::VexIQ {

inline bool isController(const QString &controller) {
    return controller == "IQ1" || controller == "IQ2";
}

inline bool matches(const QJsonObject &robot) {
    return robot.value("platform") == "vex" && isController(robot.value("controller").toString());
}

inline QString title(const QString &controller) {
    return controller == "IQ1" ? QStringLiteral("VEX IQ (1st gen)") : QStringLiteral("VEX IQ (2nd gen)");
}

struct DeclarationUpdate {
    QString text;
    QString error;
};

struct CommandTarget {
    QString id;
    QString name;
    int port;
};

struct CommandSelector {
    QList<CommandTarget> options;
    QString selected;
};

struct BrowserCatalogue {
    QJsonArray commands;
    QMap<QString, CommandSelector> selectors;
};

QJsonArray catalogue(const QString &path, const QJsonObject &robot, bool python);
BrowserCatalogue browserCatalogue(const QJsonArray &catalogue, bool showAll,
                                  const QMap<QString, QString> &requested);
QString browserActionId(QString commandId);
DeclarationUpdate synchronizeDeclarations(const QString &source, const QJsonObject &robot, bool python);
QIcon commandIcon(const QJsonObject &command, const QColor &color);

inline QString declarationMarker(bool python) {
    return python ? QStringLiteral("# RoboMost VEX devices ") : QStringLiteral("// RoboMost VEX devices ");
}

inline QRegularExpressionMatch generatedDeclarations(const QString &source, bool python) {
    const auto marker = declarationMarker(python);
    const auto begin = marker + "begin", end = marker + "end";
    if (source.count(begin) != 1 || source.count(end) != 1) return {};
    return QRegularExpression("(?m)^" + QRegularExpression::escape(begin) + "\\r?\\n[\\s\\S]*?^" +
                              QRegularExpression::escape(end) + "(?:\\r?\\n|$)").match(source);
}

inline QJsonObject catalogueData(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto content=file.readAll();
    const auto first=content.indexOf('{'), last=content.lastIndexOf('}');
    return first < 0 || last <= first ? QJsonObject{} :
        QJsonDocument::fromJson(content.mid(first,last-first+1)).object();
}

inline const QJsonArray &hardware() {
    static const auto devices=catalogueData(QDir(ApplicationPaths::dataDirectory())
        .filePath("resources/blocks/vex-catalog.js")).value("hardware").toArray();
    return devices;
}

inline QJsonObject hardware(const QString &id) {
    for (const auto &entry : hardware())
        if (entry.toObject().value("id") == id) return entry.toObject();
    return {};
}

inline bool compatibleDevice(const QJsonObject &device, const QString &controller) {
    const int generation = controller == "IQ1" ? 1 : 2;
    return device.value("generation").toInt(generation) == generation;
}

inline const QJsonObject &fieldArtwork() {
    static const auto artwork = [] {
        QFile file(QStringLiteral(":/vex/field/artwork.json"));
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
    }();
    return artwork;
}

inline QRectF artworkRect(const QJsonObject &artwork) {
    const auto rect = artwork.value("rect").toArray();
    return {rect.at(0).toDouble(), rect.at(1).toDouble(), rect.at(2).toDouble(), rect.at(3).toDouble()};
}

inline void updateFactorySensor(QJsonObject &sensor, const QString &controller, bool newRobot) {
    const auto port = sensor.value("port").toInt();
    const auto positions = fieldArtwork().value("robots").toObject().value(controller).toObject()
        .value("positions").toObject();
    const auto position = positions.value(QString::number(port)).toArray();
    if (position.size() != 3) return;
    if (!newRobot) {
        const bool iq1 = controller == "IQ1";
        const bool range = port == 5;
        const QString device = range ? (iq1 ? "sonar" : "distance") : (iq1 ? "color" : "optical");
        const double x = range ? (iq1 ? 82.1745 : 136.) : 100.;
        const double y = range ? 0. : port == 2 ? -38.1 : 38.1;
        const double height = range ? (iq1 ? 82.63053 : 49.) : 10.;
        if (sensor.value("vexDevice") != device || sensor.value("direction") != (range ? "forward" : "down") ||
            sensor.value("angle").toDouble() != 0 ||
            qAbs(sensor.value("x").toDouble() - x) > .001 || qAbs(sensor.value("y").toDouble() - y) > .001 ||
            qAbs(sensor.value("height").toDouble() - height) > .001) return;
    }
    sensor["x"] = position.at(0);
    sensor["y"] = position.at(1);
    sensor["height"] = position.at(2);
}

inline QString sensorDevice(const QJsonObject &sensor) {
    const auto name=sensor.value("vexDevice").toString();
    if (!name.isEmpty()) return name;
    const auto type=sensor.value("type").toString();
    const bool iq1 = sensor.value("controller") == "IQ1";
    if (type=="ultrasonic") return iq1 ? QStringLiteral("sonar") : QStringLiteral("distance");
    if (type=="color") return iq1 ? QStringLiteral("color") : QStringLiteral("optical");
    if (type=="laser") return QStringLiteral("distance");
    if (type=="touch") return QStringLiteral("bumper");
    return type;
}

inline QJsonArray drivePorts(const QJsonObject &robot, bool left) {
    const auto key=left ? "vexLeftPorts" : "vexRightPorts";
    if (robot.contains(key)) return robot.value(key).toArray();
    const auto legacy=left ? "vexLeftPort" : "vexRightPort";
    const auto p=robot.value(legacy);
    if (p.isDouble()) return QJsonArray{p};
    const auto letter=robot.value(left ? "leftPort" : "rightPort").toString();
    return QJsonArray{letter.isEmpty() ? (left ? 1 : 6) : letter.at(0).unicode()-'A'+1};
}

inline QByteArray starter(bool python) {
    if (python)
        return "from vex import *\n\nbrain = Brain()\n";
    return "#include \"vex.h\"\n\nint main() {\n    \n    return 0;\n}\n";
}

inline QString simulatorSource(QString source) {
    static const QRegularExpression header(R"vex((?:^|\n)\s*#\s*include\s*[<"]vex\.h[>"])vex");
    return source.replace(header, "\n#include \"vex/host/vex.h\"");
}

inline QJsonObject baseBot(const QString &controller, int id) {
    const bool firstGeneration = controller == "IQ1";
    const QString light = firstGeneration ? QStringLiteral("color") : QStringLiteral("optical");
    const QString range = firstGeneration ? QStringLiteral("sonar") : QStringLiteral("distance");
    QJsonArray sensors{
        QJsonObject{{"port", 2}, {"type", "color"}, {"vexDevice", light},
                    {"direction", "down"}, {"x", 100}, {"y", -38.1}, {"height", 10}, {"heightModules", 1}},
        QJsonObject{{"port", 3}, {"type", "color"}, {"vexDevice", light},
                    {"direction", "down"}, {"x", 100}, {"y", 38.1}, {"height", 10}, {"heightModules", 1}},
        QJsonObject{{"port", 5}, {"type", "ultrasonic"}, {"vexDevice", range},
                    {"direction", "forward"}, {"x", firstGeneration ? 82.1745 : 136.0}, {"y", 0},
                    {"height", firstGeneration ? 82.63053 : 49.0}},
    };
    for (int i = 0; i < sensors.size(); ++i) {
        auto sensor = sensors.at(i).toObject();
        updateFactorySensor(sensor, controller, true);
        sensors[i] = sensor;
    }
    return {{"platform", "vex"}, {"controller", controller}, {"chassis", "vex-sprint"},
            {"name", QStringLiteral("Стандартный робот %1").arg(id + 1)}, {"bodyLength", 177.49},
            {"bodyWidth", 179.45}, {"bodyOffsetX", 0}, {"track", 145.3966},
            {"wheelDiameter", 63.662}, {"leftPort", "A"}, {"rightPort", "F"},
            {"motorTypes", QJsonObject{{"A", "large"}, {"F", "large"}}},
            {"frontSensorPlate", true}, {"sensors", sensors}};
}

}
