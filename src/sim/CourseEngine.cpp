#include "../app/Localization.h"
#include "CourseEngine.h"
#include "RobotGeometry.h"
#include "../device/SensorGeometry.h"
#include <QJsonArray>
#include <QMap>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPolygonF>
#include <QSet>
#include <QTransform>
#include <algorithm>
#include <cmath>

namespace studio {
namespace {
constexpr double pi = 3.14159265358979323846;

QJsonValue at(const QJsonArray &a, int i) {
    return i >= 0 && i < a.size() ? a[i] : QJsonValue();
}

QPointF point(const QJsonArray &a) {
    return {at(a, 0).toDouble(), at(a, 1).toDouble()};
}

QPointF pos(const QJsonObject &o) {
    return {o["x"].toDouble() / 10, o["y"].toDouble() / 10};
}

double magnitude(QPointF p) {
    return std::hypot(p.x(), p.y());
}

double dot(QPointF a, QPointF b) {
    return a.x() * b.x() + a.y() * b.y();
}

double cross(QPointF a, QPointF b) {
    return a.x() * b.y() - a.y() * b.x();
}

double angle(const QJsonObject &o) {
    return o["angle"].toDouble() * pi / 180;
}

QString id(const QJsonObject &r) {
    return QString::number(r["id"].toInt());
}

QRectF rect(const QJsonArray &a) {
    return {at(a, 0).toDouble(), at(a, 1).toDouble(), at(a, 2).toDouble(), at(a, 3).toDouble()};
}

QRectF zoneRect(const QJsonObject &o) {
    return {o["x"].toDouble() / 10, o["y"].toDouble() / 10, o["width"].toDouble() / 10,
            o["height"].toDouble() / 10};
}

QJsonArray rectArray(const QRectF &r) {
    return {r.x(), r.y(), r.width(), r.height()};
}

QJsonArray pose(const QJsonObject &r) {
    return {pos(r).x(), pos(r).y(), angle(r)};
}

QPainterPath localBody(const QJsonObject &r) {
    const auto mechanism = r["mechanism"].toObject();
    const double steering = r["car"].toObject()["steering"].toDouble(
                     RobotGeometry::drive(r)["initialSteeringAngle"].toDouble()),
                 joint = r["mechanismAngle"].toDouble(r["mechanismState"].toObject()["angle"].toDouble(
                     mechanism["initialAngle"].toDouble()));
    auto p = RobotGeometry::path(RobotGeometry::bodyParts(r, steering, joint));
    for (const auto &v : r["sensors"].toArray()) {
        const auto s = v.toObject();
        p = p.united(SensorGeometry::mountedBody(s));
    }
    p = p.simplified();
    // The shared construction and simulator use millimetres. Source course
    // rules are centimetres; convert once, after assembling the complete body.
    QTransform centimetres;
    centimetres.scale(.1, .1);
    return centimetres.map(p);
}

QPainterPath body(const QJsonObject &r) {
    QTransform t;
    t.translate(pos(r).x(), pos(r).y());
    t.rotate(r["angle"].toDouble());
    return t.map(localBody(r));
}

QVector<QPointF> vertices(const QPainterPath &p) {
    QVector<QPointF> out;
    for (const auto &poly : p.toFillPolygons())
        for (const auto &v : poly)
            out.append(v);
    return out;
}

double area(const QPainterPath &p) {
    double total = 0;
    for (const auto &poly : p.toFillPolygons()) {
        double a = 0;
        for (int i = 0; i < poly.size(); ++i)
            a += cross(poly[i], poly[(i + 1) % poly.size()]);
        total += std::abs(a) / 2;
    }
    return total;
}

double segmentDistance(QPointF p, QPointF a, QPointF b) {
    QPointF d = b - a;
    const double f = std::clamp(dot(p - a, d) / std::max(1e-12, dot(d, d)), 0., 1.);
    return magnitude(p - a - f * d);
}

double pathDistance(QPointF p, const QJsonArray &path) {
    double d = 1e9;
    for (int i = 1; i < path.size(); ++i)
        d = std::min(d, segmentDistance(p, point(path[i - 1].toArray()), point(path[i].toArray())));
    return d;
}

double extent(const QJsonObject &r) {
    double d = 0;
    for (const auto &v : vertices(localBody(r)))
        d = std::max(d, magnitude(v));
    return d;
}

bool near(const QJsonObject &r, const QJsonArray &p) {
    return p.size() >= 3 && magnitude(pos(r) - point(p)) <= p[2].toDouble();
}

class Judge {
  public:
    Judge(const QJsonObject &scene, const QJsonObject &state, QJsonObject &memory)
        : s(scene), st(state), m(memory), c(scene["courseRules"].toObject()),
          now(state["time"].toDouble() / 1000) {
        if (c.isEmpty())
            c = scene["task"].toObject()["course"].toObject();
        type = c["type"].toString();
        robots = state["robots"].toArray();
        int i = 0;
        for (const auto &v : state["items"].toArray()) {
            auto o = v.toObject();
            const auto k = o["type"].toString();
            if (k == "zone")
                zones[o["id"].toString()] = o;
            else if (k == "ball" || k == "can")
                props[o["id"].toString(QString("prop%1").arg(++i))] = o;
        }
        resolveZones();
    }

    QJsonObject run() {
        if (!QStringList{"travelJunior", "travelSenior", "relay", "rescue", "rallyCircle", "rallyEight",
                         "rallyHard", "rallyExtreme"}
                 .contains(type))
            return {};
        if (!m["initialized"].toBool() || now < m["time"].toDouble())
            init();
        if (m["status"].toString() == "running") {
            if (relay53() && m["relayOperatorStop"].toBool()) {
                relayDeparture("Попытка завершена досрочно.", true);
                setVariable("Результат, с", c["limit"].toDouble(180));
            } else {
                tick();
            }
        }
        return snapshot();
    }

  private:
    void finish(const QString &status, const QString &reason) {
        m["status"] = status;
        m["reason"] = reason;
    }

    void fail(const QString &reason) {
        finish("failed", reason);
    }

    QJsonObject variables() const {
        return m["variables"].toObject();
    }

    double variable(const QString &key, double fallback = 0) const {
        return variables()[key].toDouble(fallback);
    }

    void setVariable(const QString &key, const QJsonValue &v) {
        auto a = variables();
        a[key] = v;
        m["variables"] = a;
    }

    bool done(const QString &key) const {
        return m["done"].toObject()[key].toBool();
    }

    void mark(const QString &key) {
        auto a = m["done"].toObject();
        a[key] = true;
        m["done"] = a;
    }

    void log(const QString &message) {
        auto a = m["messages"].toArray();
        a.append(QJsonObject{{"time", now}, {"text", message}});
        while (a.size() > 100)
            a.removeFirst();
        m["messages"] = a;
    }

    bool event(const QString &key, const QString &message, double award = 0, double penalty = 0) {
        if (done(key))
            return false;
        mark(key);
        setVariable("Баллы", variable("Баллы") + award);
        setVariable("Штраф, с", variable("Штраф, с") + penalty);
        auto events = m["events"].toArray();
        events.append(QJsonObject{{"id", key}, {"time", now}});
        while (events.size() > 200)
            events.removeFirst();
        m["events"] = events;
        log(message);
        return true;
    }

    double coverage(const QString &rid, const QJsonObject &r) const {
        if (!zones.contains(rid))
            return 0;
        const auto z = zones[rid];
        QPainterPath q;
        if (z["kind"].toString() == "ellipse")
            q.addEllipse(zoneRect(z));
        else
            q.addRect(zoneRect(z));
        const auto p = body(r);
        if (q.contains(p.boundingRect()))
            return 1;
        if (!q.intersects(p))
            return 0;
        return area(p.intersected(q)) / std::max(1e-9, area(p));
    }

    QJsonArray zonePoint(const QString &rid) const {
        if (!zones.contains(rid))
            return {};
        const auto r = zoneRect(zones[rid]);
        return {r.center().x(), r.center().y(), std::min(r.width(), r.height()) / 2};
    }

