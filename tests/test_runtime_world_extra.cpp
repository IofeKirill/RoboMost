#include "sim/World.h"
#include "TestDiagnostics.h"
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QFile>
#include <cmath>
#include <iostream>

int main(int argc, char **argv) {
    studio::test::installDiagnostics();
    QGuiApplication app(argc, argv);
    studio::test::checkpoint("application initialized");
    studio::World w;
    studio::test::checkpoint("world constructed");
    int checks = 0;
    auto check = [&](bool ok, const char *what) {
        ++checks;
        studio::test::checkCompleted(checks, what);
        if (!ok) {
            std::cerr << "FAIL " << what << '\n';
            std::exit(1);
        }
    };
    QString error;
    auto call = [&](QString op, QStringList args = QStringList()) {
        auto v = w.command(0, op, args, &error);
        check(error.isEmpty(), qPrintable(op + ": " + error));
        return v;
    };
    auto scene = studio::World::defaultScene("empty");
    scene["batteryVoltage"] = 8.2;
    scene["batteryCurrent"] = .42;
    check(w.loadScene(scene, &error), "scene");
    call("motor_degrees", {"A", "50", "360", "1"});
    for (int i = 0; i < 150; ++i)
        w.step(.01);
    check(std::abs(call("encoder", {"A"}).toDouble() - 360) < .01, "relative target");
    call("motor_target", {"A", "100", "40", "1"});
    check(call("motor_target_get", {"A"}).toDouble() == 100, "absolute target query");
    for (int i = 0; i < 150; ++i)
        w.step(.01);
    check(std::abs(call("encoder", {"A"}).toDouble() - 100) < .01, "absolute target moves backwards");
    call("motor_reverse_set", {"A", "1"});
    check(call("motor_reverse_get", {"A"}).toBool(), "persistent reverse");
    call("motor_speed_percent", {"A", "30"});
    w.step(.2);
    check(call("motor_actual_speed", {"A"}).toDouble() < 0, "reverse direction");
    call("motor_stop", {"A", "1"});
    call("motor_brake_set", {"A", "0"});
    check(!call("motor_brake_get", {"A"}).toBool(), "coast stored");
    check(w.loadScene(scene, &error), "reset scene");
    call("motor_sync", {"B", "C", "0", "50", "continuous", "0"});
    w.step(.2);
    check(call("encoder", {"B"}).toDouble() > 10, "sync continuous moves");
    check(std::abs(call("encoder", {"B"}).toDouble() - call("encoder", {"C"}).toDouble()) < .01,
          "straight sync");
    call("stop_all");
    call("encoder_reset", {"B"});
    call("encoder_reset", {"C"});
    call("motor_sync", {"B", "C", "50", "50", "continuous", "0"});
    w.step(.2);
    check(call("encoder", {"B"}).toDouble() > 10 && std::abs(call("encoder", {"C"}).toDouble()) < .01,
          "ratio50 second stops");
    call("stop_all");
    call("motor_sync", {"B", "C", "100", "50", "continuous", "0"});
    w.step(.2);
    check(call("motor_actual_speed", {"B"}).toDouble() > 0 &&
              call("motor_actual_speed", {"C"}).toDouble() < 0,
          "ratio100 opposing motors");
    call("stop_all");
    call("motor_sync", {"B", "C", "0", "50", "time", "50"});
    w.step(.2);
    check(std::abs(call("motor_actual_speed", {"B"}).toDouble()) < 1, "timed sync stops");
    call("encoder_reset", {"B"});
    call("encoder_reset", {"C"});
    call("motor_sync", {"B", "C", "0", "50", "encoder", "360"});
    for (int i = 0; i < 150; ++i)
        w.step(.01);
    check(std::abs(call("encoder", {"B"}).toDouble() - 360) < .01 &&
              std::abs(call("encoder", {"C"}).toDouble() - 360) < .01,
          "finite sync target");
    w.setButton(0, 16, true);
    w.setButton(0, 16, true);
    w.setButton(0, 16, false);
    check(call("button_press_count", {"16", "0"}).toInt() == 1, "button press edge");
    check(call("button_release_count", {"16", "1"}).toInt() == 1, "button release edge");
    check(call("button_release_count", {"16", "0"}).toInt() == 0, "reset button count");
    call("button_generate", {"2", "1"});
    check(call("buttons").toInt() == 2, "generated press");
    call("button_generate", {"2", "0"});
    call("button_clear");
    check(call("button_press_count", {"2", "0"}).toInt() == 0, "flush events");
    check(std::abs(call("battery_voltage").toDouble() - 8.2) < .001, "battery configured voltage");
    check(std::abs(call("battery_current").toDouble() - .42) < .001, "battery configured current");
    call("power_timer_set", {"15"});
    check(call("power_timer").toInt() == 15, "model power timer");
    QString frame(5888, '0');
    frame[0] = '1';
    call("screen_frame", {frame});
    check(w.snapshot()["screenFrame"].toString() == frame, "framebuffer exact");
    w.command(0, "screen_frame", {QString(5888, 'z')}, &error);
    check(!error.isEmpty(), "reject invalid frame");
    call("screen_clear");
    check(w.snapshot()["screenFrame"].toString().isEmpty(), "legacy clear removes frame");
    int played = 0, stopped = 0;
    QObject::connect(&w, &studio::World::soundRequested, [&](int, const QString &, int hz, int ms, int vol) {
        if (hz == 440 && ms == 100 && vol == 23)
            ++played;
    });
    QObject::connect(&w, &studio::World::soundStopped, [&](int) { ++stopped; });
    call("sound_volume_set", {"23"});
    check(call("sound_volume").toInt() == 23, "sound volume");
    call("tone", {"440", "100", "23"});
    check(played == 1 && call("sound_active").toBool(), "desktop sound request");
    w.step(.11);
    check(!call("sound_active").toBool(), "sound timer");
    call("sound_stop");
    check(stopped == 1, "sound stop signal");
    auto robots = scene["robots"].toArray();
    auto robot = robots[0].toObject();
    robot["sensors"] = QJsonArray{
        QJsonObject{{"port", 1},
                    {"type", "gyro"},
                    {"mode", "angleAndRate"},
                    {"x", 20},
                    {"y", 0},
                    {"settings", QJsonObject{{"zeroAtStart", true}, {"offset", 12}}}},
        QJsonObject{{"port", 2},
                    {"type", "ir"},
                    {"mode", "remoteAdvanced"},
                    {"settings", QJsonObject{{"simulationRemoteAdvanced", QJsonArray{497}}}}},
        QJsonObject{{"port", 3},
                    {"type", "energy"},
                    {"mode", "all"},
                    {"settings", QJsonObject{{"simulationValues", QJsonArray{5, .1, 4, .2, 3, .5, .8}}}}},
        QJsonObject{{"port", 4},
                    {"type", "i2c"},
                    {"mode", "normal"},
                    {"settings",
                     QJsonObject{{"i2cFormat", "i16le"}, {"simulationValues", QJsonArray{255, 255, 0, 1}}}}}};
    robots[0] = robot;
    scene["robots"] = robots;
    check(w.loadScene(scene, &error), "generic sensor scene");
    check(call("sensor_mode", {"1"}).toString() == "angleAndRate", "configured gyro mode");
    check(call("sensor_values", {"1"}).toString().startsWith("12,"), "gyro initial offset");
    call("sensor_mode_set", {"1", "rate"});
    check(call("sensor_values", {"1"}).toString() == "0", "gyro rate mode");
    w.command(0, "sensor_mode_set", {"1", "rgbRaw"}, &error);
    check(!error.isEmpty(), "reject mismatched mode");
    check(call("sensor_values", {"2"}).toString() == "497", "IR advanced simulated raw");
    check(call("sensor_values", {"3"}).toString().split(',').size() == 7, "energy all channels");
    call("sensor_mode_set", {"3", "wattsOut"});
    check(call("sensor_values", {"3"}).toDouble() == .8, "energy selected channel");
    check(call("sensor_values", {"4"}).toString() == "-1,256", "I2C signed decode");
    check(w.snapshot()["sensorValues"].toObject()["4"].toObject()["value"].toArray() == QJsonArray({-1, 256}),
          "snapshot uses decoded I2C channels");
    call("gyro_angle", {"1"});
    check(call("sensor_mode", {"1"}).toString() == "angle", "typed gyro read selects angle mode");
    auto touchScene = studio::World::defaultScene("empty");
    auto touchRobots = touchScene["robots"].toArray();
    auto touchRobot = touchRobots[0].toObject();
    touchRobot["x"] = 300;
    touchRobot["y"] = 300;
    touchRobot["sensors"] = QJsonArray{QJsonObject{{"port", 1},
                                                   {"type", "touch"},
                                                   {"mode", "bump"},
                                                   {"x", 100},
                                                   {"y", 0},
                                                   {"settings", QJsonObject{{"debounceMs", 20}}}}};
    touchRobots[0] = touchRobot;
    touchScene["robots"] = touchRobots;
    touchScene["items"] =
        QJsonArray{QJsonObject{{"type", "wall"}, {"x", 400}, {"y", 270}, {"width", 20}, {"height", 60}}};
    check(w.loadScene(touchScene, &error), "touch counter scene");
    w.step(.05);
    check(call("touch_bumps", {"1"}).toInt() == 0, "holding contact does not count complete bump");
    call("motor_speed_percent", {"B", "-25"});
    call("motor_speed_percent", {"C", "-25"});
    w.step(.5);
    check(call("touch_bumps", {"1"}).toInt() == 1, "complete debounced contact cycle increments bump");
    check(call("sensor_values", {"1"}).toString() == "1", "generic bump mode reads same counter");
    call("touch_bumps_reset", {"1"});
    check(call("touch_bumps", {"1"}).toInt() == 0, "bump reset");
    check(w.loadScene(touchScene, &error), "reload held touch scene");
    w.step(.05);
    call("touch_bumps_reset", {"1"});
    call("motor_speed_percent", {"B", "-25"});
    call("motor_speed_percent", {"C", "-25"});
    w.step(.5);
    check(call("touch_bumps", {"1"}).toInt() == 0, "reset while held discards stale release like hardware");
    std::cout << checks << " extended runtime/world checks passed\n";
}
