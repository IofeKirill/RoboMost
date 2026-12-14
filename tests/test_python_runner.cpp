#include "app/PythonRunner.h"
#include "device/ZMROBOConnection.h"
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
void check(bool ok, const char *text) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FAIL: " << text << '\n'; }
}
template<class F> bool until(F condition, int ms = 5000) {
    QElapsedTimer clock; clock.start();
    while (!condition() && clock.elapsed() < ms) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(1); }
    return condition();
}
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName("RoboMostPythonTests"); app.setApplicationName("IsolatedRunner");
    World world;
    auto scene = World::defaultScene("empty");
    auto robot = ZMRobotData::defaults("E6", "e6-standard", 0);
    robot["x"] = 400.; robot["y"] = 600.;
    robot["sensors"] = QJsonArray{QJsonObject{{"port", 5}, {"type", "light"}, {"x", 75.}, {"y", -17.}},
                                  QJsonObject{{"port", 6}, {"type", "light"}, {"x", 75.}, {"y", 17.}},
                                  QJsonObject{{"port", 8}, {"type", "sonar"}, {"x", 80.}}};
    auto second = ZMRobotData::defaults("E6", "e6-sport", 1);
    second["x"] = 1000.; second["y"] = 600.;
    auto third = ZMRobotData::defaults("E7", "e6-standard", 2);
    third["x"] = 1600.; third["y"] = 600.;
    third["sensors"] = QJsonArray{QJsonObject{{"port", 8}, {"type", "gyro"}}};
    scene["robots"] = QJsonArray{robot, second, third};
    QString reason;
    check(world.loadScene(scene, &reason), qPrintable(reason));
    auto legacyScene = scene;
    auto legacyRobot = third;
    legacyRobot["controller"] = "H";
    legacyScene["robots"] = QJsonArray{legacyRobot};
    check(!world.loadScene(legacyScene, &reason) && reason.contains("H-RCU"),
          "removed H controller is rejected before any Python worker can start");
    check(world.scene()["robots"].toArray().size() == 3 && world.robotConfig(2)["controller"] == "E7",
          "failed H import retains the supported Python scene");
    PythonRunner runner(&world);
    QTemporaryDir directory;
    const auto filename = directory.path() + "/Программа.py";
    check(!PythonRunner::executable(&reason).isEmpty(), "A real Python interpreter was resolved");
    check(runner.check(filename, QString("from pathlib import Path\nPath(r'%1/MUST_NOT_EXIST').touch()\n").arg(directory.path()), &reason), "Syntax check accepts valid Python");
    check(runner.check(filename, QString(QChar::ByteOrderMark) + "import rcu\n", &reason), "UTF-8 BOM in Windows source is accepted consistently");
    check(!QFileInfo::exists(directory.path() + "/MUST_NOT_EXIST"), "Syntax check never executes user code");
    check(!runner.check(filename, "if True\n    pass\n", &reason), "Syntax error is rejected");
    check(reason.contains("1") && !reason.isEmpty(), "Syntax error contains actual line information");

    QObject editor;
    int liveReplies = 0;
    QJsonArray liveErrors;
    const auto receiveLive = [&](const QJsonArray &errors) { ++liveReplies; liveErrors = errors; };
    const QStringList api{"motor.SetMotor", "motor.GetMotorCode", "sensor.GetColorSensor"};
    runner.checkInEditor(&editor, filename, "if True\n    pass\n", api, receiveLive);
    check(until([&] { return liveReplies == 1; }), "Live syntax checking replies asynchronously");
    const auto syntaxError = liveErrors.at(0).toObject();
    check(liveErrors.size() == 1 && syntaxError["line"].toInt() == 1 &&
          syntaxError["message"].toString().contains("двоеточие"),
          "Live syntax error carries a range and explanation");

    const QString typedLine = "имя = '🌿'; m.SetMotr(1, 50)";
    const QString source = QString("import motor as m\nfrom pathlib import Path\n"
                                   "Path(r'%1/MUST_NOT_EXIST').touch()\n").arg(directory.path()) + typedLine + '\n';
    runner.checkInEditor(&editor, filename, "if True\n    pass\n", api, receiveLive);
    runner.checkInEditor(&editor, filename, source, api, receiveLive);
    check(until([&] { return liveReplies == 2; }), "New checks replace an in-flight check for the same editor");
    const auto apiError = liveErrors.at(0).toObject();
    check(liveErrors.size() == 1 && apiError["line"].toInt() == 4 &&
          apiError["start"].toInt() == typedLine.indexOf("SetMotr") &&
          apiError["end"].toInt() == typedLine.indexOf("SetMotr") + 7 &&
          apiError["message"].toString().contains("motor.SetMotor"),
          "Aliased API typo reports only the misspelled word after non-ASCII text");
    check(!QFileInfo::exists(directory.path() + "/MUST_NOT_EXIST"), "Live checking never executes user code");

    runner.checkInEditor(&editor, filename,
                         "import motor as m\ndef f(m):\n    m.SetMotr(1, 50)\n",
                         api, receiveLive);
    check(until([&] { return liveReplies == 3; }) && liveErrors.isEmpty(),
          "An argument shadowing a known module does not trigger an incorrect diagnostic");
    int completed = 0, errors = 0;
    bool success = false;
    QString logs, errorLog;
    QJsonObject variables;
    QObject::connect(&runner, &PythonRunner::finished, &app, [&](int, bool ok) { ++completed; success = ok; });
    QObject::connect(&runner, &PythonRunner::errorOccurred, &app, [&](int, const QString &text) { ++errors; errorLog += text; std::cerr << text.toStdString() << '\n'; });
    QObject::connect(&runner, &PythonRunner::output, &app, [&](int, const QString &text) { logs += text; });
    QObject::connect(&runner, &PythonRunner::variablesChanged, &app, [&](int, const QJsonObject &values) { variables = values; });
    QTimer tick;
    tick.setInterval(1);
    QObject::connect(&tick, &QTimer::timeout, &world, [&] { world.step(runner.stepBeforeWait(.01, true)); });
    tick.start();
    const QString program = "import rcu\nimport motor\nprint('Привет, робот')\nrcu.SetData(1, 125)\nmotor.SetMotor(1,50)\nmotor.SetMotor(3,50)\nrcu.SetWaitForTime(.3)\nprint(motor.GetMotorCode(1))\nanswer = rcu.GetData(1)\nrcu.SetRcuStop()\n";
    const auto before = world.snapshot(0);
    check(runner.start(0, filename, program, &reason), qPrintable(reason));
    check(until([&] { return completed == 1; }), "Real Python program completes through native shared World");
    check(success && errors == 0, "Program completed without bridge errors");
    check(logs.contains("Привет, робот"), "Cyrillic output crosses UTF-8 JSON protocol");
    check(variables.value("answer").toString() == "125", "Observed user variables are delivered");
    check(world.zmCommand(0, "get", {"cells", 1}).toInt() == 125, "Native memory cells persist program writes");
    const auto after = world.snapshot(0);
    check(std::hypot(after["x"].toDouble() - before["x"].toDouble(), after["y"].toDouble() - before["y"].toDouble()) > 10., "Native robot moved while Python waited");
    check(!runner.running(), "Completed interpreter is released");
    completed = 0;
    check(runner.start(0, filename, "import motor\nmotor.SetMotorCode(1)\nmotor.SetMotorAngleDelay(1,30,40)\nprint('ANGLE', motor.GetMotorCode(1))\n", &reason), "Blocking encoder target starts");
    check(until([&] { return completed == 1; }) && success && errors == 0, "Blocking angle completes through shared model clock and target registers");
    check(logs.contains("ANGLE"), "Program continues after target completion");
    logs.clear(); completed = 0;
    check(runner.start(0, filename, "for i in range(250):\n    print('BUFFERED_LINE', i)\n", &reason), "Output burst starts asynchronously");
    check(until([&] { return completed == 1; }) && success && logs.contains("BUFFERED_LINE 249"), "Final buffered output is drained across UI event budgets before completion");
    world.reset(); logs.clear(); variables = {}; completed = 0;
    check(runner.start(0, filename, "import rcu\nimport motor\nmotor.SetMotor(1,40)\nmotor.SetMotor(3,40)\nrcu.SetWaitForTime(.2)\nprint('standard')\n", &reason), "Start ordinary chassis");
    check(runner.start(1, filename, "import rcu\nimport motor\nmotor.SetMotor(1,-40)\nmotor.SetMotor(3,40)\nrcu.SetWaitForTime(.2)\nprint('sport')\n", &reason), "Start sports chassis independently");
    check(until([&] { return completed == 2; }), "Two isolated interpreters finish in common scene");
    check(logs.contains("standard") && logs.contains("sport"), "Both interpreter outputs received");
    completed = 0;
    const auto scan = QStringLiteral(R"PY(
import motor
import rcu
import sensor
import time

rcu.SetSysTime()
for index in range(20):
    left = sensor.GetLightSensor(5)
    right = sensor.GetLightSensor(6)
    distance = sensor.GetUltrasound(8)
    assert rcu.GetSysTime() == index, (index, rcu.GetSysTime())
    motor.SetMotor(1, 25)
    motor.SetMotor(3, 25)
    rcu.SetWaitForTime(0.001)
assert rcu.GetSysTime() == 20
time.sleep(0.00025)
assert rcu.GetSysTime() == 20.25
while rcu.GetSysTime() < 24:
    sensor.GetLightSensor(5)
assert rcu.GetSysTime() >= 24
)PY");
    const auto peer = QStringLiteral("import rcu\nfor _ in range(16):\n    rcu.SetWaitForTime(.0025)\n");
    check(runner.start(0, filename, scan, &reason) && runner.start(1, filename, peer, &reason),
          "Start a one millisecond sensor scan and a peer on an independent clock");
    check(until([&] { return completed == 2; }) && errors == 0,
          "A native scan retains its exact waits while a peer program and wall timer advance the scene");
    completed = 0; errors = 0;
    check(runner.start(2, filename, "import rcu\nimport motor\nmotor.SetMotor(8,25)\nrcu.SetWaitForTime(.02)\nrcu.SetRcuStop()\n", &reason), "E7 worker supports its eighth motor");
    check(until([&] { return completed == 1; }) && success && errors == 0, "E7 metadata is not truncated to four motors");
    completed = 0; errors = 0;
    check(runner.start(0, filename, "import rcu\nimport motor\nfor name in ('GetMotorV', 'GetMotorAngle', 'SetMotorByPercent', 'SetRcuTimeTo0', 'GetRcuTime', 'SetMotorsByTime', 'SetRcuBluetoothData'):\n    assert not hasattr(rcu, name), name\nassert callable(rcu.SetSysTime) and callable(rcu.GetSysTime)\nassert callable(motor.SetMotor)\n", &reason), "remaining controller API excludes H-only convenience aliases");
    check(until([&] { return completed == 1; }) && success && errors == 0,
          "common E6 APIs remain available without H-only commands");
    completed = 0; errors = 0;
    check(runner.start(0, filename, "import servo\n", &reason), "Hardware-only API reports its simulation capability");
    check(until([&] { return completed == 1; }) && errors == 1 && !success && errorLog.contains("пока не моделируется в 2D"), "Unsupported physical module gives an actionable 2D explanation");
    completed = 0; errors = 0;
    check(runner.start(0, filename, "1 / 0\n", &reason), "Invalid runtime operation starts asynchronously");
    check(until([&] { return completed == 1; }) && errors == 1 && !success, "Runtime error produces structured failure rather than successful finish");
    completed = 0; errors = 0;
    check(runner.start(0, filename, "while True:\n    pass\n", &reason), "CPU-only program can start");
    check(until([&] { return runner.running(0); }), "Infinite program tracked");
    QElapsedTimer stopClock; stopClock.start(); runner.stopAll();
    check(stopClock.elapsed() < 100 && !runner.running(), "Stop never blocks UI for two seconds");

    auto lcdScene = World::defaultScene("empty");
    auto m6 = ZMRobotData::defaults("M6", "m6", 0);
    m6["x"] = 400.; m6["y"] = 600.;
    lcdScene["robots"] = QJsonArray{m6};
    check(world.loadScene(lcdScene, &reason), qPrintable(reason));
    completed = 0; errors = 0;
    check(runner.start(0, filename, "import rcu\nrcu.SetLCDClear(0)\n"
                                  "rcu.SetLCDDot(10, 10, 0xFF00)\n"
                                  "rcu.SetLCDLine(20, 20, 45, 10, 0x07E0)\n", &reason), "M6 LCD program starts");
    check(until([&] { return completed == 1; }) && success && errors == 0,
          "M6 LCD graphics cross the Python bridge successfully");
    const auto lcd = world.zmDisplayImage(0);
    check(lcd.size() == QSize(320, 240) && lcd.pixelColor(10, 10) == QColor(255, 227, 0) &&
          lcd.pixelColor(20, 20) == QColor(Qt::green) && lcd.pixelColor(27, 27) == QColor(Qt::green) &&
          lcd.pixelColor(28, 27) == QColor(Qt::black), "M6 renders RGB565 dot and angled line at the specified pixels");

    completed = 0; errors = 0;
    check(runner.start(0, filename, "import rcu\nrcu.SetLCDClear(0x001F)\n", &reason), "M6 LCD clear starts");
    check(until([&] { return completed == 1; }) && success && errors == 0 &&
          world.zmDisplayImage(0).pixelColor(10, 10) == QColor(Qt::blue) &&
          world.zmDisplayImage(0).pixelColor(27, 27) == QColor(Qt::blue), "LCD clear replaces the drawing with its RGB565 color");

    auto laserScene = World::defaultScene("empty");
    laserScene["width"] = 6000.;
    robot["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "laser"}, {"x", 50.}, {"y", 0.}}};
    laserScene["robots"] = QJsonArray{robot};
    laserScene["items"] = QJsonArray{QJsonObject{{"type", "wall"}, {"x", 1950.}, {"y", 550.},
                                                {"width", 20.}, {"height", 100.}}};
    check(world.loadScene(laserScene, &reason), qPrintable(reason));
    const auto laser = QStringLiteral(R"PY(
import sensor
assert sensor.GetLaserDist(1) == 8888
assert sensor.GetLaserDist(1, 0) == 8888
distance = sensor.GetLaserDist(1, 1)
assert abs(distance - 1500) < 10, distance
assert sensor.GetLaserDist(1, 2) == distance
try:
    sensor.GetLaserDist(2, 0)
except ValueError as error:
    assert 'S2' in str(error), error
else:
    raise AssertionError('The laser must be connected to the selected port')
)PY");
    completed = 0; errors = 0;
    check(runner.start(0, filename, laser, &reason), "E6 laser program starts");
    check(until([&] { return completed == 1; }) && success && errors == 0,
          "E6 uses the short default range, long range and legacy mode through the native world");

    check(ZMROBOConnection::validFileName("main.py").isEmpty(), "Ordinary upload filename accepted");
    check(!ZMROBOConnection::validFileName("../main.py").isEmpty(), "Upload traversal rejected");
    check(!ZMROBOConnection::validFileName("CON.py").isEmpty(), "Reserved Windows filename rejected");
    ZMROBOConnection device;
    bool uploaded = false;
    QObject::connect(&device, &ZMROBOConnection::uploadFinished, &app, [&](bool ok) { uploaded = ok; });
    device.connectDevice(ZMROBOConnection::USBStorage, directory.path());
    check(device.isConnected(), "Explicit USB-storage path connects");
    device.upload("main.py", "print('Привет')\n");
    QFile uploadedFile(directory.path() + "/main.py");
    check(uploaded && uploadedFile.open(QIODevice::ReadOnly) && uploadedFile.readAll() == QString("print('Привет')\n").toUtf8(), "USB upload writes captured UTF-8 source and does not execute it");
    device.upload("comments.py", "# import gyro_lib\ntext = 'import gyro_lib'\n");
    check(!QFileInfo::exists(directory.path() + "/gyro_lib.py"), "Mentioning gyro library in a comment or string never overwrites device library");
    device.upload("gyro.py", "from gyro_lib import *\n");
    check(QFileInfo::exists(directory.path() + "/gyro_lib.py"), "Real gyro import includes original helper library during upload");
    device.disconnectDevice();
    check(!device.isConnected(), "USB storage disconnect clears device state");
    tick.stop();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
