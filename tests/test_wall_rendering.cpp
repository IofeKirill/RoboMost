#include "sim/Canvas.h"
#include "sim/FieldGeometry.h"
#include "sim/FieldLibrary.h"
#include "sim/World.h"
#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QImage>
#include <QJsonArray>
#include <QMouseEvent>
#include <QPalette>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>

namespace {
int checks = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value)
        qFatal("Wall rendering: %s", message);
}

void mouse(QWidget &widget, QEvent::Type type, QPointF pos, Qt::MouseButton button,
           Qt::MouseButtons buttons) {
    QMouseEvent event(type, pos, widget.mapToGlobal(pos.toPoint()), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(&widget, &event);
}

QPointF screen(const studio::Canvas &canvas, const studio::World &world, QPointF point) {
    const auto scene = world.scene();
    return QPointF((canvas.width() - scene["width"].toDouble() * canvas.zoom()) / 2 -
                       scene["fieldOriginX"].toDouble() * canvas.zoom(),
                   (canvas.height() - scene["height"].toDouble() * canvas.zoom()) / 2 -
                       scene["fieldOriginY"].toDouble() * canvas.zoom()) +
           point * canvas.zoom();
}

QPainterPath strip(const QJsonObject &item, double width) {
    QPainterPath line;
    if (item["type"] == "curvedWall" || item["type"] == "curve") {
        line = studio::FieldGeometry::curvePath(item);
    } else {
        line.moveTo(item["x"].toDouble(), item["y"].toDouble());
        line.lineTo(item["x2"].toDouble(), item["y2"].toDouble());
    }
    QPainterPathStroker stroker;
    stroker.setWidth(width);
    stroker.setCapStyle(Qt::RoundCap);
    return stroker.createStroke(line);
}

struct Samples {
    int count = 0, fill = 0, mortar = 0, black = 0, minimum = 255, maximum = 0;
    double sum = 0, squares = 0;
    double deviation() const {
        return count ? std::sqrt(std::max(0., squares / count - (sum / count) * (sum / count))) : 0;
    }
};

Samples sample(const QImage &image, const studio::Canvas &canvas, const studio::World &world,
               const QPainterPath &interior) {
    const auto offset = screen(canvas, world, {0, 0});
    const auto bounds = QRectF(screen(canvas, world, interior.boundingRect().topLeft()),
                               screen(canvas, world, interior.boundingRect().bottomRight()))
                            .toAlignedRect()
                            .intersected(image.rect());
    Samples result;
    for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
        for (int x = bounds.left(); x <= bounds.right(); ++x) {
            const QPointF point = (QPointF(x + .5, y + .5) - offset) / canvas.zoom();
            if (!interior.contains(point))
                continue;
            const auto color = image.pixelColor(x, y);
            // Ignore selection handles and guides, which must remain blue.
            if (std::max({color.red(), color.green(), color.blue()}) -
                    std::min({color.red(), color.green(), color.blue()}) >
                40)
                continue;
            const auto value = qGray(color.rgb());
            ++result.count;
            result.sum += value;
            result.squares += value * value;
            result.minimum = std::min(result.minimum, value);
            result.maximum = std::max(result.maximum, value);
            if (value >= 130 && value <= 215)
                ++result.fill;
            if (value > 225 && value < 250)
                ++result.mortar;
            if (value < 45)
                ++result.black;
        }
    }
    return result;
}

QJsonObject scene(const QJsonArray &items) {
    auto result = studio::World::defaultScene("empty");
    result["width"] = 1800;
    result["height"] = 1000;
    result["backgroundColor"] = "#ffffff";
    result["robots"] = QJsonArray{};
    result["items"] = items;
    return result;
}

QJsonObject straight(const QString &type, double y) {
    return {{"type", type},       {"x", 200},       {"y", y},        {"x2", 1500},
            {"y2", y},            {"strokeWidth", 80}, {"width", 80}, {"color", "#161616"}};
}

