#include "sim/CourseEngine.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainterPath>
#include <QMap>
#include <QTransform>
#include <cmath>
#include <iostream>
using namespace studio;

namespace {
int checks = 0, failures = 0;

void check(bool yes, const char *message) {
    ++checks;
    if (!yes) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

QJsonObject robot(int id = 0, double x = 1000, double y = 1000) {
    return {{"id", id},
            {"x", x},
            {"y", y},
            {"angle", 0},
            {"bodyLength", 100},
            {"bodyWidth", 100},
            {"sensors", QJsonArray{}}};
}

QJsonObject zone(const QString &id, double x, double y, double w, double h) {
    return {{"type", "zone"},  {"id", id},         {"x", x * 10},        {"y", y * 10},
            {"width", w * 10}, {"height", h * 10}, {"kind", "rectangle"}};
}

QJsonObject prop(const QString &id, double x, double y, bool held = false) {
    return {{"type", "can"}, {"id", id},     {"x", x * 10},
            {"y", y * 10},   {"radius", 30}, {"heldBy", held ? 0 : -1}};
}

QJsonObject scene(QJsonObject c, QJsonArray items = QJsonArray{}, QJsonArray bots = QJsonArray{robot()}) {
    if (!c.contains("limit"))
        c["limit"] = 60;
    if (!c.contains("maxSize"))
        c["maxSize"] = 25;
    return {{"courseRules", c},
            {"task", QJsonObject{{"kind", c["type"]}}},
            {"items", items},
            {"robots", bots},
            {"time", 0}};
}

QJsonObject move(QJsonObject s, double x, double y, double seconds, int bot = 0) {
    auto a = s["robots"].toArray();
    auto r = a[bot].toObject();
    r["x"] = x * 10;
    r["y"] = y * 10;
    a[bot] = r;
    s["robots"] = a;
    s["time"] = seconds * 1000;
    return s;
}

QJsonObject alterProp(QJsonObject s, const QString &id, double x, double y, int holder = -1) {
    auto items = s["items"].toArray();
    for (int i = 0; i < items.size(); ++i) {
        auto o = items[i].toObject();
        if (o["id"].toString() == id) {
            o["x"] = x * 10;
            o["y"] = y * 10;
            o["heldBy"] = holder;
            items[i] = o;
        }
    }
    s["items"] = items;
    return s;
}

QJsonObject tick(const QJsonObject &s, QJsonObject &m) {
    return CourseEngine::evaluate(s, s, m);
}

QJsonObject travel(bool returning = false) {
    return scene(
        {{"type", returning ? "travelSenior" : "travelJunior"},
         {"travel", true},
         {"return", returning},
         {"home", QJsonArray{100, 100, 10}},
         {"stages", QJsonArray{QJsonArray{120, 100, 10}, QJsonArray{160, 100, 10}, QJsonArray{200, 100, 10},
                               QJsonArray{240, 100, 20}}},
         {"stageLines", QJsonArray{QJsonArray{QJsonArray{100, 100}, QJsonArray{120, 100}}, QJsonArray{},
                                   QJsonArray{QJsonArray{160, 100}, QJsonArray{200, 100}}}},
         {"travelMaze", QJsonObject{{"origin", QJsonArray{110, 90}},
                                    {"cols", 5},
                                    {"rows", 1},
                                    {"cell", 20},
                                    {"path", QJsonArray{0, 1, 2}}}},
         {"ring", QJsonObject{{"cx", 240}, {"cy", 100}, {"radius", 30}}},
         {"white", QJsonArray{"white"}},
         {"finish", QJsonArray{240, 100, 20}},
         {"cargo", "cargo"}},
        QJsonArray{prop("white", 240, 100), prop("cargo", 240, 100)});
}

QJsonObject tennis() {
    QJsonArray balls;
    int index = 0;
    const double radius = 2.85, leftY = 269.65, rightY = 230.35, pitch = 15.7;
    for (int side = 0; side < 2; ++side)
        for (int row = 0; row < 3; ++row)
            balls.append(
                QJsonObject{{"type", "ball"},
                            {"id", QString("ball%1").arg(++index)},
                            {"x", (side == 0 ? 382.15 : 417.85) * 10},
                            {"y", (side == 0 ? leftY - (2 - row) * pitch : rightY + row * pitch) * 10},
                            {"radius", radius * 10}});
    auto left = robot(0, 3050, leftY * 10), right = robot(1, 4950, rightY * 10);
    right["angle"] = 180;
    return {{"title", "Теннис"},
            {"task", QJsonObject{{"kind", "tennis"},
                                 {"version", 1},
                                 {"tennis", QJsonObject{{"field", QJsonArray{300, 200, 200, 100}}}}}},
            {"robots", QJsonArray{left, right}},
            {"items", balls},
            {"time", 0}};
}

bool footprintInside(const QJsonObject &r, double width, double height) {
    QPainterPath p;
    const double l = r["bodyLength"].toDouble(160), w = r["bodyWidth"].toDouble(120),
                 offset = r["bodyOffsetX"].toDouble();
    p.addRect(offset - l / 2, -w / 2, l, w);
    for (const auto &v : r["sensors"].toArray()) {
        const auto a = v.toObject();
        QPainterPath q;
        q.addRect(-15, -15, 30, 30);
        QTransform t;
        t.translate(a["x"].toDouble(), a["y"].toDouble());
        t.rotate(a["angle"].toDouble());
        p = p.united(t.map(q));
    }
    QTransform t;
    t.translate(r["x"].toDouble(), r["y"].toDouble());
    t.rotate(r["angle"].toDouble());
    return QRectF(0, 0, width, height).contains(t.map(p).boundingRect());
}

bool geometryInside(const QJsonObject &scene) {
    const double width = scene["width"].toDouble(), height = scene["height"].toDouble();
    auto inside = [&](double x, double y) {
        return x >= -1e-6 && y >= -1e-6 && x <= width + 1e-6 && y <= height + 1e-6;
    };
    for (const auto &v : scene["items"].toArray()) {
        const auto o = v.toObject();
        if (o.contains("x") && !inside(o["x"].toDouble(), o["y"].toDouble()))
            return false;
        if (o.contains("x2") && !inside(o["x2"].toDouble(), o["y2"].toDouble()))
            return false;
        if (o.contains("width") &&
            !inside(o["x"].toDouble() + o["width"].toDouble(), o["y"].toDouble() + o["height"].toDouble()))
            return false;
        for (const auto &p : o["points"].toArray()) {
            auto a = p.toArray();
            if (!inside(a[0].toDouble(), a[1].toDouble()))
                return false;
        }
    }
    return true;
}

void checkRallyTranslation(const QJsonObject &scene) {
    const auto c = scene["courseRules"].toObject();
    const auto offset = scene["nativeTranslationMm"].toArray(), cm = c["coordinateTranslationCm"].toArray();
    check(offset.size() == 2 && cm.size() == 2,
          "Rally translation provenance records native mm and source cm offsets");
    if (offset.size() != 2 || cm.size() != 2)
        return;
    const double dx = offset[0].toDouble(), dy = offset[1].toDouble(), cx = cm[0].toDouble(),
                 cy = cm[1].toDouble();
    auto close = [](double a, double b) { return std::abs(a - b) < 1e-7; };
    check(close(cx * 10, dx) && close(cy * 10, dy),
          "Rally translation uses exactly matching cm and mm displacement");
    check(scene["width"].toDouble() <= 50000 && scene["height"].toDouble() <= 50000 && geometryInside(scene),
          "All rally geometry lies within expanded native arena");
    for (const auto &v : scene["robots"].toArray())
        check(footprintInside(v.toObject(), scene["width"].toDouble(), scene["height"].toDouble()),
              "Complete rally robot and sensor footprint starts inside native arena");
    if (c["rallyVersion"].toInt() == 7) {
        const auto centerline = c["centerline"].toArray();
        check(!centerline.isEmpty() && centerline.first() == centerline.last() &&
                  !c.contains("stop") && c["limit"].toInt() == 180 &&
                  c["controlZones"].toArray().size() == c["route"].toArray().size() &&
                  !c["route"].toArray().isEmpty(), "Rally v7 closed loop and gates");
    } else {
    const auto center = c["centerline"].toArray().first().toArray(),
               last = c["route"].toArray().last().toArray(), stop = c["stop"].toObject()["point"].toArray(),
               warning = c["stopWarning"].toObject()["point"].toArray(),
               straight = c["markingStraight"].toArray();
    check(close(center[0].toDouble() - cx, 250) && close(center[1].toDouble() - cy, 0),
          "Rally centerline preserves exact source origin after translation");
    check(close(last[0].toDouble() - cx, 275) && close(last[1].toDouble() - cy, 0) &&
              close(last[2].toDouble(), 60.8),
          "Rally finish route point and acceptance radius match source");
    check(close(stop[0].toDouble() - cx, 450) && close(stop[1].toDouble() - cy, 0) &&
              close(warning[0].toDouble() - cx, 335) && close(warning[1].toDouble() - cy, 0),
          "Rally stop and warning positions preserve source geometry");
    check(close(straight[0].toDouble() - cx, 250) && close(straight[1].toDouble() - cx, 750),
          "Rally straight marking range translates along X only");
    const auto type = c["type"].toString();
    const auto first = c["route"].toArray().first().toArray();
    const QMap<QString, QPointF> firsts{{"rallyCircle", {1023.7544613578622, 53.44753805518969}},
                                        {"rallyEight", {1256.222554279898, 115.02195657608152}},
                                        {"rallyHard", {1040, 250}},
                                        {"rallyExtreme", {1837.9422863405994, 345}}};
    check(firsts.contains(type) && close(first[0].toDouble() - cx, firsts[type].x()) &&
              close(first[1].toDouble() - cy, firsts[type].y()),
          "Rally first route gate matches original supplied source");
    }
    const auto route = c["route"].toArray();
    for (const auto &v : c["controlZones"].toArray()) {
        const auto control = v.toObject();
        const int index = control["routeIndex"].toInt();
        for (const auto &item : scene["items"].toArray()) {
            const auto z = item.toObject();
            if (z["id"].toString() != control["id"].toString())
                continue;
            const auto p = route[index].toArray();
            check(close(z["x"].toDouble() + z["width"].toDouble() / 2, p[0].toDouble() * 10) &&
                      close(z["y"].toDouble() + z["height"].toDouble() / 2, p[1].toDouble() * 10),
                  "Rally visible control zones align with translated native judge gates");
        }
    }
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QJsonObject memory;
    auto s = travel();
    auto r = tick(s, memory);
    check(r["automaticSupported"].toBool() && r["status"].toString() == "running",
          "Travel has native automatic judge");
    check(r["score"].toDouble() == 0, "Travel begins with no points");
    s = move(s, 120, 100, 1);
    r = tick(s, memory);
    check(r["score"].toDouble() == 40, "Travel first line awards 40");
    s = move(s, 160, 100, 2);
    r = tick(s, memory);
    check(r["score"].toDouble() == 120, "Travel maze exit awards 80");
    s = move(s, 200, 100, 3);
    r = tick(s, memory);
    check(r["score"].toDouble() == 160, "Travel third stage awards 40");
    s = move(s, 240, 100, 4);
    r = tick(s, memory);
    check(!r["finished"].toBool(), "Travel final ring requires stop");
    s = alterProp(s, "white", 280, 100);
    s["time"] = 4200;
    r = tick(s, memory);
    check(r["score"].toDouble() == 165 && r["status"].toString() == "success",
          "Travel ring can awards five and stationary finish completes");
    check(r["checks"].toArray().size() == 2, "Travel reports structured progress checks");
    memory = {};
    s = travel();
    tick(s, memory);
    s = move(s, 100, 200, 1);
    r = tick(s, memory);
    check(r["failed"].toBool() && r["reason"].toString().contains("линии"),
          "Travel line departure outside detour fails");
    memory = {};
    s = travel();
    tick(s, memory);
    s = move(s, 120, 100, 1);
    tick(s, memory);
    s["time"] = 32000;
    r = tick(s, memory);
    check(r["failed"].toBool() && r["reason"].toString().contains("30 секунд"),
          "Travel maze cell stagnation fails at thirty seconds");
    memory = {};
    s = travel();
    auto cc = s["courseRules"].toObject();
    cc["limit"] = 1;
    s["courseRules"] = cc;
    tick(s, memory);
    s["time"] = 1000;
    r = tick(s, memory);
    check(r["failed"].toBool() && r["timedOut"].toBool(), "Travel enforces time limit");
    memory = {};
    s = travel();
    auto bots = s["robots"].toArray();
    auto bot = bots[0].toObject();
    bot["bodyLength"] = 260;
    bots[0] = bot;
    s["robots"] = bots;
    r = tick(s, memory);
    check(r["failed"].toBool() && r["reason"].toString().contains("Габариты"),
          "Source size limit includes native EV3 footprint");

    memory = {};
    s = travel();
    cc = s["courseRules"].toObject();
    cc["maxSize"] = 40; cc["maxWidth"] = 5;
    cc["runningMaxSize"] = 40; cc["runningMaxWidth"] = 5;
    s["courseRules"] = cc;
    auto toolBot = s["robots"].toArray()[0].toObject();
    toolBot["bodyLength"] = 40; toolBot["bodyWidth"] = 40;
    toolBot["mechanism"] = QJsonObject{{"type", "kicker"}, {"port", "A"},
                                       {"x", 0}, {"y", 0}, {"initialAngle", 0},
                                       {"points", QJsonArray{QJsonArray{0, 0}, QJsonArray{200, 0}}}};
    s["robots"] = QJsonArray{toolBot};
    r = tick(s, memory);
    check(r["status"].toString() == "running",
          "Source centimetre size checks accept the actual straight kicker footprint");
    toolBot["mechanismAngle"] = 90;
    s["robots"] = QJsonArray{toolBot}; s["time"] = 1;
    r = tick(s, memory);
    check(r["failed"].toBool() && r["reason"].toString().contains("Механизм"),
          "Running size checks see a rotated kicker extending across the width limit");

    memory = {};
    s = travel();
    cc = s["courseRules"].toObject(); cc["maxSize"] = 50; cc["maxWidth"] = 15;
    s["courseRules"] = cc;
    auto carBot = s["robots"].toArray()[0].toObject();
    carBot["bodyLength"] = 300; carBot["bodyWidth"] = 80;
    carBot["drive"] = QJsonObject{{"type", "car"}, {"wheelBase", 200},
                                   {"rearAxleX", -100}, {"frontAxleX", 100},
                                   {"frontTrack", 120}, {"rearTrack", 120},
                                   {"wheelDiameter", 80}, {"wheelWidth", 20}};
    s["robots"] = QJsonArray{carBot};
    r = tick(s, memory);
    check(r["status"].toString() == "running", "A car's straight wheel footprint fits the width limit");
    carBot["car"] = QJsonObject{{"steering", 35}};
    s["robots"] = QJsonArray{carBot};
    memory = {};
    r = tick(s, memory);
    check(r["failed"].toBool() && r["reason"].toString().contains("Габариты"),
          "Car preflight includes the real Ackermann wheel angles from the state snapshot");

    memory = {};
    s = travel(true);
    tick(s, memory);
    for (const auto &p : QList<QPair<double, double>>{{120, 1}, {160, 2}, {200, 3}, {240, 4}}) {
        s = move(s, p.first, 100, p.second);
        tick(s, memory);
    }
    s = alterProp(s, "cargo", 200, 100, 0);
    s = move(s, 200, 100, 5);
    r = tick(s, memory);
    check(r["score"].toDouble() == 200, "Senior travel leaving ring with cargo awards forty");
    s = alterProp(s, "cargo", 160, 100, 0);
    s = move(s, 160, 100, 6);
    tick(s, memory);
    s["time"] = 6100;
    tick(s, memory);
    s = alterProp(s, "cargo", 140, 100, 0);
    s = move(s, 140, 100, 7);
    tick(s, memory);
    s = alterProp(s, "cargo", 120, 100, 0);
    s = move(s, 120, 100, 8);
    r = tick(s, memory);
    check(r["score"].toDouble() == 320, "Senior travel shortest reverse maze with cargo awards eighty");
    s = alterProp(s, "cargo", 100, 100, 0);
    s = move(s, 100, 100, 9);
    r = tick(s, memory);
    check(r["status"].toString() == "success" && r["score"].toDouble() == 360,
          "Senior travel delivers central cargo with exact forward and reverse points");
    QJsonObject rescueRules{
        {"type", "rescue"},
        {"rescue", true},
        {"tiles", QJsonArray{QJsonObject{{"node", 0}, {"type", "gap"}},
                             QJsonObject{{"node", 1}, {"type", "checkpoint"}}}},
        {"zoneBindings", QJsonObject{{"tileZones", QJsonArray{"tile0", "tile1"}}, {"finish", "finish"}}},
        {"liveZone", QJsonArray{170, 160, 30, 30}},
        {"deadZone", QJsonArray{170, 210, 30, 30}},
        {"victims", QJsonArray{QJsonObject{{"id", "live1"}, {"live", true}},
                               QJsonObject{{"id", "live2"}, {"live", true}},
                               QJsonObject{{"id", "dead"}, {"live", false}}}},
        {"finish", QJsonArray{240, 200, 15}}};
    s = scene(rescueRules,
              QJsonArray{zone("tile0", 60, 60, 30, 30), zone("tile1", 100, 60, 30, 30),
                         zone("finish", 220, 180, 40, 40), prop("live1", 180, 170), prop("live2", 190, 180),
                         prop("dead", 180, 220)},
              QJsonArray{robot(0, 750, 750)});
    memory = {};
    r = tick(s, memory);
    check(r["course"].toObject()["stage"].toInt() == 1 && r["score"].toDouble() == 0,
          "Rescue first visited tile is provisional until checkpoint");
    s = move(s, 115, 75, 1);
    r = tick(s, memory);
    check(r["variables"].toObject()["Эвакуировано"].toInt() == 3,
          "Rescue live victims precede dead victim in same tick");
    check(std::abs(r["score"].toDouble() - 54.88) < .001,
          "Rescue checkpoint commits tiles and hazard then multiplies by 1.4 cubed");
    s = move(s, 240, 200, 2);
    tick(s, memory);
    s["time"] = 7100;
    r = tick(s, memory);
    check(r["status"].toString() == "success" && std::abs(r["score"].toDouble() - 219.52) < .001,
          "Rescue finish more than five seconds adds exit sixty before multiplier");
    memory = {};
    auto blocked = s;
    blocked = scene(rescueRules, blocked["items"].toArray(), QJsonArray{robot(0, 750, 750)});
    blocked = alterProp(blocked, "live1", 400, 400);
    tick(blocked, memory);
    blocked = move(blocked, 115, 75, 1);
    r = tick(blocked, memory);
    check(r["variables"].toObject()["Эвакуировано"].toInt() == 1,
          "Dead victim does not score before both live victims");
    memory = {};
    blocked = scene(rescueRules, blocked["items"].toArray(), QJsonArray{robot(0, 750, 750)});
    auto rc = blocked["courseRules"].toObject();
    rc["limit"] = 1;
    blocked["courseRules"] = rc;
    tick(blocked, memory);
    blocked["time"] = 1000;
    r = tick(blocked, memory);
    check(r["status"].toString() == "incomplete" && !r["failed"].toBool(),
          "Rescue timeout preserves partial result without marking failure");

    memory = {};
    blocked = scene(rescueRules, s["items"].toArray(), QJsonArray{robot(0, 750, 750)});
    blocked = alterProp(blocked, "live1", 180, 170, 0);
    tick(blocked, memory);
    blocked = move(blocked, 115, 75, 1);
    r = tick(blocked, memory);
    check(r["variables"].toObject()["Эвакуировано"].toInt() == 1,
          "Rescue held victim does not score and dead victim remains gated");
    QJsonObject relayRules{
        {"type", "relay"},  {"relay", true},
        {"baton", "baton"}, {"transfer", QJsonObject{{"rect", QJsonArray{50, 50, 100, 100}}}},
        {"line", false},    {"route", QJsonArray{QJsonArray{200, 100, 20}, QJsonArray{100, 100, 20}}}};
    s = scene(relayRules, QJsonArray{prop("baton", 100, 100)}, QJsonArray{robot(0), robot(1, 1200, 1000)});
    memory = {};
    r = tick(s, memory);
    check(r["status"].toString() == "running", "Relay accepts exactly two robots");
    s = alterProp(s, "baton", 100, 100, 0);
    tick(s, memory);
    s = move(s, 200, 100, 1);
    s = alterProp(s, "baton", 200, 100, 0);
    tick(s, memory);
    s = move(s, 100, 100, 2);
    s = alterProp(s, "baton", 100, 100, 0);
    tick(s, memory);
    s = alterProp(s, "baton", 100, 100, -1);
    tick(s, memory);
    s = alterProp(s, "baton", 100, 100, 1);
    tick(s, memory);
    s = move(s, 200, 100, 3, 1);
    s = alterProp(s, "baton", 200, 100, 1);
    r = tick(s, memory);
    check(r["variables"].toObject()["Круги"].toInt() == 1 && r["score"].toDouble() == 1,
          "Relay scores completed lap only after release transfer and next robot leaves");
    s = alterProp(s, "baton", 200, 100, -1);
    s["time"] = 3100;
    r = tick(s, memory);
    check(r["failed"].toBool() && r["reason"].toString().contains("потеряна"),
          "Relay dropped baton outside transfer fails");
    memory = {};
    s = scene(relayRules, QJsonArray{prop("baton", 100, 100)}, QJsonArray{robot()});
    r = tick(s, memory);
    check(r["failed"].toBool(), "Relay rejects one robot");
    QJsonObject rallyRules{
        {"type", "rallyCircle"},
        {"car", true},
        {"maxSize", 50},
        {"maxWidth", 40},
        {"route", QJsonArray{QJsonArray{200, 100, 10}, QJsonArray{300, 100, 10}}},
        {"stop", QJsonObject{{"point", QJsonArray{150, 100}}, {"heading", 0}, {"half", 50}}}};
    s = scene(rallyRules);
    memory = {};
    r = tick(s, memory);
    check(r["status"].toString() == "running",
          "Rally rules adapt to differential EV3 without requiring absent Car model");
    s = move(s, 150, 100, 1);
    tick(s, memory);
    s = move(s, 180, 100, 2);
    r = tick(s, memory);
    check(r["variables"].toObject()["Штраф, с"].toDouble() == 20,
          "Rally crossing stop without stopping costs twenty seconds");
    s = move(s, 200, 100, 3);
    tick(s, memory);
    s = move(s, 300, 100, 4);
    r = tick(s, memory);
    check(r["status"].toString() == "success" && r["outcome"].toObject()["adjustedTime"].toDouble() == 24,
          "Rally full route completes with penalty included in result");
    memory = {};
    s = scene(rallyRules);
    tick(s, memory);
    s = move(s, 145, 100, 1);
    tick(s, memory);
    s["time"] = 1050;
    r = tick(s, memory);
    check(r["variables"].toObject()["Штраф, с"].toDouble() == 0 && r["events"].toArray().size() == 1,
          "Rally valid stop records event without penalty");
    s["time"] = 12000;
    r = tick(s, memory);
    check(r["failed"].toBool() && r["reason"].toString().contains("10 секунд"),
          "Rally stationary longer than ten seconds fails");

    memory = {};
    s = scene(
        rallyRules,
        QJsonArray{QJsonObject{
            {"type", "wall"}, {"x", 500}, {"y", 1000}, {"x2", 2500}, {"y2", 1000}, {"strokeWidth", 10}}});
    auto wallBots = s["robots"].toArray();
    auto wallRobot = wallBots[0].toObject();
    wallRobot["blocked"] = true;
    wallBots[0] = wallRobot;
    s["robots"] = wallBots;
    tick(s, memory);
    s["time"] = 100;
    r = tick(s, memory);
    check(r["variables"].toObject()["Штраф, с"].toDouble() == 10,
          "Rally persistent wall contact charges same physical metre once");
    s = move(s, 200, 100, 1);
    r = tick(s, memory);
    check(r["variables"].toObject()["Штраф, с"].toDouble() == 20,
          "Rally contact with next wall metre adds separate ten-second penalty");
    memory = {};
    s = scene({{"type", "wide"}});
    check(tick(s, memory).isEmpty(), "Unsupported engine types delegate to existing World judge");

    memory = {};
    s = tennis();
    r = tick(s, memory);
    check(r["status"].toString() == "running" && r["automaticSupported"].toBool(),
          "Tennis valid source arrangement passes native preflight");
    check(r["tennis"].toObject()["scores"].toArray() == QJsonArray({3, 3}),
          "Tennis initial score counts three defending balls on each side");
    s = alterProp(s, "ball1", 299, 238.25);
    s["time"] = 100;
    r = tick(s, memory);
    check(r["tennis"].toObject()["goalsConceded"].toArray()[0].toInt() == 0,
          "Tennis ball straddling rear boundary is not a goal");
    s = alterProp(s, "ball1", 296, 238.25);
    s["time"] = 200;
    r = tick(s, memory);
    check(r["tennis"].toObject()["goalsConceded"].toArray()[0].toInt() == 1,
          "Tennis entire ball beyond rear boundary counts goal");
    check(r["inactiveProps"].toArray() == QJsonArray({"ball1"}),
          "Tennis scored ball is returned for physical deactivation");
    s = alterProp(s, "ball1", 290, 238.25);
    s["time"] = 300;
    r = tick(s, memory);
    check(r["tennis"].toObject()["goalsConceded"].toArray()[0].toInt() == 1,
          "Tennis scored ball cannot score twice");
    memory = {};
    s = tennis();
    tick(s, memory);
    s = alterProp(s, "ball4", 417.85, 196);
    s["time"] = 100;
    r = tick(s, memory);
    check(r["tennis"].toObject()["outs"].toArray()[1].toInt() == 1,
          "Tennis side out uses last defending half when last touch unavailable");
    memory = {};
    s = tennis();
    tick(s, memory);
    s = alterProp(s, "ball1", 400, 250);
    s["time"] = 100;
    tick(s, memory);
    s = alterProp(s, "ball1", 400, 196);
    s["time"] = 200;
    r = tick(s, memory);
    check(r["tennis"].toObject()["unknown"].toArray().size() == 1,
          "Tennis neutral ambiguous out remains for referee review");
    memory = {};
    s = tennis();
    tick(s, memory);
    s = move(s, 440, 269.65, 1);
    r = tick(s, memory);
    check(r["tennis"].toObject()["result"].toString() == "forfeit" &&
              r["tennis"].toObject()["winner"].toInt() == 1,
          "Tennis full entry onto opponent side forfeits to other player");
    memory = {};
    s = tennis();
    tick(s, memory);
    s = move(s, 409, 269.65, 1);
    r = tick(s, memory);
    check(r["tennis"].toObject()["penalties"].toArray()[0].toInt() == 1,
          "Tennis entering opponent limiting stripe costs one penalty ball");
    s["time"] = 1100;
    r = tick(s, memory);
    check(r["tennis"].toObject()["penalties"].toArray()[0].toInt() == 1,
          "Tennis remaining on stripe is one entry penalty");
    memory = {};
    s = tennis();
    tick(s, memory);
    s["time"] = 5000;
    r = tick(s, memory);
    check(r["tennis"].toObject()["result"].toString() == "review",
          "Tennis neither robot moving within first five seconds requires referee");
    memory = {};
    s = tennis();
    auto invalidBalls = s["items"].toArray();
    invalidBalls.removeLast();
    s["items"] = invalidBalls;
    r = tick(s, memory);
    check(r["failed"].toBool() && r["tennis"].toObject()["result"].toString() == "invalid",
          "Tennis preflight rejects missing ball");
    if (argc > 1) {
        const QString folder = QString::fromLocal8Bit(argv[1]);
        for (const auto &name : QStringList{"travelJunior", "travelSenior", "rescue", "relay", "rallyCircle",
                                            "rallyEight", "rallyHard", "rallyExtreme"}) {
            for (int variant = 1; variant <= 10; ++variant) {
                QFile f(folder + "/" + name + (variant == 1 ? QString() : QString("-%1").arg(variant)) +
                        ".json");
                check(f.open(QIODevice::ReadOnly), "Source field opens");
                auto original = QJsonDocument::fromJson(f.readAll()).object();
                if (name.startsWith("rally"))
                    checkRallyTranslation(original);
                original["time"] = 0;
                memory = {};
                r = tick(original, memory);
                check(r["status"].toString() == "running",
                      "Full exported source field passes native judge preflight");
                if (name == "travelSenior" || name == "travelJunior") {
                    const auto rules = original["courseRules"].toObject();
                    check(rules["travelVersion"] == "4.2", "Travel preset uses the new rules");
                    auto s42 = original;
                    double seconds = 0;
                    auto step42 = [&](double x, double y, bool cargo = false) {
                        if (cargo) s42 = alterProp(s42, rules["cargo"].toString(), x, y, 0);
                        s42 = move(s42, x, y, seconds += .3);
                        r = tick(s42, memory);
                    };
                    step42(165, 135);
                    step42(315, 15);
                    step42(450, 75);
                    for (auto k : rules["white"].toArray())
                        s42 = alterProp(s42, k.toString(), 590, 75);
                    step42(525, 75);
                    step42(525, 75);
                    if (name == "travelSenior") {
                        step42(435, 75, true);
                        step42(285, 15, true);
                        const auto maze = rules["travelMaze"].toObject();
                        QMap<int,QList<int>> adj;
                        for (auto edge : maze["edges"].toArray()) {
                            const int a = edge.toArray().first().toInt(), b = edge.toArray().last().toInt();
                            adj[a].append(b);
                            adj[b].append(a);
                        }
                        auto path = maze["path"].toArray();
                        QMap<int,int> distance{{20,0}};
                        QList<int> q{20};
                        for (int i = 0; i < q.size(); ++i) {
                            const int u = q.at(i);
                            for (auto v : adj[u]) if (!distance.contains(v)) {
                                distance[v] = distance[u]+1;
                                q.append(v);
                            }
                        }
                        bool different = false;
                        for (int u=4; u!=20;) {
                            int next=-1;
                            for (int v : adj[u]) if (distance[v]+1 == distance[u]) {
                                next=v;
                                if (v!=path.at(distance[v]).toInt()) { different=true; break; }
                            }
                            if (next<0) break;
                            u=next;
                            step42(165+30*(u%5), 15+30*(u/5), true);
                        }
                        check(different, "Travel has an alternative shortest return");
                        step42(135,135,true);
                        step42(15,15,true);
                    }
                    check(r["status"]=="success" && r["score"].toInt()==(name=="travelSenior"?400:200),
                          "Travel 4.2 full score and finish including alternative shortest path");
                }

            }
        }
    }
    std::cout << checks - failures << " / " << checks << " course checks passed\n";
    return failures ? 1 : 0;
}
