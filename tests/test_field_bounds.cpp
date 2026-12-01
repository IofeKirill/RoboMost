#include "sim/FieldLibrary.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointF>
#include <QRectF>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

using namespace studio;

namespace {
int checks = 0, failures = 0;
void check(bool ok, const char *message) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}
bool near(double a, double b) { return std::abs(a - b) < 1e-6; }
QRectF arena(const QJsonObject &s) {
    return {s["fieldOriginX"].toDouble(), s["fieldOriginY"].toDouble(),
            s["width"].toDouble(), s["height"].toDouble()};
}
QJsonObject unchangedGeometry(QJsonObject s) {
    for (const auto &key : {"width", "height", "fieldOriginX", "fieldOriginY"})
        s.remove(key);
    return s;
}
QJsonObject scene(QJsonArray items, QJsonArray robots = {}) {
    return {{"format", "ev3-studio-field"}, {"version", 1}, {"width", 8000}, {"height", 5000},
            {"items", items}, {"robots", robots}};
}
QJsonObject rectangle(double x, double y, double w, double h) {
    return {{"type", "rect"}, {"x", x}, {"y", y}, {"width", w}, {"height", h},
            {"strokeWidth", 0}};
}
QPointF point(const QJsonValue &value) {
    const auto a = value.toArray();
    return {a[0].toDouble(), a[1].toDouble()};
}
void expectBounds(const QJsonObject &s, const QRectF &r, const char *message) {
    const auto a = arena(s);
    check(near(a.left(), r.left()) && near(a.top(), r.top()) && near(a.width(), r.width()) &&
              near(a.height(), r.height()), message);
}
void containsPoint(QRectF a, QPointF p, const char *message) {
    check(a.adjusted(-1e-5, -1e-5, 1e-5, 1e-5).contains(p), message);
}

