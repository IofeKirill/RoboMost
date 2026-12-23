#include "FieldGeometry.h"
#include "World.h"
#include "../app/VexIQ.h"
#include "RobotGeometry.h"
#include "../arduino/UnoRobotWiring.h"
#include "ZMRobotData.h"
#include "TaskEngine.h"
#include "CourseEngine.h"
#include "../device/SensorCatalog.h"
#include "../device/SensorGeometry.h"
#include <QFile>
#include <cstring>
#include "../../runtime/color_math.h"

#include <QJsonDocument>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPathStroker>
#include <QSet>
#include <QTransform>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace studio {
namespace {
constexpr double pi = 3.14159265358979323846;

double radians(double a) {
    return a * pi / 180.;
}

double degrees(double a) {
    return a * 180. / pi;
}

double clamp(double a, double lo, double hi) {
    return std::max(lo, std::min(hi, a));
}

// Fixed in field coordinates, so repainting or reloading never moves the dirt.
double dirtNoise(double x, double y, double spacing) {
    const double u = x / spacing, v = y / spacing;
    const int left = int(std::floor(u)), top = int(std::floor(v));
    const auto smooth = [](double t) { return t * t * (3 - 2 * t); };
    const double dx = smooth(u - left), dy = smooth(v - top);
    const auto grain = [](int a, int b) {
        quint32 hash = quint32(a) * 0x9e3779b1u ^ quint32(b) * 0x85ebca77u;
        hash ^= hash >> 16;
        hash *= 0x7feb352du;
        hash ^= hash >> 15;
        return double(hash & 0xffffu) / 65535.;
    };
    const auto row = [&](int b) { return grain(left, b) * (1 - dx) + grain(left + 1, b) * dx; };
    return row(top) * (1 - dy) + row(top + 1) * dy;
}

QImage makeFieldDirt(double width, double height, double percent) {
    if (percent <= 0.) return {};
    const double scale = std::min(.15, 512. / std::max(width, height));
    QImage image(std::max(1, int(std::ceil(width * scale))),
                 std::max(1, int(std::ceil(height * scale))), QImage::Format_ARGB32);
    if (image.isNull()) return image;
    for (int y = 0; y < image.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        const double py = (y + .5) * height / image.height();
        for (int x = 0; x < image.width(); ++x) {
            const double px = (x + .5) * width / image.width();
            const double dust = .55 * dirtNoise(px, py, 180.) + .3 * dirtNoise(px, py, 57.) +
                                .15 * dirtNoise(px, py, 13.);
            const double coverage = clamp((dust - .2) / .55, 0., 1.) * percent / 100.;
            line[x] = qRgba(114, 87, 62, qRound(255 * coverage));
        }
    }
    return image;
}

QPointF rotate(QPointF p, double angle) {
    const double c = std::cos(radians(angle)), s = std::sin(radians(angle));
    return {c * p.x() - s * p.y(), s * p.x() + c * p.y()};
}

double robotWearLevel(const QJsonObject &robot, const QJsonObject &scene) {
    const auto mode = scene.value("fieldProfile").toObject().value("mode").toString();
    if (ZMRobotData::isZM(robot) && (mode == "tasks" || mode == "competitions"))
        return .75;
    return clamp(robot.value("wear").toDouble(scene.value("wear").toDouble(25)) / 100, 0, 1);
}

double length(QPointF p) {
    return std::hypot(p.x(), p.y());
}

QPointF point(const QJsonArray &a) {
    return {a[0].toDouble(), a[1].toDouble()};
}

double dot(QPointF a, QPointF b) {
    return a.x() * b.x() + a.y() * b.y();
}

struct CircleContact {
    bool touching = false;
    QPointF normal, point;
    double depth = 0;
};

CircleContact circleContact(QPointF centre, double radius, const QPolygonF &poly) {
    if (poly.size() < 3)
        return {};
    QPointF nearest;
    double best = std::numeric_limits<double>::infinity();
    for (int n = 0; n < poly.size(); ++n) {
        const QPointF a = poly[n], edge = poly[(n + 1) % poly.size()] - a;
        const double norm = dot(edge, edge);
        const QPointF p = a + edge * (norm > 1e-12 ? clamp(dot(centre - a, edge) / norm, 0, 1) : 0);
        const double distance = length(centre - p);
        if (distance < best) {
            best = distance;
            nearest = p;
        }
    }
    const bool inside = poly.containsPoint(centre, Qt::OddEvenFill);
    if (!inside && best > radius + 1e-7)
        return {};
    QPointF normal = inside ? nearest - centre : centre - nearest;
    if (length(normal) < 1e-9) {
        QPointF centroid;
        for (const auto &p : poly)
            centroid += p;
        normal = centre - centroid / poly.size();
        if (length(normal) < 1e-9)
            normal = {1, 0};
    }
    normal /= length(normal);
    return {true, normal, nearest, inside ? radius + best : std::max(0., radius - best)};
}

int portIndex(const QString &p) {
    if (p.size() == 1 && p[0].toUpper() >= 'A' && p[0].toUpper() <= 'L')
        return p[0].toUpper().unicode() - 'A';
    bool ok = false;
    const int n = p.toInt(&ok);
    return ok && n >= 0 && n <= 7 ? n : -1;
}

int motorCapacity(const QJsonObject &robot) {
    if (VexIQ::matches(robot)) return 12;
    return ZMRobotData::isZM(robot)         ? ZMRobotData::motorCount(robot)
           : robot["controller"] == "SPIKE" ? (robot["spikeModel"] == "Essential" ? 2 : 6)
           : robot["controller"] == "NXT"   ? 3
                                            : 4;
}

int sensorCapacity(const QJsonObject &robot) {
    if (VexIQ::matches(robot)) return 12;
    return ZMRobotData::isZM(robot)         ? ZMRobotData::sensorCount(robot)
           : robot["controller"] == "SPIKE" ? (robot["spikeModel"] == "Essential" ? 2 : 6)
                                            : 4;
}

bool sharedConnectors(const QJsonObject &robot) {
    return robot["controller"] == "SPIKE" || VexIQ::matches(robot);
}

QJsonValue arrayValue(const QJsonArray &array, int index) {
    return index >= 0 && index < array.size() ? array[index] : QJsonValue();
}

bool fail(QString *e, const QString &text) {
    if (e)
        *e = text;
    return false;
}

QJsonArray decodeSimulatedI2C(const QJsonObject &settings, QString *error) {
    auto configured = settings["simulationValues"].toArray();
    if (configured.isEmpty()) {
        fail(error, "Задай тестовый ответ I²C в настройках датчика.");
        return {};
    }
    const QString format = settings["i2cFormat"].toString("u8");
    if (!QStringList{"bytes", "u8", "s8", "i8", "u16le", "u16be", "s16le", "s16be", "i16le", "i16be", "u32le",
                     "u32be", "s32le", "s32be", "i32le", "i32be", "f32le", "f32be"}
             .contains(format)) {
        fail(error, "Неизвестный формат I²C.");
        return {};
    }
    int count = settings["i2cReadLength"].toInt(configured.size());
    if (count < 1 || count > 32 || configured.size() < count) {
        fail(error, "Тестовый ответ I²C короче заданной длины либо длина вне 1–32.");
        return {};
    }
    while (configured.size() > count)
        configured.removeLast();
    const int width = format.contains("32") ? 4 : format.contains("16") ? 2 : 1;
    if (configured.size() % width) {
        fail(error, "Длина тестового ответа не соответствует формату I²C.");
        return {};
    }
    QJsonArray result;
    for (int start = 0; start < configured.size(); start += width) {
        quint32 value = 0;
        const bool big = format.endsWith("be");
        for (int i = 0; i < width; ++i) {
            int b = configured[start + i].toInt(-1);
            if (b < 0 || b > 255 || configured[start + i].toDouble() != b) {
                fail(error, "Тестовые данные I²C должны быть целыми байтами 0–255.");
                return {};
            }
            value |= quint32(b) << (8 * (big ? width - 1 - i : i));
        }
        double decoded = value;
        if (format.startsWith("f32")) {
            float f;
            std::memcpy(&f, &value, sizeof f);
            decoded = f;
        } else if (format.startsWith('s') || format.startsWith('i')) {
            decoded = width == 1   ? double(qint8(value))
                      : width == 2 ? double(qint16(value))
                                   : double(qint32(value));
        }
        if (!std::isfinite(decoded)) {
            fail(error, "Ответ I²C содержит нечисловое значение.");
            return {};
        }
        result.append(decoded);
    }
    return result;
}

QColor validColor(const QJsonObject &i, const char *key, const QColor &fallback) {
    const QColor c(i.value(QLatin1String(key)).toString());
    return c.isValid() ? c : fallback;
}

QRectF rect(const QJsonObject &o) {
    return QRectF(o["x"].toDouble(), o["y"].toDouble(), o["width"].toDouble(100), o["height"].toDouble(100))
        .normalized();
}

QJsonObject defaultRobot(int id = 0) {
    return {
        {"id", id},
        {"name", QString("EV3 %1").arg(id + 1)},
        {"x", 400.0 + id * 250},
        {"y", 800.0},
        {"angle", 0.0},
        {"wheelDiameter", 56.0},
        {"track", 120.0},
        {"bodyWidth", 164.0},
        {"bodyLength", 124.0},
        {"leftPort", "B"},
        {"rightPort", "C"},
        {"reverseLeft", false},
        {"reverseRight", false},
        {"sensors",
         QJsonArray{QJsonObject{{"port", 1}, {"type", "color"}, {"x", 75.0}, {"y", 0.0}, {"angle", 0.0}},
                    QJsonObject{{"port", 2}, {"type", "ultrasonic"}, {"x", 90.0}, {"y", 0.0}, {"angle", 0.0}},
                    QJsonObject{{"port", 3}, {"type", "gyro"}, {"x", 0.0}, {"y", 0.0}, {"angle", 0.0}},
                    QJsonObject{{"port", 4}, {"type", "touch"}, {"x", 100.0}, {"y", 0.0}, {"angle", 0.0}}}}};
}
} // namespace

World::World(QObject *parent) : QObject(parent) {
    loadScene(defaultScene());
}

QJsonObject World::defaultScene(const QString &preset) {
    QJsonObject r = defaultRobot();
    QJsonArray items;
    if (preset == "line") {
        // A generous closed course with a straight entry: dimensions in mm.
        r["x"] = 500.0;
        r["y"] = 500.0;
        items.append(QJsonObject{{"type", "line"},
                                 {"x", 350},
                                 {"y", 500},
                                 {"x2", 1850},
                                 {"y2", 500},
                                 {"strokeWidth", 25},
                                 {"color", "#141414"}});
        items.append(QJsonObject{{"type", "curve"},
                                 {"points", QJsonArray{QJsonArray{1850, 500}, QJsonArray{2200, 500},
                                                       QJsonArray{2200, 1150}, QJsonArray{1850, 1150}}},
                                 {"strokeWidth", 25},
                                 {"color", "#141414"}});
        items.append(QJsonObject{{"type", "line"},
                                 {"x", 1850},
                                 {"y", 1150},
                                 {"x2", 550},
                                 {"y2", 1150},
                                 {"strokeWidth", 25},
                                 {"color", "#141414"}});
        items.append(QJsonObject{{"type", "curve"},
                                 {"points", QJsonArray{QJsonArray{550, 1150}, QJsonArray{150, 1150},
                                                       QJsonArray{150, 500}, QJsonArray{550, 500}}},
                                 {"strokeWidth", 25},
                                 {"color", "#141414"}});
    } else if (preset == "maze") {
        r["x"] = 250.0;
        r["y"] = 250.0;
        for (const auto &wall : QVector<QRectF>{{100, 100, 2200, 20},
                                                {100, 100, 20, 1400},
                                                {100, 1480, 2200, 20},
                                                {2280, 100, 20, 1400},
                                                {600, 100, 20, 950},
                                                {1100, 550, 20, 950},
                                                {1600, 100, 20, 950}})
            items.append(QJsonObject{{"type", "wall"},
                                     {"x", wall.x()},
                                     {"y", wall.y()},
                                     {"width", wall.width()},
                                     {"height", wall.height()},
                                     {"color", "#b6bdc9"}});
        items.append(QJsonObject{{"type", "zone"},
                                 {"id", "finish"},
                                 {"x", 1900},
                                 {"y", 1200},
                                 {"width", 300},
                                 {"height", 250},
                                 {"color", "#64bd7b"},
                                 {"role", "finish"}});
    } else if (preset == "ring") {
        r["x"] = 1200;
        r["y"] = 800;
        items.append(QJsonObject{{"type", "circle"},
                                 {"x", 650},
                                 {"y", 250},
                                 {"width", 1100},
                                 {"height", 1100},
                                 {"fill", "#ffffff"},
                                 {"stroke", "#121212"},
                                 {"strokeWidth", 30}});
        for (int i = 0; i < 8; ++i)
            items.append(QJsonObject{{"type", "can"},
                                     {"x", 1200 + 450 * std::cos(i * pi / 4)},
                                     {"y", 800 + 450 * std::sin(i * pi / 4)},
                                     {"radius", 33},
                                     {"color", i % 2 ? "#eeeeee" : "#262c34"}});
    }
    return {{"format", "ev3-studio-field"},
            {"version", 1},
            {"width", 2400},
            {"height", 1600},
            {"title", preset == "line"   ? "Линия"
                      : preset == "maze" ? "Лабиринт"
                      : preset == "ring" ? "Кегельринг"
                                         : "Свободный полигон"},
            {"backgroundColor", preset == "ring" ? "#333844" : "#fafaf8"},
            {"items", items},
            {"robots", QJsonArray{r}},
            {"realistic", false},
            {"wear", 25}};
}

QJsonObject World::scene() const {
    return m_scene;
}

bool World::loadScene(const QJsonObject &input, QString *error) {
    return loadScene(input, error, false, -1);
}

bool World::editScene(const QJsonObject &input, QString *error, int movedRobot) {
    return loadScene(input, error, true, movedRobot);
}

bool World::loadScene(const QJsonObject &input, QString *error, bool editing, int movedRobot) {
    if (error)
        error->clear();
    QJsonObject data = input;
    const auto finite = [](const QJsonValue &v) { return v.isDouble() && std::isfinite(v.toDouble()); };
    if (data.value("format").toString("ev3-studio-field") != "ev3-studio-field")
        return fail(error, "Неизвестный формат полигона.");
    if (data.value("version").toInt(1) != 1)
        return fail(error, "Версия полигона не поддерживается.");
    for (const auto &key : {QString("width"), QString("height")})
        if (!finite(data[key]) || data[key].toDouble() < 100 || data[key].toDouble() > 50000)
            return fail(error, "Размер поля должен быть от 100 до 50000 мм.");
    for (const char *key : {"fieldOriginX", "fieldOriginY"})
        if (data.contains(key) && (!finite(data[key]) || std::abs(data[key].toDouble()) > 1000000))
            return fail(error, "Некорректное начало координат поля.");
    if (data.contains("fieldDirt") &&
        (!finite(data["fieldDirt"]) || data["fieldDirt"].toDouble() < 0 || data["fieldDirt"].toDouble() > 100))
        return fail(error, tr("Загрязнение полигона должно быть от 0 до 100 %."));
    if (!data["items"].isArray() || data["items"].toArray().size() > 5000)
        return fail(error, "Некорректные элементы поля: допускается до 5000 объектов.");
    if (!data["robots"].isArray() || data["robots"].toArray().size() > 8)
        return fail(error, "На поле допускается до восьми роботов.");
    QSet<int> ids;
    QJsonArray robots;
    QMap<int, QJsonObject> livePoses;
    for (const auto &value : data["robots"].toArray()) {
        if (!value.isObject())
            return fail(error, "Некорректная конструкция робота.");
        QJsonObject cfg = value.toObject();
        // Some earlier scenes serialized a missing LEGO platform as JSON null.
        if (cfg.value("platform").isNull()) cfg.remove("platform");
        if (cfg.value("controller").toString() == "H")
            return fail(error, "Контроллер H-RCU больше не поддерживается в RoboMost.");
        if (cfg.contains("platform") && cfg["platform"] != "ev3" && cfg["platform"] != "zmrobo" && cfg["platform"] != "arduino" && cfg["platform"] != "vex")
            return fail(error, "Неизвестная платформа робота.");
        const bool zm = ZMRobotData::isZM(cfg);
        const bool uno = UnoRobotGeometry::matches(cfg);
        if (cfg.value("platform") == "arduino" && !uno) return fail(error, "Для 2D-робота Arduino выбери Uno.");
        if (zm) {
            if (!ZMRobotData::supportedController(cfg["controller"].toString("E6")) ||
                !QStringList{"e6-standard", "e6-sport", "m6", "car"}.contains(
                    cfg["chassis"].toString("e6-standard")))
                return fail(error, "Неизвестный контроллер или конструкция ZMROBO.");
            cfg = ZMRobotData::normalize(cfg);
        }
        const bool vex = VexIQ::matches(cfg);
        if (cfg.value("platform") == "vex" && !vex) return fail(error, "Неизвестный контроллер VEX IQ.");
        if (!zm && !uno && !vex) {
            if (!cfg.contains("platform"))
                cfg["platform"] = "ev3";
            if (!cfg.contains("controller"))
                cfg["controller"] = "EV3";
            if (cfg["controller"] != "EV3" && cfg["controller"] != "NXT" && cfg["controller"] != "SPIKE")
                return fail(error, "Неизвестный контроллер LEGO Mindstorms.");
        }
        const int id = cfg.value("id").toInt(-1);
        if (id < 0 || id > 100000 || ids.contains(id))
            return fail(error, "Идентификаторы роботов должны быть уникальными неотрицательными числами.");
        ids.insert(id);
        if (uno) {
            QJsonObject pins;
            if (!arduino::normalizeUnoPins(cfg.value("arduinoPins"), &pins, error)) return false;
            const auto geometry = UnoRobotGeometry::configuration(id);
            for (auto it = geometry.constBegin(); it != geometry.constEnd(); ++it)
                if (it.key() != "name" || !cfg.contains("name")) cfg[it.key()] = it.value();
            cfg["arduinoPins"] = pins;
        }
        if (!zm && cfg["controller"] == "NXT") {
            const auto geometry = LegoModelData::nxtGeometryDefaults();
            for (auto it = geometry.begin(); it != geometry.end(); ++it)
                if (!cfg.contains(it.key()))
                    cfg[it.key()] = it.value();
        }
        if (!zm && cfg["controller"] == "SPIKE") {
            auto geometry = LegoModelData::spikeGeometryDefaults();
            if (cfg["spikeModel"] == "Essential") {
                geometry["leftPort"] = "A";
                geometry["rightPort"] = "B";
            }
            for (auto it = geometry.begin(); it != geometry.end(); ++it)
                if (!cfg.contains(it.key()))
                    cfg[it.key()] = it.value();
        }
        if ((cfg["controller"] == "SPIKE" || cfg["controller"] == "NXT") && !cfg.contains("sensors"))
            cfg["sensors"] = QJsonArray{};
        const QJsonObject defaults = defaultRobot(id);
        for (auto it = defaults.begin(); it != defaults.end(); ++it)
            if (!cfg.contains(it.key()))
                cfg[it.key()] = it.value();
        if (!cfg["sensors"].isArray())
            return fail(error, "Некорректный список датчиков.");
        QJsonArray normalizedSensors;
        for (const auto &entry : cfg["sensors"].toArray()) {
            auto sensor = entry.toObject();
            sensor["platform"] = cfg["platform"];
            sensor["controller"] = cfg["controller"];
            if (vex) {
                const auto device = VexIQ::sensorDevice(sensor);
                sensor["vexDevice"] = device;
                if (!VexIQ::compatibleDevice(VexIQ::hardware(device), cfg.value("controller").toString()))
                    return fail(error, "Камера IQ AI Vision требует контроллер второго поколения.");
                // Earlier IQ 1 presets expressed the elevated sonar in LEGO height modules.
                if (device == "sonar" && sensor.value("height").isDouble() &&
                    sensor.value("heightModules").toInt() > 5)
                    sensor.remove("heightModules");
                if (cfg.value("frontSensorPlate").toBool())
                    VexIQ::updateFactorySensor(sensor, cfg.value("controller").toString(), false);
            }
            normalizedSensors.append(sensor);
        }
        cfg["sensors"] = normalizedSensors;
        if (RobotGeometry::isCar(cfg) && !zm) {
            auto car = RobotGeometry::drive(cfg);
            const auto defaults = LegoModelData::rallyDriveDefaults();
            for (auto it = defaults.begin(); it != defaults.end(); ++it)
                if (!car.contains(it.key()))
                    car[it.key()] = it.value();
            cfg["drive"] = car;
            const auto original = value.toObject();
            if (!original.contains("bodyLength"))
                cfg["bodyLength"] = 311.6;
            if (!original.contains("bodyWidth"))
                cfg["bodyWidth"] = 180.;
            if (!original.contains("track"))
                cfg["track"] = car["rearTrack"];
            if (!original.contains("wheelDiameter"))
                cfg["wheelDiameter"] = car["wheelDiameter"];
        }
        for (const auto &key : {QString("x"), QString("y"), QString("angle"), QString("wheelDiameter"),
                                QString("track"), QString("bodyWidth"), QString("bodyLength")})
            if (!finite(cfg[key]) || std::abs(cfg[key].toDouble()) > 100000)
                return fail(error, "Некорректный числовой параметр робота: " + key);
        if (cfg.contains("wear") &&
            (!finite(cfg["wear"]) || cfg["wear"].toDouble() < 0 || cfg["wear"].toDouble() > 100))
            return fail(error, "Изношенность робота должна быть от 0 до 100 %.");
        if (cfg["wheelDiameter"].toDouble() < 10 || cfg["wheelDiameter"].toDouble() > 300 ||
            cfg["track"].toDouble() < 20 || cfg["track"].toDouble() > 1000 ||
            cfg["bodyWidth"].toDouble() < 20 || cfg["bodyLength"].toDouble() < 20)
            return fail(error, "Проверь размеры робота, колею и диаметр колёс.");
        const int leftPort =
            zm ? ZMRobotData::motorIndex(cfg["leftPort"]) : portIndex(cfg.value("leftPort").toString());
        const int rightPort =
            zm ? ZMRobotData::motorIndex(cfg["rightPort"]) : portIndex(cfg.value("rightPort").toString());
        const auto validDrivePort = [&](int port, const QJsonValue &setting) {
            return (port >= 0 && port < motorCapacity(cfg)) || (setting.isString() && setting.toString().isEmpty());
        };
        if (!validDrivePort(leftPort, cfg["leftPort"]) || !validDrivePort(rightPort, cfg["rightPort"]) ||
            (leftPort >= 0 && leftPort == rightPort))
            return fail(error, "Колёсам нужны разные доступные моторные порты.");
        if (!zm && cfg["controller"] == "NXT" && (leftPort > 2 || rightPort > 2))
            return fail(error, "У NXT три моторных порта A–C.");
        const auto drive = RobotGeometry::drive(cfg);
        const bool car = RobotGeometry::isCar(cfg);
        auto finiteRange = [&](const QJsonObject &object, const char *key, double minimum, double maximum) {
            return !object.contains(key) || (finite(object[key]) && object[key].toDouble() >= minimum &&
                                             object[key].toDouble() <= maximum);
        };
        if (!drive.isEmpty() &&
            !QStringList{"car", "differential"}.contains(drive["type"].toString("differential")))
            return fail(error, "Неизвестный тип ходовой части.");
        int tractionPort = leftPort, steeringPort = rightPort;
        if (car) {
            tractionPort = zm ? ZMRobotData::motorIndex(drive["tractionPort"])
                              : portIndex(drive["tractionPort"].toString("B"));
            steeringPort = zm ? ZMRobotData::motorIndex(drive["steeringPort"])
                              : portIndex(drive["steeringPort"].toString("A"));
            if (!validDrivePort(tractionPort, drive["tractionPort"]) ||
                !validDrivePort(steeringPort, drive["steeringPort"]) || (tractionPort >= 0 && tractionPort == steeringPort))
                return fail(error, "Приводу и рулю нужны разные доступные моторные порты.");
            for (const char *key : {"wheelBase", "wheelbase", "frontTrack", "rearTrack", "track"})
                if (!finiteRange(drive, key, 20, 2000))
                    return fail(error, "Проверь колёсную базу и колею автомобиля.");
            for (const char *key : {"steeringRatio", "tractionRatio"})
                if (!finiteRange(drive, key, .05, 1000))
                    return fail(error, "Передаточное отношение должно быть положительным числом.");
            if (!finiteRange(drive, "steeringLimit", 0, 75) ||
                !finiteRange(drive, "initialSteeringAngle", -75, 75) ||
                !finiteRange(drive, "wheelDiameter", 10, 300) || !finiteRange(drive, "wheelWidth", 2, 150))
                return fail(error, "Проверь угол руля и размеры автомобильных колёс.");
            for (const char *key : {"acceleration", "braking", "lateralAcceleration"})
                if (!finiteRange(drive, key, 10, 50000))
                    return fail(error, "Проверь параметры ускорения автомобиля.");
            for (const char *key : {"rearAxleX", "frontAxleX"})
                if (!finiteRange(drive, key, -2000, 2000))
                    return fail(error, "Некорректное положение оси автомобиля.");
        }
        if (!zm && cfg["controller"] == "NXT" && (tractionPort > 2 || steeringPort > 2))
            return fail(error, "У NXT три моторных порта A–C.");
        const auto mechanism = cfg["mechanism"].toObject();
        if (!mechanism.isEmpty()) {
            const auto kind = mechanism["type"].toString("fixed");
            if (!QStringList{"fixed", "gripper", "kicker"}.contains(kind))
                return fail(error, "Неизвестный механизм робота.");
            for (const char *key : {"x", "y", "angle", "initialAngle"})
                if (!finiteRange(mechanism, key, -1000000, 1000000))
                    return fail(error, "Некорректное положение механизма.");
            for (const char *key : {"length", "width", "jawLength", "jawSeparation"})
                if (!finiteRange(mechanism, key, 8, 2000))
                    return fail(error, "Проверь размеры механизма.");
            if (!finiteRange(mechanism, "ratio", .05, 1000) || !finiteRange(mechanism, "jawWidth", 2, 64) ||
                !finiteRange(mechanism, "maxOpening", 0, 180))
                return fail(error, "Проверь раскрытие захвата и передачу механизма.");
            if (kind != "fixed") {
                const int port = zm ? ZMRobotData::motorIndex(mechanism["port"])
                                    : portIndex(mechanism["port"].toString("A"));
                if (port < 0 || port == tractionPort || port == steeringPort || port >= motorCapacity(cfg) ||
                    (!zm && cfg["controller"] == "NXT" && port > 2))
                    return fail(error, "Механизму нужен свободный доступный моторный порт.");
            }
            if (kind == "gripper" && mechanism["initialAngle"].toDouble() < 0)
                return fail(error, "Начальное положение захвата не может быть отрицательным.");
        }
        // Imported outlines are accepted only as bounded finite polygons.
        for (const auto &geometry : {drive["chassisPolygons"].toArray(), mechanism["polygons"].toArray()}) {
            if (geometry.size() > 128)
                return fail(error, "Слишком сложная геометрия робота.");
            for (const auto &poly : geometry) {
                const auto points = poly.toArray();
                if (points.size() < 3 || points.size() > 256)
                    return fail(error, "Некорректный контур робота.");
                for (const auto &entry : points) {
                    const auto a = entry.toArray();
                    if (a.size() != 2 || !finite(a[0]) || !finite(a[1]) || std::abs(a[0].toDouble()) > 5000 ||
                        std::abs(a[1].toDouble()) > 5000)
                        return fail(error, "Некорректная точка контура робота.");
                }
            }
        }
        for (const char *key : {"points", "jawPoints"}) {
            if (!mechanism.contains(key))
                continue;
            const auto points = mechanism[key].toArray();
            if (!mechanism[key].isArray() || points.size() < 2 || points.size() > 32)
                return fail(error, "Некорректная геометрия балки механизма.");
            for (const auto &entry : points) {
                const auto a = entry.toArray();
                if (a.size() != 2 || !finite(a[0]) || !finite(a[1]) || std::abs(a[0].toDouble()) > 2000 ||
                    std::abs(a[1].toDouble()) > 2000)
                    return fail(error, "Некорректная точка балки механизма.");
            }
        }
        const QString aliasError = zm ? QString() : SensorCatalog::validatePortNames(cfg);
        if (!aliasError.isEmpty())
            return fail(error, aliasError);
        QSet<int> ports;
        const auto sensors = cfg["sensors"].toArray();
        if (sensors.size() > sensorCapacity(cfg))
            return fail(error,
                        QString("У выбранного контроллера %1 входов датчиков.").arg(sensorCapacity(cfg)));
        for (const auto &s : sensors) {
            const auto sensor = s.toObject();
            const int p = sensor["port"].toInt();
            if (p < 1 || p > sensorCapacity(cfg) || ports.contains(p))
                return fail(error,
                            QString("Порты датчиков 1–%1 должны быть уникальными.").arg(sensorCapacity(cfg)));
            ports.insert(p);
            if (sensor.contains("heightModules") &&
                (!sensor["heightModules"].isDouble() || sensor["heightModules"].toDouble() < 1 ||
                 sensor["heightModules"].toDouble() > 5 ||
                 sensor["heightModules"].toDouble() != sensor["heightModules"].toInt()))
                return fail(error, "Высота датчика должна быть целым числом от 1 до 5 модулей.");
            if (sensor.contains("direction") && sensor["direction"].toString() != "down" &&
                sensor["direction"].toString() != "forward")
                return fail(error, "Направление датчика: down или forward.");
            if (zm ? !QStringList{"light", "color", "laser", "sonar", "led", "touch", "ir", "gyro", "line",
                                  "eye", "sound", "nfc", "rf", "iot", "ai_camera"}
                          .contains(sensor["type"].toString())
                   : (SensorCatalog::find(sensor["type"].toString(), cfg).modes.isEmpty() &&
                      sensor["type"].toString() != "nxt_touch"))
                return fail(error, "Неизвестный тип датчика: " + sensor["type"].toString());
            for (const auto &key : {QString("x"), QString("y"), QString("angle")})
                if (sensor.contains(key) &&
                    (!finite(sensor[key]) || std::abs(sensor[key].toDouble()) > 10000))
                    return fail(error, "Некорректное положение датчика.");
        }
        if (sharedConnectors(cfg)) {
            const int mechanismPort =
                zm ? ZMRobotData::motorIndex(mechanism["port"]) : portIndex(mechanism["port"].toString());
            for (const auto &entry : sensors) {
                const int port = entry.toObject()["port"].toInt() - 1;
                const auto type = cfg.value("motorTypes").toObject().value(QString(QChar('A' + port))).toString();
                const bool motorPort = type.isEmpty() ? port == leftPort || port == rightPort : type != "none";
                const bool disconnected = cfg["spikeModel"] == "Essential" &&
                    cfg["motorTypes"].toObject()[QString(QChar('A' + port))] == "none";
                if ((motorPort && !disconnected) ||
                    (!mechanism.isEmpty() && mechanism["type"] != "fixed" && port == mechanismPort))
                    return fail(error, "Общий порт не может одновременно обслуживать мотор и датчик.");
            }
        }
        if (zm) {
            const auto cells = cfg.value("cells").toObject();
            if (cfg.contains("cells") && !cfg["cells"].isObject())
                return fail(error, "Некорректная память ZMROBO.");
            for (auto it = cells.begin(); it != cells.end(); ++it) {
                bool ok = false;
                const int address = it.key().toInt(&ok);
                if (!ok || address < 1 || address > ZMRobotData::MemoryCellCount || !finite(it.value()) ||
                    std::abs(it.value().toDouble()) > 1e9)
                    return fail(error, "Ячейки памяти ZMROBO: адрес 1–156 и конечное число.");
            }
            for (const auto &entry : sensors) {
                const auto sensor = entry.toObject();
                const auto settings = sensor["settings"].toObject();
                for (const QString key : {QString("lineColors"), QString("eyeColors")})
                    if (settings.contains(key)) {
                        const auto colors = settings[key].toArray();
                        const bool line = key == "lineColors";
                        if (!settings[key].isArray() || colors.size() != (line ? 7 : 8))
                            return fail(error, "Некорректное число цветов модуля ZMROBO.");
                        for (const auto &color : colors)
                            if (!finite(color) || color.toInt() != color.toDouble() || color.toInt() < 0 ||
                                color.toInt() > (line ? 7 : 0xffffff))
                                return fail(error, "Некорректный цвет модуля ZMROBO.");
                    }
                for (const auto &key : {QString("blackLevel"), QString("whiteLevel")})
                    if (!finiteRange(settings, key.toUtf8().constData(), 0, 65535))
                        return fail(error, "Калибровка цвета должна быть от 0 до 65535.");
                if (settings["whiteLevel"].toDouble(cfg["white"].toDouble(1000)) <=
                    settings["blackLevel"].toDouble(cfg["black"].toDouble(100)))
                    return fail(error, "Значение белого должно быть больше чёрного.");
                if (settings.contains("lineThreshold") && !finiteRange(settings, "lineThreshold", 0, 100))
                    return fail(error, "Порог линейки должен быть от 0 до 100.");
                if (settings.contains("eyeMode") &&
                    (!finiteRange(settings, "eyeMode", 0, 9) ||
                     settings["eyeMode"].toDouble() != settings["eyeMode"].toInt()))
                    return fail(error, "Некорректный режим умного глаза.");
                if (settings.contains("eyeColor") &&
                    (!finiteRange(settings, "eyeColor", 0, 0xffffff) ||
                     settings["eyeColor"].toDouble() != settings["eyeColor"].toInt()))
                    return fail(error, "Некорректный цвет умного глаза.");
            }
        }
        if (cfg.contains("startPose")) {
            const auto pose = cfg.value("startPose").toObject();
            for (const char *key : {"x", "y", "angle"})
                if (!finite(pose.value(key)) || std::abs(pose.value(key).toDouble()) > 1000000)
                    return fail(error, "Некорректная точка старта робота.");
        }
        if (editing && id != movedRobot) {
            const auto *current = findRobot(id);
            if (current && cfg.value("x") == current->config.value("x") &&
                cfg.value("y") == current->config.value("y") &&
                cfg.value("angle") == current->config.value("angle"))
                livePoses.insert(id, {{"x", current->position.x()}, {"y", current->position.y()},
                                      {"angle", current->heading}});
        }
        robots.append(cfg);
    }
    const QSet<QString> kinds{"line", "wall", "rect", "rectangle", "circle",  "ellipse",
                              "can",  "ball", "zone", "curve", "curvedWall",     "polygon", "image"};
    for (const auto &v : data["items"].toArray()) {
        if (!v.isObject())
            return fail(error, "Некорректный объект полигона.");
        const auto o = v.toObject();
        if (!kinds.contains(o["type"].toString()))
            return fail(error, "Неизвестный объект поля: " + o["type"].toString());
        for (auto it = o.begin(); it != o.end(); ++it)
            if (it.value().isDouble() &&
                (!std::isfinite(it.value().toDouble()) || std::abs(it.value().toDouble()) > 1000000))
                return fail(error, "Слишком большое значение параметра объекта.");
        if (o["type"] == "curvedWall") {
            if (o.contains("points") && o["points"].toArray().size() != 4)
                return fail(error, "Кривая стена требует четыре точки Безье.");
            const double thickness = o["strokeWidth"].toDouble(o["width"].toDouble(20));
            if (!std::isfinite(thickness) || thickness <= 0 || thickness > 10000)
                return fail(error, "Некорректная толщина кривой стены.");
        }
        if (o["points"].isArray())
            for (const auto &p : o["points"].toArray()) {
                const auto a = p.toArray();
                if (a.size() != 2 || !finite(a[0]) || !finite(a[1]) || std::abs(a[0].toDouble()) > 1000000 ||
                    std::abs(a[1].toDouble()) > 1000000)
                    return fail(error, "Некорректная точка линии.");
            }
    }
    if (!data.contains("fieldOriginX"))
        data["fieldOriginX"] = 0;
    if (!data.contains("fieldOriginY"))
        data["fieldOriginY"] = 0;
    data["robots"] = robots;
    data["format"] = "ev3-studio-field";
    data["version"] = 1;
    m_scene = data;
    rebuild(false, livePoses);
    emit sceneChanged();
    emit advanced();
    return true;
}

