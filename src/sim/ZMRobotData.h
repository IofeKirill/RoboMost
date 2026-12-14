#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <cmath>

namespace studio::ZMRobotData {
inline constexpr int MemoryCellCount = 156;

inline QByteArray pythonStarter() {
    return "import rcu\n\ndef task1():\n    pass\n\ntask1()\n";
}

inline bool isZM(const QJsonObject &robot) {
    return robot["platform"].toString() == "zmrobo";
}

inline bool supportedController(const QString &controller) {
    return QStringList{"E6", "M6", "E7", "M5", "C6"}.contains(controller);
}

inline int motorCount(const QJsonObject &robot) {
    const auto c = robot["controller"].toString("E6");
    return c == "E7" ? 8 : c == "M5" ? 2 : c == "C6" ? 3 : c == "E6" || c == "M6" ? 4 : 0;
}

inline int sensorCount(const QJsonObject &robot) {
    const auto c = robot["controller"].toString("E6");
    return c == "M6" ? 5 : c == "M5" ? 3 : c == "C6" ? 4 : c == "E6" || c == "E7" ? 8 : 0;
}

inline int motorIndex(const QJsonValue &value) {
    if (value.isDouble())
        return value.toInt() - 1;
    const QString p = value.toString().toUpper();
    if (p.size() == 1 && p[0] >= 'A' && p[0] <= 'H')
        return p[0].unicode() - 'A';
    bool ok = false;
    const int n = p.toInt(&ok);
    return ok ? n - 1 : -1;
}

inline QString portName(int zeroBased) {
    return QString(QChar('A' + zeroBased));
}

inline bool sport(const QJsonObject &robot) {
    return robot["motorType"].toString() == "sport" || robot["chassis"].toString() == "e6-sport";
}

inline double encoderRatio(const QJsonObject &robot) {
    return sport(robot) ? 900. / 220. : 1.;
}

inline double nominalRpm(const QJsonObject &robot) {
    return sport(robot) ? 190. : 180.;
}

inline QJsonArray rectangle(double x, double y, double w, double h) {
    return QJsonArray{QJsonArray{x, y}, QJsonArray{x + w, y}, QJsonArray{x + w, y + h}, QJsonArray{x, y + h}};
}

inline QJsonObject normalize(QJsonObject robot) {
    const QString chassis = robot.value("chassis").toString("e6-standard");
    const bool car = chassis == "car", m6 = chassis == "m6", fast = sport(robot);
    const double size = robot.value("bodySize").toDouble(car ? 392. : 180.);
    auto insert = [&](const char *key, const QJsonValue &value) {
        if (!robot.contains(key) || robot.value(key).isNull() || robot.value(key).isUndefined())
            robot[key] = value;
    };
    robot["platform"] = "zmrobo";
    insert("controller", "E6");
    insert("chassis", chassis);
    insert("bodySize", size);
    insert("bodyLength", size);
    insert("bodyWidth", car ? size * 1080. / 1920. : size);
    insert("wheelDiameter", car ? 65. : 56.);
    insert("track", m6 ? 80. : 2. * 28. * 220. / 90.);
    insert("leftPort", "A");
    insert("rightPort", motorCount(robot) >= 3 ? "C" : "B");
    insert("reverseLeft", false);
    insert("reverseRight", false);
    insert("motorType", fast ? "sport" : "standard");
    insert("sensors", QJsonArray{});
    insert("x", 600.);
    insert("y", 600.);
    insert("angle", 0.);
    auto drive = robot["drive"].toObject();
    QJsonArray polygons;
    if (car) {
        constexpr double rows[][4] = {{703, 355, 1370, 780}, {548, 439, 710, 768},   {772, 234, 1675, 356},
                                      {772, 780, 1675, 918}, {1440, 126, 1765, 253}, {1440, 878, 1765, 1014},
                                      {232, 216, 390, 931},  {270, 540, 560, 695},   {335, 460, 550, 750}};
        const double u = size / 1920.;
        for (const auto &r : rows)
            polygons.append(
                rectangle((960 - r[2]) * u, (540 - r[3]) * u, (r[2] - r[0]) * u, (r[3] - r[1]) * u));
        const QJsonObject defaults{{"type", "car"},
                                   {"steeringPort", robot["leftPort"]},
                                   {"tractionPort", robot["rightPort"]},
                                   {"wheelBase", 1304 * u},
                                   {"rearAxleX", -644 * u},
                                   {"frontAxleX", 660 * u},
                                   {"frontTrack", 683 * u},
                                   {"rearTrack", 756 * u},
                                   {"wheelDiameter", robot["wheelDiameter"]},
                                   {"wheelWidth", 160 * u},
                                   {"steeringRatio", 3.},
                                   {"tractionRatio", 1.},
                                   {"steeringLimit", 35.},
                                   {"differential", true}};
        for (auto it = defaults.begin(); it != defaults.end(); ++it)
            if (!drive.contains(it.key()))
                drive[it.key()] = it.value();
    } else {
        constexpr double standard[][4] = {{155, 298, 887, 761}, {251, 239, 490, 822}, {620, 798, 985, 940},
                                          {620, 131, 985, 269}, {612, 236, 810, 825}, {114, 376, 155, 686},
                                          {70, 449, 155, 616}};
        constexpr double sports[][4] = {{147, 173, 615, 906}, {93, 58, 470, 207},   {93, 874, 470, 1024},
                                        {611, 247, 680, 448}, {611, 632, 680, 833}, {611, 450, 967, 510},
                                        {611, 569, 967, 629}, {845, 394, 1033, 687}};
        constexpr double compact[][4] = {{223, 273, 747, 793}, {409, 45, 836, 226},  {409, 843, 836, 1020},
                                         {526, 218, 724, 277}, {526, 790, 724, 850}, {157, 366, 232, 704}};
        const double(*rows)[4] = m6 ? compact : fast ? sports : standard;
        const int count = m6 ? 6 : fast ? 8 : 7;
        const double u = size / 1080.;
        for (int n = 0; n < count; ++n) {
            const auto &r = rows[n];
            polygons.append(
                rectangle((r[0] - 540) * u, (r[1] - 540) * u, (r[2] - r[0]) * u, (r[3] - r[1]) * u));
        }
        if (!drive.contains("type"))
            drive["type"] = "differential";
        insert("axleOffsetX", (m6 ? 82.5 : fast ? -258.5 : 262.5) * u);
        drive["rearAxleX"] = robot["axleOffsetX"];
    }
    if (!drive.contains("chassisPolygons"))
        drive["chassisPolygons"] = polygons;
    robot["drive"] = drive;
    auto mechanism = robot["mechanism"].toObject();
    if (!mechanism.isEmpty()) {
        mechanism["platform"] = "zmrobo";
        if (!mechanism.contains("ratio"))
            mechanism["ratio"] = 1.;
        robot["mechanism"] = mechanism;
    }
    QJsonArray sensors;
    for (const auto &entry : robot["sensors"].toArray()) {
        auto sensor = entry.toObject();
        sensor["platform"] = "zmrobo";
        sensors.append(sensor);
    }
    robot["sensors"] = sensors;
    return robot;
}

inline QJsonObject defaults(const QString &controller = QStringLiteral("E6"),
                            const QString &chassis = QStringLiteral("e6-standard"), int id = 0) {
    return normalize(QJsonObject{{"id", id},
                                 {"name", QString("ZMROBO %1").arg(id + 1)},
                                 {"platform", "zmrobo"},
                                 {"wear", 0},
                                 {"controller", controller},
                                 {"chassis", chassis}});
}
} // namespace studio::ZMRobotData