    void resolveZones() {
        const auto b = c["zoneBindings"].toObject();
        for (const QString name : {"home", "finish"})
            if (b[name].isString())
                c[name] = zonePoint(b[name].toString());
        for (const QString name : {"stages", "finishes", "wrongFinishes"})
            if (b[name].isArray()) {
                QJsonArray a;
                for (const auto &v : b[name].toArray())
                    a.append(zonePoint(v.toString()));
                c[name] = a;
            }
        if (b["ring"].isString() && zones.contains(b["ring"].toString())) {
            auto r = zoneRect(zones[b["ring"].toString()]);
            c["ring"] = QJsonObject{{"cx", r.center().x()},
                                    {"cy", r.center().y()},
                                    {"radius", std::min(r.width(), r.height()) / 2}};
        }
        if (b["transfer"].isString() && zones.contains(b["transfer"].toString())) {
            auto t = c["transfer"].toObject();
            t["rect"] = rectArray(zoneRect(zones[b["transfer"].toString()]));
            c["transfer"] = t;
        }
        if (b["stop"].isString() && zones.contains(b["stop"].toString())) {
            auto r = zoneRect(zones[b["stop"].toString()]);
            auto stop = c["stop"].toObject();
            stop["point"] = QJsonArray{r.center().x(), r.center().y()};
            stop["width"] = r.width();
            stop["half"] = r.height() / 2;
            c["stop"] = stop;
        }
        if (b["detours"].isArray()) {
            QJsonArray a;
            for (const auto &v : b["detours"].toArray())
                if (zones.contains(v.toString()))
                    a.append(rectArray(zoneRect(zones[v.toString()])));
            c["detours"] = a;
        }
        for (const QString name : {"liveZone", "deadZone"})
            if (b[name].isString() && zones.contains(b[name].toString())) {
                const QString triName = name == "liveZone" ? "liveTriangle" : "deadTriangle";
                const auto old = rect(c[name].toArray()), r = zoneRect(zones[b[name].toString()]);
                QJsonArray tri;
                for (const auto &v : c[triName].toArray()) {
                    auto p = point(v.toArray());
                    tri.append(
                        QJsonArray{r.x() + (p.x() - old.x()) / std::max(.001, old.width()) * r.width(),
                                   r.y() + (p.y() - old.y()) / std::max(.001, old.height()) * r.height()});
                }
                if (!tri.isEmpty())
                    c[triName] = tri;
                c[name] = rectArray(r);
            }
    }

    void init() {
        m = {{"initialized", true},
             {"time", 0},
             {"status", "running"},
             {"reason", ""},
             {"stage", 0},
             {"done", QJsonObject{}},
             {"messages", QJsonArray{}},
             {"events", QJsonArray{}},
             {"variables", QJsonObject{{"Баллы", 0}, {"Штраф, с", 0}, {"Этап", 0}, {"Круги", 0}}},
             {"previous", QJsonObject{}},
             {"stationary", QJsonObject{}},
             {"route", QJsonObject{}},
             {"offline", QJsonObject{}},
             {"returnStage", 0}};
        auto previous = m["previous"].toObject();
        for (const auto &v : robots) {
            auto r = v.toObject();
            previous[id(r)] = pose(r);
        }
        m["previous"] = previous;
        if (robots.isEmpty()) {
            fail("На поле отсутствует робот.");
            return;
        }
        for (const auto &v : robots) {
            const auto r = v.toObject();
            const auto bounds = localBody(r).boundingRect();
            double maxL = c["maxSize"].toDouble(40), maxW = c["maxWidth"].toDouble(maxL);
            const bool strict = c["strictSize"].toBool();
            if (strict ? (bounds.width() >= maxL - 1e-6 || bounds.height() >= maxW - 1e-6)
                       : (bounds.width() > maxL + 1e-6 || bounds.height() > maxW + 1e-6)) {
                fail("Габариты робота с датчиками и неподвижными клешнями превышают ограничения.");
                return;
            }
        }
        if (c["relay"].toBool() && robots.size() != 2) {
            fail("В этом виде нужны два робота.");
            return;
        }
        const auto b = c["zoneBindings"].toObject();
        const auto starts = b["starts"].toArray();
        if (relay53()) {
            const auto start = relayStartArea();
            const auto transfer = relayTransfer();
            for (const auto &v : robots) {
                const auto bounds = body(v.toObject()).boundingRect();
                if (!start.contains(bounds) || bounds.top() > transfer.center().y() ||
                    bounds.bottom() < transfer.center().y()) {
                    fail("Оба робота должны стоять целиком внутри зоны передачи, вдоль линии.");
                    return;
                }
            }
            const auto batonKey = c["baton"].toString();
            const auto baton = pos(props.value(batonKey));
            const double offset = c["relayBoundaryWidth"].toDouble(3) / 2;
            const QPointF left(transfer.left() + offset, transfer.center().y());
            const QPointF right(transfer.right() - offset, transfer.center().y());
            if (!props.contains(batonKey) || (magnitude(baton - left) >= 1 && magnitude(baton - right) >= 1)) {
                fail("Поставь эстафетную палочку на одну из двух отметок зоны передачи.");
                return;
            }
            setVariable("Сходы", 0);
            return;
        }
        for (int i = 0; i < std::min(starts.size(), robots.size()); ++i)
            if (coverage(starts[i].toString(), robots[i].toObject()) < .99999) {
                fail("Робот должен полностью находиться в своей зоне старта.");
                return;
            }
        if (c["relay"].toBool() && !b["transfer"].toString().isEmpty())
            for (const auto &v : robots)
                if (coverage(b["transfer"].toString(), v.toObject()) < .99999) {
                    fail("Оба робота должны полностью находиться в зоне передачи.");
                    return;
                }
    }

    bool stopped(const QJsonObject &r, double dt) const {
        const auto old = m["previous"].toObject()[id(r)].toArray();
        const double a = angle(r) - at(old, 2).toDouble();
        return magnitude(pos(r) - point(old)) / std::max(1e-9, dt) < .03 &&
               std::abs(std::atan2(std::sin(a), std::cos(a))) / std::max(1e-9, dt) < .003;
    }

    double stationary(const QString &key) const {
        return m["stationary"].toObject()[key].toDouble();
    }

    int stage() const {
        return m["stage"].toInt();
    }

    bool detour(const QJsonObject &r) const {
        for (const auto &v : c["detours"].toArray())
            if (rect(v.toArray()).contains(pos(r)))
                return true;
        return false;
    }

    void progress(const QJsonObject &r, const QJsonArray &route) {
        auto a = m["route"].toObject();
        int i = a[id(r)].toInt();
        while (i < route.size() && near(r, route[i].toArray()))
            ++i;
        a[id(r)] = i;
        m["route"] = a;
    }

    void checkLine(const QJsonObject &r, double dt) {
        if (!c["line"].toBool())
            return;
        auto a = m["offline"].toObject();
        const auto key = id(r);
        const double nearest = pathDistance(pos(r), c["centerline"].toArray());
        a[key] = nearest > extent(r) + c["lineWidth"].toDouble(5) / 2 ? a[key].toDouble() + dt : 0;
        m["offline"] = a;
        if (a[key].toDouble() > 5)
            fail("Робот сошёл с линии за допустимые пределы.");
    }