QPainterPath World::itemPath(const QJsonObject &o) {
    if (FieldGeometry::isCurve(o["type"].toString()))
        return FieldGeometry::curvePath(o);
    QPainterPath p;
    const QString type = o["type"].toString();
    const auto pts = o["points"].toArray();
    if (type == "line" || type == "polygon" ||
        (type == "wall" && o.contains("x2") && !o.contains("height"))) {
        if (pts.size() >= 2) {
            p.moveTo(point(pts[0].toArray()));
            for (int k = 1; k < pts.size(); ++k)
                p.lineTo(point(pts[k].toArray()));
            if (type == "polygon")
                p.closeSubpath();
        } else {
            p.moveTo(o["x"].toDouble(), o["y"].toDouble());
            p.lineTo(o["x2"].toDouble(), o["y2"].toDouble());
        }
    } else if (type == "circle" || type == "ellipse" || (type == "zone" && o["kind"].toString() == "ellipse"))
        p.addEllipse(rect(o));
    else if (type == "can" || type == "ball") {
        const double r = o["radius"].toDouble(type == "can" ? 33 : 25);
        p.addEllipse(QPointF(o["x"].toDouble(), o["y"].toDouble()), r, r);
    } else
        p.addRect(rect(o));
    return p;
}

void World::paintFloor() {
    const double width = m_scene["width"].toDouble(), height = m_scene["height"].toDouble();
    m_fieldDirtImage = makeFieldDirt(width, height, m_scene.value("fieldDirt").toDouble());
    m_floorScale = std::min(1.0, 2600.0 / std::max(width, height));
    m_floor = QImage(std::max(1, int(std::ceil(width * m_floorScale))),
                     std::max(1, int(std::ceil(height * m_floorScale))), QImage::Format_RGB32);
    m_floor.fill(validColor(m_scene, "backgroundColor", QColor("#fafaf8")));
    QPainter p(&m_floor);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(m_floorScale, m_floorScale);
    p.translate(-m_scene.value("fieldOriginX").toDouble(), -m_scene.value("fieldOriginY").toDouble());
    const auto items = m_scene["items"].toArray();
    QList<QJsonObject> coatings;
    for (const auto &v : items) {
        const auto o = v.toObject();
        const auto type = o["type"].toString();
        if (type == "can" || type == "ball" || type == "wall" || type == "curvedWall" || type == "zone" || o["guide"].toBool())
            continue;
        const auto reflectance = o.value("reflectance");
        if (reflectance.isDouble() && reflectance.toDouble() >= 0 && reflectance.toDouble() <= 100)
            coatings.append(o);
        p.save();
        if (o["clip"].isArray()) {
            const auto a = o["clip"].toArray();
            if (a.size() == 4)
                p.setClipRect(QRectF(a[0].toDouble(), a[1].toDouble(), a[2].toDouble(), a[3].toDouble()));
        }
        if (type == "image") {
            QImage image;
            if (o["data"].toString().startsWith("data:"))
                image.loadFromData(QByteArray::fromBase64(o["data"].toString().section(',', 1).toLatin1()));
            else
                image.load(o["path"].toString());
            if (!image.isNull())
                p.drawImage(rect(o), image);
            p.restore();
            continue;
        }
        const bool strokeLine = type == "line" || type == "curve";
        const double width = o["strokeWidth"].toDouble(strokeLine ? o["width"].toDouble(20) : 0);
        const QColor ink = validColor(o, "stroke", validColor(o, "color", QColor("#111111")));
        p.setPen(width > 0
                     ? QPen(ink, width, Qt::SolidLine,
                            o["lineCap"].toString() == "butt" ? Qt::FlatCap : Qt::RoundCap, Qt::RoundJoin)
                     : QPen(Qt::NoPen));
        const QColor fill = validColor(
            o, "fill", strokeLine ? QColor(Qt::transparent) : validColor(o, "color", QColor("#111111")));
        p.setBrush(fill.alpha() > 0 ? QBrush(fill) : QBrush(Qt::NoBrush));
        p.drawPath(itemPath(o));
        p.restore();
    }
    const auto fieldTransform = p.transform();
    if (!m_fieldDirtImage.isNull()) {
        p.resetTransform();
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(m_floor.rect(), m_fieldDirtImage);
    }
    p.end();

    m_opticalCoatings = QImage();
    if (coatings.isEmpty()) return;
    // Coverage is sampled separately from visible field colours.
    m_opticalCoatings = QImage(m_floor.size(), QImage::Format_ARGB32);
    m_opticalCoatings.fill(Qt::transparent);
    QPainter optical(&m_opticalCoatings);
    optical.setTransform(fieldTransform);
    for (const auto &item : coatings) {
        optical.save();
        const auto clip = item.value("clip").toArray();
        if (clip.size() == 4)
            optical.setClipRect(QRectF(clip[0].toDouble(), clip[1].toDouble(), clip[2].toDouble(), clip[3].toDouble()));
        const int gray = qRound(255 * item.value("reflectance").toDouble() / 100);
        const QColor color(gray, gray, gray);
        const auto type = item.value("type").toString();
        const bool line = type == "line" || type == "curve";
        const double width = item.value("strokeWidth").toDouble(item.value("width").toDouble(20));
        optical.setPen(line && width > 0
                           ? QPen(color, width, Qt::SolidLine,
                                  item.value("lineCap") == "butt" ? Qt::FlatCap : Qt::RoundCap, Qt::RoundJoin)
                           : QPen(Qt::NoPen));
        optical.setBrush(line ? QBrush(Qt::NoBrush) : QBrush(color));
        optical.drawPath(itemPath(item));
        optical.restore();
    }
    if (!m_fieldDirtImage.isNull()) {
        optical.resetTransform();
        optical.setRenderHint(QPainter::SmoothPixmapTransform);
        optical.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        optical.drawImage(m_opticalCoatings.rect(), m_fieldDirtImage);
    }
}

double World::fieldDirtAt(const QPointF &position) const {
    const double x = position.x() - m_scene.value("fieldOriginX").toDouble();
    const double y = position.y() - m_scene.value("fieldOriginY").toDouble();
    const int column = int(std::floor(x * m_fieldDirtImage.width() / m_scene.value("width").toDouble()));
    const int row = int(std::floor(y * m_fieldDirtImage.height() / m_scene.value("height").toDouble()));
    return m_fieldDirtImage.valid(column, row) ? qAlpha(m_fieldDirtImage.pixel(column, row)) / 255. : 0.;
}

void World::accumulateWheelDirt(Robot &robot, const QPointF &previousPosition, double previousHeading) {
    if (m_fieldDirtImage.isNull() ||
        (robot.position == previousPosition && robot.heading == previousHeading)) return;
    const bool car = RobotGeometry::isCar(robot.config);
    const double axleX = car ? RobotGeometry::rearAxleX(robot.config) : 0.;
    const double track = car ? RobotGeometry::drive(robot.config).value("rearTrack").toDouble(134.456)
                             : robot.config.value("track").toDouble(120.);
    for (int side = 0; side < 2; ++side) {
        const QPointF local(axleX, (side == 0 ? -1. : 1.) * track / 2.);
        const QPointF before = previousPosition + rotate(local, previousHeading);
        const QPointF after = robot.position + rotate(local, robot.heading);
        const double dirt = fieldDirtAt((before + after) / 2.);
        // The extra contamination from the surface is proportional to real wheel travel.
        const double gain = -std::expm1(-std::log(2.) * dirt * length(after - before) / 10000.);
        auto &level = robot.wheelDirt[side];
        level += (1. - level) * gain;
    }
}

void World::rebuild(bool atStart, const QMap<int, QJsonObject> &livePoses) {
    m_time = 0;
    m_relayElapsedOffset = 0;
    m_finishedAt = -1;
    m_visitedZones.clear();
    m_task = {};
    m_judge = {};
    m_customTaskMemory = {};
    m_courseTaskMemory = {};
    m_previousPose.clear();
    m_routeProgress.clear();
    m_offLineSince.clear();
    m_mazeOut.clear();
    m_mazeBack.clear();
    m_slalomPassed.clear();
    m_slalomPenalized.clear();
    m_movedCans.clear();
    m_referenceLine = {};
    m_robots.clear();
    m_props.clear();
    m_obstacles.clear();
    m_obstacleColors.clear();
    for (const auto &v : m_scene["robots"].toArray()) {
        Robot r;
        r.config = v.toObject();
        const auto start = r.config.value("startPose").toObject();
        const auto pose = atStart && !start.isEmpty() ? start
                          : livePoses.value(r.config.value("id").toInt(), r.config);
        r.position = {pose.value("x").toDouble(), pose.value("y").toDouble()};
        r.heading = pose.value("angle").toDouble();
        r.vexInitialHeading=r.heading;
        const auto reverse = r.config["motorReverse"].toObject();
        const auto brakes = r.config["motorBrake"].toObject();
        for (int port = 0; port < motorCapacity(r.config); ++port) {
            QString key(QChar('A' + port));
            r.motors[port].reversed = reverse[key].toBool();
            r.motors[port].defaultBrake = brakes.value(key).toBool(true);
        }
        for (const auto &entry : r.config["sensors"].toArray()) {
            auto sensor = entry.toObject();
            int port = sensor["port"].toInt();
            if (port >= 1 && port <= sensorCapacity(r.config)) {
                r.sensorModes[port] =
                    SensorCatalog::normaliseMode(sensor["type"].toString(), sensor["mode"], r.config);
                auto settings = sensor["settings"].toObject();
                r.gyroOffsets[port - 1] =
                    (settings["zeroAtStart"].toBool() ? r.heading : 0) - settings["offset"].toDouble();
            }
        }
        if (ZMRobotData::isZM(r.config)) {
            // Reading an absent optional object through mutable operator[]
            // inserts JSON null into the editable robot configuration. A later
            // inspector change would then fail memory validation on reload.
            r.zmCells = r.config.value("cells").toObject();
            QJsonObject gyroZero, thresholds, lineColors, eyeColors, eyeModes, eyeColor, lamps, lightLeds;
            for (const auto &entry : r.config["sensors"].toArray()) {
                const auto sensor = entry.toObject();
                const auto key = QString::number(sensor["port"].toInt());
                const auto type = sensor["type"].toString();
                const auto settings = sensor["settings"].toObject();
                gyroZero[key] = r.heading;
                if (type == "light" || type == "color" || type == "line")
                    lightLeds[key] = settings.value("lightLed").toBool(true);
                if (type == "led")
                    lamps[key] = settings.value("initialColor").toInt();
                if (type == "line") {
                    thresholds[key] = settings["lineThreshold"].toDouble(50);
                    lineColors[key] = settings.contains("lineColors")
                                          ? settings["lineColors"]
                                          : QJsonValue(QJsonArray{7, 7, 7, 7, 7, 7, 7});
                }
                if (type == "eye") {
                    eyeModes[key] = settings["eyeMode"].toInt();
                    eyeColor[key] = settings["eyeColor"].toInt(0xff0000);
                    eyeColors[key] = settings.contains("eyeColors")
                                         ? settings["eyeColors"]
                                         : QJsonValue(QJsonArray{0, 0, 0, 0, 0, 0, 0, 0});
                }
            }
            r.zmDevices = QJsonObject{{"gyroZero", gyroZero},
                                      {"lineThresholds", thresholds},
                                      {"lineColors", lineColors},
                                      {"eyeColors", eyeColors},
                                      {"eyeModes", eyeModes},
                                      {"eyeColor", eyeColor},
                                      {"eyeTx", QJsonObject{}},
                                      {"lamps", lamps},
                                      {"lightLeds", lightLeds},
                                      {"soundChannels", QJsonObject{}},
                                      {"volume", 20}};
        }
        if (r.config["controller"] == "SPIKE") {
            r.spikeYawZero = r.heading;
            r.soundVolume = 100;
            for (int n = 0; n < 25; ++n)
                r.spikeDisplay.append(0);
        }
        r.powerTimer = m_scene["powerDownTimer"].toInt(0);
        const auto mechanism = r.config["mechanism"].toObject();
        r.mechanismAngle = mechanism["initialAngle"].toDouble();
        if (mechanism["type"].toString() == "gripper")
            r.mechanismAngle = clamp(r.mechanismAngle, 0, RobotGeometry::mechanismLimit(mechanism));
        const auto drive = RobotGeometry::drive(r.config);
        r.steeringAngle = clamp(drive["initialSteeringAngle"].toDouble(),
                                -drive["steeringLimit"].toDouble(35), drive["steeringLimit"].toDouble(35));
        m_robots.append(r);
    }
    if (m_robots.size() == 2 &&
        (ZMRobotData::isZM(m_robots[0].config) || ZMRobotData::isZM(m_robots[1].config))) {
        m_robots[0].peer = m_robots[1].config["id"].toInt();
        m_robots[1].peer = m_robots[0].config["id"].toInt();
    }
    const auto items = m_scene["items"].toArray();
    const auto rules = m_scene.value("courseRules").toObject();
    const bool seniorTravel = rules.value("type") == "travelSenior";
    for (int i = 0; i < items.size(); ++i) {
        const auto o = items[i].toObject();
        const auto type = o["type"].toString();
        if (type == "wall" || type == "curvedWall" || o["solid"].toBool()) {
            QPainterPath p = itemPath(o);
            if (type == "curvedWall")
                p = FieldGeometry::curvedWallSolid(o);
            else if (type == "line" || type == "curve" || (o.contains("x2") && !o.contains("height"))) {
                QPainterPathStroker st;
                st.setWidth(o["strokeWidth"].toDouble(o["width"].toDouble(20)));
                st.setCapStyle(Qt::SquareCap);
                p = st.createStroke(p);
            }
            m_obstacles.append(p);
            m_obstacleColors.append(validColor(o, "color", validColor(o, "fill", QColor("#b4b4b4"))));
        }
        if (type == "can" || type == "ball") {
            Prop p;
            p.itemIndex = i;
            p.type = type;
            p.position = {o["x"].toDouble(), o["y"].toDouble()};
            p.radius = o["radius"].toDouble(type == "can" ? 33 : 25);
            const auto motion = o.value("motion").toObject();
            p.smoothCylinder = seniorTravel && type == "can" && o.value("role") == "obstacle" &&
                               !motion.isEmpty() &&
                               (o.value("id") == rules.value("obstacle").toString("course-0") ||
                                rules.value("obstacles").toArray().contains(o.value("id")));
            if (p.smoothCylinder && p.radius == 33)
                p.radius = 80;
            p.color = validColor(o, "color", QColor("#e1e4ea"));
            p.mass = type == "can" ? 1 : .3;
            p.drag = type == "can" ? 8 : 1.8;
            p.bounce = type == "can" ? 0 : .45;
            // Imported lane geometry is in centimetres and radians.
            const double motionMin = motion.value("min").toDouble() * 10;
            const double motionMax = motion.value("max").toDouble() * 10;
            const double motionSpeed = motion.value("speed").toDouble() * 10;
            if (std::isfinite(motionMax - motionMin) && motionMax > motionMin &&
                motionSpeed > 0 && motionSpeed <= 1000) {
                const double heading = motion.value("heading").toDouble();
                p.motionOrigin = {motion.value("originX").toDouble(p.position.x() / 10) * 10,
                                  motion.value("originY").toDouble(p.position.y() / 10) * 10};
                p.motionAxis = {std::cos(heading), std::sin(heading)};
                p.motionMin = motionMin;
                p.motionMax = motionMax;
                p.motionSpeed = motionSpeed;
            }
            if (o["ballType"].toString() == "pingpong") {
                p.radius = 20;
                p.mass = .08;
                p.drag = 1.2;
                p.bounce = .7;
            }
            if (o["ballType"].toString() == "tennis") {
                p.radius = 33.5;
                p.mass = .45;
                p.drag = 2.3;
                p.bounce = .42;
            }
            m_props.append(p);
        }
    }
    const auto reference = rules["centerline"].toArray();
    if (reference.size() > 1) {
        QPainterPath line;
        line.moveTo(point(reference[0].toArray()) * 10);
        for (int n = 1; n < reference.size(); ++n)
            line.lineTo(point(reference[n].toArray()) * 10);
        QPainterPathStroker stroke;
        stroke.setWidth(rules["lineWidth"].toDouble(5) * 10);
        stroke.setCapStyle(Qt::RoundCap);
        m_referenceLine = stroke.createStroke(line);
    }
    for (const auto &r : m_robots)
        m_previousPose[r.config["id"].toInt()] = r.position;
    if (atStart && !m_obstacles.isEmpty()) {
        for (auto &r : m_robots) {
            const auto body = robotBody(r, r.position, r.heading);
            for (const auto &obstacle : m_obstacles) {
                if (!body.intersects(obstacle)) continue;
                // A flush contact is legal. Only reject actual penetration.
                const auto overlap = body.intersected(obstacle).boundingRect();
                if (overlap.width() > .5 && overlap.height() > .5) {
                    r.blocked = true;
                    break;
                }
            }
        }
    }
    paintFloor();
    updateTask();
}

World::Robot *World::findRobot(int id) {
    for (auto &r : m_robots)
        if (r.config["id"].toInt() == id)
            return &r;
    return nullptr;
}

const World::Robot *World::findRobot(int id) const {
    for (const auto &r : m_robots)
        if (r.config["id"].toInt() == id)
            return &r;
    return nullptr;
}

QJsonObject World::robotConfig(int id) const {
    const auto r = findRobot(id);
    return r ? r->config : QJsonObject{};
}

QImage World::zmDisplayImage(int id) const {
    const auto *r = findRobot(id);
    return r ? r->zmDisplay : QImage{};
}

void World::updateZmDisplay(int id, const QJsonObject &command) {
    auto *r = findRobot(id);
    if (!r || !ZMRobotData::isZM(r->config)) return;
    const auto operation = command.value("op").toString();
    if (operation != "clear" && operation != "text" && operation != "dot" && operation != "line") return;
    const auto color565 = [](const QJsonValue &value, int fallback = 0) {
        const int word = qBound(0, value.toInt(fallback), 65535);
        const int red = word >> 11, green = (word >> 5) & 63, blue = word & 31;
        return QColor((red << 3) | (red >> 2), (green << 2) | (green >> 4), (blue << 3) | (blue >> 2));
    };
    if (r->zmDisplay.isNull()) {
        const auto size = r->config.value("controller") == "M6" ? QSize(320, 240) : QSize(240, 320);
        r->zmDisplay = QImage(size, QImage::Format_RGB32);
        r->zmDisplay.fill(r->zmDisplayBackground);
    }
    if (operation == "clear") {
        r->zmDisplayBackground = color565(command.value("color"));
        r->zmDisplay.fill(r->zmDisplayBackground);
        r->zmDisplayRows.clear();
        return;
    }
    if (operation == "dot" || operation == "line") {
        const auto color = color565(command.value("color"));
        if (operation == "dot") {
            const QPoint point(command.value("x").toInt(), command.value("y").toInt());
            if (r->zmDisplay.rect().contains(point)) r->zmDisplay.setPixelColor(point, color);
        } else {
            const auto coordinate = [&command](const QString &name) {
                return qRound(qBound(-131072., command.value(name).toDouble(), 131072.));
            };
            QPainter painter(&r->zmDisplay);
            painter.setPen(color);
            painter.drawLine(coordinate("x1"), coordinate("y1"), coordinate("x2"), coordinate("y2"));
        }
        return;
    }

    const int row = command.value("row").toInt();
    const int x = qBound(-32768, command.value("x").toInt(), 65535);
    int y = qBound(-32768, command.value("y").toInt(), 65535);
    const int height = 16 << qBound(0, command.value("font").toInt(), 4);
    QFont font(QStringLiteral("monospace"));
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(height * 7 / 8);
    const int glyphWidth = QFontMetrics(font).horizontalAdvance(QLatin1Char('0'));
    if (glyphWidth > 0) font.setStretch(qBound(1, (height / 2) * 100 / glyphWidth, 4000));

    QPainter painter(&r->zmDisplay);
    painter.setFont(font);
    painter.setPen(color565(command.value("fg"), 65535));
    const auto background = color565(command.value("bg"));
    const bool transparent = command.value("transparent").toBool();
    // Firmware line writes replace the same logical row. Keeping its bounds
    // lets shorter writes erase the old tail without touching other rows.
    if (row > 0) painter.fillRect(r->zmDisplayRows.take(row), r->zmDisplayBackground);
    QRect updated;
    for (const auto &line : command.value("text").toString().left(1000).split(QLatin1Char('\n'))) {
        if (y >= r->zmDisplay.height()) break;
        const QRect rect(x, y, int(line.toUcs4().size()) * (height / 2), height);
        const auto visible = rect.intersected(r->zmDisplay.rect());
        if (!visible.isEmpty()) {
            if (!transparent) painter.fillRect(visible, background);
            painter.drawText(rect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, line);
            updated = updated.united(visible);
        }
        y += height;
    }
    if (row > 0 && !updated.isEmpty()) r->zmDisplayRows.insert(row, updated);
}

