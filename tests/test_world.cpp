#include "sim/World.h"
#include "sim/PlanarSimulationTiming.h"
#include "sim/RobotGeometry.h"
#include "TestDiagnostics.h"
#include <QGuiApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryFile>
#include <cmath>
#include <iostream>

using studio::World;

namespace {
int failures = 0, checks = 0;

void check(bool condition, const char *message) {
    ++checks;
    studio::test::checkCompleted(checks, message);
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

QVariant call(World &w, const QString &op, const QStringList &args = {}, int robot = 0) {
    QString error;
    auto result = w.command(robot, op, args, &error);
    check(error.isEmpty(), qPrintable(error));
    return result;
}

void advance(World &w, double seconds) {
    while (seconds > 1e-9) {
        const double d = std::min(.05, seconds);
        w.step(d);
        seconds -= d;
    }
}

QJsonObject physicsScene(bool car = false, QJsonObject mechanism = {}) {
    auto s = World::defaultScene("empty");
    auto r = s["robots"].toArray()[0].toObject();
    r["x"] = 1000;
    r["y"] = 1000;
    r["angle"] = 0;
    r["sensors"] = QJsonArray{};
    r["bodyLength"] = 124;
    r["bodyWidth"] = 164;
    if (car) {
        r["bodyLength"] = 311.6;
        r["bodyWidth"] = 180;
        r["drive"] = QJsonObject{{"type", "car"},       {"tractionPort", "B"},   {"steeringPort", "A"},
                                 {"wheelBase", 216},    {"frontTrack", 151.488}, {"rearTrack", 134.456},
                                 {"rearAxleX", -127.8}, {"frontAxleX", 88.2},    {"steeringRatio", 3},
                                 {"steeringLimit", 35}, {"differential", true}};
    }
    if (!mechanism.isEmpty())
        r["mechanism"] = mechanism;
    s["robots"] = QJsonArray{r};
    s["width"] = 6000;
    s["height"] = 4000;
    s["items"] = QJsonArray{};
    return s;
}

void parkingMarkingChecks(const QDir &directory) {
    struct Crossing {
        const char *field;
        int x;
        int y;
        int angle;
        const char *axis;
        int finish;
    };
    const Crossing crossings[] = {
        {"parking3.json", 2000, 700, 90, "y", 1050},
        {"parking4.json", 3024, 3111, 0, "x", 3374},
    };
    for (const auto &crossing : crossings) {
        QFile file(directory.filePath(crossing.field));
        const bool opened = file.open(QIODevice::ReadOnly);
        check(opened, qPrintable(QString("Parking field opens: %1").arg(crossing.field)));
        if (!opened)
            continue;

        auto scene = QJsonDocument::fromJson(file.readAll()).object();
        auto robot = physicsScene()["robots"].toArray()[0].toObject();
        robot["x"] = crossing.x;
        robot["y"] = crossing.y;
        robot["angle"] = crossing.angle;
        robot["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "color"}, {"x", 0}, {"y", 0}}};
        scene["robots"] = QJsonArray{robot};
        scene["training"] = true;
        scene["realistic"] = false;

        World world;
        QString error;
        const bool loaded = world.loadScene(scene, &error);
        check(loaded, qPrintable(error));
        if (!loaded)
            continue;

        check(call(world, "color_reflected", {"1"}).toDouble() > 90, "Robot starts on the light parking floor");
        call(world, "motor", {"B", "70"});
        call(world, "motor", {"C", "70"});
        bool detectedMarking = false;
        for (int step = 0; step < 400 && world.snapshot()[crossing.axis].toDouble() < crossing.finish; ++step) {
            world.step(.01);
            if (world.command(0, "color_reflected", {"1"}, &error).toDouble() < 15)
                detectedMarking = true;
        }
        check(error.isEmpty(), qPrintable(error));
        check(detectedMarking, qPrintable(QString("Color sensor detects parking marking in %1").arg(crossing.field)));
        check(world.snapshot()[crossing.axis].toDouble() >= crossing.finish,
              qPrintable(QString("Robot drives across parking marking in %1").arg(crossing.field)));
    }
}

void lineFollowingChecks() {
    using namespace studio::PlanarSimulationTiming;
    check(wallIntervalMs(1) == 10 && wallIntervalMs(2) == 5 && wallIntervalMs(4) == 2 &&
              wallIntervalMs(8) == 1, "Faster planar simulation reserves more controller event turns");
    check(wallIntervalMs(1, true) == 1 && wallIntervalMs(2, true) == 1 &&
              wallIntervalMs(8, true) == 1, "ZMROBO-only Python reserves a turn for one-millisecond waits");
    check(advanceSeconds(10000000, 1) == .01 && advanceSeconds(1000000, 8) == .008,
          "Normal planar simulation advances by the selected multiple of elapsed time");
    check(advanceSeconds(0, 1) == 0 && advanceSeconds(100000000, 1) == .020 &&
              advanceSeconds(12500000, 8) == .020, "Stalls never advance more than twenty milliseconds at once");

    World world;
    auto scene = physicsScene();
    scene["width"] = 10000;
    scene["height"] = 3000;
    scene["backgroundColor"] = "#fafaf8";
    scene["items"] = QJsonArray{QJsonObject{{"type", "line"}, {"x", 100}, {"y", 1000},
                                          {"x2", 9000}, {"y2", 1000}, {"strokeWidth", 25},
                                          {"color", "#141414"}}};
    auto robot = scene["robots"].toArray().at(0).toObject();
    robot["x"] = 400;
    robot["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "color"}, {"x", 75}, {"y", 0}}};
    constexpr double edge = 1012.5;
    enum class Controller { Relay, P, PD };
    struct Trial {
        double offset;
        bool stalled;
    };
    for (const Trial trial : {Trial{0., false}, Trial{4., false}, Trial{4., true}}) {
        const double dt = advanceSeconds(trial.stalled ? 100000000 : 10000000, 1);
        const int warmupSteps = qRound(.8 / dt), steps = qRound(6 / dt);
        const int speed = trial.stalled ? 70 : 58;
        const double relay = trial.stalled ? 65 : 50, gain = trial.stalled ? 1.4 : .7;
        robot["y"] = edge + trial.offset;
        robot["angle"] = trial.offset == 0 ? 0 : 2;
        scene["robots"] = QJsonArray{robot};
        scene["realistic"] = trial.stalled;
        scene["wear"] = 75;
        for (const auto controller : {Controller::Relay, Controller::P, Controller::PD}) {
            QString error;
            if (!world.loadScene(scene, &error)) {
                check(false, qPrintable(error));
                return;
            }
            const auto command = [&](const QString &op, const QStringList &args) {
                QString problem;
                const auto result = world.command(0, op, args, &problem);
                if (!problem.isEmpty())
                    error = problem;
                return result;
            };
            double previousDeviation = 0, sumSquare = 0, peak = 0;
            for (int step = 0; step < steps; ++step) {
                const double deviation = 52 - int(command("color_reflected", {"1"}).toDouble());
                double correction = controller == Controller::Relay
                                        ? relay * ((deviation > 0) - (deviation < 0))
                                        : gain * deviation;
                if (controller == Controller::PD && step > 0)
                    correction += deviation - previousDeviation;
                previousDeviation = deviation;
                command("motor_speed_percent", {"B", QString::number(speed + correction)});
                command("motor_speed_percent", {"C", QString::number(speed - correction)});
                world.step(dt);
                const double crossTrack = std::abs(world.snapshot()["y"].toDouble() - edge);
                peak = std::max(peak, crossTrack);
                if (step >= warmupSteps)
                    sumSquare += crossTrack * crossTrack;
            }
            const auto position = world.snapshot();
            const double drift = std::sqrt(sumSquare / (steps - warmupSteps));
            const char *name = controller == Controller::Relay ? "Relay" : controller == Controller::P ? "P" : "PD";
            const QString result = QString("%1 keeps the straight line from %2 mm offset at %3 ms "
                                           "(RMS drift %4 mm)")
                                       .arg(name).arg(trial.offset).arg(dt * 1000).arg(drift);
            check(error.isEmpty(), qPrintable(error));
            check(position["x"].toDouble() > 1900 && peak < 4.5 && drift < (trial.stalled ? .7 : .45),
                  qPrintable(result));
        }
    }
    world.stopAll();
    const double stoppedX = world.snapshot()["x"].toDouble();
    world.step(advanceSeconds(10000000, 1));
    check(world.snapshot()["x"].toDouble() == stoppedX, "Stopping leaves no pending 2D wheel movement");
    world.reset();
    check(world.simulationTime() == 0 && world.snapshot()["x"].toDouble() == 400,
          "Reset restores the initial position and simulation clock");
}

void movingCourseObstacleChecks() {
    World world;
    auto scene = physicsScene();
    scene["training"] = true;
    scene["courseRules"] = QJsonObject{{"type", "travelSenior"}, {"obstacle", "course-0"}};
    auto cylinder = QJsonObject{{"type", "can"}, {"id", "course-0"}, {"role", "obstacle"},
                                {"radius", 33}, {"x", 1200}, {"y", 1800},
                                {"motion", QJsonObject{{"originX", 100}, {"originY", 180},
                                                       {"heading", 0}, {"min", 20}, {"max", 26},
                                                       {"speed", 6}}}};
    const auto cargo = QJsonObject{{"type", "can"}, {"id", "course-1"}, {"role", "cargo"},
                                   {"radius", 33}, {"x", 2000}, {"y", 1800}};
    scene["items"] = QJsonArray{cylinder, cargo};
    QString error;
    check(world.loadScene(scene, &error), "Senior obstacle scene loads");
    const auto obstacle = [&] { return world.state().value("items").toArray().at(0).toObject(); };
    const auto x = [&] { return obstacle().value("x").toDouble(); };
    check(obstacle().value("radius").toDouble() == 80 && obstacle().value("appearance") == "smooth-cylinder",
          "Old senior can becomes a smooth 160 mm cylinder");
    advance(world, 1);
    check(std::abs(x() - 1260) < .001, "Moving cylinder reaches the far marker at 60 mm/s");
    advance(world, .5);
    check(std::abs(x() - 1230) < .001 && obstacle().value("vx").toDouble() < 0,
          "Moving cylinder reverses at the far marker");
    const auto unchanged = world.state().value("items").toArray().at(1).toObject();
    check(unchanged.value("x").toDouble() == 2000 && unchanged.value("radius").toDouble() == 33 &&
              !unchanged.contains("appearance"), "Cargo cans retain their original size and appearance");

    auto robot = scene.value("robots").toArray().at(0).toObject();
    robot["x"] = 1365;
    robot["y"] = 1800;
    scene["robots"] = QJsonArray{robot};
    check(world.loadScene(scene, &error), "Moving cylinder loads with a robot in the lane");
    advance(world, .8);
    const double contactX = x();
    advance(world, 1);
    check(contactX > 1200 && contactX < 1260 && std::abs(x() - contactX) < .001 &&
              obstacle().value("vx").toDouble() == 0,
          "The cylinder pauses while a stationary robot blocks its lane");
    world.reset();
    check(std::abs(x() - 1200) < .001, "Reset restores the original cylinder position");
}

void robotPhysicsChecks() {
    World w;
    QString error;
    {
        auto curvedScene = physicsScene();
        QJsonObject wall{{"type", "curvedWall"}, {"strokeWidth", 30},
                          {"points", QJsonArray{QJsonArray{1300, 200}, QJsonArray{1400, 600},
                                                QJsonArray{1400, 1400}, QJsonArray{1300, 1800}}}};
        curvedScene["items"] = QJsonArray{wall};
        check(w.loadScene(curvedScene, &error), "A thick cubic wall loads as an obstacle");
        call(w, "motor", {"B", "80"}); call(w, "motor", {"C", "80"});
        advance(w, 4);
        check(w.snapshot()["x"].toDouble() > 1100 && w.snapshot()["x"].toDouble() < 1320 &&
                  w.snapshot()["blocked"].toBool(),
              "The driven robot stops at the cubic wall's near surface");
        curvedScene["items"] = QJsonArray{wall, QJsonObject{{"type", "can"}, {"x", 1200},
                                                            {"y", 1000}, {"radius", 33}}};
        check(w.loadScene(curvedScene, &error), "A movable can can be pushed toward a curved wall");
        call(w, "motor", {"B", "80"}); call(w, "motor", {"C", "80"});
        advance(w, 4);
        const auto can = w.state()["items"].toArray()[1].toObject();
        check(can["x"].toDouble() > 1200 && can["x"].toDouble() + 33 < 1365,
              "A pushed object cannot tunnel through the solid curved wall");
        wall["type"] = "curve";
        curvedScene["items"] = QJsonArray{wall};
        check(w.loadScene(curvedScene, &error), "The identical cubic floor line loads without solidity");
        call(w, "motor", {"B", "80"}); call(w, "motor", {"C", "80"});
        advance(w, 4);
        check(w.snapshot()["x"].toDouble() > 1500,
              "Existing curved lines remain traversable by the robot");
    }
    auto s = physicsScene(true);
    check(w.loadScene(s, &error), "Car scene loads with an independent traction/steering configuration");
    call(w, "motor_target", {"A", "90", "35", "1"});
    advance(w, .8);
    auto car = w.snapshot()["car"].toObject();
    check(std::abs(car["steering"].toDouble() - 30) < .001,
          "Steering gear ratio maps the motor encoder to road-wheel angle");
    check(w.snapshot()["x"].toDouble() == 1000 && w.snapshot()["y"].toDouble() == 1000 &&
              w.snapshot()["angle"].toDouble() == 0,
          "Steering alone turns the wheels without rotating or moving the chassis");
    const auto angles = car["wheelAngles"].toArray();
    check(angles[1].toDouble() > angles[0].toDouble() && angles[0].toDouble() > 0,
          "Ackermann geometry gives the inner front wheel a larger steering angle");
    call(w, "encoder_reset", {"A"});
    advance(w, .05);
    check(std::abs(w.snapshot()["car"].toObject()["steering"].toDouble() - 30) < .001,
          "Resetting the steering encoder does not snap physical wheels back to centre");
    w.loadScene(s);
    call(w, "motor", {"A", "100"});
    advance(w, 1);
    check(std::abs(w.snapshot()["car"].toObject()["steering"].toDouble() - 35) < .001 &&
              std::abs(call(w, "encoder", {"A"}).toDouble() - 105) < .001,
          "Steering mechanical stops clamp both wheel geometry and accepted shaft travel");
    call(w, "motor", {"A", "-50"});
    advance(w, 1.5);
    check(w.snapshot()["car"].toObject()["steering"].toDouble() < -34.9,
          "The steering motor can reverse away from its mechanical stop");
    w.loadScene(s);
    call(w, "motor", {"B", "60"});
    advance(w, .01);
    const double first = w.snapshot()["car"].toObject()["speed"].toDouble();
    check(first > 0 && first < 20, "Car acceleration is finite from rest");
    advance(w, .8);
    check(w.snapshot()["x"].toDouble() > 1100 && std::abs(w.snapshot()["angle"].toDouble()) < .001,
          "Traction alone propels a centred car straight forward");
    call(w, "motor_stop", {"B", "1"});
    const double before = w.snapshot()["x"].toDouble();
    advance(w, .01);
    check(w.snapshot()["x"].toDouble() > before, "A moving car has a finite braking distance");
    advance(w, .5);
    check(w.snapshot()["car"].toObject()["speed"].toDouble() == 0, "Braking brings car speed to zero");
    call(w, "motor", {"B", "-50"});
    const double reverseFrom = w.snapshot()["x"].toDouble();
    advance(w, .8);
    check(w.snapshot()["x"].toDouble() < reverseFrom - 80, "Car traction supports reverse movement");
    for (int sign : {1, -1}) {
        w.loadScene(s);
        call(w, "motor_target", {"A", "60", "40", "1"});
        advance(w, .5);
        call(w, "motor", {"B", QString::number(40 * sign)});
        advance(w, 1);
        const auto state = w.snapshot();
        const auto c = state["car"].toObject();
        check(state["angle"].toDouble() * sign > 5,
              "Reverse changes yaw direction for the same steering pose");
        const double predicted =
            c["speed"].toDouble() * std::tan(studio::RobotGeometry::radians(c["steering"].toDouble())) / 216;
        check(std::abs(studio::RobotGeometry::radians(c["yaw"].toDouble()) - predicted) < .01,
              "Rear-axle car kinematics follows steering curvature rather than tank-wheel difference");
    }
    for (bool explicitPort : {false, true}) {
        auto reversed = physicsScene(true);
        auto robot = reversed["robots"].toArray()[0].toObject();
        auto d = robot["drive"].toObject();
        d["reverseTraction"] = true;
        d["reverseSteering"] = true;
        robot["drive"] = d;
        if (explicitPort)
            robot["motorReverse"] = QJsonObject{{"A", true}, {"B", true}};
        reversed["robots"] = QJsonArray{robot};
        w.loadScene(reversed);
        call(w, "motor", {"A", "30"});
        call(w, "motor", {"B", "30"});
        advance(w, .3);
        check(w.snapshot()["car"].toObject()["steering"].toDouble() < 0 &&
                  w.snapshot()["x"].toDouble() < 1000,
              "Car port reverse and legacy aliases apply one inversion rather than cancel each other");
    }
    const auto chassis = studio::RobotGeometry::path(
        studio::RobotGeometry::carParts(physicsScene(true)["robots"].toArray()[0].toObject(), 0));
    check(!chassis.contains({120, 0}) && chassis.contains({152, 0}),
          "Studio-derived car chassis retains the open nose while its front bumper remains solid");

    double openSpeed = 0, openCurvature = 0;
    for (bool differential : {true, false}) {
        auto config = s["robots"].toArray()[0].toObject();
        auto drive = config["drive"].toObject();
        drive["differential"] = differential;
        config["drive"] = drive;
        s["robots"] = QJsonArray{config};
        w.loadScene(s);
        call(w, "motor_target", {"A", "90", "50", "1"});
        advance(w, .5);
        call(w, "motor", {"B", "80"});
        advance(w, .8);
        const auto c = w.snapshot()["car"].toObject();
        const auto wheels = c["wheelSpeeds"].toArray();
        const auto slip = c["slip"].toArray();
        if (differential) {
            openSpeed = c["speed"].toDouble();
            openCurvature = std::abs(c["yaw"].toDouble() / openSpeed);
            check(wheels[0].toDouble() - wheels[1].toDouble() > 10,
                  "An open differential makes the outer left rear wheel faster in a right turn");
            check(std::abs(slip[0].toDouble()) + std::abs(slip[1].toDouble()) < .0001,
                  "Open differential avoids forced equal-wheel scrub");
        } else {
            check(wheels[0].toDouble() == wheels[1].toDouble(),
                  "A locked rear axle constrains both rear-wheel speeds equally");
            check(std::abs(slip[0].toDouble()) + std::abs(slip[1].toDouble()) > 10,
                  "A locked rear axle develops tyre scrub in a turn");
            check(c["speed"].toDouble() < openSpeed &&
                      std::abs(c["yaw"].toDouble() / c["speed"].toDouble()) < openCurvature,
                  "Locked-axle scrub reduces speed and increases understeer");
        }
    }
    s = physicsScene(true);
    s["items"] =
        QJsonArray{QJsonObject{{"type", "wall"}, {"x", 1400}, {"y", 600}, {"width", 3}, {"height", 800}}};
    w.loadScene(s);
    call(w, "motor", {"B", "80"});
    advance(w, 2);
    check(w.snapshot()["blocked"].toBool() && w.snapshot()["x"].toDouble() < 1244.21,
          "A car reaches the wall without tank-style rotation or penetration");
    const double wallPosition = w.snapshot()["x"].toDouble();
    call(w, "motor", {"B", "-40"});
    advance(w, .8);
    check(w.snapshot()["x"].toDouble() < wallPosition - 50 && !w.snapshot()["blocked"].toBool(),
          "A car can back away from a wall");
    s = physicsScene(true);
    s["items"] =
        QJsonArray{QJsonObject{{"type", "wall"}, {"x", 1070}, {"y", 1097}, {"width", 40}, {"height", 3}}};
    w.loadScene(s);
    call(w, "motor", {"A", "70"});
    advance(w, .8);
    check(w.snapshot()["car"].toObject()["steeringBlocked"].toBool() &&
              w.snapshot()["car"].toObject()["steering"].toDouble() < 35,
          "A thin wall can stop a front wheel during steering at rest");
    auto bad = physicsScene(true);
    auto config = bad["robots"].toArray()[0].toObject();
    auto drive = config["drive"].toObject();
    drive["steeringRatio"] = 0;
    config["drive"] = drive;
    bad["robots"] = QJsonArray{config};
    check(!w.loadScene(bad, &error), "Invalid zero steering transmission is rejected before integration");

    QJsonObject fixed{
        {"type", "fixed"},
        {"x", 62},
        {"shape", "large"},
        {"width", 88},
        {"length", 64},
        {"polygons",
         QJsonArray{
             QJsonArray{QJsonArray{-4, -44}, QJsonArray{64, -44}, QJsonArray{64, -36}, QJsonArray{-4, -36}},
             QJsonArray{QJsonArray{-4, 36}, QJsonArray{64, 36}, QJsonArray{64, 44}, QJsonArray{-4, 44}},
             QJsonArray{QJsonArray{-4, -44}, QJsonArray{4, -44}, QJsonArray{4, 44}, QJsonArray{-4, 44}}}}};
    s = physicsScene(false, fixed);
    s["items"] = QJsonArray{QJsonObject{{"type", "ball"}, {"x", 1100}, {"y", 1000}, {"radius", 10}}};
    w.loadScene(s);
    advance(w, .05);
    check(w.state()["items"].toArray()[0].toObject()["x"].toDouble() == 1100 &&
              w.state()["items"].toArray()[0].toObject()["y"].toDouble() == 1000,
          "Empty space between passive-claw fingers is not filled by its bounding rectangle");
    s["items"] = QJsonArray{QJsonObject{{"type", "can"}, {"x", 1110}, {"y", 1040}, {"radius", 10}}};
    w.loadScene(s);
    advance(w, .05);
    check(std::abs(w.state()["items"].toArray()[0].toObject()["y"].toDouble() - 1040) > 1,
          "A passive-claw finger has solid contact independently of the chassis");

    QJsonObject gripper{{"type", "gripper"},
                        {"port", "A"},
                        {"x", 62},
                        {"y", 0},
                        {"angle", 0},
                        {"width", 88},
                        {"length", 64},
                        {"maxOpening", 70},
                        {"ratio", 1},
                        {"initialAngle", 0},
                        {"jawPoints", QJsonArray{QJsonArray{0, 0}, QJsonArray{64, 0}}}};
    s = physicsScene(false, gripper);
    s["items"] = QJsonArray{QJsonObject{{"type", "can"}, {"x", 1118}, {"y", 1000}, {"radius", 20}}};
    w.loadScene(s);
    call(w, "motor_target", {"A", "200", "35", "1"});
    advance(w, 1.2);
    check(w.state()["items"].toArray()[0].toObject()["heldBy"].toInt(-1) == 0,
          "A closing gripper holds a prop only when both physical fingers contact it");
    const double heldJoint = w.snapshot()["mechanismAngle"].toDouble();
    call(w, "encoder_reset", {"A"});
    advance(w, .02);
    check(std::abs(w.snapshot()["mechanismAngle"].toDouble() - heldJoint) < .001,
          "Encoder reset preserves physical gripper pose");
    call(w, "motor", {"A", "-35"});
    advance(w, .2);
    check(w.state()["items"].toArray()[0].toObject()["heldBy"].toInt(-1) == -1,
          "Opening the gripper releases its held prop");
    w.loadScene(physicsScene(false, gripper));
    call(w, "motor", {"A", "100"});
    advance(w, 1);
    check(std::abs(w.snapshot()["mechanismAngle"].toDouble() - 70) < .001 &&
              std::abs(call(w, "encoder", {"A"}).toDouble() - 70) < .001,
          "Empty gripper closure stops at its mechanical limit and clamps the encoder");
    call(w, "motor", {"A", "-80"});
    advance(w, 1);
    check(std::abs(w.snapshot()["mechanismAngle"].toDouble()) < .001, "A gripper can reopen from the stop");

    // The supplied LEGO part has 24 mm gear spacing and bent fingers, unlike
    // the wider reference fixture above. This checks the actual piece defaults.
    QJsonObject legoGripper{{"type", "gripper"}, {"port", "A"},       {"x", 62},    {"width", 24},
                            {"length", 64},      {"maxOpening", 120}, {"ratio", 1}, {"initialAngle", 0}};
    const double minimumOpening = studio::RobotGeometry::gripperMinimumOpening(legoGripper);
    check(minimumOpening > 35 && minimumOpening < 45,
          "Bent LEGO fingers have a measured nonzero self-contact angle");
    const double limit = studio::RobotGeometry::mechanismLimit(legoGripper);
    auto closed = studio::RobotGeometry::gripperFingersAt(legoGripper, 60 - limit);
    check(!studio::RobotGeometry::path({closed[0]}).intersects(studio::RobotGeometry::path({closed[1]})),
          "LEGO gripper mechanical stop prevents its bent fingers crossing through each other");
    s = physicsScene(false, legoGripper);
    s["items"] = QJsonArray{QJsonObject{{"type", "can"}, {"x", 1106}, {"y", 1000}, {"radius", 33}}};
    w.loadScene(s);
    call(w, "motor", {"A", "40"});
    advance(w, .8);
    check(w.state()["items"].toArray()[0].toObject()["heldBy"].toInt(-1) == 0,
          "The supplied 24 mm LEGO gripper can grasp a standard 66 mm can through actual finger contact");
    s["items"] =
        QJsonArray{QJsonObject{{"type", "can"}, {"x", 1106}, {"y", 1000}, {"radius", 33}},
                   QJsonObject{{"type", "wall"}, {"x", 1210}, {"y", 800}, {"width", 3}, {"height", 400}}};
    w.loadScene(s);
    call(w, "motor", {"A", "40"});
    advance(w, .8);
    call(w, "motor", {"B", "60"});
    call(w, "motor", {"C", "60"});
    advance(w, 1);
    const auto heldCan = w.state()["items"].toArray()[0].toObject();
    check(heldCan["x"].toDouble() + 33 <= 1210.001 && w.snapshot()["blocked"].toBool(),
          "A held can stops the carrying robot at a wall instead of stretching the grasp through it");
    auto closedConfig = legoGripper;
    closedConfig["maxOpening"] = 0;
    check(w.loadScene(physicsScene(false, closedConfig), &error),
          "Zero requested opening is accepted as a physically closed LEGO pose");
    check(w.snapshot()["mechanismState"].toObject()["actualOpening"].toDouble() >= minimumOpening - .001,
          "The state reports actual opening when an impossible requested angle is physically clamped");
    call(w, "motor", {"A", "100"});
    advance(w, .2);
    check(std::abs(w.snapshot()["mechanismAngle"].toDouble()) < .001,
          "A zero-opening LEGO gripper cannot drive its fingers through each other");

    QJsonObject kicker{{"type", "kicker"},        {"port", "A"},        {"x", 90},   {"y", 0}, {"angle", 0},
                       {"lengthPreset", "short"}, {"initialAngle", 45}, {"ratio", 1}};
    w.loadScene(physicsScene(false, kicker));
    call(w, "motor_target", {"A", "1080", "55", "1"});
    advance(w, 2.2);
    check(std::abs(w.snapshot()["mechanismAngle"].toDouble() - 1125) < .001,
          "A kicker can complete several turns while retaining its independent starting angle");
    call(w, "encoder_reset", {"A"});
    advance(w, .03);
    check(std::abs(w.snapshot()["mechanismAngle"].toDouble() - 1125) < .001,
          "Resetting kicker encoder does not change shaft pose");
    call(w, "motor_target", {"A", "-720", "50", "1"});
    advance(w, 1.6);
    check(std::abs(w.snapshot()["mechanismAngle"].toDouble() - 405) < .001,
          "A kicker rotates for multiple turns in reverse");
    kicker["initialAngle"] = 0;
    s = physicsScene(false, kicker);
    s["items"] =
        QJsonArray{QJsonObject{{"type", "wall"}, {"x", 1118}, {"y", 1010}, {"width", 4}, {"height", 2}}};
    w.loadScene(s);
    call(w, "motor", {"A", "100"});
    advance(w, .6);
    check(w.snapshot()["mechanismState"].toObject()["blocked"].toBool() &&
              w.snapshot()["mechanismAngle"].toDouble() < 90,
          "A fast kicker sweep cannot skip through a thin wall");
    const double wallJoint = w.snapshot()["mechanismAngle"].toDouble();
    call(w, "motor", {"A", "-40"});
    advance(w, .1);
    check(w.snapshot()["mechanismAngle"].toDouble() < wallJoint - 5,
          "A blocked kicker can reverse away from contact");
    kicker["initialAngle"] = 0;
    s = physicsScene(false, kicker);
    s["items"] = QJsonArray{QJsonObject{{"type", "ball"}, {"x", 1135}, {"y", 1020}, {"radius", 8}}};
    w.loadScene(s);
    call(w, "motor", {"A", "60"});
    advance(w, .1);
    auto ball = w.state()["items"].toArray()[0].toObject();
    check(std::hypot(ball["vx"].toDouble(), ball["vy"].toDouble()) > 30,
          "Kicker contact transfers tangential shaft velocity to a ball");
    for (int sign : {1, -1}) {
        auto strike = kicker;
        strike["ratio"] = .1;
        s = physicsScene(false, strike);
        s["items"] =
            QJsonArray{QJsonObject{{"type", "ball"}, {"x", 1135}, {"y", 1000 + 20 * sign}, {"radius", 8}}};
        w.loadScene(s);
        call(w, "motor", {"A", QString::number(60 * sign)});
        bool contacted = false;
        double impactY = 0;
        for (int n = 0; n < 40; ++n) {
            w.step(.002);
            const auto ball = w.state()["items"].toArray()[0].toObject();
            if (std::hypot(ball["vx"].toDouble(), ball["vy"].toDouble()) > 30) {
                contacted = true;
                impactY = ball["vy"].toDouble();
                break;
            }
        }
        check(contacted && impactY * sign > 0,
              "The first kicker impact follows the signed angular velocity at its point of contact");
    }
    auto fastKicker = kicker;
    fastKicker["ratio"] = .1;
    s = physicsScene(false, fastKicker);
    s["items"] =
        QJsonArray{QJsonObject{{"type", "ball"}, {"x", 1135}, {"y", 1020}, {"radius", 8}},
                   QJsonObject{{"type", "wall"}, {"x", 0}, {"y", 1100}, {"width", 6000}, {"height", 1}}};
    w.loadScene(s);
    call(w, "motor", {"A", "100"});
    double fastest = 0;
    bool crossed = false;
    for (int n = 0; n < 60; ++n) {
        w.step(.01);
        const auto ball = w.state()["items"].toArray()[0].toObject();
        fastest = std::max(fastest, std::hypot(ball["vx"].toDouble(), ball["vy"].toDouble()));
        if (ball["y"].toDouble() > 1092.001)
            crossed = true;
    }
    check(fastest > 500 && !crossed, "A fast kicked ball cannot tunnel through a one-millimetre wall");
    check(studio::RobotGeometry::kickerPoints(QJsonObject{{"lengthPreset", "long"}}).first().x() == 0 &&
              studio::RobotGeometry::kickerPoints(QJsonObject{{"lengthPreset", "long"}}).last().x() == 104 &&
              studio::RobotGeometry::kickerPoints(QJsonObject{{"lengthPreset", "extraLong"}}).first().x() == 0 &&
              studio::RobotGeometry::kickerPoints(QJsonObject{{"lengthPreset", "extraLong"}}).last().x() == 136,
          "Long LEGO beams pivot at the base hole and extend forward past their joining pins");
    for (const auto &preset : {"short", "medium", "long", "extraLong"}) {
        auto tool = kicker;
        tool["lengthPreset"] = preset;
        auto r = physicsScene(false, tool)["robots"].toArray()[0].toObject();
        const auto parts = studio::RobotGeometry::mechanismParts(r, 0);
        check(parts.size() >= 3, "All four LEGO kicker lengths provide solid segmented geometry");
    }
    s = physicsScene(false);
    s["fieldOriginX"] = 800;
    s["fieldOriginY"] = 800;
    s["width"] = 600;
    s["height"] = 500;
    s["items"] = QJsonArray{QJsonObject{
        {"type", "rect"}, {"x", 1000}, {"y", 1000}, {"width", 60}, {"height", 60}, {"color", "#000000"}}};
    auto originRobot = s["robots"].toArray()[0].toObject();
    originRobot["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "color"}, {"x", 10}, {"y", 10}}};
    s["robots"] = QJsonArray{originRobot};
    check(w.loadScene(s, &error),
          "An offset compact field loads without translating robot or task coordinates");
    check(call(w, "color_reflected", {"1"}).toDouble() < 15,
          "Floor sampling applies the compact field origin");
    call(w, "motor", {"B", "-70"});
    call(w, "motor", {"C", "-70"});
    advance(w, 1.5);
    check(w.snapshot()["x"].toDouble() >= 862 && w.snapshot()["blocked"].toBool(),
          "Compact field collision bounds use fieldOrigin rather than world zero");
    const auto saved = w.scene();
    check(w.loadScene(saved, &error), "Compact field origins survive scene round trip");
}
} // namespace

int main(int argc, char **argv) {
    studio::test::installDiagnostics();
    QGuiApplication app(argc, argv);
    studio::test::checkpoint("application initialized");
    World w;
    studio::test::checkpoint("world constructed");
    check(call(w, "color_reflected", {"1"}).toDouble() < 15, "Initial color sensor is on the black line");
    call(w, "motor", {"B", "50"});
    call(w, "motor", {"C", "50"});
    advance(w, .5);
    check(w.snapshot()["x"].toDouble() > 590, "Equal motors move robot forward");
    check(std::abs(w.snapshot()["y"].toDouble() - 500) < .01, "Ideal equal motors do not drift");
    check(call(w, "encoder", {"B"}).toDouble() > 200, "Encoder accumulates motor angle");
    call(w, "motor_stop", {"B", "1"});
    call(w, "motor_stop", {"C", "1"});
    const double stopped = w.snapshot()["x"].toDouble();
    advance(w, .1);
    check(std::abs(w.snapshot()["x"].toDouble() - stopped) < .001, "Braking stops both wheels");
    check(std::abs(call(w, "time").toDouble() - 600) < .1, "Time follows world steps in milliseconds");
    w.reset();
    call(w, "motor_degrees", {"A", "30", "90", "1"});
    advance(w, 1);
    check(std::abs(call(w, "encoder", {"A"}).toDouble() - 90) < .001, "Target motor angle reached exactly");
    check(!call(w, "motor_busy", {"A"}).toBool(), "Target releases busy flag");
    call(w, "motor_speed", {"A", "300"});
    advance(w, .1);
    w.stopAll();
    const double safeEncoder = call(w, "encoder", {"A"}).toDouble();
    advance(w, .1);
    check(std::abs(call(w, "encoder", {"A"}).toDouble() - safeEncoder) < .001,
          "Global emergency stop also cancels regulated motor speed");
    w.reset();
    call(w, "motor", {"B", "30"});
    call(w, "motor", {"C", "-30"});
    advance(w, .5);
    check(call(w, "gyro_angle", {"3"}).toDouble() > 40, "Counter rotation changes gyro angle");
    call(w, "gyro_reset", {"3"});
    check(std::abs(call(w, "gyro_angle", {"3"}).toDouble()) < .001, "Gyro reset uses a relative zero");
    QString error;
    w.command(0, "ultrasonic", {"1"}, &error);
    check(!error.isEmpty(), "Incorrect sensor type returns a useful error");
    auto scene = World::defaultScene("empty");
    auto robots = scene["robots"].toArray();
    auto r = robots[0].toObject();
    r["x"] = 500;
    r["y"] = 500;
    robots[0] = r;
    scene["robots"] = robots;
    scene["items"] = QJsonArray{QJsonObject{
        {"type", "wall"}, {"x", 1000}, {"y", 300}, {"width", 30}, {"height", 400}, {"color", "#aaaaaa"}}};
    check(w.loadScene(scene, &error), "Wall scene loads");
    check(std::abs(call(w, "ultrasonic", {"2"}).toDouble() - 41) < .1,
          "Sonar detects wall surface in centimetres");
    check(call(w, "color_reflected", {"1"}).toDouble() > 90, "White floor reflects more than black line");
    check(call(w, "color_rgb", {"1"}).toString().section(',', 0, 0).toInt() > 950,
          "RGB uses EV3 nominal raw scale up to1020");
    call(w, "motor", {"B", "100"});
    call(w, "motor", {"C", "100"});
    advance(w, 2);
    check(w.snapshot()["x"].toDouble() < 925, "Robot cannot cross a solid wall");
    check(w.snapshot()["blocked"].toBool(), "Collision is exposed as blocked state");
    check(call(w, "touch", {"4"}).toBool(), "Front touch sensor triggers at a collision");
    check(call(w, "encoder", {"B"}).toDouble() > 1000, "Blocked wheel can keep rotating in planar model");
    w.loadScene(World::defaultScene("empty"));
    const int second = w.addRobot();
    check(second == 1, "Second robot gets a unique identifier");
    call(w, "mail_connect", {"*"}, 1);
    call(w, "mail_connect", {"1"});
    call(w, "mail_send", {"greeting", "text", "Привет, EV3"});
    check(call(w, "mail_available", {"greeting"}, 1).toInt() == 1, "Message arrives in peer mailbox");
    check(call(w, "mail_read", {"greeting", "text"}, 1).toString() == QString::fromUtf8("Привет, EV3"),
          "Mailbox preserves UTF-8 text");
    check(call(w, "mail_available", {"greeting"}, 1).toInt() == 0, "Reading consumes one mailbox message");
    call(w, "watch", {"speed", "42.5"});
    check(w.snapshot()["watch"].toObject()["speed"].toDouble() == 42.5, "Watch stores numeric values");
    call(w, "screen_text", {"1", "2", "Тест"});
    check(w.snapshot()["screen"].toArray().size() == 1, "Virtual screen retains text coordinates");
    call(w, "tone", {"440", "200", "50"});
    check(w.snapshot()["tone"].toObject()["active"].toBool(), "Tone exposes sound-wave lifetime");
    advance(w, .25);
    check(!w.snapshot()["tone"].toObject()["active"].toBool(),
          "Sound-wave lifetime expires in simulation time");
    {
        // 8000 frames per second * two channels * two bytes per sample =
        // 32000 PCM bytes per second. A sample-rate divisor would wait 4 s.
        QByteArray stereo(44 + 32000, char(0));
        auto u16 = [&](int offset, quint16 value) {
            stereo[offset] = char(value & 255); stereo[offset + 1] = char(value >> 8);
        };
        auto u32 = [&](int offset, quint32 value) {
            u16(offset, quint16(value)); u16(offset + 2, quint16(value >> 16));
        };
        stereo.replace(0, 4, "RIFF"); u32(4, quint32(stereo.size() - 8));
        stereo.replace(8, 8, "WAVEfmt "); u32(16, 16); u16(20, 1); u16(22, 2);
        u32(24, 8000); u32(28, 32000); u16(32, 4); u16(34, 16);
        stereo.replace(36, 4, "data"); u32(40, 32000);
        QTemporaryFile wav;
        check(wav.open() && wav.write(stereo) == stereo.size() && wav.flush(),
              "Stereo 16-bit WAV timing fixture is written");
        int requestedMs = -1;
        const auto connection = QObject::connect(&w, &World::soundRequested,
            [&](int, const QString &, int, int milliseconds, int) { requestedMs = milliseconds; });
        const double started = w.simulationTime();
        check(call(w, "sound_file", {wav.fileName()}).toBool() && requestedMs == 1000 &&
                  std::abs(w.snapshot()["tone"].toObject()["until"].toDouble() - started * 1000 - 1000) < .001,
              "Stereo 16-bit WAV uses PCM byteRate for the simulated wait and playback request");
        advance(w, .999);
        check(w.snapshot()["tone"].toObject()["active"].toBool(), "WAV remains active until its actual final frame");
        advance(w, .002);
        check(!w.snapshot()["tone"].toObject()["active"].toBool(), "Stereo WAV expires after one second, without a fourfold wait");
        QObject::disconnect(connection);
    }
    w.setButton(0, 4, true);
    check(call(w, "buttons").toInt() == 4, "Virtual button enters runtime state");
    w.setButton(0, 4, false);
    auto bad = w.scene();
    auto duplicate = bad["robots"].toArray();
    duplicate[1] = duplicate[0];
    bad["robots"] = duplicate;
    check(!w.loadScene(bad, &error), "Duplicate robot identifiers rejected");
    check(w.state()["robots"].toArray().size() == 2, "Invalid scene cannot replace current scene");
    for (const QString &rightPort : {QString("b"), QString("1")}) {
        auto invalidPorts = World::defaultScene("empty");
        auto invalidRobots = invalidPorts.value("robots").toArray();
        auto invalidRobot = invalidRobots.at(0).toObject();
        invalidRobot["leftPort"] = "B";
        invalidRobot["rightPort"] = rightPort;
        invalidRobots[0] = invalidRobot;
        invalidPorts["robots"] = invalidRobots;
        check(!w.loadScene(invalidPorts, &error), "Aliases of one wheel port are rejected");
        check(w.state().value("robots").toArray().size() == 2,
              "Rejected wheel port aliases preserve the active world");
    }
    scene = World::defaultScene("empty");
    robots = scene["robots"].toArray();
    r = robots[0].toObject();
    r["x"] = 500;
    r["y"] = 500;
    robots[0] = r;
    scene["robots"] = robots;
    scene["items"] = QJsonArray{
        QJsonObject{{"type", "ball"}, {"x", 650}, {"y", 500}, {"radius", 25}, {"color", "#ee2222"}}};
    w.loadScene(scene);
    call(w, "motor", {"B", "40"});
    call(w, "motor", {"C", "40"});
    advance(w, 1);
    check(w.state()["items"].toArray()[0].toObject()["x"].toDouble() > 700, "Robot pushes a movable ball");
    // Ordered round-trip maze: reaching green cannot finish before returning home.
    scene = World::defaultScene("empty");
    robots = scene["robots"].toArray();
    r = robots[0].toObject();
    r["x"] = 350;
    r["y"] = 500;
    robots[0] = r;
    scene["robots"] = robots;
    scene["task"] = QJsonObject{{"kind", "mazeReturn"}, {"finishZone", "finish"}};
    scene["courseRules"] = QJsonObject{{"type", "mazeReturn"},
                                       {"maxSize", 25},
                                       {"maze", QJsonObject{{"cols", 2},
                                                            {"rows", 1},
                                                            {"cell", 30},
                                                            {"origin", QJsonArray{20, 35}},
                                                            {"path", QJsonArray{0, 1}}}},
                                       {"zoneBindings", QJsonObject{{"home", "home"}}}};
    scene["items"] = QJsonArray{
        QJsonObject{
            {"type", "zone"}, {"id", "home"}, {"x", 200}, {"y", 350}, {"width", 300}, {"height", 300}},
        QJsonObject{{"type", "zone"},
                    {"id", "check-cell-0"},
                    {"x", 200},
                    {"y", 350},
                    {"width", 300},
                    {"height", 300}},
        QJsonObject{
            {"type", "zone"}, {"id", "finish"}, {"x", 500}, {"y", 350}, {"width", 300}, {"height", 300}},
        QJsonObject{{"type", "zone"},
                    {"id", "check-cell-1"},
                    {"x", 500},
                    {"y", 350},
                    {"width", 300},
                    {"height", 300}}};
    w.loadScene(scene);
    call(w, "motor", {"B", "70"});
    call(w, "motor", {"C", "70"});
    for (int i = 0; i < 200 && w.snapshot()["x"].toDouble() < 650; ++i)
        w.step(.01);
    call(w, "stop_all");
    check(!w.state()["taskResult"].toObject()["finished"].toBool(),
          "Maze green zone only starts return phase");
    call(w, "motor", {"B", "-70"});
    call(w, "motor", {"C", "-70"});
    for (int i = 0; i < 200 && !w.state()["taskResult"].toObject()["finished"].toBool(); ++i)
        w.step(.01);
    check(w.state()["taskResult"].toObject()["finished"].toBool(),
          "Round-trip maze finishes after returning home");
    check(w.state()["taskResult"].toObject()["score"].toInt() > 0, "Maze score counts shortest-path cells");
    // A correct macro-ring result requires clearing white cans, preserving black.
    scene = World::defaultScene("empty");
    robots = scene["robots"].toArray();
    r = robots[0].toObject();
    r["x"] = 400;
    r["y"] = 500;
    robots[0] = r;
    scene["robots"] = robots;
    scene["task"] = QJsonObject{{"kind", "ringMacro"}};
    scene["courseRules"] = QJsonObject{{"type", "ringMacro"},
                                       {"maxSize", 20},
                                       {"ring", QJsonObject{{"cx", 40}, {"cy", 50}, {"radius", 30}}},
                                       {"white", QJsonArray{"white"}},
                                       {"black", QJsonArray{"black"}}};
    scene["items"] =
        QJsonArray{QJsonObject{{"type", "can"}, {"id", "white"}, {"x", 850}, {"y", 500}, {"radius", 33}},
                   QJsonObject{{"type", "can"}, {"id", "black"}, {"x", 400}, {"y", 700}, {"radius", 33}}};
    w.loadScene(scene);
    advance(w, 2.1);
    check(w.state()["taskResult"].toObject()["finished"].toBool(),
          "Macro ring detects cleared white and untouched black cans");
    check(w.state()["taskResult"].toObject()["blackOutside"].toInt() == 0,
          "Macro ring preserves black can count");
    // A route cannot finish immediately just because start and finish overlap.
    scene = World::defaultScene("empty");
    robots = scene["robots"].toArray();
    r = robots[0].toObject();
    r["x"] = 500;
    r["y"] = 500;
    robots[0] = r;
    scene["robots"] = robots;
    scene["task"] = QJsonObject{{"kind", "wide"}, {"finishZone", "finish"}};
    scene["courseRules"] =
        QJsonObject{{"type", "wide"}, {"route", QJsonArray{QJsonArray{80, 50, 8}, QJsonArray{50, 50, 8}}}};
    scene["items"] = QJsonArray{QJsonObject{
        {"type", "zone"}, {"id", "finish"}, {"x", 350}, {"y", 350}, {"width", 300}, {"height", 300}}};
    w.loadScene(scene);
    advance(w, .2);
    check(!w.state()["taskResult"].toObject()["finished"].toBool(),
          "Line finish requires visiting the ordered route");
    call(w, "motor", {"B", "70"});
    call(w, "motor", {"C", "70"});
    for (int i = 0; i < 200 && w.snapshot()["x"].toDouble() < 800; ++i)
        w.step(.01);
    call(w, "motor", {"B", "-70"});
    call(w, "motor", {"C", "-70"});
    for (int i = 0; i < 200 && !w.state()["taskResult"].toObject()["finished"].toBool(); ++i)
        w.step(.01);
    check(w.state()["taskResult"].toObject()["finished"].toBool(),
          "Line finishes after the complete ordered route");
    scene = World::defaultScene("empty");
    scene["training"] = true;
    scene["task"] = QJsonObject{
        {"kind", "custom"},
        {"nodes",
         QJsonArray{QJsonObject{
             {"tag", "init"},
             {"children", QJsonArray{QJsonObject{
                              {"tag", "fail"},
                              {"attrs", QJsonObject{{"message", "This must not run in training"}}}}}}}}}};
    check(w.loadScene(scene, &error), "Training scene loads");
    call(w, "motor", {"B", "40"});
    call(w, "motor", {"C", "40"});
    advance(w, .2);
    const auto training = w.state()["taskResult"].toObject();
    check(training["kind"].toString() == "training" && training["score"].toDouble() == 0 &&
              !training["failed"].toBool(),
          "Training disables rules, failure conditions and score");
    const double lockedX = w.snapshot()["x"].toDouble(), lockedTime = w.snapshot()["time"].toDouble();
    w.setFieldLocked(true);
    check(w.scene()["fieldLocked"].toBool() && w.snapshot()["x"].toDouble() == lockedX &&
              w.snapshot()["time"].toDouble() == lockedTime,
          "Changing field lock preserves live positions and clock");
    w.setFieldLocked(false);
    check(!w.scene()["fieldLocked"].toBool(), "Field lock can be removed without reloading a scene");
    if (argc > 1) {
        QDir dir(QString::fromLocal8Bit(argv[1]));
        QFile catalogue(dir.filePath("catalog.json"));
        check(catalogue.open(QIODevice::ReadOnly), "Field catalogue opens");
        const auto fields = QJsonDocument::fromJson(catalogue.readAll()).array();
        check(fields.size() == 22, "22 adapted ZMROBO fields in catalogue");
        for (const auto &v : fields) {
            const auto entry = v.toObject();
            studio::test::checkpoint(qPrintable("loading field " + entry["id"].toString()));
            QFile file(dir.filePath(entry["file"].toString()));
            check(file.open(QIODevice::ReadOnly), "Preset file opens");
            const auto s = QJsonDocument::fromJson(file.readAll()).object();
            check(w.loadScene(s, &error), qPrintable(entry["id"].toString() + ": " + error));
            check(!w.state()["robots"].toArray().isEmpty(), "Preset has at least one EV3");
            advance(w, .01);
        }
        parkingMarkingChecks(dir);
    }
    robotPhysicsChecks();
    movingCourseObstacleChecks();
    lineFollowingChecks();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
