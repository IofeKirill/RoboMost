#include "app/PythonPortDeclarations.h"
#include "sim/ZMRobotData.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <iostream>

namespace {
int checks = 0, failures = 0;
void check(bool ok, const char *text) { ++checks; if (!ok) { ++failures; std::cerr << "FAIL: " << text << '\n'; } }
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    auto robot = studio::ZMRobotData::defaults("E7");
    robot["motorNames"] = QJsonObject{{"A", "MOTOR_LEFT, DRIVE"}, {"H", "GRIP"}};
    robot["sensors"] = QJsonArray{QJsonObject{{"port", 8}, {"name", "LIGHT"}}};
    auto legacyRobot = robot;
    legacyRobot["controller"] = "H";
    const QString legacySource = "import rcu\nrcu.SetMotor(1, 30)\n";
    const auto rejectedLegacy = studio::PythonPortDeclarations::synchronize(legacySource, legacyRobot);
    check(rejectedLegacy.error.contains("H-RCU") && !rejectedLegacy.changed && rejectedLegacy.text == legacySource,
          "removed H controller cannot rewrite source or insert fallback imports");
    check(studio::PythonPortDeclarations::validatePortNames(legacyRobot).contains("H-RCU"),
          "removed H controller cannot create Python aliases");
    const QString initial = "#!/usr/bin/python3\n# Программа ученика\n\"\"\"Описание с примером:\n# ---------- Настройки моторов и датчиков ----------\n\"\"\"\nfrom __future__ import annotations\nfrom typing import (\n    Optional,\n    List,\n)\nimport rcu\n\nrcu.SetMotor(MOTOR_LEFT, 30)\n";
    const auto update = studio::PythonPortDeclarations::synchronize(initial, robot);
    check(update.error.isEmpty(), qPrintable(update.error));
    check(update.changed, "Named ports produce an inserted settings block");
    check(update.text.startsWith("#!/usr/bin/python3\n# Программа ученика\n\"\"\"Описание"), "Shebang, comments and module docstring stay at beginning");
    check(update.text.indexOf("MOTOR_LEFT = 1") > update.text.indexOf("import rcu"), "Declarations follow all imports including future and multiline imports");
    check(update.text.indexOf("MOTOR_LEFT = 1") < update.text.indexOf("rcu.SetMotor(MOTOR_LEFT"), "Declarations precede first executable statement");
    check(update.text.contains("DRIVE = 1  # устройство подключено на порт Motor 1"), "Multiple aliases for one motor retain firmware one-based values");
    check(update.text.contains("GRIP = 8") && update.text.contains("LIGHT = 8"), "E7 motor8 and sensor8 retain their full supported range");
    const auto twice = studio::PythonPortDeclarations::synchronize(update.text, robot);
    check(twice.error.isEmpty() && !twice.changed && twice.text == update.text, "Synchronizing twice does not alter source or duplicate the settings block");
    auto renamed = robot; renamed["motorNames"] = QJsonObject{{"B", "MOTOR_LEFT"}};
    const auto moved = studio::PythonPortDeclarations::synchronize(update.text, renamed);
    check(moved.error.isEmpty() && moved.text.contains("MOTOR_LEFT = 2"), "Moving a named device rewrites its port value");
    check(!moved.text.contains("DRIVE =") && !moved.text.contains("GRIP ="), "Deleted aliases disappear from owned block");
    auto conflictRobot = robot; conflictRobot["motorNames"] = QJsonObject{{"A", "VALUE"}}; conflictRobot["sensors"] = QJsonArray{};
    const auto conflict = studio::PythonPortDeclarations::synchronize("import rcu\nVALUE = object()\n", conflictRobot);
    check(!conflict.error.isEmpty() && conflict.text == "import rcu\nVALUE = object()\n" && !conflict.changed, "Manual variable declaration is never overwritten");
    check(!studio::PythonPortDeclarations::synchronize("import custom as VALUE\n", conflictRobot).error.isEmpty(), "Import binding conflicts are rejected");
    check(!studio::PythonPortDeclarations::synchronize("def VALUE():\n    return 1\n", conflictRobot).error.isEmpty(), "Function binding conflicts are rejected");
    check(studio::PythonPortDeclarations::synchronize("# VALUE = 4\ntext = 'VALUE = 2'\n", conflictRobot).error.isEmpty(), "Comments and strings do not create fake declaration conflicts");
    const QString annotated = "import rcu\nMOTOR_LEFT = 7  # устройство подключено на порт Motor 7\n\nrcu.SetMotor(MOTOR_LEFT, 20)\n";
    const auto adopt = studio::PythonPortDeclarations::synchronize(annotated, renamed);
    check(adopt.error.isEmpty() && adopt.text.count("MOTOR_LEFT =") == 1 && adopt.text.contains("MOTOR_LEFT = 2"), "Existing extension annotations are adopted and stale port comments corrected");
    const auto unknown = QString(update.text).replace("# --------------------------------------------------", "CALIBRATION = 42\n# keep calibration\n# --------------------------------------------------");
    const auto preserve = studio::PythonPortDeclarations::synchronize(unknown, renamed);
    check(preserve.error.isEmpty() && preserve.text.contains("CALIBRATION = 42\n# keep calibration"), "Non-device settings and their comments survive a rewrite");
    auto calibration = conflictRobot; calibration["motorNames"] = QJsonObject{{"A", "CALIBRATION"}};
    check(!studio::PythonPortDeclarations::synchronize(unknown, calibration).error.isEmpty(), "New alias cannot overwrite a retained non-device setting inside markers");
    auto duplicate = robot; duplicate["motorNames"] = QJsonObject{{"A", "LEFT"}, {"B", "LEFT"}};
    check(!studio::PythonPortDeclarations::validatePortNames(duplicate).isEmpty(), "Duplicate aliases across devices are rejected");
    duplicate["motorNames"] = QJsonObject{{"A", "K"}, {"B", QString::fromUtf8("Ｋ")}};
    check(!studio::PythonPortDeclarations::validatePortNames(duplicate).isEmpty(), "Python NFKC-equivalent identifiers cannot name different ports");
    auto reserved = robot; reserved["motorNames"] = QJsonObject{{"A", "class"}};
    check(!studio::PythonPortDeclarations::validatePortNames(reserved).isEmpty(), "Python keywords cannot be aliases");
    reserved["motorNames"] = QJsonObject{{"A", "rcu"}};
    check(!studio::PythonPortDeclarations::validatePortNames(reserved).isEmpty(), "Port alias cannot replace imported controller library");
    reserved["motorNames"] = QJsonObject{{"A", "time"}};
    check(!studio::PythonPortDeclarations::validatePortNames(reserved).isEmpty(), "Port alias cannot replace a standard runtime module");
    auto unicode = conflictRobot; unicode["motorNames"] = QJsonObject{{"A", "ЛЕВЫЙ"}};
    const auto russian = studio::PythonPortDeclarations::synchronize("# Школьная программа\nprint(ЛЕВЫЙ)\n", unicode);
    check(russian.error.isEmpty() && russian.text.contains("ЛЕВЫЙ = 1"), "Valid Unicode Python identifiers remain supported");
    auto emptyRobot = studio::ZMRobotData::defaults();
    check(!studio::PythonPortDeclarations::synchronize("import rcu\n", emptyRobot).changed, "No empty settings block is added without aliases");
    const auto crlf = studio::PythonPortDeclarations::synchronize("import rcu\r\n\r\nrcu.SetRcuStop()\r\n", renamed);
    check(crlf.error.isEmpty() && !QString(crlf.text).replace("\r\n", "").contains('\n'), "CRLF source keeps its line endings");
    const auto rawDoc = studio::PythonPortDeclarations::synchronize("r\"\"\"A raw module description\"\"\"\nfrom __future__ import annotations\nprint(MOTOR_LEFT)\n", renamed);
    check(rawDoc.error.isEmpty() && rawDoc.text.indexOf("MOTOR_LEFT =") > rawDoc.text.indexOf("from __future__ import annotations"), "Raw module docstring never causes assignment before future import");
    const auto malformed = studio::PythonPortDeclarations::synchronize("# ---------- Настройки моторов и датчиков ----------\nMOTOR_LEFT = 1\n", renamed);
    check(!malformed.error.isEmpty() && !malformed.changed, "Unclosed settings markers are rejected without source loss");
    const auto repeated = studio::PythonPortDeclarations::synchronize(update.text + update.text, robot);
    check(!repeated.error.isEmpty(), "Multiple actual settings blocks are rejected");
    const auto noFinalLine = studio::PythonPortDeclarations::synchronize("import rcu", renamed);
    check(noFinalLine.error.isEmpty() && noFinalLine.text.contains("import rcu\n# ----------"), "Missing final newline does not concatenate import and marker");
    QJsonObject spike{{"platform", "ev3"}, {"controller", "SPIKE"},
        {"motorNames", QJsonObject{{"B", "LEFT"}, {"C", "RIGHT"}, {"E", "LIFT"}}},
        {"sensors", QJsonArray{QJsonObject{{"port", 6}, {"name", "FRONT"}}}}};
    const QString spikeInput = "\"\"\"SPIKE lesson\"\"\"\nfrom __future__ import annotations\nasync def main():\n    motor.run(LEFT, 300)\n    value = distance_sensor.distance(FRONT)\n    await runloop.sleep_ms(100)\nrunloop.run(main())\n";
    const auto spikeUpdate = studio::PythonPortDeclarations::synchronize(spikeInput, spike);
    check(spikeUpdate.error.isEmpty() && spikeUpdate.changed, "SPIKE aliases and missing platform imports synchronize together");
    check(spikeUpdate.text.contains("LEFT = port.B") && spikeUpdate.text.contains("FRONT = port.F"), "SPIKE aliases use typed port expressions across all six shared ports");
    check(spikeUpdate.text.contains("from hub import port\n") && spikeUpdate.text.contains("import motor\n") && spikeUpdate.text.contains("import distance_sensor\n") && spikeUpdate.text.contains("import runloop\n"), "SPIKE imports only the referenced official modules");
    check(!spikeUpdate.text.contains("import rcu") && !spikeUpdate.text.contains("import sensor\n"), "SPIKE source never receives ZMROBO imports");
    check(spikeUpdate.text.indexOf("from hub import port") > spikeUpdate.text.indexOf("from __future__ import annotations"), "Automatic imports preserve future-import placement");
    const auto spikeTwice = studio::PythonPortDeclarations::synchronize(spikeUpdate.text, spike);
    check(spikeTwice.error.isEmpty() && !spikeTwice.changed, "SPIKE imports and alias expressions remain idempotent");
    const auto existingSpike = studio::PythonPortDeclarations::synchronize("from hub import (button,\n    port)\nimport motor as m\nmotor.run(LEFT, 300)\n", spike);
    check(existingSpike.error.isEmpty() && !existingSpike.text.contains("from hub import port\n") && existingSpike.text.contains("import motor\n"), "Existing multiline hub imports and renamed module bindings are respected");
    auto clashingPort = studio::PythonPortDeclarations::synchronize("port = object()\n", spike);
    check(!clashingPort.error.isEmpty() && clashingPort.text == "port = object()\n", "Manual port binding cannot be overwritten by SPIKE module injection");
    auto noNames = studio::ZMRobotData::defaults();
    const auto autoImports = studio::PythonPortDeclarations::synchronize("# sensor.GetTouch(1)\ntext = 'motor.SetMotor'\nsensor.GetTouch(1)\n", noNames);
    check(autoImports.error.isEmpty() && autoImports.text.contains("import sensor\n") && !autoImports.text.contains("import motor\n"), "ZM auto-import ignores strings and comments and adds only used module");
    const auto customObject = studio::PythonPortDeclarations::synchronize("motor = object()\nmotor.run()\n", noNames);
    check(!customObject.changed && !customObject.text.contains("import motor"), "Automatic imports never replace a manually bound object");
    const auto foreign = studio::PythonPortDeclarations::synchronize("rcu.SetMotor(1,30)\n", QJsonObject{{"controller", "SPIKE"}});
    check(!foreign.text.contains("import rcu"), "Foreign constructor API is not silently imported into SPIKE");
    const auto attrOnly = studio::PythonPortDeclarations::synchronize("robot.motor.SetMotor(1,30)\n", noNames);
    check(!attrOnly.text.contains("import motor"), "Object attributes do not cause unrelated module imports");
    const QString separated = "import rcu\nimport motor\n\n\n# Движение\nmotor.SetMotor(1, 50)\niot.Connect()\n";
    const auto inserted = studio::PythonPortDeclarations::importCommandModule(separated, noNames, "iot.Connect()");
    check(inserted == "import rcu\nimport motor\nimport iot\n\n\n# Движение\nmotor.SetMotor(1, 50)\niot.Connect()\n",
          "A command import joins the top import group before the existing separator and body comment");
    check(studio::PythonPortDeclarations::importCommandModule(inserted, noNames, "iot.Connect()") == inserted,
          "Repeating the same command never adds a second import");
    const QString header = "#!/usr/bin/python3\r\n# coding: utf-8\r\n";
    const QString docstring = "r\"\"\"Описание.\r\nimport motor\r\n\"\"\"\r\n";
    const QString multiline = "from __future__ import annotations\r\nfrom typing import (\r\n    Optional,  # Для аннотаций\r\n)\r\n";
    const QString motorCall = "motor.SetMotor(1, 50)\r\n";
    check(studio::PythonPortDeclarations::importCommandModule(header + docstring + multiline + motorCall, noNames, motorCall)
              == header + docstring + multiline + "import motor\r\n\r\n" + motorCall,
          "A new import follows a complete multiline import and keeps encoding, docstring, future import and CRLF");
    check(studio::PythonPortDeclarations::importCommandModule(header + docstring + motorCall, noNames, motorCall)
              == header + docstring + "import motor\r\n\r\n" + motorCall,
          "The first import starts after the module header and is separated from code");
    const QString continuation = "import rcu, \\\n    motor\n\n";
    check(studio::PythonPortDeclarations::importCommandModule(continuation + motorCall, noNames, motorCall) == continuation + motorCall,
          "A backslash-continued module import already binds the module");
    check(studio::PythonPortDeclarations::importCommandModule(continuation + "iot.Connect()\n", noNames, "iot.Connect()")
              == "import rcu, \\\n    motor\nimport iot\n\niot.Connect()\n",
          "A new module follows the entire backslash-continued import");
    const auto call = studio::PythonPortDeclarations::commandInsertion("import motor as drive\n", noNames,
                                                                         "value = sensor.GetTouch(1)\nmotor.SetMotor(1, 30)");
    check(call.snippet == "value = sensor.GetTouch(1)\ndrive.SetMotor(1, 30)" && call.imports == "import sensor\n",
          "Command insertion imports multi-line assignments and reuses a renamed module");
    const auto direct = studio::PythonPortDeclarations::commandInsertion("from motor import SetMotor as move_one\n", noNames, "motor.SetMotor(1, 30)");
    check(direct.snippet == "move_one(1, 30)" && direct.imports.isEmpty(), "A directly imported callable is reused");
    const auto owned = studio::PythonPortDeclarations::synchronize("print(LEFT)\n", renamed, true);
    check(owned.error.isEmpty() && studio::PythonPortDeclarations::synchronize(owned.text, noNames).text == owned.text,
          "A program-owned names block survives synchronization with an unconfigured robot");
    check(studio::PythonPortDeclarations::readNames(owned.text, renamed).value("motorNames").toObject() == renamed.value("motorNames").toObject(),
          "Reopening the port dialog can recover the program names from the saved block");
    auto e6 = studio::ZMRobotData::defaults("E6");
    auto full = e6;
    full["motorNames"] = QJsonObject{{"A","RIGHT_MOTOR"},{"C","LEFT_MOTOR"}};
    full["sensorNames"] = QJsonObject{{"1","FRONT_LASER"},{"2","RIGHT_LASER"},{"6","COLOR_SENSOR"},{"7","LAMPA_PORT"}};
    const auto oldBlock = studio::PythonPortDeclarations::synchronize("import rcu\n# student\nprint(FRONT_LASER)\n", full).text;
    check(studio::PythonPortDeclarations::synchronize(oldBlock, e6).text == oldBlock, "E6 empty model retains legacy aliases");
    auto names = studio::PythonPortDeclarations::readNames(oldBlock, e6);
    auto sensors = names["sensorNames"].toObject();
    check(sensors.size()==4 && names["motorNames"].toObject().size()==2,"E6 recovers six names");
    sensors.remove("2");
    full["sensorNames"] = sensors;
    check(studio::PythonPortDeclarations::synchronize(oldBlock, full).text == oldBlock,"Partial scene preserves program");
    const auto changed = studio::PythonPortDeclarations::synchronize(oldBlock,full,true).text;
    check(!changed.contains("RIGHT_LASER") && changed.contains("LAMPA_PORT") && changed.contains("# student") &&
          studio::PythonPortDeclarations::synchronize(changed,e6).text==changed,"Explicit deletion and reopen");
    check(!studio::PythonPortDeclarations::synchronize(changed,e6,true).text.contains("LEFT_MOTOR"),"Explicit clear");
    std::cout << checks << " Python port checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