QJsonObject World::robotState(const Robot &r) const {
    QJsonObject o = r.config;
    o["x"] = r.position.x();
    o["y"] = r.position.y();
    o["angle"] = r.heading;
    QJsonArray motors, encoders, busy, speeds;
    const int count = motorCapacity(r.config);
    for (int index = 0; index < count; ++index) {
        const auto &m = r.motors[index];
        motors.append(m.power);
        encoders.append(m.encoder);
        busy.append(m.hasTarget);
        speeds.append(m.actual);
    }
    o["motors"] = motors;
    o["encoders"] = encoders;
    o["motorBusy"] = busy;
    o["motorSpeeds"] = speeds;
    o["screenFrame"] = r.screenFrame;
    if (r.config["controller"] == "NXT") {
        o["screenWidth"] = 100;
        o["screenHeight"] = 64;
        o["screenEncoding"] = "nxt-pages";
    } else if (r.config["controller"] == "SPIKE") {
        o["screenWidth"] = 5;
        o["screenHeight"] = 5;
        o["screenEncoding"] = "spike-led";
    } else {
        o["screenWidth"] = 178;
        o["screenHeight"] = 128;
        o["screenEncoding"] = "ev3-rows";
    }
    if (r.config["controller"] == "SPIKE") {
        auto pixels = r.spikeDisplay;
        if (pixels.size() != 25) {
            pixels = {};
            for (int n = 0; n < 25; ++n)
                pixels.append(0);
        }
        for (int turn = 0; turn < r.spikeDisplayOrientation; ++turn) {
            auto rotated = pixels;
            for (int y = 0; y < 5; ++y)
                for (int x = 0; x < 5; ++x)
                    rotated[x * 5 + 4 - y] = pixels[y * 5 + x];
            pixels = rotated;
        }
        o["spike"] = QJsonObject{{"display", pixels},
                                 {"displayText", r.spikeDisplayText},
                                 {"displayOrientation", r.spikeDisplayOrientation},
                                 {"statusLight", QJsonObject{{"color", r.spikeStatusColor},
                                                             {"brightness", r.spikeStatusBrightness}}},
                                 {"sensorOutputs", r.spikeSensorOutputs},
                                 {"yaw", r.heading - r.spikeYawZero}};
    }
    o["soundVolume"] = r.soundVolume;
    QJsonObject values;
    for (const auto &v : r.config["sensors"].toArray()) {
        const auto s = v.toObject();
        const QString type = s["type"].toString();
        const bool vexRange = VexIQ::matches(r.config) &&
            (type == "ultrasonic" || type == "sonar" || type == "laser");
        QJsonObject data{{"type", type}, {"port", s["port"]}};
        if (ZMRobotData::isZM(r.config)) {
            QString problem;
            bool numericMode = false;
            const int configuredMode = s["mode"].toString().toInt(&numericMode);
            const QJsonValue mode = numericMode && (type == "color" || type == "laser")
                                        ? QJsonValue(configuredMode)
                                    : s["mode"].isDouble() ? s["mode"]
                                                           : QJsonValue();
            if (type == "color" && s["mode"] == "rgb")
                data["value"] = QJsonArray{zmRead(r, s["port"].toInt(), type, 2, &problem),
                                           zmRead(r, s["port"].toInt(), type, 1, &problem),
                                           zmRead(r, s["port"].toInt(), type, 3, &problem)};
            else
                data["value"] = zmRead(r, s["port"].toInt(), type, mode, &problem);
            if (!problem.isEmpty())
                data["error"] = problem;
            values[QString::number(s["port"].toInt())] = data;
            continue;
        }
        if (r.config["controller"] == "SPIKE") {
            QString problem;
            const int port = s["port"].toInt() - 1;
            auto mode = s["mode"].toString();
            if (type == "color") {
                data["reflected"] = spikeRead(r, port, "color", "reflection", &problem);
                data["color"] = spikeRead(r, port, "color", "color", &problem);
                data["rgbRaw"] = spikeRead(r, port, "color", "rgbi", &problem);
                data["rgbi"] = data["rgbRaw"];
                if (mode == "rgbRaw" || mode == "rgb")
                    mode = "rgbi";
                if (mode != "color" && mode != "rgbi")
                    mode = "reflection";
                data["value"] = mode == "color"  ? data["color"]
                                : mode == "rgbi" ? data["rgbi"]
                                                 : data["reflected"];
            } else if (type == "ultrasonic" || type == "sonar") {
                data["value"] = spikeRead(r, port, "distance", QString(), &problem);
                mode = "distanceMm";
                data["unit"] = "мм";
            } else if (type == "touch" || type == "nxt_touch") {
                data["force"] = spikeRead(r, port, "force", QString(), &problem);
                data["pressed"] = spikeRead(r, port, "force", "pressed", &problem);
                if (mode == "touch")
                    mode = "pressed";
                if (mode != "pressed")
                    mode = "force";
                data["value"] = mode == "pressed" ? data["pressed"] : data["force"];
            } else
                problem = "Этот датчик не поддерживается контроллером SPIKE.";
            data["mode"] = mode;
            if (!problem.isEmpty())
                data["error"] = problem;
            values[QString::number(port + 1)] = data;
            continue;
        }
        if (type == "color" || type == "light" || type == "nxt_light") {
            const auto rgb = objectColor(r, s);
            data["value"] = reflected(r, s, false);
            data["reflected"] = reflected(r, s, false);
            data["ambient"] = reflected(r, s, true);
            data["color"] = colorId(rgb);
            data["rgb"] = QJsonArray{rgb.red() * 4, rgb.green() * 4, rgb.blue() * 4};
            const auto raw = colorRaw(r, s, false), rgbRaw = colorRaw(r, s, true);
            const int mode = colorMode(r, s);
            data["mode"] = QStringList{"reflected", "ambient", "color", "reflectedRaw", "rgbRaw"}.value(mode);
            data["reflectedRaw"] = raw;
            data["rgbRaw"] = rgbRaw;
            const auto hsv = ev3studio::ColorHSV(rgb.redF(), rgb.greenF(), rgb.blueF());
            data["hsv"] = QJsonArray{hsv[0], hsv[1], hsv[2]};
            if (mode == 1)
                data["value"] = data["ambient"];
            else if (mode == 2)
                data["value"] = data["color"];
            else if (mode == 3)
                data["value"] = raw[0];
            else if (mode == 4)
                data["value"] = (rgbRaw[0].toDouble() + rgbRaw[1].toDouble() + rgbRaw[2].toDouble()) / 3;
        } else if (!vexRange && (type == "ultrasonic" || type == "sonar"))
            data["value"] = range(r, s, 2550) / 10;
        else if (type == "ir")
            data["value"] = clamp(range(r, s, 700) / 7, 0, 100);
        else if (type == "gyro") {
            data["value"] = r.heading - r.gyroOffset;
            data["rate"] = r.angularVelocity;
        } else if (type == "touch" || type == "nxt_touch")
            data["value"] = touchPressed(r, s) ? 1 : 0;
        else
            data["value"] = s["value"].toDouble();
        const int port = s["port"].toInt();
        if (type != "color")
            data["mode"] = r.sensorModes.value(port, SensorCatalog::normaliseMode(type, s["mode"], r.config));
        if (type == "touch") {
            data["bumps"] = r.touchBumps[port - 1];
            if (data["mode"].toString() == "bump")
                data["value"] = r.touchBumps[port - 1];
        }
        if (type == "gyro")
            data["value"] =
                data["mode"].toString() == "rate" ? r.angularVelocity : r.heading - r.gyroOffsets[port - 1];
        if (type == "energy" || type == "i2c" || type == "nxt_i2c")
            data["configuredValues"] = s["settings"].toObject()["simulationValues"];
        const auto settings = s["settings"].toObject();
        const QString mode = data["mode"].toString();
        if (type == "energy") {
            const auto v = settings["simulationValues"].toArray();
            int index = QStringList{"voltageIn", "currentIn", "voltageOut", "currentOut",
                                    "joule",     "wattsIn",   "wattsOut"}
                            .indexOf(mode);
            data["value"] = mode == "all"                    ? QJsonValue(v)
                            : index >= 0 && index < v.size() ? v[index]
                                                             : QJsonValue();
        }
        if (type == "i2c" || type == "nxt_i2c") {
            QString problem;
            data["value"] = decodeSimulatedI2C(settings, &problem);
            if (!problem.isEmpty())
                data["error"] = problem;
        }
        if (type == "nxt_sound")
            data["value"] = clamp(settings["simulationValue"].toDouble(), 0, 100);
        if(type=="nxt_servo") {QJsonArray positions;for(int i=0;i<8;++i){const auto registers=r.nxtI2CRegisters.value(port);positions.append(registers.contains(0x42+2*i)?registers.value(0x42+2*i)+(registers.value(0x43+2*i)<<8):(settings["simulationValues"].toArray().size()>i?settings["simulationValues"].toArray()[i].toInt(1500):1500));}data["value"]=positions;}
        if (!vexRange && (type == "nxt_ultrasonic" || type == "ultrasonic" || type == "sonar")) {
            if (mode == "listen")
                data["value"] = settings["simulationListen"].toBool();
            else
                data["value"] = range(r, s, clamp(settings["maxDistance"].toDouble(255), 1, 255) * 10) /
                                (mode.contains("Inches") ? 25.4 : 10);
        }
        if (type == "gyro" && mode == "angleAndRate")
            data["value"] = QJsonArray{r.heading - r.gyroOffsets[port - 1], r.angularVelocity};
        if (type == "nxt_color") {
            const auto c = objectColor(r, s);
            QJsonArray raw{c.red() * 4095. / 255, c.green() * 4095. / 255, c.blue() * 4095. / 255, 0};
            int index = QStringList{"red", "green", "blue", "ambient"}.indexOf(mode);
            data["value"] = mode == "rgb" ? QJsonValue(raw) : index >= 0 ? raw[index] : QJsonValue(0);
        }
        if (type == "nxt_light" || type == "light") {
            const double black = settings["blackLevel"].toDouble(0),
                         white = settings["whiteLevel"].toDouble(100);
            double value = reflected(r, s, mode == "ambient");
            if (white > black)
                value = (value - black) * 100 / (white - black);
            data["value"] = clamp(value, 0, 100);
        }
        if (type == "ir") {
            if (mode == "remote")
                data["value"] = settings["simulationRemote"].toInt();
            else if (mode == "seeker")
                data["value"] = QJsonArray{settings["simulationHeading"].toInt(),
                                           settings["simulationDistance"].toInt(128)};
            else if (mode == "remoteAdvanced") {
                auto raw = settings["simulationRemoteAdvanced"].toArray();
                if (raw.isEmpty())
                    raw = QJsonArray{384};
                data["value"] = raw;
            }
        }
        if (type == "compass") {
            const double heading = settings.contains("simulationHeading")
                                       ? settings["simulationHeading"].toDouble()
                                       : r.heading + SensorGeometry::mountAngle(s);
            data["value"] = std::fmod(std::fmod(heading, 360) + 360, 360);
            data["simulationOnly"] = true;
        }
        if (type == "irseeker") {
            const int direction = int(clamp(settings["simulationDirection"].toInt(), 0, 9));
            auto strengths = settings["simulationStrengths"].toArray();
            while (strengths.size() < 5)
                strengths.append(0);
            QJsonArray channels{direction};
            for (int i = 0; i < 5; ++i)
                channels.append(clamp(strengths[i].toDouble(), 0, 255));
            data["value"] = channels;
            data["direction"] = direction;
            data["simulationOnly"] = true;
        }
        const auto optical = opticalState(r, s);
        if (!optical.isEmpty())
            data["optical"] = optical;
        if (vexRange) {
            data["value"] = optical.value("distance");
            data["mode"] = "distanceMm";
            data["unit"] = "мм";
        }
        if (!s["name"].toString().isEmpty())
            data["name"] = s["name"];
        values[QString::number(port)] = data;
    }
    if (ZMRobotData::isZM(r.config)) {
        auto devices = r.zmDevices;
        QJsonArray activeChannels;
        const auto channels = devices["soundChannels"].toObject();
        for (auto it = channels.begin(); it != channels.end(); ++it)
            if ((it.value().isNull() || m_time < it.value().toDouble()) &&
                (it.key() != "mp3" || devices["volume"].toInt(20) > 0))
                activeChannels.append(it.key());
        devices["sound"] = QJsonObject{{"active", !activeChannels.isEmpty()}, {"channels", activeChannels}};
        devices["angularRate"] = r.angularVelocity;
        o["devices"] = devices;
        o["cells"] = r.zmCells;
        o["lamps"] = r.zmDevices["lamps"];
        o["light_leds"] = r.zmDevices["lightLeds"];
        o["bluetooth"] = QJsonObject{{"connected", r.peer >= 0},
                                     {"peer", r.peer},
                                     {"sent", r.zmBluetoothSent},
                                     {"received", r.zmBluetoothReceived}};
    }
    o["sensorValues"] = values;
    o["watch"] = r.watch;
    o["variables"] = r.watch;
    o["screen"] = r.screen;
    o["buttons"] = r.buttons;
    if(r.config["controller"].toString()=="NXT")o["powerOn"]=r.nxtPowerOn;
    o["led"] = r.led;
    o["blocked"] = r.blocked;
    o["peer"] = r.peer;
    o["time"] = m_time * 1000;
    if (!m_fieldDirtImage.isNull() || r.wheelDirt[0] > 0. || r.wheelDirt[1] > 0.)
        o["wheelDirt"] = QJsonArray{r.wheelDirt[0], r.wheelDirt[1]};
    o["mechanismAngle"] = r.mechanismAngle;
    if (UnoRobotGeometry::matches(r.config)) {
        o["unoLiftAngle"] = r.liftAngle;
        o["unoSensors"] = arduinoSensors(r.config["id"].toInt());
    }
    const auto mechanism = r.config["mechanism"].toObject();
    if (!mechanism.isEmpty()) {
        int held = -1;
        for (const auto &prop : m_props)
            if (prop.heldBy == r.config["id"].toInt()) {
                held = prop.itemIndex;
                break;
            }
        o["mechanismState"] = QJsonObject{{"angle", r.mechanismAngle},
                                          {"held", held},
                                          {"blocked", r.mechanismBlocked},
                                          {"type", mechanism["type"]}};
        if (mechanism["type"].toString() == "gripper") {
            auto info = o["mechanismState"].toObject();
            info["actualOpening"] = RobotGeometry::gripperHalfAngle(mechanism, r.mechanismAngle) * 2;
            info["minimumOpening"] = RobotGeometry::gripperMinimumOpening(mechanism);
            info["jointLimit"] = RobotGeometry::mechanismLimit(mechanism);
            o["mechanismState"] = info;
        }
    }
    if (RobotGeometry::isCar(r.config)) {
        const auto angles = RobotGeometry::carWheelAngles(r.config, r.steeringAngle);
        o["car"] = QJsonObject{{"steering", r.steeringAngle},
                               {"speed", r.carSpeed},
                               {"yaw", degrees(r.carYaw)},
                               {"steeringBlocked", r.steeringBlocked},
                               {"differential", RobotGeometry::drive(r.config)["differential"].toBool(true)},
                               {"wheelAngles", QJsonArray{angles[0], angles[1]}},
                               {"wheelSpeeds", QJsonArray{r.carWheelSpeeds[0], r.carWheelSpeeds[1]}},
                               {"slip", QJsonArray{r.carSlip[0], r.carSlip[1]}}};
    }
    o["tone"] = QJsonObject{
        {"active", m_time < r.toneUntil}, {"frequency", r.toneFrequency}, {"volume", r.toneVolume},
        {"until", r.toneUntil * 1000},    {"path", r.soundPath},          {"serial", r.soundSerial}};
    return o;
}

QJsonObject World::snapshot(int id) const {
    const auto r = findRobot(id);
    return r ? robotState(*r) : QJsonObject{};
}

QJsonObject World::state() const {
    QJsonObject result = m_scene;
    QJsonArray robots;
    for (const auto &r : m_robots)
        robots.append(robotState(r));
    result["robots"] = robots;
    QJsonArray items = m_scene["items"].toArray();
    for (const auto &p : m_props) {
        auto o = items[p.itemIndex].toObject();
        o["x"] = p.position.x();
        o["y"] = p.position.y();
        if (p.smoothCylinder) {
            o["radius"] = p.radius;
            o["appearance"] = "smooth-cylinder";
        }
        o["heldBy"] = p.heldBy;
        o["vx"] = p.velocity.x();
        o["vy"] = p.velocity.y();
        o["inactive"] = p.inactive;
        items[p.itemIndex] = o;
    }
    result["items"] = items;
    result["time"] = m_time * 1000;
    result["taskResult"] = m_task;
    return result;
}

void World::reset() {
    rebuild(true);
    emit advanced();
}

bool World::relayRestartRequired() const {
    return m_task.value("restartRequired").toBool();
}

bool World::relayAttemptFinished() const {
    return m_task.value("relayVersion") == "5.3" && m_task.value("finished").toBool();
}

bool World::finishRelayAttemptEarly() {
    if (m_task.value("relayVersion") != "5.3" || m_task.value("status") != "running")
        return false;
    m_courseTaskMemory["relayOperatorStop"] = true;
    updateTask();
    emit advanced();
    return true;
}

void World::restartRelayAttempt() {
    if (!relayRestartRequired())
        return;
    const double elapsed = m_relayElapsedOffset + m_time;
    auto memory = m_courseTaskMemory;
    memory.remove("relayRestartRequired");
    memory.remove("reason");
    memory.remove("previous");
    rebuild();
    m_relayElapsedOffset = elapsed;
    m_courseTaskMemory = memory;
    updateTask();
    emit advanced();
}

void World::stopAll() {
    for (auto &r : m_robots) {
        r.toneUntil = 0;
        r.sync.active = false;
        r.gripGoal = r.liftGoal = -1;
        r.zmDevices.remove("lineFollow");
        r.zmDevices["soundChannels"] = QJsonObject{};
        r.carSpeed = r.carYaw = 0;
        r.linearVelocity = {};
        r.carWheelSpeeds = {};
        r.carSlip = {};
        emit soundStopped(r.config["id"].toInt());
        for (auto &m : r.motors) {
            m.power = 0;
            m.speed = 0;
            m.actual = 0;
            m.hasTarget = false;
            m.stopAt = -1;
            m.brake = true;
        }
    }
    emit advanced();
}

void World::setRealistic(bool enabled) {
    m_scene["realistic"] = enabled;
    emit sceneChanged();
}

void World::setFieldLocked(bool locked) {
    m_scene["fieldLocked"] = locked;
    emit sceneChanged();
}

void World::setWear(double wear) {
    m_scene["wear"] = clamp(wear, 0, 100);
    emit sceneChanged();
}

void World::setFieldDirt(double percent) {
    if (!std::isfinite(percent)) return;
    percent = clamp(percent, 0., 100.);
    if (m_scene.value("fieldDirt").toDouble() == percent) return;
    m_scene["fieldDirt"] = percent;
    paintFloor();
    emit sceneChanged();
    emit advanced();
}

void World::setRobotWear(int id, double percent) {
    if (!std::isfinite(percent))
        return;
    auto robot = findRobot(id);
    if (!robot)
        return;
    percent = clamp(percent, 0, 100);
    robot->config["wear"] = percent;
    auto rows = m_scene["robots"].toArray();
    for (int n = 0; n < rows.size(); ++n) {
        auto cfg = rows[n].toObject();
        if (cfg["id"].toInt() == id) {
            cfg["wear"] = percent;
            rows[n] = cfg;
            break;
        }
    }
    m_scene["robots"] = rows;
    emit sceneChanged();
}

void World::setButton(int id, int bit, bool pressed) {
    if (auto r = findRobot(id)) {
        const int previous = r->buttons;
        if (pressed)
            r->buttons |= bit;
        else
            r->buttons &= ~bit;
        if (r->config["controller"] == "SPIKE")
            for (int index = 0; index < 2; ++index) {
                const int mask = index == 0 ? 16 : 8;
                if ((previous & mask) != (r->buttons & mask))
                    r->spikeButtonPressedAt[index] = (r->buttons & mask) ? m_time : -1;
            }
        for (int n = 0; n < 6; ++n) {
            int mask = 1 << n;
            if ((previous & mask) == (r->buttons & mask))
                continue;
            if (r->buttons & mask)
                ++r->pressCounts[n];
            else
                ++r->releaseCounts[n];
        }
        emit advanced();
    }
}

void World::sampleInputs(Robot &r) {
    for (const auto &entry : r.config["sensors"].toArray()) {
        const auto s = entry.toObject();
        int port = s["port"].toInt() - 1;
        if (port < 0 || port >= sensorCapacity(r.config) || s["type"].toString() != "touch")
            continue;
        const bool raw = touchPressed(r, s);
        if (raw != r.touchRaw[port]) {
            r.touchRaw[port] = raw;
            r.touchChanged[port] = m_time;
        }
        const double debounce = std::max(0, s["settings"].toObject()["debounceMs"].toInt(20)) / 1000.;
        if (raw != r.touchStable[port] && m_time - r.touchChanged[port] + 1e-9 >= debounce) {
            r.touchStable[port] = raw;
            if (raw)
                r.touchArmed[port] = true;
            else if (r.touchArmed[port]) {
                ++r.touchBumps[port];
                r.touchArmed[port] = false;
            }
        }
    }
}

int World::addRobot(const QJsonObject &configuration) {
    if (m_robots.size() >= 8)
        return -1;
    int id = 0;
    for (const auto &r : m_robots)
        id = std::max(id, r.config["id"].toInt() + 1);
    auto robot = defaultRobot(id);
    for (auto it = configuration.constBegin(); it != configuration.constEnd(); ++it) robot[it.key()] = it.value();
    robot["id"] = id;
    robot.remove("startPose");
    if (UnoRobotGeometry::matches(robot)) robot["name"] = UnoRobotGeometry::configuration(id)["name"];
    robot["x"] = m_scene["fieldOriginX"].toDouble() + std::min(300. + (id % 5) * 300., m_scene["width"].toDouble() * .85);
    robot["y"] = m_scene["fieldOriginY"].toDouble() + std::min(300. + (id / 5) * 300., m_scene["height"].toDouble() * .85);
    const auto starts = m_scene["robotStarts"].toArray();
    if (m_robots.size() < starts.size()) {
        const auto pose = starts[m_robots.size()].toObject();
        for (const auto key : {"x", "y", "angle"})
            if (pose[key].isDouble()) robot[key] = pose[key];
        const auto sourceId = pose["sourceId"].toString();
        if (!sourceId.isEmpty() && std::none_of(m_robots.cbegin(), m_robots.cend(), [&](const auto &other) {
                return other.config["sourceId"].toString() == sourceId;
            })) robot["sourceId"] = sourceId;
    }
    auto s = m_scene;
    auto a = s["robots"].toArray();
    a.append(robot);
    s["robots"] = a;
    return editScene(s) ? id : -1;
}

bool World::removeRobot(int id) {
    auto s = m_scene;
    auto a = s["robots"].toArray();
    for (int i = 0; i < a.size(); ++i)
        if (a[i].toObject()["id"].toInt() == id) {
            a.removeAt(i);
            s["robots"] = a;
            return editScene(s);
        }
    return false;
}

bool World::replaceRobot(int id, const QJsonObject &update, QString *error) {
    auto s = m_scene;
    auto a = s["robots"].toArray();
    for (int i = 0; i < a.size(); ++i)
        if (a[i].toObject()["id"].toInt() == id) {
            auto cfg = a[i].toObject();
            for (auto it = update.begin(); it != update.end(); ++it)
                if (it.key() != "startPose") cfg[it.key()] = it.value();
            cfg["id"] = id;
            a[i] = cfg;
            s["robots"] = a;
            return editScene(s, error);
        }
    return fail(error, "Робот не найден.");
}

bool World::setRobotStart(int id, const QPointF &position, double heading) {
    auto *robot = findRobot(id);
    if (!robot || !std::isfinite(position.x()) || !std::isfinite(position.y()) || !std::isfinite(heading) ||
        std::abs(position.x()) > 1000000 || std::abs(position.y()) > 1000000)
        return false;
    const QJsonObject pose{{"x", position.x()}, {"y", position.y()}, {"angle", std::remainder(heading, 360.0)}};
    auto configurations = m_scene.value("robots").toArray();
    for (int i = 0; i < configurations.size(); ++i) {
        auto cfg = configurations[i].toObject();
        if (cfg.value("id").toInt() != id) continue;
        if (cfg.value("startPose").toObject() == pose) return false;
        cfg["startPose"] = pose;
        configurations[i] = cfg;
        robot->config["startPose"] = pose;
        m_scene["robots"] = configurations;
        emit sceneChanged();
        emit advanced();
        return true;
    }
    return false;
}

void World::setInitialCells(int id, const QJsonObject &cells, bool updateLive) {
    auto *robot = findRobot(id);
    if (!robot || !ZMRobotData::isZM(robot->config)) return;
    if (robot->config.value("cells").toObject() == cells) return;
    if (updateLive) robot->zmCells = cells;
    robot->config["cells"] = cells;
    auto configurations = m_scene.value("robots").toArray();
    for (int i = 0; i < configurations.size(); ++i) {
        auto configuration = configurations.at(i).toObject();
        if (configuration.value("id").toInt() != id) continue;
        configuration["cells"] = cells;
        configurations[i] = configuration;
        break;
    }
    m_scene["robots"] = configurations;
}

QJsonObject World::arduinoSensors(int id) const {
    const auto *robot = findRobot(id);
    if (!robot || !UnoRobotGeometry::matches(robot->config)) return {};
    const auto pins = robot->config.value("arduinoPins").toObject();
    QJsonArray line;
    for (int channel = 0; channel < 5; ++channel) {
        double reflectance = 0.;
        if (!UnoRobotGeometry::linePin(pins, channel).isEmpty()) {
            const auto offset = UnoRobotGeometry::lineOffsets[channel];
            const auto field = floorAt(robot->position + rotate({UnoRobotGeometry::lineX, offset}, robot->heading), 2.);
            reflectance = (.2126 * field.red() + .7152 * field.green() + .0722 * field.blue()) * 100. / 255.;
        }
        line.append(reflectance);
    }
    const QJsonObject sonar{{"type", "ultrasonic"}, {"x", UnoRobotGeometry::sonarX}, {"y", 0.}, {"angle", 0.}};
    return {{"line", line}, {"distance", UnoRobotGeometry::hasSonar(pins) ? range(*robot, sonar, 4000.) / 1000. : 0.}};
}

void World::applyArduinoFrame(int id, const QJsonArray &motors, const QJsonArray &servos) {
    auto *robot = findRobot(id);
    if (!robot || !UnoRobotGeometry::matches(robot->config) || motors.size() != 2 || servos.size() != 2) return;
    for (int i = 0; i < 2; ++i) robot->motors[i].power = clamp(motors[i].toDouble(), -100., 100.);
    if (servos[0].isDouble()) robot->gripGoal = clamp(servos[0].toDouble(), 0., 1.) * UnoRobotGeometry::jawLimit;
    if (servos[1].isDouble()) robot->liftGoal = clamp(servos[1].toDouble(), 0., 1.) * UnoRobotGeometry::liftLimit;
}

void World::stepArduinoMechanisms(Robot &r, double dt) {
    if (r.gripGoal >= 0) {
        const auto difference = r.gripGoal - r.mechanismAngle;
        actuateMechanism(r, clamp(difference, -180. * dt, 180. * dt), dt);
    }
    if (r.liftGoal < 0 || std::abs(r.liftGoal - r.liftAngle) < 1e-6) return;
    const auto old = r.liftAngle;
    r.liftAngle += clamp(r.liftGoal - old, -180. * dt, 180. * dt);
    if (bodyBlocked(r, r.position, r.heading)) { r.liftAngle = old; return; }
    for (auto &prop : m_props) if (prop.heldBy == r.config["id"].toInt()) {
        auto local = prop.localHeld;
        local.setX(UnoRobotGeometry::liftPivot + (local.x() - UnoRobotGeometry::liftPivot) *
                   std::cos(radians(r.liftAngle)) / std::cos(radians(old)));
        if (propBlocked(prop, r.position + rotate(local, r.heading))) {
            r.liftAngle = old;
            return;
        }
        prop.localHeld = local;
    }
}

QPointF World::sensorPosition(const Robot &r, const QJsonObject &s) const {
    const auto local = QPointF(s["x"].toDouble(), s["y"].toDouble()) +
                       (ZMRobotData::isZM(r.config)
                            ? QPointF()
                            : rotate(SensorGeometry::sensingOrigin(s), SensorGeometry::mountAngle(s)));
    return r.position + rotate(local, r.heading);
}

QJsonObject World::sensor(const Robot &r, int p, const QString &wanted, QString *error) const {
    if (p < 1 || p > sensorCapacity(r.config)) {
        fail(error, QString("Порт датчика должен быть от 1 до %1.").arg(sensorCapacity(r.config)));
        return {};
    }
    for (const auto &v : r.config["sensors"].toArray())
        if (v.toObject()["port"].toInt() == p) {
            const auto s = v.toObject();
            const auto type = s["type"].toString();
            bool valid = wanted.isEmpty() || type == wanted;
            if (wanted == "ultrasonic")
                valid = type == "sonar" || type == "ultrasonic";
            if (wanted == "color")
                valid = type == "color" || type == "light" || type == "nxt_light";
            if (wanted == "touch")
                valid = type == "touch" || type == "nxt_touch";
            if (valid)
                return s;
            fail(error, QString("На S%1 настроен датчик %2, команда требует %3.").arg(p).arg(type, wanted));
            return {};
        }
    fail(error, QString("К порту S%1 не подключён датчик. Настрой подключение порта.").arg(p));
    return {};
}

QColor World::floorAt(const QPointF &pos, double radius) const {
    const QPointF fieldOrigin(m_scene.value("fieldOriginX").toDouble(),
                             m_scene.value("fieldOriginY").toDouble());
    // Raster pixels represent the colour at their centres. Interpolate between them
    // so reflected light responds to motion smaller than a pixel on large fields.
    const QPointF centre = (pos - fieldOrigin) * m_floorScale - QPointF(.5, .5);
    const auto pixel = [this](int x, int y) {
        return m_floor.valid(x, y) ? m_floor.pixel(x, y) : qRgb(255, 255, 255);
    };
    double red = 0, green = 0, blue = 0;
    int n = 0;
    const double spacing = 4;
    const double rasterSpacing = spacing * m_floorScale;
    const int extent = int(std::ceil(radius / spacing));
    for (int ix = -extent; ix <= extent; ++ix)
        for (int iy = -extent; iy <= extent; ++iy) {
            if ((ix * ix + iy * iy) * spacing * spacing > radius * radius)
                continue;
            const double sampleX = centre.x() + ix * rasterSpacing;
            const double sampleY = centre.y() + iy * rasterSpacing;
            const int x = int(std::floor(sampleX)), y = int(std::floor(sampleY));
            const double fx = sampleX - x, fy = sampleY - y;
            const QRgb topLeft = pixel(x, y), topRight = pixel(x + 1, y);
            const QRgb bottomLeft = pixel(x, y + 1), bottomRight = pixel(x + 1, y + 1);
            const auto interpolate = [fx, fy](int a, int b, int c, int d) {
                return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
            };
            red += interpolate(qRed(topLeft), qRed(topRight), qRed(bottomLeft), qRed(bottomRight));
            green += interpolate(qGreen(topLeft), qGreen(topRight), qGreen(bottomLeft), qGreen(bottomRight));
            blue += interpolate(qBlue(topLeft), qBlue(topRight), qBlue(bottomLeft), qBlue(bottomRight));
            ++n;
        }
    return QColor(qRound(red / n), qRound(green / n), qRound(blue / n));
}

QColor World::zmOpticalSample(const QPointF &position, bool &fullyReflective) const {
    if (!m_opticalCoatings.isNull()) {
        const int x = int(std::floor((position.x() - m_scene.value("fieldOriginX").toDouble()) * m_floorScale));
        const int y = int(std::floor((position.y() - m_scene.value("fieldOriginY").toDouble()) * m_floorScale));
        if (m_opticalCoatings.rect().contains(x, y)) {
            const auto pixel = m_opticalCoatings.pixel(x, y);
            if (qAlpha(pixel)) {
                fullyReflective = fullyReflective && qRed(pixel) == 255;
                return QColor::fromRgb(pixel);
            }
        }
    }
    fullyReflective = false;
    return floorAt(position, 0);
}

QColor World::objectColor(const Robot &r, const QJsonObject &s) const {
    double gain = SensorGeometry::sensitivity(s);
    QColor result;
    if (SensorGeometry::direction(s) == "forward") {
        const auto hit = castRay(r, s, r.heading + SensorGeometry::mountAngle(s), 80);
        if (!hit.hit || hit.distance > 60 || hit.incidence < .15)
            return {};
        gain *= std::max(.08, 1 - std::pow(hit.distance / 80, 2)) * std::max(.2, hit.incidence);
        result = hit.color;
    } else {
        result = floorAt(sensorPosition(r, s), SensorGeometry::footprintRadius(s));
    }
    return QColor(int(std::round(result.red() * gain)), int(std::round(result.green() * gain)),
                  int(std::round(result.blue() * gain)));
}

double World::reflected(const Robot &r, const QJsonObject &s, bool ambient) const {
    const QColor c = objectColor(r, s);
    double n = c.red() * 100.0 / 255;
    if (ambient)
        n = (.2126 * c.red() + .7152 * c.green() + .0722 * c.blue()) * 65 / 255 + s["ambient"].toDouble(15);
    if (m_scene["realistic"].toBool())
        n += (.3 + 4 * robotWearLevel(r.config, m_scene)) *
             std::sin(m_time * 19 + s["port"].toInt() * 2 + r.config["id"].toInt());
    return clamp(n, 0, 100);
}

int World::colorMode(const Robot &r, const QJsonObject &s) const {
    const int port = s["port"].toInt();
    if (port >= 1 && port <= sensorCapacity(r.config) && r.colorModes[port - 1] >= 0)
        return r.colorModes[port - 1];
    const int mode = QStringList{"reflected", "ambient", "color", "reflectedRaw", "rgbRaw"}.indexOf(
        s["mode"].toString("reflected"));
    return std::max(0, mode);
}

QJsonArray World::colorRaw(const Robot &r, const QJsonObject &s, bool rgb) const {
    const auto color = objectColor(r, s);
    // An optical approximation, with a distinct ADC background reference.
    // These modeled counts are not claimed to reproduce a particular physical sensor's calibration.
    const int background = int(clamp(600 + (reflected(r, s, true) - 15) * 2, 0, 1023));
    if (rgb)
        return {color.red() * 4, color.green() * 4, color.blue() * 4, background};
    return {int(std::round(color.redF() * 400)), background};
}

bool World::touchPressed(const Robot &r, const QJsonObject &s) const {
    QPainterPath probe;
    probe.addEllipse(sensorPosition(r, s), 8, 8);
    for (const auto &ob : m_obstacles)
        if (probe.intersects(ob))
            return true;
    for (const auto &other : m_robots)
        if (other.config.value("id").toInt() != r.config.value("id").toInt() &&
            probe.intersects(robotBody(other, other.position, other.heading)))
            return true;
    for (const auto &p : m_props) {
        if (p.inactive)
            continue;
        QPainterPath circle;
        circle.addEllipse(p.position, p.radius, p.radius);
        if (probe.intersects(circle))
            return true;
    }
    const QRectF arena(m_scene.value("fieldOriginX").toDouble(), m_scene.value("fieldOriginY").toDouble(),
                       m_scene["width"].toDouble(), m_scene["height"].toDouble());
    return !arena.contains(probe.boundingRect());
}

int World::colorId(const QColor &c) const {
    if (!c.isValid())
        return 0;
    if (c.lightnessF() < .18)
        return 1;
    if (c.saturationF() < .20)
        return c.lightnessF() > .67 ? 6 : 0;
    const double h = c.hueF() * 360;
    if (h < 25 || h >= 345)
        return c.lightnessF() < .30 ? 7 : 5;
    if (h < 75)
        return 4;
    if (h < 165)
        return 3;
    if (h < 285)
        return 2;
    return 0;
}

QVector<QPolygonF> World::robotPolygons(const Robot &r, const QPointF &position, double heading) const {
    auto polygons = RobotGeometry::bodyParts(r.config, r.steeringAngle, r.mechanismAngle, r.liftAngle);
    // The original ZM model treats mounted modules as sensing points, not
    // chassis solids. Keep that behavior while LEGO modules retain their bodies.
    if (!ZMRobotData::isZM(r.config))
        for (const auto &sensor : r.config["sensors"].toArray())
            for (const auto &poly : SensorGeometry::mountedBody(sensor.toObject()).toSubpathPolygons())
                polygons << poly;
    for (auto &poly : polygons)
        poly = RobotGeometry::placed(poly, position.x(), position.y(), heading);
    return polygons;
}

QVector<QPolygonF> World::mechanismPolygons(const Robot &r) const {
    auto polygons = RobotGeometry::mechanismParts(r.config, r.mechanismAngle, r.liftAngle);
    for (auto &poly : polygons)
        poly = RobotGeometry::placed(poly, r.position.x(), r.position.y(), r.heading);
    return polygons;
}

QPainterPath World::robotBody(const Robot &r, const QPointF &position, double heading) const {
    return RobotGeometry::path(robotPolygons(r, position, heading));
}

bool World::bodyBlocked(const Robot &r, const QPointF &p, double angle) const {
    const auto body = robotBody(r, p, angle);
    const auto bounds = body.boundingRect();
    const QRectF arena(m_scene.value("fieldOriginX").toDouble(), m_scene.value("fieldOriginY").toDouble(),
                       m_scene["width"].toDouble(), m_scene["height"].toDouble());
    if (!arena.contains(bounds))
        return true;
    for (const auto &obstacle : m_obstacles)
        if (body.intersects(obstacle))
            return true;
    for (const auto &other : m_robots)
        if (other.config.value("id").toInt() != r.config.value("id").toInt() &&
            body.intersects(robotBody(other, other.position, other.heading)))
            return true;
    return false;
}

bool World::propBlocked(const Prop &p, const QPointF &target) const {
    const QRectF arena(m_scene.value("fieldOriginX").toDouble(), m_scene.value("fieldOriginY").toDouble(),
                       m_scene["width"].toDouble(), m_scene["height"].toDouble());
    if (!arena.contains(QRectF(target.x() - p.radius, target.y() - p.radius, p.radius * 2, p.radius * 2)))
        return true;
    QPainterPath circle;
    circle.addEllipse(target, p.radius, p.radius);
    for (const auto &ob : m_obstacles)
        if (circle.intersects(ob))
            return true;
    return false;
}

