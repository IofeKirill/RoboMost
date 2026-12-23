#include "../app/ApplicationPaths.h"
#include "FieldGeometry.h"
#include "FieldLibrary.h"
#include "RobotGeometry.h"
#include "ZMRobotData.h"
#include <QSet>
#include <QProcess>
#include "../device/SensorGeometry.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMap>
#include <QPointF>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QTransform>
#include <functional>
#include <QRegularExpression>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cmath>
#include <limits>

namespace studio {
namespace {
bool hasRemovedController(const QJsonObject &scene) {
    for (const auto &value : scene["robots"].toArray()) {
        const auto robot = value.toObject();
        if (robot["controller"] == "H" || robot["model"] == "H")
            return true;
    }
    return false;
}

QString category(const QString &family) {
    static const QMap<QString, QString> names{{"line", "Следование по линии"},
                                              {"maze", "Лабиринты"},
                                              {"ring", "Кегельринг"},
                                              {"travel", "Большое путешествие"},
                                              {"team", "Командные"},
                                              {"rescue", "Спасатели"},
                                              {"rally", "Ралли"},
                                              {"parking", "Парковка"},
                                              {"slalom", "Слалом"},
                                              {"tennis", "Теннис"},
                                              {"free", "Свободные полигоны"}};
    return names.value(family, family);
}

QJsonObject robot(int id = 0) {
    return {{"id", id},         {"name", QString("EV3 %1").arg(id + 1)},
            {"x", 900},         {"y", 2500},
            {"angle", 0},       {"wheelDiameter", 56},
            {"track", 120},     {"bodyLength", 124},
            {"bodyWidth", 164}, {"leftPort", "B"},
            {"rightPort", "C"}, {"sensors", QJsonArray{}}};
}

QJsonObject blank() {
    return {{"format", "ev3-studio-field"},
            {"version", 1},
            {"width", 8000},
            {"height", 5000},
            {"backgroundColor", "#fafaf8"},
            {"title", "Пустое поле"},
            {"robots", QJsonArray{robot()}},
            {"items", QJsonArray{}},
            {"realistic", false},
            {"wear", 25}};
}

QJsonObject readJson(const QString &path, QString *error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return {};
    }
    if (f.size() > 16000000) {
        if (error)
            *error = "Файл поля больше 16 МБ.";
        return {};
    }
    QJsonParseError e;
    const auto d = QJsonDocument::fromJson(f.readAll(), &e);
    if (!d.isObject()) {
        if (error)
            *error = "Некорректный JSON: " + e.errorString();
        return {};
    }
    return d.object();
}

struct XmlNode {
    QString tag, text;
    QMap<QString, QString> attrs;
    QList<XmlNode> children;
};

XmlNode readNode(QXmlStreamReader &r, int depth = 0) {
    XmlNode n;
    n.tag = r.name().toString();
    for (const auto &a : r.attributes())
        n.attrs[a.name().toString()] = a.value().toString();
    if (depth > 40) {
        r.raiseError("XML слишком глубоко вложен.");
        return n;
    }
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement())
            n.children.append(readNode(r, depth + 1));
        else if (r.isCharacters())
            n.text += r.text().toString();
        else if (r.isEndElement())
            break;
    }
    return n;
}

QJsonArray numbers(QString s, double scale = 10) {
    QJsonArray a;
    s.replace(':', ' ');
    for (const auto &v : s.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts)) {
        bool ok = false;
        double d = v.toDouble(&ok);
        if (ok && std::isfinite(d) && std::abs(d) <= 1e6)
            a.append(d * scale);
    }
    return a;
}

QJsonObject ast(const XmlNode &n) {
    QJsonObject a;
    for (auto i = n.attrs.begin(); i != n.attrs.end(); ++i)
        a[i.key()] = i.value();
    QJsonArray c;
    for (const auto &ch : n.children)
        c.append(ast(ch));
    return {{"tag", n.tag}, {"attrs", a}, {"children", c}};
}

QJsonObject jsonText(const XmlNode &n) {
    return QJsonDocument::fromJson(n.text.toUtf8()).object();
}

QString rgba(QString s) {
    // ZMROBO uses CSS #RRGGBBAA; Qt and the native scene use #AARRGGBB.
    if (s.size() == 9 && s.startsWith('#'))
        return "#" + s.mid(7, 2) + s.mid(1, 6);
    return s;
}

// This deliberately measures world geometry rather than changing its origin.
// Course judges use several coordinate formats (including source centimetres),
// so moving only the visible shapes would silently break routes and finishes.
struct CourseExtent {
    QRectF rect;
    bool present = false;
    bool valid = true;

    void include(QRectF value) {
        value = value.normalized();
        for (const double n : {value.left(), value.top(), value.right(), value.bottom()})
            if (!std::isfinite(n) || std::abs(n) > 1000000) {
                valid = false;
                return;
            }
        // A single point and an unstroked line still establish a course extent.
        if (value.width() < 1e-6)
            value.adjust(-5e-7, 0, 5e-7, 0);
        if (value.height() < 1e-6)
            value.adjust(0, -5e-7, 0, 5e-7);
        rect = present ? rect.united(value) : value;
        present = true;
    }
};

QPointF coursePoint(const QJsonValue &value) {
    const auto a = value.toArray();
    return a.size() >= 2 ? QPointF(a[0].toDouble(), a[1].toDouble()) : QPointF();
}

QRectF courseItemRect(const QJsonObject &o) {
    if (o.contains("radius") && !o.contains("width")) {
        const double r = o["radius"].toDouble(50);
        return {o["x"].toDouble() - r, o["y"].toDouble() - r, 2 * r, 2 * r};
    }
    return QRectF(o["x"].toDouble(), o["y"].toDouble(), o["width"].toDouble(100), o["height"].toDouble(100))
        .normalized();
}

QPainterPath courseItemPath(const QJsonObject &o) {
    if (FieldGeometry::isCurve(o["type"].toString()))
        return FieldGeometry::curvePath(o);
    QPainterPath path;
    const auto type = o["type"].toString();
    const auto points = o["points"].toArray();
    if (!points.isEmpty()) {
        path.moveTo(coursePoint(points[0]));
        for (int i = 1; i < points.size(); ++i)
            path.lineTo(coursePoint(points[i]));
        if (type == "polygon")
            path.closeSubpath();
    } else if (type == "line" || (type == "wall" && o.contains("x2"))) {
        path.moveTo(o["x"].toDouble(), o["y"].toDouble());
        path.lineTo(o["x2"].toDouble(), o["y2"].toDouble());
    } else if (type == "ball" || type == "can") {
        const double radius = o["radius"].toDouble(type == "can" ? 33 : 34);
        path.addEllipse(QPointF(o["x"].toDouble(), o["y"].toDouble()), radius, radius);
    } else if (type == "circle" || type == "ellipse" || (type == "zone" && o["kind"].toString() == "ellipse"))
        path.addEllipse(courseItemRect(o));
    else
        path.addRect(courseItemRect(o));
    return path;
}

void includeCourseItem(CourseExtent &extent, const QJsonObject &o) {
    const auto type = o["type"].toString();
    auto path = courseItemPath(o);
    double pen = o["strokeWidth"].toDouble();
    if (!o.contains("strokeWidth") && (type == "line" || FieldGeometry::isCurve(type) || type == "wall"))
        pen = o["width"].toDouble(20);
    if (type == "wall" && !o.contains("x2") && o["points"].toArray().isEmpty())
        pen = 0;
    if (std::isfinite(pen) && pen > 0) {
        QPainterPathStroker stroke;
        stroke.setWidth(pen);
        stroke.setCapStyle(Qt::RoundCap);
        stroke.setJoinStyle(Qt::RoundJoin);
        path.addPath(stroke.createStroke(path));
    }
    const auto clip = o["clip"].toArray();
    if (clip.size() >= 4) {
        QPainterPath rectangle;
        rectangle.addRect(
            QRectF(clip[0].toDouble(), clip[1].toDouble(), clip[2].toDouble(), clip[3].toDouble())
                .normalized());
        path = path.intersected(rectangle);
    }
    if (!path.isEmpty())
        extent.include(path.boundingRect());

    // Source moving obstacles describe their lane in centimetres. Include the
    // complete permitted travel, not just the obstacle's first visible pose.
    const auto motion = o["motion"].toObject();
    if ((type == "can" || type == "ball") && !motion.isEmpty() && motion.contains("originX") &&
        motion.contains("originY")) {
        const double radius = o["radius"].toDouble(type == "can" ? 33 : 34);
        const QPointF origin(motion["originX"].toDouble() * 10, motion["originY"].toDouble() * 10);
        const double angle = motion["heading"].toDouble();
        const QPointF direction(std::cos(angle), std::sin(angle));
        for (const double distance : {motion["min"].toDouble() * 10, motion["max"].toDouble() * 10}) {
            const auto p = origin + direction * distance;
            extent.include(QRectF(p.x() - radius, p.y() - radius, 2 * radius, 2 * radius));
        }
    }
}

void includeCourseRobot(CourseExtent &extent, const QJsonObject &r) {
    const auto d = RobotGeometry::drive(r);
    const auto mechanism = r["mechanism"].toObject();
    auto shape = RobotGeometry::path(RobotGeometry::bodyParts(r, d["initialSteeringAngle"].toDouble(),
                                                              mechanism["initialAngle"].toDouble()));
    for (const auto &v : r["sensors"].toArray())
        shape.addPath(SensorGeometry::mountedBody(v.toObject()));
    QTransform position;
    position.translate(r["x"].toDouble(), r["y"].toDouble());
    position.rotate(r["angle"].toDouble());
    if (!shape.isEmpty())
        extent.include(position.map(shape).boundingRect());
}

QString cssColor(QString s) {
    if (s.size() == 9 && s.startsWith('#'))
        return "#" + s.mid(3, 6) + s.mid(1, 2);
    return s;
}