    void tick() {
        const double dt = std::max(0., now - m["time"].toDouble());
        auto stationaryValues = m["stationary"].toObject();
        for (const auto &v : robots) {
            const auto r = v.toObject();
            stationaryValues[id(r)] = stopped(r, dt) ? stationaryValues[id(r)].toDouble() + dt : 0;
            const auto mechanism = r["mechanism"].toObject();
            if (!mechanism.isEmpty() && mechanism["type"].toString() != "fixed") {
                const auto size = localBody(r).boundingRect();
                const double maxL = c["runningMaxSize"].toDouble(c["maxSize"].toDouble(40)),
                             maxW = c["runningMaxWidth"].toDouble(c["maxWidth"].toDouble(maxL));
                if (size.width() > maxL + 1e-6 || size.height() > maxW + 1e-6) {
                    fail("Механизм вышел за допустимый габарит робота.");
                    return;
                }
            }
        }
        m["stationary"] = stationaryValues;
        const auto r = robots[0].toObject();
        if (c["car"].toBool())
            rally(r, dt);
        else if (c["travel"].toBool())
            travel(r);
        else if (c["rescue"].toBool())
            rescue(r);
        else if (c["relay"].toBool() && !m["relayRestartRequired"].toBool())
            relay(dt);
        const double elapsed = relay53() ? relayElapsed() : courseTime();
        if (m["status"].toString() == "running" && elapsed >= c["limit"].toDouble(180)) {
            if (c["relay"].toBool()) {
                m.remove("relayRestartRequired");
                finish("success", "Время эстафеты истекло.");
            } else if (c["rescue"].toBool())
                finish("incomplete", "Время попытки истекло. Сохранён частичный результат.");
            else
                fail("Превышено время попытки.");
        }
        setVariable("Этап", stage());
        setVariable("Результат, с", elapsed + variable("Штраф, с"));
        auto previous = m["previous"].toObject();
        for (const auto &v : robots) {
            auto o = v.toObject();
            previous[id(o)] = pose(o);
        }
        m["previous"] = previous;
        QJsonObject oldProps;
        for (auto i = props.begin(); i != props.end(); ++i)
            oldProps[i.key()] = QJsonArray{pos(i.value()).x(), pos(i.value()).y()};
        m["previousProps"] = oldProps;
        m["time"] = now;
    }

    static bool shortestReturn(const QJsonObject &maze, const QJsonArray &cells) {
        const auto path = maze["path"].toArray(), edges = maze["edges"].toArray();
        if (cells.isEmpty() || cells.size() != path.size() || cells.first() != path.last() ||
            cells.last() != path.first())
            return false;
        for (int i = 1; i < cells.size(); ++i) {
            if (edges.isEmpty()) {
                if (cells.at(i) != path.at(path.size() - 1 - i)) return false;
                continue;
            }
            const auto a = cells.at(i - 1), b = cells.at(i);
            if (!edges.contains(QJsonArray{a, b}) && !edges.contains(QJsonArray{b, a}))
                return false;
        }
        return true;
    }

    void travel(const QJsonObject &r) {
        const auto stages = c["stages"].toArray();
        const auto atGate = [&](const QJsonArray &p) {
            if (c["travelVersion"] != "4.2" || p.size() < 3) return near(r, p);
            const auto v = pos(r) - point(p);
            return std::max(std::abs(v.x()), std::abs(v.y())) <= p.at(2).toDouble();
        };
        int step = stage();
        if (step < stages.size() && (step == 3 ? near(r, stages[step].toArray()) : atGate(stages[step].toArray()))) {
            static const int awards[]{40, 80, 40, 0};
            event("stage-" + QString::number(step), QString("Пройден этап %1").arg(step + 1),
                  step < 4 ? awards[step] : 0);
            m["stage"] = ++step;
        }
        if (step == 1 && !m["returning"].toBool()) {
            const auto maze = c["travelMaze"].toObject();
            const auto origin = point(maze["origin"].toArray());
            const double cell = maze["cell"].toDouble(30), e = extent(r);
            const auto p = pos(r);
            if (p.x() < origin.x() - e || p.x() > origin.x() + maze["cols"].toInt() * cell + e ||
                p.y() < origin.y() || p.y() > origin.y() + maze["rows"].toInt() * cell) {
                fail("Робот покинул лабиринт до его финиша.");
                return;
            }
        }
        if (step == 1) {
            const auto maze = c["travelMaze"].toObject();
            const auto p = pos(r) - point(maze["origin"].toArray());
            const double cell = maze["cell"].toDouble(30);
            const int index =
                int(std::floor(p.x() / cell)) + maze["cols"].toInt() * int(std::floor(p.y() / cell));
            if (!m.contains("travelCell") || m["travelCell"].toInt() != index) {
                m["travelCell"] = index;
                m["cellTime"] = now;
            }
            if (now - m["cellTime"].toDouble(now) >= 30) {
                fail("Робот не покидает ячейку лабиринта 30 секунд.");
                return;
            }
        }
        if (step == 0 || step == 2) {
            const auto line = at(c["stageLines"].toArray(), step).toArray();
            if (!detour(r) && pathDistance(pos(r), line) > extent(r) + 1.5) {
                fail("Сход с линии вне зоны объезда.");
                return;
            }
        }
        const auto ring = c["ring"].toObject();
        const QPointF center(ring["cx"].toDouble(), ring["cy"].toDouble());
        for (const auto &v : c["white"].toArray()) {
            const auto key = v.toString();
            if (!props.contains(key))
                continue;
            const auto p = props[key];
            if (magnitude(pos(p) - center) - p["radius"].toDouble(33) / 10 >= ring["radius"].toDouble())
                event(key, "Кегля вытолкнута.", 5);
        }
        if (step != stages.size())
            return;
        if (!c["return"].toBool()) {
            const auto finishId = c["zoneBindings"].toObject()["finish"].toString();
            const bool inside =
                finishId.isEmpty() ? near(r, c["finish"].toArray()) : coverage(finishId, r) >= .999;
            if (inside && stationary(id(r)) >= .1)
                finish("success", "Большое путешествие завершено.");
            return;
        }
        if (!m["returning"].toBool()) {
            m["returning"] = true;
            m["returnStage"] = stages.size() - 2;
        }
        QJsonArray targets;
        for (int i = stages.size() - 2; i >= 0; --i)
            targets.append(stages[i]);
        targets.append(c["home"]);
        if (c["returnZones"].toArray().size() == targets.size())
            targets = c["returnZones"].toArray();
        const int index = stages.size() - 2 - m["returnStage"].toInt();
        if (index == 2) {
            const auto maze = c["travelMaze"].toObject();
            const auto p = pos(r) - point(maze["origin"].toArray());
            const double cell = maze["cell"].toDouble(30);
            const int cx = int(std::floor(p.x() / cell)), cy = int(std::floor(p.y() / cell));
            const bool inside = cx >= 0 && cx < maze["cols"].toInt() && cy >= 0 && cy < maze["rows"].toInt();
            auto target = at(stages, 1).toArray();
            if (target.size() > 2)
                target[2] = 35;
            if (!inside && !near(r, target) && !atGate(at(targets, 2).toArray())) {
                fail("Робот покинул лабиринт на обратном пути.");
                return;
            }
            if (inside) {
                auto cells = m["returnCells"].toArray();
                const int cellId = cx + cy * maze["cols"].toInt();
                if (cells.isEmpty() || cells.last().toInt() != cellId) {
                    cells.append(cellId);
                    m["returnCellSince"] = now;
                } else if (now - m["returnCellSince"].toDouble(now) >= 30) {
                    fail("Робот не покидает ячейку лабиринта 30 секунд.");
                    return;
                }
                m["returnCells"] = cells;
            }
        }
        const bool enteredMaze = index == 1 && c["travelVersion"] == "4.2" &&
                                 atGate(at(targets, 1).toArray());
        if (enteredMaze) {
            const auto maze = c["travelMaze"].toObject();
            m["returnCells"] = QJsonArray{maze["cols"].toInt() - 1};
            m["returnCellSince"] = now;
        }
        if ((index == 1 && !enteredMaze) || index == 3) {
            const auto line = at(c["stageLines"].toArray(), index == 1 ? 2 : 0).toArray();
            if (!detour(r) && pathDistance(pos(r), line) > extent(r) + 1.5) {
                fail("Сход с линии на обратном пути.");
                return;
            }
        }
        if (index < targets.size() && atGate(targets[index].toArray())) {
            const auto cargo = props.value(c["cargo"].toString());
            const bool carried =
                magnitude(pos(cargo) - pos(r)) < extent(r) + cargo["radius"].toDouble(33) / 10 + 2;
            const bool shortest = index == 2 &&
                shortestReturn(c["travelMaze"].toObject(), m["returnCells"].toArray());
            const double award = shortest ? (carried ? 80 : 40) : (carried ? 40 : 20);
            event("return-" + QString::number(index),
                  index == 0 ? "Выход из кегельринга" : QString("Обратный этап %1").arg(index), award);
            if (shortest)
                event("shortest-return", "Обратный лабиринт пройден по кратчайшему пути.");
            m["returnStage"] = m["returnStage"].toInt() - 1;
            if (index == targets.size() - 1) {
                const auto home = c["home"].toArray();
                const auto offset = pos(cargo) - point(home);
                const double half = at(home, 2).toDouble(15);
                if (carried && std::hypot(std::max(0., std::abs(offset.x()) - half),
                                          std::max(0., std::abs(offset.y()) - half)) <=
                               cargo["radius"].toDouble(33) / 10)
                    finish("success", "Центральная кегля доставлена на старт.");
                else
                    fail("Робот вернулся без центральной кегли.");
            }
        }
    }

