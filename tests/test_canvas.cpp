#include "TestDiagnostics.h"
#include "sim/Canvas.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include "sim/LegoModelData.h"
#include "sim/RobotGeometry.h"
#include "ui/RobotSettingsPanel.h"
#include <QComboBox>
#include <QAbstractItemView>
#include <QElapsedTimer>
#include <QThread>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QtMath>
#include <cmath>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QDebug>
#include <QDoubleSpinBox>
#include <QContextMenuEvent>
#include <QMenu>
#include <QTabWidget>
#include <QTimer>
#include <QWheelEvent>
#include "device/SensorGeometry.h"

namespace {
int checks = 0;

void check(bool condition, const char *description) {
    ++checks;
    studio::test::checkCompleted(checks, description);
    if (!condition)
        qFatal("Canvas check failed: %s", description);
}

void mouse(QWidget &widget, QEvent::Type type, QPointF position, Qt::MouseButton button,
           Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QMouseEvent event(type, position, widget.mapToGlobal(position.toPoint()), button, buttons, modifiers);
    QApplication::sendEvent(&widget, &event);
}

void drag(studio::Canvas &canvas, QPointF start, QPointF finish) {
    mouse(canvas, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    mouse(canvas, QEvent::MouseMove, finish, Qt::NoButton, Qt::LeftButton);
    mouse(canvas, QEvent::MouseButtonRelease, finish, Qt::LeftButton, Qt::NoButton);
}

void wheel(studio::Canvas &canvas, Qt::KeyboardModifiers modifiers) {
    const QPointF position = canvas.rect().center();
    QWheelEvent event(position, canvas.mapToGlobal(position.toPoint()), QPoint(), QPoint(0, 120),
                      Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&canvas, &event);
}

void pump(int milliseconds = 20) {
    QElapsedTimer elapsed; elapsed.start();
    do { QApplication::processEvents(QEventLoop::AllEvents, 5); QThread::msleep(1); }
    while (elapsed.elapsed() < milliseconds);
}

void choosePopup(QComboBox *combo, const QString &data) {
    check(combo && combo->isVisible() && combo->isEnabled(), "Robot settings choice is visible and enabled");
    mouse(*combo, QEvent::MouseButtonPress, combo->rect().center(), Qt::LeftButton, Qt::LeftButton);
    mouse(*combo, QEvent::MouseButtonRelease, combo->rect().center(), Qt::LeftButton, Qt::NoButton);
    pump(70);
    auto *view = combo->view();
    check(view->isVisible(), "Repeated scene refresh does not dismiss an open robot-settings popup");
    const int row = combo->findData(data);
    check(row >= 0, "Requested robot setting exists in the live popup");
    const auto index = combo->model()->index(row, 0);
    view->scrollTo(index);
    pump(5);
    const auto position = view->visualRect(index).center();
    mouse(*view->viewport(), QEvent::MouseMove, position, Qt::NoButton, Qt::NoButton);
    mouse(*view->viewport(), QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton);
    mouse(*view->viewport(), QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton);
    pump();
    if (combo->currentData() != data)
        qWarning() << "Popup selection" << combo->objectName() << "wanted" << data << "got" << combo->currentData()
                   << "view current" << view->currentIndex().row() << "row" << row << "position" << position;
    check(combo->currentData() == data, "A real popup mouse selection remains selected after refresh");
}

QPointF screen(studio::Canvas &canvas, const studio::World &world, QPointF position) {
    const auto scene = world.scene();
    return QPointF((canvas.width() - scene["width"].toDouble() * canvas.zoom()) / 2 -
                       scene.value("fieldOriginX").toDouble() * canvas.zoom(),
                   (canvas.height() - scene["height"].toDouble() * canvas.zoom()) / 2 -
                       scene.value("fieldOriginY").toDouble() * canvas.zoom()) +
           position * canvas.zoom();
}
} // namespace

int main(int argc, char **argv) {
    studio::test::installDiagnostics();
    QApplication app(argc, argv);
    studio::test::checkpoint("QApplication initialized");
    studio::World world;
    studio::test::checkpoint("World initialized");
    {
        studio::World world;
        studio::Canvas canvas(&world);
        canvas.resize(1000, 700);
        canvas.show();
        app.processEvents();
        auto scenario = studio::World::defaultScene("empty");
        auto first = scenario.value("robots").toArray()[0].toObject();
        first["x"] = 600;
        first["y"] = 500;
        first["angle"] = 0;
        first["sensors"] = QJsonArray{};
        auto second = first;
        second["id"] = 1;
        second["x"] = 1700;
        second["y"] = 1000;
        scenario["robots"] = QJsonArray{first, second};
        check(world.loadScene(scenario), "Older project inherits each start from the saved robot pose");
        canvas.clearHistory();
        canvas.fitToView();
        canvas.setTool("select");
        const auto start = screen(canvas, world, {600, 500});
        const auto parked = screen(canvas, world, {850, 500});
        const auto movedStart = screen(canvas, world, {420, 660});
        drag(canvas, start, parked);
        const auto near = [](const QJsonValue &actual, double expected) { return std::abs(actual.toDouble() - expected) < .001; };
        auto pose = world.robotConfig(0).value("startPose").toObject();
        check(near(pose.value("x"), 600) && near(world.snapshot(0).value("x"), 850),
              "Moving only the robot leaves its original start in place");
        drag(canvas, start, movedStart);
        pose = world.robotConfig(0).value("startPose").toObject();
        check(near(pose.value("x"), 420) && near(world.snapshot(0).value("x"), 850),
              "Dragging the cross moves only the associated robot's start");
        const double tip = std::max(18., (first.value("bodyOffsetX").toDouble() +
                                        first.value("bodyLength").toDouble(124) / 2) * canvas.zoom() + 10);
        const auto arrow = movedStart + QPointF(tip, 0), turned = movedStart + QPointF(0, tip);
        mouse(canvas, QEvent::MouseButtonPress, arrow, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
        mouse(canvas, QEvent::MouseMove, turned, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        mouse(canvas, QEvent::MouseButtonRelease, turned, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
        check(near(world.robotConfig(0).value("startPose").toObject().value("angle"), 90) &&
              near(world.snapshot(0).value("angle"), 0),
              "Rotating the start arrow snaps the heading without turning the parked robot");
        canvas.undo();
        check(near(world.robotConfig(0).value("startPose").toObject().value("angle"), 0),
              "One undo restores an entire start rotation");
        canvas.redo();
        check(world.loadScene(world.scene()), "Separate starts survive a scenario reload");
        world.command(0, "motor_speed_percent", {"B", "70"});
        world.command(0, "motor_speed_percent", {"C", "40"});
        for (int i = 0; i < 50; ++i) world.step(.01);
        world.stopAll();
        const auto driven = world.snapshot(0);
        check(!near(driven.value("x"), 850) && !near(driven.value("angle"), 0),
              "The robot has driven and turned away from its saved parking pose");
        const auto stayedInPlace = [&] {
            const auto now = world.snapshot(0);
            return now.value("x") == driven.value("x") && now.value("y") == driven.value("y") &&
                   now.value("angle") == driven.value("angle");
        };
        auto configured = world.robotConfig(0);
        configured["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "ultrasonic"},
                                                       {"x", 75}, {"y", 20}, {"angle", 0}}};
        check(canvas.applyRobotConfiguration(0, configured) && stayedInPlace(),
              "Installing a sensor preserves the live pose");
        canvas.undo();
        check(stayedInPlace(), "Undoing a sensor change preserves the live pose");
        canvas.redo();
        check(stayedInPlace(), "Redoing a sensor change preserves the live pose");
        auto edited = world.scene();
        edited["backgroundColor"] = "#eef0f4";
        check(world.editScene(edited) && stayedInPlace(), "A field edit preserves the live pose");
        canvas.setSelectedRobot(0);
        QKeyEvent turn(QEvent::KeyPress, Qt::Key_R, Qt::NoModifier);
        QApplication::sendEvent(&canvas, &turn);
        const auto turnedRobot = world.snapshot(0);
        check(turnedRobot.value("x") == driven.value("x") && turnedRobot.value("y") == driven.value("y") &&
                  near(turnedRobot.value("angle"), driven.value("angle").toDouble() + 1),
              "Intentionally rotating the robot turns it around its live center");
        canvas.undo();
        check(stayedInPlace(), "Undoing robot rotation restores its pre-edit live pose");
        world.reset();
        const auto ready = world.snapshot(0);
        check(near(ready.value("x"), 420) && near(ready.value("y"), 660) &&
              near(ready.value("angle"), 90) && near(world.snapshot(1).value("x"), 1700),
              "Start positions and headings apply separately for each robot");
        qInfo("2D start marker regression checks passed");
    }

    {
        // The actual application creates the 2D canvas in a hidden tab. Its
        // provisional layout must not become the permanent initial zoom.
        QTabWidget workspace;
        workspace.addTab(new QWidget, "Code");
        auto *lateCanvas = new studio::Canvas(&world);
        workspace.addTab(lateCanvas, "2D");
        workspace.resize(430, 330);
        workspace.show();
        app.processEvents();
        lateCanvas->fitToView();
        workspace.resize(1260, 820);
        workspace.setCurrentIndex(1);
        app.processEvents();
        app.processEvents();
        const auto field = world.scene();
        const double expected = std::min((lateCanvas->width() - 20.) / field["width"].toDouble(),
                                         (lateCanvas->height() - 20.) / field["height"].toDouble());
        check(
            std::abs(lateCanvas->zoom() - expected) < 1e-10,
            "first visible 2D tab fits the final available viewport instead of its hidden provisional size");
        lateCanvas->zoomIn();
        const double custom = lateCanvas->zoom();
        workspace.setCurrentIndex(0);
        workspace.resize(1100, 760);
        workspace.setCurrentIndex(1);
        app.processEvents();
        check(lateCanvas->zoom() == custom, "returning to 2D preserves a user-selected zoom");
    }
    {
        studio::World largeWorld;
        auto scene = largeWorld.scene();
        scene["width"] = 50000;
        scene["height"] = 50000;
        check(largeWorld.loadScene(scene), "largest supported field loads");
        studio::Canvas largeCanvas(&largeWorld);
        largeCanvas.resize(420, 300);
        largeCanvas.show();
        app.processEvents();
        largeCanvas.fitToView();
        const double fitted = (largeCanvas.height() - 20.) / 50000.;
        check(std::abs(largeCanvas.zoom() - fitted) < 1e-10, "large fields fit completely in a small viewport");
        largeCanvas.zoomIn();
        check(std::abs(largeCanvas.zoom() - fitted * 1.2) < 1e-10,
              "manual zoom starts from the fitted scale even below its usual minimum");
        largeCanvas.zoomOut();
        check(std::abs(largeCanvas.zoom() - fitted) < 1e-10, "manual zoom can return to the fitted scale");
    }
    studio::Canvas canvas(&world);
    canvas.resize(980, 680);
    canvas.show();
    app.processEvents();
    canvas.fitToView();
    check(!canvas.showRegions(), "task regions start hidden");
    const auto wheelScene = world.scene();
    const double wheelZoom = canvas.zoom();
    wheel(canvas, Qt::NoModifier);
    wheel(canvas, Qt::ShiftModifier);
    check(canvas.zoom() == wheelZoom && world.scene() == wheelScene,
          "plain and Shift wheels neither zoom nor rotate any field object");
    wheel(canvas, Qt::ControlModifier);
    check(canvas.zoom() > wheelZoom && world.scene() == wheelScene,
          "Ctrl wheel zooms the view without modifying robot or sensor angles");
    const double controlZoom = canvas.zoom();
    wheel(canvas, Qt::ControlModifier | Qt::ShiftModifier);
    check(canvas.zoom() > controlZoom && world.scene() == wheelScene,
          "Ctrl Shift wheel still only zooms and never rotates selection");
    canvas.fitToView();

    QStringList toolChanges;
    QObject::connect(&canvas, &studio::Canvas::toolChanged, &canvas,
                     [&toolChanges](const QString &tool) { toolChanges.append(tool); });
    canvas.setTool("paint");
    check(toolChanges == QStringList{"rect"}, "tool change reports canonical drawing tool");
    canvas.setTool("rect");
    check(toolChanges.size() == 1, "selecting active tool does not emit a duplicate change");
    canvas.setTool("select");

    const auto original = world.scene();
    const int count = original["items"].toArray().size();
    canvas.setTool("line");
    auto *toolWidth = canvas.findChild<QDoubleSpinBox *>("toolStrokeWidth");
    check(toolWidth && toolWidth->isVisible(), "drawing tool opens compact thickness properties");
    const auto beforeToolDefaults = world.scene();
    toolWidth->setValue(23);
    QMetaObject::invokeMethod(toolWidth, "editingFinished", Qt::DirectConnection);
    check(canvas.strokeWidth() == 23 && world.scene() == beforeToolDefaults,
          "tool properties edit drawing defaults without mutating the current scene");
    canvas.setStrokeWidth(20);
    drag(canvas, {300, 350}, {650, 420});
    check(world.scene()["items"].toArray().size() == count + 1, "drawing adds geometry");
    check(world.scene()["robots"].toArray() == original["robots"].toArray(),
          "drawing preserves robot configuration");
    canvas.undo();
    check(world.scene() == original, "undo restores exact initial scene");
    canvas.redo();
    check(world.scene()["items"].toArray().size() == count + 1, "redo restores drawing");
    canvas.setRunning(true);
    canvas.setTool("rect");
    drag(canvas, {400, 100}, {700, 200});
    check(world.scene()["items"].toArray().size() == count + 1, "editing disabled during run");
    canvas.setRunning(false);

    for (const QString &tool : {QString("wall"), QString("curve"), QString("curvedWall"), QString("rect"), QString("circle"),
                                QString("zone"), QString("zoneEllipse"), QString("can"), QString("ball")}) {
        const auto before = world.scene();
        const int beforeCount = before["items"].toArray().size();
        canvas.setTool(tool);
        drag(canvas, {410, 450}, {510, 520});
        check(world.scene()["items"].toArray().size() == beforeCount + 1, "all geometry tools add items");
        if (tool == "zoneEllipse") {
            const auto region = world.scene()["items"].toArray().last().toObject();
            check(region.value("type").toString() == "zone" && region.value("kind").toString() == "ellipse",
                  "elliptical region keeps task region semantics");
        }
        canvas.undo();
        check(world.scene() == before, "geometry tool edits are reversible");
    }
    {
        auto editable = studio::World::defaultScene("empty");
        editable["items"] = QJsonArray{QJsonObject{{"type", "curvedWall"}, {"x", 600}, {"y", 300},
            {"cx1", 800}, {"cy1", 600}, {"cx2", 1200}, {"cy2", 400},
            {"x2", 1400}, {"y2", 700}, {"strokeWidth", 30}, {"color", "#885522"}}};
        check(world.loadScene(editable), "Editable cubic wall fixture loads");
        canvas.clearHistory(); canvas.fitToView(); canvas.setTool("select");
        drag(canvas, screen(canvas, world, {800, 600}), screen(canvas, world, {800, 700}));
        auto wall = world.scene()["items"].toArray()[0].toObject();
        check(canvas.selectedItemIndex() == 0 && std::abs(wall["cy1"].toDouble() - 700) < .01,
              "Curved wall control point can be picked and reshaped with the mouse");
        const auto beforeMove = world.scene();
        drag(canvas, screen(canvas, world, {1000, 537.5}), screen(canvas, world, {1100, 537.5}));
        wall = world.scene()["items"].toArray()[0].toObject();
        check(std::abs(wall["x"].toDouble() - 700) < .01 &&
                  std::abs(wall["cx1"].toDouble() - 900) < .01 && wall["strokeWidth"] == 30,
              "Dragging the curved wall translates endpoints and both control points together");
        canvas.undo(); check(world.scene() == beforeMove, "Curved wall translation shares editor undo");
        canvas.applyItemProperties(0, {{"strokeWidth", 55}});
        check(world.scene()["items"].toArray()[0].toObject()["strokeWidth"] == 55,
              "Curved wall thickness can be edited without losing cubic geometry");
    }
    world.loadScene(studio::World::defaultScene());
    canvas.clearHistory();
    canvas.fitToView();
    canvas.setTool("select");
    const auto robotBefore = world.robotConfig(0);
    const auto sensors = robotBefore["sensors"].toArray();
    const QPointF sensorPoint = screen(canvas, world, {575, 500});
    mouse(canvas, QEvent::MouseButtonPress, sensorPoint, Qt::LeftButton, Qt::LeftButton);
    mouse(canvas, QEvent::MouseButtonRelease, sensorPoint, Qt::LeftButton, Qt::NoButton);
    check(canvas.selectedSensorPort() == 1, "individual sensor can be selected");
    canvas.deleteSelection();
    check(world.robotConfig(0)["sensors"].toArray().size() == sensors.size() - 1,
          "Delete removes selected sensor");
    canvas.undo();
    check(world.robotConfig(0)["sensors"].toArray() == sensors, "undo restores deleted sensor");
    const auto beforeEmptyDrag = world.robotConfig(0);
    drag(canvas, screen(canvas, world, {1300, 300}), screen(canvas, world, {1500, 300}));
    check(world.robotConfig(0) == beforeEmptyDrag, "empty-space click does not drag active robot");

    const QImage lineImage = canvas.grab().toImage();
    check(qGray(lineImage.pixel(screen(canvas, world, {1000, 500}).toPoint())) < 50,
          "visible field line is black");
    check(world.command(0, "color_reflected", {"1"}).toDouble() < 15,
          "sensor reads the same visible black line");

    world.loadScene(studio::World::defaultScene("empty"));
    canvas.clearHistory();
    canvas.fitToView();
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary image directory");
    QImage image(200, 120, QImage::Format_RGB32);
    image.fill(Qt::white);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width() / 2; ++x)
            image.setPixelColor(x, y, Qt::black);
    const QString imagePath = temporary.filePath("floor.png");
    check(image.save(imagePath), "write floor image");
    canvas.setBackgroundImage(imagePath);
    check(world.scene()["items"].toArray().first().toObject()["type"].toString() == "image",
          "background is a portable image item");
    check(world.command(0, "color_reflected", {"1"}).toDouble() < 15,
          "background image influences actual sensor values");
    const QImage photo = canvas.grab().toImage();
    check(qGray(photo.pixel(screen(canvas, world, {200, 1000}).toPoint())) < 50,
          "background image rendered where sensor floor uses it");
    canvas.clearBackgroundImage();
    check(world.scene()["items"].toArray().isEmpty(), "background removal removes only imported background");

    // Electronics are installed immediately and edited on the field. Their
    // mounting positions remain robot-local even when they lie outside its body.
    world.loadScene(studio::World::defaultScene("empty"));
    canvas.clearHistory();
    canvas.setTool("select");
    canvas.fitToView();
    canvas.setTool("line");
    toolChanges.clear();
    canvas.installSensor(0, 4, "none");
    check(toolChanges == QStringList{"select"}, "device installation reports return to selection tool");
    const auto beforeInstallation = world.scene();
    canvas.installSensor(0, 4, "color");
    check(canvas.selectedSensorPort() == 4, "installing a sensor selects its field device");
    const auto sensorAt = [&world](int port) {
        for (const auto &value : world.robotConfig(0)["sensors"].toArray())
            if (value.toObject()["port"].toInt() == port)
                return value.toObject();
        return QJsonObject();
    };
    auto installed = sensorAt(4);
    check(installed.value("type").toString() == "color", "port type creates sensor on field");
    const int installedCount = world.robotConfig(0)["sensors"].toArray().size();
    canvas.installSensor(0, 4, "gyro");
    check(world.robotConfig(0)["sensors"].toArray().size() == installedCount,
          "changing a port type replaces the same device");
    const auto replaced = sensorAt(4);
    check(replaced.value("x") == installed.value("x") && replaced.value("y") == installed.value("y"),
          "changing sensor type preserves manual placement");
    canvas.undo();
    canvas.undo();
    check(world.scene() == beforeInstallation, "installation and type changes undo exactly");
    canvas.redo();
    installed = sensorAt(4);
    const auto robot = world.robotConfig(0);
    const QPointF local(installed["x"].toDouble(), installed["y"].toDouble());
    const QPointF sensorWorld(robot["x"].toDouble() + local.x(), robot["y"].toDouble() + local.y());
    drag(canvas, screen(canvas, world, sensorWorld), screen(canvas, world, sensorWorld + QPointF(120, 95)));
    check(std::abs(sensorAt(4)["x"].toDouble() - local.x() - 120) < .01 &&
              std::abs(sensorAt(4)["y"].toDouble() - local.y() - 95) < .01,
          "individual sensor can be manually moved outside robot");
    const auto placed = sensorAt(4);
    // Drag the arrow around this selected sensor, with each gesture using one
    // undo entry. Shift wins when both snap modifiers are held.
    const QPointF center = screen(
        canvas, world,
        {robot["x"].toDouble() + placed["x"].toDouble(), robot["y"].toDouble() + placed["y"].toDouble()});
    const auto turnArrow = [&](double degrees, Qt::KeyboardModifiers modifiers) {
        const QPointF handle = canvas.rotationHandlePosition();
        const QPointF vector = handle - center;
        const double a = qDegreesToRadians(degrees);
        const QPointF finish = center + QPointF(vector.x() * std::cos(a) - vector.y() * std::sin(a),
                                                vector.x() * std::sin(a) + vector.y() * std::cos(a));
        mouse(canvas, QEvent::MouseButtonPress, handle, Qt::LeftButton, Qt::LeftButton, modifiers);
        mouse(canvas, QEvent::MouseMove, finish, Qt::NoButton, Qt::LeftButton, modifiers);
        mouse(canvas, QEvent::MouseButtonRelease, finish, Qt::LeftButton, Qt::NoButton, modifiers);
    };
    turnArrow(13.25, Qt::NoModifier);
    check(std::abs(sensorAt(4)["angle"].toDouble() - 13.25) < .1, "arrow rotates freely by default");
    canvas.undo();
    check(sensorAt(4) == placed, "undo restores entire arrow gesture");
    turnArrow(53, Qt::ControlModifier);
    check(std::abs(sensorAt(4)["angle"].toDouble() - 45) < .1, "Ctrl snaps arrow rotation to 45 degrees");
    canvas.undo();
    turnArrow(53, Qt::ControlModifier | Qt::ShiftModifier);
    check(std::abs(sensorAt(4)["angle"].toDouble() - 90) < .1, "Shift snaps to 90 and takes priority");
    canvas.undo();
    const auto beforeRun = world.scene();
    canvas.setRunning(true);
    turnArrow(40, Qt::NoModifier);
    canvas.installSensor(0, 4, "touch");
    canvas.installMotor(0, "D", "large");
    check(world.scene() == beforeRun, "program execution blocks electronics and arrow editing");
    canvas.setRunning(false);
    canvas.installMotor(0, "B", "large");
    check(canvas.selectedMotorPort().isEmpty(), "motor configuration never selects a field icon");
    const auto motors = world.robotConfig(0)["motorDevices"].toArray();
    check(!motors.isEmpty() && motors.last().toObject().value("role").toString() == "left",
          "motor configuration retains drive port assignment");
    canvas.installMotor(0, "B", "medium");
    check(world.robotConfig(0)["motorTypes"].toObject()["B"].toString() == "medium" &&
              world.robotConfig(0)["motorDevices"].toArray().size() == motors.size(),
          "motor port type changes without duplicate devices");
    canvas.installMotor(0, "B", "none");
    check(world.robotConfig(0)["motorTypes"].toObject()["B"].toString() == "none",
          "motor ports can be disconnected through configuration");
    canvas.undo();
    check(world.robotConfig(0)["motorTypes"].toObject()["B"].toString() == "medium",
          "undo restores configured motor type");

    // Motor metadata never creates visible or selectable electronics, including
    // auxiliary outputs A/D. Existing projects may still store mounting poses.
    auto motorFreeScene = studio::World::defaultScene("empty");
    auto motorFreeRobot = motorFreeScene["robots"].toArray().first().toObject();
    motorFreeRobot["sensors"] = QJsonArray{};
    motorFreeRobot.remove("motorDevices");
    motorFreeScene["robots"] = QJsonArray{motorFreeRobot};
    check(world.loadScene(motorFreeScene), "motor-free field fixture loads");
    canvas.clearHistory();
    canvas.setGrid(false);
    canvas.fitToView();
    const QImage noMotors = canvas.grab().toImage();
    QJsonArray parkedMotors;
    for (int p = 0; p < 4; ++p)
        parkedMotors.append(QJsonObject{{"port", QString(QChar('A' + p))},
                                        {"type", p % 2 ? "medium" : "large"},
                                        {"x", 550 + p * 160},
                                        {"y", -200},
                                        {"angle", 45 * p}});
    motorFreeRobot["motorDevices"] = parkedMotors;
    motorFreeScene["robots"] = QJsonArray{motorFreeRobot};
    check(world.loadScene(motorFreeScene), "stored motor mounting poses remain loadable");
    check(canvas.grab().toImage() == noMotors, "all four motor icons and port labels are absent");
    const auto noMotorDrag = world.robotConfig(0);
    for (const auto &value : parkedMotors) {
        const auto m = value.toObject();
        const QPointF p(motorFreeRobot["x"].toDouble() + m["x"].toDouble(),
                        motorFreeRobot["y"].toDouble() + m["y"].toDouble());
        drag(canvas, screen(canvas, world, p), screen(canvas, world, p + QPointF(100, 50)));
        check(canvas.selectedMotorPort().isEmpty() && world.robotConfig(0) == noMotorDrag,
              "former motor icon position cannot be selected, dragged or rotate the robot");
    }

    // Inline drawing properties affect new geometry without opening dialogs.
    canvas.setColor(QColor("#a52c63"));
    canvas.setStrokeWidth(37);
    check(canvas.color() == QColor("#a52c63") && canvas.strokeWidth() == 37,
          "inline controls can read current drawing parameters");
    canvas.setTool("line");
    drag(canvas, {350, 180}, {650, 180});
    const auto configuredLine = world.scene()["items"].toArray().last().toObject();
    check(configuredLine["color"].toString() == "#a52c63" && configuredLine["width"].toDouble() == 37,
          "inline color and thickness are applied to actual drawn geometry");
    canvas.showSelectionProperties();
    auto *objectWidth = canvas.findChild<QDoubleSpinBox *>("objectStrokeWidth");
    check(objectWidth && objectWidth->isVisible() && objectWidth->value() == 37 &&
              canvas.findChild<QDoubleSpinBox *>("objectX2"),
          "selected line exposes compact stroke and endpoint geometry properties");
    objectWidth->setValue(48);
    QMetaObject::invokeMethod(objectWidth, "editingFinished", Qt::DirectConnection);
    auto propertyLine = world.scene()["items"].toArray().last().toObject();
    check(propertyLine["strokeWidth"].toDouble() == 48 && propertyLine["width"].toDouble() == 48,
          "property thickness updates physical and portable legacy line dimensions");
    canvas.undo();
    check(world.scene()["items"].toArray().last().toObject() == configuredLine,
          "one undo restores the exact object before a property edit");
    canvas.redo();
    check(world.scene()["items"].toArray().last().toObject()["strokeWidth"].toDouble() == 48,
          "redo restores the actual edited line dimensions");
    canvas.undo();
    canvas.undo();
    canvas.setTool("wall");
    drag(canvas, {350, 210}, {650, 210});
    const auto configuredWall = world.scene()["items"].toArray().last().toObject();
    check(configuredWall["color"].toString() == "#a52c63" && configuredWall["width"].toDouble() == 37,
          "wall tool respects the inline color and physical thickness controls");
    canvas.undo();
    canvas.setTool("select");

    // At a full-arena zoom a 16 mm wall can be narrower than one screen pixel.
    // It must remain opaque and recognizable while the stored geometry is exact.
    auto wallScene = motorFreeScene;
    wallScene["width"] = 20000;
    wallScene["height"] = 10000;
    wallScene["items"] = QJsonArray{QJsonObject{{"type", "wall"},
                                                {"x", 3000},
                                                {"y", 5000},
                                                {"x2", 14000},
                                                {"y2", 5000},
                                                {"strokeWidth", 16},
                                                {"color", "#20b5bac7"}},
                                    QJsonObject{{"type", "wall"},
                                                {"x", 15500},
                                                {"y", 4000},
                                                {"width", 16},
                                                {"height", 2000},
                                                {"color", "#10e0e0e0"}}};
    check(world.loadScene(wallScene), "thin and translucent imported walls load");
    canvas.clearHistory();
    canvas.fitToView();
    const auto physicsBeforeRender = world.scene();
    const QImage walls = canvas.grab().toImage();
    const QPoint thinWall = screen(canvas, world, {8000, 5000}).toPoint();
    int solidPixels = 0;
    for (int y = -3; y <= 3; ++y)
        if (qGray(walls.pixel(thinWall + QPoint(0, y))) < 160)
            ++solidPixels;
    check(solidPixels >= 2, "thin distant wall remains a solid contrasting screen barrier");
    const QPoint rectWall = screen(canvas, world, {15508, 5000}).toPoint();
    bool opaqueRect = false;
    for (int x = -2; x <= 2; ++x)
        opaqueRect = opaqueRect || qGray(walls.pixel(rectWall + QPoint(x, 0))) < 160;
    check(opaqueRect, "rectangular wall also remains opaque and contrasting");
    check(world.scene() == physicsBeforeRender, "visible minimum wall width never changes physical geometry");

    // Region visibility is a view option; hidden regions are not pickable and
    // retain the exact task geometry when shown or hidden again.
    auto regionScene = motorFreeScene;
    regionScene["items"] = QJsonArray{QJsonObject{
        {"type", "zone"}, {"x", 1200}, {"y", 700}, {"width", 300}, {"height", 200}, {"name", "Finish"}}};
    check(world.loadScene(regionScene), "hidden region fixture loads");
    canvas.clearHistory();
    canvas.fitToView();
    canvas.setShowRegions(false);
    const auto regionBefore = world.scene();
    const QImage hiddenRegion = canvas.grab().toImage();
    const QPointF regionCenter = screen(canvas, world, {1350, 800});
    mouse(canvas, QEvent::MouseButtonPress, regionCenter, Qt::LeftButton, Qt::LeftButton);
    mouse(canvas, QEvent::MouseButtonRelease, regionCenter, Qt::LeftButton, Qt::NoButton);
    check(canvas.selectedItemIndex() == -1, "hidden task regions cannot intercept field selection");
    canvas.setShowRegions(true);
    check(canvas.grab().toImage() != hiddenRegion, "regions become visible only when explicitly enabled");
    mouse(canvas, QEvent::MouseButtonPress, regionCenter, Qt::LeftButton, Qt::LeftButton);
    mouse(canvas, QEvent::MouseButtonRelease, regionCenter, Qt::LeftButton, Qt::NoButton);
    check(canvas.selectedItemIndex() == 0, "visible region can be selected for editing");
    canvas.setShowRegions(false);
    check(canvas.selectedItemIndex() == -1 && canvas.grab().toImage() == hiddenRegion,
          "hiding regions clears their handles and selection overlay");
    check(world.scene() == regionBefore, "region visibility never removes task checks");

    // A distant mounted device leaves the intervening floor completely clear.
    auto cableFreeScene = studio::World::defaultScene("empty");
    auto cableFreeRobot = cableFreeScene["robots"].toArray().first().toObject();
    cableFreeRobot["sensors"] =
        QJsonArray{QJsonObject{{"port", 1}, {"type", "color"}, {"x", 600}, {"y", 0}, {"angle", 0}}};
    cableFreeScene["robots"] = QJsonArray{cableFreeRobot};
    check(world.loadScene(cableFreeScene), "cable-free rendering fixture loads");
    canvas.clearHistory();
    canvas.setGrid(false);
    canvas.setSelectedRobot(0);
    canvas.installSensor(0, 1, "color");
    const QImage cableFree = canvas.grab().toImage();
    const QPoint gap =
        screen(canvas, world, {cableFreeRobot["x"].toDouble() + 350, cableFreeRobot["y"].toDouble()})
            .toPoint();
    check(qGray(cableFree.pixel(gap)) > 245, "no cable is drawn between sensor and robot");
    cableFreeRobot["sensorNames"] = QJsonObject{{"1", "COLOR_FRONT"}};
    cableFreeScene["robots"] = QJsonArray{cableFreeRobot};
    check(world.loadScene(cableFreeScene), "named port fixture loads");
    canvas.installSensor(0, 1, "color");
    check(world.robotConfig(0)["sensors"].toArray()[0].toObject()["name"].toString() == "COLOR_FRONT",
          "installing or replacing a sensor keeps its configured port alias");
    check(canvas.grab().toImage() != cableFree,
          "configured sensor name is visibly labeled together with physical port");

    const auto beforeSensorProperties = world.scene();
    const auto beforeSensor = world.robotConfig(0)["sensors"].toArray()[0].toObject();
    canvas.applySensorSettings(
        0, 1,
        {{"mode", "ambient"}, {"heightModules", 5}, {"direction", "forward"}, {"x", 123}, {"angle", 99}});
    const auto editedSensor = world.robotConfig(0)["sensors"].toArray()[0].toObject();
    check(editedSensor["mode"].toString() == "ambient" && editedSensor["heightModules"].toInt() == 5 &&
              editedSensor["direction"].toString() == "forward" &&
              editedSensor.value("x") == beforeSensor.value("x") &&
              editedSensor.value("angle") == beforeSensor.value("angle"),
          "sensor properties change only its own configuration and retain its mounting pose");
    canvas.undo();
    check(world.scene() == beforeSensorProperties,
          "sensor property dialog edits undo as one exact scene edit");
    int settingsRequests = 0;
    QObject::connect(&canvas, &studio::Canvas::sensorSettingsRequested, &canvas,
                     [&](int id, int port, const QPoint &) {
                         if (id == 0 && port == 1)
                             ++settingsRequests;
                     });
    const auto sensorClick =
        screen(canvas, world, {cableFreeRobot["x"].toDouble() + 600, cableFreeRobot["y"].toDouble()});
    mouse(canvas, QEvent::MouseButtonPress, sensorClick, Qt::LeftButton, Qt::LeftButton);
    mouse(canvas, QEvent::MouseButtonRelease, sensorClick, Qt::LeftButton, Qt::NoButton);
    check(settingsRequests == 1, "clicking a field sensor requests its own reusable settings editor");
    drag(canvas, sensorClick, sensorClick + QPointF(20, 0));
    check(settingsRequests == 1, "dragging a sensor never opens its settings editor");
    canvas.undo();

    // Supplied sprites use the same physical, 8 mm module geometry for drawing
    // and picking. Keeping a sensor away from the brick makes its pixels auditable.
    auto spriteScene = studio::World::defaultScene("empty");
    spriteScene["width"] = 600;
    spriteScene["height"] = 400;
    auto spriteRobot = spriteScene["robots"].toArray()[0].toObject();
    spriteRobot["x"] = 100;
    spriteRobot["y"] = 200;
    spriteRobot["sensors"] = QJsonArray{QJsonObject{{"port", 1},
                                                    {"type", "color"},
                                                    {"x", 260},
                                                    {"y", 0},
                                                    {"angle", 0},
                                                    {"mode", "ambient"},
                                                    {"direction", "down"},
                                                    {"heightModules", 1}}};
    spriteScene["robots"] = QJsonArray{spriteRobot};
    check(world.loadScene(spriteScene), "supplied sensor sprite fixture loads");
    canvas.clearHistory();
    canvas.fitToView();
    canvas.setGrid(false);
    canvas.setTool("select");
    const QImage downSprite = canvas.grab().toImage();
    auto spriteSensor = spriteRobot["sensors"].toArray()[0].toObject();
    const auto colorBody = studio::SensorGeometry::bodyRect(spriteSensor);
    check(std::abs(colorBody.width() - 31.25) < 1e-10 && colorBody.height() == 24,
          "downward color sensor uses its measured 24 by 31.25 mm face and connector footprint");
    canvas.applySensorSettings(0, 1, {{"direction", "forward"}});
    const QImage forwardSprite = canvas.grab().toImage();
    check(downSprite != forwardSprite, "down and forward color mounts use different supplied sensor artwork");
    const auto litPixels = [&](const QImage &render, int channel) {
        int count = 0;
        const auto from = screen(canvas, world, {308, 148}).toPoint();
        const auto to = screen(canvas, world, {412, 252}).toPoint();
        const auto bodyTopLeft = screen(canvas, world, {342, 190});
        const auto bodyBottomRight = screen(canvas, world, {370, 210});
        const QRectF excluded(bodyTopLeft, bodyBottomRight);
        for (int y = from.y(); y <= to.y(); ++y)
            for (int x = from.x(); x <= to.x(); ++x) {
                if (excluded.contains(QPointF(x, y)))
                    continue;
                const auto c = render.pixelColor(x, y);
                const int channels[] = {c.red(), c.green(), c.blue()};
                if (channels[channel] > channels[(channel + 1) % 3] + 3 &&
                    channels[channel] > channels[(channel + 2) % 3] + 3)
                    ++count;
            }
        return count;
    };
    canvas.applySensorSettings(0, 1, {{"direction", "down"}, {"mode", "ambient"}, {"heightModules", 5}});
    const auto ambientLight = canvas.grab().toImage();
    canvas.applySensorSettings(0, 1, {{"mode", "reflected"}, {"heightModules", 1}});
    const auto lowLight = canvas.grab().toImage();
    canvas.applySensorSettings(0, 1, {{"heightModules", 5}});
    const auto highLight = canvas.grab().toImage();
    check(litPixels(highLight, 0) > litPixels(ambientLight, 0) + 20,
          "reflected color mode visibly illuminates the floor red while ambient does not");
    check(litPixels(highLight, 0) > litPixels(lowLight, 0) + 20,
          "five-module sensor height visibly widens the floor illumination footprint");
    canvas.applySensorSettings(0, 1, {{"mode", "rgbRaw"}});
    const auto rgbLight = canvas.grab().toImage();
    check(litPixels(rgbLight, 0) > 10 && litPixels(rgbLight, 1) > 10 && litPixels(rgbLight, 2) > 10,
          "raw RGB mode visibly lights separate red green and blue sampling spots");
    canvas.applySensorSettings(0, 1, {{"type", "ultrasonic"}, {"mode", "distanceCm"}});
    const auto ultrasound = world.robotConfig(0)["sensors"].toArray()[0].toObject();
    check(studio::SensorGeometry::bodyRect(ultrasound) == QRectF(-47.2, -27.65, 47.2, 55.3),
          "ultrasound sprite keeps its measured 47.2 by 55.3 mm footprint");
    const QPointF usEdge = screen(canvas, world, {360, 222});
    mouse(canvas, QEvent::MouseButtonPress, usEdge, Qt::LeftButton, Qt::LeftButton);
    mouse(canvas, QEvent::MouseButtonRelease, usEdge, Qt::LeftButton, Qt::NoButton);
    check(canvas.selectedSensorPort() == 1, "wide ultrasound casing is selectable at its physical edge");
    {
        QStringList actions;
        QTimer::singleShot(0, [&] {
            if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                for (auto *action : menu->actions())
                    actions.append(action->text());
                menu->close();
            }
        });
        mouse(canvas, QEvent::MouseButtonPress, usEdge, Qt::RightButton, Qt::RightButton);
        mouse(canvas, QEvent::MouseButtonRelease, usEdge, Qt::RightButton, Qt::NoButton);
        QContextMenuEvent menu(QContextMenuEvent::Mouse, usEdge.toPoint(),
                               canvas.mapToGlobal(usEdge.toPoint()));
        QApplication::sendEvent(&canvas, &menu);
        check(actions.contains(QStringLiteral("Настройки датчика…")),
              "sensor context menu retains the relevant device actions");
        check(std::none_of(actions.cbegin(), actions.cend(),
                           [](const QString &text) {
                               return text.startsWith("Повернуть на") || text.startsWith("Вписать поле") ||
                                      text.startsWith("Отменить") || text.startsWith("Вернуть");
                           }),
              "context menu omits the four redundant global actions");
    }

    {
        auto shifted = studio::World::defaultScene("empty");
        shifted["fieldOriginX"] = 800;
        shifted["fieldOriginY"] = 1800;
        shifted["width"] = 800;
        shifted["height"] = 600;
        shifted["backgroundColor"] = "#ffffff";
        shifted["items"] = QJsonArray{};
        auto robot = shifted["robots"].toArray()[0].toObject();
        robot["x"] = 1000;
        robot["y"] = 2100;
        robot["sensors"] = QJsonArray{QJsonObject{{"type", "color"}, {"port", 1}, {"x", 110}, {"y", -30}}};
        robot["mechanism"] = QJsonObject{{"type", "kicker"},
                                         {"port", "A"},
                                         {"x", 150},
                                         {"y", 30},
                                         {"angle", 0},
                                         {"initialAngle", 17},
                                         {"lengthPreset", "short"}};
        shifted["robots"] = QJsonArray{robot};
        QString error;
        check(world.loadScene(shifted, &error), "shifted compact field loads without relocating its objects");
        robot = world.robotConfig(0);
        canvas.clearHistory();
        canvas.fitToView();
        canvas.setGrid(false);
        app.processEvents();
        const auto fieldImage = canvas.grab().toImage();
        check(qGray(fieldImage.pixel(screen(canvas, world, {810, 1810}).toPoint())) > 250,
              "white field painting follows its nonzero physical origin");
        check(QLineF(screen(canvas, world, {1200, 2100}), QPointF(canvas.width() / 2., canvas.height() / 2.))
                      .length() < 1e-8,
              "nonzero field origins are centered in the available viewport");
        canvas.selectSensor(0, 1);
        check(canvas.selectedRobot() == 0 && canvas.selectedSensorPort() == 1,
              "the right sensor picker selects the same device on the canvas");
        auto resized = world.robotConfig(0);
        resized["bodyLength"] = 140;
        canvas.applyRobotConfiguration(0, resized);
        check(world.robotConfig(0)["bodyLength"].toDouble() == 140,
              "right-panel robot configuration commits to the scene");
        canvas.undo();
        check(world.robotConfig(0) == robot, "robot configuration changes participate in canvas undo");
        canvas.redo();
        check(world.robotConfig(0) == resized, "robot configuration changes participate in canvas redo");
        canvas.undo();
        canvas.selectSensor(0, 1);
        canvas.setRunning(true);
        canvas.applyRobotConfiguration(0, resized);
        check(world.robotConfig(0) == robot, "right-panel robot configuration is locked during a run");
        canvas.setRunning(false);
        const QPointF beamPoint(1150 + 25 * std::cos(qDegreesToRadians(17.)),
                                2130 + 25 * std::sin(qDegreesToRadians(17.)));
        drag(canvas, screen(canvas, world, beamPoint), screen(canvas, world, beamPoint + QPointF(18, -24)));
        const auto moved = world.robotConfig(0)["mechanism"].toObject();
        check(canvas.selectedSensorPort() == -2 && std::abs(moved["x"].toDouble() - 168) < .01 &&
                  std::abs(moved["y"].toDouble() - 6) < .01,
              "a LEGO mechanism can be selected at its real arm and dragged along both mounting axes");
        canvas.rotateSelection(45);
        const auto rotated = world.robotConfig(0)["mechanism"].toObject();
        check(rotated["angle"].toDouble() == 45 && rotated["initialAngle"].toDouble() == 17,
              "mechanism mount rotation is independent from its initial motor shaft angle");
        canvas.undo();
        canvas.undo();
        check(world.robotConfig(0) == robot, "mechanism mount edits restore exactly through undo");
        drag(canvas, screen(canvas, world, {1000, 2100}), screen(canvas, world, {700, 1700}));
        check(world.robotConfig(0)["x"].toDouble() == 800 && world.robotConfig(0)["y"].toDouble() == 1800,
              "robot dragging clamps to the compact field origin rather than absolute zero");
        canvas.undo();
        canvas.setGrid(true);
    }

    {
        auto presetScene = studio::World::defaultScene("empty");
        auto robot = studio::LegoModelData::nxtGeometryDefaults();
        robot["id"] = 0; robot["x"] = 700; robot["y"] = 500; robot["sensors"] = QJsonArray{};
        robot["mechanism"] = QJsonObject{{"type", "fixed"}, {"shape", "small"},
                                         {"artworkPreset", "static-claw-v1"}};
        presetScene["robots"] = QJsonArray{robot};
        check(world.loadScene(presetScene), "Static artwork preset loads on a chassis with an offset axle");
        robot = world.robotConfig(0);
        canvas.clearHistory(); canvas.fitToView(); canvas.setTool("select");
        const double mount = robot["bodyOffsetX"].toDouble() + robot["bodyLength"].toDouble() / 2;
        const QPointF start(700 + mount, 500);
        drag(canvas, screen(canvas, world, start), screen(canvas, world, start + QPointF(25, -15)));
        auto moved = world.robotConfig(0)["mechanism"].toObject();
        check(canvas.selectedSensorPort() == -2 && std::abs(moved["x"].toDouble() - mount - 25) < .01 &&
                  std::abs(moved["y"].toDouble() + 15) < .01,
              "Static claw mouse drag preserves the artwork mount on a chassis with an offset axle");
        const QPointF center = screen(canvas, world, start + QPointF(25, -15));
        const QPointF handle = canvas.rotationHandlePosition(), vector = handle - center;
        const double a = qDegreesToRadians(60.);
        const QPointF finish = center + QPointF(vector.x() * std::cos(a) - vector.y() * std::sin(a),
                                                vector.x() * std::sin(a) + vector.y() * std::cos(a));
        drag(canvas, handle, finish);
        moved = world.robotConfig(0)["mechanism"].toObject();
        check(std::abs(moved["angle"].toDouble() - 60) < .1 && moved["artworkPreset"] == "static-claw-v1",
              "The on-field arrow rotates a static claw without numerical mount controls");
        canvas.undo(); canvas.undo();
        check(world.robotConfig(0) == robot, "Static preset mount gestures restore exactly through undo");
    }
    {
        check(world.loadScene(studio::World::defaultScene("empty")), "Mechanism settings fixture loads");
        canvas.setSelectedRobot(0); canvas.clearHistory();
        studio::RobotSettingsPanel settings(&world, &canvas);
        settings.resize(330, 1100); settings.show(); app.processEvents();
        auto *type = settings.findChild<QComboBox *>("robotMechanismType");
        auto *shape = settings.findChild<QComboBox *>("robotClawShape");
        auto *port = settings.findChild<QComboBox *>("robotMechanismPort");
        auto *length = settings.findChild<QComboBox *>("robotKickerLength");
        auto number = [&](const QString &key) {
            return settings.findChild<QDoubleSpinBox *>("robotSetting_" + key);
        };
        check(type && shape && port && length && type->findData("gripper") >= 0 && shape->count() == 4,
              "Mechanisms expose four supplied static claws, a driven gripper and a kicker");
        for (const auto &key : {"mechanismX", "mechanismY", "mountAngle", "jawWidth", "maxOpening", "ratio"})
            check(number(key)->isHidden(), "Numerical claw geometry and mount controls are hidden");
        type->setCurrentIndex(type->findData("fixed"));
        for (const auto &name : {"small", "large", "narrow", "straight"}) {
            shape->setCurrentIndex(shape->findData(name));
            const auto configured = world.robotConfig(0);
            const auto mech = configured["mechanism"].toObject();
            check(mech["shape"] == name && studio::RobotGeometry::usesStaticClawArtwork(configured),
                  "Every selectable static claw installs its registered supplied artwork and contact shape");
            check(!mech.contains("width") && !mech.contains("ratio") && port->isHidden() &&
                      length->isHidden() && number("initialAngle")->isHidden(),
                  "A newly installed static claw has no numerical geometry controls or active motor settings");
        }
        type->setCurrentIndex(type->findData("kicker"));
        check(!port->isHidden() && !length->isHidden() && !number("initialAngle")->isHidden(),
              "Kicker retains its motor assignment, length and initial shaft angle");
        port->setCurrentIndex(port->findData("D"));
        length->setCurrentIndex(length->findData("long"));
        number("initialAngle")->setValue(33);
        QMetaObject::invokeMethod(number("initialAngle"), "editingFinished", Qt::DirectConnection);
        auto mech = world.robotConfig(0)["mechanism"].toObject();
        check(mech["type"] == "kicker" && mech["port"] == "D" && mech["lengthPreset"] == "long" &&
                  mech["initialAngle"] == 33,
              "Kicker's remaining controls continue to edit the functional mechanism");
        for (const QString &oldType : {QString("fixed"), QString("gripper"), QString("kicker")}) {
            auto legacy = world.robotConfig(0);
            QJsonObject original{{"type", oldType}, {"port", "A"}, {"x", 93}, {"y", -17}, {"angle", 21},
                                  {"width", 74}, {"length", 123}, {"ratio", 2.4}, {"initialAngle", 12},
                                  {"maxOpening", 109}, {"shape", "extraLarge"}};
            if (oldType == "fixed") original["polygons"] = QJsonArray{QJsonArray{
                QJsonArray{0, -20}, QJsonArray{100, -20}, QJsonArray{100, 20}, QJsonArray{0, 20}}};
            if (oldType == "gripper") original["jawPoints"] = QJsonArray{QJsonArray{0, 0}, QJsonArray{97, 8}};
            if (oldType == "kicker") original["points"] = QJsonArray{QJsonArray{0, 0}, QJsonArray{113, 14}};
            legacy["mechanism"] = original;
            canvas.applyRobotConfiguration(0, legacy); settings.refresh();
            number("bodyLength")->setValue(number("bodyLength")->value() + 1);
            QMetaObject::invokeMethod(number("bodyLength"), "editingFinished", Qt::DirectConnection);
            check(world.robotConfig(0)["mechanism"].toObject() == original,
                  "Editing another robot setting preserves every imported mechanism geometry and mounting field");
            if (oldType == "gripper") {
                const int index = type->findData("gripper");
                check(index >= 0 && (type->model()->flags(type->model()->index(index, 0)) & Qt::ItemIsEnabled),
                      "A driven gripper remains available as an enabled mechanism choice");
            }
        }
    }
    {
        auto scene = studio::World::defaultScene("empty");
        auto robot = studio::ZMRobotData::defaults("E6", "e6-standard", 0);
        robot["x"] = 500; robot["y"] = 500;
        scene["robots"] = QJsonArray{robot};
        check(world.loadScene(scene), "Native popup regression starts with a ZMROBO robot");
        const auto initialConfiguration = world.robotConfig(0);
        check(!initialConfiguration.contains("cells") || initialConfiguration["cells"].isObject(),
              "Reading unconfigured ZMROBO memory does not poison editable configuration with JSON null");
        check(canvas.applyRobotConfiguration(0, initialConfiguration),
              "Runtime robot configuration can be applied back to the scene without memory validation failure");
        canvas.setSelectedRobot(0); canvas.clearHistory();
        studio::RobotSettingsPanel settings(&world, &canvas);
        settings.resize(440, 1500); settings.show(); pump();
        QObject::connect(&settings, &studio::RobotSettingsPanel::errorOccurred, &settings,
                         [](const QString &text) { qWarning() << "Settings error" << text; });
        QObject::connect(&canvas, &studio::Canvas::statusMessage, &settings,
                         [](const QString &text) { qWarning() << "Canvas status" << text; });
        // MainWindow refreshes this panel synchronously from sceneChanged;
        // background inspector refreshes may also arrive while a popup is open.
        const auto connection = QObject::connect(&world, &studio::World::sceneChanged, &settings,
                                                  [&] { settings.setRobotId(0); });
        QTimer monitor;
        monitor.setInterval(5);
        QObject::connect(&monitor, &QTimer::timeout, &settings, [&] { settings.setRobotId(0); });
        monitor.start();
        auto *controller = settings.findChild<QComboBox *>("robotController");
        auto *model = settings.findChild<QComboBox *>("robotChassis");
        auto *motor = settings.findChild<QComboBox *>("robotMotorProfile");
        auto *type = settings.findChild<QComboBox *>("robotMechanismType");
        auto *shape = settings.findChild<QComboBox *>("robotClawShape");
        auto *port = settings.findChild<QComboBox *>("robotMechanismPort");
        int destructiveResets = 0;
        QObject::connect(controller->model(), &QAbstractItemModel::rowsRemoved, &settings,
                         [&](const QModelIndex &, int, int) { ++destructiveResets; });
        check(controller->findData("H") < 0 && controller->count() == 3,
              "Controller chooser offers exactly E6, M6 and E7 without the removed H-RCU");
        choosePopup(controller, "M6");
        check(world.robotConfig(0)["controller"] == "M6" && destructiveResets == 0,
              "Controller activation applies immediately without rebuilding its active popup model");
        choosePopup(controller, "E7");
        check(world.robotConfig(0)["controller"] == "E7", "E7 controller selection updates the real robot");
        choosePopup(controller, "E6");
        choosePopup(motor, "sport");
        check(world.robotConfig(0)["motorType"] == "sport" && world.robotConfig(0)["chassis"] == "e6-sport",
              "Sports motor choice updates both actual motor profile and matching robot artwork");
        choosePopup(model, "m6");
        check(world.robotConfig(0)["chassis"] == "m6", "Robot model changes survive native popup completion");
        auto *bodyLength = settings.findChild<QDoubleSpinBox *>("robotSetting_bodyLength");
        const auto previousLength = world.robotConfig(0)["bodyLength"].toDouble();
        bodyLength->setFocus();
        QKeyEvent upPress(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
        QKeyEvent upRelease(QEvent::KeyRelease, Qt::Key_Up, Qt::NoModifier);
        QApplication::sendEvent(bodyLength, &upPress); QApplication::sendEvent(bodyLength, &upRelease);
        pump();
        check(world.robotConfig(0)["bodyLength"].toDouble() > previousLength,
              "Numeric arrow edits apply to the actual robot immediately without leaving the field");
        choosePopup(type, "fixed");
        choosePopup(shape, "large");
        check(studio::RobotGeometry::usesStaticClawArtwork(world.robotConfig(0)) &&
                  world.robotConfig(0)["mechanism"].toObject()["shape"] == "large",
              "Static mechanism is installed through its real mouse popup on the chosen robot");
        choosePopup(type, "gripper");
        check(!port->isHidden() && world.robotConfig(0)["mechanism"].toObject()["type"] == "gripper" &&
                  !studio::RobotGeometry::mechanismParts(world.robotConfig(0), 0).isEmpty(),
              "Restored driven gripper appears with physical geometry and an available motor assignment");
        choosePopup(port, "D");
        check(world.robotConfig(0)["mechanism"].toObject()["port"] == "D",
              "Driven gripper motor assignment is applied from its native popup");
        const auto configured = world.scene();
        QString motorError; world.zmCommand(0, "motor", QJsonArray{4, 30}, &motorError);
        check(motorError.isEmpty(), "New ZMROBO gripper accepts its assigned motor command");
        world.step(.2);
        check(world.snapshot(0)["mechanismAngle"].toDouble() != 0,
              "Restored gripper actually moves through the simulated motor");
        world.stopAll();
        check(world.loadScene(configured), "Changed robot and gripper reopen from their saved scene data");
        canvas.undo();
        check(world.robotConfig(0)["mechanism"].toObject()["port"] != "D",
              "A robot setting changed by mouse participates in undo");
        canvas.redo();
        check(world.robotConfig(0)["mechanism"].toObject()["port"] == "D",
              "Redo restores the configured driven mechanism");
        monitor.stop(); QObject::disconnect(connection);
    }
    {
        auto shared = studio::World::defaultScene("empty");
        shared["width"] = 1800;
        shared["height"] = 1000;
        shared["fieldOriginX"] = 0;
        shared["fieldOriginY"] = 0;
        shared["items"] = QJsonArray{};
        QJsonArray robots;
        auto ev3 = shared["robots"].toArray()[0].toObject();
        ev3["x"] = 250; ev3["y"] = 230; ev3["sensors"] = QJsonArray{};
        ev3["name"] = "EV3";
        ev3["mechanism"] = QJsonObject{{"type", "kicker"}, {"port", "A"}, {"x", 75},
                                         {"lengthPreset", "extraLong"}, {"initialAngle", 0}};
        robots.append(ev3);
        auto nxt = studio::LegoModelData::nxtGeometryDefaults();
        nxt["id"] = 1; nxt["name"] = "NXT"; nxt["x"] = 700; nxt["y"] = 230; nxt["sensors"] = QJsonArray{};
        robots.append(nxt);
        auto spike = studio::LegoModelData::spikeGeometryDefaults();
        spike["id"] = 2; spike["name"] = "SPIKE"; spike["x"] = 1150; spike["y"] = 230;
        spike["sensors"] = QJsonArray{QJsonObject{{"port", 6}, {"type", "color"}, {"x", 75},
                                                    {"heightModules", 2}, {"direction", "down"}}};
        robots.append(spike);
        int id = 3;
        for (const auto &chassis : {"e6-standard", "e6-sport", "m6", "car"}) {
            auto robot = studio::ZMRobotData::defaults(id == 3 ? "E7" : "E6", chassis, id);
            robot["x"] = 250 + (id - 3) * 400; robot["y"] = 680;
            robot["name"] = QString("ZMROBO %1").arg(chassis);
            if (id == 3) {
                const QJsonObject settings{{"lineColors", QJsonArray{1,2,3,4,5,6,7}}};
                const QJsonObject line{{"type", "line"}, {"port", 8}, {"x", 120},
                                       {"heightModules", 2}, {"settings", settings}};
                robot["sensors"] = QJsonArray{line};
            }
            robots.append(robot); ++id;
        }
        shared["robots"] = robots;
        QString error;
        check(world.loadScene(shared, &error), "EV3, NXT, SPIKE and all four ZMROBO chassis share one native field");
        canvas.resize(1500, 900);
        canvas.fitToView(); canvas.setGrid(false); app.processEvents();
        const auto mixed = canvas.grab().toImage();
        check(!mixed.isNull(), "Mixed-controller artwork renders on the shared field");
        if (!qEnvironmentVariable("ROBOMOST_RENDER_REGISTRATION").isEmpty())
            mixed.save(qEnvironmentVariable("ROBOMOST_RENDER_REGISTRATION"));
        canvas.selectSensor(3, 8);
        check(canvas.selectedRobot() == 3 && canvas.selectedSensorPort() == 8,
              "An E7 sensor on port eight is selectable on the common canvas");
        canvas.applySensorSettings(3, 8, QJsonObject{{"heightModules", 3}});
        check(world.robotConfig(3)["sensors"].toArray()[0].toObject()["heightModules"] == 3,
              "A high-numbered ZMROBO port accepts its own sensor settings");
        canvas.undo();
        check(world.robotConfig(3)["sensors"].toArray()[0].toObject()["heightModules"] == 2,
              "High-numbered sensor settings participate in field undo");
        const auto before = world.scene();
        canvas.installSensor(3, 8, "nxt_color");
        check(world.scene() == before, "ZMROBO refuses an incompatible LEGO sensor from another constructor");
        canvas.selectSensor(2, 6);
        check(canvas.selectedRobot() == 2 && canvas.selectedSensorPort() == 6,
              "SPIKE port F selects its own sensor instead of a four-port EV3 limit");
        canvas.setGrid(true);
    }

    int fields = 0;
    if (argc > 1) {
        QDir directory(QString::fromLocal8Bit(argv[1]));
        for (const auto &name : directory.entryList({"*.json"}, QDir::Files)) {
            QFile file(directory.filePath(name));
            check(file.open(QIODevice::ReadOnly), "catalog field opens");
            const auto data = QJsonDocument::fromJson(file.readAll()).object();
            if (!data.contains("width"))
                continue;
            QString error;
            check(world.loadScene(data, &error),
                  qPrintable(QStringLiteral("catalog loads: %1 %2").arg(name, error)));
            canvas.fitToView();
            app.processEvents();
            check(!canvas.grab().isNull(), "catalog field renders");
            ++fields;
        }
    }
    qInfo() << checks << "canvas checks passed;" << fields << "catalog configurations rendered";
}