QJsonObject shape(const XmlNode &n) {
    const auto p = numbers(n.attrs.value("points"));
    QJsonArray points;
    for (int i = 0; i + 1 < p.size(); i += 2)
        points.append(QJsonArray{p[i], p[i + 1]});
    const auto kind = n.attrs.value("type");
    QJsonObject o{{"color", rgba(n.attrs.value("stroke", "#111111"))},
                  {"stroke", rgba(n.attrs.value("stroke", "#111111"))},
                  {"fill", n.attrs.value("fill").isEmpty() ? "#00000000" : rgba(n.attrs.value("fill"))},
                  {"strokeWidth", n.attrs.value("width", "1").toDouble() * 10},
                  {"lineCap", n.attrs.value("lineCap", "round")},
                  {"dash", n.attrs.value("dash", "solid")},
                  {"guide", n.attrs.value("guide").toLower() == "true"}};
    if ((kind == "cubicBezier" || kind == "cubicBezierWall") && points.size() == 4) {
        o["type"] = kind == "cubicBezierWall" ? "curvedWall" : "curve";
        o["points"] = QJsonArray{points[0], points[2], points[3], points[1]};
    } else if (kind == "line" || kind == "stylusLine" || kind == "triangle") {
        o["type"] = kind == "triangle" ? "polygon" : "line";
        o["points"] = points;
    } else if (points.size() >= 2) {
        const auto a = points[0].toArray(), b = points[1].toArray();
        o["type"] = kind == "ellipse" ? "circle" : "rect";
        o["x"] = std::min(a[0].toDouble(), b[0].toDouble());
        o["y"] = std::min(a[1].toDouble(), b[1].toDouble());
        o["width"] = std::abs(b[0].toDouble() - a[0].toDouble());
        o["height"] = std::abs(b[1].toDouble() - a[1].toDouble());
    }
    if (n.attrs.contains("texture"))
        o["texture"] = n.attrs["texture"];
    if (n.attrs.contains("clip"))
        o["clip"] = numbers(n.attrs["clip"]);
    return o;
}

// Source XML and portable scenes use centimetres; only the drawing and mounting
// coordinates are converted. Encoder angles, memory, device state and wheel
// diameters retain their original units.
QJsonArray strictNumbers(const QString &raw, int count, double scale, bool &valid) {
    const auto parts = raw.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    QJsonArray result;
    if (parts.size() != count) {
        valid = false;
        return result;
    }
    for (const auto &part : parts) {
        bool ok;
        const double value = part.toDouble(&ok);
        if (!ok || !std::isfinite(value) || std::abs(value) > 1e6) {
            valid = false;
            return {};
        }
        result.append(value * scale);
    }
    return result;
}