    void commitTiles() {
        for (int i = 0; i < stage(); ++i)
            if (done("visited-" + QString::number(i)))
                event("tile-" + QString::number(i), "Плитка зачтена на контрольной точке.", 5);
    }

    void rescue(const QJsonObject &r) {
        const auto tiles = c["tiles"].toArray(),
                   bindings = c["zoneBindings"].toObject()["tileZones"].toArray();
        int step = stage();
        if (step < tiles.size()) {
            bool onTile = false;
            if (step < bindings.size())
                onTile = coverage(bindings[step].toString(), r) > .5;
            else {
                const auto origin = point(c["tileOrigin"].toArray());
                const int n = tiles[step].toObject()["node"].toInt();
                QPainterPath tile;
                tile.addRect(origin.x() + (n % 7) * 30, origin.y() + (n / 7) * 30, 30, 30);
                const auto p = body(r);
                onTile = area(p.intersected(tile)) / std::max(1e-9, area(p)) > .5;
            }
            if (onTile) {
                if (step > 0) {
                    const auto kind = tiles[step - 1].toObject()["type"].toString();
                    const int bonus = kind == "obstacle"                                       ? 20
                                      : QStringList{"gap", "tee", "crossroads"}.contains(kind) ? 10
                                                                                               : 0;
                    event("hazard-" + QString::number(step - 1), "Пройдена помеха: " + kind, bonus);
                }
                mark("visited-" + QString::number(step));
                m["stage"] = ++step;
                if (tiles[step - 1].toObject()["type"].toString() == "checkpoint")
                    commitTiles();
            }
        }
        if (step < tiles.size())
            return;
        const auto p = pos(r);
        if (p.x() >= 170 && p.x() <= 290 && p.y() >= 160 && p.y() <= 250 && !tiles.isEmpty()) {
            const auto kind = tiles.last().toObject()["type"].toString();
            const int bonus = kind == "obstacle"                                       ? 20
                              : QStringList{"gap", "tee", "crossroads"}.contains(kind) ? 10
                                                                                       : 0;
            event("hazard-" + QString::number(tiles.size() - 1), "Пройдена последняя плитка.", bonus);
        }
        const double dt = std::max(1e-9, now - m["time"].toDouble());
        const auto victims = c["victims"].toArray();
        const auto robotVertices = vertices(body(r));
        for (const auto &v : victims) {
            const auto victim = v.toObject();
            const QString key = victim["id"].toString();
            if (!props.contains(key))
                continue;
            const auto obj = props[key];
            const bool live = victim["live"].toBool();
            const auto target = rect(c[live ? "liveZone" : "deadZone"].toArray());
            const auto pp = pos(obj);
            const double radius = obj["radius"].toDouble(25) / 10;
            bool inside = target.adjusted(radius, radius, -radius, -radius).contains(pp);
            const auto triangle = c[live ? "liveTriangle" : "deadTriangle"].toArray();
            for (int i = 0; i < triangle.size(); ++i) {
                const auto a = point(triangle[i].toArray()),
                           b = point(triangle[(i + 1) % triangle.size()].toArray());
                if (cross(b - a, pp - a) < radius * magnitude(b - a))
                    inside = false;
            }
            bool contact = false;
            for (int i = 0; i < robotVertices.size(); ++i)
                if (segmentDistance(pp, robotVertices[i], robotVertices[(i + 1) % robotVertices.size()]) <=
                    radius + .05)
                    contact = true;
            double speed = 0;
            if (obj.contains("vx"))
                speed = std::hypot(obj["vx"].toDouble(), obj["vy"].toDouble()) / 10;
            else {
                const auto old = m["previousProps"].toObject()[key].toArray();
                if (old.size() == 2)
                    speed = magnitude(pp - point(old)) / dt;
            }
            if (inside && obj["heldBy"].toInt(-1) < 0 && !contact && speed < 1) {
                bool ready = true;
                if (!live)
                    for (const auto &a : victims) {
                        auto q = a.toObject();
                        if (q["live"].toBool() && !done(q["id"].toString()))
                            ready = false;
                    }
                if (ready)
                    event(key, QString("Эвакуирован %1 пострадавший.").arg(live ? "живой" : "погибший"));
            }
        }
        int rescued = 0;
        for (const auto &v : victims)
            if (done(v.toObject()["id"].toString()))
                ++rescued;
        setVariable("Эвакуировано", rescued);
        setVariable("Множитель эвакуации", std::round(std::pow(1.4, rescued) * 1e6) / 1e6);
        const auto finishId = c["zoneBindings"].toObject()["finish"].toString();
        const bool atFinish =
            finishId.isEmpty() ? near(r, c["finish"].toArray()) : coverage(finishId, r) > .5;
        if (atFinish && stationary(id(r)) > 5) {
            commitTiles();
            event("exit", "Финишная остановка: бонус выхода.", 60);
            finish("success", "Робот завершил маршрут и остановился на финише более 5 секунд.");
        }
    }

    bool wholeOutside(const QJsonObject &r, const QRectF &zone) const {
        for (const auto &p : vertices(body(r)))
            if (zone.contains(p))
                return false;
        return true;
    }

    bool relay53() const {
        return c["relay"].toBool() && c["relayVersion"].toString() == "5.3";
    }

    QRectF relayTransfer() const {
        return rect(c["transfer"].toObject()["rect"].toArray());
    }

    QRectF relayStartArea() const {
        const double width = c["relayBoundaryWidth"].toDouble(3);
        return relayTransfer().adjusted(width, 0, -width, 0);
    }

    double relayElapsed() const {
        return std::clamp(now - m.value("relayStart").toDouble(now), 0., c["limit"].toDouble(180));
    }

    void relayDeparture(const QString &reason, bool stoppedEarly = false) {
        const int departures = static_cast<int>(variable("Сходы")) + 1;
        setVariable("Сходы", departures);
        event(QString("relay-departure-%1").arg(departures), reason, -1);
        if (stoppedEarly) {
            m.remove("relayRestartRequired");
            finish("incomplete", reason);
        } else {
            m["relayRestartRequired"] = true;
            m["reason"] = reason;
            for (const auto key : {"lastHolder", "batonLap", "batonReady", "relayPending", "relayDirections",
                                   "relayLocked", "relayExited", "route", "offline", "stationary"})
                m.remove(QLatin1String(key));
        }
    }

    bool relayChecksLine(const QJsonArray &centerline) {
        if (!c["line"].toBool() || centerline.size() < 2)
            return true;
        QPainterPath path(point(centerline[0].toArray()));
        for (int i = 1; i < centerline.size(); ++i)
            path.lineTo(point(centerline[i].toArray()));
        QPainterPathStroker stroke;
        stroke.setWidth(c["lineWidth"].toDouble(5));
        const auto line = stroke.createStroke(path);
        for (const auto &v : robots)
            if (!line.intersects(body(v.toObject()))) {
                relayDeparture("Робот сошёл с линии.");
                return false;
            }
        return true;
    }

