#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include <QGuiApplication>
#include <cmath>
#include <iostream>
using namespace studio;
static int checks = 0, failures = 0;

static void check(bool okay, const char *message) {
    ++checks;
    if (!okay) {
        ++failures;
        std::cerr << "FAIL " << message << '\n';
    }
}

static bool near(double a, double b, double epsilon = 1e-6) {
    return std::abs(a - b) < epsilon;
}

static QJsonObject scene() {
    auto field = World::defaultScene("empty");
    field["width"] = 6000;
    field["height"] = 5000;
    field["backgroundColor"] = "#ffffff";
    field["items"] = QJsonArray{};
    QJsonArray sensors;
    sensors.append(QJsonObject{{"port", 1}, {"type", "color"}, {"x", 100}, {"y", 0}});
    sensors.append(QJsonObject{{"port", 6}, {"type", "ultrasonic"}, {"x", 100}, {"y", 0}});
    sensors.append(QJsonObject{{"port", 5},
                               {"type", "touch"},
                               {"x", 100},
                               {"y", 0},
                               {"settings", QJsonObject{{"simulationForce", 35}}}});
    const QJsonObject robot{{"id", 0},   {"platform", "ev3"}, {"controller", "SPIKE"},
                            {"x", 2000}, {"y", 2000},         {"sensors", sensors}};
    field["robots"] = QJsonArray{robot};
    return field;
}

static QJsonValue call(World &w, QString op, QJsonArray args = {}) {
    QString error;
    auto result = w.spikeCommand(0, op, args, &error);
    check(error.isEmpty(), qPrintable(error));
    return result;
}