QJsonObject parseZm(const XmlNode &root, QStringList *warnings, QString *error = nullptr) {
    Q_UNUSED(warnings);
    auto fail = [&](const QString &message) {
        if (error)
            *error = message;
        return QJsonObject{};
    };
    // The native annotation is authoritative, including older EV3 constructions.
    // Inspect it before attempting to interpret the interoperable ZM projection.
    for (const auto &g : root.children)
        if (g.tag == "ev3studio-native" || g.tag == "robomost-native") {
            const auto native = jsonText(g);
            if (native["items"].isArray() && native["robots"].isArray()) {
                if (hasRemovedController(native))
                    return fail("Контроллер H-RCU больше не поддерживается в RoboMost.");
                return native;
            }
        }
    if (root.attrs.value("version", "1.0") != "1.0")
        return fail("Неподдерживаемая версия сцены ZMROBO.");
    if (std::none_of(root.children.cbegin(), root.children.cend(),
                     [](const XmlNode &node) { return node.tag == "field"; }))
        return fail("В сцене ZMROBO отсутствует поле.");
    auto s = blank();
    s["sourceFormat"] = "zmrobo-scene";
    s["coordinateUnit"] = "mm";
    s["realistic"] = root.attrs.value("realistic") == "true";
    s["fieldLocked"] = root.attrs.value("fieldLocked") == "true";
    QJsonArray items, robots;
    QJsonObject settings;
    QSet<QString> robotIds, propIds;
    int propCount = 0;
    double ballDiameter = 6.7;
    for (const auto &g : root.children) {
        if (g.tag == "prop-settings")
            settings = jsonText(g);
        else if (g.tag == "field-profile")
            s["fieldProfile"] = jsonText(g);
        else if (g.tag == "task") {
            auto task = jsonText(g);
            if (task.value("nodes").isArray())
                task["coordinateUnit"] = "cm";
            if (task.value("kind").toString() == "course") {
                const auto rules = task["course"].toObject();
                s["courseRules"] = rules;
                task = QJsonObject{{"kind", rules["type"]},
                                   {"title", rules["title"]},
                                   {"limitSeconds", rules["limit"]},
                                   {"description", rules["description"]}};
            }
            s["task"] = task;
        } else if (g.tag == "field") {
            bool valid = true;
            const auto diameter = strictNumbers(g.attrs.value("ballDiameter", "6.7"), 1, 1, valid);
            if (!valid || diameter[0].toDouble() < 4 || diameter[0].toDouble() > 6.7)
                return fail("Некорректный диаметр мяча ZMROBO.");
            ballDiameter = diameter[0].toDouble();
            s["ballDiameter"] = ballDiameter * 10;
            for (const auto &n : g.children) {
                QJsonObject o;
                const int count = n.tag == "circle"                      ? 3
                                  : n.tag == "segment"                   ? 5
                                  : n.tag == "prop"                      ? 2
                                  : n.tag == "region" || n.tag == "wall" ? 4
                                                                         : 0;
                const auto a = count ? strictNumbers(n.attrs.value(n.tag == "region" ? "rect" : "coords"),
                                                     count, 10, valid)
                                     : QJsonArray{};
                if (!valid)
                    return fail("Некорректные координаты объекта поля ZMROBO.");
                if (n.tag == "shape") {
                    const auto kind = n.attrs.value("type");
                    if (!QStringList{"cubicBezier", "cubicBezierWall", "line", "rectangle", "ellipse", "stylusLine", "triangle"}
                             .contains(kind))
                        return fail("Неизвестная фигура поля ZMROBO.");
                    strictNumbers(n.attrs.value("points"),
                                  (kind == "cubicBezier" || kind == "cubicBezierWall") ? 8
                                  : kind == "triangle"  ? 6
                                                        : 4,
                                  10, valid);
                    if (!valid)
                        return fail("Некорректные точки фигуры ZMROBO.");
                }
                if (n.tag == "shape")
                    o = shape(n);
                else if (n.tag == "image") {
                    s["backgroundImage"] =
                        "data:image/" + n.attrs.value("format", "png") + ";base64," + n.text.trimmed();
                    s["backgroundRect"] = numbers(n.attrs.value("rect"));
                    continue;
                } else if (n.tag == "region" && a.size() == 4)
                    o = {{"type", "zone"},
                         {"id", n.attrs.value("id")},
                         {"name", n.attrs.value("name", n.attrs.value("id"))},
                         {"kind", n.attrs.value("kind", "rectangle")},
                         {"x", a[0]},
                         {"y", a[1]},
                         {"width", a[2]},
                         {"height", a[3]},
                         {"color", rgba(n.attrs.value("color", "#bb55aa"))},
                         {"visible", n.attrs.value("visible", "true") == "true"}};
                else if (n.tag == "wall" && a.size() == 4)
                    o = {{"type", "wall"}, {"x", a[0]},      {"y", a[1]},
                         {"width", a[2]},  {"height", a[3]}, {"color", "#888888"}};
                else if (n.tag == "segment" && a.size() == 5)
                    o = {{"type", "wall"}, {"x", a[0]},           {"y", a[1]},         {"x2", a[2]},
                         {"y2", a[3]},     {"strokeWidth", a[4]}, {"color", "#888888"}};
                else if (n.tag == "circle" && a.size() == 3)
                    o = {{"type", "circle"},
                         {"solid", true},
                         {"x", a[0].toDouble() - a[2].toDouble()},
                         {"y", a[1].toDouble() - a[2].toDouble()},
                         {"width", a[2].toDouble() * 2},
                         {"height", a[2].toDouble() * 2},
                         {"fill", "#ffffffff"},
                         {"stroke", "#111111"},
                         {"strokeWidth", 10}};
                else if (n.tag == "prop" && a.size() == 2) {
                    ++propCount;
                    const auto id = n.attrs.value("id", QString("prop%1").arg(propCount));
                    if (propIds.contains(id) ||
                        !QStringList{"can", "ball"}.contains(n.attrs.value("kind", "can")))
                        return fail("Некорректный или повторяющийся предмет поля ZMROBO.");
                    propIds.insert(id);
                    o = {{"type", n.attrs.value("kind", "can")},
                         {"id", n.attrs.value("id", QString("prop%1").arg(propCount))},
                         {"x", a[0]},
                         {"y", a[1]},
                         {"radius", n.attrs.value("kind") == "ball" ? ballDiameter * 5 : 33},
                         {"color", "#dddddd"}};
                }
                if (!o.isEmpty())
                    items.append(o);
            }
        } else if (g.tag == "robots") {
            for (const auto &n : g.children) {
                if (n.tag != "robot")
                    continue;
                const QString sourceId = n.attrs.value("id", QString("r%1").arg(robots.size() + 1));
                if (!QRegularExpression("^[a-zA-Z0-9_-]{1,40}$").match(sourceId).hasMatch() ||
                    robotIds.contains(sourceId) || robots.size() >= 8)
                    return fail("Некорректный или повторяющийся идентификатор робота.");
                robotIds.insert(sourceId);
                const QString model = n.attrs.value("model", "E6");
                const QString controller = n.attrs.value("controller", model == "Car" ? "E6" : model);
                if (model == "H" || controller == "H")
                    return fail("Контроллер H-RCU больше не поддерживается в RoboMost.");
                const bool lego =
                    n.attrs.value("platform") == "ev3" || QStringList{"EV3", "NXT", "SPIKE"}.contains(model);
                if (!lego && !QStringList{"E6", "M6", "E7", "Car", "M5", "C6"}.contains(model))
                    return fail("Неизвестная модель робота: " + model);
                if (!lego && !ZMRobotData::supportedController(controller))
                    return fail("Неизвестный контроллер робота: " + controller);
                const QString motorType = n.attrs.value("motorType", "standard");
                if (!QStringList{"standard", "sport"}.contains(motorType))
                    return fail("Неизвестный тип моторов ZMROBO.");
                bool valid = true;
                const auto start = strictNumbers(n.attrs.value("start", "60 60 0"), 3, 1, valid);
                const auto body =
                    strictNumbers(n.attrs.value("body", model == "Car" ? "39.2" : "18"), 1, 10, valid);
                const auto diameter =
                    strictNumbers(n.attrs.value("wheelDiameter", model == "Car" ? "65" : "56"), 1, 1, valid);
                const auto wear = strictNumbers(n.attrs.value("wear", "0"), 1, 1, valid);
                const auto motors = strictNumbers(n.attrs.value("motors", "1 3"), 2, 1, valid);
                const auto reverse = strictNumbers(n.attrs.value("reverse", "0 0"), 2, 1, valid);
                if (!valid)
                    return fail("Некорректные числовые настройки робота.");
                QJsonObject r{
                    {"id", robots.size()},
                    {"sourceId", sourceId},
                    {"platform", lego ? "ev3" : "zmrobo"},
                    {"controller", controller},
                    {"chassis", n.attrs.value("chassis", model == "Car"         ? "car"
                                                         : model == "M6"        ? "m6"
                                                         : motorType == "sport" ? "e6-sport"
                                                                                : "e6-standard")},
                    {"name",
                     n.attrs.value("name", QString("%1 %2").arg(controller).arg(robots.size() + 1)).left(80)},
                    {"bodySize", body[0]},
                    {"wheelDiameter", diameter[0]},
                    {"motorType", motorType},
                    {"wear", wear[0]},
                    {"x", start[0].toDouble() * 10},
                    {"y", start[1].toDouble() * 10},
                    {"angle", start[2]}};
                const int maxMotors = lego ? controller == "SPIKE" ? 6
                                             : controller == "NXT" ? 3
                                                                   : 4
                                           : ZMRobotData::motorCount(r);
                if (body[0].toDouble() < 100 || body[0].toDouble() > 700 || diameter[0].toDouble() < 20 ||
                    diameter[0].toDouble() > 200 || wear[0].toDouble() < 0 || wear[0].toDouble() > 100 ||
                    std::abs(start[0].toDouble()) > 5000 || std::abs(start[1].toDouble()) > 5000 ||
                    std::abs(start[2].toDouble()) > 360 || motors[0] == motors[1])
                    return fail("Недопустимые размеры, старт или моторные порты робота.");
                for (int j = 0; j < 2; ++j) {
                    const int port = motors[j].toInt();
                    if (port != motors[j].toDouble() || port < 1 || port > maxMotors ||
                        (reverse[j].toDouble() != 0 && reverse[j].toDouble() != 1))
                        return fail("Недопустимый моторный порт или направление.");
                    r[j == 0 ? "leftPort" : "rightPort"] = ZMRobotData::portName(port - 1);
                    r[j == 0 ? "reverseLeft" : "reverseRight"] = reverse[j].toInt() != 0;
                }
                r["sourceProgram"] = n.attrs.value("program");
                if (model == "Car")
                    r["drive"] =
                        QJsonObject{{"differential", n.attrs.value("differential", "true") == "true"}};
                for (const auto &key : {"bodyLength", "bodyWidth", "bodyOffsetX", "track"})
                    if (n.attrs.contains(key)) {
                        const auto value = strictNumbers(n.attrs[key], 1, 10, valid);
                        if (!valid)
                            return fail("Некорректная геометрия робота.");
                        r[key] = value[0];
                    }
                QJsonArray sensors;
                QJsonObject cells, deviceSettings;
                QSet<int> sensorPorts;
                for (const auto &d : n.children) {
                    if (d.tag == "device-settings") {
                        deviceSettings = jsonText(d);
                        r["deviceSettings"] = deviceSettings;
                    } else if (d.tag == "memory") {
                        for (const auto &cell : d.children) {
                            bool indexOk = false, valueOk = false;
                            const int index = cell.attrs.value("index").toInt(&indexOk);
                            const int value = cell.attrs.value("value").toInt(&valueOk);
                            if (!indexOk || !valueOk || index < 1 || index > ZMRobotData::MemoryCellCount ||
                                value < 0 || value > 4095)
                                return fail("Некорректная ячейка памяти ZMROBO.");
                            cells[QString::number(index)] = value;
                        }
                    } else if (d.tag == "claw") {
                        const auto pose = strictNumbers(d.attrs.value("pose"), 3, 1, valid);
                        const QString kind = d.attrs.value("kind");
                        if (!valid ||
                            !QStringList{"small", "large", "narrow", "straight", "gripper", "kicker"}
                                 .contains(kind))
                            return fail("Некорректный механизм ZMROBO.");
                        QJsonObject mechanism{
                            {"platform", r["platform"]},
                            {"type", kind == "gripper" || kind == "kicker" ? kind : "fixed"},
                            {"shape", kind},
                            {"x", pose[0].toDouble() * 10},
                            {"y", pose[1].toDouble() * 10},
                            {"angle", pose[2]},
                            {"ratio", 1}};
                        if (d.attrs.value("artworkPreset") == "static-claw-v1" &&
                            kind != "gripper" && kind != "kicker")
                            mechanism["artworkPreset"] = "static-claw-v1";
                        if (kind == "gripper" || kind == "kicker") {
                            bool ok = false;
                            const int port = d.attrs.value("motor").toInt(&ok);
                            if (!ok || port < 1 || port > maxMotors || port == motors[0].toInt() ||
                                port == motors[1].toInt())
                                return fail("Для механизма нужен свободный моторный порт.");
                            mechanism["port"] = ZMRobotData::portName(port - 1);
                        }
                        if (kind == "gripper") {
                            auto opening = strictNumbers(d.attrs.value("maxOpening", "50"), 1, 1, valid);
                            if (!valid || opening[0].toDouble() < 0 || opening[0].toDouble() > 180)
                                return fail("Некорректное раскрытие захвата.");
                            mechanism["maxOpening"] = opening[0];
                        } else if (kind == "kicker") {
                            const auto initial =
                                strictNumbers(d.attrs.value("initialAngle", "0"), 1, 1, valid);
                            const auto length = d.attrs.value("length", "short");
                            if (!valid || initial[0].toDouble() < 0 || initial[0].toDouble() > 360 ||
                                !QStringList{"short", "medium", "long", "extraLong"}.contains(length))
                                return fail("Некорректные параметры пиналки.");
                            mechanism["initialAngle"] = initial[0];
                            mechanism["lengthPreset"] = length;
                        }
                        r["mechanism"] = mechanism;
                    } else if (d.tag == "sensor") {
                        bool portOk = false;
                        const int port = d.attrs.value("port").toInt(&portOk);
                        const auto pose = strictNumbers(d.attrs.value("pose"), 3, 1, valid);
                        const QString kind = d.attrs.value("type");
                        const int maxSensors = lego ? controller == "SPIKE" ? 6 : 4
                                                    : ZMRobotData::sensorCount(r);
                        if (!valid || !portOk || port < 1 || port > maxSensors ||
                            sensorPorts.contains(port) || kind.isEmpty())
                            return fail("Некорректные настройки или повторяющийся порт датчика.");
                        sensorPorts.insert(port);
                        QJsonObject sensor{{"port", port},
                                           {"type", lego && kind == "sonar" ? "ultrasonic" : kind},
                                           {"platform", r["platform"]},
                                           {"controller", controller},
                                           {"x", pose[0].toDouble() * 10},
                                           {"y", pose[1].toDouble() * 10},
                                           {"angle", pose[2]}};
                        if (QStringList{"light", "color", "line"}.contains(kind) ||
                            d.attrs.contains("height")) {
                            bool heightOk = false;
                            const int height = d.attrs.value("height", "1").toInt(&heightOk);
                            if (!heightOk || height < 1 || height > 5)
                                return fail("Высота датчика должна быть от 1 до 5 модулей.");
                            sensor["heightModules"] = height;
                        }
                        sensor["direction"] = d.attrs.value("direction", "down");
                        sensors.append(sensor);
                    }
                }
                for (int j = 0; j < sensors.size(); ++j) {
                    auto sensor = sensors[j].toObject();
                    const auto perPort =
                        deviceSettings.value(QString::number(sensor["port"].toInt())).toObject();
                    if (!perPort.isEmpty())
                        sensor["settings"] = perPort;
                    sensors[j] = sensor;
                }
                r["sensors"] = sensors;
                if (!lego)
                    r["deviceSettings"] = deviceSettings;
                if (!lego)
                    r["cells"] = cells;
                robots.append(lego ? r : ZMRobotData::normalize(r));
            }
        }
    }
    for (int i = 0; i < items.size(); ++i) {
        auto o = items[i].toObject();
        const auto p = settings.value(o.value("id").toString()).toObject();
        for (auto it = p.begin(); it != p.end(); ++it)
            o[it.key()] = it.value();
        items[i] = o;
    }
    s["robots"] = robots;
    s["items"] = items;
    s["propSettings"] = settings;
    double maxX = 8000, maxY = 5000;
    for (const auto &v : items) {
        const auto o = v.toObject();
        maxX = std::max(maxX, o["x"].toDouble() + o["width"].toDouble() + 200);
        maxY = std::max(maxY, o["y"].toDouble() + o["height"].toDouble() + 200);
    }
    s["width"] = std::min(50000., maxX);
    s["height"] = std::min(50000., maxY);
    return s;
}