QJsonObject curve(const QString &type, double x) {
    return {{"type", type},       {"x", x},             {"y", 420},
            {"cx1", x + 370},     {"cy1", 470},          {"cx2", x - 260},
            {"cy2", 760},         {"x2", x + 180},       {"y2", 850},
            {"strokeWidth", 65},  {"width", 65},         {"color", "#161616"}};
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    studio::World world;
    studio::Canvas canvas(&world);
    canvas.resize(1100, 760);
    canvas.show();
    canvas.setGrid(false);
    canvas.setSnap(false);
    const auto wall = straight("wall", 200), line = straight("line", 330);
    const auto curvedWall = curve("curvedWall", 450), curvedLine = curve("curve", 1200);
    const auto fixture = scene({wall, line, curvedWall, curvedLine});
    for (bool light : {false, true}) {
        QPalette palette = app.palette();
        palette.setColor(QPalette::Window, light ? QColor("#d8ddd4") : QColor("#121923"));
        app.setPalette(palette);
        check(world.loadScene(fixture), "Wall/line fixture loads with unchanged black scene colours");
        canvas.clearHistory();
        canvas.fitToView();
        app.processEvents();
        const auto before = world.scene();
        const auto image = canvas.grab().toImage();
        const auto a = sample(image, canvas, world, strip(wall, 58));
        const auto b = sample(image, canvas, world, strip(line, 58));
        const auto c = sample(image, canvas, world, strip(curvedWall, 43));
        const auto d = sample(image, canvas, world, strip(curvedLine, 43));
        check(a.count > 1000 && a.fill > 500 && a.mortar > 30 && a.deviation() > 10,
              "Straight wall has grey bricks and light mortar in either UI theme");
        check(c.count > 500 && c.fill > 300 && c.mortar > 20 && c.deviation() > 10,
              "Curved wall uses the same grey masonry in either UI theme");
        check(b.black == b.count && b.deviation() < .01,
              "Straight floor line remains its original uniform solid colour");
        check(d.black == d.count && d.deviation() < .01,
              "Curved floor line remains its original uniform solid colour");
        check(world.scene() == before,
              "Painting material does not rewrite colours, widths or cubic control points");
        check(image.pixelColor(screen(canvas, world, {1700, 900}).toPoint()) == QColor(Qt::white),
              "Physical field remains white in both UI themes");
    }

    // Exercise the same mouse gestures used for both live preview and commit.
    for (const QString &tool : {QString("wall"), QString("curvedWall")}) {
        check(world.loadScene(scene({})), "Empty preview scene loads");
        canvas.clearHistory();
        canvas.fitToView();
        canvas.setTool(tool);
        canvas.setColor(QColor("#161616"));
        canvas.setStrokeWidth(80);
        const QPointF start(250, 480), finish(1450, 480);
        mouse(canvas, QEvent::MouseButtonPress, screen(canvas, world, start), Qt::LeftButton,
              Qt::LeftButton);
        mouse(canvas, QEvent::MouseMove, screen(canvas, world, finish), Qt::NoButton, Qt::LeftButton);
        app.processEvents();
        const auto preview = canvas.grab().toImage();
        check(world.scene()["items"].toArray().isEmpty(),
              "Live wall preview has not modified physical scene");
        mouse(canvas, QEvent::MouseButtonRelease, screen(canvas, world, finish), Qt::LeftButton,
              Qt::NoButton);
        app.processEvents();
        const auto added = world.scene()["items"].toArray().last().toObject();
        const auto finished = canvas.grab().toImage();
        const auto interior = strip(added, 58);
        const auto a = sample(preview, canvas, world, interior);
        const auto b = sample(finished, canvas, world, interior);
        check(a.count > 500 && a.maximum - a.minimum > 25 && a.deviation() > 6,
              "Masonry is already visible while drawing a straight or curved wall");
        check(b.fill > 300 && b.mortar > 20 && b.deviation() > 10,
              "Finishing the mouse gesture preserves the same masonry material");
        int compared = 0, matching = 0;
        const auto bounds = QRectF(screen(canvas, world, interior.boundingRect().topLeft()),
                                   screen(canvas, world, interior.boundingRect().bottomRight()))
                                .toAlignedRect()
                                .intersected(finished.rect());
        for (int x = bounds.left(); x <= bounds.right(); x += 3) {
            for (int y = bounds.top(); y <= bounds.bottom(); y += 3) {
                const QPointF point =
                    (QPointF(x + .5, y + .5) - screen(canvas, world, {0, 0})) / canvas.zoom();
                if (!interior.contains(point))
                    continue;
                const auto pc = preview.pixelColor(x, y), fc = finished.pixelColor(x, y);
                if (std::max({pc.red(), pc.green(), pc.blue()}) -
                        std::min({pc.red(), pc.green(), pc.blue()}) >
                    35)
                    continue;
                ++compared;
                if (std::abs(qGray(pc.rgb()) - (qGray(fc.rgb()) * .65 + 255 * .35)) < 5)
                    ++matching;
            }
        }
        check(compared > 10 && matching > compared * .9,
              "Preview and final wall share pattern phase, differing only in preview opacity");
        check(added["color"] == "#161616" && std::abs(added["width"].toDouble() - 80) < .01,
              "Material styling preserves selected physical colour and millimetre thickness");
        canvas.undo();
        check(world.scene()["items"].toArray().isEmpty(), "Textured wall drawing supports undo");
        canvas.redo();
        check(world.scene()["items"].toArray().size() == 1, "Textured wall drawing supports redo");
    }

    canvas.setTool("select");
    auto distant = scene(
        {QJsonObject{{"type", "wall"}, {"x", 1000}, {"y", 5000}, {"x2", 17000}, {"y2", 5000},
                     {"strokeWidth", 16}, {"color", "#000000"}},
         QJsonObject{{"type", "curvedWall"}, {"x", 2000}, {"y", 7000}, {"cx1", 6000}, {"cy1", 6000},
                     {"cx2", 12000}, {"cy2", 8500}, {"x2", 17000}, {"y2", 7000},
                     {"strokeWidth", 16}, {"color", "#000000"}}});
    distant["width"] = 20000;
    distant["height"] = 10000;
    check(world.loadScene(distant), "Thin distant wall scene loads");
    canvas.fitToView();
    app.processEvents();
    const auto before = world.scene();
    const auto image = canvas.grab().toImage();
    const auto p = screen(canvas, world, {9000, 5000}).toPoint();
    int contrasted = 0;
    for (int y = -4; y <= 4; ++y)
        if (qGray(image.pixel(p + QPoint(0, y))) < 210)
            ++contrasted;
    check(contrasted >= 3,
          "Subpixel physical walls retain a readable grey barrier with outline at full-arena zoom");
    check(world.scene() == before,
          "Minimum display thickness never changes distant-wall physical geometry");
    QTemporaryDir temporary;
    QString error;
    const auto xml = temporary.filePath("textured-wall.xml");
    check(studio::FieldLibrary::saveXml(xml, world.scene(), &error),
          "Textured walls export to standard field XML");
    const auto reopened = studio::FieldLibrary::loadFile(xml, &error);
    check(reopened["items"] == world.scene()["items"],
          "XML roundtrip preserves wall geometry and colours without texture metadata");

    // Bricks are presentation only: no extra floor marks or ultrasonic targets.
    auto sensing = studio::World::defaultScene("empty");
    auto robot = sensing["robots"].toArray().first().toObject();
    robot["x"] = 250;
    robot["y"] = 500;
    robot["angle"] = 0;
    robot["sensors"] = QJsonArray{
        QJsonObject{{"port", 1}, {"type", "color"}, {"x", 0}, {"y", 0},
                    {"direction", "down"}, {"heightModules", 1}},
        QJsonObject{{"port", 2}, {"type", "ultrasonic"}, {"x", 70}, {"y", 0}}};
    sensing["robots"] = QJsonArray{robot};
    sensing["items"] = QJsonArray{QJsonObject{{"type", "wall"}, {"x", 1000}, {"y", 100},
                                             {"x2", 1000}, {"y2", 900}, {"strokeWidth", 60},
                                             {"color", "#161616"}}};
    check(world.loadScene(sensing, &error), "Ranging and colour sensor fixture loads");
    const auto sonar = world.command(0, "ultrasonic", {"2"}, &error);
    check(error.isEmpty() && sonar.toDouble() > 0 && sonar.toDouble() < 255,
          "Sensor fixture has a real wall echo before rendering");
    const auto rgb = world.command(0, "color_rgb", {"1"}, &error);
    check(error.isEmpty() && rgb.toString().section(',', 0, 0).toInt() > 900,
          "Sensor fixture samples the unmarked white floor before rendering");
    canvas.fitToView();
    canvas.grab();
    canvas.zoomIn();
    canvas.grab();
    canvas.zoomOut();
    canvas.grab();
    check(world.command(0, "ultrasonic", {"2"}, &error) == sonar &&
              world.command(0, "color_rgb", {"1"}, &error) == rgb,
          "Masonry painting and zoom leave ultrasonic echoes and sampled RGB unchanged");

    const auto screenshots = qEnvironmentVariable("ROBOMOST_UI_SCREENSHOT_DIR");
    if (!screenshots.isEmpty()) {
        check(world.loadScene(fixture), "Documentation comparison fixture loads");
        canvas.setTool("select");
        canvas.resize(1460, 940);
        canvas.fitToView();
        app.processEvents();
        QDir().mkpath(screenshots);
        check(canvas.grab().save(QDir(screenshots).filePath("v09-walls.png")),
              "Actual native wall comparison screenshot saves");
    }
    qInfo() << checks << "wall material checks passed";
}