// An independent coverage check: sample each actual Bezier instead of using
// QPainterPath::boundingRect(), which is used by the production implementation.
void checkCoverage(const QJsonObject &s) {
    const auto bounds = arena(s);
    for (const auto &v : s["items"].toArray()) {
        const auto o = v.toObject();
        const auto type = o["type"].toString();
        auto samples = o["points"].toArray();
        const double x = o["x"].toDouble(), y = o["y"].toDouble();
        const auto clip = o["clip"].toArray();
        auto sample = [&](QPointF p) {
            if (clip.size() == 4 &&
                !QRectF(clip[0].toDouble(), clip[1].toDouble(), clip[2].toDouble(), clip[3].toDouble())
                     .normalized().contains(p))
                return;
            containsPoint(bounds, p, "Every visible course sample remains inside the real field");
        };
        if (type == "curve") {
            QPointF p0, p1, p2, p3;
            if (samples.size() >= 4) {
                p0 = point(samples[0]); p1 = point(samples[1]);
                p2 = point(samples[2]); p3 = point(samples[3]);
            } else {
                p0 = {x, y}; p3 = {o["x2"].toDouble(), o["y2"].toDouble()};
                p1 = {o["cx1"].toDouble(x + 100), o["cy1"].toDouble(y - 100)};
                p2 = {o["cx2"].toDouble(p3.x() - 100), o["cy2"].toDouble(p3.y() + 100)};
            }
            for (int i = 0; i <= 40; ++i) {
                const double t = i / 40., u = 1 - t;
                sample(p0 * (u*u*u) + p1 * (3*u*u*t) + p2 * (3*u*t*t) + p3 * (t*t*t));
            }
        } else if (!samples.isEmpty()) {
            for (const auto &p : samples)
                sample(point(p));
        } else if (type == "line" || (type == "wall" && o.contains("x2"))) {
            sample({x, y});
            sample({o["x2"].toDouble(), o["y2"].toDouble()});
        } else if (type == "ball" || type == "can") {
            const double radius = o["radius"].toDouble(type == "can" ? 33 : 34);
            for (const auto &p : {QPointF(x-radius, y), QPointF(x+radius, y),
                                  QPointF(x, y-radius), QPointF(x, y+radius)})
                sample(p);
        } else {
            const double width = o["width"].toDouble(100), height = o["height"].toDouble(100);
            if (type == "circle" || type == "ellipse" ||
                (type == "zone" && o["kind"].toString() == "ellipse")) {
                sample({x, y+height/2}); sample({x+width, y+height/2});
                sample({x+width/2, y}); sample({x+width/2, y+height});
            } else {
                sample({x, y}); sample({x+width, y});
                sample({x, y+height}); sample({x+width, y+height});
            }
        }
    }
    for (const auto &v : s["robots"].toArray()) {
        const auto r = v.toObject();
        containsPoint(bounds, {r["x"].toDouble(), r["y"].toDouble()},
                      "Every robot start remains inside the real field");
    }
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto original = scene({rectangle(1000, 2000, 1000, 500)});
    const auto compact = FieldLibrary::compactBounds(original);
    expectBounds(compact, {850, 1925, 1300, 650}, "15 percent is added independently on all four sides");
    check(unchangedGeometry(compact) == unchangedGeometry(original),
          "Compaction never changes course coordinates or other data");
    check(FieldLibrary::compactBounds(compact) == compact, "Repeated compaction is idempotent");
    expectBounds(FieldLibrary::compactBounds(original, .25), {750, 1875, 1500, 750},
                 "An explicit alternative margin is respected");
    expectBounds(FieldLibrary::compactBounds(original, 0), {1000, 2000, 1000, 500},
                 "Zero margin preserves physical dimensions exactly");
    check(FieldLibrary::compactBounds(original, -1) == compact &&
              FieldLibrary::compactBounds(original, std::numeric_limits<double>::quiet_NaN()) == compact,
          "Invalid margins fall back to the normal 15 percent");

    const auto negative = scene({rectangle(-2000, -1000, 400, 200)});
    expectBounds(FieldLibrary::compactBounds(negative), {-2060, -1030, 520, 260},
                 "Negative world coordinates are retained rather than translated");
    auto thick = scene({QJsonObject{{"type", "line"}, {"x", 1000}, {"y", 1000},
                                    {"x2", 2000}, {"y2", 1000}, {"strokeWidth", 100}}});
    expectBounds(FieldLibrary::compactBounds(thick), {785, 935, 1430, 130},
                 "Thick line round caps and stroke participate in field limits");

    auto curve = scene({QJsonObject{{"type", "curve"}, {"strokeWidth", 0},
                                    {"points", QJsonArray{QJsonArray{1000, 1000}, QJsonArray{1000, 2000},
                                                         QJsonArray{2000, 2000}, QJsonArray{2000, 1000}}}}});
    expectBounds(FieldLibrary::compactBounds(curve), {850, 887.5, 1300, 975},
                 "Actual Bezier extrema are used instead of its larger control-point box");
    checkCoverage(FieldLibrary::compactBounds(curve));

    auto clipped = scene({QJsonObject{{"type", "line"}, {"x", -10000}, {"y", 1000},
                                      {"x2", 10000}, {"y2", 1000}, {"strokeWidth", 100},
                                      {"clip", QJsonArray{1000, 900, 1000, 200}}}});
    expectBounds(FieldLibrary::compactBounds(clipped), {850, 935, 1300, 130},
                 "Clipped paths do not leave a vast invisible area outside their clip");

    auto withZone = original;
    auto items = withZone["items"].toArray();
    auto hidden = rectangle(4000, 3000, 200, 200);
    hidden["type"] = "zone"; hidden["visible"] = false; hidden["id"] = "finish";
    items.append(hidden); withZone["items"] = items;
    const auto zoneField = FieldLibrary::compactBounds(withZone);
    containsPoint(arena(zoneField), {4200, 3200}, "Hidden judging and finish regions are not clipped");

    const auto moving = scene({QJsonObject{{"type", "can"}, {"x", 1000}, {"y", 1000}, {"radius", 30},
                                          {"motion", QJsonObject{{"originX", 100}, {"originY", 100},
                                                                 {"heading", 0}, {"min", -50}, {"max", 100}}}}});
    expectBounds(FieldLibrary::compactBounds(moving), {236, 950, 2028, 100},
                 "A moving obstacle's whole lane is preserved using source centimetres");

    const QJsonObject robot{{"id", 0}, {"x", 3000}, {"y", 4000}, {"angle", 90},
                            {"bodyLength", 164}, {"bodyWidth", 124},
                            {"sensors", QJsonArray{QJsonObject{{"port", 1}, {"type", "ultrasonic"},
                                                               {"x", 500}, {"y", 0}, {"angle", 0}}}}};
    const auto withRobot = FieldLibrary::compactBounds(scene({rectangle(1000, 1000, 500, 500)}, {robot}));
    containsPoint(arena(withRobot), {3000, 4500},
                  "Rotated starting construction and its mounted sensors participate in the extent");
    check(withRobot["robots"].toArray() == QJsonArray{robot}, "Robot starts and sensor poses are untouched");

    auto blank = scene({}, {robot});
    check(FieldLibrary::compactBounds(blank) == blank, "An empty free field retains its useful original size");
    auto background = original;
    background["backgroundImage"] = "data:image/png;base64,example";
    check(FieldLibrary::compactBounds(background) == background, "User image backgrounds are not cropped");
    background.remove("backgroundImage"); background["backgroundRect"] = QJsonArray{0, 0, 8000, 5000};
    check(FieldLibrary::compactBounds(background) == background,
          "An explicit background placement preserves its full canvas even before the image is loaded");

    auto metadata = original;
    metadata["nativeTranslationMm"] = QJsonArray{1234.5, -777};
    metadata["courseRules"] = QJsonObject{{"type", "rallyCircle"},
                                         {"route", QJsonArray{QJsonArray{150, 225, 10}}},
                                         {"coordinateTranslationCm", QJsonArray{125, -20}},
                                         {"stop", QJsonObject{{"point", QJsonArray{170, 230}}, {"heading", 90}}}};
    metadata["task"] = QJsonObject{{"coordinateUnit", "cm"},
                                  {"nodes", QJsonArray{QJsonObject{{"id", "gate"},
                                                                   {"point", QJsonArray{170, 230}}}}}};
    const auto withRules = FieldLibrary::compactBounds(metadata);
    check(unchangedGeometry(metadata) == unchangedGeometry(withRules),
          "Course rules, AST points, units and native translations survive byte-for-byte");
    QTemporaryDir temp;
    QString error;
    const auto path = temp.path() + "/compact.xml";
    check(FieldLibrary::saveXml(path, withRules, &error), "Compact fields export through the normal XML path");
    check(FieldLibrary::loadFile(path, &error) == withRules,
          "XML round trip retains nonzero field origins and all native metadata exactly");

    int catalogFiles = 0;
    QDir resources(FieldLibrary::resourceDirectory());
    for (const auto &filename : resources.entryList({"*.json"}, QDir::Files)) {
        QFile file(resources.filePath(filename));
        if (!file.open(QIODevice::ReadOnly)) continue;
        const auto raw = QJsonDocument::fromJson(file.readAll()).object();
        if (!raw["items"].isArray() || !raw["robots"].isArray()) continue;
        ++catalogFiles;
        const auto zero = FieldLibrary::compactBounds(raw, 0);
        const auto field = FieldLibrary::compactBounds(raw);
        check(unchangedGeometry(field) == unchangedGeometry(raw),
              "Every source preset preserves all item, robot and judging coordinates");
        check(near(field["width"].toDouble(), zero["width"].toDouble() * 1.3) &&
                  near(field["height"].toDouble(), zero["height"].toDouble() * 1.3),
              "Every source variant receives exactly 15 percent on each side");
        check(FieldLibrary::compactBounds(field) == field, "Every source variant compacts idempotently");
        checkCoverage(field);
    }
    check(catalogFiles == 220, "All 220 stored course variants were verified");
    for (const auto &preset : FieldLibrary::all("tasks")) {
        for (int n = 1; n <= preset.variants.size(); ++n) {
            const auto field = FieldLibrary::load(preset.id, n, "tasks", &error);
            check(!field.isEmpty() && error.isEmpty(), "Every public task preset still loads");
            check(field.contains("fieldOriginX") && field.contains("fieldOriginY"),
                  "Preset loading applies the compact real field bounds");
            checkCoverage(field);
        }
    }
    const auto empty = FieldLibrary::load("empty");
    check(empty["width"].toDouble() == 8000 && empty["height"].toDouble() == 5000 &&
              !empty.contains("fieldOriginX"), "The empty built-in field is not reduced to the robot");
    const auto base = empty["robots"].toArray()[0].toObject();
    check(base["bodyLength"].toDouble() == 124 && base["bodyWidth"].toDouble() == 164,
          "The built-in base uses the measured 124 by 164 millimetres");
    const auto migrated = FieldLibrary::load("mazeBeginner", 1, "tasks")["robots"].toArray()[0].toObject();
    check(migrated["bodyLength"].toDouble() == 124 && migrated["bodyWidth"].toDouble() == 164,
          "Bundled preset robots migrate the exact old stock dimensions");
    const auto importedPath = temp.path() + "/custom.json";
    QFile imported(importedPath);
    check(imported.open(QIODevice::WriteOnly), "A custom field fixture can be written");
    imported.write(QJsonDocument(original).toJson()); imported.close();
    check(FieldLibrary::loadFile(importedPath, &error) == original,
          "Importing a custom field never silently compacts or migrates its geometry");
    const auto tennis = FieldLibrary::load("tennis", 1, "tasks");
    check(tennis["task"].toObject()["tennis"].toObject()["field"].toArray() == QJsonArray{300, 200, 200, 100},
          "Tennis rule coordinates remain the original centimetres");
    containsPoint(arena(tennis), {2490, 1990}, "Tennis outer walls remain on the compact field");
    std::cout << checks << " field-bound checks, " << catalogFiles << " source variants, " << failures
              << " failures\n";
    return failures ? 1 : 0;
}
