#include "TaskEngine.h"
#include "RobotGeometry.h"
#include "../device/SensorGeometry.h"
#include <QJsonArray>
#include <QMap>
#include <QPainterPath>
#include <QSet>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <functional>

namespace studio {
namespace {
QJsonValue at(const QJsonArray &a, int i) {
    return i >= 0 && i < a.size() ? a[i] : QJsonValue();
}

QJsonObject node(const QString &tag, const QJsonObject &attrs = {}, const QJsonArray &children = {}) {
    return {{"tag", tag}, {"attrs", attrs}, {"children", children}};
}

QJsonObject number(double value) {
    return node("double", {{"value", value}});
}

QJsonObject variable(const QString &name) {
    return node("variableValue", {{"name", name}});
}

QJsonObject both(const QJsonArray &c) {
    return node("conditions", {{"glue", "and"}}, c);
}

QJsonObject inverse(const QJsonObject &n) {
    return node("not", {}, QJsonArray{n});
}

QJsonObject inside(const QString &object, const QString &region) {
    return node("inside", {{"objectId", object}, {"regionId", region}});
}

QJsonObject done(const QString &id) {
    return node("equals", {}, QJsonArray{variable("__done_" + id), number(1)});
}

QJsonObject points(double p) {
    return node("setter", {{"name", "total_score"}},
                QJsonArray{node("sum", {}, QJsonArray{variable("total_score"), number(p)})});
}

QString text(const QJsonValue &v) {
    return v.isString() ? v.toString()
           : v.isBool() ? (v.toBool() ? "true" : "false")
                        : QString::number(v.toDouble(), 'g', 12);
}

bool flag(const QJsonObject &a, const QString &key, bool fallback = false) {
    return a.contains(key) ? text(a[key]).toLower() == "true" : fallback;
}

double numeric(const QJsonValue &v, double fallback = 0) {
    if (v.isBool())
        return v.toBool() ? 1 : 0;
    bool ok = false;
    const auto d = v.isDouble() ? v.toDouble() : v.toString().toDouble(&ok);
    return v.isDouble() || ok ? d : fallback;
}

bool truth(const QJsonValue &v) {
    return v.isBool() ? v.toBool() : v.isString() ? !v.toString().isEmpty() : numeric(v) != 0;
}

QJsonObject bind(QJsonObject n, const QString &object) {
    auto a = n["attrs"].toObject();
    if (a["objectId"].toString() == "$object")
        a["objectId"] = object;
    n["attrs"] = a;
    QJsonArray c;
    for (const auto &v : n["children"].toArray())
        c.append(bind(v.toObject(), object));
    n["children"] = c;
    return n;
}

QString objectId(const QJsonObject &r, int i) {
    const auto id = r["sourceId"].toString();
    return id.isEmpty() ? QString("robot%1").arg(i + 1) : id;
}

QJsonObject region(const QJsonObject &s, const QString &id) {
    for (const auto &v : s["items"].toArray()) {
        auto o = v.toObject();
        if (o["type"].toString() == "zone" && o["id"].toString() == id)
            return o;
    }
    for (const auto &v : s["regions"].toArray()) {
        auto o = v.toObject();
        if (o["id"].toString() == id) {
            auto a = o["rect"].toArray();
            if (a.size() == 4) {
                o["x"] = a[0];
                o["y"] = a[1];
                o["width"] = a[2];
                o["height"] = a[3];
            }
            return o;
        }
    }
    return {};
}

QStringList propIds(const QJsonObject &s, const QJsonObject &step) {
    QStringList out;
    if (step["group"].toString().isEmpty()) {
        for (const auto &v : step["objects"].toArray())
            out.append(v.toString());
        return out;
    }
    int i = 0;
    for (const auto &v : s["items"].toArray()) {
        const auto o = v.toObject();
        if (o["type"].toString() == "can" || o["type"].toString() == "ball") {
            ++i;
            if (o["type"].toString() == step["group"].toString())
                out.append(o["id"].toString(QString("prop%1").arg(i)));
        }
    }
    return out;
}

double area(const QPainterPath &p) {
    double total = 0;
    for (const auto &poly : p.toFillPolygons()) {
        double a = 0;
        for (int i = 0; i < poly.size(); ++i) {
            const auto &v = poly[i], &w = poly[(i + 1) % poly.size()];
            a += v.x() * w.y() - w.x() * v.y();
        }
        total += std::abs(a) / 2;
    }
    return total;
}

QPainterPath footprint(const QJsonObject &o, const QString &kind) {
    QPainterPath p;
    if (kind != "robot") {
        const double r = o["radius"].toDouble(kind == "can" ? 33 : 25);
        p.addEllipse(QPointF(o["x"].toDouble(), o["y"].toDouble()), r, r);
        return p;
    }
    const auto mechanism = o["mechanism"].toObject();
    const double steering = o["car"].toObject()["steering"].toDouble(
                     RobotGeometry::drive(o)["initialSteeringAngle"].toDouble()),
                 joint = o["mechanismAngle"].toDouble(o["mechanismState"].toObject()["angle"].toDouble(
                     mechanism["initialAngle"].toDouble()));
    p = RobotGeometry::path(RobotGeometry::bodyParts(o, steering, joint));
    for (const auto &v : o["sensors"].toArray()) {
        const auto s = v.toObject();
        p = p.united(SensorGeometry::mountedBody(s));
    }
    // Overlapping chassis, motor and linkage parts count as one footprint
    // when a task compares the fraction inside a region.
    p = p.simplified();
    QTransform t;
    t.translate(o["x"].toDouble(), o["y"].toDouble());
    t.rotate(o["angle"].toDouble());
    return t.map(p);
}

class Evaluator {
  public:
    Evaluator(const QJsonObject &scene, const QJsonObject &state, QJsonObject &memory)
        : s(scene), st(state), m(memory), task(scene["task"].toObject()),
          time(state["time"].toDouble() / 1000) {
        const auto bots = state["robots"].toArray();
        for (int i = 0; i < bots.size(); ++i) {
            auto r = bots[i].toObject();
            objects[objectId(r, i)] = r;
            kinds[objectId(r, i)] = "robot";
            objects[QString("robot%1").arg(i + 1)] = r;
            kinds[QString("robot%1").arg(i + 1)] = "robot";
            objects[QString::number(r["id"].toInt())] = r;
            kinds[QString::number(r["id"].toInt())] = "robot";
        }
        int i = 0;
        for (const auto &v : state["items"].toArray()) {
            auto o = v.toObject();
            const auto k = o["type"].toString();
            if (k != "can" && k != "ball")
                continue;
            ++i;
            const auto id = o["id"].toString(QString("prop%1").arg(i));
            objects[id] = o;
            kinds[id] = k;
            canonicalProps.append(id);
        }
        auto aliases = task["aliases"].toObject();
        for (auto it = aliases.begin(); it != aliases.end(); ++it) {
            QString k = it.value().toString();
            if (objects.contains(k)) {
                objects[it.key()] = objects[k];
                kinds[it.key()] = kinds[k];
            }
        }
    }