bool World::propSweepBlocked(const Prop &p, const QPointF &from, const QPointF &target) const {
    if (length(target - from) < 1e-9)
        return propBlocked(p, target);
    const QRectF arena(m_scene.value("fieldOriginX").toDouble(), m_scene.value("fieldOriginY").toDouble(),
                       m_scene["width"].toDouble(), m_scene["height"].toDouble());
    QPainterPath centre;
    centre.moveTo(from);
    centre.lineTo(target);
    QPainterPathStroker stroke;
    stroke.setWidth(p.radius * 2);
    stroke.setCapStyle(Qt::RoundCap);
    const auto swept = stroke.createStroke(centre);
    if (!arena.contains(swept.boundingRect()))
        return true;
    for (const auto &obstacle : m_obstacles)
        if (swept.intersects(obstacle))
            return true;
    for (const auto &robot : m_robots)
        if (swept.intersects(robotBody(robot, robot.position, robot.heading)))
            return true;
    for (const auto &other : m_props) {
        if (&other == &p || other.inactive || (other.heldBy < 0 && other.motionSpeed == 0))
            continue;
        QPainterPath held;
        held.addEllipse(other.position, other.radius, other.radius);
        if (swept.intersects(held))
            return true;
    }
    return false;
}

bool World::gripContacts(const Robot &r, const Prop &prop, double margin) const {
    const auto m = r.config["mechanism"].toObject();
    if (m["type"].toString() != "gripper" || prop.inactive || prop.motionSpeed > 0 ||
        (prop.heldBy >= 0 && prop.heldBy != r.config["id"].toInt()))
        return false;
    const auto parts = mechanismPolygons(r);
    if (parts.size() < 4)
        return false;
    const QPointF local =
        rotate(rotate(prop.position - r.position, -r.heading) -
                   QPointF(m["x"].toDouble(r.config["bodyLength"].toDouble(124) / 2), m["y"].toDouble()),
               -m["angle"].toDouble());
    if (UnoRobotGeometry::matches(r.config)) {
        if (local.x() < -5 || local.x() > 106 || std::abs(local.y()) > 72) return false;
    } else if (ZMRobotData::isZM(r.config)) {
        if (local.x() <= 10 || local.x() >= 100 || std::abs(local.y()) >= 60)
            return false;
    } else if (local.x() < 8 || local.x() > m["length"].toDouble(64) + 20 ||
               std::abs(local.y()) > m["width"].toDouble(88) / 2 + prop.radius)
        return false;
    return circleContact(prop.position, prop.radius + margin, parts[parts.size() - 2]).touching &&
           circleContact(prop.position, prop.radius + margin, parts.last()).touching;
}

bool World::pushPropFromPolygons(Prop &prop, const QVector<QPolygonF> &parts, const QPointF &velocity,
                                 double angularVelocity, const QPointF &pivot, double dt, bool strike) {
    for (int pass = 0; pass < 12; ++pass) {
        CircleContact deepest;
        for (const auto &poly : parts) {
            const auto contact = circleContact(prop.position, prop.radius, poly);
            if (contact.touching && contact.depth > deepest.depth)
                deepest = contact;
        }
        if (!deepest.touching || deepest.depth < .00001)
            return true;
        if (prop.motionSpeed > 0)
            return false;
        const QPointF target = prop.position + deepest.normal * (deepest.depth + .0001);
        if (propBlocked(prop, target))
            return false;
        prop.position = target;
        const QPointF arm = deepest.point - pivot;
        const QPointF surfaceVelocity = velocity + QPointF(-arm.y(), arm.x()) * angularVelocity;
        const double approach = dot(surfaceVelocity - prop.velocity, deepest.normal);
        if (approach > 0) {
            const double restitution = strike ? (prop.type == "ball" ? .55 : .12) : 0;
            prop.velocity += deepest.normal * (approach * (1 + restitution));
        }
        // Positional correction is not a second kick; it only prevents penetration.
        if (!strike && length(prop.velocity) < 1e-5 && length(velocity) > 0)
            prop.velocity = velocity * (prop.type == "ball" ? .85 : .35);
        Q_UNUSED(dt)
    }
    for (const auto &poly : parts)
        if (circleContact(prop.position, prop.radius - .0001, poly).touching)
            return false;
    return true;
}

double World::actuateMechanism(Robot &r, double shaftDelta, double dt) {
    const auto m = r.config["mechanism"].toObject();
    const auto kind = m["type"].toString();
    if ((kind != "gripper" && kind != "kicker") || std::abs(shaftDelta) < 1e-12)
        return 0;
    const double ratio = m["ratio"].toDouble(!ZMRobotData::isZM(r.config) && kind == "gripper" ? 1.5 : 1);
    const double sign = m["reversed"].toBool() ? -1 : 1;
    const double requestedChange = shaftDelta / ratio * sign;
    const int id = r.config["id"].toInt();
    r.mechanismBlocked = false;
    for (auto &p : m_props)
        if (p.heldBy == id) {
            if (requestedChange < 0) {
                p.heldBy = -1;
                const QPointF arm = p.position - r.position;
                p.velocity = r.linearVelocity + QPointF(-arm.y(), arm.x()) * radians(r.angularVelocity);
            } else
                return 0;
        }
    const double original = r.mechanismAngle;
    const QPointF localPivot(m["x"].toDouble(r.config["bodyLength"].toDouble(124) / 2), m["y"].toDouble());
    double extent = 1;
    for (const auto &poly : RobotGeometry::mechanismParts(r.config, r.mechanismAngle, r.liftAngle))
        for (const auto &p : poly)
            extent = std::max(extent, length(p - localPivot));
    const double maxAngle = std::min(2., degrees(2 / extent));
    const int steps = std::max(1, int(std::ceil(std::abs(requestedChange) / maxAngle)));
    const double increment = requestedChange / steps;
    for (int n = 0; n < steps; ++n) {
        const double old = r.mechanismAngle;
        const double goal =
            kind == "gripper" ? clamp(old + increment, 0, RobotGeometry::mechanismLimit(m)) : old + increment;
        const double change = goal - old;
        if (std::abs(change) < 1e-12) {
            r.mechanismBlocked = true;
            break;
        }
        const auto before = m_props;
        const QPointF pivot =
            r.position +
            rotate({m["x"].toDouble(r.config["bodyLength"].toDouble(124) / 2), m["y"].toDouble()}, r.heading);
        auto attempt = [&](double fraction) {
            m_props = before;
            r.mechanismAngle = old + change * fraction;
            if (bodyBlocked(r, r.position, r.heading))
                return false;
            if (kind == "gripper" && change > 0)
                for (const auto &p : m_props)
                    if (gripContacts(r, p))
                        return false;
            const auto parts = mechanismPolygons(r);
            const double omega = radians(r.mechanismAngle - old) / (dt / steps);
            for (auto &p : m_props) {
                if (p.inactive)
                    continue;
                if (p.heldBy >= 0) {
                    if (p.heldBy != id)
                        for (const auto &part : parts)
                            if (circleContact(p.position, p.radius - .0001, part).touching)
                                return false;
                    continue;
                }
                if (!pushPropFromPolygons(p, parts, r.linearVelocity, omega, pivot, dt / steps,
                                          kind == "kicker"))
                    return false;
            }
            return true;
        };
        double accepted = 1;
        if (!attempt(1)) {
            double lo = 0, hi = 1;
            auto acceptedProps = before;
            for (int k = 0; k < 22; ++k) {
                const double mid = (lo + hi) / 2;
                if (attempt(mid)) {
                    lo = mid;
                    acceptedProps = m_props;
                } else
                    hi = mid;
            }
            accepted = lo;
            m_props = acceptedProps;
            r.mechanismAngle = old + change * accepted;
            r.mechanismBlocked = true;
        }
        if (kind == "gripper" && change > 0) {
            for (auto &p : m_props)
                if (gripContacts(r, p, .01)) {
                    p.heldBy = id;
                    p.localHeld = rotate(p.position - r.position, -r.heading);
                    p.velocity = {};
                    break;
                }
        }
        if (accepted < 1 - 1e-8 || std::abs(change - increment) > 1e-8)
            break;
    }
    return (r.mechanismAngle - original) * ratio / sign;
}

double World::steerCar(Robot &r, double shaftDelta) {
    const auto d = RobotGeometry::drive(r.config);
    const QString steeringPort = d["steeringPort"].toString("A").toUpper();
    const bool reversed = !r.config["motorReverse"].toObject().contains(steeringPort) &&
                          d["reverseSteering"].toBool(r.config["reverseRight"].toBool());
    const double ratio = d["steeringRatio"].toDouble(1), sign = reversed ? -1 : 1;
    const double original = r.steeringAngle, limit = d["steeringLimit"].toDouble(35);
    const double goal = clamp(original + shaftDelta / ratio * sign, -limit, limit);
    if (std::abs(shaftDelta) < 1e-12)
        return 0;
    if (std::abs(goal - original) < 1e-12) {
        r.steeringBlocked = true;
        return 0;
    }
    const double wheelRadius =
        std::hypot(r.config["wheelDiameter"].toDouble(d["wheelDiameter"].toDouble(56)) / 2,
                   d["wheelWidth"].toDouble(28) / 2);
    const double maxAngle = std::min(2., degrees(1 / std::max(1., wheelRadius)));
    const int steps = std::max(1, int(std::ceil(std::abs(goal - original) / maxAngle)));
    r.steeringBlocked = false;
    auto collision = [&] {
        if (bodyBlocked(r, r.position, r.heading))
            return true;
        const auto parts = robotPolygons(r, r.position, r.heading);
        for (const auto &p : m_props) {
            if (p.inactive || p.heldBy == r.config["id"].toInt())
                continue;
            for (const auto &poly : parts)
                if (circleContact(p.position, p.radius - .0001, poly).touching)
                    return true;
        }
        return false;
    };
    for (int n = 1; n <= steps; ++n) {
        const double previous = r.steeringAngle, target = original + (goal - original) * n / steps;
        r.steeringAngle = target;
        if (collision()) {
            double lo = 0, hi = 1;
            for (int k = 0; k < 22; ++k) {
                const double mid = (lo + hi) / 2;
                r.steeringAngle = previous + (target - previous) * mid;
                if (collision())
                    hi = mid;
                else
                    lo = mid;
            }
            r.steeringAngle = previous + (target - previous) * lo;
            r.steeringBlocked = true;
            break;
        }
    }
    if (std::abs(goal - original - shaftDelta / ratio * sign) > 1e-8)
        r.steeringBlocked = true;
    return (r.steeringAngle - original) * ratio / sign;
}

void World::moveCar(Robot &r, double distance, double turn) {
    if (std::abs(distance) < 1e-12 && std::abs(turn) < 1e-12)
        return;
    const QPointF original = r.position;
    const double heading = r.heading, rear = RobotGeometry::rearAxleX(r.config);
    const QPointF axle = original + rotate({rear, 0}, heading);
    const int steps = std::max({1, int(std::ceil(std::abs(distance) / 2)), int(std::ceil(std::abs(turn)))});
    r.blocked = false;
    auto pose = [&](double fraction) {
        const double h = heading + turn * fraction;
        const double arc = radians(turn) * fraction;
        QPointF local;
        if (std::abs(turn) < 1e-8)
            local = {distance * fraction, 0};
        else {
            const double radius = distance / radians(turn);
            local = {radius * std::sin(arc), radius * (1 - std::cos(arc))};
        }
        return qMakePair(axle + rotate(local, heading) - rotate({rear, 0}, h), h);
    };
    double accepted = 0;
    for (int n = 1; n <= steps; ++n) {
        const double next = double(n) / steps;
        const auto p = pose(next);
        if (bodyBlocked(r, p.first, p.second)) {
            double lo = accepted, hi = next;
            for (int k = 0; k < 22; ++k) {
                const double mid = (lo + hi) / 2;
                const auto q = pose(mid);
                if (bodyBlocked(r, q.first, q.second))
                    hi = mid;
                else
                    lo = mid;
            }
            accepted = lo;
            r.blocked = true;
            break;
        }
        accepted = next;
    }
    const auto p = pose(accepted);
    r.position = p.first;
    r.heading = p.second;
}

void World::moveZmDifferential(Robot &r, double distance, double turn) {
    const auto original = r.position;
    const double heading = r.heading;
    moveCar(r, distance, turn);
    if (!r.blocked || std::abs(distance) < 1e-9)
        return;
    // The original ZM engine lets a driven cart square against a wall by
    // pivoting around its held contact corner. Motor encoders still turn.
    const auto forward = rotate({1, 0}, r.heading);
    const auto parts = robotPolygons(r, r.position, r.heading);
    double fraction = 0;
    if (std::abs(turn) > 1e-9)
        fraction = clamp((r.heading - heading) / turn, 0, 1);
    else
        fraction = clamp(length(r.position - original) / std::abs(distance), 0, 1);
    const double remaining = 1 - fraction;
    if (remaining < 1e-9)
        return;
    double bestPush = 0, bestAngle = 0;
    QPointF bestContact;
    bool found = false;
    for (const auto &obstacle : m_obstacles)
        for (const auto &wall : obstacle.toSubpathPolygons()) {
            for (int n = 0; n < wall.size(); ++n) {
                const auto a = wall[n], edge = wall[(n + 1) % wall.size()] - a;
                const double edgeLength = length(edge);
                if (edgeLength < 1e-8)
                    continue;
                const auto tangent = edge / edgeLength;
                auto normal = QPointF(-tangent.y(), tangent.x());
                if (dot(r.position - (a + edge / 2), normal) < 0)
                    normal = -normal;
                const double push = -distance * dot(forward, normal);
                if (push <= bestPush + 1e-9)
                    continue;
                QVector<QPointF> contacts;
                QVector<double> levers;
                for (const auto &poly : parts)
                    for (const auto &point : poly) {
                        const double along = dot(point - a, tangent), gap = dot(point - a, normal);
                        if (std::abs(gap) > 1e-4 || along < -.0001 || along > edgeLength + .0001)
                            continue;
                        const auto arm = point - r.position;
                        contacts << point;
                        levers << forward.x() * arm.y() - forward.y() * arm.x();
                    }
                if (contacts.isEmpty())
                    continue;
                const auto extremes = std::minmax_element(levers.begin(), levers.end());
                if (*extremes.first <= 1e-5 && *extremes.second >= -1e-5 && std::abs(turn) < 1e-8) {
                    bestPush = push;
                    found = false;
                    continue;
                }
                // Try the closest supporting corner; if commanded steering lifts
                // that corner, the other endpoint will provide the held pivot.
                int index = 0;
                for (int j = 1; j < levers.size(); ++j)
                    if (std::abs(levers[j]) < std::abs(levers[index]))
                        index = j;
                const auto arm = contacts[index] - r.position;
                const double angle = radians(turn) + distance * levers[index] / std::max(100., dot(arm, arm));
                bestPush = push;
                bestAngle = degrees(angle) * remaining;
                bestContact = contacts[index];
                found = true;
            }
        }
    if (!found || std::abs(bestAngle) < 1e-10)
        return;
    const auto start = r.position, arm = bestContact - start;
    const double startHeading = r.heading;
    auto pose = [&](double f) {
        return qMakePair(bestContact - rotate(arm, bestAngle * f), startHeading + bestAngle * f);
    };
    auto goal = pose(1);
    double accepted = 1;
    if (bodyBlocked(r, goal.first, goal.second)) {
        double lo = 0, hi = 1;
        for (int n = 0; n < 24; ++n) {
            const double mid = (lo + hi) / 2;
            const auto p = pose(mid);
            if (bodyBlocked(r, p.first, p.second))
                hi = mid;
            else
                lo = mid;
        }
        accepted = lo;
    }
    const auto final = pose(accepted);
    r.position = final.first;
    r.heading = final.second;
}

World::RayHit World::castRay(const Robot &r, const QJsonObject &s, double heading, double limit,
                             int ignoredRobot) const {
    const QPointF origin = sensorPosition(r, s);
    const QPointF dir = rotate({1, 0}, heading);
    RayHit closest{limit, QColor(), 0, false};
    const auto offer = [&](double distance, const QColor &color, double incidence) {
        if (distance >= 0 && distance < closest.distance)
            closest = {distance, color, clamp(incidence, 0, 1), true};
    };
    const auto pathHit = [&](const QPainterPath &path, const QColor &color) {
        if (path.contains(origin)) {
            offer(0, color, 1);
            return;
        }
        const auto segmentHit = [&](QPointF a, QPointF b) {
            const QPointF e = b - a, w = a - origin;
            const double cross = dir.x() * e.y() - dir.y() * e.x();
            if (std::abs(cross) < 1e-9)
                return;
            const double t = (w.x() * e.y() - w.y() * e.x()) / cross,
                         u = (w.x() * dir.y() - w.y() * dir.x()) / cross;
            if (t >= 0 && u >= 0 && u <= 1)
                offer(t, color, std::abs(cross) / std::max(1e-9, length(e)));
        };
        for (const auto &poly : path.toSubpathPolygons())
            for (int i = 0; i < poly.size(); ++i)
                segmentHit(poly[i], poly[(i + 1) % poly.size()]);
    };
    for (int i = 0; i < m_obstacles.size(); ++i)
        pathHit(m_obstacles[i], m_obstacleColors.value(i, QColor("#b4b4b4")));
    for (const auto &other : m_robots)
        if (other.config.value("id").toInt() != r.config.value("id").toInt() &&
            other.config.value("id").toInt() != ignoredRobot)
            pathHit(robotBody(other, other.position, other.heading), QColor("#64788c"));
    for (const auto &prop : m_props) {
        if (prop.inactive)
            continue;
        const auto rel = prop.position - origin;
        const double projection = dot(rel, dir);
        const double side2 = dot(rel, rel) - projection * projection;
        if (dot(rel, rel) <= prop.radius * prop.radius) {
            offer(0, prop.color, 1);
        } else if (side2 <= prop.radius * prop.radius && projection > 0) {
            const double d = projection - std::sqrt(std::max(0., prop.radius * prop.radius - side2));
            const QPointF normal = origin + dir * d - prop.position;
            offer(d, prop.color, std::abs(dot(normal, dir)) / std::max(1e-9, prop.radius));
        }
    }
    QPainterPath bounds;
    bounds.addRect(m_scene.value("fieldOriginX").toDouble(), m_scene.value("fieldOriginY").toDouble(),
                   m_scene["width"].toDouble(), m_scene["height"].toDouble());
    // Unlike solid bodies, the inside of the arena is empty.
    for (const auto &poly : bounds.toSubpathPolygons())
        for (int i = 0; i < poly.size(); ++i) {
            const QPointF a = poly[i], edge = poly[(i + 1) % poly.size()] - a, delta = a - origin;
            const double cross = dir.x() * edge.y() - dir.y() * edge.x();
            if (std::abs(cross) < 1e-9)
                continue;
            const double t = (delta.x() * edge.y() - delta.y() * edge.x()) / cross;
            const double u = (delta.x() * dir.y() - delta.y() * dir.x()) / cross;
            if (t >= 0 && u >= 0 && u <= 1)
                offer(t, QColor("#b4b4b4"), std::abs(cross) / std::max(1e-9, length(edge)));
        }
    return closest;
}

double World::sensorError(const Robot &r, const QJsonObject &s) const {
    const double phase = r.config["id"].toInt() * 1.371 + s["port"].toInt() * 2.173;
    return .6 * std::sin(phase * 4.317) + .4 * std::sin(m_time * 23 + phase);
}

double World::range(const Robot &r, const QJsonObject &s, double limit) const {
    const double halfAngle = SensorGeometry::rangeHalfAngle(s);
    const bool sonar = halfAngle > 0;
    const bool realistic = m_scene["realistic"].toBool();
    const double wear = robotWearLevel(r.config, m_scene);
    const double threshold = realistic ? .96 + .015 * wear : .94;
    double result = limit;
    bool blind = false;
    const double angle = r.heading + SensorGeometry::mountAngle(s);
    const auto sample = [&](double offset) {
        const auto hit = castRay(r, s, angle + offset, limit);
        if (!hit.hit)
            return;
        if (sonar && hit.distance < (UnoRobotGeometry::matches(r.config) ? 20. : 30.))
            blind = true;
        // The nearest opaque surface blocks this ray even when its echo is rejected.
        if (sonar && (hit.incidence < threshold ||
                      (realistic && hit.distance > limit * hit.incidence * hit.incidence)))
            return;
        result = std::min(result, hit.distance);
    };
    if (sonar)
        for (int step = -2; step <= 2; ++step)
            sample(step * halfAngle / 2);
    else
        sample(0);
    if (blind) {
        const quint64 tick = quint64(std::floor((m_time + 1e-9) / .05));
        quint64 seed = quint64(r.config["id"].toInt() + 1) * 0x9e3779b97f4a7c15ULL ^
                       quint64(s["port"].toInt()) * 0xbf58476d1ce4e5b9ULL ^ tick;
        seed = (seed ^ (seed >> 30)) * 0xbf58476d1ce4e5b9ULL;
        seed = (seed ^ (seed >> 27)) * 0x94d049bb133111ebULL;
        seed ^= seed >> 31;
        return limit * double(seed >> 11) / 9007199254740992.0;
    }
    if (realistic && result < limit) {
        const double absolute = sonar ? 4 + 15 * wear : 3;
        const double relative = sonar ? .005 + .035 * wear : .015;
        result += sensorError(r, s) * (absolute + relative * result);
    }
    return clamp(result, 0, limit);
}

double World::vexRangeLimit(const Robot &r, const QJsonObject &s) const {
    const auto settings = s.value("settings").toObject();
    const auto output = r.vexOutputs.value(s.value("port").toInt());
    const double maximum = settings.value("maxDistanceMm").toDouble(2000);
    return clamp(output.value("maximum").toDouble(maximum), 1, 2000);
}

QJsonObject World::opticalState(const Robot &r, const QJsonObject &s) const {
    const auto type = SensorGeometry::kind(s);
    if (type != "color" && type != "ultrasonic" && type != "laser" && type != "ir")
        return {};
    const auto origin = sensorPosition(r, s);
    const double angle = r.heading + SensorGeometry::mountAngle(s);
    const int port = s["port"].toInt();
    const auto mode =
        r.sensorModes.value(port, SensorCatalog::normaliseMode(s["type"].toString(), s["mode"], r.config));
    QJsonObject result{{"origin", QJsonObject{{"x", origin.x()}, {"y", origin.y()}}},
                       {"heading", angle},
                       {"direction", type == "color" ? SensorGeometry::direction(s) : QString("forward")},
                       {"heightModules", SensorGeometry::heightModules(s)},
                       {"heightMm", SensorGeometry::heightMm(s)},
                       {"footprintRadius", SensorGeometry::footprintRadius(s)},
                       {"illuminationFactor", 0},
                       {"beamHalfAngle", 0},
                       {"active", true}};
    if (type == "color") {
        const bool forward = SensorGeometry::direction(s) == "forward";
        double gain = SensorGeometry::sensitivity(s);
        bool detected = true;
        double distance = 0;
        if (forward) {
            const auto hit = castRay(r, s, angle, 80);
            detected = hit.hit && hit.distance <= 60 && hit.incidence >= .15;
            distance = detected ? hit.distance : 60;
            gain *= detected ? std::max(.08, 1 - std::pow(hit.distance / 80, 2)) * std::max(.2, hit.incidence)
                             : 0;
        }
        if (VexIQ::matches(r.config))
            gain *= std::clamp(r.vexOutputs.value(port).value("light").toDouble(100), 0., 100.) / 100.;
        else if (colorMode(r, s) == 1)
            gain = 0;
        result["illuminationFactor"] = gain;
        result["distance"] = distance;
        result["maxDistance"] = forward ? 60 : 0;
        result["beamHalfAngle"] = forward ? 7 : 0;
        result["detected"] = detected;
    } else {
        const bool vex = VexIQ::matches(r.config);
        const double maximum = vex ? vexRangeLimit(r, s) : type == "ultrasonic"
                                   ? clamp(s["settings"].toObject()["maxDistance"].toDouble(255), 1, 255) * 10
                                   : 700;
        const double distance = range(r, s, maximum);
        result["distance"] = distance;
        result["maxDistance"] = maximum;
        result["beamHalfAngle"] = SensorGeometry::rangeHalfAngle(s);
        result["detected"] = distance < maximum;
        result["active"] = vex || (type == "ultrasonic" ? mode != "listen" : mode == "proximity");
    }
    return result;
}

bool World::motorConnected(const Robot &r, int port) const {
    if (port < 0 || port >= motorCapacity(r.config))
        return false;
    if (!ZMRobotData::isZM(r.config) && r.config["controller"] == "NXT" && port >= 3)
        return false;
    if (sharedConnectors(r.config))
        for (const auto &sensor : r.config["sensors"].toArray())
            if (sensor.toObject()["port"].toInt() == port + 1)
                return false;
    const QString name(QChar('A' + port));
    if (VexIQ::matches(r.config)) return r.config["motorTypes"].toObject()[name] == "large";
    if (r.config["motorTypes"].toObject()[name] == "none")
        return false;
    if (!r.config.contains("motorDevices"))
        return true;
    for (const auto &entry : r.config["motorDevices"].toArray()) {
        const auto device = entry.toObject();
        if (device["port"].toString() == name && device["type"].toString() != "none")
            return true;
    }
    return false;
}

QJsonValue World::vexCommand(int id, const QString &op, const QJsonArray &args, QString *error) {
    auto *r = findRobot(id);
    if (!r || !VexIQ::matches(r->config)) {
        fail(error, "Выбери робота VEX IQ.");
        return {};
    }
    if (op == "vex_time") return m_time * 1000;
    if (op == "vex_heading") return r->heading-r->vexInitialHeading;
    if (op=="vex_imu_acceleration") {
        const auto axis=args.at(0).toInt();
        return axis==0 ? r->vexAcceleration.x() : axis==1 ? r->vexAcceleration.y() : 1.0;
    }
    if (op=="vex_imu_rate") return args.at(0).toInt()==2 ? r->angularVelocity : 0.0;
    if (op=="vex_imu_orientation") return args.at(0).toInt()==2 ? std::remainder(r->heading-r->vexInitialHeading,360.) : 0.0;
    if (op=="vex_controller") {
        const auto key=args.at(0).toString();
        if (key=="installed") return true;
        const auto held=[&](int bit){return (r->buttons & (1<<bit))!=0;};
        if (key=="axisA" || key=="axisC") return (held(3)?100:0) - (held(4)?100:0);
        if (key=="axisB" || key=="axisD") return (held(1)?100:0) - (held(5)?100:0);
        if (key=="buttonEUp") return held(1);
        if (key=="buttonEDown") return held(5);
        if (key=="buttonFUp") return held(3);
        if (key=="buttonFDown") return held(4);
        return false;
    }
    if (op == "vex_right_port") return r->config.value("vexRightPort").toInt(6);
    if (op == "vex_screen_clear") {
        command(id, "screen_clear", {}, error);
        r->zmDisplay={};
        return true;
    }
    if (op=="vex_play_note") {
        const double frequency=440*std::pow(2.,(12*(args.at(0).toInt()-4)+args.at(1).toInt()-9)/12.);
        const int ms=std::clamp(args.at(2).toInt(),0,60000);
        if (ms && std::isfinite(frequency) && frequency>=20 && frequency<=10000)
            emit soundRequested(id,QString(),qRound(frequency),ms,60);
        return true;
    }
    if (op.startsWith("vex_screen_")) {
        if (r->zmDisplay.isNull()) {
            r->zmDisplay=QImage(160,128,QImage::Format_RGB32);
            r->zmDisplay.fill(Qt::black);
        }
        QPainter painter(&r->zmDisplay);
        if (op=="vex_screen_line") {
            painter.setPen(QPen(Qt::white,std::clamp(args.at(4).toInt(),1,12)));
            painter.drawLine(args.at(0).toInt(),args.at(1).toInt(),args.at(2).toInt(),args.at(3).toInt());
        } else if (op=="vex_screen_clear_row") {
            painter.fillRect(0,(args.at(0).toInt()-1)*12,160,12,Qt::black);
        } else if (op=="vex_screen_cursor") {
            r->zmDisplayRows[-1]=QRect(args.at(1).toInt(),args.at(0).toInt(),0,0);
        } else if (op=="vex_screen_next") {
            auto &cursor=r->zmDisplayRows[-1];
            cursor.moveTo(1,std::max(1,cursor.y())+1);
        } else if (op=="vex_screen_print") {
            auto &cursor=r->zmDisplayRows[-1];
            const int column=std::max(1,cursor.x()),row=std::max(1,cursor.y());
            painter.setPen(Qt::white);
            painter.setFont(QFont("monospace",9));
            const auto text=args.at(0).toString().left(160);
            painter.drawText((column-1)*7,row*12-1,text);
            cursor.moveTo(column+int(text.size()),row);
        }
        return true;
    }
    const int port = args.isEmpty() ? -1 : args.at(0).toInt(-1);
    if (port < 1 || port > 12) {
        fail(error, "Укажи порт VEX IQ от 1 до 12.");
        return {};
    }
    const QString label(QChar('A' + port - 1));
    if (op == "vex_motor_installed") return motorConnected(*r, port - 1);
    if (op=="vex_motor_mount_reverse") return VexIQ::drivePorts(r->config,false).contains(port);
    if (op=="vex_sensor_installed") {
        const auto sensors=r->config.value("sensors").toArray();
        return std::any_of(sensors.begin(),sensors.end(),
            [port](const auto &value){return value.toObject().value("port").toInt()==port;});
    }
    if (op=="vex_device_output") {
        const auto s=sensor(*r,port,{},error);
        if (s.isEmpty()) return {};
        auto &outputs=r->vexOutputs[port];
        outputs[args.at(1).toString()]=args.at(2);
        return true;
    }
    if (op=="vex_camera_snapshot") {
        const auto s=sensor(*r,port,{},error);
        if (s.isEmpty()) return {};
        const auto kind=VexIQ::sensorDevice(s);
        if (kind!="vision" && kind!="aivision") {
            fail(error,"На этом Smart Port нужна камера VEX IQ.");
            return {};
        }
        const auto origin=sensorPosition(*r,s);
        const auto angle=r->heading+SensorGeometry::mountAngle(s);
        const int signature=args.at(1).toInt(-1);
        const auto mode=args.at(1).toString();
        struct Object { int size; QJsonObject data; };
        QList<Object> objects;
        const auto add=[&](const QPointF &position,double radius,const QColor &color,int tag,bool classified) {
            const auto local=rotate(position-origin,-angle);
            if (local.x()<28 || local.x()>2000 || std::abs(local.y())>local.x()*.61) return;
            const int hue=color.hsvHue();
            const int colorId=hue<0?4:hue<30||hue>=330?1:hue<85?4:hue<160?2:hue<275?3:4;
            if (tag>=0 ? mode!="tags" && mode!=QStringLiteral("tag:%1").arg(tag)
                       : mode=="tags" || mode.startsWith("tag:") || mode=="codes" ||
                         (mode=="ai" && !classified) || (signature>=0 && signature!=colorId)) return;
            const int size=std::clamp(qRound(2*radius*260/local.x()),1,300);
            const int x=std::clamp(qRound(158+260*local.y()/local.x()),0,315);
            const int y=106;
            const int id=tag>=0 ? tag : mode=="ai" ? (colorId==3?0:colorId==2?1:2) : colorId;
            objects.append({size,{{"exists",true},{"id",id},{"centerX",x},{"centerY",y},
                {"originX",std::max(0,x-size/2)},{"originY",std::max(0,y-size/2)},
                {"width",size},{"height",size},{"angle",0}}});
        };
        for (const auto &prop : m_props)
            if (!prop.inactive && prop.heldBy<0)
                add(prop.position,prop.radius,prop.color,-1,prop.type.contains("ball",Qt::CaseInsensitive));
        for (const auto &entry : m_scene.value("items").toArray()) {
            const auto item=entry.toObject();
            if (item.contains("aprilTagId"))
                add({item.value("x").toDouble(),item.value("y").toDouble()},item.value("size").toDouble(30)/2,
                    QColor(),item.value("aprilTagId").toInt(-1),false);
        }
        std::stable_sort(objects.begin(),objects.end(),[](const auto &a,const auto &b){return a.size>b.size;});
        QJsonArray rows;
        for (int i=0;i<qMin(objects.size(),qsizetype(24));++i) rows.append(objects.at(i).data);
        r->vexCameraFrames[port]=rows;
        return args.at(2).toBool() ? QJsonValue(rows.size()) : QJsonValue(rows);
    }
    if (op=="vex_camera_property")
        return r->vexCameraFrames.value(port).at(args.at(1).toInt()).toObject().value(args.at(2).toString());
    if (op == "vex_sensor") {
        const auto mode = args.at(1).toString();
        const auto s = sensor(*r, port, {}, error);
        if (s.isEmpty()) return {};
        const auto type=VexIQ::sensorDevice(s);
        if (mode=="distance" || mode=="detected" || mode=="distanceVelocity" || mode=="objectSize") {
            const auto optical=type=="color" || type=="optical";
            const double maximum=optical ? 100 : vexRangeLimit(*r, s);
            const auto hit=range(*r,s,maximum);
            if (mode=="distance") return hit;
            if (mode=="detected") return hit<maximum;
            if (mode=="objectSize") return hit==maximum?0:hit<150?3:hit<450?2:1;
            const auto sample=r->vexRangeSamples.value(port,QPointF(m_time,hit));
            if (m_time>sample.x()) r->vexRangeRates[port]=(sample.y()-hit)/(m_time-sample.x())/1000.;
            r->vexRangeSamples[port]={m_time,hit};
            return r->vexRangeRates.value(port);
        }
        if (mode == "brightness") {
            const double power=r->vexOutputs.value(port).value("light").toDouble(100);
            const auto ambient=reflected(*r,s,true);
            return ambient+(reflected(*r,s,false)-ambient)*std::clamp(power,0.,100.)/100.;
        }
        if (mode == "hue") return std::max(0, objectColor(*r, s).hsvHue());
        if (mode=="rgb") return double(objectColor(*r,s).rgb() & 0xFFFFFF);
        if (mode == "touch") return touchPressed(*r, s);
        if (mode == "gyro") return r->heading-r->vexInitialHeading;
        if (mode == "gyroRate") return r->angularVelocity;
        fail(error, "Режим датчика VEX IQ недоступен.");
        return {};
    }
    const auto number = [&](int index) { return QString::number(args.at(index).toDouble(), 'g', 16); };
    if (op=="vex_motor_limit") {
        r->vexOutputs[port]["torque"]=std::clamp(args.at(1).toDouble(),0.,100.);
        return true;
    }
    if (op=="vex_motor_measurement") {
        if (!motorConnected(*r,port-1)) {fail(error,"На этом Smart Port нужен мотор.");return {};}
        const auto &m=r->motors[port-1];
        const auto effort=std::clamp(std::abs(m.power)/100.,0.,1.);
        const auto current=effort*(r->blocked?1.8:0.65);
        const auto mode=args.at(1).toString();
        if (mode=="current") return current;
        if (mode=="power") return current*7.2;
        if (mode=="torque") return effort*(r->blocked?.46:.18);
        if (mode=="temperature") return 25.+12.*effort;
        if (mode=="efficiency") return r->blocked?0.:effort>0?65.:0.;
    }
    const auto torque=r->vexOutputs.value(port).value("torque").toDouble(100);
    const auto brake = [](const QJsonValue &mode) {
        return mode.toBool() || mode == "brake" || mode == "hold" ? "1" : "0";
    };
    if (op == "vex_motor") {
        const auto power=QString::number(std::clamp(args.at(1).toDouble(),-torque,torque),'g',16);
        return QJsonValue::fromVariant(command(id,"motor_speed_percent",{label,power},error));
    }
    if (op == "vex_motor_for") return QJsonValue::fromVariant(command(id, "motor_degrees",
        {label, QString::number(std::min(std::abs(args.at(1).toDouble()),torque),'g',16), number(2),
         brake(args.at(3))}, error));
    if (op == "vex_motor_stop") return QJsonValue::fromVariant(command(id, "motor_stop",
        {label, brake(args.at(1))}, error));
    if (op == "vex_motor_busy") return QJsonValue::fromVariant(command(id, "motor_busy", {label}, error));
    if (op == "vex_motor_velocity") return QJsonValue::fromVariant(command(id, "motor_actual_speed", {label}, error));
    if (op == "vex_encoder") return QJsonValue::fromVariant(command(id, "encoder", {label}, error));
    fail(error, "Команда симуляции VEX IQ недоступна.");
    return {};
}