// Reuse the XML conversion for the original portable JSON schema so the two
// import paths cannot disagree about units, controller identities or mounting.
XmlNode sourceSceneNode(const QJsonObject &scene) {
    XmlNode root;
    root.tag = "zmrobo-scene";
    root.attrs = {{"version", "1.0"},
                  {"realistic", scene["realistic"].toBool() ? "true" : "false"},
                  {"fieldLocked", scene["fieldLocked"].toBool() ? "true" : "false"}};
    auto valueText = [](const QJsonValue &value) {
        return value.isString() ? value.toString()
               : value.isBool() ? value.toBool() ? QString("true") : QString("false")
                                : QString::number(value.toDouble(), 'g', 15);
    };
    auto listText = [&](const QJsonArray &values) {
        QStringList result;
        for (const auto &value : values)
            result.append(valueText(value));
        return result.join(' ');
    };
    auto jsonNode = [](const QString &tag, const QJsonValue &object) {
        XmlNode n;
        n.tag = tag;
        n.text = QString::fromUtf8(QJsonDocument(object.toObject()).toJson(QJsonDocument::Compact));
        return n;
    };
    XmlNode field;
    field.tag = "field";
    field.attrs["ballDiameter"] = valueText(scene.value("ballDiameter").toDouble(6.7));
    for (const auto &pair :
         QList<QPair<QString, QString>>{{"walls", "wall"}, {"segments", "segment"}, {"circles", "circle"}})
        for (const auto &row : scene[pair.first].toArray()) {
            XmlNode n;
            n.tag = pair.second;
            n.attrs["coords"] = listText(row.toArray());
            field.children.append(n);
        }
    const auto ids = scene["propIds"].toArray();
    const auto props = scene["props"].toArray();
    for (int i = 0; i < props.size(); ++i) {
        const auto row = props[i].toArray();
        XmlNode n;
        n.tag = "prop";
        n.attrs = {{"coords", listText({row[0], row[1]})}, {"kind", row[2].toString()}};
        if (i < ids.size())
            n.attrs["id"] = ids[i].toString();
        field.children.append(n);
    }
    for (const auto &entry : scene["shapes"].toArray()) {
        const auto shape = entry.toObject();
        XmlNode n;
        n.tag = "shape";
        n.attrs["type"] = shape["kind"].toString();
        QJsonArray points;
        for (const auto &point : shape["points"].toArray())
            for (const auto &coordinate : point.toArray())
                points.append(coordinate);
        n.attrs["points"] = listText(points);
        for (const auto &key : {"width", "stroke", "fill", "dash", "lineCap", "texture"})
            if (shape.contains(key) && !shape[key].isNull())
                n.attrs[key] = valueText(shape[key]);
        n.attrs["guide"] = shape["guide"].toBool() ? "True" : "False";
        if (shape["clip"].isArray())
            n.attrs["clip"] = listText(shape["clip"].toArray());
        field.children.append(n);
    }
    for (const auto &entry : scene["regions"].toArray()) {
        const auto region = entry.toObject();
        XmlNode n;
        n.tag = "region";
        for (const auto &key : {"id", "name", "kind", "color"})
            if (region.contains(key))
                n.attrs[key] = valueText(region[key]);
        n.attrs["rect"] = listText(region["rect"].toArray());
        n.attrs["visible"] = region["visible"].toBool(true) ? "true" : "false";
        field.children.append(n);
    }
    if (!scene["background"].toString().isEmpty()) {
        XmlNode n;
        n.tag = "image";
        n.attrs["format"] = "png";
        n.text = scene["background"].toString();
        if (scene["backgroundRect"].isArray())
            n.attrs["rect"] = listText(scene["backgroundRect"].toArray());
        field.children.append(n);
    }
    std::stable_partition(field.children.begin(), field.children.end(),
                          [](const XmlNode &node) { return node.tag != "shape"; });
    root.children.append(field);
    for (const auto &pair : QList<QPair<QString, QString>>{
             {"propSettings", "prop-settings"}, {"fieldProfile", "field-profile"}, {"task", "task"}})
        if (scene[pair.first].isObject())
            root.children.append(jsonNode(pair.second, scene[pair.first]));
    XmlNode robots;
    robots.tag = "robots";
    for (const auto &entry : scene["robots"].toArray()) {
        const auto r = entry.toObject();
        XmlNode n;
        n.tag = "robot";
        for (const auto &key :
             {"id", "name", "model", "motorType", "wear", "wheelDiameter", "program", "differential"})
            if (r.contains(key))
                n.attrs[key] = valueText(r[key]);
        n.attrs["body"] = valueText(r.value("bodySize").toDouble(18));
        n.attrs["start"] = listText(r["start"].toArray());
        n.attrs["motors"] = listText(r.value("wheels").toArray({1, 3}));
        const auto reverse = r["reversed"].toArray();
        n.attrs["reverse"] = listText({reverse[0].toBool() ? 1 : 0, reverse[1].toBool() ? 1 : 0});
        const auto sensors = r["sensors"].toObject();
        for (auto it = sensors.begin(); it != sensors.end(); ++it) {
            const auto data = it.value().toArray();
            XmlNode sensor;
            sensor.tag = "sensor";
            sensor.attrs = {{"port", it.key()},
                            {"type", data[0].toString()},
                            {"pose", listText({data[1], data[2], data[3]})}};
            if (data.size() > 4)
                sensor.attrs["height"] = valueText(data[4]);
            if (data.size() > 5)
                sensor.attrs["direction"] = data[5].toString();
            n.children.append(sensor);
        }
        if (r["claw"].isObject()) {
            const auto claw = r["claw"].toObject();
            XmlNode c;
            c.tag = "claw";
            c.attrs["pose"] = listText({claw["forward"], claw["right"], claw["angle"]});
            for (const auto &key : {"kind", "motor", "maxOpening", "initialAngle", "length"})
                if (claw.contains(key))
                    c.attrs[key] = valueText(claw[key]);
            n.children.append(c);
        }
        if (r["deviceSettings"].isObject())
            n.children.append(jsonNode("device-settings", r["deviceSettings"]));
        XmlNode memory;
        memory.tag = "memory";
        const auto cells = r["cells"].toObject();
        for (auto it = cells.begin(); it != cells.end(); ++it) {
            XmlNode cell;
            cell.tag = "cell";
            cell.attrs = {{"index", it.key()}, {"value", valueText(it.value())}};
            memory.children.append(cell);
        }
        n.children.append(memory);
        robots.children.append(n);
    }
    root.children.append(robots);
    return root;
}