    QJsonObject evaluate() {
        if (!task["nodes"].isArray() || task["nodes"].toArray().isEmpty())
            return {};
        if (!m["initialized"].toBool())
            init();
        if (time < m["time"].toDouble()) {
            m = {};
            init();
        }
        if (m["status"].toString() == "running") {
            const double limit = m["limit"].toDouble();
            if (limit > 0 && time + 1e-9 >= limit)
                fail("Истекло время задания");
            if (m["status"].toString() == "running")
                for (const auto &v : task["nodes"].toArray()) {
                    const auto n = v.toObject(), a = n["attrs"].toObject();
                    if (n["tag"].toString() != "constraint" ||
                        (flag(a, "checkOnce") && m["constraintChecked"].toBool()))
                        continue;
                    for (const auto &c : n["children"].toArray())
                        if (!truth(value(c.toObject()))) {
                            fail(a["failMessage"].toString("Нарушено условие задания"));
                            break;
                        }
                }
            m["constraintChecked"] = true;
            auto events = m["events"].toArray();
            for (int i = 0; i < events.size() && m["status"].toString() == "running"; ++i) {
                current = i;
                auto e = events[i].toObject();
                if (!e["enabled"].toBool())
                    continue;
                currentEvent = e;
                const auto n = e["node"].toObject(), a = n["attrs"].toObject();
                QJsonObject condition;
                for (const auto &v : n["children"].toArray())
                    if (QStringList{"condition", "conditions", "inside"}.contains(
                            v.toObject()["tag"].toString())) {
                        condition = v.toObject();
                        break;
                    }
                const bool yes = !condition.isEmpty() && truth(value(condition));
                if (yes && (!flag(a, "edge") || !e["last"].toBool())) {
                    if (flag(a, "dropsOnFire", true))
                        e["enabled"] = false;
                    auto fired = m["fired"].toArray();
                    fired.append(QJsonObject{{"id", e["id"]}, {"object", e["target"]}, {"time", time}});
                    while (fired.size() > 500)
                        fired.removeFirst();
                    m["fired"] = fired;
                    events[i] = e;
                    m["events"] = events;
                    for (const auto &v : n["children"].toArray())
                        if (QStringList{"trigger", "triggers"}.contains(v.toObject()["tag"].toString()))
                            actions(v.toObject()["children"].toArray());
                    events = m["events"].toArray();
                    e = events[i].toObject();
                }
                e["last"] = yes;
                events[i] = e;
                m["events"] = events;
            }
        }
        current = -1;
        m["time"] = time;
        const auto vars = m["variables"].toObject();
        const auto status = m["status"].toString();
        return {{"kind", "custom"},
                {"title", task["builder"].toObject()["title"].toString(task["title"].toString("Задание"))},
                {"status", status},
                {"reason", m["reason"]},
                {"score", vars.value("total_score").toDouble(vars["score"].toDouble())},
                {"variables", vars},
                {"messages", m["messages"]},
                {"events", m["fired"]},
                {"elapsed", time},
                {"time", time},
                {"limit", m["limit"]},
                {"finished", status == "success" || status == "failed"},
                {"failed", status == "failed"},
                {"timedOut", status == "failed" && m["reason"].toString() == "Истекло время задания"},
                {"automaticSupported", true}};
    }