QVariant World::command(int id, const QString &op, const QStringList &args, QString *error) {
    if (error)
        error->clear();
    if (op.startsWith("vex_")) {
        QJsonArray parameters;
        for (const auto &arg : args) {
            bool numeric = false;
            const auto value = arg.toDouble(&numeric);
            if (numeric && std::isfinite(value)) parameters.append(value);
            else if (arg == "true" || arg == "false") parameters.append(arg == "true");
            else parameters.append(arg);
        }
        return vexCommand(id, op, parameters, error).toVariant();
    }
    if (op.startsWith("zmrobo.")) {
        const auto json = QJsonDocument::fromJson(args.value(0).toUtf8());
        if (!json.isArray()) {
            fail(error, "Некорректные аргументы ZMROBO.");
            return {};
        }
        return zmCommand(id, op.mid(7), json.array(), error).toVariant();
    }
    Robot *r = findRobot(id);
    if (!r) {
        fail(error, "Робот с таким номером не найден.");
        return {};
    }
    if (ZMRobotData::isZM(r->config) &&
        !QStringList{"time", "watch", "screen_clear", "screen_text", "screen_frame", "mail_connect",
                     "mail_available", "mail_send", "mail_read"}
             .contains(op)) {
        fail(error, "Команда LEGO Mindstorms неприменима к роботу ZMROBO.");
        return {};
    }
    if(op=="nxt_disconnect") {
        if(r->config["controller"].toString()!="NXT")return false;
        const auto name=args.value(0);if(name.isEmpty())return true;
        for(auto &other:m_robots)if(other.config["name"].toString()==name||QString::number(other.config["id"].toInt())==name){const int peer=other.config["id"].toInt();if(r->peer==peer)r->peer=-1;if(other.peer==id)other.peer=-1;}
        return true;
    }
    if(op=="nxt_mail_write"||op=="nxt_mail_read") {
        if(r->config["controller"].toString()!="NXT")return op=="nxt_mail_read"?QString("-17|"):QString("-17");
        bool valid=false;const int box=args.value(0).toInt(&valid);
        if(!valid||box<0||box>19)return op=="nxt_mail_read"?QString("-17|"):QString("-17");
        auto &messages=r->mailboxes["nxt/"+QString::number(box)];
        if(op=="nxt_mail_write") {
            const auto hex=args.value(1);if(hex.size()>116||hex.size()%2||!QRegularExpression("^[0-9a-fA-F]*$").match(hex).hasMatch())return QString("-18");
            if(messages.size()>=5)messages.dequeue();messages.enqueue({"text",hex});return QString("0");
        }
        if(messages.isEmpty())return QString("64|");
        const auto message=args.value(1)=="1"?messages.dequeue():messages.head();return "0|"+message.value;
    }
    if(op=="nxt_power") {
        if(r->config["controller"].toString()!="NXT"){fail(error,"Питание NXT неприменимо к этому контроллеру.");return {};}
        r->nxtPowerOn=args.value(0)=="on";
        return true;
    }
    if(op=="nxt_i2c") {
        if(r->config["controller"].toString()!="NXT")return QString("-32|");
        const int port=args.value(0).toInt(),length=args.value(1).toInt();
        const QString hex=args.value(2);
        if(length<0||length>16||hex.size()<4||hex.size()>32||hex.size()%2||!QRegularExpression("^[0-9a-fA-F]+$").match(hex).hasMatch())return QString("-19|");
        const auto request=QByteArray::fromHex(hex.toLatin1());
        for(const auto &entry:r->config["sensors"].toArray()) {
            const auto sensor=entry.toObject();
            if(sensor["port"].toInt()!=port||!QStringList{"nxt_i2c","nxt_servo"}.contains(sensor["type"].toString()))continue;
            const auto settings=sensor["settings"].toObject();
            const bool servo=sensor["type"].toString()=="nxt_servo";
            const int address=settings["i2cAddress7bit"].toInt(servo?88:settings["i2cAddress"].toInt(1));
            if(quint8(request[0])!=address*2)return QString("-32|");
            const auto fingerprint=QJsonDocument(settings).toJson(QJsonDocument::Compact);
            if(r->nxtI2CConfig.value(port)!=fingerprint) {
                r->nxtI2CConfig[port]=fingerprint;r->nxtI2CRegisters[port].clear();
                const auto values=settings["simulationValues"].toArray();const int start=settings["i2cRegister"].toInt();
                if(servo)for(int i=0;i<8;++i){const int value=values.size()>i?values[i].toInt(1500):1500;r->nxtI2CRegisters[port][0x42+2*i]=value&255;r->nxtI2CRegisters[port][0x43+2*i]=(value>>8)&255;r->nxtI2CRegisters[port][0x52+i]=0;}
                else for(int i=0;i<values.size()&&start+i<256;++i)r->nxtI2CRegisters[port][start+i]=values[i].toInt()&255;
            }
            auto &registers=r->nxtI2CRegisters[port];const int start=quint8(request[1]);
            for(int i=2;i<request.size();++i)registers[(start+i-2)&255]=quint8(request[i]);
            if(servo&&start>=0x5a&&start<=0x61&&request.size()==3){const int n=start-0x5a,value=quint8(request[2])*10;registers[0x42+2*n]=value&255;registers[0x43+2*n]=value>>8;}
            QByteArray response;for(int i=0;i<length;++i){const int at=(start+i)&255;if(!registers.contains(at))return QString("-32|");response.append(char(registers[at]));}
            return "0|"+QString::fromLatin1(response.toHex());
        }
        return QString("-32|");
    }
    if(op=="nxt_sensor_kind") {
        if(r->config["controller"].toString()!="NXT")return QString();
        for(const auto &value:r->config["sensors"].toArray()) {
            const auto sensor=value.toObject();
            if(sensor["port"].toInt()==args.value(0).toInt())return sensor["type"].toString();
        }
        return QString();
    }
    auto number = [&](int i, double fallback = 0.) {
        if (i >= args.size())
            return fallback;
        bool ok = false;
        const double n = args[i].toDouble(&ok);
        if (!ok || !std::isfinite(n)) {
            fail(error, "Ожидается конечное число: " + args[i]);
            return fallback;
        }
        return n;
    };
    auto arg = [&](int i) { return i < args.size() ? args[i] : QString(); };
    auto motor = [&]() -> Motor * {
        const int p = portIndex(arg(0));
        if (p < 0 || p >= motorCapacity(r->config)) {
            fail(error, QString("Моторный порт должен быть от A до %1.")
                            .arg(QChar('A' + motorCapacity(r->config) - 1)));
            return nullptr;
        }
        if (op != "motor_stop" && !motorConnected(*r, p)) {
            fail(error, "К порту " + arg(0) + " не подключён мотор. Настрой подключение порта.");
            return nullptr;
        }
        return &r->motors[p];
    };
    if (op == "time")
        return m_time * 1000;
    if (op == "nxt_screen_frame") {
        if (r->config["controller"] != "NXT") {
            fail(error, "Буфер NXT требует контроллер NXT.");
            return {};
        }
        const auto hex = arg(0).toLatin1();
        if (hex.size() != 1600 || QByteArray::fromHex(hex).size() != 800) {
            fail(error, "Некорректный буфер экрана NXT 100×64.");
            return {};
        }
        for (char c : hex)
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                fail(error, "Буфер NXT должен быть HEX.");
                return {};
            }
        r->screenFrame = QString::fromLatin1(hex);
        r->screen = {};
        return true;
    }
    if (op == "screen_frame") {
        if (r->config["controller"] != "EV3") {
            fail(error, "Буфер EV3 требует контроллер EV3.");
            return {};
        }
        const auto hex = arg(0).toLatin1();
        if (hex.size() != 5888 || QByteArray::fromHex(hex).size() != 2944) {
            fail(error, "Некорректный буфер экрана 178×128.");
            return {};
        }
        for (char c : hex)
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
                fail(error, "Буфер экрана должен быть HEX.");
                return {};
            }
        r->screenFrame = QString::fromLatin1(hex);
        r->screen = {};
        return true;
    }
    if (op == "motor_reverse_set" || op == "motor_reverse_get" || op == "motor_brake_set" ||
        op == "motor_brake_get" || op == "motor_target_get") {
        auto m = motor();
        if (!m)
            return {};
        if (op == "motor_reverse_set") {
            m->reversed = number(1) != 0;
            return true;
        }
        if (op == "motor_brake_set") {
            m->defaultBrake = number(1) != 0;
            return true;
        }
        if (op == "motor_reverse_get")
            return m->reversed;
        if (op == "motor_brake_get")
            return m->defaultBrake;
        return m->target;
    }
    if (op == "motor_target") {
        auto m = motor();
        if (!m)
            return {};
        r->sync.active = false;
        double target = number(1), speed = std::abs(number(2));
        if (error && !error->isEmpty())
            return {};
        const double maximum =
            r->config["motorTypes"].toObject()[arg(0)].toString() == "medium" ? 1500 : 1050;
        const double direction = target < m->encoder ? -1 : 1;
        m->target = target;
        m->power = clamp(speed, 0, 100) * direction;
        m->speed = m->power * maximum / 100;
        m->regulated = true;
        m->brake = arg(3) != "0";
        m->hasTarget = std::abs(target - m->encoder) > .001 && speed > 0;
        m->stopAt = -1;
        if (!m->hasTarget) {
            m->power = m->speed = 0;
            if (m->brake)
                m->actual = 0;
        }
        return true;
    }
    if (op == "motor_sync") {
        int a = portIndex(arg(0)), b = portIndex(arg(1));
        double ratio = number(2), speed = number(3), amount = number(5);
        QString kind = arg(4);
        if (a < 0 || b < 0 || a == b || !motorConnected(*r, a) || !motorConnected(*r, b) || ratio < -100 ||
            ratio > 100 || !QStringList{"continuous", "time", "encoder"}.contains(kind) ||
            (kind == "time" && amount < 0)) {
            fail(error, "Некорректные параметры синхронизации моторов.");
            return {};
        }
        if (error && !error->isEmpty())
            return {};
        const double fa = ratio < 0 ? 1 + ratio / 50. : 1, fb = ratio > 0 ? 1 - ratio / 50. : 1;
        double maximum = 1050;
        const auto types = r->config["motorTypes"].toObject();
        if (types[arg(0)] == "medium" && types[arg(1)] == "medium")
            maximum = 1500;
        const double sign = kind == "encoder" && amount < 0 ? -1 : 1;
        speed = clamp(speed, -100, 100) * sign;
        r->sync = {true,
                   a,
                   b,
                   fa,
                   fb,
                   r->motors[a].encoder,
                   r->motors[b].encoder,
                   speed * maximum / 100,
                   kind == "encoder"};
        for (int p : {a, b}) {
            auto &m = r->motors[p];
            double f = p == a ? fa : fb;
            if (m.reversed)
                f = -f;
            m.regulated = true;
            m.power = speed * f;
            m.speed = m.power * maximum / 100;
            m.brake = m.defaultBrake;
            m.hasTarget = kind == "encoder" && std::abs(amount * f) > .001 && speed != 0;
            m.target = m.encoder + std::abs(amount) * f * (speed < 0 ? -1 : 1);
            m.stopAt = kind == "time" ? m_time + amount / 1000. : -1;
        }
        return true;
    }
    if (op == "button_press_count" || op == "button_release_count") {
        int bit = int(number(0)), index = 0;
        while (index < 6 && (1 << index) != bit)
            ++index;
        if (index >= 6) {
            fail(error, "Нужна одна кнопка кирпича.");
            return {};
        }
        int &count = op == "button_press_count" ? r->pressCounts[index] : r->releaseCounts[index];
        int value = count;
        if (arg(1) == "1")
            count = 0;
        return value;
    }
    if (op == "button_clear") {
        r->pressCounts = {};
        r->releaseCounts = {};
        return true;
    }
    if (op == "button_generate") {
        int bit = int(number(0));
        if (bit < 1 || bit > 32 || (bit & (bit - 1))) {
            fail(error, "Нужна одна кнопка кирпича.");
            return {};
        }
        setButton(id, bit, arg(1) != "0");
        return true;
    }
    if (op == "battery_voltage")
        return m_scene["batteryVoltage"].toDouble(7.5);
    if (op == "battery_current")
        return m_scene["batteryCurrent"].toDouble(0.3);
    if (op == "power_timer")
        return r->powerTimer;
    if (op == "power_timer_set") {
        int value = int(number(0));
        if (value < 0 || value > 120) {
            fail(error, "Таймер отключения: 0–120 минут.");
            return {};
        }
        r->powerTimer = value;
        return true;
    }
    if (op == "sound_volume")
        return r->soundVolume;
    if (op == "sound_volume_set") {
        r->soundVolume = int(clamp(number(0), 0, 100));
        return true;
    }
    if (op == "sound_active")
        return m_time < r->toneUntil;
    if (op == "sound_stop") {
        r->toneUntil = 0;
        r->soundPath.clear();
        ++r->soundSerial;
        emit soundStopped(id);
        return true;
    }
    if (op == "sound_file") {
        const QString path = arg(0);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            fail(error, "Не удалось открыть звуковой файл: " + path);
            return {};
        }
        if (file.size() > 64 * 1024 * 1024) {
            fail(error, "Звуковой файл больше 64 МБ.");
            return {};
        }
        const auto data = file.readAll();
        double seconds = 0;
        auto le16 = [&](int p) {
            return p + 1 < data.size() ? quint16(quint8(data[p]) | (quint16(quint8(data[p + 1])) << 8))
                                       : quint16(0);
        };
        auto le32 = [&](int p) {
            return p + 3 < data.size() ? quint32(le16(p)) | (quint32(le16(p + 2)) << 16) : quint32(0);
        };
        if (data.size() >= 12 && data.left(4) == "RIFF" && data.mid(8, 4) == "WAVE") {
            quint32 byteRate = 0, bytes = 0;
            for (int p = 12; p + 8 <= data.size();) {
                quint32 n = le32(p + 4);
                if (n > quint32(data.size() - p - 8))
                    break;
                if (data.mid(p, 4) == "fmt " && n >= 16) {
                    if (le16(p + 8) != 1) {
                        fail(error, "Поддерживается PCM WAV.");
                        return {};
                    }
                    // fmt payload +8 is byteRate, including channel count and sample width.
                    byteRate = le32(p + 16);
                }
                if (data.mid(p, 4) == "data")
                    bytes = n;
                p += 8 + int(n) + (n & 1);
            }
            if (byteRate > 0)
                seconds = double(bytes) / byteRate;
        } else if (data.size() >= 8 && quint8(data[0]) == 1) {
            const int count = (quint8(data[2]) << 8) | quint8(data[3]),
                      rate = (quint8(data[4]) << 8) | quint8(data[5]);
            if (rate > 0)
                seconds = double(count) / rate * (quint8(data[1]) == 1 ? 2 : 1);
        }
        if (seconds <= 0 || seconds > 600) {
            fail(error, "Некорректный WAV/RSF или длительность больше 10 минут.");
            return {};
        }
        r->soundPath = path;
        r->toneFrequency = 0;
        const int requestedVolume=args.size()>1?int(clamp(number(1),0,100)):r->soundVolume;
        r->toneVolume = requestedVolume;
        r->toneUntil = m_time + seconds;
        ++r->soundSerial;
        emit soundRequested(id, path, 0, int(seconds * 1000), requestedVolume);
        return true;
    }

    const auto setMotor = [&](Motor &m, const QString &port, double value, const QString &operation) {
        r->sync.active = false;
        m.stopAt = -1;
        m.regulated = operation != "motor";
        m.speed = clamp(value, -1500, 1500);
        m.power = clamp(value, -100, 100);
        if (operation == "motor_speed")
            m.power = clamp(value / 10.5, -100, 100);
        if (operation == "motor_speed_percent" || operation == "motor_degrees") {
            const auto types = r->config.value("motorTypes").toObject();
            const double maximum = VexIQ::matches(r->config) ? 600 : types.value(port).toString() == "medium" ? 1500 : 1050;
            m.speed = m.power * maximum / 100;
        }
        m.hasTarget = false;
        m.brake = m.defaultBrake;
        if (m.reversed) {
            m.power = -m.power;
            m.speed = -m.speed;
        }
    };
    if (op == "motor_speed_pair") {
        const auto first = portIndex(arg(0)), second = portIndex(arg(2));
        if (args.size() != 4 || first == second || first < 0 || second < 0 ||
            first >= motorCapacity(r->config) || second >= motorCapacity(r->config) ||
            !motorConnected(*r, first) || !motorConnected(*r, second)) {
            fail(error, "Выбери два разных порта с подключёнными моторами.");
            return {};
        }
        bool firstOk = false, secondOk = false;
        const auto firstSpeed = args[1].toDouble(&firstOk), secondSpeed = args[3].toDouble(&secondOk);
        if (!firstOk || !secondOk || !std::isfinite(firstSpeed) || !std::isfinite(secondSpeed)) {
            fail(error, "Для скорости моторов нужны конечные числа.");
            return {};
        }
        setMotor(r->motors[first], arg(0), firstSpeed, "motor_speed_percent");
        setMotor(r->motors[second], arg(2), secondSpeed, "motor_speed_percent");
        return true;
    }
    if (op == "motor" || op == "motor_speed" || op == "motor_speed_percent" || op == "motor_degrees") {
        auto m = motor();
        if (!m)
            return {};
        const double value = number(1);
        if (error && !error->isEmpty())
            return {};
        setMotor(*m, arg(0), value, op);
        if (op == "motor_degrees") {
            const double amount = number(2) * (m->reversed ? -1 : 1);
            if (error && !error->isEmpty())
                return {};
            m->target = m->encoder + amount;
            m->power = std::abs(m->power) * (amount < 0 ? -1 : 1);
            m->speed = std::abs(m->speed) * (amount < 0 ? -1 : 1);
            m->hasTarget = std::abs(amount) > .001 && m->power != 0;
            m->brake = arg(3) != "0";
            if (!m->hasTarget) {
                m->power = m->speed = 0;
                if (m->brake)
                    m->actual = 0;
            }
        }
        return true;
    }
    if (op == "motor_stop") {
        r->sync.active = false;
        if (auto m = motor()) {
            m->stopAt = -1;
            m->power = 0;
            m->speed = 0;
            m->hasTarget = false;
            m->brake = arg(1) != "0";
            if (m->brake)
                m->actual = 0;
        }
        return true;
    }
    if (op == "motor_busy") {
        if (auto m = motor())
            return m->hasTarget;
        return {};
    }
    if (op == "motor_actual_speed" || op == "motor_power") {
        if (auto m = motor())
            return op == "motor_actual_speed" ? m->actual : m->power;
        return {};
    }
    if (op == "encoder") {
        if (auto m = motor())
            return m->encoder;
        return {};
    }
    if (op == "encoder_reset") {
        if (auto m = motor()) {
            const double old = m->encoder;
            if (r->config["controller"] == "SPIKE")
                m->absoluteOffset += old;
            m->encoder = 0;
            if (m->hasTarget)
                m->target -= old;
        }
        return true;
    }
    if (op == "stop_all") {
        r->sync.active = false;
        for (auto &m : r->motors) {
            m.power = 0;
            m.speed = 0;
            m.actual = 0;
            m.hasTarget = false;
        }
        return true;
    }
    if (op == "buttons")
        return r->buttons;
    if (op == "led") {
        if (number(0) < 0 || number(0) > 9) {
            fail(error, "Режим LED: 0–9.");
            return {};
        }
        r->led = int(number(0));
        return true;
    }
    if (op == "tone") {
        double frequency = number(0), duration = number(1), volume = number(2, 50);
        if (frequency < 0 || frequency > 10000 || (frequency > 0 && frequency < 250) || duration < 0 ||
            duration > 60000 || volume < 0 || volume > 100) {
            fail(error, "Звук: 0 либо 250–10000 Гц, 0–60000 мс, громкость 0–100.");
            return {};
        }
        if (frequency == 0 || duration == 0) {
            r->toneUntil = 0;
            r->soundPath.clear();
            ++r->soundSerial;
            emit soundStopped(id);
            return true;
        }
        r->soundPath.clear();
        ++r->soundSerial;
        r->toneFrequency = int(clamp(number(0), 0, 10000));
        r->toneVolume = int(clamp(number(2, 50), 0, 100));
        r->toneUntil = m_time + clamp(number(1), 0, 60000) / 1000.;
        r->watch["Звук, Гц"] = r->toneFrequency;
        emit soundRequested(id, QString(), r->toneFrequency, int(clamp(number(1), 0, 60000)), r->toneVolume);
        return true;
    }
    if (op == "screen_clear") {
        r->screen = {};
        r->screenFrame.clear();
        return true;
    }
    if (op == "screen_text") {
        if (r->config["controller"] != "NXT")
            r->screenFrame.clear();
        if (r->screen.size() > 64)
            r->screen.removeAt(0);
        r->screen.append(QJsonObject{{"x", number(0)}, {"y", number(1)}, {"text", arg(2).left(1024)}});
        return true;
    }
    if (op == "watch") {
        bool ok = false;
        const double n = arg(1).toDouble(&ok);
        r->watch[arg(0).left(100)] = ok && std::isfinite(n) ? QJsonValue(n) : QJsonValue(arg(1).left(1024));
        return true;
    }
    if (op == "mail_connect") {
        if (arg(0) == "*")
            return true;
        bool ok = false;
        const int peerId = arg(0).toInt(&ok);
        Robot *peer = ok ? findRobot(peerId) : nullptr;
        if (!peer)
            for (auto &other : m_robots)
                if (other.config["name"].toString() == arg(0))
                    peer = &other;
        if (!peer || peer == r) {
            fail(error, "Другой робот с таким именем или номером не найден.");
            return {};
        }
        r->peer = peer->config["id"].toInt();
        peer->peer = id;
        return true;
    }
    if (op == "mail_available")
        return r->mailboxes.value(arg(0)).size();
    if (op == "mail_send") {
        auto peer = findRobot(r->peer);
        if (!peer) {
            fail(error, "Сначала подключись к другому роботу.");
            return {};
        }
        if (arg(0).isEmpty() || arg(0).size() > 64 ||
            !QStringList{"number", "text", "bool"}.contains(arg(1))) {
            fail(error, "Некорректное имя или тип почтового ящика.");
            return {};
        }
        if (ZMRobotData::isZM(peer->config) && arg(0) == "zmrobo" && arg(1) == "number") {
            bool ok = false;
            const double v = arg(2).toDouble(&ok);
            if (ok && std::isfinite(v))
                peer->zmBluetoothReceived = v;
        }
        auto &q = peer->mailboxes[arg(0)];
        const int limit=peer->config["controller"].toString()=="NXT"&&QRegularExpression("^nxt/[0-9]{1,2}$").match(arg(0)).hasMatch()?5:256;
        if (q.size() >= limit)
            q.dequeue();
        q.enqueue({arg(1), arg(2)});
        return true;
    }
    if (op == "mail_read") {
        auto &q = r->mailboxes[arg(0)];
        if (q.isEmpty())
            return QString();
        if (!arg(1).isEmpty() && q.head().type != arg(1)) {
            fail(error, "Тип сообщения не совпадает с типом почтового ящика.");
            return {};
        }
        return q.dequeue().value;
    }
    if (op == "sensor_values" || op == "sensor_mode" || op == "sensor_mode_set" || op == "touch_bumps" ||
        op == "touch_bumps_reset" || op == "ir_remote_advanced") {
        const int port = int(number(0));
        const auto s = sensor(*r, port, QString(), error);
        if (s.isEmpty())
            return {};
        const auto type = SensorCatalog::normaliseType(s["type"].toString());
        const auto settings = s["settings"].toObject();
        QString mode =
            SensorCatalog::normaliseMode(type, r->sensorModes.value(port, s["mode"].toString()), r->config);
        if (type == "color")
            mode = QStringList{"reflected", "ambient", "color", "reflectedRaw", "rgbRaw"}.value(
                colorMode(*r, s));
        if (op == "sensor_mode_set") {
            const QString desired = arg(1);
            bool valid = false;
            for (auto v : SensorCatalog::find(type).modes)
                if (v.id == desired)
                    valid = true;
            if (!valid) {
                fail(error, "Режим не соответствует выбранному датчику.");
                return {};
            }
            r->sensorModes[port] = desired;
            if (type == "color")
                r->colorModes[port - 1] =
                    QStringList{"reflected", "ambient", "color", "reflectedRaw", "rgbRaw"}.indexOf(desired);
            return true;
        }
        if (op == "sensor_mode")
            return mode;
        if (op == "touch_bumps" || op == "touch_bumps_reset") {
            if (type != "touch") {
                fail(error, "Счётчик касаний требует датчик касания.");
                return {};
            }
            r->sensorModes[port] = "bump";
            sampleInputs(*r);
            if (op == "touch_bumps_reset") {
                r->touchBumps[port - 1] = 0;
                r->touchArmed[port - 1] = false;
            }
            return r->touchBumps[port - 1];
        }
        auto text = [](const QJsonArray &values) {
            QStringList out;
            for (auto value : values)
                out << QString::number(value.toDouble(), 'g', 16);
            return out.join(',');
        };
        auto configured = settings["simulationValues"].toArray();
        if (type == "compass") {
            const double heading = settings.contains("simulationHeading")
                                       ? settings["simulationHeading"].toDouble()
                                       : r->heading + SensorGeometry::mountAngle(s);
            return QString::number(std::fmod(std::fmod(heading, 360) + 360, 360), 'g', 16);
        }
        if (type == "irseeker") {
            QJsonArray values{int(clamp(settings["simulationDirection"].toInt(), 0, 9))};
            auto strengths = settings["simulationStrengths"].toArray();
            for (int i = 0; i < 5; ++i)
                values.append(clamp(i < strengths.size() ? strengths[i].toDouble() : 0, 0, 255));
            return text(values);
        }
        if (op == "ir_remote_advanced" || (type == "ir" && mode == "remoteAdvanced")) {
            if (type != "ir" || (!arg(1).isEmpty() && int(number(1)) != 1)) {
                fail(error, "ИК Advanced работает только на первом канале.");
                return {};
            }
            r->sensorModes[port] = "remoteAdvanced";
            auto data = settings["simulationRemoteAdvanced"].toArray();
            if (data.isEmpty())
                data = QJsonArray{384};
            return text(data);
        }
        if (type == "color") {
            if (mode == "reflected")
                return QString::number(reflected(*r, s, false), 'g', 16);
            if (mode == "ambient")
                return QString::number(reflected(*r, s, true), 'g', 16);
            if (mode == "color")
                return QString::number(colorId(objectColor(*r, s)));
            return text(colorRaw(*r, s, mode == "rgbRaw"));
        }
        if (type == "ultrasonic" || type == "nxt_ultrasonic") {
            if (mode == "listen")
                return settings["simulationListen"].toBool() ? "1" : "0";
            double maximum = clamp(settings["maxDistance"].toDouble(255), 1, 255) * 10;
            return QString::number(range(*r, s, maximum) / (mode.contains("Inches") ? 25.4 : 10), 'g', 16);
        }
        if (type == "gyro") {
            const double angle = r->heading - r->gyroOffsets[port - 1];
            if (mode == "rate")
                return QString::number(r->angularVelocity, 'g', 16);
            if (mode == "angleAndRate")
                return text(QJsonArray{angle, r->angularVelocity});
            return QString::number(angle, 'g', 16);
        }
        if (type == "touch") {
            sampleInputs(*r);
            return QString::number(mode == "bump" ? r->touchBumps[port - 1] : touchPressed(*r, s) ? 1 : 0);
        }
        if (type == "ir") {
            int channel = settings["channel"].toInt(1);
            if (mode == "proximity")
                return QString::number(clamp(range(*r, s, 700) / 7, 0, 100), 'g', 16);
            if (mode == "remote")
                return QString::number(settings["simulationRemote"].toInt());
            if (mode == "seeker")
                return text(QJsonArray{settings["simulationHeading"].toInt(),
                                       settings["simulationDistance"].toInt(128)});
            Q_UNUSED(channel);
        }
        if (type == "nxt_light") {
            double value = reflected(*r, s, mode == "ambient");
            const double black = settings["blackLevel"].toDouble(0),
                         white = settings["whiteLevel"].toDouble(100);
            if (white > black)
                value = (value - black) * 100 / (white - black);
            return QString::number(clamp(value, 0, 100), 'g', 16);
        }
        if (type == "nxt_sound")
            return QString::number(clamp(settings["simulationValue"].toDouble(0), 0, 100), 'g', 16);
        if (type == "nxt_color") {
            const auto c = objectColor(*r, s);
            QJsonArray raw{c.red() * 4095. / 255, c.green() * 4095. / 255, c.blue() * 4095. / 255, 0};
            if (mode == "rgb")
                return text(raw);
            int index = QStringList{"red", "green", "blue", "ambient"}.indexOf(mode);
            return QString::number(index >= 0 ? raw[index].toDouble() : 0, 'g', 16);
        }
        if (type == "energy") {
            if (configured.size() != 7) {
                fail(error, "Задай семь тестовых значений измерителя энергии в настройках датчика.");
                return {};
            }
            if (mode == "all")
                return text(configured);
            int index = QStringList{"voltageIn", "currentIn", "voltageOut", "currentOut",
                                    "joule",     "wattsIn",   "wattsOut"}
                            .indexOf(mode);
            return QString::number(index >= 0 ? configured[index].toDouble() : 0, 'g', 16);
        }
        if (type == "i2c" || type == "nxt_i2c") {
            const auto values = decodeSimulatedI2C(settings, error);
            if (values.isEmpty())
                return {};
            return text(values);
        }
        fail(error, "Неизвестный тип датчика: " + type);
        return {};
    }
    const QMap<QString, QString> needed{{"color_reflected", "color"},
                                        {"color_ambient", "color"},
                                        {"color_id", "color"},
                                        {"color_rgb", "color"},
                                        {"ultrasonic", "ultrasonic"},
                                        {"gyro_angle", "gyro"},
                                        {"gyro_rate", "gyro"},
                                        {"gyro_reset", "gyro"},
                                        {"touch", "touch"},
                                        {"ir_proximity", "ir"},
                                        {"ir_remote", "ir"},
                                        {"ir_beacon_heading", "ir"},
                                        {"ir_beacon_distance", "ir"},
                                        {"ir_beacon", "ir"},
                                        {"color_reflection_raw", "color"},
                                        {"color_rgb_raw", "color"},
                                        {"color_mode", "color"},
                                        {"color_mode_set", "color"},
                                        {"ultrasonic_inches", "ultrasonic"},
                                        {"ultrasonic_single", "ultrasonic"},
                                        {"ultrasonic_single_inches", "ultrasonic"},
                                        {"ultrasonic_listen", "ultrasonic"},
                                        {"gyro_combined", "gyro"}};
    if (needed.contains(op)) {
        const int p = int(number(0));
        if (error && !error->isEmpty())
            return {};
        const auto s = sensor(*r, p, needed[op], error);
        if (s.isEmpty())
            return {};
        const QMap<QString, QString> selectedModes{{"ultrasonic", "distanceCm"},
                                                   {"ultrasonic_inches", "distanceInches"},
                                                   {"ultrasonic_single", "singleCm"},
                                                   {"ultrasonic_single_inches", "singleInches"},
                                                   {"ultrasonic_listen", "listen"},
                                                   {"gyro_angle", "angle"},
                                                   {"gyro_rate", "rate"},
                                                   {"gyro_reset", "angle"},
                                                   {"gyro_combined", "angleAndRate"},
                                                   {"touch", "touch"},
                                                   {"ir_proximity", "proximity"},
                                                   {"ir_remote", "remote"},
                                                   {"ir_beacon", "seeker"}};
        if (selectedModes.contains(op))
            r->sensorModes[p] = selectedModes[op];
        if (needed[op] == "color") {
            const QMap<QString, int> modes{{"color_reflected", 0}, {"color_ambient", 1},
                                           {"color_id", 2},        {"color_reflection_raw", 3},
                                           {"color_rgb", 4},       {"color_rgb_raw", 4}};
            if (op == "color_mode")
                return colorMode(*r, s);
            if (op == "color_mode_set") {
                const int mode = int(number(1));
                if (mode < 0 || mode > 4) {
                    fail(error, "Режим датчика цвета должен быть от 0 до 4.");
                    return {};
                }
                r->colorModes[p - 1] = mode;
                return true;
            }
            if (modes.contains(op))
                r->colorModes[p - 1] = modes[op];
        }
        if (op == "color_reflected")
            return reflected(*r, s, false);
        if (op == "color_ambient")
            return reflected(*r, s, true);
        if (op == "color_id")
            return colorId(objectColor(*r, s));
        if (op == "color_rgb") {
            const auto c = objectColor(*r, s);
            return QString("%1,%2,%3").arg(c.red() * 4).arg(c.green() * 4).arg(c.blue() * 4);
        }
        if (op == "color_reflection_raw" || op == "color_rgb_raw") {
            const auto raw = colorRaw(*r, s, op == "color_rgb_raw");
            QStringList parts;
            for (const auto &v : raw)
                parts << QString::number(v.toInt());
            return parts.join(',');
        }
        if (op == "ultrasonic" || op == "ultrasonic_single" || op == "ultrasonic_inches" ||
            op == "ultrasonic_single_inches") {
            const double maximum = clamp(s["settings"].toObject()["maxDistance"].toDouble(255), 1, 255) * 10;
            return range(*r, s, maximum) / (op.contains("inches") ? 25.4 : 10);
        }
        if (op == "ultrasonic_listen") {
            if (s.contains("listen"))
                return s["listen"].toBool();
            for (const auto &other : m_robots) {
                if (&other == r)
                    continue;
                for (const auto &entry : other.config["sensors"].toArray()) {
                    const auto sonar = entry.toObject();
                    if ((sonar["type"] == "ultrasonic" || sonar["type"] == "sonar") &&
                        length(sensorPosition(other, sonar) - sensorPosition(*r, s)) < 2550)
                        return true;
                }
            }
            return false;
        }
        if (op == "gyro_angle")
            return r->heading - r->gyroOffsets[p - 1];
        if (op == "gyro_rate")
            return r->angularVelocity;
        if (op == "gyro_combined")
            return QString::number(r->heading - r->gyroOffsets[p - 1], 'g', 16) + ',' +
                   QString::number(r->angularVelocity, 'g', 16);
        if (op == "gyro_reset") {
            r->gyroOffset = r->heading;
            r->gyroOffsets[p - 1] = r->heading;
            return true;
        }
        if (op == "touch")
            return touchPressed(*r, s);
        if (op == "ir_proximity")
            return clamp(range(*r, s, 700) / 7, 0, 100);
        if (op == "ir_remote" || op == "ir_beacon") {
            const int channel = arg(1).isEmpty() ? 1 : int(number(1));
            if (channel < 1 || channel > 4) {
                fail(error, "Канал ИК должен быть от 1 до 4.");
                return {};
            }
            const auto channels = s["channels"].toArray();
            const auto channelData = channel <= channels.size() ? channels[channel - 1].toObject()
                                     : channel == 1             ? s
                                                                : QJsonObject{};
            if (op == "ir_remote")
                return channelData.value("remote").toInt(
                    s["settings"].toObject()["simulationRemote"].toInt());
            const auto settings = s["settings"].toObject();
            const int distance =
                channelData["beaconDistance"].toInt(settings["simulationDistance"].toInt(128));
            return QString("%1,%2")
                .arg(channelData["beaconHeading"].toInt(settings["simulationHeading"].toInt()))
                .arg(distance < 0 ? 128 : distance);
        }
        if (op == "ir_beacon_heading")
            return s["beaconHeading"].toDouble();
        if (op == "ir_beacon_distance")
            return s["beaconDistance"].toDouble(-1);
    }
    fail(error, "Команда не поддерживается моделью: " + op);
    return {};
}