QJsonObject parseTrik(const XmlNode &root, QStringList *warnings) {
    const XmlNode *world = nullptr;
    for (const auto &n : root.children)
        if (n.tag == "world")
            world = &n;
    if (!world)
        return {};
    auto s = blank();
    QJsonArray items, nodes;
    QList<QPointF> bounds;
    auto point = [&](const QString &raw) {
        const auto a = numbers(raw, 1);
        QPointF p(a.size() >= 2 ? a[0].toDouble() : 0, a.size() >= 2 ? a[1].toDouble() : 0);
        bounds.append(p);
        return p;
    };
    auto color = [](QString raw) {
        // TRIK XML already uses Qt #AARRGGBB.
        return QRegularExpression("^#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$").match(raw).hasMatch()
                   ? raw
                   : QString("#000000");
    };
    std::function<void(const XmlNode &, const XmlNode *)> paint = [&](const XmlNode &n,
                                                                      const XmlNode *style) {
        if (n.tag == "stylus") {
            for (const auto &c : n.children)
                paint(c, &n);
            return;
        }
        if (!QStringList{"line", "rectangle", "ellipse", "cubicBezier", "stylusLine"}.contains(n.tag)) {
            if (warnings)
                warnings->append("Пропущен рисунок TRIK: " + n.tag);
            return;
        }
        auto prop = [&](const QString &key, const QString &fallback) {
            return n.attrs.value(key, style ? style->attrs.value(key, fallback) : fallback);
        };
        auto a = point(n.attrs.value("begin")), b = point(n.attrs.value("end"));
        QJsonObject o{{"stroke", color(prop("stroke", "#000000"))},
                      {"color", color(prop("stroke", "#000000"))},
                      {"strokeWidth", std::max(.1, prop("stroke-width", "1").toDouble())},
                      {"fill", prop("fill-style", "none") == "solid" ? color(prop("fill", "#000000"))
                                                                     : QString("#00000000")},
                      {"dash", prop("stroke-style", "solid")},
                      {"lineCap", "round"}};
        const auto xy = [](const QPointF &p) { return QJsonArray{p.x(), p.y()}; };
        if (n.tag == "cubicBezier") {
            o["type"] = "curve";
            o["points"] =
                QJsonArray{xy(a), xy(point(n.attrs.value("cp1"))), xy(point(n.attrs.value("cp2"))), xy(b)};
        } else if (n.tag == "line" || n.tag == "stylusLine") {
            o["type"] = "line";
            o["points"] = QJsonArray{xy(a), xy(b)};
        } else {
            o["type"] = n.tag == "ellipse" ? "circle" : "rect";
            o["x"] = std::min(a.x(), b.x());
            o["y"] = std::min(a.y(), b.y());
            o["width"] = std::abs(a.x() - b.x());
            o["height"] = std::abs(a.y() - b.y());
        }
        items.append(o);
    };
    const XmlNode *sourceRobot = nullptr;
    for (const auto &g : world->children) {
        if (g.tag == "walls")
            for (const auto &n : g.children) {
                const auto a = point(n.attrs.value("begin")), b = point(n.attrs.value("end"));
                items.append(QJsonObject{
                    {"type", "wall"},
                    {"x", a.x()},
                    {"y", a.y()},
                    {"x2", b.x()},
                    {"y2", b.y()},
                    {"strokeWidth",
                     std::max(1., n.attrs.value("stroke-width", n.attrs.value("width", "5")).toDouble())},
                    {"color", "#888888"}});
            }
        else if (g.tag == "skittles" || g.tag == "balls")
            for (const auto &n : g.children) {
                auto p = point(n.attrs.value("x") + ":" + n.attrs.value("y"));
                const auto id = n.attrs.value("id", n.tag + QString::number(items.size() + 1));
                items.append(QJsonObject{{"type", g.tag == "balls" ? "ball" : "can"},
                                         {"id", id},
                                         {"x", p.x()},
                                         {"y", p.y()},
                                         {"radius", 10},
                                         {"color", "#dddddd"}});
                const double radius = std::max(1., n.attrs.value("radius", "10").toDouble());
                bounds.append(QPointF(p.x() - radius, p.y() - radius));
                bounds.append(QPointF(p.x() + radius, p.y() + radius));
            }
        else if (g.tag == "colorFields")
            for (const auto &n : g.children)
                paint(n, nullptr);
        else if (g.tag == "regions")
            for (const auto &n : g.children) {
                auto p = point(n.attrs.value("x") + ":" + n.attrs.value("y"));
                const double w = n.attrs.value("width").toDouble(), h = n.attrs.value("height").toDouble();
                bounds.append(QPointF(p.x() + w, p.y() + h));
                items.append(QJsonObject{{"type", "zone"},
                                         {"id", n.attrs.value("id")},
                                         {"name", n.attrs.value("text", n.attrs.value("id"))},
                                         {"kind", n.attrs.value("type", "rectangle")},
                                         {"x", p.x()},
                                         {"y", p.y()},
                                         {"width", w},
                                         {"height", h},
                                         {"color", color(n.attrs.value("color", "#cc44aa"))},
                                         {"visible", n.attrs.value("visible", "true") == "true"}});
            }
        else if (g.tag == "constraints")
            for (const auto &n : g.children)
                nodes.append(ast(n));
        else if (g.tag == "robot")
            sourceRobot = &g;
        else if (g.tag == "images" && !g.children.isEmpty() && warnings)
            warnings->append("Фоновые изображения TRIK не перенесены.");
    }
    for (const auto &g : root.children) {
        if (g.tag == "constraints") {
            nodes = {};
            for (const auto &n : g.children)
                nodes.append(ast(n));
        }
        if (g.tag == "robots" && !sourceRobot)
            for (const auto &n : g.children)
                if (n.tag == "robot") {
                    sourceRobot = &n;
                    break;
                }
    }
    QPointF start;
    double angle = 0;
    if (sourceRobot) {
        bool marker = false;
        for (const auto &n : sourceRobot->children)
            if (n.tag == "startPosition") {
                start = point(n.attrs.value("x") + ":" + n.attrs.value("y"));
                angle = n.attrs.value("direction", "0").toDouble();
                marker = true;
            }
        if (!marker && sourceRobot->attrs.contains("position")) {
            start = point(sourceRobot->attrs["position"]) + QPointF(25, 25);
            angle = sourceRobot->attrs.value("direction", "0").toDouble();
        }
    }
    bounds.append(start);
    double loX = bounds.first().x(), hiX = loX, loY = bounds.first().y(), hiY = loY;
    for (const auto &p : bounds) {
        loX = std::min(loX, p.x());
        hiX = std::max(hiX, p.x());
        loY = std::min(loY, p.y());
        hiY = std::max(hiY, p.y());
    }
    const double scale = std::min({.35, 1600 / std::max(1., hiX - loX), 1250 / std::max(1., hiY - loY)});
    const auto map = [&](QPointF p) {
        return QPointF((400 + (p.x() - (loX + hiX) / 2) * scale) * 10,
                       (250 + (p.y() - (loY + hiY) / 2) * scale) * 10);
    };
    double maxX = 8000, maxY = 5000;
    for (int i = 0; i < items.size(); ++i) {
        auto o = items[i].toObject();
        if (o.contains("x")) {
            auto p = map(QPointF(o["x"].toDouble(), o["y"].toDouble()));
            o["x"] = p.x();
            o["y"] = p.y();
        }
        if (o.contains("x2")) {
            auto p = map(QPointF(o["x2"].toDouble(), o["y2"].toDouble()));
            o["x2"] = p.x();
            o["y2"] = p.y();
        }
        if (o.contains("points")) {
            QJsonArray out;
            for (const auto &v : o["points"].toArray()) {
                const auto a = v.toArray();
                auto p = map(QPointF(a[0].toDouble(), a[1].toDouble()));
                out.append(QJsonArray{p.x(), p.y()});
            }
            o["points"] = out;
        }
        for (const auto &key : {QString("width"), QString("height"), QString("strokeWidth")})
            if (o.contains(key))
                o[key] = o[key].toDouble() * scale * 10;
        if (o["type"].toString() == "can" || o["type"].toString() == "ball")
            o["radius"] = o["type"].toString() == "can" ? 33 : 33.5;
        maxX = std::max(maxX, o["x"].toDouble() + o["width"].toDouble() + 200);
        maxY = std::max(maxY, o["y"].toDouble() + o["height"].toDouble() + 200);
        items[i] = o;
    }
    auto r = robot();
    start = map(start);
    r["x"] = start.x();
    r["y"] = start.y();
    r["angle"] = angle;
    r["bodyLength"] = std::max(100., 500 * scale);
    r["bodyWidth"] = std::max(100., 500 * scale);
    if (sourceRobot)
        for (const auto &group : sourceRobot->children)
            if (group.tag == "sensors")
                for (const auto &n : group.children) {
                    QString type = n.attrs.value("type").section("::", -1);
                    type = type.contains("RangeSensor") || type.contains("SonarSensor") ? "ultrasonic"
                           : type.contains("LightSensor") || type.contains("LineSensor") ||
                                   type.startsWith("ColorSensor")
                               ? "color"
                               : "";
                    auto match = QRegularExpression("^(\\d+)").match(n.attrs.value("port"));
                    const int port = match.hasMatch() ? match.captured(1).toInt() : 0;
                    if (type.isEmpty() || port < 1 || port > 4) {
                        if (warnings)
                            warnings->append("Пропущен датчик TRIK вне конфигурации EV3: " +
                                             n.attrs.value("port"));
                        continue;
                    }
                    const auto pose = numbers(n.attrs.value("position", "25:25"), 1);
                    if (pose.size() != 2)
                        continue;
                    auto sensors = r["sensors"].toArray();
                    sensors.append(QJsonObject{{"type", type},
                                               {"port", port},
                                               {"x", (pose[0].toDouble() - 25) * scale * 10},
                                               {"y", (pose[1].toDouble() - 25) * scale * 10},
                                               {"angle", n.attrs.value("direction", "0").toDouble()}});
                    r["sensors"] = sensors;
                }
    s["items"] = items;
    s["robots"] = QJsonArray{r};
    s["width"] = std::min(50000., maxX);
    s["height"] = std::min(50000., maxY);
    s["title"] = "Импортированный полигон TRIK";
    if (!nodes.isEmpty())
        s["task"] = QJsonObject{
            {"kind", "custom"}, {"nodes", nodes}, {"aliases", QJsonObject{}}, {"coordinateUnit", "cm"}};
    if (warnings && scale < .35)
        warnings->append("Большой полигон TRIK уменьшен с сохранением пропорций.");
    return s;
}

QString coords(const QJsonArray &a, double factor = .1) {
    QStringList out;
    for (const auto &v : a)
        out.append(QString::number(v.toDouble() * factor, 'g', 14));
    return out.join(' ');
}
} // namespace

QString FieldLibrary::resourceDirectory() {
    QStringList candidates{ApplicationPaths::dataDirectory() + "/resources/fields",
                           QDir::currentPath() + "/resources/fields"};
#ifdef STUDIO_SOURCE_DIR
    candidates.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/fields");
#endif
    for (const auto &p : candidates)
        if (QFileInfo::exists(p + "/catalog.json"))
            return p;
    return candidates.first();
}

QString FieldLibrary::fileFilter() {
    return "Полигоны EV3 / ZMROBO / TRIK (*.ev3field *.json *.xml)";
}

QList<FieldPreset> FieldLibrary::all(const QString &mode) {
    QList<FieldPreset> out;
    if (mode == "polygons")
        for (const auto &id : {QString("empty"), QString("crossings")}) {
            FieldPreset p;
            p.id = id;
            p.title = id == "empty" ? "Пустое поле" : "Линия с перекрёстками";
            p.category = category("free");
            p.variants = QStringList{id};
            out.append(p);
        }
    QFile f(resourceDirectory() + "/catalog.json");
    if (f.open(QIODevice::ReadOnly))
        for (const auto &v : QJsonDocument::fromJson(f.readAll()).array()) {
            const auto o = v.toObject();
            if (o["taskOnly"].toBool() && mode != "tasks")
                continue;
            FieldPreset p;
            p.id = o["id"].toString();
            p.title = o["title"].toString();
            p.category = category(o["family"].toString());
            p.taskOnly = o["taskOnly"].toBool();
            p.mutableVariants = QStringList{"rallyCircle", "rallyEight", "rallyHard", "rallyExtreme",
                                            "mazeBeginner", "mazeReturn", "ringMacro", "travelJunior",
                                            "travelSenior", "rescue",     "slalom",    "twins"}
                                    .contains(p.id);
            for (const auto &a : o["variants"].toArray())
                p.variants.append(a.toString());
            const auto s = readJson(resourceDirectory() + "/" + o["file"].toString(), nullptr);
            p.description = s["description"].toString();
            p.ruleText = p.description;
            out.append(p);
        }
    FieldPreset tennis;
    tennis.id = "tennis";
    tennis.title = "Теннис · 2 робота";
    tennis.category = category("tennis");
    tennis.variants = QStringList{"tennis"};
    tennis.description = "Перекатывай мячи на сторону соперника и защищай свою половину. Назначь отдельную "
                         "программу каждому из двух роботов.\n\n"
                         "Старт. Роботы стоят лицом друг к другу напротив крайних мячей. На поле 200 × 100 "
                         "см — шесть мячей.\n\n"
                         "Условия. Автономное движение. Габарит каждого робота с неподвижными клешнями — не "
                         "более 20 × 20 см и не меняется в сете. "
                         "Толкать мячи можно корпусом; моторные захваты и пиналки запрещены. Нельзя "
                         "пересекать дальнюю границу нейтральной зоны.\n\n"
                         "Сет — до 60 секунд, матч — до двух побед. Реалистичность — 75%. Результат "
                         "учитывает мячи на половинах, голы, ауты и штрафы. "
                         "Мячи на разметке и в нейтральной зоне очков не дают. Спорный боковой аут, клинч и "
                         "ничью оценивает судья.\n\n"
                         "Основа: присланные выдержки регламента «Теннис»; сохранены расстановка и "
                         "разрешение на неподвижные клешни. "
                         "Размер мяча задаётся его выбранным типом. Автоматически проверяется один сет; "
                         "история матча и решения судьи ведутся отдельно.";
    tennis.ruleText = tennis.description;
    out.append(tennis);
    if (mode == "tasks") {
        FieldPreset p;
        p.id = "crossings";
        p.title = "Линия с перекрёстками";
        p.category = category("free");
        p.variants = QStringList{p.id};
        out.append(p);
    }
    return out;
}

