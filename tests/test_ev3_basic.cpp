#include "app/ControllerProfile.h"
#include "app/EV3BasicCompiler.h"
#include "app/ProgramDevices.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QtEndian>

#include <iostream>

using namespace studio;

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    const QJsonObject robot{{"controller", "EV3"},
        {"sensors", QJsonArray{QJsonObject{{"port", 2}, {"type", "touch"}}}}};
    const auto path = QStringLiteral("Линия.bp");
    const auto source = QStringLiteral(R"basic(
For i = 3 To 1 Step -1
    powers[i] = Math.Max(0, i * 10)
EndFor
Reset()
If Sensor.ReadPercent(2) = 100 Then
    Motor.StartSync("BC", powers[3], 40)
ElseIf total = 0 Then
    Motor.Stop("BC", True)
EndIf
Sub Reset
    total = 0
    Motor.ResetCount("BC")
EndSub
LCD.Text(1, 0, 0, 0, "Значение: " + total)
)basic");
    QString error;
    const auto cpp = EV3BasicCompiler::translate(source, path, robot, &error);
    if (!error.isEmpty() || !cpp.contains("static void b_sub_reset()") ||
        !cpp.contains("return \"touch\"") || !cpp.contains("b_variables[\"powers\"].at(") ||
        !cpp.contains("startSync(")) {
        std::cerr << "Failed to translate a BASIC program: " << qPrintable(error) << '\n';
        return 1;
    }
    const auto catalog = EV3BasicCompiler::catalog();
    int basic = 0;
    QString allExamples;
    for (const auto &entry : catalog) {
        const auto row = entry.toObject();
        basic += row.value("basic").toBool();
        auto example = row.value("snippet").toString();
        // Exercise the code inserted by the editor after resolving tab stops.
        example.replace(QRegularExpression(R"(\$\{\d+:([^}]+)\})"), "\\1");
        error.clear();
        if (EV3BasicCompiler::translate(example, path, robot, &error).isEmpty()) {
            std::cerr << "Invalid command example: " << qPrintable(row.value("id").toString()) << ": "
                      << qPrintable(error) << '\n';
            return 7;
        }
        allExamples += example + '\n';
    }
    if (catalog.size() < 100 || basic <= 10 || basic >= catalog.size()) return 8;
    const QStringList invalid{
        "If 1 Then\nMotor.Start(\"B\", 20)", "EndSub", "Motor.Start(\"B\")",
        "program.delay()", "x = Motor.Unknown()", "x = Math.Abs((1)",
        "for i = 0 to 4\nendwhile", "folder \"sd\" \"demo\"", "x = \"unterminated",
        "x = 10 /", "While 2\nSub x\nEndSub\nEndWhile"};
    for (const auto &example : invalid) {
        error.clear();
        if (!EV3BasicCompiler::translate(example, path, robot, &error).isEmpty()
            || !error.startsWith(path + ':')) {
            std::cerr << "Missing source diagnostic for " << qPrintable(example) << '\n';
            return 2;
        }
    }
    if (!ControllerProfile::acceptsText(robot, ControllerProfile::sourceKind("TEST.SB")) ||
        ControllerProfile::acceptsText({{"controller", "NXT"}}, ControllerProfile::sourceKind("motor.bas")))
        return 3;
    QTemporaryDir directory;
    if (!QDir(directory.path()).mkpath(QStringLiteral("Пользователь/Синхронизация"))) return 4;
    const auto fileName = directory.filePath(QStringLiteral("Пользователь/Синхронизация/Программа.bp"));
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly) || file.write(source.toUtf8()) < 0) return 4;
    file.close();
    const auto staged = EV3BasicCompiler::prepareSource(fileName, directory.path(), robot, &error);
    if (!QFileInfo(staged).isFile()) return 5;

    const QJsonObject names{{"motorNames", QJsonObject{{"B", "LEFT_MOTOR"}, {"C", "RIGHT_MOTOR"}}},
                            {"sensorNames", QJsonObject{{"2", "TOUCH_SENSOR"}}}};
    auto devices = robot;
    devices["motorNames"] = names.value("motorNames");
    devices["sensorNames"] = names.value("sensorNames");
    devices["motorTypes"] = QJsonObject{{"A", "none"}, {"B", "large"}, {"C", "large"}, {"D", "none"}};
    if (!EV3BasicCompiler::validatePortNames(names).isEmpty()
        || EV3BasicCompiler::validatePortNames({{"motorNames", QJsonObject{{"B", "LEFt"}, {"C", "left"}}}}).isEmpty()
        || EV3BasicCompiler::validatePortNames({{"sensorNames", QJsonObject{{"2", "TrUe"}}}}).isEmpty()) return 10;

    const auto write = [&file](const QString &text) {
        const auto bytes = text.toUtf8();
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        const auto written = file.write(bytes);
        file.close();
        return written == bytes.size();
    };
    const auto movement = QStringLiteral(R"basic(Motor.Start(left_motor, 40)
Motor.Start(RIGHT_MOTOR, 40)
Program.Delay(1000)
Motor.Stop(LEFT_MOTOR, "True")
)basic");
    const auto saved = ProgramDevices::writeText(movement, fileName, devices);
    if (!saved.contains("\n' RoboMost devices: ") || !write(saved)) return 11;
    const auto fast = EV3BasicCompiler::prepareBrick(fileName, directory.path(), robot, true, &error);
    const auto &rbf = fast.bytecode;
    if (!rbf.startsWith("LEGO") || !fast.nativePath.isEmpty() ||
        qFromLittleEndian<quint32>(rbf.constData() + 4) != quint32(rbf.size()) ||
        !rbf.contains(QByteArray::fromHex("a500028128a60002")) ||
        !rbf.contains(QByteArray::fromHex("a500048128a60004")) ||
        !rbf.contains(QByteArray::fromHex("8582e803")) ||
        !rbf.contains(QByteArray::fromHex("a3000201"))) {
        std::cerr << "Failed to generate movement bytecode: " << qPrintable(error) << '\n';
        return 12;
    }

    auto legacy = saved;
    legacy.replace("' RoboMost devices:", "# RoboMost devices:");
    if (!write(legacy) ||
        EV3BasicCompiler::prepareBrick(fileName, directory.path(), robot, true, &error).bytecode != rbf) return 13;

    const auto dynamic = ProgramDevices::writeText(QStringLiteral(
        "power = 40\nMotor.StartPower(LEFT_MOTOR, power)\nvalue = Sensor.ReadPercent(TOUCH_SENSOR)\n"), fileName, devices);
    if (!write(dynamic)) return 14;
    if (EV3BasicCompiler::prepareBrick(fileName, directory.path(), robot, true, &error).bytecode.isEmpty()) return 15;
    if (!write(dynamic + "file = EV3File.OpenRead(\"data.txt\")\n")) return 14;
    const auto fallback = EV3BasicCompiler::prepareBrick(fileName, directory.path(), robot, true, &error);
    QFile native(fallback.nativePath);
    if (!fallback.bytecode.isEmpty() || !native.open(QIODevice::ReadOnly)) return 15;
    const auto generated = native.readAll();
    if (!generated.contains("{\"left_motor\", Value(\"B\")}") ||
        !generated.contains("{\"touch_sensor\", Value(2)}") ||
        !generated.contains("b_variables[\"left_motor\"]")) return 16;
    if (EV3BasicCompiler::prepareBrick(fileName, directory.path(), robot, false, &error).nativePath != fallback.nativePath)
        return 17;

    auto compass = robot;
    compass["sensors"] = QJsonArray{QJsonObject{{"port", 2}, {"type", "compass"}, {"mode", "heading"}}};
    for (const auto &mixed : {QStringLiteral("f = 2\nf = 3 = 4\n"),
                              QStringLiteral("If 1 = 0 Then\nf = 3 = 4\nEndIf\nIf f Then\nProgram.Delay(1)\nEndIf\n")}) {
        if (!write(mixed)) return 27;
        const auto result = EV3BasicCompiler::prepareBrick(fileName, directory.path(), robot, true, &error);
        if (!result.bytecode.isEmpty() || result.nativePath.isEmpty()) return 28;
    }
    const auto heading = QStringLiteral("Include \"Compass\"\nangle = Compass.ReadHeading(2)\n"
                                        "LCD.Text(1, 0, 0, 0, angle)\n");
    if (!write(ProgramDevices::writeText(heading, fileName, compass))) return 21;
    const auto compassProgram = EV3BasicCompiler::prepareBrick(fileName, directory.path(), robot, true, &error);
    QFile compassSource(compassProgram.nativePath);
    if (!compassProgram.bytecode.isEmpty() || !compassSource.open(QIODevice::ReadOnly)) return 22;
    const auto nativeCompass = compassSource.readAll();
    if (!nativeCompass.contains("compassHeading(") || !nativeCompass.contains("return \"compass\"")) return 23;
    if (!EV3BasicCompiler::translate("Include \"HTCompass.bpi\"", path, robot, &error).isEmpty() ||
        !error.contains("Compass")) return 24;
    error.clear();
    auto lower = EV3BasicCompiler::translate("include \"compass\"\nangle = compass.readheading(2)", path, compass, &error);
    if (!lower.contains("compassHeading(") || !error.isEmpty()) return 25;
    if (!EV3BasicCompiler::translate("Include \"../Compass\"",path,compass,&error).isEmpty()
        || !error.contains("Compass")) return 26;
    error.clear();

    devices["sensors"] = QJsonArray {
        QJsonObject{{"port", 1}, {"type", "color"}, {"mode", "reflected"}},
        QJsonObject{{"port", 2}, {"type", "ultrasonic"}, {"mode", "distanceCm"}},
        QJsonObject{{"port", 3}, {"type", "gyro"}, {"mode", "angle"},
                    {"settings", QJsonObject{{"zeroAtStart", true}}}},
        QJsonObject{{"port", 4}, {"type", "touch"}, {"mode", "touch"}},
    };
    const auto *lineUntil = R"basic(While Sensor.ReadPercent(1) < 70