QJsonValue World::spikeRead(const Robot &r, int p, const QString &kind, const QString &mode,
                            QString *error) const {
    const auto s = sensor(r, p + 1, QString(), error);
    if (s.isEmpty())
        return {};
    const auto type = s["type"].toString();
    const auto settings = s["settings"].toObject();
    if (kind == "color" && type == "color") {
        const auto rgb = objectColor(r, s);
        const double intensity =
            clamp((.2126 * rgb.red() + .7152 * rgb.green() + .0722 * rgb.blue()) / 255, 0, 1);
        if (mode == "rgbi")
            return QJsonArray{std::round(rgb.red() / 255. * 1023), std::round(rgb.green() / 255. * 1023),
                              std::round(rgb.blue() / 255. * 1023), std::round(intensity * 1023)};
        if (mode == "reflection" || mode == "reflected") {
            const double black = settings["blackLevel"].toDouble(),
                         white = settings["whiteLevel"].toDouble(100);
            return std::round(clamp((intensity * 100 - black) * 100 / std::max(.001, white - black), 0, 100));
        }
        if (mode == "color" || mode.isEmpty()) {
            if (!rgb.isValid())
                return -1;
            const double h = rgb.hsvHueF() < 0 ? 0 : rgb.hsvHueF() * 360, saturation = rgb.hsvSaturationF(),
                         value = rgb.valueF();
            if (value < .18)
                return 0;
            if (saturation < .18)
                return value > .6 ? 10 : -1;
            return h < 15 || h >= 345 ? 9
                   : h < 40           ? 8
                   : h < 70           ? 7
                   : h < 170          ? 6
                   : h < 190          ? 5
                   : h < 220          ? 4
                   : h < 260          ? 3
                   : h < 300          ? 2
                                      : 1;
        }
        fail(error, "Неизвестный режим датчика цвета SPIKE.");
        return {};
    }
    if (kind == "distance" && (type == "ultrasonic" || type == "sonar")) {
        const double maximum = std::min(2000., settings["maxDistanceMm"].toDouble(
                                                   settings["maxDistance"].toDouble(200) * 10)),
                     distance = range(r, s, maximum);
        return distance < 40 || distance >= maximum - 1e-6 ? -1 : QJsonValue(std::round(distance));
    }
    if (kind == "force" && (type == "touch" || type == "nxt_touch")) {
        const double force = settings.contains("simulationForce")
                                 ? clamp(settings["simulationForce"].toDouble(), 0, 100)
                             : touchPressed(r, s) ? 100
                                                  : 0;
        if (mode == "pressed")
            return force > 0;
        return std::round(force);
    }
    fail(error, "На выбранном порту SPIKE нужен датчик " + kind + ".");
    return {};
}

QJsonObject World::spikeMetadata(int id) const {
    const auto r = findRobot(id);
    if (!r || r->config["platform"] != "ev3" || r->config["controller"] != "SPIKE")
        return {};
    QJsonArray motorPorts, maxVelocity, ports;
    QJsonObject sensors;
    const auto types = r->config["motorTypes"].toObject();
    const int count = motorCapacity(r->config);
    for (int p = 0; p < count; ++p) {
        const auto name = QString(QChar('A' + p));
        maxVelocity.append(types[name].toString() == "medium" ? 1110 : 1050);
        if (motorConnected(*r, p))
            motorPorts.append(p);
        QJsonObject description{
            {"port", p}, {"name", name}, {"role", motorConnected(*r, p) ? "motor" : "none"}};
        for (const auto &entry : r->config["sensors"].toArray())
            if (entry.toObject()["port"].toInt() == p + 1) {
                const auto s = entry.toObject();
                description["role"] = s["type"];
                sensors[QString::number(p)] = s;
            }
        ports.append(description);
    }
    return QJsonObject{{"controller", "SPIKE"},
                       {"count", count},
                       {"model", r->config["spikeModel"].toString("Prime")},
                       {"firmware", r->config["spikeFirmware"].toString()},
                       {"sharedPorts", true},
                       {"motorPorts", motorPorts},
                       {"motorMaxVelocity", maxVelocity},
                       {"ports", ports},
                       {"sensors", sensors},
                       {"left", portIndex(r->config["leftPort"].toString())},
                       {"right", portIndex(r->config["rightPort"].toString())},
                       {"left_pair_sign", r->config["reverseLeft"].toBool() ? -1 : 1},
                       {"right_pair_sign", r->config["reverseRight"].toBool() ? -1 : 1},
                       {"wheel_diameter", r->config["wheelDiameter"].toDouble(56)},
                       {"displayWidth", 5},
                       {"displayHeight", 5}};
}

QJsonValue World::spikeCommand(int id, const QString &op, const QJsonArray &args, QString *error) {
    QString localError;
    if (!error)
        error = &localError;
    error->clear();
    auto r = findRobot(id);
    if (!r || r->config["platform"] != "ev3" || r->config["controller"] != "SPIKE") {
        fail(error, "Команда SPIKE требует контроллер SPIKE.");
        return {};
    }
    auto number = [&](int index, double lo, double hi,
                      double fallback = std::numeric_limits<double>::quiet_NaN()) {
        const auto value = arrayValue(args, index);
        if ((value.isNull() || value.isUndefined()) && std::isfinite(fallback))
            return fallback;
        if (!value.isDouble() || !std::isfinite(value.toDouble()) || value.toDouble() < lo ||
            value.toDouble() > hi) {
            fail(error, "Значение SPIKE вне допустимого диапазона.");
            return lo;
        }
        return value.toDouble();
    };
    auto integer = [&](int index, int lo, int hi, int fallback = std::numeric_limits<int>::min()) {
        const double value =
            number(index, lo, hi,
                   fallback == std::numeric_limits<int>::min() ? std::numeric_limits<double>::quiet_NaN()
                                                               : double(fallback));
        if (value != std::floor(value))
            fail(error, "Ожидается целое число SPIKE.");
        return int(value);
    };
    auto stopMode = [&](int index) {
        const auto mode = arrayValue(args, index).toString("brake");
        if (!QStringList{"coast", "brake", "hold", "continue", "smart_coast", "smart_brake"}.contains(mode))
            fail(error, "Неизвестный режим остановки SPIKE.");
        return mode;
    };
    auto commandStatus = [&](const Motor &m) {
        return QJsonObject{{"serial", double(m.operationSerial)},
                           {"busy", m.hasTarget || (m.stopAt >= 0 && m.stopAt > m_time + 1e-9)},
                           {"stalled", m.hasTarget && std::abs(m.actual) < .01 &&
                                           (r->mechanismBlocked || r->steeringBlocked)},
                           {"running", std::abs(m.actual) > .01},
                           {"relative_position", m.encoder},
                           {"velocity", m.actual}};
    };
    if (op == "system_time")
        return m_time;
    if (op == "device.id") {
        const int p = integer(0, 0, motorCapacity(r->config) - 1);
        if (!error->isEmpty())
            return {};
        for (const auto &entry : r->config["sensors"].toArray())
            if (entry.toObject()["port"].toInt() == p + 1) {
                const auto type = entry.toObject()["type"].toString();
                return type == "color"                           ? 61
                       : type == "ultrasonic" || type == "sonar" ? 62
                       : type == "touch"                         ? 63
                                                                 : 0;
            }
        if (!motorConnected(*r, p))
            return 0;
        return r->config["motorTypes"].toObject()[QString(QChar('A' + p))].toString() == "medium" ? 48 : 49;
    }
    if (op == "hub.light") {
        static constexpr int palette[]{0x000000, 0xff00ff, 0x8000ff, 0x0000ff, 0x0080ff, 0x00ffff,
                                       0x00ff00, 0xffff00, 0xff8000, 0xff0000, 0xffffff};
        const int which = integer(0, 0, 1), color = integer(1, -1, 10), brightness = integer(2, 0, 100, 100);
        if (!error->isEmpty())
            return {};
        r->spikeStatusWhich = which;
        r->spikeStatusColor = color < 0 ? 0 : palette[color];
        r->spikeStatusBrightness = brightness;
        return {};
    }
    if (op == "sensor.output") {
        const int p = integer(0, 0, motorCapacity(r->config) - 1);
        if (!error->isEmpty())
            return {};
        const auto s = sensor(*r, p + 1, QString(), error);
        if (s.isEmpty())
            return {};
        if (arrayValue(args, 1).toString() != "distance" ||
            !QStringList{"ultrasonic", "sonar"}.contains(s["type"].toString())) {
            fail(error, "Светодиоды доступны у датчика расстояния SPIKE.");
            return {};
        }
        const auto levels = arrayValue(args, 2).toArray();
        if (levels.size() != 4) {
            fail(error, "Нужны четыре яркости светодиодов SPIKE.");
            return {};
        }
        for (const auto &v : levels)
            if (!v.isDouble() || v.toInt() != v.toDouble() || v.toInt() < 0 || v.toInt() > 100) {
                fail(error, "Яркость SPIKE: целое число 0–100.");
                return {};
            }
        r->spikeSensorOutputs[QString::number(p)] = levels;
        return {};
    }
    if (op.startsWith("motor.")) {
        const int p = integer(0, 0, motorCapacity(r->config) - 1);
        if (!error->isEmpty())
            return {};
        auto &m = r->motors[p];
        const bool connected = motorConnected(*r, p);
        if (op == "motor.connected")
            return connected;
        if (!connected) {
            if (op == "motor.stop")
                return {};
            fail(error, "Порт SPIKE занят датчиком или мотор отключён.");
            return {};
        }
        if (op == "motor.status")
            return commandStatus(m);
        if (op == "motor.busy")
            return m.hasTarget || (m.stopAt >= 0 && m.stopAt > m_time + 1e-9);
        if (op == "motor.relative_position")
            return std::round(m.encoder);
        if (op == "motor.position") {
            double a = std::fmod(std::round(m.encoder + m.absoluteOffset) + 180, 360);
            if (a < 0)
                a += 360;
            return a - 180;
        }
        if (op == "motor.velocity")
            return std::round(m.actual);
        if (op == "motor.duty_cycle")
            return std::round(m.power);
        if (op == "motor.reset_relative_position") {
            const double target = number(1, -2147483647, 2147483647, 0);
            if (!error->isEmpty())
                return {};
            const double difference = m.encoder - target;
            m.absoluteOffset += difference;
            m.encoder = target;
            if (m.hasTarget)
                m.target -= difference;
            return {};
        }
        if (op == "motor.stop") {
            const auto mode = stopMode(1);
            if (!error->isEmpty())
                return {};
            m.completionStop = mode;
            m.acceleration = m.deceleration = 0;
            m.brake = mode != "coast" && mode != "smart_coast";
            m.power = m.speed = 0;
            m.hasTarget = false;
            m.stopAt = -1;
            if (m.brake)
                m.actual = 0;
            ++m.operationSerial;
            return commandStatus(m);
        }
        if (op == "motor.run" || op == "motor.run_for_time" || op == "motor.target" ||
            op == "motor.duty_cycle_set") {
            double target = m.encoder, velocity = 0, deadline = -1, acceleration = 0, deceleration = 0;
            QString completion = "brake";
            bool finite = false;
            if (op == "motor.run")
                velocity = number(1, -5000, 5000);
            else if (op == "motor.duty_cycle_set")
                velocity = number(1, -100, 100);
            else if (op == "motor.run_for_time") {
                const double milliseconds = number(1, 0, 2147483647);
                velocity = number(2, -5000, 5000);
                completion = stopMode(3);
                deadline = m_time + milliseconds / 1000;
            } else {
                const double value = number(1, -2147483647, 2147483647);
                velocity = number(2, -5000, 5000);
                const QString mode = arrayValue(args, 3).toString("relative");
                const int direction = integer(4, 0, 3, 0);
                completion = stopMode(5);
                finite = true;
                if (mode == "relative")
                    target = m.encoder + value;
                else if (mode == "relative_position")
                    target = value;
                else if (mode == "absolute") {
                    double absolute = std::fmod(m.encoder + m.absoluteOffset, 360);
                    if (absolute < 0)
                        absolute += 360;
                    double desired = std::fmod(value, 360);
                    if (desired < 0)
                        desired += 360;
                    double delta = std::remainder(desired - absolute, 360.);
                    if (direction == 1 && delta < 0)
                        delta += 360;
                    else if (direction == 2 && delta > 0)
                        delta -= 360;
                    else if (direction == 3)
                        delta = delta > 0 ? delta - 360 : delta + 360;
                    target = m.encoder + delta;
                } else {
                    fail(error, "Неизвестный режим позиции SPIKE.");
                    return {};
                }
                if (std::abs(target - m.encoder) > 1e-9 && velocity == 0) {
                    fail(error, "Для движения SPIKE задай ненулевую скорость.");
                    return {};
                }
                if (target != m.encoder)
                    velocity = std::copysign(std::abs(velocity), target - m.encoder);
                else
                    velocity = 0;
            }
            const int accelIndex = op == "motor.run"            ? 2
                                   : op == "motor.run_for_time" ? 4
                                   : op == "motor.target"       ? 6
                                                                : -1;
            const int decelIndex = op == "motor.run_for_time" ? 5 : op == "motor.target" ? 7 : -1;
            if (accelIndex >= 0 && !arrayValue(args, accelIndex).isNull() &&
                !arrayValue(args, accelIndex).isUndefined())
                acceleration = number(accelIndex, 1, 10000);
            if (decelIndex >= 0 && !arrayValue(args, decelIndex).isNull() &&
                !arrayValue(args, decelIndex).isUndefined())
                deceleration = number(decelIndex, 1, 10000);
            if (!error->isEmpty())
                return {};
            ++m.operationSerial;
            m.acceleration = acceleration;
            m.deceleration = deceleration;
            m.completionStop = completion;
            m.stopAt = deadline;
            m.hasTarget = finite && std::abs(target - m.encoder) > 1e-9;
            m.target = target;
            m.brake = completion != "coast" && completion != "smart_coast";
            m.regulated = op != "motor.duty_cycle_set";
            const auto name = QString(QChar('A' + p));
            const double maximum =
                r->config["motorTypes"].toObject()[name].toString() == "medium" ? 1110 : 1050;
            m.speed = velocity;
            m.power = m.regulated ? clamp(velocity / maximum * 100, -100, 100) : velocity;
            if ((finite && !m.hasTarget) || (deadline >= 0 && deadline <= m_time)) {
                m.stopAt = -1;
                if (completion != "continue") {
                    m.power = m.speed = 0;
                    if (m.brake)
                        m.actual = 0;
                }
            }
            r->sync.active = false;
            return commandStatus(m);
        }
        fail(error, "Неизвестная команда мотора SPIKE: " + op);
        return {};
    }
    if (op == "sensor.read") {
        const int p = integer(0, 0, motorCapacity(r->config) - 1);
        if (!error->isEmpty())
            return {};
        return spikeRead(*r, p, arrayValue(args, 1).toString(), arrayValue(args, 2).toString(), error);
    }
    if (op == "hub.button" || op == "hub.button_duration") {
        const int index = integer(0, 0, 1);
        if (!error->isEmpty())
            return {};
        const bool pressed = (r->buttons & (index == 0 ? 16 : 8)) != 0;
        if (op == "hub.button")
            return pressed;
        return pressed
                   ? std::max(1., std::round((m_time - std::max(0., r->spikeButtonPressedAt[index])) * 1000))
                   : 0.;
    }
    if (op == "hub.motion") {
        const auto mode = arrayValue(args, 0).toString();
        if (mode == "reset_yaw") {
            const double angle = number(1, -3600000, 3600000, 0);
            if (!error->isEmpty())
                return {};
            r->spikeYawZero = r->heading - angle / 10;
            return {};
        }
        if (mode == "yaw_face" || mode == "set_yaw_face") {
            if (args.size() == 1)
                return r->spikeYawFace;
            const int face = integer(1, 0, 5);
            if (!error->isEmpty())
                return {};
            r->spikeYawFace = face;
            return {};
        }
        if (mode == "heading")
            return r->heading - r->spikeYawZero;
        if (mode == "tilt_angles") {
            double yaw = std::fmod((r->heading - r->spikeYawZero) * 10 + 1800, 3600);
            if (yaw < 0)
                yaw += 3600;
            return QJsonArray{std::round(yaw - 1800), 0, 0};
        }
        if (mode == "angular_velocity")
            return QJsonArray{0, 0, std::round(r->angularVelocity * 10)};
        if (mode == "acceleration")
            return QJsonArray{std::round(r->spikeAcceleration.x() / 9.81 * 1000),
                              std::round(r->spikeAcceleration.y() / 9.81 * 1000), 1000};
        if (mode == "stable")
            return length(r->linearVelocity) < .1 && std::abs(r->angularVelocity) < .1;
        if (mode == "up_face")
            return 0;
        if (mode == "gesture")
            return 0;
        fail(error, "Неизвестная команда гироскопа SPIKE.");
        return {};
    }
    if (op == "hub.display") {
        const auto mode = arrayValue(args, 0).toString();
        if (r->spikeDisplay.size() != 25) {
            r->spikeDisplay = {};
            for (int n = 0; n < 25; ++n)
                r->spikeDisplay.append(0);
        }
        if (mode == "clear") {
            for (int n = 0; n < 25; ++n)
                r->spikeDisplay[n] = 0;
            r->spikeDisplayText.clear();
            return {};
        }
        if (mode == "matrix") {
            const auto pixels = arrayValue(args, 1).toArray();
            if (pixels.size() != 25) {
                fail(error, "Матрица SPIKE должна содержать 25 яркостей.");
                return {};
            }
            for (const auto &v : pixels)
                if (!v.isDouble() || !std::isfinite(v.toDouble()) || v.toInt() != v.toDouble() ||
                    v.toInt() < 0 || v.toInt() > 100) {
                    fail(error, "Яркость пикселя SPIKE: целое число 0–100.");
                    return {};
                }
            r->spikeDisplay = pixels;
            r->spikeDisplayText.clear();
            return {};
        }
        if (mode == "pixel" || mode == "get_pixel") {
            const int x = integer(1, 0, 4), y = integer(2, 0, 4);
            if (!error->isEmpty())
                return {};
            if (mode == "get_pixel")
                return r->spikeDisplay[y * 5 + x];
            const int brightness = integer(3, 0, 100);
            if (!error->isEmpty())
                return {};
            r->spikeDisplay[y * 5 + x] = brightness;
            r->spikeDisplayText.clear();
            return {};
        }
        if (mode == "orientation") {
            const int orientation = integer(1, 0, 3);
            if (!error->isEmpty())
                return {};
            r->spikeDisplayOrientation = orientation;
            return {};
        }
        if (mode == "status") {
            const int color = integer(1, 0, 0xffffff), brightness = integer(2, 0, 100, 100);
            if (!error->isEmpty())
                return {};
            r->spikeStatusColor = color;
            r->spikeStatusBrightness = brightness;
            return {};
        }
        if (mode == "text") {
            const auto text = arrayValue(args, 1).toString().left(128);
            const int brightness = integer(2, 0, 100, 100);
            if (!error->isEmpty())
                return {};
            r->spikeDisplayText = text;
            static const QMap<QChar, QString> glyphs{
                {'A', "01110 10001 11111 10001 10001"}, {'B', "11110 10001 11110 10001 11110"},
                {'C', "01111 10000 10000 10000 01111"}, {'D', "11110 10001 10001 10001 11110"},
                {'E', "11111 10000 11110 10000 11111"}, {'F', "11111 10000 11110 10000 10000"},
                {'G', "01111 10000 10111 10001 01111"}, {'H', "10001 10001 11111 10001 10001"},
                {'I', "11111 00100 00100 00100 11111"}, {'J', "00111 00010 00010 10010 01100"},
                {'K', "10001 10010 11100 10010 10001"}, {'L', "10000 10000 10000 10000 11111"},
                {'M', "10001 11011 10101 10001 10001"}, {'N', "10001 11001 10101 10011 10001"},
                {'O', "01110 10001 10001 10001 01110"}, {'P', "11110 10001 11110 10000 10000"},
                {'Q', "01110 10001 10101 10010 01101"}, {'R', "11110 10001 11110 10010 10001"},
                {'S', "01111 10000 01110 00001 11110"}, {'T', "11111 00100 00100 00100 00100"},
                {'U', "10001 10001 10001 10001 01110"}, {'V', "10001 10001 10001 01010 00100"},
                {'W', "10001 10001 10101 11011 10001"}, {'X', "10001 01010 00100 01010 10001"},
                {'Y', "10001 01010 00100 00100 00100"}, {'Z', "11111 00010 00100 01000 11111"},
                {'0', "01110 10011 10101 11001 01110"}, {'1', "00100 01100 00100 00100 01110"},
                {'2', "01110 10001 00010 00100 11111"}, {'3', "11110 00001 01110 00001 11110"},
                {'4', "10010 10010 11111 00010 00010"}, {'5', "11111 10000 11110 00001 11110"},
                {'6', "01110 10000 11110 10001 01110"}, {'7', "11111 00001 00010 00100 00100"},
                {'8', "01110 10001 01110 10001 01110"}, {'9', "01110 10001 01111 00001 01110"},
                {' ', "00000 00000 00000 00000 00000"}, {'-', "00000 00000 11111 00000 00000"},
                {'!', "00100 00100 00100 00000 00100"}, {'?', "01110 10001 00010 00000 00010"}};
            const auto rows =
                glyphs.value(text.isEmpty() ? QChar(' ') : text[0].toUpper(), glyphs.value('?')).split(' ');
            for (int y = 0; y < 5; ++y)
                for (int x = 0; x < 5; ++x)
                    r->spikeDisplay[y * 5 + x] = rows[y][x] == '1' ? brightness : 0;
            return {};
        }
        fail(error, "Неизвестная команда матрицы SPIKE.");
        return {};
    }
    if (op == "hub.sound") {
        const auto mode = arrayValue(args, 0).toString();
        if (mode == "volume") {
            const int volume = integer(1, 0, 100);
            if (!error->isEmpty())
                return {};
            r->soundVolume = volume;
            return {};
        }
        if (mode == "stop") {
            r->toneUntil = 0;
            emit soundStopped(id);
            return {};
        }
        if (mode == "beep") {
            const int frequency = integer(1, 0, 12000), milliseconds = integer(2, 0, 2147483647),
                      volume = integer(3, 0, 100, r->soundVolume);
            if (!error->isEmpty())
                return {};
            r->toneFrequency = frequency;
            r->toneVolume = volume;
            r->toneUntil = m_time + milliseconds / 1000.;
            r->soundPath.clear();
            ++r->soundSerial;
            if (!frequency || !milliseconds)
                emit soundStopped(id);
            else
                emit soundRequested(id, QString(), frequency, milliseconds, volume);
            return {};
        }
        fail(error, "Неизвестная команда звука SPIKE.");
        return {};
    }
    fail(error, "Неизвестная команда SPIKE: " + op);
    return {};
}

QJsonObject World::zmMetadata(int id) const {
    const auto r = findRobot(id);
    if (!r || !ZMRobotData::isZM(r->config))
        return {};
    QJsonObject sensors;
    for (const auto &entry : r->config["sensors"].toArray()) {
        const auto s = entry.toObject();
        sensors[QString::number(s["port"].toInt())] = QJsonArray{s["type"],
                                                                 s["x"].toDouble() / 10,
                                                                 s["y"].toDouble() / 10,
                                                                 s["angle"].toDouble(),
                                                                 s["heightModules"].toInt(1),
                                                                 s["direction"].toString("down")};
    }
    const auto c = r->config;
    const bool car = RobotGeometry::isCar(c);
    const QString model = car                               ? "Car"
                          : c["chassis"].toString() == "m6" ? "M6"
                                                            : c["controller"].toString("E6");
    return QJsonObject{
        {"count", ZMRobotData::motorCount(c)},
        {"sensor_count", ZMRobotData::sensorCount(c)},
        {"left", ZMRobotData::motorIndex(c["leftPort"]) + 1},
        {"right", ZMRobotData::motorIndex(c["rightPort"]) + 1},
        {"sensors", sensors},
        {"reversed", QJsonArray{c["reverseLeft"].toBool(), c["reverseRight"].toBool()}},
        {"left_mount_sign", ZMRobotData::sport(c) && !car && c["chassis"].toString() != "m6" ? -1 : 1},
        {"encoder_ratio", ZMRobotData::encoderRatio(c)},
        {"wheel_diameter", c["wheelDiameter"].toDouble(56) / 10},
        {"light_min", c["black"].toDouble(100)},
        {"light_max", c["white"].toDouble(1000)},
        {"controller", c.value("controller").toString("E6")},
        {"model", model}};
}