QJsonObject FieldLibrary::compactBounds(const QJsonObject &scene, double margin) {
    if (scene.isEmpty() || scene["items"].toArray().isEmpty() ||
        !scene["backgroundImage"].toString().isEmpty() || scene["backgroundRect"].toArray().size() == 4)
        return scene;
    if (!std::isfinite(margin) || margin < 0 || margin > 10)
        margin = .15;
    CourseExtent extent;
    for (const auto &v : scene["items"].toArray())
        if (v.isObject())
            includeCourseItem(extent, v.toObject());
    // A blank course with only a robot is still a useful free construction area.
    if (!extent.present || !extent.valid)
        return scene;
    for (const auto &v : scene["robots"].toArray())
        if (v.isObject())
            includeCourseRobot(extent, v.toObject());
    if (!extent.valid)
        return scene;
    const double width = std::max(100., extent.rect.width() * (1 + 2 * margin));
    const double height = std::max(100., extent.rect.height() * (1 + 2 * margin));
    if (!std::isfinite(width) || !std::isfinite(height) || width > 50000 || height > 50000)
        return scene;
    auto result = scene;
    result["fieldOriginX"] = extent.rect.center().x() - width / 2;
    result["fieldOriginY"] = extent.rect.center().y() - height / 2;
    result["width"] = width;
    result["height"] = height;
    return result;
}

QJsonObject FieldLibrary::load(const QString &rawId, int variant, const QString &mode, QString *error) {
    if (error)
        error->clear();
    QString id = rawId;
    id.remove(QRegularExpression("^course:"));
    QJsonObject s;
    if (id == "empty" || id == "crossings" || id == "tennis") {
        s = blank();
        QJsonArray items;
        auto r = robot();
        if (id == "crossings") {
            s["title"] = "Линия с перекрёстками";
            for (int y : {1500, 2500, 3500})
                items.append(QJsonObject{{"type", "line"},
                                         {"x", 1200},
                                         {"y", y},
                                         {"x2", 6800},
                                         {"y2", y},
                                         {"strokeWidth", 25},
                                         {"color", "#111111"}});
            for (int x : {2000, 4000, 6000})
                items.append(QJsonObject{{"type", "line"},
                                         {"x", x},
                                         {"y", 1000},
                                         {"x2", x},
                                         {"y2", 4000},
                                         {"strokeWidth", 25},
                                         {"color", "#111111"}});
            r["x"] = 2000;
            r["y"] = 2500;
        }
        if (id == "tennis") {
            s["title"] = "Теннис · 2 робота";
            for (const auto &a : QList<QJsonArray>{{2495, 1995, 5505, 1995},
                                                   {5505, 1995, 5505, 3005},
                                                   {5505, 3005, 2495, 3005},
                                                   {2495, 3005, 2495, 1995}})
                items.append(QJsonObject{{"type", "wall"},
                                         {"x", a[0]},
                                         {"y", a[1]},
                                         {"x2", a[2]},
                                         {"y2", a[3]},
                                         {"strokeWidth", 10},
                                         {"color", "#888888"}});
            for (int x : {3000, 4125})
                for (int y : {2000, 2850})
                    items.append(QJsonObject{{"type", "rect"},
                                             {"x", x},
                                             {"y", y},
                                             {"width", 875},
                                             {"height", 150},
                                             {"fill", "#2db432"},
                                             {"color", "#2db432"},
                                             {"strokeWidth", 0}});
            for (int x : {3875, 4075})
                items.append(QJsonObject{{"type", "rect"},
                                         {"x", x},
                                         {"y", 2000},
                                         {"width", 50},
                                         {"height", 1000},
                                         {"fill", "#000000"},
                                         {"color", "#000000"},
                                         {"strokeWidth", 0}});
            for (int i = 0; i < 6; ++i)
                items.append(QJsonObject{{"type", "ball"},
                                         {"id", QString("ball%1").arg(i + 1)},
                                         {"x", i < 3 ? 3821.5 : 4178.5},
                                         {"y", i < 3 ? 2382.5 + i * 157 : 2303.5 + (i - 3) * 157},
                                         {"radius", 28.5},
                                         {"ballType", "tennis"},
                                         {"color", "#d4e53c"}});
            r["x"] = 3069.62962962963;
            r["y"] = 2696.5;
            auto r2 = robot(1);
            r2["x"] = 4930.37037037037;
            r2["y"] = 2303.5;
            r2["angle"] = 180;
            s["robots"] = QJsonArray{r, r2};
            s["task"] = QJsonObject{
                {"kind", "tennis"},
                {"version", 1},
                {"nodes", QJsonArray{}},
                {"title", s["title"]},
                {"limitSeconds", 60},
                {"tennis", QJsonObject{{"field", QJsonArray{300, 200, 200, 100}},
                                       {"players", QJsonArray{"robot1", "robot2"}}}},
                {"match", QJsonObject{{"sets", QJsonArray{}}}},
                {"note",
                 "Автоматическая оценка сета. Спорный аут, клинч и ничья передаются на решение судьи."}};
            for (const auto &p : all("tasks"))
                if (p.id == "tennis") {
                    s["description"] = p.ruleText;
                    auto task = s["task"].toObject();
                    task["description"] = p.ruleText;
                    s["task"] = task;
                }
        } else
            s["robots"] = QJsonArray{r};
        s["items"] = items;
    } else {
        QString filename;
        QFile catalog(resourceDirectory() + "/catalog.json");
        if (catalog.open(QIODevice::ReadOnly))
            for (const auto &v : QJsonDocument::fromJson(catalog.readAll()).array()) {
                const auto p = v.toObject();
                const auto variants = p["variants"].toArray();
                if (p["id"].toString() == id && !variants.isEmpty())
                    filename = variants[(std::max(1, variant) - 1) % variants.size()].toString();
            }
        if (filename.isEmpty()) {
            if (error)
                *error = "Неизвестный полигон: " + id;
            return {};
        }
        s = readJson(resourceDirectory() + "/" + filename, error);
        if (s.isEmpty())
            return s;
        // The first ten seeds ship as offline fallbacks for minimal installations.
        // Never execute code from a project or a field imported by the user.
        if (variant > 10 && s["courseRules"].toObject()["rallyVersion"].toInt() == 7) {
            const QDir root(ApplicationPaths::dataDirectory());
            const auto script = root.filePath("resources/fields/rally-v7.cjs");
            const auto node = ApplicationPaths::nodeExecutable(QDir(root.filePath("runtime/zmrobo3d")));
            if (QFileInfo(script).isFile() && QFileInfo(node).isExecutable()) {
                QProcess process;
                auto env = QProcessEnvironment::systemEnvironment();
                env.remove("NODE_OPTIONS");
                env.remove("NODE_PATH");
                process.setProcessEnvironment(env);
                process.setWorkingDirectory(root.absolutePath());
                process.start(node, {script, id, QString::number(variant)});
                if (process.waitForFinished(1800) && process.exitStatus() == QProcess::NormalExit &&
                    process.exitCode() == 0) {
                    auto field = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
                    auto robots = s["robots"].toArray();
                    const auto pose = field["startPosition"].toArray();
                    if (field["id"].toString() == id && pose.size() == 3 && !robots.isEmpty() &&
                        field["seed"].toInt() == variant && !field["items"].toArray().isEmpty()) {
                        auto robot = robots.first().toObject();
                        robot["x"] = pose[0].toDouble();
                        robot["y"] = pose[1].toDouble();
                        robot["angle"] = pose[2].toDouble();
                        robots[0] = robot;
                        field["robots"] = robots;
                        s = field;
                    }
                } else if (process.state() != QProcess::NotRunning) {
                    process.kill();
                    process.waitForFinished(300);
                }
            }
            variant = s["seed"].toInt(variant);
        }
    }
    // These bundled courses predate the measured LEGO artwork. Migrate only
    // their exact old stock dimensions; imported files and custom profiles are
    // loaded through loadFile and are never rewritten here.
    auto presetRobots = s["robots"].toArray();
    for (int i = 0; i < presetRobots.size(); ++i) {
        auto r = presetRobots[i].toObject();
        if (r["bodyLength"].toDouble() == 160 && r["bodyWidth"].toDouble() == 120 &&
            !RobotGeometry::isCar(r)) {
            r["bodyLength"] = 124;
            r["bodyWidth"] = 164;
            if (r.contains("bodyOffsetX") && std::abs(r["bodyOffsetX"].toDouble() + .252 * 160) < 1e-8)
                r["bodyOffsetX"] = -.252 * 124;
            presetRobots[i] = r;
        }
    }
    s["robots"] = presetRobots;
    s["fieldProfile"] = QJsonObject{{"id", id}, {"mode", mode}, {"seed", std::max(1, variant)}};
    s["seed"] = std::max(1, variant);
    s["fieldLocked"] = mode != "polygons";
    s["training"] = false;
    if (mode == "polygons") {
        s.remove("task");
        s.remove("courseRules");
        s["realistic"] = false;
        s["wear"] = 25;
    } else {
        s["realistic"] = true;
        s["wear"] = 75;
    }
    alignTennisStarts(s);
    return compactBounds(s);
}

void FieldLibrary::alignTennisStarts(QJsonObject &scene) {
    const auto task = scene.value("task").toObject();
    if (task["kind"].toString() != "tennis" &&
        scene.value("fieldProfile").toObject()["id"].toString() != "tennis")
        return;
    const auto field = task["tennis"].toObject()["field"].toArray();
    const double left = field.size() == 4 ? field[0].toDouble() * 10 : 3000,
                 top = field.size() == 4 ? field[1].toDouble() * 10 : 2000,
                 right = left + (field.size() == 4 ? field[2].toDouble() * 10 : 2000);
    double radius = 28.5;
    for (const auto &v : scene["items"].toArray())
        if (v.toObject()["type"].toString() == "ball") {
            radius = v.toObject()["radius"].toDouble(28.5);
            break;
        }
    auto robots = scene["robots"].toArray();
    for (int i = 0; i < std::min(2, int(robots.size())); ++i) {
        auto r = robots[i].toObject();
        const double length = r["bodyLength"].toDouble(124),
                     offset = r["bodyOffsetX"].toDouble(-.252 * length);
        r["bodyOffsetX"] = offset;
        const auto mechanism = r["mechanism"].toObject();
        auto footprint = RobotGeometry::path(
            RobotGeometry::bodyParts(r, RobotGeometry::drive(r)["initialSteeringAngle"].toDouble(),
                                     mechanism["initialAngle"].toDouble()));
        for (const auto &v : r["sensors"].toArray())
            footprint.addPath(SensorGeometry::mountedBody(v.toObject()));
        const double rear = footprint.boundingRect().left();
        r["x"] = i == 0 ? left - rear : right + rear;
        r["y"] = top + (i == 0 ? 725 - radius : 275 + radius);
        r["angle"] = i * 180;
        robots[i] = r;
    }
    scene["robots"] = robots;
}

