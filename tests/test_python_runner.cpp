#include "app/PythonRunner.h"
#include "device/ZMROBOConnection.h"
#include "sim/PlanarSimulationTiming.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include <QGuiApplication>
#include <QDir>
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
bool anyPixelOtherThan(const QImage &image, const QRect &area, QRgb background) {
    const auto visible = area.intersected(image.rect());
    for (int y = visible.top(); y <= visible.bottom(); ++y)
        for (int x = visible.left(); x <= visible.right(); ++x)
            if (image.pixel(x, y) != background) return true;
    return false;
}
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName("RoboMostPythonTests"); app.setApplicationName("IsolatedRunner");
    World world;
    auto scene = World::defaultScene("empty");
    auto robot = ZMRobotData::defaults("E6", "e6-standard", 0);
    robot["x"] = 400.; robot["y"] = 600.;
    robot["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "light"}, {"x", 80}, {"y", -30}}};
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

    const QString undefinedLine = "    подпись = '🌿'; motor.SetMotor(port, speed)";
    runner.checkInEditor(&editor, filename,
                         "import motor\nspeed = 40\ndef drive():\n" + undefinedLine + '\n',
                         api, receiveLive);
    check(until([&] { return liveReplies == 4; }), "Undefined-name checking replies asynchronously");
    const auto undefined = liveErrors.isEmpty() ? QJsonObject() : liveErrors.first().toObject();
    check(liveErrors.size() == 1 && undefined["line"].toInt() == 4 &&
          undefined["start"].toInt() == undefinedLine.indexOf("port") &&
          undefined["end"].toInt() == undefinedLine.indexOf("port") + 4 &&
          undefined["message"].toString().contains("Имя «port» не определено"),
          "Undefined motor port is underlined with the correct UTF-16 range");

    runner.checkInEditor(&editor, filename,
                         "from hub import port\nimport motor as drive\nclass Defaults:\n"
                         "    wheel: int = port.A\n    other = wheel\n"
                         "def move_many(speed):\n    def move():\n"
                         "        for p in (Defaults.wheel, Defaults.other):\n"
                         "            drive.run(p, speed)\n    return move\n"
                         "values = [move_many(n) for n in range(3)]\n",
                         {}, receiveLive);
    check(until([&] { return liveReplies == 5; }) && liveErrors.isEmpty(),
          "Valid imports, class names, closures and comprehension variables stay unmarked");

    runner.checkInEditor(&editor, filename,
                         "def drive():\n    port = 1\nprint(port)\n",
                         {}, receiveLive);
    check(until([&] { return liveReplies == 6; }) && liveErrors.size() == 1 &&
          liveErrors.first().toObject()["line"].toInt() == 3,
          "A local binding does not conceal an undefined global name, even without a command catalog");
    int completed = 0, errors = 0;
    bool success = false;
    QString logs, errorLog;
    QJsonObject variables;
    QObject::connect(&runner, &PythonRunner::finished, &app, [&](int, bool ok) { ++completed; success = ok; });
    QObject::connect(&runner, &PythonRunner::errorOccurred, &app, [&](int, const QString &text) { ++errors; errorLog += text; std::cerr << text.toStdString() << '\n'; });
    QObject::connect(&runner, &PythonRunner::output, &app, [&](int, const QString &text) { logs += text; });
    QObject::connect(&runner, &PythonRunner::variablesChanged, &app, [&](int, const QJsonObject &values) { variables = values; });
    QTimer tick;
    tick.setTimerType(Qt::PreciseTimer);
    double simulationStep = .01;
    double shortWaitCarry = 0;
    int shortWaitSplits = 0;
    bool alignShortWaits = false;
    tick.setInterval(1);
    QObject::connect(&tick, &QTimer::timeout, &world, [&] {
        double step = simulationStep;
        if (alignShortWaits) {
            const double budget = step + shortWaitCarry;
            step = runner.stepBeforeShortWait(budget);
            if (step < budget - 1e-9)
                ++shortWaitSplits;
            shortWaitCarry = std::min(budget - step, PlanarSimulationTiming::maximumShortWaitCarrySeconds);
        }
        world.step(step);
    });
    tick.start();
    const QString program = "import rcu\nimport motor\nprint('Привет, робот')\nrcu.SetData(156, 125)\nmotor.SetMotor(1,50)\nmotor.SetMotor(3,50)\nrcu.SetWaitForTime(.3)\nprint(motor.GetMotorCode(1))\nanswer = rcu.GetData(156)\nrcu.SetRcuStop()\n";
    const auto before = world.snapshot(0);
    check(runner.start(0, filename, program, &reason), qPrintable(reason));
    check(until([&] { return completed == 1; }), "Real Python program completes through native shared World");
    check(success && errors == 0, "Program completed without bridge errors");
    check(logs.contains("Привет, робот"), "Cyrillic output crosses UTF-8 JSON protocol");
    check(variables.value("answer").toString() == "125", "Observed user variables are delivered");
    check(world.zmCommand(0, "get", {"cells", 156}).toInt() == 125, "Cell 156 persists 2D Python writes");
    const auto after = world.snapshot(0);
    check(std::hypot(after["x"].toDouble() - before["x"].toDouble(), after["y"].toDouble() - before["y"].toDouble()) > 10., "Native robot moved while Python waited");
    check(!runner.running(), "Completed interpreter is released");
    const auto nestedDirectory = directory.filePath("programs");
    check(QDir().mkpath(nestedDirectory), "Project can store scripts in a subdirectory");
    completed = 0;
    const auto writeReadings = QStringLiteral(
        "import rcu\nimport sensor\n"
        "with open('data.txt', 'w') as dataFile:\n"
        "    dataFile.write('first\\n')\n"
        "with open('data.txt', 'a') as dataFile:\n"
        "    for _ in range(10):\n"
        "        rcu.SetWaitForTime(.1)\n"
        "        reading = sensor.GetLightSensor(1)\n"
        "        dataFile.write(str(reading) + '\\n')\n");
    check(runner.start(0, nestedDirectory + "/record.py", writeReadings, &reason, directory.path()) &&
          until([&] { return completed == 1; }) && success, "The virtual controller writes and appends project data");
    check(QFileInfo::exists(directory.filePath("data.txt")) &&
          !QFileInfo::exists(nestedDirectory + "/data.txt"), "Relative data files live beside the project");
    completed = 0;
    const auto displayReadings = QStringLiteral(
        "import rcu\n"
        "with open('data.txt', 'r') as dataFile:\n"
        "    for row, line in enumerate(dataFile, 1):\n"
        "        rcu.SetDisplayString(row, line.rstrip('\\r\\n'), 0xffe0, 0)\n");
    check(runner.start(0, directory.filePath("display.py"), displayReadings, &reason, directory.path()) &&
          until([&] { return completed == 1; }) && success, "A separate interpreter reads the shared file");
    const auto recordedScreen = world.zmDisplayImage(0);
    bool allRowsVisible = recordedScreen.size() == QSize(240, 320);
    for (int row = 0; row < 11; ++row)
        allRowsVisible = allRowsVisible && anyPixelOtherThan(recordedScreen, QRect(0, row * 16, 240, 16), qRgb(0, 0, 0));
    check(allRowsVisible, "The heading and ten sensor readings appear on independent E6 screen rows");

    const auto lcd = [&](const QString &source) {
        completed = 0;
        check(runner.start(0, filename, "import rcu\n" + source, &reason) &&
                  until([&] { return completed == 1; }) && success && errors == 0,
              "LCD program completes through the real planar Python worker");
        return world.zmDisplayImage(0);
    };
    const auto referenceRows = lcd("rcu.SetDisplayString(1, 'X')\nrcu.SetDisplayString(2, 'Статично')\n");
    const auto refreshedRows = lcd("rcu.SetDisplayString(2, 'Статично')\n"
                                   "for i in range(80):\n    rcu.SetDisplayString(1, 'OLD LONG TEXT')\n"
                                   "rcu.SetDisplayString(1, 'X')\n");
    check(!refreshedRows.isNull() && refreshedRows == referenceRows,
          "More than 65 writes to one row preserve the other row and erase the obsolete tail");

    const auto cleared = lcd("rcu.SetDisplayString(1, 'OLD TEXT')\nrcu.SetLCDClear(0x001f)\n");
    check(!cleared.isNull() && !anyPixelOtherThan(cleared, cleared.rect(), qRgb(0, 0, 255)),
          "Clearing E6 erases the entire old screen and applies RGB565 blue");

    const auto colorsAndFonts = lcd("rcu.SetLCDClear(0x001f)\nrcu.SetFontSize(2)\n"
                                    "rcu.SetDisplayStringXY(20, 40, 'A', 0xf800, 0x07e0, 0)\n"
                                    "rcu.SetFontSize(0)\nrcu.SetDisplayStringXY(20, 130, 'A', 0xf800, 0xffff, 1)\n"
                                    "rcu.SetDisplayVarXY(50, 180, 42, 0xffe0, 0x0000)\n");
    if (colorsAndFonts.size() == QSize(240, 320)) {
        const auto colorAt = [&](int x, int y) { return colorsAndFonts.pixel(x, y); };
        check(colorAt(19, 40) == qRgb(0, 0, 255) && colorAt(20, 40) == qRgb(0, 255, 0) &&
              colorAt(20, 103) == qRgb(0, 255, 0) && colorAt(20, 104) == qRgb(0, 0, 255) &&
              anyPixelOtherThan(colorsAndFonts, QRect(20, 40, 32, 64), qRgb(0, 255, 0)),
              "XY text uses RGB565 colors and a 64-pixel font cell at the specified origin");
        check(colorAt(20, 130) == qRgb(0, 0, 255) &&
              anyPixelOtherThan(colorsAndFonts, QRect(20, 130, 8, 16), qRgb(0, 0, 255)) &&
              colorAt(50, 180) == qRgb(0, 0, 0) &&
              anyPixelOtherThan(colorsAndFonts, QRect(50, 180, 16, 16), qRgb(0, 0, 0)),
              "Transparent text keeps the old background, and XY numeric output paints at its own coordinates");
    } else {
        check(false, "E6 graphical output provides the expected portrait display");
    }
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
    completed = 0; errors = 0;
    check(runner.start(2, filename, "import rcu\nimport motor\nmotor.SetMotor(8,25)\nrcu.SetWaitForTime(.02)\nrcu.SetRcuStop()\n", &reason), "E7 worker supports its eighth motor");
    check(until([&] { return completed == 1; }) && success && errors == 0, "E7 metadata is not truncated to four motors");
    completed = 0; errors = 0;
    check(runner.start(0, filename, "import rcu\nimport motor\nfor name in ('GetMotorV', 'GetMotorAngle', 'SetMotorByPercent', 'SetRcuTimeTo0', 'GetRcuTime', 'SetMotorsByTime', 'SetRcuBluetoothData'):\n    assert not hasattr(rcu, name), name\nassert callable(rcu.SetSysTime) and callable(rcu.GetSysTime)\nassert callable(motor.SetMotor)\n", &reason), "remaining controller API excludes H-only convenience aliases");
    check(until([&] { return completed == 1; }) && success && errors == 0,
          "common E6 APIs remain available without H-only commands");
    completed = 0;
    const QString shortWaits = "import rcu\nimport sensor\n"
                               "start = rcu.GetSysTime()\n"
                               "for i in range(20):\n"
                               "    sensor.GetLightSensor(1)\n"
                               "    rcu.SetWaitForTime(0.001)\n"
                               "rcu.SetData(1, round(rcu.GetSysTime() - start))\n";
    check(runner.start(0, filename, shortWaits, &reason) && runner.runningOnlyZmrobo(),
          "ZMROBO-only Python selects the fast planar clock");
    simulationStep = .0013; // Exercise deadlines that fall between timer ticks.
    alignShortWaits = true;
    check(until([&] { return completed == 1; }) && success && errors == 0,
          "A native E6 program completes a sequence of short sensor reads and waits");
    check(shortWaitSplits >= 20, "Native world steps can end at short Python deadlines between clock ticks");
    const double measuredMs = world.zmCommand(0, "get", {"cells", 1}).toDouble();
    check(measuredMs >= 83 - 1e-6 && measuredMs < 350 && !runner.runningOnlyZmrobo(),
          qPrintable(QString("Twenty E6 light reads plus waits took %1 simulated ms").arg(measuredMs)));
    simulationStep = .01;
    alignShortWaits = false;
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
    check(ZMROBOConnection::validFileName("main.py").isEmpty(), "Ordinary upload filename accepted");
    check(!ZMROBOConnection::validFileName("../main.py").isEmpty(), "Upload traversal rejected");
    check(!ZMROBOConnection::validFileName("CON.py").isEmpty(), "Reserved Windows filename rejected");
    ZMROBOConnection device;
    bool uploaded = false;
    int storageSelections = 0;
    int rejectedStorageSelections = 0;
    QObject::connect(&device, &ZMROBOConnection::uploadFinished, &app, [&](bool ok) { uploaded = ok; });
    QObject::connect(&device, &ZMROBOConnection::operationFinished, &app, [&](const QString &action, bool ok) {
        if (action == "connect_storage") (ok ? storageSelections : rejectedStorageSelections)++;
    });
    device.connectDevice(ZMROBOConnection::USBStorage, directory.path());
    check(device.isConnected() && storageSelections == 1, "Explicit USB-storage path connects");
    device.connectDevice(ZMROBOConnection::USBStorage, directory.path());
    check(storageSelections == 2, "Selecting the existing USB disk still finishes the operation");
    device.connectDevice(ZMROBOConnection::USBStorage, directory.path(), {}, "changed-volume");
    check(rejectedStorageSelections == 1 && device.address() == directory.path(),
          "A stale USB volume choice preserves the current connection");
    device.upload("main.py", "print('Привет')\n");
    QFile uploadedFile(directory.path() + "/main.py");
    check(until([&] { return uploaded; }) && uploadedFile.open(QIODevice::ReadOnly) &&
          uploadedFile.readAll() == QString("print('Привет')\n").toUtf8(),
          "USB upload writes captured UTF-8 source and does not execute it");
#ifdef Q_OS_WIN
    check(ZMROBOConnection::usbStorageDevice(directory.path()).isEmpty() &&
          !device.uploadToUsb("wrong-disk.py", "pass\n", "E6", directory.path(), "invalid"),
          "Manually selecting a normal directory never permits a USB upload");
    check(QFileInfo::exists(":/robomost/zmrobo/transliterate_program.py"),
          "Program preparation is available from the compiled resource");
    uploaded = false;
    const QDir usb(directory.path());
    const auto originalName = QStringLiteral("Новая программа.py");
    device.upload(originalName, QStringLiteral("скорость = 20\ndef старт():\n    return скорость\nprint(старт(), 'Привет')\n"));
    check(until([&] { return uploaded; }), "USB upload prepares non-ASCII names using the embedded helper");
    auto programs = usb.entryList({"*.py"}, QDir::Files);
    programs.removeAll("main.py");
    const auto storedName = programs.value(0);
    QFile translatedFile(usb.filePath(storedName));
    check(programs.size() == 1 && !usb.exists(originalName) &&
          QString::fromLatin1(storedName.toLatin1()) == storedName &&
          translatedFile.open(QIODevice::ReadOnly), "USB upload stores the program under a Latin filename");
    if (translatedFile.isOpen()) {
        const auto storedCode = QString::fromUtf8(translatedFile.readAll());
        check(storedCode.contains("def start") && !storedCode.contains("скорость") &&
              storedCode.contains("'Привет'"), "USB upload transliterates identifiers and preserves string literals");
    }
#endif
    device.upload("comments.py", "# import gyro_lib\ntext = 'import gyro_lib'\n");
    check(!QFileInfo::exists(directory.path() + "/gyro_lib.py"), "Mentioning gyro library in a comment or string never overwrites device library");
    const QByteArray gyroProgram = "from gyro_lib import Gyro\nheading = Gyro(1)\n";
    uploaded = false;
    device.upload("gyro.py", QString::fromUtf8(gyroProgram));
    QFile uploadedGyroProgram(directory.path() + "/gyro.py");
    QFile uploadedGyroLibrary(directory.path() + "/gyro_lib.py");
    QFile originalGyroLibrary(PythonRunner::runtimeDirectory() + "/simulator/gyro_lib.py");
    check(uploaded && uploadedGyroProgram.open(QIODevice::ReadOnly) && uploadedGyroProgram.readAll() == gyroProgram &&
          uploadedGyroLibrary.open(QIODevice::ReadOnly) && originalGyroLibrary.open(QIODevice::ReadOnly) &&
          uploadedGyroLibrary.readAll() == originalGyroLibrary.readAll(),
          "A real gyro import stages the original library and the unchanged named program");
    uploadedGyroLibrary.close();
    uploaded = true;
    device.upload("gyro_lib.py", QString::fromUtf8(gyroProgram));
    originalGyroLibrary.seek(0);
    check(!uploaded && uploadedGyroLibrary.open(QIODevice::ReadOnly) &&
          uploadedGyroLibrary.readAll() == originalGyroLibrary.readAll(),
          "A gyro-using program cannot overwrite its library by sharing its name");
    device.disconnectDevice();
    check(!device.isConnected(), "USB storage disconnect clears device state");
    tick.stop();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