    bool relayBatonTouchesRobot(const QJsonObject &baton, const QString &last) const {
        QPainterPath contact;
        const double radius = baton["radius"].toDouble(25) / 10 + .05;
        contact.addEllipse(pos(baton), radius, radius);
        for (const auto &v : robots) {
            const auto r = v.toObject();
            if (id(r) == last)
                return contact.intersects(body(r));
        }
        return false;
    }

    void relay(double dt) {
        const auto batonKey = c["baton"].toString();
        if (!props.contains(batonKey)) {
            fail("На поле отсутствует эстафетная палочка.");
            return;
        }
        const auto baton = props[batonKey];
        QString holder;
        QJsonObject robot;
        const int holderId = baton["heldBy"].toInt(-1);
        for (const auto &v : robots)
            if (v.toObject()["id"].toInt() == holderId) {
                robot = v.toObject();
                holder = id(robot);
                break;
            }
        const auto transfer = relayTransfer();
        const bool inside = transfer.contains(pos(baton));
        const auto last = m["lastHolder"].toString();
        const bool currentRules = relay53();
        if (currentRules) {
            if (!m.contains("relayStart")) {
                const auto start = relayStartArea();
                for (const auto &v : robots) {
                    if (!start.contains(body(v.toObject()).boundingRect())) {
                        m["relayStart"] = now;
                        log(studio::Localization::text("Начат отсчёт времени эстафеты."));
                        break;
                    }
                }
            }
            if (m.contains("relayStart") && !relayChecksLine(c["centerline"].toArray()))
                return;
        }
        if (!holder.isEmpty()) {
            auto directions = m["relayDirections"].toObject();
            auto locked = m["relayLocked"].toObject();
            auto exited = m["relayExited"].toObject();
            if (holder != last) {
                if (!last.isEmpty() && m["batonLap"].toBool() && m["batonReady"].toBool() && inside)
                    m["relayPending"] = holder;
                else if (currentRules)
                    m.remove("relayPending");
                m["lastHolder"] = holder;
                auto route = m["route"].toObject();
                route[holder] = 0;
                m["route"] = route;
                m["batonLap"] = false;
                m["batonReady"] = false;
                locked.remove(holder);
                if (currentRules)
                    exited.remove(holder);
                directions[holder] = std::cos(angle(robot)) > 0 ? 0 : 1;
            }
            if (currentRules)
                m["batonReady"] = false;
            if (!locked[holder].toBool()) {
                const double dx =
                    pos(robot).x() - at(m["previous"].toObject()[holder].toArray(), 0).toDouble();
                const int direction = dx > 0 ? 0 : 1;
                if (std::abs(dx) > .001 && direction != directions[holder].toInt()) {
                    directions[holder] = direction;
                    auto route = m["route"].toObject();
                    route[holder] = 0;
                    m["route"] = route;
                }
            }
            const auto routes = c["relayRoutes"].toArray();
            const auto route =
                routes.isEmpty() ? c["route"].toArray() : at(routes, directions[holder].toInt()).toArray();
            progress(robot, route);
            const bool outside = currentRules ? !body(robot).intersects(transfer) : wholeOutside(robot, transfer);
            if (outside) {
                exited[holder] = true;
                locked[holder] = true;
            }
            if (m["route"].toObject()[holder].toInt() >= route.size() && exited[holder].toBool())
                m["batonLap"] = true;
            if (m["relayPending"].toString() == holder && outside && !inside) {
                setVariable("Баллы", variable("Баллы") + 1);
                setVariable("Круги", variable("Круги") + 1);
                log(studio::Localization::text("Эстафета передана, следующий робот выехал на круг."));
                if (!variables().contains("Первая передача, с"))
                    setVariable("Первая передача, с", currentRules ? relayElapsed() : now);
                m.remove("relayPending");
            }
            m["relayDirections"] = directions;
            m["relayLocked"] = locked;
            m["relayExited"] = exited;
            if (!currentRules)
                checkLine(robot, dt);
            if (!currentRules && m["offline"].toObject()[holder].toDouble() > 0) {
                event("off-" + QString::number(int(variable("Круги"))), "Сход с линии.", -1);
                fail("Сход с линии: заезд прерван, сохранён штраф.");
            }
        } else if (inside && m["batonLap"].toBool())
            m["batonReady"] = true;
        else if (!last.isEmpty() && !inside) {
            if (currentRules) {
                if (!relayBatonTouchesRobot(baton, last))
                    relayDeparture("Палочка потеряна вне зоны передачи.");
            } else {
                event("drop-" + QString::number(int(variable("Круги"))), "Потеря палочки вне зоны передачи.", -1);
                fail("Палочка потеряна вне зоны передачи.");
            }
        }
    }

    double courseTime() const {
        if (c["rallyVersion"].toInt() != 7)
            return now;
        return m.contains("rallyStart") ? std::max(0., now - m["rallyStart"].toDouble()) : 0.;
    }

    void rally(const QJsonObject &r, double dt) {
        if (c["rallyVersion"].toInt() == 7) {
            const auto center = point(c["coordinateTranslationCm"].toArray());
            const int direction = c["sign"].toInt(1);
            double front = -1e9;
            for (const auto &p : vertices(body(r)))
                front = std::max(front, direction * (p.x() - center.x()));
            const bool atLine = std::abs(pos(r).y() - center.y()) <= c["halfWidth"].toDouble(100);
            const bool crossed = atLine && front >= 0 && m.value("rallyFront").toDouble(-1) < 0;
            m["rallyFront"] = front;
            if (!m.contains("rallyStart")) {
                if (crossed)
                    m["rallyStart"] = now;
                return;
            }
            progress(r, c["route"].toArray());
            if (crossed && m["route"].toObject()[id(r)].toInt() >= c["route"].toArray().size() &&
                courseTime() <= c["limit"].toDouble(180)) {
                setVariable("Круги", 1);
                finish("success", "Круг завершён.");
            }
            return;
        }
        progress(r, c["route"].toArray());
        const auto stop = c["stop"].toObject();
        const auto center = point(stop["point"].toArray());
        double a = stop["heading"].toDouble();
        if (std::abs(a) > 2 * pi)
            a *= pi / 180;
        const QPointF forward(std::cos(a), std::sin(a));
        double lo = 1e9, hi = -1e9;
        for (const auto &p : vertices(body(r))) {
            const double f = dot(p - center, forward);
            lo = std::min(lo, f);
            hi = std::max(hi, f);
        }
        const double lateral = std::abs(cross(forward, pos(r) - center));
        if (lateral < stop["half"].toDouble() + extent(r) && lo < 12.5 && hi > -12.5) {
            m["stopSeen"] = true;
            if (stopped(r, dt) && stationary(id(r)) >= .03 && !m["stopDone"].toBool()) {
                m["stopDone"] = true;
                event("stop", "Остановка на стоп-линии.", 0, hi > 12.5 ? 10 : 0);
            }
        }
        if (m["stopSeen"].toBool() && lo >= 12.5 && !m["stopDone"].toBool()) {
            m["stopDone"] = true;
            event("stop", "Стоп-линия пройдена без остановки: +20 с.", 0, 20);
        }
        if (r["blocked"].toBool()) {
            double best = 1e9, bestAlong = 0, offsets[2]{0, 0};
            int bestIndex = -1, index = 0;
            QMap<int, double> starts;
            for (const auto &v : s["items"].toArray()) {
                const auto o = v.toObject();
                if (o["type"].toString() != "wall")
                    continue;
                QPointF start = pos(o), end(o["x2"].toDouble() / 10, o["y2"].toDouble() / 10);
                if (!o.contains("x2")) {
                    if (o["width"].toDouble() >= o["height"].toDouble())
                        end = start + QPointF(o["width"].toDouble() / 10, 0);
                    else
                        end = start + QPointF(0, o["height"].toDouble() / 10);
                }
                const auto d = end - start;
                const double length = magnitude(d);
                if (length < 1e-9)
                    continue;
                const double along = std::clamp(dot(pos(r) - start, d) / length, 0., length);
                const double distance = magnitude(pos(r) - start - d * (along / length));
                starts[index] = offsets[index % 2];
                if (distance < best) {
                    best = distance;
                    bestIndex = index;
                    bestAlong = along;
                }
                offsets[index % 2] += length;
                ++index;
            }
            if (bestIndex >= 0) {
                const int metre = int((starts[bestIndex] + bestAlong) / 100);
                event(QString("wall-%1-%2").arg(bestIndex % 2).arg(metre), "Касание борта: +10 с.", 0, 10);
            }
        }
        if (stationary(id(r)) > 10)
            fail("Робот не перемещается более 10 секунд.");
        const auto finishId = c["zoneBindings"].toObject()["finish"].toString();
        if (m["route"].toObject()[id(r)].toInt() >= c["route"].toArray().size() &&
            (finishId.isEmpty() || coverage(finishId, r) >= .5)) {
            setVariable("Круги", 1);
            finish("success", "Круг завершён. Штрафы включены во время.");
        }
    }