QJsonObject FieldLibrary::withRobots(const QJsonObject &imported, const QJsonArray &currentRobots,
                                     bool takeSourceStarts) {
    auto result = imported;
    const auto starts = imported["robotStarts"].toArray(imported["robots"].toArray());
    result["robotStarts"] = starts;
    auto robots = currentRobots;
    for (int i = 0; takeSourceStarts && i < robots.size() && i < starts.size(); ++i) {
        auto robot = robots[i].toObject();
        const auto source = starts[i].toObject();
        for (const auto &key : {"x", "y", "angle", "sourceId"})
            if (source.contains(key))
                robot[key] = source[key];
        robots[i] = robot;
    }
    result["robots"] = robots;
    // A field-only import never replaces the caller's program assignments.
    result.remove("importedPrograms");
    return result;
}

QJsonObject FieldLibrary::fieldOnly(const QJsonObject &scene) {
    auto starts = scene["robotStarts"].toArray();
    if (starts.isEmpty()) starts = scene["robots"].toArray();
    QJsonArray poses;
    for (const auto &entry : starts) {
        const auto start = entry.toObject();
        if (!start["x"].isDouble() || !start["y"].isDouble()) continue;
        QJsonObject pose{{"x", start["x"]}, {"y", start["y"]}, {"angle", start["angle"].toDouble()}};
        const auto sourceId = start["sourceId"].toString();
        if (!sourceId.isEmpty()) pose["sourceId"] = sourceId;
        else if (start["id"].isDouble()) pose["sourceId"] = QString("r%1").arg(start["id"].toInt() + 1);
        poses.append(pose);
    }
    auto field = scene;
    field["robotStarts"] = poses;
    field["robots"] = QJsonArray{};
    field.remove("importedPrograms");
    field.remove("programs");
    return field;
}

QJsonObject FieldLibrary::loadFile(const QString &path, QString *error, QStringList *warnings) {
    if (error)
        error->clear();
    if (warnings)
        warnings->clear();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return {};
    }
    if (f.size() > 16000000) {
        if (error)
            *error = "Файл поля больше 16 МБ.";
        return {};
    }
    const auto data = f.readAll();
    if (!data.trimmed().startsWith('<')) {
        QJsonParseError e;
        auto d = QJsonDocument::fromJson(data, &e);
        const auto envelope = d.object();
        if (e.error != QJsonParseError::NoError || !d.isObject()) {
            if (error)
                *error = "Некорректный JSON поля: " + e.errorString();
            return {};
        }
        const bool portable = envelope["format"].toString() == "zmrobo-project";
        if (portable && envelope["version"].toInt() != 1) {
            if (error)
                *error = "Неподдерживаемая версия проекта ZMROBO.";
            return {};
        }
        auto scene = envelope;
        if (scene.contains("scene"))
            scene = scene["scene"].toObject();
        if (scene.contains("field"))
            scene = scene["field"].toObject();
        QJsonObject imported;
        if (scene["items"].isArray() && scene["robots"].isArray())
            imported = scene;
        else if (scene["robots"].isArray() && scene["walls"].isArray() && scene["shapes"].isArray() &&
                 scene["segments"].isArray() && scene["circles"].isArray())
            imported = parseZm(sourceSceneNode(scene), warnings, error);
        if (imported.isEmpty()) {
            if (error && error->isEmpty())
                *error = "Файл не содержит поддерживаемой сцены RoboMost или ZMROBO.";
            return {};
        }
        if (hasRemovedController(imported)) {
            if (error)
                *error = "Контроллер H-RCU больше не поддерживается в RoboMost.";
            return {};
        }
        if (portable) {
            if (!envelope["programs"].isObject()) {
                if (error)
                    *error = "В проекте ZMROBO отсутствует таблица программ.";
                return {};
            }
            const auto programs = envelope["programs"].toObject();
            QJsonArray sources;
            for (const auto &entry : imported["robots"].toArray()) {
                const auto robot = entry.toObject();
                const auto key = robot["sourceId"].toString();
                if (!programs.contains(key)) {
                    if (error)
                        *error = "В проекте отсутствует программа участника: " + key;
                    return {};
                }
                const auto value = programs[key];
                if (value.isNull())
                    continue;
                const auto p = value.toObject();
                const auto kind = p["kind"].toString(), name = p["name"].toString();
                if (!value.isObject() || !QStringList{"python", "blocks"}.contains(kind) ||
                    !p["source"].isString() || p["source"].toString().toUtf8().size() > 400000 ||
                    !p["name"].isString() || name.isEmpty() || name.size() > 160 || name.contains('/') ||
                    name.contains('\\') || name.contains(QChar(0))) {
                    if (error)
                        *error = "Некорректная встроенная программа: " + key;
                    return {};
                }
                QJsonObject source{{"robot", robot["id"]},
                                   {"sourceId", key},
                                   {"name", name},
                                   {"kind", kind},
                                   {"source", p["source"]}};
                if (kind == "blocks") {
                    const auto block = p["project"].toObject();
                    if (block["format"].toString() != "zmrobo-blocks" || block["version"].toInt() != 1 ||
                        !block["workspace"].isObject() || block["controller"] != robot["controller"] ||
                        QJsonDocument(block).toJson(QJsonDocument::Compact).size() > 2000000) {
                        if (error)
                            *error = "Некорректный исходный проект блоков: " + key;
                        return {};
                    }
                    source["blockProject"] = block;
                }
                sources.append(source);
            }
            imported["importedPrograms"] = sources;
            imported["sourceFormat"] = "zmrobo-project";
        }
        return imported;
    }

    if (data.size() > 4000000 ||
        QRegularExpression("<!\\s*(DOCTYPE|ENTITY)\\b", QRegularExpression::CaseInsensitiveOption)
            .match(QString::fromUtf8(data))
            .hasMatch()) {
        if (error)
            *error = "XML больше 4 МБ или содержит запрещённые DTD/ENTITY.";
        return {};
    }
    QXmlStreamReader r(data);
    r.readNextStartElement();
    auto root = readNode(r);
    if (r.hasError()) {
        if (error)
            *error = "Ошибка XML: " + r.errorString();
        return {};
    }
    if (root.tag == "zmrobo-scene")
        return parseZm(root, warnings, error);
    if (root.tag == "root") {
        const auto scene = parseTrik(root, warnings);
        if (!scene.isEmpty())
            return scene;
    }
    if (error)
        *error = "Неизвестный XML: ожидается zmrobo-scene. Файл TRIK сначала сохраните в ZMROBO в формате "
                 "сцены XML.";
    return {};
}