  private:
    void fail(const QString &reason) {
        m["status"] = "failed";
        m["reason"] = reason;
    }

    void init() {
        m = {{"initialized", true},
             {"status", "running"},
             {"reason", ""},
             {"time", 0},
             {"variables", QJsonObject{}},
             {"messages", QJsonArray{}},
             {"fired", QJsonArray{}},
             {"stationary", QJsonObject{}}};
        const auto errors = TaskEngine::validate(task, s);
        if (!errors.isEmpty()) {
            fail(errors.join('\n'));
            return;
        }
        QList<QJsonObject> es;
        double limit = 0;
        for (const auto &v : task["nodes"].toArray()) {
            const auto n = v.toObject(), a = n["attrs"].toObject();
            const auto t = n["tag"].toString();
            if (t == "timelimit")
                limit = numeric(a["value"]) / 1000;
            if (t == "event") {
                QStringList targets;
                if (a["foreach"].toString().isEmpty())
                    targets.append(QString());
                else if (a["foreach"].toString() == "robot") {
                    int i = 0;
                    for (const auto &r : st["robots"].toArray())
                        targets.append(objectId(r.toObject(), i++));
                } else
                    for (const auto &k : canonicalProps)
                        if (kinds[k] == a["foreach"].toString())
                            targets.append(k);
                for (const auto &target : targets)
                    es.append({{"node", target.isEmpty() ? n : bind(n, target)},
                               {"id", a["id"]},
                               {"target", target},
                               {"enabled", flag(a, "settedUpInitially", true)},
                               {"since", 0},
                               {"last", false}});
            }
        }
        std::stable_sort(es.begin(), es.end(), [](const QJsonObject &a, const QJsonObject &b) {
            return numeric(a["node"].toObject()["attrs"].toObject()["priority"]) >
                   numeric(b["node"].toObject()["attrs"].toObject()["priority"]);
        });
        QJsonArray events;
        for (const auto &e : es)
            events.append(e);
        m["events"] = events;
        m["limit"] = limit;
        for (const auto &v : task["nodes"].toArray())
            if (v.toObject()["tag"].toString() == "init")
                actions(v.toObject()["children"].toArray());
    }

    bool inRegion(const QString &key, const QString &rid) {
        if (!objects.contains(key)) {
            fail("Не найден объект задания: " + key);
            return false;
        }
        const auto z = region(s, rid);
        if (z.isEmpty()) {
            fail("Не найдена зона: " + rid);
            return false;
        }
        const QRectF rect(z["x"].toDouble(), z["y"].toDouble(), z["width"].toDouble(),
                          z["height"].toDouble());
        QPainterPath zone;
        if (z["kind"].toString() == "ellipse")
            zone.addEllipse(rect);
        else
            zone.addRect(rect);
        const auto p = footprint(objects[key], kinds[key]);
        if (!zone.boundingRect().intersects(p.boundingRect()))
            return false;
        if (zone.contains(p.boundingRect()))
            return true;
        return area(p.intersected(zone)) + 1e-5 >= area(p) * .5;
    }