    QJsonObject snapshot() const {
        auto vars = variables();
        double score = vars["Баллы"].toDouble();
        if (c["rescue"].toBool()) {
            vars["Очки линии и выхода"] = score;
            score = std::round(score * vars["Множитель эвакуации"].toDouble(1) * 1000) / 1000;
            vars["Баллы"] = score;
        }
        const bool currentRelay = relay53();
        if (!currentRelay)
            score = std::max(0., score);
        const double elapsed = currentRelay ? variable("Результат, с") : courseTime();
        const auto status = m["status"].toString();
        QJsonArray checks;
        auto check = [&](QString key, QString title, double value, double target, QString unit = QString()) {
            checks.append(QJsonObject{{"id", key},
                                      {"title", title},
                                      {"value", value},
                                      {"target", target},
                                      {"unit", unit},
                                      {"done", value >= target}});
        };
        if (c["travel"].toBool()) {
            check("out", "Прямые этапы", std::min(stage(), 4), 4);
            int cans = 0;
            for (const auto &v : c["white"].toArray())
                if (done(v.toString()))
                    ++cans;
            check("cans", "Вытолкнутые кегли", cans, 8);
            if (c["return"].toBool()) {
                int back = 0;
                for (int i = 0; i < 4; ++i)
                    if (done("return-" + QString::number(i)))
                        ++back;
                check("back", "Обратные этапы", back, 4);
                check("cargo", "Доставка центральной кегли", status == "success" ? 1 : 0, 1);
            }
        } else if (c["rescue"].toBool()) {
            check("tiles", "Плитки по порядку", stage(), c["tiles"].toArray().size());
            int live = 0, dead = 0;
            for (const auto &v : c["victims"].toArray()) {
                auto a = v.toObject();
                if (done(a["id"].toString())) {
                    if (a["live"].toBool())
                        ++live;
                    else
                        ++dead;
                }
            }
            check("live", "Серебристые пострадавшие", live, 2);
            check("dead", "Чёрный пострадавший", dead, 1);
            check("stop", "Остановка на финише",
                  robots.isEmpty() ? 0 : std::min(5., stationary(id(robots[0].toObject()))), 5, "с");
        } else if (c["relay"].toBool()) {
            check("transfers", "Подтверждённые передачи", variable("Круги"), 1);
            check("clock", "Время попытки", std::min(elapsed, c["limit"].toDouble(180)), c["limit"].toDouble(180),
                  "с");
        } else {
            check("route", "Маршрут по порядку",
                  robots.isEmpty() ? 0 : m["route"].toObject()[id(robots[0].toObject())].toInt(),
                  c["route"].toArray().size());
            if (c["rallyVersion"].toInt() != 7)
                check("stop", "Обработка стоп-линии", m["stopDone"].toBool() ? 1 : 0, 1);
            check("finish", "Финиш после маршрута", status == "success" ? 1 : 0, 1);
        }
        const QString metric = c["car"].toBool() ? "time" : c["relay"].toBool() ? "transfers" : "points";
        QJsonObject outcome{{"metric", metric},
                            {"score", score},
                            {"time", elapsed},
                            {"penalty", variable("Штраф, с")},
                            {"adjustedTime", elapsed + variable("Штраф, с")},
                            {"limit", c["limit"]}};
        QJsonObject zoneCoverage;
        for (auto i = zones.begin(); i != zones.end(); ++i) {
            double best = 0;
            for (const auto &v : robots)
                best = std::max(best, coverage(i.key(), v.toObject()));
            zoneCoverage[i.key()] = best;
        }
        return {{"kind", type},
                {"title", c["title"].toString(s["title"].toString())},
                {"status", status},
                {"reason", m["reason"]},
                {"score", score},
                {"variables", vars},
                {"checks", checks},
                {"outcome", outcome},
                {"zones", zoneCoverage},
                {"events", m["events"]},
                {"messages", m["messages"]},
                {"elapsed", elapsed},
                {"time", elapsed},
                {"limit", c["limit"]},
                {"finished", status != "running"},
                {"failed", status == "failed"},
                {"timedOut", elapsed >= c["limit"].toDouble(180) && status != "running"},
                {"restartRequired", m["relayRestartRequired"].toBool()},
                {"relayVersion", c["relayVersion"]},
                {"automaticSupported", true},
                {"course", QJsonObject{{"type", type}, {"seed", c["seed"]}, {"stage", stage()}}}};
    }

    const QJsonObject &s, &st;
    QJsonObject &m, c;
    QString type;
    double now;
    QJsonArray robots;
    QMap<QString, QJsonObject> zones, props;
};

class Tennis {
  public:
    Tennis(const QJsonObject &scene, const QJsonObject &state, QJsonObject &memory)
        : s(scene), st(state), m(memory), robots(state["robots"].toArray()),
          cfg(scene["task"].toObject()["tennis"].toObject()),
          now(std::min(60., state["time"].toDouble() / 1000)) {
        field = rect(cfg["field"].toArray());
        if (field.width() <= 0)
            field = QRectF(300, 200, 200, 100);
        left = field.x() + 87.5;
        neutralLeft = field.x() + 92.5;
        neutralRight = field.x() + 107.5;
        right = field.x() + 112.5;
        for (const auto &v : state["items"].toArray()) {
            const auto o = v.toObject();
            if (o["type"].toString() == "ball" || o["type"].toString() == "can")
                props.append(o);
        }
    }

    QJsonObject run() {
        if (!m["initialized"].toBool() || now < m["time"].toDouble())
            init();
        if (m["status"].toString() == "running")
            tick();
        m["time"] = now;
        return snapshot();
    }

  private:
    QString name(int i) const {
        return i < robots.size() ? robots[i].toObject()["name"].toString(QString("EV3 %1").arg(i + 1))
                                 : QString("EV3 %1").arg(i + 1);
    }

    void log(const QString &text) {
        auto a = m["messages"].toArray();
        a.append(QJsonObject{{"time", now}, {"text", text}});
        while (a.size() > 200)
            a.removeFirst();
        m["messages"] = a;
    }

    QJsonValue zone(QPointF p) const {
        if (p.y() >= field.y() && p.y() <= field.bottom()) {
            if (p.x() >= field.x() && p.x() < left)
                return 0;
            if (p.x() > right && p.x() <= field.right())
                return 1;
            if (p.x() >= left && p.x() <= right)
                return "neutral";
        }
        return "out";
    }

    static bool side(const QJsonValue &v) {
        return v.isDouble() && (v.toInt() == 0 || v.toInt() == 1);
    }

    void increment(const QString &key, int i) {
        auto a = m[key].toArray();
        while (a.size() < 2)
            a.append(0);
        a[i] = a[i].toInt() + 1;
        m[key] = a;
    }