Motor.Start("B", 40)
Motor.Start("C", 40)
EndWhile

Motor.Stop("B", "True")
Motor.Stop("C", "True")
)basic";
    const QPair<const char *, const char *> scenarios[] = {
        {"motor_speed_sync", R"basic(speed=50
kp=0.5
'сброс энкодеров
Motor.ResetCount("B")
Motor.ResetCount("C")
While 1=1
    otkl=Motor.GetSpeed("B") - Motor.GetSpeed("C")
    upr=otkl*kp
    Motor.Start("B",speed+upr)
    Motor.Start("C",speed-upr)
EndWhile
)basic"},
        {"line_until", lineUntil},
        {"line_unconfigured", lineUntil},
        {"line_stale_config", lineUntil},
        {"encoder_report", R"basic(kp=1
speed =50
Motor.ResetCount("B")
Motor.ResetCount("C")

while 1=1
    otrl=value = Motor.GetCount("B")-Motor.GetCount("B")
    upr=otkl*kp
    lm=speed -upr
    rm=speed - upr
    Motor.Start("B", lm)
    Motor.Start("C", rm)
    Program.Delay(1)
EndWhile
)basic"},
        {"encoder_sync", R"basic(kp=1
speed =50
Motor.ResetCount("B")
Motor.ResetCount("C")

while 1=1
    otkl = Motor.GetCount("B")-Motor.GetCount("C")
    upr=otkl*kp
    lm=speed -upr
    rm=speed + upr
    Motor.Start("B", lm)
    Motor.Start("C", rm)
    Program.Delay(1)
EndWhile
)basic"},
        {"encoder_flags", R"basic(
left = Motor.GetCount("B")
right = Motor.GetCount("C")
equal = left = right
If equal Then
    Motor.Start("B", 25)
Else
    Motor.Start("C", 15)
EndIf
)basic"},
        {"line_follow", R"basic(previous = 0
While Sensor.ReadPercent(4) = 0
    error = 48 - Sensor.ReadPercent(1)
    correction = error * 0.9 + (error - previous) * 0.2
    Motor.Start("B", 35 + correction)
    Motor.Start("C", 35 - correction)
    previous = error
    Program.Delay(10)
EndWhile
Motor.Stop("BC", True)
)basic"},
        {"wall_follow", R"basic(Sensor.SetMode(2, 0)
While Motor.GetCount("B") < 720
    correction = (Sensor.ReadRawValue(2, 0) - 25) * 2
    Motor.Start("B", 35 - correction)
    Motor.Start("C", 35 + correction)
    Program.Delay(15)
EndWhile
Motor.Stop("BC", True)
)basic"},
        {"maze", R"basic(Sub Turn
    Motor.MoveSync("BC", -30, 30, 190, True)
EndSub
Sub Forward
    Motor.StartSync("BC", 30, 30)
EndSub
While Sensor.ReadPercent(4) = 0
    If Sensor.ReadRawValue(2, 0) < 20 Then
        Turn()
    ElseIf Sensor.ReadRawValue(3, 0) > 90 Then
        Motor.StartSteer("BC", 30, -10)
    Else
        Forward()
    EndIf
    Program.Delay(10)
EndWhile
Motor.Stop("BC", True)
)basic"},
        {"keglering", R"basic(Sub Push
    Motor.Move("BC", 50, 900, True)
    Motor.Move("BC", -45, 600, True)
EndSub
While Sensor.ReadPercent(4) = 0
    If Sensor.ReadPercent(1) < 20 Then
        Motor.Move("BC", -30, 180, True)
    ElseIf Sensor.ReadRawValue(2, 0) < 24 Then
        Push()
    Else
        Motor.Start("B", 22)
        Motor.Start("C", -22)
    EndIf
EndWhile
Motor.Stop("BC", True)
)basic"},
        {"big_travel", R"basic(route[1][1] = 90
route[1][2] = 35
route[2][1] = 180
route[2][2] = -30
count = 2
For i = 1 To count
    Motor.Move("BC", route[i][2], route[i][1], True)
NextStep()
EndFor
Sub NextStep
    Speaker.Tone(20, 440, 25)
    Speaker.Wait()
    LCD.Write(0, 0, Text.Append("Step ", i))
EndSub
)basic"},
        {"rally", R"basic(times[1] = 100
times[2] = 200
For i = 2 To 1 Step -1
    Motor.ResetCount("BC")
    Motor.StartPower("BC", 80)
    While Motor.GetCount("B") < 360
        Program.Delay(10)
    EndWhile
    Motor.Stop("BC", True)
    Program.Delay(times[i])
EndFor
)basic"},
        {"array_execution", R"basic(limit = 3
For i = 1 To limit
    samples[i][2] = i * 10
    i = -999
EndFor
Sub Show
    Motor.Start("B", samples[2][2] + samples[3][2] + samples[99][2])
    Return
EndSub
Show()
)basic"},
        {"vector_execution", R"basic(size = 3
a = Vector.Init(size, 10)
b = Vector.Init(size, 15)
a[1] = 20
a = Vector.Add(size, a, b)
Motor.Start("B", a[0] + a[1] + a[9])
)basic"}
    };
    for (const auto &scenario : scenarios) {
        auto configured = devices;
        const auto id = QLatin1String(scenario.first);
        if (id == "line_unconfigured") {
            configured["sensors"] = QJsonArray{};
        } else if (id == "line_stale_config") {
            configured["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "touch"}, {"mode", "touch"}}};
        }
        if (!write(ProgramDevices::writeText(QString::fromUtf8(scenario.second), fileName, configured))) return 18;
        QElapsedTimer timer;
        timer.start();
        const auto built = EV3BasicCompiler::prepareBrick(fileName, directory.path(), robot, true, &error);
        if (!built.bytecode.startsWith("LEGO") || !built.nativePath.isEmpty()) {
            std::cerr << "Expected direct RBF compilation for " << scenario.first << ": " << qPrintable(error) << '\n';
            return 19;
        }
        std::cout << scenario.first << " " << timer.nsecsElapsed() / 1000000.0 << " ms\n";
        if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--fixtures") {
            QFile output(QDir(QString::fromLocal8Bit(argv[2])).filePath(QString::fromLatin1(scenario.first) + ".rbf"));
            if (!output.open(QIODevice::WriteOnly) || output.write(built.bytecode) != built.bytecode.size()) return 20;
        }
    }
    if (argc == 2) {
        error.clear();
        const auto compiledExamples = EV3BasicCompiler::translate(source + '\n' + allExamples, path, robot, &error);
        if (compiledExamples.isEmpty()) {
            std::cerr << qPrintable(error) << '\n';
            return 9;
        }
        QFile generated(QString::fromLocal8Bit(argv[1]));
        if (!generated.open(QIODevice::WriteOnly) || generated.write(compiledExamples.toUtf8()) < 0) return 6;
    }
    std::cout << "EV3 BASIC translation, target selection and diagnostics passed for "
              << catalog.size() << " entries, " << basic << " in the basic view\n";
}