QJsonArray World::zmLineValues(const Robot &r, int port, QString *error) const {
    const auto s = sensor(r, port, "line", error);
    if (s.isEmpty())
        return {};
    static constexpr double offsets[]{-50, -25, -15, 0, 15, 25, 50};
    const double h = s["heightModules"].toInt(1), radius = 1.8 * h;
    const auto centre = sensorPosition(r, s);
    const auto side = rotate({0, 1}, r.heading + s["angle"].toDouble());
    QJsonArray result;
    for (double offset : offsets) {
        const auto p = centre + side * offset;
        double value = 0;
        bool fullyReflective = true;
        const QPointF samples[] = {{0, 0}, {-.7, 0}, {.7, 0}, {0, -.7}, {0, .7}};
        for (const auto &sample : samples) {
            const auto rgb = zmOpticalSample(p + sample * radius, fullyReflective);
            value += .2126 * rgb.red() + .7152 * rgb.green() + .0722 * rgb.blue();
        }
        value = value / 5 / 255 * 100;
        if (m_scene["realistic"].toBool() && !fullyReflective)
            value += sensorError(r, s) * (1 + 5 * robotWearLevel(r.config, m_scene));
        result.append(std::round(clamp(value, 0, 100)));
    }
    return result;
}

QJsonValue World::zmRead(const Robot &r, int port, const QString &kind, const QJsonValue &mode,
                         QString *error) const {
    const auto s = sensor(r, port, kind, error);
    if (s.isEmpty())
        return {};
    if (s["type"].toString() != kind) {
        fail(error, QString("На S%1 нужен датчик %2.").arg(port).arg(kind));
        return {};
    }
    const QString key = QString::number(port);
    const auto cfg = r.config;
    const auto settings = s["settings"].toObject();
    const double a = r.heading + s["angle"].toDouble();
    const bool realistic = m_scene["realistic"].toBool();
    const double wear = robotWearLevel(r.config, m_scene);
    const auto origin = sensorPosition(r, s);
    if (kind == "led")
        return r.zmDevices["lamps"].toObject()[key];
    if (kind == "gyro")
        return (r.heading - r.zmDevices["gyroZero"].toObject()[key].toDouble()) * 10;
    if (kind == "line")
        return zmLineValues(r, port, error);
    if (kind == "eye") {
        // Receive only a facing smart-eye transmitter within its 120 cm optical link.
        double nearest = 1200;
        bool received = false;
        QJsonValue code = 0;
        for (const auto &other : m_robots) {
            if (other.config["id"] == r.config["id"])
                continue;
            for (const auto &entry : other.config["sensors"].toArray()) {
                const auto q = entry.toObject();
                const auto tx = other.zmDevices["eyeTx"].toObject();
                const auto pk = QString::number(q["port"].toInt());
                if (q["type"] != "eye" || !tx.contains(pk))
                    continue;
                const auto target = sensorPosition(other, q);
                const auto delta = target - origin;
                const double d = length(delta);
                const double bearing = degrees(std::atan2(delta.y(), delta.x()));
                auto angleDistance = [](double x, double y) { return std::abs(std::remainder(x - y, 360.)); };
                if (d > nearest || angleDistance(a, bearing) > 45 ||
                    angleDistance(other.heading + q["angle"].toDouble(), bearing + 180) > 45)
                    continue;
                if (castRay(r, s, bearing, d, other.config["id"].toInt()).distance + .1 < d)
                    continue;
                nearest = d;
                code = tx[pk];
                received = true;
            }
        }
        return QJsonObject{{"code", code}, {"distance", received ? std::round(nearest) / 10 : 0}};
    }
    if (kind == "touch") {
        auto probe = s;
        const auto shift = rotate({17, 0}, s["angle"].toDouble());
        for (double side : {-6., 0., 6.}) {
            const auto off = shift + rotate({0, side}, s["angle"].toDouble());
            probe["x"] = s["x"].toDouble() + off.x();
            probe["y"] = s["y"].toDouble() + off.y();
            if (castRay(r, probe, a, 3.5).distance < 3.5)
                return 1;
        }
        return 0;
    }
    if (kind == "ir") {
        double d = castRay(r, s, a, 800).distance / 10;
        if (realistic)
            d = clamp(d + sensorError(r, s) * (.3 + d * .015), 0, 80);
        return std::round(d * 10) / 10;
    }
    if (kind == "laser" || kind == "sonar") {
        if (kind == "laser" && !mode.isNull() && !mode.isUndefined() && mode.toInt() != 1 &&
            mode.toInt() != 2) {
            fail(error, "Режим лазера должен быть 1 или 2.");
            return {};
        }
        const double limit = kind == "sonar" ? 2500 : mode.toInt() == 2 ? 4000 : 2000;
        double found = limit;
        bool blind = false;
        const QVector<double> offsets =
            kind == "laser" ? QVector<double>{0} : QVector<double>{-15, -7.5, 0, 7.5, 15};
        for (double offset : offsets) {
            const auto hit = castRay(r, s, a + offset, limit);
            if (!hit.hit)
                continue;
            if (hit.distance < (kind == "laser" ? 10 : 30))
                blind = true;
            if (kind == "sonar" && (hit.incidence < (realistic ? .96 + .015 * wear : .94) ||
                                    (realistic && hit.distance > limit * hit.incidence * hit.incidence)))
                continue;
            found = std::min(found, hit.distance);
        }
        if (blind) {
            const quint32 seed =
                qHash(QString("%1:%2:%3:blind").arg(cfg["id"].toInt()).arg(port).arg(qint64(m_time / .05)));
            found = double(seed) / std::numeric_limits<quint32>::max() * limit;
        } else if (realistic && found < limit) {
            const double absolute = kind == "laser" ? 1 + 5 * wear : 4 + 15 * wear,
                         relative = kind == "laser" ? .002 + .02 * wear : .005 + .035 * wear;
            found = clamp(found + sensorError(r, s) * (absolute + relative * found), 0, limit);
        }
        return std::round(found / (kind == "laser" ? 1 : 10));
    }
    if (kind == "light" || kind == "color") {
        int height = s["heightModules"].toInt(1);
        const bool forward = s["direction"] == "forward";
        if (kind == "light" && !r.zmDevices["lightLeds"].toObject()[key].toBool(true))
            return 0;
        QColor target;
        bool hasTarget = false;
        if (forward) {
            const auto hit = castRay(r, s, a, 80);
            hasTarget = hit.hit && hit.distance <= 60 && hit.incidence >= .15;
            if (hasTarget) {
                const double gain =
                    std::max(.08, 1 - std::pow(hit.distance / 80, 2)) * std::max(.2, hit.incidence);
                target = QColor::fromRgbF(hit.color.redF() * gain, hit.color.greenF() * gain,
                                          hit.color.blueF() * gain);
            }
            height = 1;
        }
        if (kind == "color" && forward && !hasTarget)
            return 0;
        double red = 0, green = 0, blue = 0;
        int count = 0;
        bool fullyReflective = !forward;
        if (forward) {
            red = hasTarget ? target.red() : 0;
            green = hasTarget ? target.green() : 0;
            blue = hasTarget ? target.blue() : 0;
            count = 1;
        } else if (kind == "light") {
            // Same sampling disk as the 3D light sensor, in millimetres.
            const double radius = 2.5 + .12 * SensorGeometry::heightMm(s);
            for (int i = -2; i <= 2; ++i)
                for (int j = -2; j <= 2; ++j)
                    if (i * i + j * j <= 4) {
                        const auto rgb = zmOpticalSample(origin + QPointF(i, j) * (radius / 2), fullyReflective);
                        red += rgb.red();
                        green += rgb.green();
                        blue += rgb.blue();
                        ++count;
                    }
        } else
            for (int i : {-2, 0, 2})
                for (int j : {-2, 0, 2}) {
                    const auto rgb = zmOpticalSample(origin + QPointF(i * height * 5, j * height * 5), fullyReflective);
                    red += rgb.red();
                    green += rgb.green();
                    blue += rgb.blue();
                    ++count;
                }
        red /= count;
        green /= count;
        blue /= count;
        const double mean = .2126 * red + .7152 * green + .0722 * blue;
        if (kind == "light") {
            static constexpr double white[]{4000, 3200, 2400, 1600, 800};
            double value = white[height - 1] * mean / 255;
            if (realistic && !fullyReflective)
                value += white[height - 1] * (.008 + .085 * wear) * sensorError(r, s);
            return std::round(clamp(value, 0, white[height - 1]));
        }
        if (realistic && !fullyReflective) {
            const double amplitude = 2 + 20 * wear;
            red = clamp(red + amplitude * sensorError(r, s), 0, 255);
            green = clamp(green + amplitude * sensorError(r, s), 0, 255);
            blue = clamp(blue + amplitude * sensorError(r, s), 0, 255);
        }
        const QColor rgb = QColor::fromRgbF(red / 255, green / 255, blue / 255);
        double hue = std::max(0., double(rgb.hslHueF())) * 360, saturation = rgb.hslSaturationF(),
               lightness = rgb.lightnessF();
        const int m = mode.isNull() || mode.isUndefined() ? 4 : mode.toInt();
        if (m == 4) {
            const bool neutral =
                saturation < .20 ||
                (realistic && std::max({red, green, blue}) - std::min({red, green, blue}) < 35);
            const QString color = lightness < .22              ? "black"
                                  : neutral && lightness > .65 ? "white"
                                  : neutral                    ? "unknown"
                                  : hue < 25 || hue >= 345     ? "red"
                                  : hue < 72                   ? "yellow"
                                  : hue < 165                  ? "green"
                                  : hue < 285                  ? "blue"
                                                               : "unknown";
            const QJsonObject defaults{{"black", 1}, {"white", 6}, {"red", 5},
                                       {"green", 2}, {"blue", 3},  {"yellow", 4}};
            const auto colors =
                settings.contains("colorIds") ? settings["colorIds"].toObject() : cfg["colors"].toObject();
            return colors.contains(color) ? colors[color] : QJsonValue(defaults.value(color).toInt());
        }
        switch (m) {
        case 1:
            return std::round(green);
        case 2:
            return std::round(red);
        case 3:
            return std::round(blue);
        case 9:
            return std::round(settings["blackLevel"].toDouble(cfg["black"].toDouble(100)) +
                              (settings["whiteLevel"].toDouble(cfg["white"].toDouble(1000)) -
                               settings["blackLevel"].toDouble(cfg["black"].toDouble(100))) *
                                  mean / 255);
        case 15:
            return std::round(hue);
        case 16:
            return std::round(saturation * 100);
        case 17:
            return std::round(lightness * 100);
        default:
            fail(error, "Неизвестный режим датчика цвета.");
            return {};
        }
    }
    if (kind == "sound" || kind == "nfc" || kind == "rf" || kind == "iot" || kind == "ai_camera")
        return settings.contains("simulationValue") ? settings["simulationValue"]
                                                    : QJsonValue(s["value"].toDouble());
    fail(error, "Неизвестный тип датчика ZMROBO.");
    return {};
}

QJsonValue World::zmDevice(Robot &r, const QString &op, const QJsonArray &args, QString *error) {
    auto number = [&](int index, double lo, double hi) {
        const auto v = arrayValue(args, index);
        if (!v.isDouble() || !std::isfinite(v.toDouble()) || v.toDouble() < lo || v.toDouble() > hi) {
            fail(error, "Значение вне допустимого диапазона.");
            return lo;
        }
        return v.toDouble();
    };
    auto integer = [&](int index, int lo, int hi) {
        const double v = number(index, lo, hi);
        if (v != std::floor(v))
            fail(error, "Ожидается целое число.");
        return int(v);
    };
    auto require = [&](int port, const QString &kind) { return !sensor(r, port, kind, error).isEmpty(); };
    auto put = [&](const char *map, const QString &key, const QJsonValue &value) {
        auto obj = r.zmDevices[map].toObject();
        obj[key] = value;
        r.zmDevices[map] = obj;
    };
    const int port = arrayValue(args, 0).toInt();
    const QString key = QString::number(port);
    if (QStringList{"gyro_reset", "gyro", "line_read", "line_state", "line_group", "line_threshold",
                    "line_colors", "line_auto", "eye_colors", "eye_mode", "eye_send", "eye_receive",
                    "eye_distance"}
            .contains(op)) {
        if (!arrayValue(args, 0).isDouble() || arrayValue(args, 0).toDouble() != port || port < 1 ||
            port > ZMRobotData::sensorCount(r.config)) {
            fail(error, "Некорректный номер порта устройства.");
            return {};
        }
    }
    if (op == "button") {
        static constexpr int masks[]{16, 8, 2, 1, 4, 32};
        const int index = integer(0, 0, 5);
        return (r.buttons & masks[index]) ? 1 : 0;
    }
    if (op == "voltage") {
        const auto c = r.config["controller"].toString();
        return c == "E7" ? 8.4 : c == "M5" || c == "C6" ? 3.7 : 7.4;
    }
    if (op == "controller_info")
        return zmMetadata(r.config["id"].toInt());
    if (op == "gyro_reset") {
        if (!require(port, "gyro"))
            return {};
        integer(1, 1, 2);
        if (error && !error->isEmpty())
            return {};
        put("gyroZero", key, r.heading);
        return {};
    }
    if (op == "gyro") {
        if (!require(port, "gyro"))
            return {};
        const int mode = integer(1, 1, 9);
        const double yaw = (r.heading - r.zmDevices["gyroZero"].toObject()[key].toDouble()) * 10;
        const double bias = m_scene["realistic"].toBool() ? sensorError(r, sensor(r, port, "gyro", error)) *
                                                                (.4 + 2 * robotWearLevel(r.config, m_scene))
                                                          : 0;
        const double values[]{0,    0, yaw, r.zmAcceleration.x(),    r.zmAcceleration.y(),
                              9.81, 0, 0,   r.angularVelocity + bias};
        return values[mode - 1];
    }
    if (op == "line_read" || op == "line_state" || op == "line_group") {
        const auto values = zmLineValues(r, port, error);
        if (values.size() != 7)
            return {};
        QJsonArray states;
        const double threshold = r.zmDevices["lineThresholds"].toObject()[key].toDouble(50);
        for (const auto &v : values)
            states.append(v.toDouble() < threshold ? 1 : 0);
        if (op == "line_read" || op == "line_state") {
            const int index = integer(1, 1, 7) - 1;
            return op == "line_read" ? values[index] : states[index];
        }
        const int mode = integer(1, 1, 11);
        auto any = [&](int begin, int end) {
            for (int i = begin; i < end; ++i)
                if (states[i].toInt())
                    return 1;
            return 0;
        };
        return mode == 1   ? (states[0].toInt() || states[6].toInt() ? 1 : 0)
               : mode == 2 ? any(0, 3)
               : mode == 3 ? any(4, 7)
               : mode == 4 ? states[3].toInt()
                           : states[mode - 5].toInt();
    }
    if (op == "line_threshold") {
        if (!require(port, "line"))
            return {};
        const auto v = number(1, 0, 100);
        if (error && !error->isEmpty())
            return {};
        put("lineThresholds", key, v);
        return {};
    }
    if (op == "line_colors" || op == "eye_colors") {
        const bool line = op == "line_colors";
        if (!require(port, line ? "line" : "eye"))
            return {};
        const auto colors = arrayValue(args, 1).toArray();
        if (colors.size() != (line ? 7 : 8)) {
            fail(error, line ? "Нужно семь цветов." : "Нужно восемь цветов.");
            return {};
        }
        for (const auto &v : colors)
            if (!v.isDouble() || v.toDouble() != v.toInt() || v.toInt() < 0 ||
                v.toInt() > (line ? 7 : 0xffffff)) {
                fail(error, "Некорректный цвет.");
                return {};
            }
        put(line ? "lineColors" : "eyeColors", key, colors);
        if (!line)
            put("eyeModes", key, 0);
        return {};
    }
    if (op == "line_auto") {
        if (!require(port, "line"))
            return {};
        const double speed = number(1, -100, 100);
        if (error && !error->isEmpty())
            return {};
        const QString color = arrayValue(args, 2).toString();
        if (color != "black" && color != "white") {
            fail(error, "Цвет линии: black или white.");
            return {};
        }
        if (ZMRobotData::motorIndex(r.config["leftPort"]) < 0 || ZMRobotData::motorIndex(r.config["rightPort"]) < 0) {
            fail(error, "Назначь левое и правое колесо для движения по линии.");
            return {};
        }
        r.zmDevices["lineFollow"] = QJsonObject{{"port", port}, {"speed", speed}, {"color", color}};
        return {};
    }
    if (op == "line_off") {
        r.zmDevices.remove("lineFollow");
        return {};
    }
    if (op == "eye_mode") {
        if (!require(port, "eye"))
            return {};
        const int mode = integer(1, 1, 9), color = integer(2, 0, 0xffffff);
        if (error && !error->isEmpty())
            return {};
        put("eyeModes", key, mode);
        put("eyeColor", key, color);
        return {};
    }
    if (op == "eye_send") {
        if (!require(port, "eye"))
            return {};
        const int code = integer(1, 0, 65535);
        if (error && !error->isEmpty())
            return {};
        put("eyeTx", key, code);
        return {};
    }
    if (op == "eye_receive" || op == "eye_distance") {
        const auto value = zmRead(r, port, "eye", QJsonValue(), error).toObject();
        return value[op == "eye_receive" ? "code" : "distance"];
    }
    if (op == "sound") {
        const QString channel = arrayValue(args, 0).toString();
        if (!QStringList{"beep", "mp3", "tone", "preset"}.contains(channel)) {
            fail(error, "Неизвестный источник звука.");
            return {};
        }
        auto channels = r.zmDevices["soundChannels"].toObject();
        const auto duration = arrayValue(args, 1);
        if (duration.isDouble() && duration.toDouble() == 0) {
            channels.remove(channel);
            emit soundStopped(r.config["id"].toInt());
        } else {
            const double seconds = duration.isNull() ? 3600 : number(1, 0, 3600);
            channels[channel] = duration.isNull() ? QJsonValue() : QJsonValue(m_time + seconds);
            emit soundRequested(r.config["id"].toInt(), QString(), channel == "beep" ? 1000 : 440,
                                int(seconds * 1000), r.zmDevices["volume"].toInt(20) * 100 / 28);
        }
        r.zmDevices["soundChannels"] = channels;
        return {};
    }
    if (op == "volume") {
        const int volume = integer(0, 0, 28);
        if (error && !error->isEmpty())
            return {};
        r.zmDevices["volume"] = volume;
        return {};
    }
    fail(error, "Неизвестная команда устройства: " + op);
    return {};
}

QJsonValue World::zmCommand(int id, const QString &op, const QJsonArray &args, QString *error) {
    QString localError;
    if (!error)
        error = &localError;
    error->clear();
    auto r = findRobot(id);
    if (!r || !ZMRobotData::isZM(r->config)) {
        fail(error, "Команда ZMROBO требует робота ZMROBO.");
        return {};
    }
    auto number = [&](int index, double lo, double hi) {
        const auto v = arrayValue(args, index);
        if (!v.isDouble() || !std::isfinite(v.toDouble()) || v.toDouble() < lo || v.toDouble() > hi) {
            fail(error, "Значение вне допустимого диапазона.");
            return lo;
        }
        return v.toDouble();
    };
    auto port = [&](int index, int maximum) {
        const double v = number(index, 1, maximum);
        if (v != std::floor(v))
            fail(error, "Ожидается целый номер порта.");
        return int(v);
    };
    if (op == "system_time")
        return m_time;
    if (op == "motor") {
        const int p = port(0, ZMRobotData::motorCount(r->config)) - 1;
        const double speed = number(1, -1e300, 1e300);
        if (!error->isEmpty())
            return {};
        if (!motorConnected(*r, p)) {
            // Stop-all iterates the controller's shared connectors too. A zero
            // power request must not turn a connected sensor into a motor.
            if (speed == 0) {
                auto &motor = r->motors[p];
                motor.power = motor.speed = motor.actual = 0;
                motor.hasTarget = false;
                return {};
            }
            fail(error, "Этот порт занят датчиком или мотор отключён.");
            return {};
        }
        auto &m = r->motors[p];
        m.power = clamp(speed, -100, 100);
        m.regulated = false;
        m.hasTarget = false;
        r->zmDevices.remove("lineFollow");
        return {};
    }
    // One read before loading C++ global initializers. Later GetData calls stay live.
    if (op == "initial_cells") return r->zmCells;
    if (op == "contains" || op == "get" || op == "get_default" || op == "set") {
        const QString name = arrayValue(args, 0).toString();
        const bool cells = name == "cells", targets = name == "targets";
        if (!cells && !targets && name != "encoders") {
            fail(error, "Неизвестная память робота.");
            return {};
        }
        const int p = port(1, cells ? ZMRobotData::MemoryCellCount : ZMRobotData::motorCount(r->config));
        if (!error->isEmpty())
            return {};
        const QString key = QString::number(p);
        auto &m = r->motors[cells ? 0 : p - 1];
        const bool present = cells ? r->zmCells.contains(key) : targets ? m.hasTarget : true;
        if (op == "contains")
            return present;
        if (op == "get" || op == "get_default") {
            if (!present) {
                if (op == "get_default")
                    return arrayValue(args, 2);
                fail(error, "Ячейка не содержит значения.");
                return {};
            }
            return cells ? r->zmCells[key] : QJsonValue(targets ? m.target : m.encoder);
        }
        const double value = number(2, -1e12, 1e12);
        if (!error->isEmpty())
            return {};
        if (cells)
            r->zmCells[key] = value;
        else if (targets) {
            m.target = value;
            m.hasTarget = true;
        } else
            m.encoder = value;
        return {};
    }
    if (op == "read") {
        const int p = port(0, ZMRobotData::sensorCount(r->config));
        if (!error->isEmpty())
            return {};
        return zmRead(*r, p, arrayValue(args, 1).toString(), arrayValue(args, 2), error);
    }
    if (op == "device") {
        if (args.isEmpty()) {
            fail(error, "Не задана команда устройства.");
            return {};
        }
        auto rest = args;
        rest.removeFirst();
        return zmDevice(*r, args[0].toString(), rest, error);
    }
    if (op == "set_bluetooth") {
        const double value = number(0, -1e300, 1e300);
        if (!error->isEmpty())
            return {};
        r->zmBluetoothSent = value;
        if (auto peer = findRobot(r->peer)) {
            peer->zmBluetoothReceived = value;
            auto &queue = peer->mailboxes["zmrobo"];
            if (queue.size() >= 256)
                queue.dequeue();
            queue.enqueue({"number", QString::number(value, 'g', 17)});
        }
        return {};
    }
    if (op == "get_bluetooth")
        return r->zmBluetoothReceived;
    if (op == "set_lamp" || op == "set_light_led" || op == "light_threshold") {
        const int p = port(0, ZMRobotData::sensorCount(r->config));
        if (!error->isEmpty())
            return {};
        const auto s = sensor(*r, p, QString(), error);
        if (s.isEmpty())
            return {};
        const auto type = s["type"].toString();
        const QString key = QString::number(p);
        if (op == "set_lamp") {
            if (type != "led") {
                fail(error, "На этом порту не установлен светодиод.");
                return {};
            }
            const double color = number(1, 0, 7);
            if (!error->isEmpty() || color != std::floor(color)) {
                fail(error, "Цвет светодиода должен быть целым 0–7.");
                return {};
            }
            auto lamps = r->zmDevices["lamps"].toObject();
            lamps[key] = int(color);
            r->zmDevices["lamps"] = lamps;
            return {};
        }
        if (type != "light" && type != "color" && type != "line") {
            fail(error, "На порту нужен датчик света, цвета или линии.");
            return {};
        }
        if (op == "light_threshold") {
            static constexpr double white[]{4000, 3200, 2400, 1600, 800};
            return white[s["heightModules"].toInt(1) - 1] / 2;
        }
        auto leds = r->zmDevices["lightLeds"].toObject();
        leds[key] = arrayValue(args, 1).toVariant().toBool();
        r->zmDevices["lightLeds"] = leds;
        return {};
    }
    fail(error, "Неизвестная команда ZMROBO: " + op);
    return {};
}

void World::step(double seconds) {
    if (!std::isfinite(seconds) || seconds <= 0)
        return;
    double remaining = std::min(seconds, 1.0);
    while (remaining > 1e-9) {
        const double dt = std::min(.01, remaining);
        integrate(dt);
        remaining -= dt;
    }
    updateTask();
    emit advanced();
}

