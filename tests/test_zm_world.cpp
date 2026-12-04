#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include <QGuiApplication>
#include <QJsonArray>
#include <iostream>
#include <cmath>
using namespace studio;
static int checks = 0, failures = 0;

static void check(bool value, const char *text) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAIL " << text << '\n';
    }
}

static bool near(double a, double b, double tolerance = 1e-6) {
    return std::abs(a - b) < tolerance;
}

static QJsonObject scene(QJsonObject robot) {
    auto s = World::defaultScene("empty");
    s["width"] = 6000.;
    s["height"] = 5000.;
    s["items"] = QJsonArray{};
    s["backgroundColor"] = "#ffffff";
    s["realistic"] = false;
    robot["x"] = 2000.;
    robot["y"] = 2000.;
    s["robots"] = QJsonArray{robot};
    return s;
}

static QJsonValue call(World &w, QString op, QJsonArray args = {}, int id = 0) {
    QString error;
    auto value = w.zmCommand(id, op, args, &error);
    check(error.isEmpty(), qPrintable(error));
    return value;
}

static void advance(World &w, double duration) {
    while (duration > 1e-9) {
        const double dt = std::min(.01, duration);
        w.step(dt);
        duration -= dt;
    }
}

static void e6DriveChecks() {
    World world;
    auto realisticScene = scene(ZMRobotData::defaults());
    realisticScene["realistic"] = true;
    auto robot = realisticScene["robots"].toArray().at(0).toObject();
    robot["wear"] = 25;
    realisticScene["robots"] = QJsonArray{robot};
    QJsonObject forward;
    for (const int power : {75, -75}) {
        QString error;
        if (!world.loadScene(realisticScene, &error)) {
            check(false, qPrintable(error));
            return;
        }
        call(world, "motor", {1, power});
        call(world, "motor", {3, power});
        advance(world, 2.);
        const auto state = world.snapshot();
        const double heading = state["angle"].toDouble();
        const auto message = QString("Equal power %1: E6 heading drift %2 degrees over %3 mm at 25% wear")
                                 .arg(power).arg(heading).arg(state["x"].toDouble() - 2000);
        check((state["x"].toDouble() - 2000) * (power / 75) > 700 && std::abs(heading) < 3,
              qPrintable(message));
        if (power > 0) {
            forward = state;
        } else {
            check(near(heading, -forward["angle"].toDouble()),
                  "Start from rest: reverse is the signed counterpart of the forward yaw");
        }
    }
}

static void e6OpticalChecks() {
    World world;
    auto opticalScene = scene(ZMRobotData::defaults());
    opticalScene["width"] = 2500;
    opticalScene["height"] = 2200;
    opticalScene["items"] = QJsonArray{QJsonObject{{"type", "line"}, {"x", 1600}, {"y", 1988},
                                                 {"x2", 2400}, {"y2", 1988}, {"strokeWidth", 24},
                                                 {"color", "#000000"}}};
    auto robot = opticalScene["robots"].toArray().at(0).toObject();
    robot["sensors"] = QJsonArray{
        QJsonObject{{"port", 1}, {"type", "light"}, {"x", 80}, {"y", -4.5}, {"heightModules", 1}},
        QJsonObject{{"port", 2}, {"type", "light"}, {"x", 80}, {"y", 0}, {"heightModules", 1}},
        QJsonObject{{"port", 3}, {"type", "light"}, {"x", 80}, {"y", 4.5}, {"heightModules", 1}},
        QJsonObject{{"port", 4}, {"type", "light"}, {"x", 80}, {"y", 4.5}, {"heightModules", 3}}};
    opticalScene["robots"] = QJsonArray{robot};
    QString error;
    if (!world.loadScene(opticalScene, &error)) {
        check(false, qPrintable(error));
        return;
    }
    const int black = call(world, "read", {1, "light"}).toInt();
    const int edge = call(world, "read", {2, "light"}).toInt();
    const int white = call(world, "read", {3, "light"}).toInt();
    check(black == 0 && std::abs(edge - 2000) < 10 && white == 4000,
          qPrintable(QString("At 1 cm the light spot reads black %1, edge %2, white %3")
                         .arg(black).arg(edge).arg(white)));
    const int higher = call(world, "read", {4, "light"}).toInt();
    check(higher > 2000 && higher < 2390,
          "Lifting the ZMROBO sensor to 3 cm expands the light spot and lowers its maximum");
}

