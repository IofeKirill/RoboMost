#include "sim/World.h"
#include "device/SensorGeometry.h"
#include "TestDiagnostics.h"
#include <QGuiApplication>
#include <cmath>
#include <functional>
#include <iostream>

namespace {
void testOptics(studio::World &world, const std::function<void(bool, const char *)> &check) {
    using namespace studio;
    QString error;
    const auto call = [&](const QString &op, const QStringList &args) {
        const auto result = world.command(0, op, args, &error);
        check(error.isEmpty(), qPrintable(error));
        return result;
    };
    const auto fixture = [](const QJsonArray &sensors, const QJsonArray &items = QJsonArray(),
                            const QString &background = QString("#ffffff")) {
        auto field = World::defaultScene("empty");
        field["backgroundColor"] = background;
        auto robot = field.value("robots").toArray().at(0).toObject();
        robot["x"] = 400;
        robot["y"] = 500;
        robot["sensors"] = sensors;
        field["robots"] = QJsonArray{robot};
        field["items"] = items;
        return field;
    };
    const auto values = [&]() { return world.snapshot().value("sensorValues").toObject(); };
    const auto optical = [&](int p) {
        return values().value(QString::number(p)).toObject().value("optical").toObject();
    };
    const auto rgb = [&](int p) {
        const auto parts = call("color_rgb", {QString::number(p)}).toString().split(',');
        return QJsonArray{parts.value(0).toInt(), parts.value(1).toInt(), parts.value(2).toInt()};
    };
    QJsonObject color{{"port", 1}, {"type", "color"},     {"x", 0},
                      {"y", 0},    {"direction", "down"}, {"heightModules", 1}};
    check(std::abs(SensorGeometry::bodyRect(color).width() - 31.25) < 1e-10 &&
              SensorGeometry::bodyRect(color).height() == 24,
          "Downward colour sensor uses the measured front face with its connector tab");
    const auto size = SensorGeometry::physicalSize(color);
    check(size.widthMm == 24 && size.caseHeightMm == 21.65 && size.totalHeightMm == 31.25 &&
              size.lengthMm == 39.5,
          "Measured three-dimensional case sizes remain separate from the down-facing projection");
    check(SensorGeometry::bodyRect(QJsonObject{{"type", "color"}, {"direction", "forward"}}) ==
              QRectF(-39.5, -12, 39.5, 24),
          "Forward colour sensor uses its measured length, not its case height");
    check(!SensorGeometry::bodyPath(color).contains(QPointF(-18, 10)) &&
              SensorGeometry::bodyPath(color).contains(QPointF(-18, 0)),
          "The connector tab has real width and leaves the adjacent corners empty");
    check(SensorGeometry::bodyRect(QJsonObject{{"type", "ultrasonic"}}) == QRectF(-47.2, -27.65, 47.2, 55.3),
          "Ultrasonic footprint uses the measured 47.2 by 55.3 millimetres");
    check(SensorGeometry::bodyRect(QJsonObject{{"type", "touch"}}) == QRectF(-39.5, -12, 39.5, 24),
          "Touch sensor uses the common measured longitudinal footprint");
    check(SensorGeometry::bodyRect(QJsonObject{{"type", "ir"}}) == QRectF(-47.2, -27.65, 47.2, 55.3),
          "Infrared distance sensor uses the distance case footprint");
    check(SensorGeometry::bodyRect(QJsonObject{{"type", "gyro"}}) == QRectF(-19.75, -12, 39.5, 24),
          "Gyro uses the common measured case length and width");
    check(SensorGeometry::sensingOrigin(QJsonObject{{"type", "touch"}}) == QPointF(0, 0),
          "Touch contact is anchored at the front plunger rather than behind the measured case");
    for (int h = 1; h <= 5; ++h) {
        color["heightModules"] = h;
        check(world.loadScene(fixture(QJsonArray{color}), &error), "Load each optical mounting height");
        const double gain = (6 - h) / 5.;
        check(std::abs(call("color_reflected", {"1"}).toDouble() - gain * 100) < .01,
              "White reflected signal attenuates by twenty percent per mounting module");
        check(rgb(1).at(0).toInt() == int(std::round(255 * gain)) * 4,
              "RGB sensitivity attenuates on the nominal EV3 raw scale");
        check(optical(1).value("footprintRadius").toDouble() == h * 8 &&
                  optical(1).value("heightMm").toDouble() == h * 8,
              "Optical snapshot and physical height use the same eight-millimetre modules");
        check(std::abs(optical(1).value("illuminationFactor").toDouble() - gain) < 1e-12,
              "Drawn illumination uses the actual modeled sensitivity");
    }
    color["heightModules"] = 0;
    check(!world.loadScene(fixture(QJsonArray{color}), &error), "Reject a zero module mounting height");
    color["heightModules"] = 2.5;
    check(!world.loadScene(fixture(QJsonArray{color}), &error), "Reject a fractional mounting height");
    color["heightModules"] = 1;
    const QJsonArray thinLine{QJsonObject{{"type", "line"},
                                          {"x", 400},
                                          {"y", 0},
                                          {"x2", 400},
                                          {"y2", 1600},
                                          {"strokeWidth", 8},
                                          {"color", "#000000"}}};
    check(world.loadScene(fixture(QJsonArray{color}, thinLine), &error),
          "Load a narrow line under the optic");
    const double closeMean = rgb(1).at(0).toDouble();
    color["heightModules"] = 5;
    check(world.loadScene(fixture(QJsonArray{color}, thinLine), &error),
          "Raise the optic above the narrow line");
    check(rgb(1).at(0).toDouble() / .2 > closeMean + 100,
          "A larger circular footprint mixes the surrounding white floor into a narrow black line");

    color["heightModules"] = 1;
    color["direction"] = "forward";
    color["x"] = 100;
    const auto wall = [](double normalAngle, double centerX, const QString &ink = QString("#0000ff")) {
        const double a = normalAngle * 3.14159265358979323846 / 180;
        return QJsonObject{{"type", "wall"},
                           {"x", centerX + 1000 * std::sin(a)},
                           {"y", 500 - 1000 * std::cos(a)},
                           {"x2", centerX - 1000 * std::sin(a)},
                           {"y2", 500 + 1000 * std::cos(a)},
                           {"strokeWidth", 10},
                           {"color", ink}};
    };
    check(world.loadScene(fixture(QJsonArray{color}, QJsonArray{wall(0, 535)}, "#ff0000"), &error),
          "Load a blue wall in front of a color sensor above a red floor");
    const auto nearBlue = rgb(1);
    check(nearBlue.at(0).toInt() == 0 && nearBlue.at(2).toInt() > 800,
          "Forward color reads the object rather than the colored floor");
    check(std::abs(optical(1).value("distance").toDouble() - 30) < 1e-8,
          "Forward optical snapshot reports the actual nearest hit distance in millimetres");
    check(world.loadScene(fixture(QJsonArray{color}, QJsonArray{wall(0, 555)}), &error),
          "Move the blue object farther away");
    check(rgb(1).at(2).toInt() < nearBlue.at(2).toInt(), "Forward color loses signal with object distance");
    check(world.loadScene(fixture(QJsonArray{color}, QJsonArray{wall(45, 535)}), &error),
          "Read a blue object at an oblique angle");
    check(rgb(1).at(2).toInt() < nearBlue.at(2).toInt(), "Forward color loses signal at oblique incidence");
    check(world.loadScene(fixture(QJsonArray{color}, {}, "#ff0000"), &error), "Remove the forward object");
    check(rgb(1) == QJsonArray({0, 0, 0}) && call("color_id", {"1"}).toInt() == 0,
          "An empty forward view returns no color and never samples the floor");
    check(optical(1).value("illuminationFactor").toDouble() == 0,
          "Forward illumination has no returned signal when the object is absent");
    color["angle"] = 90;
    const QJsonObject overhead{{"type", "wall"}, {"x", 450},     {"y", 530},
                               {"width", 100},   {"height", 10}, {"color", "#00ff00"}};
    check(world.loadScene(fixture(QJsonArray{color}, QJsonArray{overhead}), &error),
          "Rotate the forward optic");
    check(rgb(1).at(1).toInt() > 800 && optical(1).value("heading").toDouble() == 90,
          "Sensing direction and drawn optical direction rotate together");

    QJsonObject sonar{{"port", 2}, {"type", "ultrasonic"}, {"x", 100}, {"y", 0}};
    QJsonObject ir{{"port", 3}, {"type", "ir"}, {"x", 100}, {"y", 0}};
    auto ranging = fixture(QJsonArray{sonar, ir}, QJsonArray{wall(0, 1000)});
    check(world.loadScene(ranging, &error), "Load perpendicular ultrasonic and infrared targets");
    check(std::abs(call("ultrasonic", {"2"}).toDouble() - 49.5) < 1e-8,
          "Perpendicular ultrasonic echo uses the real unscaled millimetre field");
    check(optical(2).value("beamHalfAngle").toDouble() == 15 &&
              optical(3).value("beamHalfAngle").toDouble() == 0,
          "Ultrasonic cone and infrared central ray have distinct geometry");
    check(optical(2).value("maxDistance").toDouble() == 2550 &&
              optical(3).value("maxDistance").toDouble() == 700,
          "Module conversion never rescales EV3 hardware range limits");
    {
        const QJsonArray nodes{QJsonArray{1000, 200}, QJsonArray{1100, 400},
                               QJsonArray{900, 600}, QJsonArray{1000, 800}};
        QJsonObject curved{{"type", "curvedWall"}, {"points", nodes},
                            {"strokeWidth", 20}, {"color", "#765432"}};
        auto curvedScene = fixture(QJsonArray{sonar, ir}, QJsonArray{curved});
        check(world.loadScene(curvedScene, &error), "Solid curved wall loads for both ranging sensors");
        check(call("ultrasonic", {"2"}).toDouble() > 20 &&
                  call("ultrasonic", {"2"}).toDouble() < 80,
              "Ultrasonic rays detect the solid cubic surface");
        const double thinDistance = optical(3)["distance"].toDouble();
        check(thinDistance > 450 && thinDistance < 500,
              "Infrared detects the near side of the curved wall rather than its centerline");
        curved["strokeWidth"] = 60;
        curvedScene["items"] = QJsonArray{curved};
        check(world.loadScene(curvedScene, &error), "Curved wall accepts edited thickness");
        const double thickDistance = optical(3)["distance"].toDouble();
        check(thinDistance - thickDistance > 18 && thinDistance - thickDistance < 24,
              "Infrared range follows the same edited curved wall thickness as the drawing");
        curved["type"] = "curve";
        curvedScene["items"] = QJsonArray{curved};
        check(world.loadScene(curvedScene, &error), "Ordinary cubic floor line still loads");
        const double floorLineRange = call("ultrasonic", {"2"}).toDouble();
        check(world.loadScene(fixture(QJsonArray{sonar, ir}), &error), "Empty ranging fixture loads");
        check(floorLineRange == call("ultrasonic", {"2"}).toDouble(),
              "An ordinary curved floor line leaves the empty-field ranging result unchanged");
    }
    ranging["items"] = QJsonArray{wall(45, 1000), wall(0, 1250)};
    check(world.loadScene(ranging, &error), "Load a forty-five degree wall with a target behind it");
    check(call("ultrasonic", {"2"}).toDouble() == 255,
          "Oblique opaque walls reject the ultrasonic echo without revealing a target behind them");
    check(std::abs(optical(3).value("distance").toDouble() - (500 - 5 * std::sqrt(2.))) < 1e-7,
          "Infrared still detects an oblique wall without an ultrasonic echo test");
    ranging["items"] = QJsonArray{wall(30, 1000)};
    check(world.loadScene(ranging, &error), "Load a thirty-degree wall in ideal mode");
    check(call("ultrasonic", {"2"}).toDouble() < 100, "One of the five ideal cone rays can return an echo");
    ranging["realistic"] = true;
    ranging["wear"] = 75;
    check(world.loadScene(ranging, &error), "Enable the stricter realistic echo threshold");
    check(call("ultrasonic", {"2"}).toDouble() == 255,
          "Realistic wear rejects a thirty-degree wall whose best ray is fifteen degrees from normal");
    const double tenDegrees = 10 * 3.14159265358979323846 / 180;
    const QJsonObject distantWall{{"type", "wall"},
                                  {"x", 2990 + 50 * std::sin(tenDegrees)},
                                  {"y", 500 - 50 * std::cos(tenDegrees)},
                                  {"x2", 2990 - 50 * std::sin(tenDegrees)},
                                  {"y2", 500 + 50 * std::cos(tenDegrees)},
                                  {"strokeWidth", 10}};
    auto farRanging = ranging;
    farRanging["width"] = 5000;
    farRanging["items"] = QJsonArray{distantWall};
    farRanging["realistic"] = false;
    check(world.loadScene(farRanging, &error), "Load a narrow target near the ultrasonic distance limit");
    check(call("ultrasonic", {"2"}).toDouble() < 250,
          "Ideal ultrasonic ray accepts a ten-degree target within the nominal maximum distance");
    farRanging["realistic"] = true;
    check(world.loadScene(farRanging, &error), "Enable range loss for the oblique distant target");
    check(call("ultrasonic", {"2"}).toDouble() == 255,
          "Realistic echo range is reduced by the square of the surface incidence cosine");
    ranging["realistic"] = false;
    const double ray15 = 15 * 3.14159265358979323846 / 180;
    ranging["items"] = QJsonArray{QJsonObject{{"type", "can"},
                                              {"x", 500 + 500 * std::cos(ray15)},
                                              {"y", 500 + 500 * std::sin(ray15)},
                                              {"radius", 10}}};
    check(world.loadScene(ranging, &error), "Place a small target on the outer ultrasonic beam");
    check(std::abs(call("ultrasonic", {"2"}).toDouble() - 49) < 1e-7,
          "The outer fifteen-degree ultrasonic ray detects a small off-axis target");
    check(call("ir_proximity", {"3"}).toDouble() == 100,
          "Infrared central ray does not inherit the ultrasonic cone");
    ranging["items"] = QJsonArray{wall(0, 515)};
    check(world.loadScene(ranging, &error), "Place an object in the ultrasonic blind zone");
    const double blind = call("ultrasonic", {"2"}).toDouble();
    check(blind >= 0 && blind <= 255 && call("ultrasonic", {"2"}).toDouble() == blind,
          "Blind-zone readings are bounded and stable for repeated API reads in one sample");
    world.step(.02);
    check(call("ultrasonic", {"2"}).toDouble() == blind, "Blind-zone sample persists for fifty milliseconds");
    world.step(.04);
    check(call("ultrasonic", {"2"}).toDouble() != blind, "Blind-zone sample changes with simulation time");

    const QJsonObject seeker{{"port", 4},
                             {"type", "irseeker"},
                             {"mode", "ac"},
                             {"settings", QJsonObject{{"simulationDirection", 6},
                                                      {"simulationStrengths", QJsonArray{1, 2, 3, 4, 5}}}}};
    check(world.loadScene(fixture(QJsonArray{seeker}), &error), "Load an explicitly simulated IR seeker");
    check(call("sensor_values", {"4"}).toString() == "6,1,2,3,4,5" &&
              values().value("4").toObject().value("simulationOnly").toBool(),
          "IR seeker exposes the configured direction and five strengths as simulation-only values");
    const QJsonObject compass{{"port", 4}, {"type", "compass"}, {"angle", -20}, {"mode", "heading"}};
    check(world.loadScene(fixture(QJsonArray{compass}), &error), "Load the planar compass model");
    check(call("sensor_values", {"4"}).toString() == "340",
          "Compass heading follows the mounted planar direction and wraps to zero through 359 degrees");

    auto sizeFixture = [&](double x, double angle) {
        sonar["x"] = x;
        sonar["angle"] = angle;
        auto field = fixture(QJsonArray{sonar});
        field["task"] = QJsonObject{{"kind", "finish"}};
        field["courseRules"] = QJsonObject{{"type", "finish"}, {"maxSize", 19}};
        return field;
    };
    check(world.loadScene(sizeFixture(70, 0), &error), "Load a sensor inside the allowed robot dimensions");
    check(!world.state().value("taskResult").toObject().value("failed").toBool(),
          "A mounted sensor inside the nineteen-centimetre gauge satisfies the size constraint");
    check(world.loadScene(sizeFixture(132, 0), &error), "Move the sensor beyond the size gauge");
    check(world.state().value("taskResult").toObject().value("failed").toBool(),
          "A protruding sensor case fails the robot size constraint");
    check(world.loadScene(sizeFixture(110, 0), &error), "Fit an unrotated sensor within the gauge");
    check(!world.state().value("taskResult").toObject().value("failed").toBool(),
          "The measured forward case fits within the nineteen-centimetre gauge");
    check(world.loadScene(sizeFixture(110, 90), &error), "Rotate the same sensor across the gauge");
    check(world.state().value("taskResult").toObject().value("failed").toBool(),
          "The rotated measured case width is included in the size constraint");

    const auto node = [](const QString &tag, const QJsonObject &attrs = QJsonObject(),
                         const QJsonArray &children = QJsonArray()) {
        return QJsonObject{{"tag", tag}, {"attrs", attrs}, {"children", children}};
    };
    sonar["x"] = 100;
    sonar["angle"] = 0;
    const QJsonObject fitZone{{"type", "zone"}, {"id", "fit"},  {"x", 385},
                              {"y", 460},       {"width", 155}, {"height", 35}};
    auto regionFixture = fixture(QJsonArray{sonar}, QJsonArray{fitZone});
    auto regionRobots = regionFixture.value("robots").toArray();
    auto regionRobot = regionRobots.at(0).toObject();
    regionRobot["bodyLength"] = 20;
    regionRobot["bodyWidth"] = 20;
    regionRobots[0] = regionRobot;
    regionFixture["robots"] = regionRobots;
    regionFixture["task"] = QJsonObject{
        {"kind", "custom"},
        {"nodes",
         QJsonArray{
             node("event", {{"id", "inside"}, {"settedUpInitially", true}},
                  QJsonArray{node("condition", {},
                                  QJsonArray{node("inside", {{"objectId", "robot1"}, {"regionId", "fit"}})}),
                             node("triggers", {}, QJsonArray{node("success")})})}}};
    check(world.loadScene(regionFixture, &error),
          "Load a region intersecting the actual ultrasonic footprint");
    check(!world.state().value("taskResult").toObject().value("finished").toBool(),
          "Task region checks use the real ultrasonic area instead of a generic thirty-millimetre square");
    sonar["angle"] = 90;
    regionRobot["sensors"] = QJsonArray{sonar};
    regionRobots[0] = regionRobot;
    regionFixture["robots"] = regionRobots;
    check(world.loadScene(regionFixture, &error), "Rotate the ultrasonic sensor across the region edge");
    check(world.state().value("taskResult").toObject().value("finished").toBool(),
          "Task region checks rotate the sensor footprint and preserve the existing majority-area rule");
}
} // namespace