void World::integrate(double dt) {
    const bool realistic = m_scene["realistic"].toBool();
    for (auto &r : m_robots) {
        const double wear = robotWearLevel(r.config, m_scene);
        sampleInputs(r);
        const bool zm = ZMRobotData::isZM(r.config);
        const bool car = RobotGeometry::isCar(r.config);
        const double encoderRatio = zm ? ZMRobotData::encoderRatio(r.config) : 1;
        const int zmLeft = zm ? ZMRobotData::motorIndex(r.config["leftPort"]) : -1;
        const int zmRight = zm ? ZMRobotData::motorIndex(r.config["rightPort"]) : -1;
        const bool e6Differential = zm && !car && r.config["controller"] == "E6";
        if (zmLeft >= 0 && zmRight >= 0 && r.zmDevices.contains("lineFollow")) {
            const auto follow = r.zmDevices["lineFollow"].toObject();
            QString error;
            const auto values = zmLineValues(r, follow["port"].toInt(), &error);
            static constexpr double offsets[]{-5, -2.5, -1.5, 0, 1.5, 2.5, 5};
            if (values.size() == 7) {
                double total = 0, weighted = 0;
                for (int n = 0; n < 7; ++n) {
                    const double weight =
                        follow["color"] == "black" ? 100 - values[n].toDouble() : values[n].toDouble();
                    total += weight;
                    weighted += offsets[n] * weight;
                }
                const double speed = follow["speed"].toDouble();
                const double turn = clamp((total > 1e-6 ? weighted / total : 0) * std::abs(speed) * .35,
                                          -std::abs(speed), std::abs(speed));
                r.motors[zmLeft].power =
                    clamp(speed + turn, -100, 100) *
                    (ZMRobotData::sport(r.config) && r.config["chassis"] != "m6" ? -1 : 1) *
                    (r.config["reverseLeft"].toBool() ? -1 : 1);
                r.motors[zmRight].power =
                    clamp(speed - turn, -100, 100) * (r.config["reverseRight"].toBool() ? -1 : 1);
            }
        }
        if (r.sync.active) {
            auto &sync = r.sync;
            auto &a = r.motors[sync.first];
            auto &b = r.motors[sync.second];
            double fa = sync.fa * (a.reversed ? -1 : 1), fb = sync.fb * (b.reversed ? -1 : 1);
            const double error = (a.encoder - sync.startA) * fb - (b.encoder - sync.startB) * fa;
            const double correction = clamp(error * 8, -200, 200), den = std::max(.1, fa * fa + fb * fb);
            a.speed = sync.finite && !a.hasTarget ? 0 : sync.base * fa - correction * fb / den;
            b.speed = sync.finite && !b.hasTarget ? 0 : sync.base * fb + correction * fa / den;
            if ((a.stopAt >= 0 && m_time >= a.stopAt) || (b.stopAt >= 0 && m_time >= b.stopAt) ||
                (sync.finite && !a.hasTarget && !b.hasTarget)) {
                a.power = a.speed = b.power = b.speed = 0;
                a.hasTarget = b.hasTarget = false;
                a.stopAt = b.stopAt = -1;
                sync.active = false;
            }
        }
        const QPointF previousPosition = r.position;
        const double previousHeading = r.heading;
        std::array<double, 12> delta{};
        const auto previousMotors = r.motors;
        auto acceptActuator = [&](int port, double requested, double accepted) {
            auto &motor = r.motors[port];
            motor.encoder += accepted - requested;
            delta[port] = accepted;
            if (std::abs(accepted - requested) > 1e-8) {
                motor.actual = 0;
                if (previousMotors[port].hasTarget) {
                    motor.hasTarget = true;
                    motor.target = previousMotors[port].target;
                    motor.power = previousMotors[port].power;
                    motor.speed = previousMotors[port].speed;
                }
            }
        };
        const int id = r.config["id"].toInt();
        for (int p = 0; p < motorCapacity(r.config); ++p) {
            auto &m = r.motors[p];
            if (!motorConnected(r, p)) {
                m = {};
                continue;
            }
            const bool spike = r.config["controller"] == "SPIKE";
            if (m.stopAt >= 0 && m_time >= m.stopAt) {
                if (!spike || m.completionStop != "continue")
                    m.power = m.speed = 0;
                m.hasTarget = false;
                m.stopAt = -1;
            }
            const bool timedCompletion = spike && m.stopAt >= 0 && m.stopAt <= m_time + dt + 1e-9;
            const double motorDt =
                timedCompletion && m.completionStop != "continue" ? clamp(m.stopAt - m_time, 0, dt) : dt;
            const QString port(QChar('A' + p));
            const auto types = r.config["motorTypes"].toObject();
            const double maxSpeed = UnoRobotGeometry::matches(r.config) ? UnoRobotGeometry::motorRpm * 6 :
                                    zm ? ZMRobotData::nominalRpm(r.config) * 6 * encoderRatio
                                    : VexIQ::matches(r.config) ? 600.
                                    : types[port].toString() == "medium" ? (spike ? 1110 : 1500)
                                                                         : 1050;
            double target = m.regulated ? clamp(m.speed, -maxSpeed, maxSpeed) : m.power * maxSpeed / 100;
            if (realistic && !zm)
                target *= 1 + (.008 + .07 * wear) * std::sin(id * 7 + p * 2.3 + 1);
            const bool customRamp = spike && (m.acceleration > 0 || m.deceleration > 0);
            if (customRamp && m.hasTarget && m.brake && m.completionStop != "continue") {
                const double braking = m.deceleration > 0 ? m.deceleration : m.acceleration;
                target = std::copysign(
                    std::min(std::abs(target), std::sqrt(2 * braking * std::abs(m.target - m.encoder))),
                    target);
            }
            if (customRamp && m.stopAt >= 0 && m.brake && m.completionStop != "continue") {
                const double braking = m.deceleration > 0 ? m.deceleration : m.acceleration;
                const double remaining = std::max(0., m.stopAt - m_time - motorDt);
                target = std::copysign(std::min(std::abs(target), braking * remaining), target);
            }
            const double previousActual = m.actual;
            const double rate = (target == 0 && m.brake) ? 100 : realistic ? 14 : 40;
            if (customRamp) {
                const bool slowing = std::abs(target) < std::abs(m.actual) || (target * m.actual < 0);
                const double acceleration = slowing ? (m.deceleration > 0 ? m.deceleration : m.acceleration)
                                                    : (m.acceleration > 0 ? m.acceleration : m.deceleration);
                m.actual += clamp(target - m.actual, -acceleration * motorDt, acceleration * motorDt);
            } else if (zm && !realistic)
                m.actual = target;
            else
                m.actual +=
                    (target - m.actual) * (1 - std::exp(-(zm ? 1 / (.025 + .15 * wear) : rate) * motorDt));
            double effective = m.actual;
            if (zm && realistic) {
                const double phase = (id + 1) * 1.731 + (p + 1) * 2.391;
                // A matched drive pair has less speed variation than two unrelated motors.
                const bool driveWheel = e6Differential && (p == zmLeft || p == zmRight);
                const double spread = driveWheel ? .002 + .012 * wear : .01 + .11 * wear;
                const double ripple = driveWheel ? .001 + .006 * wear : .003 + .037 * wear;
                const double gain = 1 + std::sin(phase * 4.327) * spread;
                effective *= gain + ripple * std::sin(m_time * 11 + phase);
            }
            delta[p] = customRamp ? (previousActual + m.actual) / 2 * motorDt : effective * motorDt;
            if (m.hasTarget && ((m.target - m.encoder) * delta[p] >= 0) &&
                std::abs(delta[p]) >= std::abs(m.target - m.encoder)) {
                delta[p] = m.target - m.encoder;
                m.encoder = m.target;
                m.hasTarget = false;
                if (!spike || m.completionStop != "continue") {
                    m.power = 0;
                    m.speed = 0;
                    if (m.brake)
                        m.actual = 0;
                }
            } else
                m.encoder += delta[p];
            if (timedCompletion) {
                m.stopAt = -1;
                if (m.completionStop != "continue") {
                    m.power = m.speed = 0;
                    if (m.brake)
                        m.actual = 0;
                }
            }
        }
        const auto mechanism = r.config["mechanism"].toObject();
        const auto mechanismKind = mechanism["type"].toString();
        if (UnoRobotGeometry::matches(r.config)) {
            stepArduinoMechanisms(r, dt);
        } else if (mechanismKind == "gripper" || mechanismKind == "kicker") {
            const int mp =
                zm ? ZMRobotData::motorIndex(mechanism["port"]) : portIndex(mechanism["port"].toString("A"));
            if (mp >= 0) {
                const double requested = delta[mp],
                             accepted = actuateMechanism(r, requested / encoderRatio, dt) * encoderRatio;
                acceptActuator(mp, requested, accepted);
            }
        }
        const auto beforeMotionProps = m_props;
        double tractionVelocity = 0;
        if (car) {
            const auto d = RobotGeometry::drive(r.config);
            const int traction =
                zm ? ZMRobotData::motorIndex(d["tractionPort"]) : portIndex(d["tractionPort"].toString("B"));
            const int steering =
                zm ? ZMRobotData::motorIndex(d["steeringPort"]) : portIndex(d["steeringPort"].toString("A"));
            if (steering >= 0) {
                const double requested = delta[steering];
                const double accepted = steerCar(r, requested / encoderRatio) * encoderRatio;
                acceptActuator(steering, requested, accepted);
            }
            const double mmPerDeg =
                r.config["wheelDiameter"].toDouble(d["wheelDiameter"].toDouble(56)) * pi / 360;
            const QString tractionName(QChar('A' + traction));
            const bool reverseTraction = !r.config["motorReverse"].toObject().contains(tractionName) &&
                                         d["reverseTraction"].toBool(r.config["reverseLeft"].toBool());
            const double drive = traction < 0 ? 0 : delta[traction] / encoderRatio * mmPerDeg / dt /
                                 d["tractionRatio"].toDouble(1) * (reverseTraction ? -1 : 1);
            tractionVelocity = drive;
            double curvature = std::tan(radians(r.steeringAngle)) / RobotGeometry::wheelBase(r.config);
            const double track = d["rearTrack"].toDouble(134.456);
            const bool differential = d["differential"].toBool(true);
            const double scrub = differential ? 0 : std::abs(curvature) * track;
            const double desired = drive / (1 + 2 * scrub);
            const double acceleration = std::abs(desired) < std::abs(r.carSpeed)
                                            ? d["braking"].toDouble(2000)
                                            : d["acceleration"].toDouble(1000);
            r.carSpeed += clamp(desired - r.carSpeed, -acceleration * dt, acceleration * dt);
            curvature /= 1 + 1.7 * std::abs(r.carSpeed) / 450 * scrub;
            const double limit = d["lateralAcceleration"].toDouble(1600) / std::max(std::abs(r.carSpeed), 1.);
            const double targetYaw = clamp(r.carSpeed * curvature, -limit, limit);
            r.carYaw += (targetYaw - r.carYaw) * (1 - std::exp(-dt / .08));
            if (std::abs(r.carSpeed) < .05 && std::abs(desired) < .05)
                r.carSpeed = r.carYaw = 0;
            moveCar(r, r.carSpeed * dt, degrees(r.carYaw * dt));
            r.angularVelocity = (r.heading - previousHeading) / dt;
            if (r.blocked)
                r.carSpeed = r.carYaw = 0;
        } else if (zm) {
            const double mmPerDeg = r.config["wheelDiameter"].toDouble(56) * pi / 360;
            const double mount = ZMRobotData::sport(r.config) && r.config["chassis"] != "m6" ? -1 : 1;
            const double dl = (zmLeft < 0 ? 0 : delta[zmLeft]) / encoderRatio * mmPerDeg * mount *
                              (r.config["reverseLeft"].toBool() ? -1 : 1),
                         dr = (zmRight < 0 ? 0 : delta[zmRight]) / encoderRatio * mmPerDeg *
                              (r.config["reverseRight"].toBool() ? -1 : 1);
            const double turn = degrees((dl - dr) / r.config["track"].toDouble(2 * 28. * 220. / 90));
            moveZmDifferential(r, (dl + dr) / 2, turn);
            r.angularVelocity = (r.heading - previousHeading) / dt;
        } else {
            const int left = portIndex(r.config["leftPort"].toString()),
                      right = portIndex(r.config["rightPort"].toString());
            const double mmPerDeg = r.config["wheelDiameter"].toDouble(56) * pi / 360;
            const auto travel=[&](bool isLeft, int index) {
                if (!VexIQ::matches(r.config))
                    return index < 0 ? 0.0 : delta[index]*mmPerDeg*(r.config[isLeft?"reverseLeft":"reverseRight"].toBool() ? -1 : 1);
                const auto ports=VexIQ::drivePorts(r.config,isLeft);
                double degrees=0;
                for (const auto &value : ports) {
                    const int p=value.toInt()-1;
                    if (p>=0 && p<int(delta.size()) && motorConnected(r,p))
                        degrees+=delta[p];
                }
                return ports.isEmpty()?0.0:degrees*mmPerDeg/ports.size();
            };
            const double dl=travel(true,left), dr=travel(false,right);
            const double turn = degrees((dl - dr) / r.config["track"].toDouble(120));
            const QPointF motion = rotate({(dl + dr) / 2, 0}, r.heading + turn / 2);
            const QPointF next = r.position + motion;
            const double nextHeading = r.heading + turn;
            r.blocked = bodyBlocked(r, next, nextHeading);
            if (!r.blocked) {
                r.position = next;
                r.heading = nextHeading;
                r.angularVelocity = turn / dt;
            } else {
                if (!bodyBlocked(r, r.position, nextHeading)) {
                    r.heading = nextHeading;
                    r.angularVelocity = turn / dt;
                } else
                    r.angularVelocity = 0;
                const QPointF horizontal(r.position.x() + motion.x(), r.position.y()),
                    vertical(r.position.x(), r.position.y() + motion.y());
                if (!bodyBlocked(r, horizontal, r.heading))
                    r.position = horizontal;
                else if (!bodyBlocked(r, vertical, r.heading))
                    r.position = vertical;
            }
        }
        const auto previousVelocity = r.linearVelocity;
        r.linearVelocity = (r.position - previousPosition) / dt;
        if (zm)
            r.zmAcceleration = (r.linearVelocity - previousVelocity) / dt / 1000;
        if (r.config["controller"] == "SPIKE")
            r.spikeAcceleration = (r.linearVelocity - previousVelocity) / dt / 1000;
        const auto parts = robotPolygons(r, r.position, r.heading);
        bool blockedByProp = false;
        for (auto &prop : m_props) {
            if (prop.inactive)
                continue;
            if (prop.heldBy == id) {
                const QPointF target = r.position + rotate(prop.localHeld, r.heading);
                bool blocked = propBlocked(prop, target);
                QPainterPath circle;
                circle.addEllipse(target, prop.radius, prop.radius);
                for (const auto &other : m_robots)
                    if (other.config["id"].toInt() != id &&
                        circle.intersects(robotBody(other, other.position, other.heading)))
                        blocked = true;
                for (auto &other : m_props) {
                    if (&other == &prop || other.inactive)
                        continue;
                    const QPointF gap = other.position - target;
                    const double distance = length(gap), minimum = other.radius + prop.radius;
                    if (distance >= minimum - .00001)
                        continue;
                    if (other.heldBy >= 0) {
                        blocked = true;
                        break;
                    }
                    const QPointF normal = distance > 1e-9 ? gap / distance : QPointF(1, 0);
                    const QPointF destination = target + normal * (minimum + .0001);
                    if (propBlocked(other, destination)) {
                        blocked = true;
                        break;
                    }
                    QPainterPath otherCircle;
                    otherCircle.addEllipse(destination, other.radius, other.radius);
                    for (const auto &robot : m_robots)
                        if (otherCircle.intersects(robotBody(robot, robot.position, robot.heading))) {
                            blocked = true;
                            break;
                        }
                    if (blocked)
                        break;
                    other.position = destination;
                    const QPointF arm = target - r.position;
                    const QPointF velocity =
                        r.linearVelocity + QPointF(-arm.y(), arm.x()) * radians(r.angularVelocity);
                    const double approach = dot(velocity - other.velocity, normal);
                    if (approach > 0)
                        other.velocity += normal * approach;
                }
                if (blocked) {
                    blockedByProp = true;
                    break;
                }
                prop.position = target;
                prop.velocity = {};
                continue;
            }
            if (prop.heldBy >= 0 || prop.motionSpeed > 0) {
                for (const auto &part : parts)
                    if (circleContact(prop.position, prop.radius - .0001, part).touching) {
                        blockedByProp = true;
                        break;
                    }
                if (blockedByProp)
                    break;
                continue;
            }
            if (!pushPropFromPolygons(prop, parts, r.linearVelocity, radians(r.angularVelocity), r.position,
                                      dt, false)) {
                blockedByProp = true;
                break;
            }
        }
        if (blockedByProp) {
            m_props = beforeMotionProps;
            r.position = previousPosition;
            r.heading = previousHeading;
            r.angularVelocity = 0;
            r.linearVelocity = {};
            r.blocked = true;
            if (car)
                r.carSpeed = r.carYaw = 0;
        }
        accumulateWheelDirt(r, previousPosition, previousHeading);
        if (VexIQ::matches(r.config))
            r.vexAcceleration=rotate((r.linearVelocity-previousVelocity)/(dt*9810.),-r.heading);
        if (zm)
            r.zmAcceleration = (r.linearVelocity - previousVelocity) / dt / 1000;
        if (car) {
            const auto d = RobotGeometry::drive(r.config);
            const double halfTrack = d["rearTrack"].toDouble(134.456) / 2;
            const std::array<double, 2> ground{
                {r.carSpeed + r.carYaw * halfTrack, r.carSpeed - r.carYaw * halfTrack}};
            const double difference = d["differential"].toBool(true) ? r.carYaw * halfTrack : 0;
            r.carWheelSpeeds =
                zm && d["differential"].toBool(true)
                    ? ground
                    : std::array<double, 2>{{tractionVelocity + difference, tractionVelocity - difference}};
            for (int n = 0; n < 2; ++n)
                r.carSlip[n] = r.carWheelSpeeds[n] - ground[n];
        }
    }
    for (auto &prop : m_props) {
        if (prop.inactive)
            continue;
        if (prop.heldBy >= 0)
            continue;
        const QPointF from = prop.position;
        if (prop.motionSpeed > 0) {
            const double span = prop.motionMax - prop.motionMin;
            const double travelled = clamp(dot(from - prop.motionOrigin, prop.motionAxis),
                                           prop.motionMin, prop.motionMax) - prop.motionMin;
            const double phase = std::fmod((prop.motionDirection > 0 ? travelled : 2 * span - travelled) +
                                           prop.motionSpeed * dt, 2 * span);
            const auto next = prop.motionOrigin + prop.motionAxis *
                                  (prop.motionMin + std::min(phase, 2 * span - phase));
            if (!propSweepBlocked(prop, from, next)) {
                prop.position = next;
                prop.motionDirection = phase < span ? 1 : -1;
            }
            prop.velocity = (prop.position - from) / dt;
            continue;
        }
        const QPointF next = from + prop.velocity * dt;
        if (!propSweepBlocked(prop, from, next))
            prop.position = next;
        else {
            double lo = 0, hi = 1;
            for (int n = 0; n < 24; ++n) {
                const double mid = (lo + hi) / 2;
                if (propSweepBlocked(prop, from, from + (next - from) * mid))
                    hi = mid;
                else
                    lo = mid;
            }
            prop.position = from + (next - from) * lo;
            const QPointF probe = from + (next - from) * std::min(1., hi + .000001);
            QPointF normal;
            for (const auto &obstacle : m_obstacles)
                for (const auto &poly : obstacle.toSubpathPolygons()) {
                    const auto contact = circleContact(probe, prop.radius + .00001, poly);
                    if (contact.touching) {
                        normal = contact.normal;
                        break;
                    }
                }
            for (const auto &robot : m_robots)
                for (const auto &poly : robotPolygons(robot, robot.position, robot.heading)) {
                    const auto contact = circleContact(probe, prop.radius + .00001, poly);
                    if (contact.touching) {
                        normal = contact.normal;
                        break;
                    }
                }
            for (const auto &other : m_props)
                if (&other != &prop && !other.inactive && (other.heldBy >= 0 || other.motionSpeed > 0) &&
                    length(probe - other.position) < prop.radius + other.radius + .00001) {
                    normal = probe - other.position;
                    if (length(normal) > 1e-9)
                        normal /= length(normal);
                }
            if (length(normal) < 1e-9) {
                const double left = m_scene.value("fieldOriginX").toDouble();
                if (probe.x() - prop.radius < left ||
                    probe.x() + prop.radius > left + m_scene["width"].toDouble())
                    normal = {prop.velocity.x() > 0 ? -1. : 1., 0};
                else
                    normal = {0, prop.velocity.y() > 0 ? -1. : 1.};
            }
            const double approach = dot(prop.velocity, normal);
            if (approach < 0)
                prop.velocity -= normal * ((1 + prop.bounce) * approach);
        }
        prop.velocity *= std::exp(-prop.drag * dt);
    }
    for (int i = 0; i < m_props.size(); ++i)
        for (int j = i + 1; j < m_props.size(); ++j) {
            auto &a = m_props[i];
            auto &b = m_props[j];
            if (a.inactive || b.inactive || a.heldBy >= 0 || b.heldBy >= 0)
                continue;
            const double invA = a.motionSpeed > 0 ? 0 : 1 / a.mass;
            const double invB = b.motionSpeed > 0 ? 0 : 1 / b.mass;
            const double invTotal = invA + invB;
            if (invTotal == 0)
                continue;
            const auto gap = b.position - a.position;
            const double d = length(gap), sum = a.radius + b.radius;
            if (d > 0 && d < sum) {
                const QPointF n = gap / d;
                const double overlap = sum - d + .02;
                const auto shiftA = n * overlap * (invA / invTotal);
                const auto shiftB = n * overlap * (invB / invTotal);
                if (invA && !propBlocked(a, a.position - shiftA))
                    a.position -= shiftA;
                if (invB && !propBlocked(b, b.position + shiftB))
                    b.position += shiftB;
                const double rel = dot(b.velocity - a.velocity, n);
                if (rel < 0) {
                    const double impulse =
                        -(1 + std::max(a.bounce, b.bounce)) * rel / invTotal;
                    a.velocity -= n * (impulse * invA);
                    b.velocity += n * (impulse * invB);
                }
            }
        }
    m_time += dt;
}

void World::updateTask() {
    if (m_scene["training"].toBool()) {
        m_task = {{"status", "Тренировка без ограничений"},
                  {"score", 0},
                  {"automaticSupported", false},
                  {"kind", "training"}};
        m_judge = {};
        return;
    }
    const auto task = m_scene["task"].toObject(), rules = m_scene["courseRules"].toObject();
    if (!task["nodes"].toArray().isEmpty()) {
        m_task = TaskEngine::evaluateCustom(m_scene, state(), m_customTaskMemory);
        m_judge = {{"terminated", m_task["finished"].toBool() || m_task["failed"].toBool()},
                   {"reason", m_task["reason"]}};
        return;
    }
    auto courseState = state();
    courseState["time"] = (m_time + m_relayElapsedOffset) * 1000;
    const auto courseResult = CourseEngine::evaluate(m_scene, courseState, m_courseTaskMemory);
    if (!courseResult.isEmpty()) {
        m_task = courseResult;
        m_judge = {{"terminated", m_task["finished"].toBool() || m_task["failed"].toBool()},
                   {"reason", m_task["reason"]}};
        QSet<QString> inactive;
        for (const auto &v : m_task["inactiveProps"].toArray())
            inactive.insert(v.toString());
        if (!inactive.isEmpty())
            for (auto &p : m_props) {
                const auto o = m_scene["items"].toArray()[p.itemIndex].toObject();
                if (inactive.contains(o["id"].toString())) {
                    p.inactive = true;
                    p.velocity = {};
                    p.heldBy = -1;
                }
            }
        return;
    }
    if (rules.isEmpty() && (task["kind"].toString().isEmpty() || task["kind"] == "custom")) {
        m_task = {};
        m_judge = {};
        return;
    }
    if (m_judge["terminated"].toBool())
        return;
    const auto bindings = rules["zoneBindings"].toObject();
    const QString kind = task["kind"].toString(rules["type"].toString());
    const double limit = task["limitSeconds"].toDouble(rules["limit"].toDouble(0));
    const bool lineTask = QStringList{"wide", "narrow", "inverse", "profi"}.contains(kind);
    const bool mazeTask = kind == "mazeBeginner" || kind == "mazeReturn";
    const bool ringTask = kind == "ringBeginner" || kind == "ringMacro";
    const bool supported = lineTask || mazeTask || ringTask || kind == "slalom" || kind == "twins" ||
                           kind.startsWith("parking") || kind == "finish";
    QString finishId = task["finishZone"].toString();
    if (finishId.isEmpty())
        finishId = rules["checking"].toObject()["finishZone"].toString();
    QMap<QString, QPainterPath> zones;
    QPainterPath ring;
    QJsonArray visited;
    for (const auto &value : m_scene["items"].toArray()) {
        const auto zone = value.toObject();
        if (zone["type"].toString() != "zone")
            continue;
        const QString key = zone["id"].toString();
        const auto shape = itemPath(zone);
        zones[key] = shape;
        for (const auto &r : m_robots)
            if (shape.contains(r.position))
                m_visitedZones[key] = true;
        if (m_visitedZones.value(key))
            visited.append(key);
        if (zone["role"].toString() == "finish" && finishId.isEmpty())
            finishId = key;
        if (key == "ring" || key == bindings["ring"].toString() || zone["role"].toString() == "ring")
            ring = shape;
    }
    if (ring.isEmpty() && rules["ring"].isObject()) {
        const auto value = rules["ring"].toObject();
        const double radius = value["radius"].toDouble() * 10;
        ring.addEllipse(QPointF(value["cx"].toDouble() * 10, value["cy"].toDouble() * 10), radius, radius);
    }
    const auto containsRobot = [&](const QString &zone, const Robot &r) {
        return zones.contains(zone) && zones[zone].contains(robotBody(r, r.position, r.heading));
    };
    const auto stoppedRobot = [](const Robot &r) {
        for (const auto &m : r.motors)
            if (std::abs(m.actual) > 5)
                return false;
        return true;
    };
    bool stopped = true;
    for (const auto &r : m_robots)
        stopped = stopped && stoppedRobot(r);
    bool inFinish = !m_robots.isEmpty() && containsRobot(finishId, m_robots.first());
    int outside = 0, whiteOutside = 0, blackOutside = 0;
    QSet<QString> white, black, outsideIds;
    for (const auto &v : rules["white"].toArray())
        white.insert(v.toString());
    for (const auto &v : rules["black"].toArray())
        black.insert(v.toString());
    for (const auto &p : m_props)
        if (!ring.isEmpty()) {
            QPainterPath circle;
            circle.addEllipse(p.position, p.radius, p.radius);
            if (!ring.intersects(circle)) {
                ++outside;
                const QString key = m_scene["items"].toArray()[p.itemIndex].toObject()["id"].toString();
                outsideIds.insert(key);
                if (white.contains(key))
                    ++whiteOutside;
                if (black.contains(key))
                    ++blackOutside;
            }
        }
    QString failure = m_judge["reason"].toString(), phase = "Выполняется";
    int penalties = m_judge["penalties"].toInt(), score = 0;
    double adjustedTime = m_time;
    bool condition = inFinish && stopped;
    double dwell = 2;
    if (supported && !m_robots.isEmpty()) {
        const double maxSize = rules["maxSize"].toDouble(0) * 10;
        for (const auto &r : m_robots)
            if (maxSize > 0) {
                QRectF bounds = robotBody(r, {0, 0}, 0).boundingRect();
                for (const auto &s : r.config["sensors"].toArray()) {
                    const auto sensor = s.toObject();
                    bounds |= SensorGeometry::mountedBody(sensor).boundingRect();
                }
                if (bounds.width() > maxSize + .1 || bounds.height() > maxSize + .1)
                    failure = QString("Превышен габарит: не более %1 × %1 см.").arg(maxSize / 10);
            }
    }
    // The ordered route is the same centreline checkpoint sequence as ZMROBO.
    // A later checkpoint cannot compensate for cutting an earlier section.
    if (lineTask && !m_robots.isEmpty()) {
        const auto route = rules["route"].toArray();
        auto &robot = m_robots.first();
        const int id = robot.config["id"].toInt();
        int &progress = m_routeProgress[id];
        while (progress < route.size()) {
            const auto target = route[progress].toArray();
            const double radius = target.size() > 2 ? target[2].toDouble() * 10 : 80;
            if (length(robot.position - point(target) * 10) > std::max(60., radius))
                break;
            ++progress;
        }
        condition = inFinish && progress >= route.size() - 1 && progress > 0;
        dwell = 0;
        phase = QString("Маршрут: %1 / %2").arg(progress).arg(route.size());
        score = progress;
        if (!m_referenceLine.isEmpty() &&
            !robotBody(robot, robot.position, robot.heading).intersects(m_referenceLine)) {
            if (!m_offLineSince.contains(id))
                m_offLineSince[id] = m_time;
            if (m_time - m_offLineSince[id] > 5)
                failure = "Робот полностью потерял линию более чем на 5 секунд.";
        } else
            m_offLineSince.remove(id);
    }
    if (mazeTask && !m_robots.isEmpty()) {
        const auto &robot = m_robots.first();
        const auto maze = rules["maze"].toObject();
        const int cols = maze["cols"].toInt(), rows = maze["rows"].toInt();
        const auto origin = point(maze["origin"].toArray()) * 10;
        const double cell = maze["cell"].toDouble(30) * 10;
        const int cx = int(std::floor((robot.position.x() - origin.x()) / cell)),
                  cy = int(std::floor((robot.position.y() - origin.y()) / cell));
        const int current = cx >= 0 && cy >= 0 && cx < cols && cy < rows ? cy * cols + cx : -1;
        if (current != m_judge["mazeCell"].toInt(-2)) {
            m_judge["mazeCell"] = current;
            m_judge["mazeCellSince"] = m_time;
        }
        if (current >= 0 && m_time - m_judge["mazeCellSince"].toDouble() > 30)
            failure = "Робот находится в одной ячейке лабиринта более 30 секунд.";
        const bool returning = m_judge["returning"].toBool();
        if (current >= 0 && containsRobot(QString("check-cell-%1").arg(current), robot)) {
            if (returning)
                m_mazeBack.insert(current);
            else
                m_mazeOut.insert(current);
        }
        QSet<int> route;
        for (const auto &v : maze["path"].toArray())
            route.insert(v.toInt());
        int shortestOut = 0, shortestBack = 0, wrongBack = 0;
        for (int v : m_mazeOut)
            if (route.contains(v))
                ++shortestOut;
        for (int v : m_mazeBack)
            if (route.contains(v))
                ++shortestBack;
            else
                ++wrongBack;
        score = std::max(0, shortestOut - 1) + std::max(0, shortestBack - 1);
        penalties = wrongBack * 10;
        adjustedTime = m_time + penalties;
        if (kind == "mazeReturn") {
            if (!returning && inFinish) {
                m_judge["returning"] = true;
                m_judge["turnaroundTime"] = m_time;
            }
            condition = m_judge["returning"].toBool() &&
                        containsRobot(bindings["home"].toString("check-home"), robot);
            phase = m_judge["returning"].toBool() ? "Обратный путь" : "Путь к зелёной ячейке";
        } else {
            condition = inFinish;
            phase = "Поиск зелёной ячейки";
        }
        dwell = 0;
    }
    if (ringTask && !m_robots.isEmpty()) {
        const auto &robot = m_robots.first();
        const bool inside = ring.contains(robotBody(robot, robot.position, robot.heading));
        const bool completelyOutside = !ring.intersects(robotBody(robot, robot.position, robot.heading));
        const int id = robot.config["id"].toInt();
        if (completelyOutside) {
            if (!m_offLineSince.contains(id))
                m_offLineSince[id] = m_time;
            if (kind == "ringMacro" || m_time - m_offLineSince[id] > 5)
                failure = "Робот полностью покинул ринг.";
        } else
            m_offLineSince.remove(id);
        const auto mechanism = robot.config["mechanism"].toObject();
        if (!mechanism.isEmpty() && mechanism["type"].toString() != "fixed")
            failure = "В этом кегельринге разрешены только неподвижные клешни.";
        if (kind == "ringBeginner") {
            condition = outside == m_props.size() && !m_props.isEmpty() && stopped && inside;
            score = outside;
            phase = QString("Вытолкнуто банок: %1 / %2").arg(outside).arg(m_props.size());
        } else {
            condition = whiteOutside == white.size() && !white.isEmpty() && stopped && inside;
            score = whiteOutside;
            penalties = blackOutside * 15;
            adjustedTime = m_time + penalties;
            dwell = 0;
            phase = QString("Белые: %1 / %2; чёрные вне ринга: %3")
                        .arg(whiteOutside)
                        .arg(white.size())
                        .arg(blackOutside);
        }
    }
    if (kind == "slalom" && !m_robots.isEmpty()) {
        const auto &robot = m_robots.first();
        const int id = robot.config["id"].toInt();
        const auto cans = rules["slalomCans"].toArray();
        const auto previous = m_previousPose.value(id, robot.position);
        for (int n = 0; n < cans.size(); ++n) {
            const auto can = cans[n].toObject();
            const QPointF origin = point(can["origin"].toArray()) * 10,
                          dir = point(can["direction"].toArray());
            const double before = dot(previous - origin, dir), after = dot(robot.position - origin, dir),
                         side = dir.x() * (robot.position.y() - origin.y()) -
                                dir.y() * (robot.position.x() - origin.x());
            if (!m_slalomPassed.contains(n) && before < 0 && after >= 0 && std::abs(side) < 600) {
                double minimum = std::numeric_limits<double>::max(), maximum = -minimum;
                for (const auto &polygon :
                     robotBody(robot, robot.position, robot.heading).toSubpathPolygons())
                    for (const auto &p : polygon) {
                        const double d = dir.x() * (p.y() - origin.y()) - dir.y() * (p.x() - origin.x());
                        minimum = std::min(minimum, d);
                        maximum = std::max(maximum, d);
                    }
                const bool correct = can["side"].toString() == "left" ? maximum < 0 : minimum > 0;
                bool ordered = true;
                for (int k = 0; k < n; ++k)
                    if (!m_slalomPassed.contains(k))
                        ordered = false;
                if (!correct || !ordered) {
                    m_slalomPenalized.insert(n);
                }
                m_slalomPassed.insert(n);
            }
            for (const auto &prop : m_props)
                if (m_scene["items"].toArray()[prop.itemIndex].toObject()["id"].toString() ==
                        can["id"].toString() &&
                    length(prop.position - origin) > 50)
                    m_movedCans.insert(n);
        }
        penalties = m_slalomPenalized.size() * 3 + m_movedCans.size();
        if (inFinish) {
            for (int n = 0; n < cans.size(); ++n)
                if (!m_slalomPassed.contains(n))
                    m_slalomPenalized.insert(n);
            penalties = m_slalomPenalized.size() * 3 + m_movedCans.size();
        }
        condition = inFinish;
        dwell = 0;
        score = m_slalomPassed.size();
        phase = QString("Банки: %1 / %2; штраф: %3").arg(score).arg(cans.size()).arg(penalties);
        if (!m_referenceLine.isEmpty() &&
            !robotBody(robot, robot.position, robot.heading).intersects(m_referenceLine)) {
            if (!m_offLineSince.contains(id))
                m_offLineSince[id] = m_time;
            if (m_time - m_offLineSince[id] > 10)
                failure = "Робот полностью потерял линию более чем на 10 секунд.";
        } else
            m_offLineSince.remove(id);
    }
    if (kind == "twins" && m_robots.size() >= 2) {
        const auto starts = bindings["twinFirstTargets"].toArray(), finishes = bindings["finishes"].toArray(),
                   wrong = bindings["wrongFinishes"].toArray();
        bool done = true;
        for (int n = 0; n < 2; ++n) {
            const QString firstKey = QString("twin-first-%1").arg(n);
            if (n < starts.size() && containsRobot(starts[n].toString(), m_robots[n]))
                m_judge[firstKey] = true;
            if (n < wrong.size() && containsRobot(wrong[n].toString(), m_robots[n]))
                failure = QString("Робот %1 выбрал неверный финиш.").arg(n + 1);
            done = done && m_judge[firstKey].toBool() && n < finishes.size() &&
                   containsRobot(finishes[n].toString(), m_robots[n]) && stoppedRobot(m_robots[n]);
        }
        int correctMoved = 0, wrongMoved = 0;
        const auto pairs = rules["pairs"].toArray();
        for (const auto &value : pairs) {
            const auto pair = value.toObject();
            const QPointF correctOrigin = point(pair["origin"].toArray()) * 10,
                          wrongOrigin = point(pair["wrongOrigin"].toArray()) * 10;
            for (const auto &p : m_props) {
                const auto key = m_scene["items"].toArray()[p.itemIndex].toObject()["id"].toString();
                if (key == pair["correct"].toString() && length(p.position - correctOrigin) > 100)
                    ++correctMoved;
                if (key == pair["wrong"].toString() && length(p.position - wrongOrigin) > 50)
                    ++wrongMoved;
            }
        }
        score = correctMoved;
        penalties = wrongMoved;
        condition = done && correctMoved == pairs.size() && wrongMoved == 0;
        dwell = 2;
        phase = QString("Правильные банки: %1 / %2; неверные: %3")
                    .arg(correctMoved)
                    .arg(pairs.size())
                    .arg(wrongMoved);
    } else if (kind == "twins") {
        condition = false;
        phase = "Для задания нужны два робота";
    }
    bool timedOut = limit > 0 && m_time >= limit;
    if (kind == "ringMacro" && timedOut) {
        adjustedTime = limit + blackOutside * 15 + (white.size() - whiteOutside) * 10;
        if (whiteOutside == 0 || !stopped)
            failure = "К лимиту нужно вытолкнуть хотя бы одну белую банку и остановиться.";
        else {
            condition = true;
            dwell = 0;
        }
    }
    if (condition && failure.isEmpty()) {
        if (m_finishedAt < 0)
            m_finishedAt = int(m_time * 1000);
    } else
        m_finishedAt = -1;
    const bool finished =
        supported && m_finishedAt >= 0 && (m_time * 1000 - m_finishedAt + 1e-6) >= dwell * 1000;
    const bool failed = supported && !failure.isEmpty();
    m_judge["reason"] = failure;
    m_judge["penalties"] = penalties;
    if (finished || failed || timedOut)
        m_judge["terminated"] = true;
    QString status = finished      ? "Задание выполнено"
                     : failed      ? "Попытка завершена"
                     : timedOut    ? "Время истекло"
                     : m_time == 0 ? "Готов к запуску"
                     : supported   ? phase
                                   : "Тренировочный заезд";
    const QString note =
        kind == "twins" ? "Частичная проверка: первые контрольные точки, банки и финиши обоих роботов. "
                          "Непрерывное следование по коридорам пока не оценивается."
        : !supported && !kind.isEmpty() ? "Геометрия перенесена из ZMROBO. Полный судейский регламент этой "
                                          "дисциплины в первой версии не реализован."
        : supported
            ? "Плоская геометрическая проверка: высота, масса и допуск команды проверяются вне модели."
            : QString();
    m_task = {{"kind", kind},
              {"title", task["title"].toString(m_scene["title"].toString())},
              {"elapsed", m_time},
              {"adjustedTime", adjustedTime},
              {"limit", limit},
              {"visited", visited},
              {"visitedCount", visited.size()},
              {"objectsOutside", outside},
              {"objectsTotal", m_props.size()},
              {"whiteOutside", whiteOutside},
              {"blackOutside", blackOutside},
              {"score", score},
              {"penalties", penalties},
              {"phase", phase},
              {"finished", finished},
              {"failed", failed},
              {"reason", failure},
              {"timedOut", timedOut},
              {"automaticSupported", supported},
              {"automaticPartial", kind == "twins"},
              {"status", status},
              {"note", note}};
    for (const auto &r : m_robots)
        m_previousPose[r.config["id"].toInt()] = r.position;
}

} // namespace studio