    QJsonArray tally() const {
        int counts[2]{0, 0}, neutral = 0;
        const auto scored = m["scored"].toObject();
        for (int i = 0; i < props.size(); ++i) {
            if (scored.contains(QString::number(i)))
                continue;
            const auto p = pos(props[i].toObject());
            const int zone = p.x() < left ? 0 : p.x() > right ? 1 : -1;
            if (zone >= 0)
                ++counts[zone];
            else
                ++neutral;
        }
        const auto goals = m["goals"].toArray(), outs = m["outs"].toArray(),
                   penalties = m["penalties"].toArray();
        const int lost0 = counts[0] + at(goals, 0).toInt() + at(outs, 0).toInt() + at(penalties, 0).toInt(),
                  lost1 = counts[1] + at(goals, 1).toInt() + at(outs, 1).toInt() + at(penalties, 1).toInt();
        return {QJsonArray{counts[0], counts[1]}, neutral, QJsonArray{lost1, lost0}};
    }

    QJsonValue decide() const {
        if (!m["unknown"].toArray().isEmpty())
            return QJsonValue();
        const auto scores = tally()[2].toArray();
        if (scores[0].toInt() != scores[1].toInt())
            return scores[0].toInt() > scores[1].toInt() ? 0 : 1;
        const auto goals = m["goals"].toArray();
        if (at(goals, 0).toInt() != at(goals, 1).toInt())
            return at(goals, 1).toInt() > at(goals, 0).toInt() ? 0 : 1;
        return QJsonValue();
    }

    void end(QString reason, QString result = "final", QJsonValue winner = QJsonValue()) {
        m["status"] = result == "invalid" ? "failed" : "success";
        if (winner.isNull() && result == "final")
            winner = decide();
        if (result == "final" && !m["unknown"].toArray().isEmpty()) {
            result = "review";
            reason += " Требуется решение по спорному ауту.";
        } else if (result == "final" && winner.isNull()) {
            result = "draw";
            reason += " Равный счёт и число голов — переигровка или решение судьи.";
        }
        m["reason"] = reason;
        m["result"] = result;
        m["winner"] = winner;
        log(reason);
    }

    void init() {
        m = {{"initialized", true},
             {"time", 0},
             {"status", "running"},
             {"reason", ""},
             {"result", "running"},
             {"winner", QJsonValue()},
             {"goals", QJsonArray{0, 0}},
             {"outs", QJsonArray{0, 0}},
             {"penalties", QJsonArray{0, 0}},
             {"unknown", QJsonArray{}},
             {"scored", QJsonObject{}},
             {"messages", QJsonArray{}},
             {"lineInside", QJsonArray{false, false}},
             {"outsideSince", QJsonArray{QJsonValue(), QJsonValue()}},
             {"lastMotion", QJsonArray{0, 0}},
             {"moved", QJsonArray{false, false}},
             {"anchors", QJsonArray{}},
             {"lastZone", QJsonArray{}},
             {"dimensions", QJsonArray{}},
             {"clinchSince", QJsonValue()}};
        QStringList errors;
        if (robots.size() != 2)
            errors.append("Для тенниса назначьте ровно двух роботов.");
        if (props.size() != 6)
            errors.append("Нужны шесть теннисных мячей диаметром 5,6–5,8 см.");
        for (const auto &v : props) {
            const auto p = v.toObject();
            if (p["type"].toString() != "ball" || p["radius"].toDouble() / 10 < 2.8 ||
                p["radius"].toDouble() / 10 > 2.9) {
                errors.append("Нужны шесть теннисных мячей диаметром 5,6–5,8 см.");
                break;
            }
        }
        const double radius = props.isEmpty() ? 2.85 : props[0].toObject()["radius"].toDouble() / 10,
                     leftY = field.y() + 85 - 12.5 - radius, rightY = field.y() + 15 + 12.5 + radius,
                     pitch = 10 + 2 * radius;
        QJsonArray dimensions, anchors, zones;
        for (int i = 0; i < robots.size(); ++i) {
            auto r = robots[i].toObject();
            auto bounds = body(r).boundingRect(), local = localBody(r).boundingRect();
            dimensions.append(QJsonArray{local.width(), local.height()});
            anchors.append(pose(r));
            if (std::max(local.width(), local.height()) > 20 + 1e-6)
                errors.append(name(i) + ": конструкция с датчиками превышает 20 × 20 см.");
            const auto mechanism = r["mechanism"].toObject();
            if (!mechanism.isEmpty() && mechanism["type"].toString() != "fixed")
                errors.append(name(i) +
                              ": моторные захваты и пиналки запрещены; разрешены только неподвижные клешни.");
            const double edge = i == 0 ? bounds.left() : bounds.right(),
                         expected = i == 0 ? field.left() : field.right();
            const double da = angle(r) - i * pi;
            if (std::abs(edge - expected) > .5 || std::abs(pos(r).y() - (i == 0 ? leftY : rightY)) > .5 ||
                std::abs(std::atan2(std::sin(da), std::cos(da))) > 2 * pi / 180)
                errors.append(name(i) + ": старт у задней границы напротив своего правого мяча.");
        }
        if (errors.isEmpty())
            for (int team = 0; team < 2; ++team) {
                QList<QJsonObject> rows;
                for (const auto &v : props) {
                    auto p = v.toObject();
                    auto z = zone(pos(p));
                    if (side(z) && z.toInt() == team)
                        rows.append(p);
                }
                std::sort(rows.begin(), rows.end(),
                          [](const QJsonObject &a, const QJsonObject &b) { return pos(a).y() < pos(b).y(); });
                if (rows.size() != 3) {
                    errors.append("На каждой половине должно быть по три мяча.");
                    continue;
                }
                for (int i = 0; i < 3; ++i) {
                    const auto p = pos(rows[i]);
                    const double gap = team == 0 ? left - p.x() - radius : p.x() - radius - right,
                                 yy = team == 0 ? leftY - (2 - i) * pitch : rightY + i * pitch;
                    if (gap < 2 - 1e-6 || gap > 3 + 1e-6 || std::abs(p.y() - yy) > .5) {
                        errors.append("Расстановка мячей не соответствует регламенту.");
                        break;
                    }
                }
            }
        for (const auto &v : props)
            zones.append(zone(pos(v.toObject())));
        m["dimensions"] = dimensions;
        m["anchors"] = anchors;
        m["lastZone"] = zones;
        if (!errors.isEmpty()) {
            errors.removeDuplicates();
            end("Подготовка: " + errors.join(' '), "invalid");
        }
    }

    void updateBalls() {
        auto scored = m["scored"].toObject();
        auto unknown = m["unknown"].toArray(), lastZones = m["lastZone"].toArray();
        while (lastZones.size() < props.size())
            lastZones.append("out");
        for (int i = 0; i < props.size(); ++i) {
            const auto key = QString::number(i);
            if (scored.contains(key))
                continue;
            const auto o = props[i].toObject();
            const auto p = pos(o);
            const double radius = o["radius"].toDouble(28.5) / 10;
            const int conceded = p.x() + radius < field.left() ? 0 : p.x() - radius > field.right() ? 1 : -1;
            if (conceded >= 0) {
                increment("goals", conceded);
                scored[key] = QJsonObject{{"kind", "goal"}, {"side", conceded}};
                log(studio::Localization::text("Мяч %1: гол в ворота %2.").arg(i + 1).arg(name(conceded)));
            } else if (p.y() + radius < field.top() || p.y() - radius > field.bottom()) {
                int team = -1;
                const auto touch = o["lastTouch"];
                if (!touch.isNull() && !touch.isUndefined())
                    for (int j = 0; j < robots.size(); ++j)
                        if ((touch.isDouble() && touch.toInt() == robots[j].toObject()["id"].toInt()) ||
                            touch.toString() == QString("robot%1").arg(j + 1))
                            team = j;
                if (team < 0 && side(lastZones[i]))
                    team = lastZones[i].toInt();
                if (team < 0) {
                    unknown.append(i);
                    scored[key] = QJsonObject{{"kind", "unknown"}};
                    log(studio::Localization::text("Мяч %1: боковой аут, нужен судья — неизвестен последний толчок.")
                            .arg(i + 1));
                } else {
                    increment("outs", team);
                    scored[key] = QJsonObject{{"kind", "out"}, {"side", team}};
                    log(studio::Localization::text("Мяч %1: аут у %2.").arg(i + 1).arg(name(team)));
                }
            }
            lastZones[i] = zone(p);
        }
        m["scored"] = scored;
        m["unknown"] = unknown;
        m["lastZone"] = lastZones;
    }