int main(int argc, char **argv) {
    studio::test::installDiagnostics();
    QGuiApplication app(argc, argv);
    studio::test::checkpoint("application initialized");
    studio::World world;
    studio::test::checkpoint("world constructed");
    int failures = 0, checks = 0;
    auto check = [&](bool ok, const char *message) {
        ++checks;
        studio::test::checkCompleted(checks, message);
        if (!ok) {
            ++failures;
            std::cerr << message << '\n';
        }
    };
    auto call = [&](const QString &op, const QStringList &args) {
        QString error;
        auto result = world.command(0, op, args, &error);
        check(error.isEmpty(), qPrintable(error));
        return result;
    };
    auto scene = studio::World::defaultScene("empty");
    scene["backgroundColor"] = "#ff0000";
    auto robots = scene["robots"].toArray();
    auto robot = robots[0].toObject();
    auto sensors = robot["sensors"].toArray();
    auto color = sensors[0].toObject();
    color["mode"] = "ambient";
    sensors[0] = color;
    sensors[3] = QJsonObject{
        {"port", 4},
        {"type", "ir"},
        {"x", 0},
        {"y", 0},
        {"channels", QJsonArray{QJsonObject{{"remote", 9}, {"beaconHeading", -12}, {"beaconDistance", 37}},
                                QJsonObject{{"remote", 6}, {"beaconHeading", 22}, {"beaconDistance", 80}}}}};
    robot["sensors"] = sensors;
    robots[0] = robot;
    scene["robots"] = robots;
    QString error;
    check(world.loadScene(scene, &error), "Load sensor scene");
    check(call("color_mode", {"1"}).toInt() == 1, "Configured ambient mode is active");
    const auto raw = call("color_reflection_raw", {"1"}).toString().split(',');
    check(raw.size() == 2 && raw[0].toInt() == 400 && raw[1].toInt() > 0,
          "Raw reflection has separate signal/background");
    check(call("color_mode", {"1"}).toInt() == 3, "Raw reflection automatically selects firmware mode3");
    const auto rgb = call("color_rgb_raw", {"1"}).toString().split(',');
    check(rgb.size() == 4 && rgb[0].toInt() == 1020 && rgb[1].toInt() == 0 && rgb[2].toInt() == 0,
          "Raw RGB contains four modeled ADC channels");
    check(call("color_mode", {"1"}).toInt() == 4, "Raw RGB automatically selects mode4");
    const auto state = world.snapshot()["sensorValues"].toObject()["1"].toObject();
    check(state["rgb"].toArray().size() == 3, "Legacy RGB snapshot shape stays stable");
    check(state["rgbRaw"].toArray().size() == 4, "Snapshot exposes raw background");
    const auto hsv = state["hsv"].toArray();
    check(hsv[0].toDouble() == 0 && hsv[1].toDouble() == 100 && hsv[2].toDouble() == 100,
          "Snapshot HSV converts red correctly");
    call("color_mode_set", {"1", "2"});
    const auto id = call("color_id", {"1"}).toInt();
    check(id == 5 && call("color_mode", {"1"}).toInt() == 2, "Color identification mode selects ID5 for red");
    world.command(0, "color_mode_set", {"1", "5"}, &error);
    check(!error.isEmpty(), "Calibration service mode5 is rejected");
    error.clear();
    world.command(0, "color_rgb_raw", {"2"}, &error);
    check(!error.isEmpty(), "Read rejects a mismatched physical sensor type");
    const double cm = call("ultrasonic", {"2"}).toDouble();
    const double inches = call("ultrasonic_inches", {"2"}).toDouble();
    check(std::abs(cm / 2.54 - inches) < 1e-8, "Ultrasonic centimetres and inches agree");
    check(call("ultrasonic_single", {"2"}).toDouble() == cm, "Single ping uses same geometry");
    check(!call("ultrasonic_listen", {"2"}).toBool(), "Listen ignores its own robot sonar");
    call("motor_speed_percent", {"A", "40"});
    world.step(.2);
    check(call("motor_actual_speed", {"A"}).toDouble() > 400, "Regulated percentage has nominal motor speed");
    check(call("motor_power", {"A"}).toDouble() == 40, "Motor getter returns requested percentage");
    call("motor_degrees", {"A", "50", "-90", "1"});
    world.step(.5);
    check(!call("motor_busy", {"A"}).toBool(), "Regulated target movement finishes");
    call("motor_speed_percent", {"B", "40"});
    call("motor_speed_percent", {"C", "-40"});
    world.step(.2);
    const auto gyro = call("gyro_combined", {"3"}).toString().split(',');
    check(gyro.size() == 2 && std::abs(gyro[0].toDouble()) > 1 && std::abs(gyro[1].toDouble()) > 1,
          "Gyro combined reading includes angle and rate");
    call("gyro_reset", {"3"});
    check(std::abs(call("gyro_angle", {"3"}).toDouble()) < 1e-8, "Gyro reset works after combined mode");
    check(call("ir_remote", {"4", "2"}).toInt() == 6, "IR remote channels are independent");
    check(call("ir_beacon", {"4", "1"}).toString() == "-12,37", "IR heading/distance are paired");
    check(call("ir_beacon", {"4", "4"}).toString() == "0,128", "Missing beacon has explicit sentinel128");
    error.clear();
    world.command(0, "ir_remote", {"4", "5"}, &error);
    check(!error.isEmpty(), "Invalid IR channel is rejected");
    // Explicit electronics configuration distinguishes a vacant port from a legacy robot.
    robot = world.robotConfig(0);
    robot["motorDevices"] = QJsonArray{QJsonObject{{"port", "B"}, {"type", "large"}},
                                       QJsonObject{{"port", "C"}, {"type", "large"}}};
    check(world.replaceRobot(0, robot, &error), "Apply manual motor connections");
    error.clear();
    world.command(0, "motor_speed_percent", {"A", "40"}, &error);
    check(!error.isEmpty(), "Vacant motor port rejects a movement command");
    call("motor_speed_percent", {"B", "40"});
    call("motor_stop", {"A", "1"});
    call("motor_stop", {"B", "1"});
    check(call("motor_power", {"B"}).toDouble() == 0,
          "Stopping absent ports does not interrupt motor cleanup");
    auto motorTypes = robot["motorTypes"].toObject();
    motorTypes["B"] = "none";
    robot["motorTypes"] = motorTypes;
    check(world.replaceRobot(0, robot, &error), "Apply explicit disconnected motor type");
    error.clear();
    world.command(0, "motor", {"B", "20"}, &error);
    check(!error.isEmpty(), "Explicit none motor type takes precedence over icon data");
    // Collision footprint follows the brick's body offset relative to the axle.
    auto offsetScene = studio::World::defaultScene("empty");
    auto offsetRobots = offsetScene["robots"].toArray();
    auto offsetRobot = offsetRobots[0].toObject();
    offsetRobot["x"] = 400;
    offsetRobot["y"] = 500;
    offsetRobot["bodyOffsetX"] = -100;
    auto offsetSensors = offsetRobot["sensors"].toArray();
    offsetSensors[3] = QJsonObject{{"port", 4}, {"type", "touch"}, {"x", 238}, {"y", 0}};
    offsetRobot["sensors"] = offsetSensors;
    offsetRobots[0] = offsetRobot;
    auto obstacleRobot = offsetRobot;
    obstacleRobot["id"] = 1;
    obstacleRobot["x"] = 800;
    offsetRobots.append(obstacleRobot);
    offsetScene["robots"] = offsetRobots;
    check(world.loadScene(offsetScene, &error), "Load offset footprint fixture");
    check(call("touch", {"4"}).toBool(), "Other robot's body contact uses its configured axle offset");
    auto customScene = studio::World::defaultScene("empty");
    customScene["courseRules"] = QJsonObject{{"type", "finish"}, {"limit", .01}};
    auto node = [](const QString &tag, const QJsonObject &attrs, const QJsonArray &children) {
        return QJsonObject{{"tag", tag}, {"attrs", attrs}, {"children", children}};
    };
    customScene["task"] = QJsonObject{
        {"kind", "custom"},
        {"title", "Custom task test"},
        {"nodes",
         QJsonArray{node("init", {},
                         QJsonArray{node("setter", {{"name", "total_score"}},
                                         QJsonArray{node("int", {{"value", 0}}, {})})}),
                    node("event", {{"id", "finish"}, {"settedUpInitially", true}, {"dropsOnFire", true}},
                         QJsonArray{node("condition", {}, QJsonArray{node("timer", {{"timeout", 100}}, {})}),
                                    node("triggers", {},
                                         QJsonArray{node("setter", {{"name", "total_score"}},
                                                         QJsonArray{node("int", {{"value", 7}}, {})}),
                                                    node("success", {}, {})})})}}};
    check(world.loadScene(customScene, &error), "Load custom task in World");
    world.step(.05);
    check(!world.state()["taskResult"].toObject()["finished"].toBool(),
          "Custom rules override builtin competition timeout");
    world.step(.06);
    auto taskResult = world.state()["taskResult"].toObject();
    check(taskResult["finished"].toBool() && taskResult["score"].toInt() == 7,
          "World publishes custom task events and score");
    world.reset();
    taskResult = world.state()["taskResult"].toObject();
    check(!taskResult["finished"].toBool() && taskResult["score"].toInt() == 0,
          "Reset clears custom task memory and score");
    customScene.remove("courseRules");
    customScene.remove("task");
    check(world.loadScene(customScene, &error), "Load plain field after judged task");
    check(world.state()["taskResult"].toObject().isEmpty(),
          "A plain polygon has no leftover automatic judge");
    testOptics(world, check);
    std::cout << checks << " sensor checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