    QJsonValue value(const QJsonObject &n) {
        const auto t = n["tag"].toString();
        const auto a = n["attrs"].toObject();
        const auto c = n["children"].toArray();
        if (t == "condition" || t == "trigger")
            return c.isEmpty() ? QJsonValue(false) : value(c[0].toObject());
        if (t == "conditions") {
            bool result = a["glue"].toString("and") == "and";
            for (const auto &v : c) {
                const bool b = truth(value(v.toObject()));
                if (result && a["glue"].toString("and") == "and" && !b)
                    return false;
                if (a["glue"].toString() == "or" && b)
                    return true;
            }
            return result;
        }
        if (t == "not")
            return !truth(value(at(c, 0).toObject()));
        if (t == "inside")
            return inRegion(a["objectId"].toString(), a["regionId"].toString());
        if (t == "stationary") {
            const auto k = a["objectId"].toString(), r = a["regionId"].toString(),
                       token = currentEvent["id"].toString() + "|" + k + "|" + r;
            const auto o = objects.value(k);
            auto records = m["stationary"].toObject();
            auto record = records[token].toObject();
            bool moving = false;
            for (const auto &v : o["motors"].toArray())
                if (std::abs(v.toDouble()) > .01)
                    moving = true;
            if (!inRegion(k, r) || moving) {
                records.remove(token);
                m["stationary"] = records;
                return false;
            }
            if (record.isEmpty() ||
                std::hypot(o["x"].toDouble() - record["x"].toDouble(),
                           o["y"].toDouble() - record["y"].toDouble()) > .5 ||
                std::abs(o["angle"].toDouble() - record["angle"].toDouble()) > .3)
                record = {{"since", time}, {"x", o["x"]}, {"y", o["y"]}, {"angle", o["angle"]}};
            records[token] = record;
            m["stationary"] = records;
            return time - record["since"].toDouble() + 1e-9 >= numeric(a["seconds"], 1);
        }
        if (t == "count") {
            int count = 0;
            for (const auto &k : canonicalProps)
                if ((a["type"].toString("all") == "all" || kinds[k] == a["type"].toString()) &&
                    (a["regionId"].toString().isEmpty() ||
                     (inRegion(k, a["regionId"].toString()) != flag(a, "outside"))))
                    ++count;
            return count;
        }
        if (t == "int")
            return int(numeric(a["value"]));
        if (t == "double")
            return numeric(a["value"]);
        if (t == "bool")
            return flag(a, "value");
        if (t == "string")
            return text(a["value"]);
        if (t == "variableValue")
            return m["variables"].toObject().value(a["name"].toString()).toVariant().isValid()
                       ? m["variables"].toObject()[a["name"].toString()]
                       : QJsonValue(0);
        if (t == "settedUp" || t == "dropped") {
            bool enabled = false;
            for (const auto &v : m["events"].toArray())
                if (v.toObject()["id"].toString() == a["id"].toString() && v.toObject()["enabled"].toBool())
                    enabled = true;
            return t == "settedUp" ? enabled : !enabled;
        }
        if (t == "timer")
            return (time - (current < 0 ? 0 : currentEvent["since"].toDouble())) * 1000 + 1e-6 >=
                   numeric(a["timeout"]);
        if (t == "typeOf")
            return kinds.value(a["objectId"].toString());
        if (t == "objectState") {
            auto path = a["object"].toString().split('.');
            const auto key = path.takeFirst();
            if (!objects.contains(key)) {
                fail("Не найден объект: " + key);
                return 0;
            }
            auto o = objects[key];
            if (task["coordinateUnit"].toString() == "cm") {
                o["x"] = o["x"].toDouble() / 10;
                o["y"] = o["y"].toDouble() / 10;
            }
            o["rotation"] = o["angle"];
            o["time"] = time;
            QJsonValue v = o;
            for (const auto &part : path) {
                if (v.isArray())
                    v = at(v.toArray(), part.toInt());
                else
                    v = v.toObject()[part];
            }
            return v;
        }
        QList<QJsonValue> values;
        for (const auto &v : c)
            values.append(value(v.toObject()));
        const double x = numeric(values.value(0)), y = numeric(values.value(1));
        if (t == "equals" || t == "notEqual") {
            bool same = values.value(0) == values.value(1);
            if ((values.value(0).isDouble() || values.value(0).isBool()) &&
                (values.value(1).isDouble() || values.value(1).isBool()))
                same = x == y;
            return t == "equals" ? same : !same;
        }
        if (t == "greater")
            return values.value(0).isString() && values.value(1).isString()
                       ? values.value(0).toString() > values.value(1).toString()
                       : x > y;
        if (t == "less")
            return values.value(0).isString() && values.value(1).isString()
                       ? values.value(0).toString() < values.value(1).toString()
                       : x < y;
        if (t == "abs")
            return std::abs(x);
        if (t == "minus")
            return -x;
        double result = t == "difference" ? x : 0;
        if (t == "min" || t == "max")
            result = x;
        for (int i = 0; i < values.size(); ++i) {
            const double d = numeric(values[i]);
            if (t == "sum")
                result += d;
            else if (t == "difference" && i)
                result -= d;
            else if (t == "min")
                result = std::min(result, d);
            else if (t == "max")
                result = std::max(result, d);
        }
        return result;
    }