    void tick() {
        updateBalls();
        QList<QPainterPath> paths;
        QList<QRectF> boxes;
        QSet<int> losers;
        auto anchors = m["anchors"].toArray(), lastMotion = m["lastMotion"].toArray(),
             moved = m["moved"].toArray(), lineInside = m["lineInside"].toArray(),
             outsideSince = m["outsideSince"].toArray();
        const auto dimensions = m["dimensions"].toArray();
        for (int i = 0; i < 2; ++i) {
            const auto r = robots[i].toObject();
            const auto p = body(r);
            paths.append(p);
            const auto b = p.boundingRect(), local = localBody(r).boundingRect();
            boxes.append(b);
            const auto d = at(dimensions, i).toArray();
            if (std::max(local.width(), local.height()) > 20 + 1e-6 ||
                std::abs(local.width() - at(d, 0).toDouble()) > .02 ||
                std::abs(local.height() - at(d, 1).toDouble()) > .02) {
                losers.insert(i);
                log(name(i) + studio::Localization::text(": нарушены размеры конструкции."));
            }
            const auto anchor = at(anchors, i).toArray();
            const double da = angle(r) - at(anchor, 2).toDouble();
            if (magnitude(pos(r) - point(anchor)) > .05 ||
                std::abs(std::atan2(std::sin(da), std::cos(da))) > .005) {
                moved[i] = true;
                lastMotion[i] = now;
                anchors[i] = pose(r);
            }
            if (now + 1e-9 >= 5 && !moved[i].toBool()) {
                losers.insert(i);
                log(name(i) + studio::Localization::text(": нет движения в течение 5 с после старта."));
            }
            const double lineLeft = i == 0 ? neutralRight : left, lineRight = i == 0 ? right : neutralLeft;
            const bool onLine = b.right() >= lineLeft && b.left() <= lineRight && b.bottom() >= field.top() &&
                                b.top() <= field.bottom();
            if (onLine && !lineInside[i].toBool()) {
                increment("penalties", i);
                log(name(i) + studio::Localization::text(": наезд на чужую ограничительную линию, 1 штрафной мяч."));
            }
            lineInside[i] = onLine;
            const bool foreign = i == 0 ? b.left() > right : b.right() < left;
            if (foreign && b.top() >= field.top() && b.bottom() <= field.bottom()) {
                losers.insert(i);
                log(name(i) + studio::Localization::text(": робот полностью на поле соперника."));
            }
            const double lo = i == 0 ? field.left() : neutralRight, hi = i == 0 ? neutralLeft : field.right();
            const bool outside = b.left() < lo - 1e-6 || b.right() > hi + 1e-6 ||
                                 b.top() < field.top() - 1e-6 || b.bottom() > field.bottom() + 1e-6;
            if (!outside)
                outsideSince[i] = QJsonValue();
            else if (outsideSince[i].isNull())
                outsideSince[i] = now;
            if (outside && now - outsideSince[i].toDouble() > 5 + 1e-9) {
                losers.insert(i);
                log(name(i) + studio::Localization::text(": более 5 с за границей своей игровой зоны."));
            }
        }
        m["anchors"] = anchors;
        m["lastMotion"] = lastMotion;
        m["moved"] = moved;
        m["lineInside"] = lineInside;
        m["outsideSince"] = outsideSince;
        if (!losers.isEmpty()) {
            end(losers.size() == 1 ? "Поражение по нарушению регламента."
                                   : "Обоюдное нарушение — решение судьи.",
                losers.size() == 1 ? "forfeit" : "review",
                losers.size() == 1 ? QJsonValue(1 - *losers.begin()) : QJsonValue());
            return;
        }
        if (now + 1e-9 >= 60) {
            end("Закончилось время сета (60 с).");
            return;
        }
        bool neutral = true, quiet = true;
        for (int i = 0; i < 2; ++i) {
            neutral = neutral && boxes[i].right() >= neutralLeft && boxes[i].left() <= neutralRight;
            quiet = quiet && now - lastMotion[i].toDouble() >= .05;
        }
        bool touching = paths[0].intersects(paths[1]);
        if (!touching) {
            const auto a = vertices(paths[0]), b = vertices(paths[1]);
            for (const auto &p : a)
                for (int i = 0; i < b.size(); ++i)
                    if (segmentDistance(p, b[i], b[(i + 1) % b.size()]) < .12)
                        touching = true;
        }
        const bool contact = neutral && quiet && touching;
        if (!contact)
            m["clinchSince"] = QJsonValue();
        else if (m["clinchSince"].isNull())
            m["clinchSince"] = std::max(lastMotion[0].toDouble(), lastMotion[1].toDouble());
        if (contact && now - m["clinchSince"].toDouble() >= 5 - 1e-9) {
            end("Клинч в нейтральной зоне 5 с. Судья может назначить переигровку.", "review");
            return;
        }
        if (moved[0].toBool() && moved[1].toBool() && now - lastMotion[0].toDouble() > 15 &&
            now - lastMotion[1].toDouble() > 15) {
            end("Оба робота не двигаются более 15 с. Судья может завершить сет.", "review");
            return;
        }
        if (m["scored"].toObject().size() == props.size())
            end("На игровом поле не осталось мячей.");
    }

    QJsonObject snapshot() const {
        const auto t = tally();
        const auto counts = t[0].toArray(), scores = t[2].toArray(), goals = m["goals"].toArray(),
                   penalties = m["penalties"].toArray();
        const auto status = m["status"].toString();
        QJsonArray players, names, inactive;
        for (int i = 0; i < robots.size(); ++i) {
            players.append(QString("robot%1").arg(i + 1));
            names.append(name(i));
        }
        const auto scored = m["scored"].toObject();
        for (auto i = scored.begin(); i != scored.end(); ++i) {
            const int index = i.key().toInt();
            if (index >= 0 && index < props.size())
                inactive.append(props[index].toObject()["id"].toString(QString("prop%1").arg(index + 1)));
        }
        QJsonObject tennis{{"players", players},     {"names", names},          {"fieldBalls", counts},
                           {"neutral", t[1]},        {"goalsConceded", goals},  {"outs", m["outs"]},
                           {"penalties", penalties}, {"scores", scores},        {"winner", m["winner"]},
                           {"result", m["result"]},  {"unknown", m["unknown"]}, {"scored", scored}};
        QJsonObject vars{{"Слева: мячи на поле", at(counts, 0)},
                         {"Справа: мячи на поле", at(counts, 1)},
                         {"Слева: пропущено голов", at(goals, 0)},
                         {"Справа: пропущено голов", at(goals, 1)},
                         {"Слева: штрафы", at(penalties, 0)},
                         {"Справа: штрафы", at(penalties, 1)},
                         {"Нейтральные мячи", t[1]}};
        return {{"kind", "tennis"},
                {"title", s["title"].toString("Теннис")},
                {"status", status},
                {"reason", m["reason"]},
                {"score", at(scores, 0)},
                {"variables", vars},
                {"messages", m["messages"]},
                {"events", QJsonArray{}},
                {"elapsed", now},
                {"time", now},
                {"limit", 60},
                {"finished", status != "running"},
                {"failed", status == "failed"},
                {"automaticSupported", true},
                {"tennis", tennis},
                {"inactiveProps", inactive}};
    }

    const QJsonObject &s, &st;
    QJsonObject &m;
    QJsonArray robots, props;
    QJsonObject cfg;
    QRectF field;
    double now, left, neutralLeft, neutralRight, right;
};
} // namespace

QJsonObject CourseEngine::evaluate(const QJsonObject &scene, const QJsonObject &state, QJsonObject &memory) {
    if (scene["task"].toObject()["kind"].toString() == "tennis")
        return Tennis(scene, state, memory).run();
    return Judge(scene, state, memory).run();
}
} // namespace studio