bool FieldLibrary::saveXml(const QString &path, const QJsonObject &scene, QString *error) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    QXmlStreamWriter w(&f);
    w.setAutoFormatting(true);
    w.writeStartDocument();
    w.writeStartElement("zmrobo-scene");
    w.writeAttribute("version", "1.0");
    w.writeAttribute("realistic", scene["realistic"].toBool() ? "true" : "false");
    w.writeAttribute("fieldLocked", scene["fieldLocked"].toBool() ? "true" : "false");
    w.writeStartElement("field");
    double diameter = scene["ballDiameter"].toDouble(67) / 10;
    for (const auto &v : scene["items"].toArray()) {
        const auto o = v.toObject();
        if (o["type"].toString() == "ball") {
            diameter = std::clamp(o["radius"].toDouble(33.5) / 5, 4., 6.7);
            break;
        }
    }
    w.writeAttribute("ballDiameter", QString::number(diameter));
    const auto image = scene["backgroundImage"].toString();
    if (image.startsWith("data:image/") && image.contains(";base64,")) {
        w.writeStartElement("image");
        w.writeAttribute("format", image.mid(11).section(';', 0, 0));
        if (scene["backgroundRect"].toArray().size() == 4)
            w.writeAttribute("rect", coords(scene["backgroundRect"].toArray()));
        w.writeCharacters(image.section(',', 1));
        w.writeEndElement();
    }
    for (const auto &v : scene["items"].toArray()) {
        const auto o = v.toObject();
        const QString type = o["type"].toString();
        const double x = o["x"].toDouble(), y = o["y"].toDouble();
        if (type == "zone") {
            w.writeStartElement("region");
            for (const auto &k : {QString("id"), QString("name"), QString("kind")})
                w.writeAttribute(k, o[k].toString(k == "kind" ? "rectangle" : ""));
            w.writeAttribute("rect", coords({x, y, o["width"], o["height"]}));
            w.writeAttribute("visible", o["visible"].toBool(true) ? "true" : "false");
            w.writeAttribute("color", cssColor(o["color"].toString("#bb55aa")));
        } else if (type == "ball" || type == "can") {
            w.writeStartElement("prop");
            w.writeAttribute("kind", type);
            w.writeAttribute("coords", coords({x, y}));
            if (o.contains("id"))
                w.writeAttribute("id", o["id"].toString());
        } else if ((type == "circle" || type == "ellipse") && o["solid"].toBool()) {
            w.writeStartElement("circle");
            const double radius = o["radius"].toDouble(o["width"].toDouble() / 2);
            w.writeAttribute("coords", o.contains("radius") ? coords({x, y, radius})
                                                            : coords({x + radius, y + radius, radius}));
        } else if (type == "wall") {
            w.writeStartElement(o.contains("x2") ? "segment" : "wall");
            w.writeAttribute("coords", o.contains("x2") ? coords({x, y, o["x2"], o["y2"],
                                                                  o.value("strokeWidth").toDouble(10)})
                                                        : coords({x, y, o["width"], o["height"]}));
        } else {
            w.writeStartElement("shape");
            QString kind = type == "curvedWall"                      ? "cubicBezierWall"
                           : type == "curve"                         ? "cubicBezier"
                           : type == "rect"                          ? "rectangle"
                           : (type == "circle" || type == "ellipse") ? "ellipse"
                           : type == "polygon"                       ? "triangle"
                                                                     : "line";
            w.writeAttribute("type", kind);
            QJsonArray p = o["points"].toArray();
            if (p.isEmpty() && FieldGeometry::isCurve(type))
                p = QJsonArray{QJsonArray{x, y},
                               QJsonArray{o["cx1"].toDouble(x + 100), o["cy1"].toDouble(y - 100)},
                               QJsonArray{o["cx2"].toDouble(o["x2"].toDouble() - 100), o["cy2"].toDouble(o["y2"].toDouble() + 100)},
                               QJsonArray{o["x2"], o["y2"]}};
            if (p.isEmpty())
                p = QJsonArray{QJsonArray{x, y},
                               QJsonArray{x + o["width"].toDouble(o["x2"].toDouble() - x),
                                          y + o["height"].toDouble(o["y2"].toDouble() - y)}};
            if (FieldGeometry::isCurve(type) && p.size() == 4)
                p = QJsonArray{p[0], p[3], p[1], p[2]};
            QJsonArray flat;
            for (const auto &a : p)
                for (const auto &b : a.toArray())
                    flat.append(b);
            w.writeAttribute("points", coords(flat));
            w.writeAttribute("width", QString::number(o["strokeWidth"].toDouble(10) / 10));
            w.writeAttribute("stroke", cssColor(o.value("stroke").toString(o["color"].toString("#111111"))));
            if (o["fill"].toString() != "#00000000" && !o["fill"].toString().isEmpty())
                w.writeAttribute("fill", cssColor(o["fill"].toString()));
            w.writeAttribute("guide", o["guide"].toBool() ? "True" : "False");
            w.writeAttribute("lineCap", o["lineCap"].toString("round"));
            w.writeAttribute("dash", o["dash"].toString("solid"));
            if (o["clip"].toArray().size() == 4)
                w.writeAttribute("clip", coords(o["clip"].toArray()));
            if (o["texture"].toString() == "stones")
                w.writeAttribute("texture", "stones");
        }
        w.writeEndElement();
    }
    w.writeEndElement();
    const auto text = [&](const QString &tag, const QJsonObject &o) {
        if (o.isEmpty())
            return;
        w.writeTextElement(tag, QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
    };
    auto profile = scene["fieldProfile"].toObject();
    if (QStringList{"empty", "crossings", "tennis"}.contains(profile["id"].toString()))
        profile.remove("id");
    text("field-profile", profile);
    auto task = scene["task"].toObject();
    if (!scene["courseRules"].toObject().isEmpty())
        task = QJsonObject{{"kind", "course"}, {"formatVersion", 1}, {"course", scene["courseRules"]}};
    auto aliases = task.value("aliases").toObject();
    auto sourceRobots = scene["robots"].toArray();
    if (sourceRobots.isEmpty()) sourceRobots = scene["robotStarts"].toArray();
    for (int i = 0; i < sourceRobots.size(); ++i) {
        const auto r = sourceRobots[i].toObject();
        aliases[QString("robot%1").arg(i + 1)] =
            r["sourceId"].toString(QString("r%1").arg(r["id"].toInt() + 1));
    }
    if (task.value("nodes").isArray())
        task["aliases"] = aliases;
    if (task.value("kind").toString() == "tennis") {
        auto cfg = task["tennis"].toObject();
        QJsonArray players;
        for (const auto &v : sourceRobots) {
            const auto r = v.toObject();
            players.append(r["sourceId"].toString(QString("r%1").arg(r["id"].toInt() + 1)));
        }
        cfg["players"] = players;
        task["tennis"] = cfg;
    }
    text("task", task);
    auto settings = scene["propSettings"].toObject();
    for (const auto &v : scene["items"].toArray()) {
        const auto o = v.toObject();
        if (o["id"].toString().isEmpty() || !QStringList{"can", "ball"}.contains(o["type"].toString()))
            continue;
        auto cfg = settings.value(o["id"].toString()).toObject();
        for (const auto &key : {QString("color"), QString("ballType"), QString("role"), QString("motion")})
            if (o.contains(key) && !(key == "color" && !cfg.contains(key) && o[key] == "#dddddd"))
                cfg[key] = o[key];
        if (!cfg.isEmpty() || settings.contains(o["id"].toString()))
            settings[o["id"].toString()] = cfg;
    }
    text("prop-settings", settings);
    w.writeStartElement("robots");
    for (const auto &v : scene["robots"].toArray()) {
        const auto r = v.toObject();
        w.writeStartElement("robot");
        w.writeAttribute("id", r["sourceId"].toString(QString("r%1").arg(r["id"].toInt() + 1)));
        w.writeAttribute("name", r["name"].toString());
        const bool zm = ZMRobotData::isZM(r);
        const auto controller = r["controller"].toString(zm ? "E6" : "EV3");
        const auto chassis = r["chassis"].toString();
        w.writeAttribute("platform", zm ? "zmrobo" : "ev3");
        w.writeAttribute("controller", controller);
        w.writeAttribute("model", zm && chassis == "car" ? "Car" : controller);
        if (!chassis.isEmpty())
            w.writeAttribute("chassis", chassis);
        w.writeAttribute("motorType", r["motorType"].toString(chassis == "e6-sport" ? "sport" : "standard"));
        w.writeAttribute("wear", QString::number(r["wear"].toDouble(scene["wear"].toDouble())));
        w.writeAttribute(
            "reverse",
            QString("%1 %2").arg(r["reverseLeft"].toBool() ? 1 : 0).arg(r["reverseRight"].toBool() ? 1 : 0));
        w.writeAttribute("start", coords({r["x"], r["y"]}) + " " + QString::number(r["angle"].toDouble()));
        w.writeAttribute("body", QString::number(r["bodySize"].toDouble(r["bodyLength"].toDouble(160)) / 10));
        w.writeAttribute("wheelDiameter", QString::number(r["wheelDiameter"].toDouble(56)));
        w.writeAttribute("motors",
                         QString("%1 %2")
                             .arg(ZMRobotData::motorIndex(r.value("leftPort").toString(zm ? "A" : "B")) + 1)
                             .arg(ZMRobotData::motorIndex(r.value("rightPort").toString("C")) + 1));
        if (chassis == "car")
            w.writeAttribute("differential",
                             r["drive"].toObject()["differential"].toBool(true) ? "true" : "false");
        if (!r["sourceProgram"].toString().isEmpty())
            w.writeAttribute("program", r["sourceProgram"].toString());
        if (!zm)
            for (const auto &key : {"bodyLength", "bodyWidth", "bodyOffsetX", "track"})
                if (r.contains(key))
                    w.writeAttribute(key, QString::number(r[key].toDouble() / 10));
        const auto mechanism = r["mechanism"].toObject();
        const auto mechanismType = mechanism["type"].toString();
        if (!mechanism.isEmpty() && mechanismType != "none") {
            w.writeStartElement("claw");
            w.writeAttribute("kind",
                             mechanismType == "fixed" ? mechanism["shape"].toString("small") : mechanismType);
            const double mountX = mechanism.value("x").toDouble(
                r["bodyOffsetX"].toDouble() + r["bodyLength"].toDouble(zm ? 180 : 124) / 2);
            w.writeAttribute("pose", coords({mountX, mechanism["y"].toDouble()}) + " " +
                                         QString::number(mechanism["angle"].toDouble()));
            if (mechanism["artworkPreset"] == "static-claw-v1")
                w.writeAttribute("artworkPreset", "static-claw-v1");
            if (mechanismType == "gripper" || mechanismType == "kicker")
                w.writeAttribute("motor", QString::number(ZMRobotData::motorIndex(mechanism["port"]) + 1));
            if (mechanismType == "gripper")
                w.writeAttribute("maxOpening", QString::number(mechanism["maxOpening"].toDouble(50)));
            if (mechanismType == "kicker") {
                w.writeAttribute("initialAngle", QString::number(mechanism["initialAngle"].toDouble()));
                w.writeAttribute("length", mechanism["lengthPreset"].toString("short"));
            }
            w.writeEndElement();
        }
        auto devices = r["deviceSettings"].toObject();
        for (const auto &d : r["sensors"].toArray()) {
            const auto sensor = d.toObject();
            auto perPort = devices.value(QString::number(sensor["port"].toInt())).toObject();
            const auto configured = sensor["settings"].toObject();
            for (const auto &key : {"lineColors", "lineThreshold", "eyeColors", "eyeMode", "eyeColor"})
                if (configured.contains(key))
                    perPort[key] = configured[key];
            if (!perPort.isEmpty())
                devices[QString::number(sensor["port"].toInt())] = perPort;
        }
        text("device-settings", devices);
        for (const auto &d : r["sensors"].toArray()) {
            const auto sensor = d.toObject();
            w.writeStartElement("sensor");
            w.writeAttribute("port", QString::number(sensor["port"].toInt()));
            w.writeAttribute("type", !zm && sensor["type"].toString() == "ultrasonic"
                                         ? "sonar"
                                         : sensor["type"].toString());
            w.writeAttribute("pose", coords({sensor["x"], sensor["y"]}) + " " +
                                         QString::number(sensor["angle"].toDouble()));
            if (sensor.contains("heightModules") || sensor.contains("height"))
                w.writeAttribute("height", QString::number(SensorGeometry::heightModules(sensor)));
            if (sensor.contains("direction"))
                w.writeAttribute("direction", sensor["direction"].toString());
            w.writeEndElement();
        }
        if (zm || r.contains("cells")) {
            w.writeStartElement("memory");
            const auto cells = r["cells"].toObject();
            for (auto it = cells.begin(); it != cells.end(); ++it) {
                w.writeStartElement("cell");
                w.writeAttribute("index", it.key());
                w.writeAttribute("value", QString::number(it.value().toInt()));
                w.writeEndElement();
            }
            w.writeEndElement();
        }
        w.writeEndElement();
    }
    w.writeEndElement();
    text("ev3studio-native", scene);
    w.writeEndElement();
    w.writeEndDocument();
    if (w.hasError() || !f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}
} // namespace studio