    void actions(const QJsonArray &nodes) {
        for (const auto &v : nodes) {
            if (m["status"].toString() != "running")
                break;
            const auto n = v.toObject(), a = n["attrs"].toObject();
            const auto t = n["tag"].toString();
            const auto c = n["children"].toArray();
            if (t == "triggers" || t == "trigger" || t == "init")
                actions(c);
            else if (t == "setter") {
                const auto val = value(at(c, 0).toObject());
                auto vars = m["variables"].toObject();
                vars[a["name"].toString()] = val;
                m["variables"] = vars;
            } else if (t == "message") {
                QString message = a["text"].toString();
                auto replacements = m["variables"].toObject();
                for (const auto &r : c) {
                    const auto o = r.toObject();
                    if (o["tag"].toString() == "replace")
                        replacements[o["attrs"].toObject()["var"].toString()] =
                            value(at(o["children"].toArray(), 0).toObject());
                }
                for (auto i = replacements.begin(); i != replacements.end(); ++i)
                    message.replace("%" + i.key() + "%", text(i.value()));
                auto messages = m["messages"].toArray();
                messages.append(QJsonObject{{"time", time}, {"text", message.left(1000)}});
                while (messages.size() > 200)
                    messages.removeFirst();
                m["messages"] = messages;
            } else if (t == "setUp" || t == "drop") {
                auto events = m["events"].toArray();
                for (int i = 0; i < events.size(); ++i) {
                    auto e = events[i].toObject();
                    if (e["id"].toString() == a["id"].toString()) {
                        e["enabled"] = t == "setUp";
                        e["since"] = time;
                        e["last"] = false;
                        events[i] = e;
                    }
                }
                m["events"] = events;
            } else if (t == "success" || t == "fail") {
                m["status"] = t == "success" ? "success" : "failed";
                m["reason"] =
                    a["message"].toString(t == "success" ? "Задание выполнено" : "Задание не выполнено");
            }
        }
    }

