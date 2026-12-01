#include "app/PythonRunner.h"
#include "app/PythonPortDeclarations.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <cmath>
#include <iostream>
using namespace studio;
namespace {
int checks = 0, failures = 0;
void check(bool ok, const char *text) { ++checks; if (!ok) { ++failures; std::cerr << "FAIL: " << text << '\n'; } }
template<class F> bool until(F condition, int ms = 8000) {
    QElapsedTimer clock; clock.start();
    while (!condition() && clock.elapsed() < ms) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(1); }
    return condition();
}
}
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName("RoboMostSpikeTests"); app.setApplicationName("SPIKE-VM");
    World world; auto scene = World::defaultScene("empty"); scene["width"] = 6000; scene["height"] = 5000; scene["items"] = QJsonArray{};
    QJsonArray sensors{QJsonObject{{"port", 1}, {"type", "color"}, {"x", 100}, {"y", 0}},
        QJsonObject{{"port", 4}, {"type", "touch"}, {"x", 100}, {"y", 0}, {"settings", QJsonObject{{"simulationForce", 37}}}},
        QJsonObject{{"port", 6}, {"type", "ultrasonic"}, {"x", 100}, {"y", 0}}};
    QJsonObject spike{{"id", 0}, {"platform", "ev3"}, {"controller", "SPIKE"}, {"x", 2000}, {"y", 2000}, {"sensors", sensors}};
    auto zm = ZMRobotData::defaults("E6", "e6-standard", 1); zm["x"] = 4000.; zm["y"] = 4000.;
    scene["robots"] = QJsonArray{spike, zm}; QString reason;
    check(world.loadScene(scene, &reason), qPrintable(reason));
    PythonRunner runner(&world); QTemporaryDir temporary; const auto filename = temporary.filePath("SPIKE.py");
    check(QFile::exists(PythonRunner::spikeRuntimeDirectory() + "/robot_worker.py"), "SPIKE has its own worker");
    QString logs; int finished = 0, errors = 0; bool success = false, overlap = false;
    QObject::connect(&runner, &PythonRunner::output, &app, [&](int, const QString &text) { logs += text; });
    QObject::connect(&runner, &PythonRunner::finished, &app, [&](int, bool ok) { ++finished; success = ok; });
    QObject::connect(&runner, &PythonRunner::errorOccurred, &app, [&](int, const QString &text) { ++errors; std::cerr << text.toStdString() << '\n'; });
    QTimer tick; tick.setInterval(1); QObject::connect(&tick, &QTimer::timeout, &world, [&] {
        world.step(.01);
        overlap |= world.spikeCommand(0, "motor.busy", {1}).toBool() && world.spikeCommand(0, "motor.busy", {2}).toBool();
    }); tick.start();
    auto run = [&](const QString &source, bool pressLeft = false) {
        runner.stopAll(); world.reset(); logs.clear(); finished = errors = 0; success = overlap = false;
        if (pressLeft) world.setButton(0, 16, true);
        check(runner.start(0, filename, source, &reason), qPrintable(reason));
        check(until([&] { return finished > 0; }), "SPIKE worker completes");
        if (runner.running()) runner.stopAll();
        check(success && errors == 0, "SPIKE program finishes without runtime errors");
    };
    run(R"PY(from hub import port
import motor
import runloop
import sys
assert 'rcu' not in sys.modules
assert not hasattr(motor, 'SetMotor')
try:
    import rcu
    raise AssertionError('ZM module leaked')
except ModuleNotFoundError:
    pass
async def main():
    motor.reset_relative_position(port.E, 0)
    state = await motor.run_for_degrees(port.E, 90, 360)
    assert state == motor.READY
    assert abs(motor.relative_position(port.E) - 90) <= 1
    absolute = motor.absolute_position(port.E)
    motor.reset_relative_position(port.E, 20)
    assert abs(motor.absolute_position(port.E) - absolute) <= 1
    await motor.run_to_absolute_position(port.E, 270, 360)
    assert abs(motor.absolute_position(port.E) + 90) <= 1
    await motor.run_to_relative_position(port.E, 40, 360)
    assert abs(motor.relative_position(port.E) - 40) <= 1
    print('SPIKE_POSITIONS_OK')
runloop.run(main())
)PY");
    check(logs.contains("SPIKE_POSITIONS_OK"), "Official encoder and absolute/relative APIs work without ZM imports");
    run(R"PY(from hub import port
import motor
import runloop
async def left():
    await motor.run_for_time(port.B, 700, 360)
    print('LEFT_DONE')
async def right():
    await motor.run_for_time(port.C, 700, 360)
    print('RIGHT_DONE')
runloop.run(left(), right())
)PY");
    check(overlap && logs.contains("LEFT_DONE") && logs.contains("RIGHT_DONE"), "Independent async coroutines move both motors concurrently");
    run(R"PY(from hub import port
import motor
motor.reset_relative_position(port.E, 0)
motor.run_for_degrees(port.E, 75, 360)
print('NO_AWAIT')
)PY");
    check(std::abs(world.spikeCommand(0, "motor.relative_position", {4}).toDouble() - 75) <= 1, "A finite command starts and completes when await is omitted");
    run(R"PY(from hub import port
import motor
import runloop
async def main():
    pending = motor.run_for_time(port.E, 1000, 360)
    await runloop.sleep_ms(20)
    motor.stop(port.E)
    assert await pending == motor.CANCELED
    print('CANCELED')
runloop.run(main())
)PY");
    check(logs.contains("CANCELED"), "Replacing a motor command resolves its awaitable as canceled");
    run(R"PY(from hub import port, light_matrix, light, motion_sensor, sound
import color_sensor
import distance_sensor
import force_sensor
import device
import color
import runloop
assert color_sensor.color(port.A) == color.WHITE
assert 0 <= color_sensor.reflection(port.A) <= 100
assert len(color_sensor.rgbi(port.A)) == 4
assert max(color_sensor.rgbi(port.A)) <= 1023
assert distance_sensor.distance(port.F) == -1
assert force_sensor.pressed(port.D)
assert force_sensor.force(port.D) == 37
assert device.id(port.A) == 61 and device.id(port.F) == 62
light_matrix.clear()
light_matrix.set_pixel(4, 4, 77)
assert light_matrix.get_pixel(4, 4) == 77
light_matrix.show_image(light_matrix.IMAGE_HEART)
light.color(light.POWER, color.RED)
motion_sensor.reset_yaw(0)
assert motion_sensor.tilt_angles()[0] == 0
async def main():
    await sound.beep(440, 10, 30)
    await light_matrix.write('A')
    print('SENSORS_AND_HUB_OK')
runloop.run(main())
)PY");
    check(logs.contains("SENSORS_AND_HUB_OK"), "Sensors use SPIKE colors, millimetres, force values and RGBI");
    const auto hub = world.snapshot(0)["spike"].toObject();
    check(hub["display"].toArray().size() == 25 && hub["displayText"].toString() == "A", "Native matrix and text preserve SPIKE display output");
    check(hub["statusLight"].toObject()["color"].toInt() == 0xff0000, "SPIKE status-light color reaches the native hub");
    run(R"PY(from hub import button
import time
import utime
import runloop
assert time is utime
assert button.pressed(button.RIGHT) == 0
held = button.pressed(button.LEFT)
assert type(held) is int and held > 0
start = time.ticks_ms()
time.sleep_ms(80)
assert time.ticks_diff(time.ticks_ms(), start) >= 80
assert button.pressed(button.LEFT) - held >= 80
assert time.ticks_add((1 << 30) - 3, 6) == 3
assert time.ticks_diff(3, (1 << 30) - 3) == 6
async def main():
    begin = time.ticks_us()
    await runloop.sleep_ms(25)
    assert time.ticks_diff(time.ticks_us(), begin) >= 25000
    time.sleep_us(1000)
    print('MODEL_TIME_AND_BUTTON_OK')
runloop.run(main())
)PY", true);
    check(logs.contains("MODEL_TIME_AND_BUTTON_OK"), "MicroPython timer arithmetic and button-held milliseconds use the shared model clock");
    world.setButton(0, 16, false);
    run(R"PY(from hub import port
import motor
import motor_pair
import runloop
async def main():
    motor_pair.pair(motor_pair.PAIR_1, port.B, port.C)
    await motor_pair.move_for_degrees(motor_pair.PAIR_1, 90, 0, velocity=360)
    await motor_pair.move_tank_for_time(motor_pair.PAIR_1, 100, 200, 200)
    motor_pair.stop(motor_pair.PAIR_1)
    try:
        motor.run(port.A, 100)
        raise AssertionError('A shared connector cannot be sensor and motor')
    except ValueError:
        pass
    print('PAIR_OK')
runloop.run(main())
)PY");
    check(logs.contains("PAIR_OK") && world.snapshot(0)["x"].toDouble() > 2010, "Official motor-pair commands move native chassis and reject sensor connectors");
    runner.stopAll(); world.reset(); logs.clear(); finished = errors = 0;
    check(runner.start(0, filename, "from hub import port\nimport motor\nmotor.run(port.B, 1)\nprint('CONTINUOUS')\n", &reason), "Low-speed continuous SPIKE program starts");
    check(until([&] { return logs.contains("CONTINUOUS"); }), "Continuous command reaches the end of its main body");
    const double holdUntil = world.simulationTime() + .3;
    check(until([&] { return world.simulationTime() >= holdUntil; }) && runner.running(0), "A valid low-speed continuous command stays live despite zero rounded duty");
    QElapsedTimer stopTime; stopTime.start(); runner.stopAll();
    check(stopTime.elapsed() < 100 && !runner.running(), "Stopping a continuous SPIKE program never blocks the UI");
    check(!world.spikeCommand(0, "motor.busy", {1}).toBool() && world.spikeCommand(0, "motor.velocity", {1}).toDouble() == 0, "Stop cancels SPIKE hardware commands");
    runner.stopAll(); world.reset(); logs.clear(); finished = errors = 0;
    check(runner.start(0, filename, "from hub import port\nimport motor\nimport runloop\nasync def main():\n    await motor.run_for_time(port.B,200,300)\n    print('SPIKE_MIXED')\nrunloop.run(main())\n", &reason), "SPIKE worker starts in mixed scene");
    check(runner.start(1, temporary.filePath("ZM.py"), "import rcu\nrcu.SetMotor(1,30)\nrcu.SetWaitForTime(.2)\nrcu.SetRcuStop()\nprint('ZM_MIXED')\n", &reason), "ZMROBO keeps its original independent API in same scene");
    check(until([&] { return finished == 2; }) && errors == 0 && logs.contains("SPIKE_MIXED") && logs.contains("ZM_MIXED"), "Both Python APIs finish independently on a single native clock");
    run(R"PY(from pybricks.hubs import PrimeHub
from pybricks.parameters import Color, Port
from pybricks.pupdevices import ColorSensor, Motor
from pybricks.robotics import DriveBase
hub = PrimeHub()
assert ColorSensor(Port.A).color() == Color.WHITE
hub.light.on(Color.GREEN)
left, right = Motor(Port.B), Motor(Port.C)
base = DriveBase(left, right, 56, 790 * 56 / 390)
base.use_gyro(True)
base.straight(100)
assert abs(base.distance() - 100) <= 2
base.turn(90)
assert abs(base.angle() - 90) <= 2
print('PYBRICKS_PRIME_OK')
)PY");
    check(logs.contains("PYBRICKS_PRIME_OK"), "Pybricks Prime runs real API code on the 2D robot");
    spike["spikeModel"] = "Essential";
    spike["motorTypes"] = QJsonObject{{"A", "medium"}, {"B", "none"}};
    spike["sensors"] = QJsonArray{QJsonObject{{"port", 2}, {"type", "color"}, {"x", 100}, {"y", 0}}};
    scene["robots"] = QJsonArray{spike};
    check(world.loadScene(scene, &reason), qPrintable(reason));
    check(world.spikeMetadata(0)["count"].toInt() == 2, "Essential uses two shared ports");
    run(R"PY(from pybricks.hubs import EssentialHub
from pybricks.parameters import Button, Port
from pybricks.pupdevices import ColorSensor, Motor
from pybricks.tools import StopWatch, run_task, wait
hub = EssentialHub()
assert Button.CENTER in hub.buttons.pressed()
assert not hasattr(Port, 'C')
motor = Motor(Port.A)
assert 0 <= ColorSensor(Port.B).reflection() <= 100
async def main():
    clock = StopWatch()
    assert 0 <= await ColorSensor(Port.B).reflection() <= 100
    await motor.run_angle(360, 90)
    await wait(20)
    assert clock.time() >= 250
    assert abs(motor.angle() - 90) <= 1
    print('PYBRICKS_ESSENTIAL_OK')
run_task(main())
)PY", true);
    check(logs.contains("PYBRICKS_ESSENTIAL_OK"), "Pybricks Essential controls a motor and sensor with the native clock");
    tick.stop(); runner.stopAll();
    std::cout << checks << " SPIKE worker checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