static void e6LineFollowingChecks() {
    World world;
    auto track = scene(ZMRobotData::defaults());
    track["width"] = 2500;
    track["height"] = 2000;
    track["realistic"] = true;
    track["items"] = QJsonArray{QJsonObject{
        {"type", "curve"}, {"strokeWidth", 25}, {"color", "#000000"},
        {"points", QJsonArray{QJsonArray{100, 1000}, QJsonArray{800, 1000},
                             QJsonArray{1500, 1300}, QJsonArray{2200, 1300}}}}};
    auto robot = track["robots"].toArray().at(0).toObject();
    robot["x"] = 300;
    robot["y"] = 1028;
    robot["angle"] = 6;
    robot["wear"] = 25;
    robot["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "light"}, {"x", 80}, {"y", -30}}};
    track["robots"] = QJsonArray{robot};
    for (const auto &controller : {QStringLiteral("Relay"), QStringLiteral("P"), QStringLiteral("PD")}) {
        QString error;
        if (!world.loadScene(track, &error)) {
            check(false, qPrintable(error));
            return;
        }
        double previousDeviation = 0, sumSquared = 0;
        constexpr int steps = 1150, warmup = 175;
        for (int step = 0; step < steps; ++step) {
            world.step(.003); // GetLightSensor
            const double deviation = world.zmCommand(0, "read", {1, "light"}).toInt() / 40. - 50;
            double correction = controller == "Relay" ? 55 * ((deviation > 0) - (deviation < 0))
                                                       : deviation * .85;
            if (controller == "PD" && step > 0)
                correction += (deviation - previousDeviation) * .5;
            previousDeviation = deviation;
            world.zmCommand(0, "motor", {1, 55 + correction});
            world.zmCommand(0, "motor", {3, 55 - correction});
            world.step(.001); // SetWaitForTime
            if (step >= warmup)
                sumSquared += deviation * deviation;
        }
        const double distance = world.snapshot()["x"].toDouble() - 300;
        const double rmsDeviation = std::sqrt(sumSquared / (steps - warmup));
        const auto message = QString("E6 %1 follows a bend for %2 mm, RMS deviation %3")
                                 .arg(controller).arg(distance).arg(rmsDeviation);
        check(distance > 850 && rmsDeviation < (controller == "Relay" ? 43 : 20), qPrintable(message));
    }
}

static void memoryCapacityChecks() {
    for (const auto &controller : {QStringLiteral("E6"), QStringLiteral("M6"), QStringLiteral("E7")}) {
        World world;
        auto robot = ZMRobotData::defaults(controller);
        robot["cells"] = QJsonObject{{"128", 12.5}, {"156", -8.5}};
        QString error;
        if (!world.loadScene(scene(robot), &error)) {
            check(false, qPrintable(error));
            continue;
        }
        check(near(call(world, "get", {"cells", 128}).toDouble(), 12.5), "Old ZMROBO memory presets load");
        check(near(call(world, "get", {"cells", 156}).toDouble(), -8.5), "Cell 156 keeps its virtual preset");
        call(world, "set", {"cells", 156, 37});
        check(near(call(world, "get", {"cells", 156}).toDouble(), 37), "Cell 156 can be written and read");
        world.zmCommand(0, "get", {"cells", 157}, &error);
        check(!error.isEmpty(), "Cell 157 is rejected at runtime");
        robot["cells"] = QJsonObject{{"157", 0}};
        check(!world.loadScene(scene(robot), &error), "Cell 157 is rejected when loading a scene");
    }
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    e6DriveChecks();
    e6OpticalChecks();
    e6LineFollowingChecks();
    memoryCapacityChecks();
    World world;
    QString error;
    const bool defaultLoaded = world.loadScene(World::defaultScene(), &error);
    check(defaultLoaded, qPrintable(QString("Default EV3 scene remains supported: ") + error));
    auto r = ZMRobotData::defaults();
    check(world.loadScene(scene(r), &error), qPrintable(error));
    check(world.robotConfig(0)["bodySize"].isDouble(), "factory writesphysicalbodySize numeric");
    world.command(0, "motor", {"A", "100"}, &error);
    check(!error.isEmpty(), "LEGOhardwareAPI cannotdriveZMrobot");
    auto meta = world.zmMetadata(0);
    check(meta["count"].toInt() == 4 && meta["sensor_count"].toInt() == 8, "E6 port capacities");
    check(meta["left"].toInt() == 1 && meta["right"].toInt() == 3, "source wheel port assignment");
    check(near(world.robotConfig(0)["track"].toDouble(), 2 * 28. * 220 / 90), "E6 calibrated track");
    call(world, "motor", {1, 100});
    call(world, "motor", {3, 100});
    advance(world, .5);
    auto state = world.snapshot();
    check(near(state["encoders"].toArray()[0].toDouble(), 540), "standard encoder 180rpm");
    check(near(state["x"].toDouble(), 2000 + 540 * 56 * 3.141592653589793 / 360),
          "standard movement same wheel angle");
    check(near(state["angle"].toDouble(), 0), "straight heading exact");
    check(state["encoders"].toArray().size() == 4, "E6 snapshots only its ports");
    world.reset();
    call(world, "motor", {1, 100});
    call(world, "motor", {3, -100});
    call(world, "set", {"targets", 1, 220});
    call(world, "set", {"targets", 3, -220});
    advance(world, 1);
    state = world.snapshot();
    check(near(state["angle"].toDouble(), 90), "E6 220 degree wheel rotation yields90turn");
    check(near(state["x"].toDouble(), 2043.75), "axle-centred90turn x");
    check(near(state["y"].toDouble(), 1956.25), "axle-centred90turn y");
    check(!call(world, "contains", {"targets", 1}).toBool(), "finite target removed at exact boundary");
    r = ZMRobotData::defaults("E6", "e6-sport");
    check(world.loadScene(scene(r), &error), qPrintable(error));
    check(world.zmMetadata(0)["left_mount_sign"].toInt() == -1, "sport physical left motor reversed");
    call(world, "motor", {1, -100});
    call(world, "motor", {3, 100});
    advance(world, .5);
    state = world.snapshot();
    check(near(state["angle"].toDouble(), 0), "sport opposite API directions drivesstraight");
    check(near(state["encoders"].toArray()[0].toDouble(), -570 * 900. / 220),
          "sport firmware encoder ratio preserved");
    check(near(state["x"].toDouble(), 2000 + 570 * 56 * 3.141592653589793 / 360),
          "sport CPR never multiplies physical displacement");
    r = ZMRobotData::defaults("M6", "m6");
    check(world.loadScene(scene(r), &error), qPrintable(error));
    check(world.zmMetadata(0)["sensor_count"].toInt() == 5, "M6 five inputs");
    check(near(world.robotConfig(0)["track"].toDouble(), 80), "M6 distincttrack");
    r = ZMRobotData::defaults("E7", "e6-standard");
    r["rightPort"] = "H";
    check(world.loadScene(scene(r), &error), qPrintable(error));
    call(world, "motor", {8, 100});
    advance(world, .1);
    check(world.snapshot()["encoders"].toArray().size() == 8, "E7 eight motorports");
    check(near(call(world, "get", {"encoders", 8}).toDouble(), 108), "eighthmotor driven");
    world.zmCommand(0, "motor", {9, 20}, &error);
    check(!error.isEmpty(), "reject outofcontroller motor");
    const auto beforeUnsupportedController = world.scene();
    r = ZMRobotData::defaults("H", "e6-standard");
    check(!ZMRobotData::supportedController("H") && ZMRobotData::motorCount(r) == 0 &&
              ZMRobotData::sensorCount(r) == 0,
          "Removed controller exposes no supported connector capacity");
    check(!world.loadScene(scene(r), &error) && error.contains("H-RCU") &&
              error.contains("больше не поддерживается"),
          "Old H-RCU scenes fail with an explicit unsupported-controller diagnostic");
    check(world.scene() == beforeUnsupportedController,
          "Unsupported-controller load preserves the previously loaded E7 field");
    r.remove("platform");
    check(!world.loadScene(scene(r), &error) && error.contains("H-RCU"),
          "Legacy controller-only H-RCU metadata is rejected before platform inference");
    r = ZMRobotData::defaults("E6", "car");
    check(world.loadScene(scene(r), &error), qPrintable(error));
    check(near(world.robotConfig(0)["bodyLength"].toDouble(), 392), "car keepsZM physicalsize");
    call(world, "motor", {1, 100});
    call(world, "set", {"targets", 1, 105});
    advance(world, .5);
    state = world.snapshot();
    check(near(state["car"].toObject()["steering"].toDouble(), 35), "ZM car 3to1 steering");
    check(near(call(world, "get", {"encoders", 1}).toDouble(), 105), "car encoder stopsat steeringendstop");
    r = ZMRobotData::defaults();
    r["sensors"] =
        QJsonArray{QJsonObject{{"port", 5}, {"type", "light"}, {"x", 100}, {"y", 0}, {"heightModules", 1}},
                   QJsonObject{{"port", 6}, {"type", "color"}, {"x", 100}, {"y", 0}},
                   QJsonObject{{"port", 7}, {"type", "sonar"}, {"x", 100}, {"y", 0}, {"angle", 0}},
                   QJsonObject{{"port", 8}, {"type", "line"}, {"x", 100}, {"y", 0}}};
    check(world.loadScene(scene(r), &error), qPrintable(error));
    check(call(world, "read", {5, "light"}).toInt() == 4000, "light white raw4000");
    check(call(world, "read", {6, "color", 4}).toInt() == 6, "white colorcode6");
    check(call(world, "light_threshold", {5}).toInt() == 2000, "light calibration usesheight");
    call(world, "set_light_led", {5, false});
    check(call(world, "read", {5, "light"}).toInt() == 0, "light lamp off");
    check(call(world, "read", {7, "sonar"}).toInt() == 250, "sonar maximum250cm");
    auto line = call(world, "device", {"line_read", 8, 7});
    check(line.toInt() == 100, "line seventhcell100");
    call(world, "device", {"line_colors", 8, QJsonArray{1, 2, 3, 4, 5, 6, 7}});
    check(world.snapshot()["devices"].toObject()["lineColors"].toObject()["8"].toArray()[6].toInt() == 7,
          "linecolor persistence runtime");
    call(world, "set", {"cells", 128, 4095});
    check(call(world, "get_default", {"cells", 128, 0}).toInt() == 4095, "128thmemorycell");
    world.zmCommand(0, "set", {"cells", 157, 0}, &error);
    check(!error.isEmpty(), "memory bound validated");
    world.zmCommand(0, "read", {1, "light"}, &error);
    check(!error.isEmpty(), "unconfiguredsensor expliciterror");
    // Both families occupy the same world; ZM movement cannot pass through EV3.
    auto shared = scene(ZMRobotData::defaults());
    auto robots = shared["robots"].toArray();
    auto ev3 = World::defaultScene("empty")["robots"].toArray()[0].toObject();
    ev3["id"] = 1;
    ev3["x"] = 2300.;
    ev3["y"] = 2000.;
    ev3["sensors"] = QJsonArray{};
    robots.append(ev3);
    shared["robots"] = robots;
    check(world.loadScene(shared, &error), qPrintable(error));
    call(world, "set_bluetooth", {321.5});
    check(near(world.command(1, "mail_read", {"zmrobo", "number"}, &error).toDouble(), 321.5) &&
              error.isEmpty(),
          "ZMnumericradio reachesEV3mailbox");
    world.command(1, "mail_send", {"zmrobo", "number", "654.5"}, &error);
    check(error.isEmpty(), "EV3radio sendvalid");
    check(near(call(world, "get_bluetooth").toDouble(), 654.5), "EV3numericmail reachesZMradio");
    for (int n = 0; n < 300; ++n)
        world.zmCommand(0, "set_bluetooth", {n}, &error);
    check(world.command(1, "mail_available", {"zmrobo"}, &error).toInt() == 256 && error.isEmpty(),
          "mixedradio buffer bounded");
    call(world, "motor", {1, 100});
    call(world, "motor", {3, 100});
    advance(world, 1);
    state = world.snapshot();
    check(state["x"].toDouble() < 2280, "shared collision stopsZM beforeEV3");
    check(world.snapshot(1)["platform"] == "ev3", "legacy robot normalizedEV3");
    ev3["controller"] = "NXT";
    ev3["leftPort"] = "D";
    shared["robots"] = QJsonArray{ev3};
    check(!world.loadScene(shared, &error), "NXT D wheel port rejected");
    world.zmCommand(1, "device", {"button", 0}, &error);
    check(!error.isEmpty(), "wrongfamily command rejected");
    r = ZMRobotData::defaults("E7");
    r["sensors"] = QJsonArray{QJsonObject{{"port", 8}, {"type", "gyro"}, {"x", 0}, {"y", 0}}};
    check(world.loadScene(scene(r), &error), qPrintable(error));
    world.zmCommand(0, "motor", {8, 10}, &error);
    check(error.isEmpty() && call(world, "read", {8, "gyro"}).isDouble(),
          "E7 motor H and input eight remain independent connectors");
    world.zmCommand(0, "motor", {8, 0}, &error);
    check(error.isEmpty(), "E7 eighth motor stops safely");
    world.setButton(0, 16, true);
    check(call(world, "device", {"button", 0}).toInt() == 1, "leftbutton usesnative state");
    check(near(call(world, "device", {"voltage"}).toDouble(), 8.4), "E7 nominalvoltage");
    r = ZMRobotData::defaults("M5");
    check(world.loadScene(scene(r), &error), "M5 factory choosesvalidtwoports");
    r = ZMRobotData::defaults();
    r["mechanism"] =
        QJsonObject{{"type", "gripper"}, {"port", "B"}, {"x", 150}, {"y", 0}, {"maxOpening", 50}};
    check(world.loadScene(scene(r), &error), qPrintable(error));
    call(world, "motor", {2, 100});
    call(world, "set", {"targets", 2, 45});
    advance(world, .1);
    state = world.snapshot();
    check(near(state["mechanismAngle"].toDouble(), 45), "ZMmechanismjoint equalsphysical shaft");
    check(near(state["mechanismState"].toObject()["actualOpening"].toDouble(), -10),
          "ZM gearedjaws usesource2to3onlyonce");
    auto pair = scene(ZMRobotData::defaults());
    auto a = pair["robots"].toArray()[0].toObject();
    auto b = ZMRobotData::defaults("M6", "m6", 1);
    b["x"] = 3000.;
    b["y"] = 3000.;
    pair["robots"] = QJsonArray{a, b};
    check(world.loadScene(pair, &error), qPrintable(error));
    call(world, "set_bluetooth", {123.5});
    check(near(call(world, "get_bluetooth", {}, 1).toDouble(), 123.5), "numericBluetooth twoZMpair");
    a["sensors"] = QJsonArray{
        QJsonObject{{"port", 8}, {"type", "line"}, {"settings", QJsonObject{{"lineColors", QJsonArray{1}}}}}};
    pair["robots"] = QJsonArray{a};
    check(!world.loadScene(pair, &error), "invalidlinecolors rejected onload");
    auto nxt = QJsonObject{{"id", 0}, {"platform", "ev3"}, {"controller", "NXT"}};
    check(world.loadScene(scene(nxt), &error), qPrintable(error));
    check(world.snapshot()["encoders"].toArray().size() == 3, "NXT hasthree encoderports");
    check(world.robotConfig(0)["geometrySource"] == "artwork-estimate" &&
              !world.robotConfig(0)["geometryMeasured"].toBool(),
          "NXT artworkestimate explicit");
    check(near(world.robotConfig(0)["bodyLength"].toDouble(), 171.733333333333),
          "NXT dimensions ownchassis default");
    auto spike = QJsonObject{{"id", 0}, {"platform", "ev3"}, {"controller", "SPIKE"}};
    check(world.loadScene(scene(spike), &error), qPrintable(error));
    check(world.snapshot()["encoders"].toArray().size() == 6, "SPIKE sixencoders");
    check(world.robotConfig(0)["geometrySource"] == "artwork-estimate" &&
              !world.robotConfig(0)["geometryMeasured"].toBool(),
          "SPIKE art registration estimateexplicit");
    spike["sensors"] = QJsonArray{QJsonObject{
        {"port", 6}, {"type", "color"}, {"platform", "zmrobo"}, {"controller", "E6"}, {"x", 100}, {"y", 0}}};
    check(world.loadScene(scene(spike), &error), qPrintable(error));
    const auto rebased = world.robotConfig(0)["sensors"].toArray()[0].toObject();
    check(rebased["platform"] == "ev3" && rebased["controller"] == "SPIKE",
          "sensor metadata followsownrobot");
    world.command(0, "motor", {"E", "50"}, &error);
    check(error.isEmpty(), "SPIKE motorE accepted");
    advance(world, .1);
    check(world.snapshot()["encoders"].toArray()[4].toDouble() > 0, "SPIKE fifthmotor motion");
    world.command(0, "motor", {"F", "50"}, &error);
    check(!error.isEmpty(), "SPIKE cannotdrivesensor portF");
    world.command(0, "color_id", {"6"}, &error);
    check(error.isEmpty(), "SPIKE sixthsensor readable");
    spike["leftPort"] = "F";
    check(!world.loadScene(scene(spike), &error), "SPIKE sharedwheel sensorcollision rejected");
    r = ZMRobotData::defaults();
    r["sensors"] = QJsonArray{QJsonObject{{"port", 5}, {"type", "light"}, {"x", 300}, {"y", 0}}};
    auto sensorScene = scene(r);
    sensorScene["items"] =
        QJsonArray{QJsonObject{{"type", "wall"}, {"x", 2290}, {"y", 1900}, {"width", 20}, {"height", 200}}};
    check(world.loadScene(sensorScene, &error), qPrintable(error));
    call(world, "motor", {1, 100});
    call(world, "motor", {3, 100});
    advance(world, .1);
    check(world.snapshot()["x"].toDouble() > 2050,
          "ZM mountedmodules retainoriginal sensingpoint collisionbehavior");
    r = ZMRobotData::defaults("E6", "car");
    check(world.loadScene(scene(r), &error), qPrintable(error));
    call(world, "motor", {3, 100});
    advance(world, .01);
    auto car = world.snapshot()["car"].toObject();
    check(near(car["wheelSpeeds"].toArray()[0].toDouble(), car["speed"].toDouble()),
          "ZM differential wheelvelocity followsgroundduringacceleration");
    check(near(car["slip"].toArray()[0].toDouble(), 0), "ZM free differential haszero rear scrub");
    auto lockedDrive = r["drive"].toObject();
    lockedDrive["differential"] = false;
    r["drive"] = lockedDrive;
    check(world.loadScene(scene(r), &error), qPrintable(error));
    call(world, "motor", {3, 100});
    advance(world, .01);
    car = world.snapshot()["car"].toObject();
    check(car["wheelSpeeds"].toArray()[0].toDouble() > car["speed"].toDouble() &&
              car["slip"].toArray()[0].toDouble() > 0,
          "ZM lockedaxle retainsdrivewheel slippage");
    // Liveper-robotwearmustnotrebuildtherunningworld orchange anotherrobot.
    auto worn = scene(ZMRobotData::defaults());
    worn["realistic"] = true;
    auto wornRobots = worn["robots"].toArray();
    auto second = ZMRobotData::defaults("E6", "e6-standard", 1);
    second["x"] = 3000;
    second["y"] = 3000;
    wornRobots.append(second);
    worn["robots"] = wornRobots;
    check(world.loadScene(worn, &error), qPrintable(error));
    call(world, "motor", {1, 50});
    advance(world, .1);
    const auto live = world.snapshot();
    const double clock = world.simulationTime();
    world.setRobotWear(0, 100);
    check(near(world.simulationTime(), clock) && world.snapshot()["x"] == live["x"] &&
              world.snapshot()["encoders"] == live["encoders"],
          "livewear preservesclockposeencoderstate");
    check(world.robotConfig(0)["wear"].toInt() == 100 && world.robotConfig(1)["wear"].toInt() == 0,
          "wearspecifictorobot");
    check(world.scene()["robots"].toArray()[0].toObject()["wear"].toInt() == 100,
          "livewear persistedsceneconfig");
    auto alignment = scene(ZMRobotData::defaults());
    auto alignmentRobot = alignment["robots"].toArray()[0].toObject();
    alignmentRobot["angle"] = 7;
    alignment["robots"] = QJsonArray{alignmentRobot};
    alignment["items"] =
        QJsonArray{QJsonObject{{"type", "wall"}, {"x", 2400}, {"y", 1500}, {"width", 30}, {"height", 1000}}};
    check(world.loadScene(alignment, &error), qPrintable(error));
    call(world, "motor", {1, 100});
    call(world, "motor", {3, 100});
    advance(world, 2);
    check(std::abs(world.snapshot()["angle"].toDouble()) < .3,
          "ZMstraightdrive squareschassisagainstwall assourceengine");
    auto eyes = scene(ZMRobotData::defaults());
    auto receiver = eyes["robots"].toArray()[0].toObject();
    receiver["sensors"] = QJsonArray{QJsonObject{{"port", 8}, {"type", "eye"}, {"x", 0}, {"y", 0}}};
    auto transmitter = receiver;
    transmitter["id"] = 1;
    transmitter["x"] = 3000;
    transmitter["angle"] = 180;
    eyes["robots"] = QJsonArray{receiver, transmitter};
    check(world.loadScene(eyes, &error), qPrintable(error));
    call(world, "device", {"eye_send", 8, 321}, 1);
    check(call(world, "device", {"eye_receive", 8}).toInt() == 321 &&
              near(call(world, "device", {"eye_distance", 8}).toDouble(), 100),
          "smartEye peerbodydoesnotoccludeitsmountedtransmitter");
    eyes["items"] =
        QJsonArray{QJsonObject{{"type", "wall"}, {"x", 2500}, {"y", 1900}, {"width", 20}, {"height", 200}}};
    check(world.loadScene(eyes, &error), qPrintable(error));
    call(world, "device", {"eye_send", 8, 321}, 1);
    check(call(world, "device", {"eye_receive", 8}).toInt() == 0, "smartEye ray blockedbyactualwall");
    std::cout << checks << " ZM native checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