static void advance(World &w, double seconds) {
    while (seconds > 1e-9) {
        auto dt = std::min(.01, seconds);
        w.step(dt);
        seconds -= dt;
    }
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    World world;
    QString error;
    world.spikeCommand(0, "motor.run", {0, 100}, &error);
    check(!error.isEmpty(), "SPIKE API rejectsEV3");
    check(world.loadScene(scene(), &error), qPrintable(error));
    check(world.spikeMetadata(0)["controller"] == "SPIKE", "SPIKE metadata isolated");
    check(world.spikeMetadata(0)["motorMaxVelocity"].toArray().size() == 6, "six speedprofiles");
    check(call(world, "device.id", {0}).toInt() == 61, "SPIKEcolor deviceid61");
    check(call(world, "device.id", {5}).toInt() == 62, "SPIKEdistance deviceid62");
    check(call(world, "device.id", {4}).toInt() == 63, "SPIKEforce deviceid63");
    check(call(world, "device.id", {3}).toInt() == 49, "SPIKElarge angularmotor id49");
    world.spikeCommand(0, "motor.run", {0, 360}, &error);
    check(!error.isEmpty(), "SPIKEmotor cannotoccupycolorconnector");
    world.zmCommand(0, "motor", {1, 20}, &error);
    check(!error.isEmpty(), "ZMROBO API rejectsSPIKE");
    const auto serial = call(world, "motor.run", {3, 360}).toObject()["serial"].toDouble();
    advance(world, .5);
    check(near(call(world, "motor.velocity", {3}).toDouble(), 360, 1), "motorvelocity isdegreepersecond");
    check(call(world, "motor.relative_position", {3}).toDouble() > 150 &&
              call(world, "motor.relative_position", {3}).toDouble() < 180,
          "actualposition honorsdegreepersecond");
    check(call(world, "motor.duty_cycle", {3}).toInt() < 40, "degreevelocity notpercent duty");
    call(world, "motor.stop", {3, "brake"});
    check(near(call(world, "motor.velocity", {3}).toDouble(), 0), "brakingstops motor");
    check(call(world, "motor.status", {3}).toObject()["serial"].toDouble() > serial,
          "newoperation invalidatespreviousserial");
    call(world, "motor.reset_relative_position", {3, 0});
    const auto initialAbs = call(world, "motor.position", {3}).toDouble();
    call(world, "motor.target", {3, 90, 360, "relative", 0, "brake"});
    check(call(world, "motor.busy", {3}).toBool(), "async targetbusy");
    advance(world, 1);
    check(!call(world, "motor.busy", {3}).toBool(), "async targetcompletes");
    check(near(call(world, "motor.relative_position", {3}).toDouble(), 90), "finite90degrees exact");
    auto absBeforeReset = call(world, "motor.position", {3}).toDouble();
    call(world, "motor.reset_relative_position", {3, 10});
    check(near(call(world, "motor.relative_position", {3}).toDouble(), 10), "relativeorigin canbechanged");
    check(near(call(world, "motor.position", {3}).toDouble(), absBeforeReset),
          "absoluteorientation survivesrelativezero");
    check(initialAbs >= -180 && initialAbs <= 179, "absoluteencoder SPIKEsignedrange");
    call(world, "motor.target", {3, 270, 360, "absolute", 0, "brake"});
    advance(world, 2);
    check(near(call(world, "motor.position", {3}).toDouble(), -90), "absolute270 acceptedandreadsminus90");
    call(world, "motor.target", {3, 0, 360, "absolute", 1, "brake"});
    advance(world, 2);
    check(near(call(world, "motor.position", {3}).toDouble(), 0), "clockwiseabsolute target");
    auto before = call(world, "motor.relative_position", {3}).toDouble();
    call(world, "motor.target", {3, 270, 360, "absolute", 2, "brake"});
    advance(world, 2);
    check(near(call(world, "motor.relative_position", {3}).toDouble(), before - 90),
          "counterclockwisepath correct");
    before = call(world, "motor.relative_position", {3}).toDouble();
    call(world, "motor.target", {3, 0, 360, "absolute", 3, "brake"});
    advance(world, 2);
    check(near(call(world, "motor.relative_position", {3}).toDouble(), before - 270), "longestpath correct");
    call(world, "motor.run_for_time", {3, 100, 360, "brake"});
    advance(world, .1);
    check(!call(world, "motor.busy", {3}).toBool(), "hardware timerfinisheswithoutawait");
    check(near(call(world, "motor.velocity", {3}).toDouble(), 0), "timedbrake appliesatdeadline");
    before = call(world, "motor.relative_position", {3}).toDouble();
    advance(world, .1);
    check(near(call(world, "motor.relative_position", {3}).toDouble(), before),
          "motor staysstopped afterdeadline");
    call(world, "motor.reset_relative_position", {3, 0});
    call(world, "motor.target", {3, 90, 360, "relative", 0, "continue"});
    advance(world, .7);
    check(!call(world, "motor.busy", {3}).toBool() &&
              call(world, "motor.relative_position", {3}).toDouble() > 100,
          "CONTINUEfinishesawaitandkeepsrunning");
    call(world, "motor.stop", {3, "brake"});
    check(call(world, "sensor.read", {0, "color", "reflection"}).toInt() == 100, "SPIKEwhite reflection100");
    check(call(world, "sensor.read", {0, "color", "color"}).toInt() == 10, "SPIKEwhite enum10");
    const auto monitor = world.snapshot()["sensorValues"].toObject();
    check(monitor["1"].toObject()["color"].toInt() == 10 &&
              monitor["1"].toObject()["rgbi"].toArray()[0].toInt() == 1023,
          "SPIKEmonitor usesSPIKEcolorandRGBIunits");
    check(monitor["6"].toObject()["mode"] == "distanceMm" && monitor["5"].toObject()["force"].toInt() == 35,
          "SPIKEmonitor distanceMMandforcepercent");
    auto rgb = call(world, "sensor.read", {0, "color", "rgbi"}).toArray();
    check(rgb == QJsonArray{1023, 1023, 1023, 1023}, "SPIKErawRGBI0to1023");
    check(call(world, "sensor.read", {5, "distance"}).toInt() == -1, "distance nohit isminus1");
    check(call(world, "sensor.read", {4, "force"}).toInt() == 35, "force percent manualcalibration");
    check(call(world, "sensor.read", {4, "force", "pressed"}).toBool(), "force pressboolean");
    auto field = scene();
    field["items"] =
        QJsonArray{QJsonObject{{"type", "wall"}, {"x", 2500}, {"y", 1800}, {"width", 30}, {"height", 400}}};
    check(world.loadScene(field, &error), qPrintable(error));
    check(near(call(world, "sensor.read", {5, "distance"}).toDouble(), 400, 1), "SPIKEdistance inmm");
    field["items"] = QJsonArray{QJsonObject{
        {"type", "rect"}, {"x", 2050}, {"y", 1950}, {"width", 100}, {"height", 100}, {"fill", "#ff0000"}}};
    check(world.loadScene(field, &error), qPrintable(error));
    check(call(world, "sensor.read", {0, "color", "color"}).toInt() == 9, "SPIKEred enum9");
    check(call(world, "sensor.read", {0, "color", "reflection"}).toInt() < 30,
          "SPIKEwhiteLEDreflection notEV3redchannel");
    world.setButton(0, 16, true);
    check(call(world, "hub.button", {0}).toBool(), "SPIKEleft buttonnative");
    check(!call(world, "hub.button", {1}).toBool(), "SPIKEright separate");
    world.setButton(0, 8, true);
    check(call(world, "hub.button", {1}).toBool(), "SPIKEright buttonnative");
    check(call(world, "hub.button_duration", {1}).toInt() >= 1, "newlypressedbutton durationpositive");
    advance(world, .25);
    check(call(world, "hub.button_duration", {1}).toInt() == 250, "SPIKEbutton modelclock holdmilliseconds");
    world.setButton(0, 8, false);
    check(call(world, "hub.button_duration", {1}).toInt() == 0, "releasedbutton durationzero");
    call(world, "hub.display", {"pixel", 2, 3, 75});
    check(world.snapshot()["spike"].toObject()["display"].toArray()[17].toInt() == 75, "native5x5pixelstate");
    QJsonArray image;
    for (int n = 0; n < 25; ++n)
        image.append(n * 4);
    call(world, "hub.display", {"matrix", image});
    check(world.snapshot()["spike"].toObject()["display"].toArray() == image, "matriximage retained");
    call(world, "hub.display", {"clear"});
    check(call(world, "hub.display", {"get_pixel", 2, 3}).toInt() == 0, "matrixclear");
    call(world, "hub.display", {"text", "A", 60});
    check(world.snapshot()["spike"].toObject()["displayText"] == "A", "matrixtextnative");
    call(world, "hub.light", {0, 9, 40});
    auto light = world.snapshot()["spike"].toObject()["statusLight"].toObject();
    check(light["color"].toInt() == 0xff0000 && light["brightness"].toInt() == 40,
          "SPIKEstatuscolor andbrightness");
    call(world, "sensor.output", {5, "distance", QJsonArray{100, 75, 50, 25}});
    check(world.snapshot()["spike"].toObject()["sensorOutputs"].toObject()["5"].toArray()[1].toInt() == 75,
          "SPIKEdistancefourLEDstate");
    check(call(world, "hub.motion", {"acceleration"}).toArray() == QJsonArray{0, 0, 1000},
          "flatstationarygravity mg");
    call(world, "hub.motion", {"reset_yaw", 900});
    check(call(world, "hub.motion", {"tilt_angles"}).toArray()[0].toInt() == 900, "yawreset decidegrees");
    call(world, "hub.motion", {"yaw_face", 3});
    check(call(world, "hub.motion", {"yaw_face"}).toInt() == 3, "yawface settingreadback");
    world.spikeCommand(0, "hub.display", {"matrix", QJsonArray{100}}, &error);
    check(!error.isEmpty(), "invalidmatrix expliciterror");
    world.spikeCommand(0, "motor.target", {3, 90, 0, "relative"}, &error);
    check(!error.isEmpty(), "zero speedfinite targetrejected");
    auto medium = scene();
    auto robots = medium["robots"].toArray();
    auto robot = robots[0].toObject();
    robot["motorTypes"] = QJsonObject{{"D", "medium"}};
    robots[0] = robot;
    medium["robots"] = robots;
    check(world.loadScene(medium, &error), qPrintable(error));
    check(world.spikeMetadata(0)["motorMaxVelocity"].toArray()[3].toInt() == 1110,
          "SPIKEmedium profile185rpm");
    call(world, "motor.run", {3, 1500});
    advance(world, 1);
    check(call(world, "motor.velocity", {3}).toDouble() <= 1110, "SPIKEmedium speedcapped notEV3medium");
    call(world, "motor.stop", {3, "brake"});
    call(world, "motor.reset_relative_position", {3, 0});
    call(world, "motor.run", {3, 1000, 100});
    advance(world, 1);
    check(near(call(world, "motor.velocity", {3}).toDouble(), 100),
          "explicitSPIKEacceleration indegreepersecondsquared");
    check(near(call(world, "motor.relative_position", {3}).toDouble(), 50),
          "rampangleintegratedtrapezoidexact");
    call(world, "motor.stop", {3, "brake"});
    call(world, "motor.reset_relative_position", {3, 0});
    call(world, "motor.target", {3, 360, 360, "relative", 0, "brake", 1000, 1000});
    advance(world, 2);
    check(near(call(world, "motor.relative_position", {3}).toDouble(), 360) &&
              !call(world, "motor.busy", {3}).toBool(),
          "acceleratedtarget brakesandfinishesexact");
    call(world, "motor.stop", {3, "brake"});
    call(world, "motor.reset_relative_position", {3, 0});
    call(world, "motor.run_for_time", {3, 1000, 100, "brake", 1000, 1000});
    advance(world, 1);
    check(near(call(world, "motor.relative_position", {3}).toDouble(), 90),
          "timedSPIKEprofile honorsaccelerationanddeceleration");
    check(near(call(world, "motor.velocity", {3}).toDouble(), 0), "timedprofile zerovelocity atdeadline");
    world.spikeCommand(0, "motor.run", {3, 100, 0}, &error);
    check(!error.isEmpty(), "zeroacceleration rejected");
    check(world.snapshot()["screenWidth"].toInt() == 5 && world.snapshot()["screenHeight"].toInt() == 5,
          "SPIKEdisplaymetadata fivebyfive");

    robot["leftPort"] = QString();
    robot["rightPort"] = QString();
    robot["motorTypes"] = QJsonObject{{"A", "large"}, {"B", "none"}, {"C", "none"}};
    auto otherSensors = robot["sensors"].toArray();
    otherSensors.removeAt(0);
    robot["sensors"] = otherSensors;
    medium["robots"] = QJsonArray{robot};
    check(world.loadScene(medium, &error), qPrintable(error));
    call(world, "motor.run", {0, 360});
    advance(world, .5);
    check(call(world, "motor.relative_position", {0}).toDouble() > 150,
          "an auxiliary motor on A can run with both wheel roles empty");
    check(world.robotConfig(0)["leftPort"].toString("missing").isEmpty() &&
          world.robotConfig(0)["rightPort"].toString("missing").isEmpty(),
          "loading a scene preserves both unassigned wheel roles");
    // An NXT page buffer is a separate native controller protocol.
    auto nxt = World::defaultScene("empty");
    auto nxtr = nxt["robots"].toArray()[0].toObject();
    nxtr["controller"] = "NXT";
    nxtr["sensors"] = QJsonArray{};
    nxt["robots"] = QJsonArray{nxtr};
    check(world.loadScene(nxt, &error), qPrintable(error));
    world.command(0, "nxt_screen_frame", {QString(1600, '0')}, &error);
    check(error.isEmpty(), "NXT800byte bitmap accepted");
    check(world.snapshot()["screenWidth"].toInt() == 100 && world.snapshot()["screenHeight"].toInt() == 64,
          "NXT ownLCD dimensions");
    world.command(0, "screen_text", {"0", "0", "HELLO"}, &error);
    check(error.isEmpty() && world.snapshot()["screenFrame"].toString().size() == 1600,
          "NXT textfallback keepsnativebitmap");
    world.command(0, "screen_frame", {QString(5888, '0')}, &error);
    check(!error.isEmpty(), "NXTcannotreceiveEV3bitmap");
    world.command(0, "nxt_screen_frame", {QString(1600, 'g')}, &error);
    check(!error.isEmpty(), "NXTnonhex bitmaprejected");
    std::cout << checks << " SPIKE native checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