    const QJsonObject &s, &st;
    QJsonObject &m;
    QJsonObject task, currentEvent;
    double time;
    int current = -1;
    QMap<QString, QJsonObject> objects;
    QMap<QString, QString> kinds;
    QStringList canonicalProps;
};
} // namespace

QJsonObject TaskEngine::emptyBuilder() {
    return {{"version", 1},
            {"title", "Новое задание"},
            {"description", ""},
            {"order", "sequence"},
            {"limit", 0},
            {"timeout", "fail"},
            {"steps", QJsonArray{}},
            {"violations", QJsonArray{}},
            {"finish", QJsonObject{{"mode", "all"}, {"robot", "robot1"}, {"region", ""}}}};
}

QJsonObject TaskEngine::compileBuilder(const QJsonObject &b, const QJsonObject &s, QStringList *errors) {
    QStringList err;
    const auto steps = b["steps"].toArray();
    if (b["title"].toString().trimmed().isEmpty())
        err.append("Введите название задания.");
    if (steps.isEmpty())
        err.append("Добавьте хотя бы один этап.");
    if (steps.size() > 60)
        err.append("Допускается до 60 этапов.");
    const auto checkRegion = [&](const QString &id, const QString &label) {
        if (region(s, id).isEmpty())
            err.append(label + ": выберите существующую зону.");
    };
    const auto checkRobot = [&](const QString &id, const QString &label) {
        bool found = false;
        const auto bots = s["robots"].toArray();
        for (int i = 0; i < bots.size(); ++i)
            if (id == objectId(bots[i].toObject(), i) || id == QString("robot%1").arg(i + 1) ||
                id == QString::number(bots[i].toObject()["id"].toInt()))
                found = true;
        if (!found)
            err.append(label + ": выберите существующего робота.");
    };
    QJsonArray nodes{
        node("init", {}, QJsonArray{node("setter", {{"name", "total_score"}}, QJsonArray{number(0)})})},
        completion, liveFinal;
    auto event = [&](const QString &id, const QJsonObject &condition, QJsonArray actions,
                     QJsonObject extra = QJsonObject{}) {
        QJsonObject a{{"id", id}, {"settedUpInitially", true}, {"dropsOnFire", true}};
        for (auto it = extra.begin(); it != extra.end(); ++it)
            a[it.key()] = it.value();
        actions.prepend(node("setter", {{"name", "__done_" + id}}, QJsonArray{number(1)}));
        nodes.append(node("event", a,
                          QJsonArray{condition["tag"].toString() == "conditions"
                                         ? condition
                                         : node("condition", {}, QJsonArray{condition}),
                                     node("triggers", {}, actions)}));
    };
    const auto finish = b["finish"].toObject();
    const double limit = numeric(b["limit"]);
    if (limit < 0)
        err.append("Лимит времени не может быть отрицательным.");
    if (limit > 0 && finish["mode"].toString() != "time" && b["timeout"].toString() != "finish")
        nodes.append(node("timelimit", {{"value", limit * 1000}}));
    auto start = b["start"].toObject();
    if (!start.isEmpty()) {
        checkRobot(start["robot"].toString(), "Старт");
        checkRegion(start["region"].toString(), "Старт");
        nodes.append(node("constraint",
                          {{"checkOnce", true}, {"failMessage", "Робот должен находиться в стартовой зоне."}},
                          QJsonArray{inside(start["robot"].toString(), start["region"].toString())}));
    }
    int vi = 0;
    for (const auto &v : b["violations"].toArray()) {
        const auto a = v.toObject();
        const QString id = QString("Нарушение %1").arg(++vi);
        checkRobot(a["robot"].toString(), id);
        checkRegion(a["region"].toString(), id);
        QJsonArray actions;
        if (numeric(a["penalty"]) > 0)
            actions.append(points(-numeric(a["penalty"])));
        const auto message = a["message"].toString("Заезд в запрещённую зону");
        actions.append(node("message", {{"text", message}}));
        if (a["action"].toString() == "fail")
            actions.append(node("fail", {{"message", message}}));
        event(id, inside(a["robot"].toString(), a["region"].toString()), actions,
              {{"priority", 10},
               {"dropsOnFire", a["repeat"].toString() != "entry"},
               {"edge", a["repeat"].toString() == "entry"}});
    }
    for (int i = 0; i < steps.size(); ++i) {
        const auto a = steps[i].toObject();
        const QString id = QString("Этап %1").arg(i + 1), type = a["type"].toString(),
                      rid = a["region"].toString(), bot = a["robot"].toString("robot1");
        const double award = numeric(a["points"]);
        if (award < 0)
            err.append(id + ": баллы должны быть неотрицательными.");
        QJsonArray previous;
        if (b["order"].toString() == "sequence")
            for (int j = 0; j < i; ++j)
                if (!steps[j].toObject()["optional"].toBool())
                    previous.append(done(QString("Этап %1").arg(j + 1)));
        const auto gate = both(previous);
        QJsonObject condition;
        QJsonArray actions{node(
            "message", {{"text", a["message"].toString().isEmpty() ? a["name"].toString(id) + ": выполнено"
                                                                   : a["message"].toString()}})};
        if (type == "deliver" || type == "eject") {
            checkRegion(rid, id);
            const auto ids = propIds(s, a);
            if (ids.isEmpty())
                err.append(id + ": на поле нет выбранных предметов.");
            const int required = a["count"].toInt() == 0 ? ids.size() : a["count"].toInt();
            if (required < 1 || required > ids.size())
                err.append(id + ": некорректное число предметов.");
            QJsonArray awards, hits;
            for (int j = 0; j < ids.size(); ++j) {
                const QString aid = id + QString(" · предмет %1").arg(j + 1);
                const auto hit = type == "eject" ? inverse(inside(ids[j], rid)) : inside(ids[j], rid);
                awards.append(done(aid));
                hits.append(hit);
                QJsonArray pa;
                if (award)
                    pa.append(points(award));
                pa.append(node("message",
                               {{"text", a["name"].toString(id) +
                                             QString(": предмет %1 · +%2 баллов").arg(j + 1).arg(award)}}));
                event(aid, both(QJsonArray{gate, hit}), pa);
            }
            const auto enough = [&](const QJsonArray &cs) {
                return node("greater", {}, QJsonArray{node("sum", {}, cs), number(required - 1)});
            };
            QJsonArray cs{enough(awards)};
            if (a["simultaneous"].toBool(true)) {
                cs.append(enough(hits));
                if (!a["optional"].toBool())
                    liveFinal.append(enough(hits));
            }
            condition = both(cs);
        } else if (type == "visit") {
            checkRobot(bot, id);
            const auto zones = a["regions"].toArray();
            if (zones.isEmpty())
                err.append(id + ": добавьте зоны маршрута.");
            QJsonArray visits;
            QString prior;
            for (int j = 0; j < zones.size(); ++j) {
                const auto rid2 = zones[j].toString();
                checkRegion(rid2, id);
                const auto vid = id + QString(" · точка %1").arg(j + 1);
                event(vid,
                      both(QJsonArray{a["routeOrder"].toString() != "any" && j > 0 ? done(prior) : gate,
                                      inside(bot, rid2)}),
                      {});
                visits.append(done(vid));
                prior = vid;
            }
            condition = both(visits);
            if (award)
                actions.prepend(points(award));
        } else if (type == "reach" || type == "stop") {
            checkRobot(bot, id);
            checkRegion(rid, id);
            condition = inside(bot, rid);
            if (type == "stop") {
                if (numeric(a["seconds"], 1) < .1)
                    err.append(id + ": остановка должна быть не менее 0,1 с.");
                condition =
                    node("stationary",
                         {{"objectId", bot}, {"regionId", rid}, {"seconds", numeric(a["seconds"], 1)}});
            }
            if (award)
                actions.prepend(points(award));
        } else
            err.append(id + ": неизвестный тип этапа.");
        event(id, both(QJsonArray{gate, condition}), actions);
        if (!a["optional"].toBool())
            completion.append(done(id));
        if (a["repeat"].toString() == "entry" && (type == "reach" || type == "stop")) {
            const QString armed = id + " · ожидание выхода";
            event(armed, both(QJsonArray{done(id), inverse(inside(bot, rid))}), {});
            event(id + " · повтор", both(QJsonArray{done(armed), condition}), QJsonArray{points(award)},
                  {{"edge", true}, {"dropsOnFire", false}});
        }
    }
    if (finish["mode"].toString() == "time" && limit <= 0)
        err.append("Для завершения по времени задайте лимит.");
    if (finish["mode"].toString() == "time" || (limit > 0 && b["timeout"].toString() == "finish"))
        event("Время истекло", node("timer", {{"timeout", limit * 1000}}),
              QJsonArray{node("success", {{"message", "Время вышло. Попытка завершена."}})});
    if (finish["mode"].toString() != "time") {
        QJsonArray cs = completion;
        for (const auto &v : liveFinal)
            cs.append(v);
        if (finish["mode"].toString() == "zone") {
            checkRobot(finish["robot"].toString(), "Финиш");
            checkRegion(finish["region"].toString(), "Финиш");
            cs.append(inside(finish["robot"].toString(), finish["region"].toString()));
        }
        if (completion.isEmpty())
            err.append("Для завершения нужен обязательный этап.");
        event("Завершение задания", both(cs),
              QJsonArray{node("message", {{"text", "Задание полностью выполнено!"}}), node("success")});
    }
    if (errors)
        *errors = err;
    if (!err.isEmpty())
        return {};
    return {{"kind", "custom"},
            {"nodes", nodes},
            {"aliases", QJsonObject{}},
            {"builder", b},
            {"title", b["title"]}};
}

QStringList TaskEngine::validate(const QJsonObject &task, const QJsonObject &scene) {
    QStringList errors;
    QSet<QString> ids, refs;
    int total = 0;
    const QStringList tags =
        QString("init timelimit constraint event condition conditions not inside stationary count equals "
                "notEqual greater less settedUp dropped timer int double bool string variableValue "
                "objectState typeOf sum difference min max abs minus triggers trigger setter message replace "
                "setUp drop success fail")
            .split(' ');
    const QSet<QString> allowed(tags.begin(), tags.end());
    QSet<QString> objects;
    const auto robots = scene["robots"].toArray();
    for (int i = 0; i < robots.size(); ++i) {
        const auto r = robots[i].toObject();
        objects.insert(objectId(r, i));
        objects.insert(QString("robot%1").arg(i + 1));
        objects.insert(QString::number(r["id"].toInt()));
    }
    int prop = 0;
    for (const auto &v : scene["items"].toArray()) {
        const auto o = v.toObject();
        if (QStringList{"can", "ball"}.contains(o["type"].toString()))
            objects.insert(o["id"].toString(QString("prop%1").arg(++prop)));
    }
    const auto aliases = task["aliases"].toObject();
    for (auto it = aliases.begin(); it != aliases.end(); ++it) {
        if (!it.value().isString() || !objects.contains(it.value().toString()))
            errors.append("Не найден объект псевдонима: " + it.key());
        objects.insert(it.key());
    }
    std::function<void(QJsonObject, int)> visit = [&](QJsonObject n, int depth) {
        if (++total > 6000 || depth > 30) {
            if (!errors.contains("Правила задания слишком сложные."))
                errors.append("Правила задания слишком сложные.");
            return;
        }
        const auto t = n["tag"].toString();
        const auto a = n["attrs"].toObject();
        const auto c = n["children"].toArray();
        if ((n.contains("attrs") && !n["attrs"].isObject()) ||
            (n.contains("children") && !n["children"].isArray()))
            errors.append("Некорректные параметры правила: " + t);
        for (auto it = a.begin(); it != a.end(); ++it)
            if (!(it.value().isString() || it.value().isDouble() || it.value().isBool()))
                errors.append("Параметры правила должны быть строками, числами или bool.");
        if (!allowed.contains(t))
            errors.append("Неизвестное правило: " + t);
        const QMap<QString, int> arity{{"not", 1},     {"condition", 1}, {"setter", 1}, {"replace", 1},
                                       {"abs", 1},     {"minus", 1},     {"equals", 2}, {"notEqual", 2},
                                       {"greater", 2}, {"less", 2}};
        if (arity.contains(t) && c.size() != arity[t])
            errors.append("Некорректное число аргументов: " + t);
        if (t == "conditions" && !QStringList{"and", "or"}.contains(a["glue"].toString("and")))
            errors.append("Условия соединяются через and или or.");
        if (QStringList{"int", "double", "timelimit", "stationary", "timer"}.contains(t)) {
            const auto key = t == "stationary" ? QString("seconds")
                             : t == "timer"    ? QString("timeout")
                                               : QString("value");
            const auto raw = a.contains(key) ? a[key] : t == "stationary" ? QJsonValue(1) : QJsonValue(0);
            bool ok = raw.isDouble();
            const double value = raw.isDouble() ? raw.toDouble() : raw.toString().toDouble(&ok);
            if (!ok || !std::isfinite(value) || ((t == "timelimit" || t == "timer") && value < 0) ||
                (t == "stationary" && value < .1))
                errors.append("Некорректное число в правиле: " + t);
        }
        const auto object =
            t == "objectState" ? a["object"].toString().section('.', 0, 0) : a["objectId"].toString();
        if (!object.isEmpty() && object != "$object" && !objects.contains(object))
            errors.append("Не найден объект задания: " + object);
        if (t == "event") {
            const auto id = a["id"].toString();
            if (id.isEmpty() || ids.contains(id))
                errors.append("У событий должны быть уникальные ID.");
            ids.insert(id);
        }
        if (QStringList{"setUp", "drop", "settedUp", "dropped"}.contains(t))
            refs.insert(a["id"].toString());
        if (QStringList{"inside", "stationary", "count"}.contains(t) && !a["regionId"].toString().isEmpty() &&
            region(scene, a["regionId"].toString()).isEmpty())
            errors.append("Не найдена зона: " + a["regionId"].toString());
        for (const auto &v : c)
            visit(v.toObject(), depth + 1);
    };
    if (!task["nodes"].isArray())
        errors.append("У задания должен быть список nodes.");
    else
        for (const auto &v : task["nodes"].toArray()) {
            const auto n = v.toObject();
            if (!QStringList{"init", "event", "constraint", "timelimit"}.contains(n["tag"].toString()))
                errors.append("Недопустимое правило верхнего уровня.");
            visit(n, 0);
        }
    for (const auto &id : refs)
        if (!ids.contains(id))
            errors.append("Не найдено событие: " + id);
    errors.removeDuplicates();
    return errors;
}

QJsonObject TaskEngine::evaluateCustom(const QJsonObject &scene, const QJsonObject &state,
                                       QJsonObject &memory) {
    return Evaluator(scene, state, memory).evaluate();
}
} // namespace studio
