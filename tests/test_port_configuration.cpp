#include "device/SensorCatalog.h"
#include "ui/PortsDialog.h"
#include "ui/SensorProperties.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QImage>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <functional>

namespace {
int checks = 0;

void check(bool yes, const char *message) {
    ++checks;
    if (!yes)
        qFatal("Port configuration: %s", message);
}

QComboBox *combo(QObject &root, const QString &name) {
    auto *out = root.findChild<QComboBox *>(name);
    check(out, "combo exists");
    return out;
}

QLineEdit *text(QObject &root, const QString &name) {
    auto *out = root.findChild<QLineEdit *>(name);
    check(out, "text field exists");
    return out;
}

void select(QObject &root, const QString &name, const QString &value) {
    auto *c = combo(root, name);
    const int i = c->findData(value);
    check(i >= 0, "option exists");
    c->setCurrentIndex(i);
}

QJsonObject sensor(const QJsonObject &robot, int port) {
    for (auto value : robot.value("sensors").toArray())
        if (value.toObject().value("port").toInt() == port)
            return value.toObject();
    return {};
}

QJsonObject edit(const QJsonObject &source, const std::function<void(studio::SensorPropertiesDialog &)> &fn,
                 bool accept = true) {
    studio::SensorPropertiesDialog dialog(source);
    fn(dialog);
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    check(buttons, "sensor properties has apply and cancel");
    buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
    check(dialog.result() == (accept ? QDialog::Accepted : QDialog::Rejected),
          "sensor properties honors apply or cancel");
    return dialog.sensor();
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const QJsonObject initialSensor{{"port", 1},
                                    {"type", "color"},
                                    {"mode", "rgbRaw"},
                                    {"x", 91},
                                    {"y", -17},
                                    {"angle", 45},
                                    {"heightModules", 2},
                                    {"direction", "down"},
                                    {"unrelated", "keep"},
                                    {"settings", QJsonObject{{"custom", 77}}}};
    const QJsonObject original{{"id", 0},
                               {"leftPort", "B"},
                               {"rightPort", "C"},
                               {"bodyLength", 160},
                               {"track", 120},
                               {"motorTypes", QJsonObject{{"B", "large"}, {"C", "large"}}},
                               {"motorNames", QJsonObject{{"A", "LIFT"}}},
                               {"sensorNames", QJsonObject{{"4", "SPARE"}}},
                               {"sensors", QJsonArray{initialSensor}}};
    studio::PortsDialog ports(original);
    auto *apply = ports.findChild<QPushButton *>("applyPorts");
    check(apply && apply->isEnabled(), "initial named configuration valid");
    for (int port = 1; port <= 4; ++port)
        check(!ports.findChild<QPushButton *>("sensorSettings" + QString::number(port)),
              "ports table has no per-sensor settings buttons");
    for (auto *label : ports.findChildren<QLabel *>())
        check(label->text() != "Параметры", "ports table has no parameters column");
    check(combo(ports, "sensorMode4")->count() == 1 && !combo(ports, "sensorMode4")->isEnabled() &&
              combo(ports, "sensorMode4")->currentData().toString().isEmpty(),
          "disconnected input has disabled not-applicable mode");
    check(text(ports, "motorNameA")->text() == "LIFT" && text(ports, "sensorName4")->text() == "SPARE",
          "names of disconnected ports restored");
    text(ports, "motorNameB")->setText(" MOTOR_LEFT ");
    text(ports, "sensorName1")->setText("COLOR_LEFT");
    auto result = ports.configuration();
    check(result.value("motorNames").toObject().value("B").toString() == "MOTOR_LEFT" &&
              sensor(result, 1).value("name").toString() == "COLOR_LEFT",
          "motor and sensor aliases are trimmed and persisted");
    const auto aliases = studio::SensorCatalog::portAliases(result);
    check(aliases.value("MOTOR_LEFT") == "B" && aliases.value("COLOR_LEFT") == "S1" &&
              aliases.value("SPARE") == "S4" && aliases.value("LIFT") == "A",
          "alias mapping includes connected and disconnected ports");
    for (const auto &bad :
         QStringList{"COLOR_LEFT", "while", "GetColorHue", "ScreenBigTextLine", "FileExists", "S1", "1NAME",
                     "Имя", "two words", "_reserved", "SENSOR__COLOR", "ev3studio"}) {
        text(ports, "motorNameA")->setText(bad);
        check(!apply->isEnabled(), "invalid duplicate or reserved alias blocks apply");
    }
    text(ports, "motorNameA")->setText("LIFT");
    check(apply->isEnabled() && studio::SensorCatalog::validatePortNames(ports.configuration()).isEmpty(),
          "fixing alias unblocks apply");
    select(ports, "sensorType1", "gyro");
    select(ports, "sensorMode1", "angleAndRate");
    select(ports, "sensorType1", "color");
    check(combo(ports, "sensorMode1")->currentData().toString() == "rgbRaw",
          "changing type back restores its own mode");
    select(ports, "sensorType1", "gyro");
    check(combo(ports, "sensorMode1")->currentData().toString() == "angleAndRate",
          "each type retains its own initial mode");
    select(ports, "sensorType1", "none");
    const auto disconnected = ports.configuration();
    check(sensor(disconnected, 1).isEmpty(), "disconnect removes the deployed sensor");
    studio::PortsDialog reopened(disconnected);
    check(combo(reopened, "sensorType1")->currentData().toString() == "none" &&
              text(reopened, "sensorName1")->text() == "COLOR_LEFT",
          "disconnected input remains disconnected while retaining its alias");
    select(reopened, "sensorType1", "color");
    const auto restored = sensor(reopened.configuration(), 1);
    check(restored.value("mode").toString() == "rgbRaw" && restored.value("x").toInt() == 91 &&
              restored.value("y").toInt() == -17 && restored.value("angle").toInt() == 45 &&
              restored.value("unrelated").toString() == "keep" &&
              restored.value("settings").toObject().value("custom").toInt() == 77 &&
              restored.value("heightModules").toInt() == 2,
          "disconnect save reopen reconnect preserves profiles pose optics and unknown keys");

    using PortScope = studio::PortsDialog::Scope;
    studio::PortsDialog inherited(original, nullptr, PortScope::Diagram);
    check(text(inherited, "motorNameA")->text() == "LIFT" && !inherited.programPortNamesChanged(),
          "opening block diagram settings inherits robot aliases without creating program overrides");
    const QJsonObject programNames{{"motorNames", QJsonObject{{"A", ""}, {"B", "PROGRAM_LEFT"}}},
                                   {"sensorNames", QJsonObject{{"1", "PROGRAM_COLOR"}}}};
    studio::PortsDialog diagram(original, nullptr, PortScope::Diagram, {{"1", "reflected"}}, programNames);
    check(text(diagram, "motorNameA")->text().isEmpty() && text(diagram, "sensorName4")->text().isEmpty() &&
              text(diagram, "motorNameB")->text() == "PROGRAM_LEFT" && !diagram.programPortNamesChanged(),
          "saved program names including empty names take precedence over inherited aliases");
    text(diagram, "sensorName1")->setText(" PROGRAM_LINE ");
    select(diagram, "sensorMode1", "ambient");
    const auto configured = diagram.configuration();
    check(diagram.programPortNamesChanged() && diagram.programPortNames().value("sensorNames").toObject()
              .value("1").toString() == "PROGRAM_LINE" && diagram.initialSensorModes().value("1") == "ambient",
          "the combined dialog gathers the port's program name and startup mode");
    check(configured.value("motorNames") == original.value("motorNames") &&
              configured.value("sensorNames") == original.value("sensorNames") &&
              sensor(configured, 1).value("mode") == initialSensor.value("mode") &&
              !sensor(configured, 1).contains("name"),
          "diagram aliases and startup modes leave the robot's defaults intact");
    studio::PortsDialog scenePorts(original, nullptr, PortScope::DiagramReadOnlyRobot,
                                   {{"1", "reflected"}}, programNames);
    check(!combo(scenePorts, "sensorType1")->isEnabled() && combo(scenePorts, "sensorMode1")->isEnabled() &&
              text(scenePorts, "sensorName1")->isEnabled(),
          "the scene diagram edits aliases and startup modes with the attached sensor type read-only");

    select(reopened, "sensorType1", "gyro");
    check(combo(reopened, "sensorMode1")->currentData().toString() == "angleAndRate",
          "alternate type mode survives a disconnected save");
    select(ports, "sensorType2", "touch");
    select(ports, "sensorMode2", "bump");
    select(ports, "sensorType2", "none");
    studio::PortsDialog newPortReopened(ports.configuration());
    select(newPortReopened, "sensorType2", "touch");
    check(combo(newPortReopened, "sensorMode2")->currentData().toString() == "bump",
          "a newly configured input retains its mode after disconnect and reopen");

    const auto color = edit(initialSensor, [](studio::SensorPropertiesDialog &dialog) {
        select(dialog, "sensorInitialMode", "ambient");
        select(dialog, "sensorDirection", "forward");
        auto *height = dialog.findChild<QSpinBox *>("sensorHeightModules");
        check(height && height->minimum() == 1 && height->maximum() == 5,
              "optical height uses one to five modules");
        height->setValue(5);
        check(dialog.findChild<QLabel *>("sensorHeightMillimetres")->text() == "40 мм",
              "five modules display forty millimetres");
        text(dialog, "black")->setText("10, 20, 30");
        text(dialog, "white")->setText("800, 900, 1000");
    });
    check(color.value("direction").toString() == "forward" && color.value("heightModules").toInt() == 5 &&
              color.value("mode").toString() == "ambient" && color.value("x").toInt() == 91 &&
              color.value("angle").toInt() == 45 && color.value("unrelated").toString() == "keep",
          "field properties save direction height and mode without changing placement metadata");
    check(color.value("settings").toObject().value("black").toArray() == QJsonArray({10, 20, 30}) &&
              color.value("settings").toObject().value("custom").toInt() == 77,
          "field properties preserve unknown settings while saving calibration");
    check(edit(
              color,
              [](studio::SensorPropertiesDialog &dialog) { text(dialog, "black")->setText("100, 100, 100"); },
              false) == color,
          "cancel leaves the whole sensor unchanged");
    studio::SensorPropertiesDialog invalid(color);
    text(invalid, "white")->setText("1, 1, 1");
    invalid.findChild<QPushButton *>("applySensorProperties")->click();
    check(invalid.result() != QDialog::Accepted &&
              !invalid.findChild<QLabel *>("sensorPropertiesError")->isHidden(),
          "invalid calibration stays open with inline validation");
    const auto gyro = edit(QJsonObject{{"type", "gyro"}, {"port", 2}}, [](auto &dialog) {
        dialog.template findChild<QDoubleSpinBox *>("offset")->setValue(17.5);
        dialog.template findChild<QCheckBox *>("zeroAtStart")->setChecked(false);
        check(!dialog.template findChild<QLineEdit *>("black") &&
                  !dialog.template findChild<QComboBox *>("sensorDirection"),
              "gyro only shows its applicable settings");
    });
    check(gyro.value("settings").toObject().value("offset").toDouble() == 17.5 &&
              !gyro.value("settings").toObject().value("zeroAtStart").toBool(),
          "gyro individual settings save through reusable editor");
    const auto i2c = edit(QJsonObject{{"type", "i2c"}, {"port", 2}},
                          [](auto &dialog) {
                              dialog.template findChild<QDoubleSpinBox *>("i2cAddress7bit")->setValue(42);
                              dialog.template findChild<QDoubleSpinBox *>("i2cRegister")->setValue(16);
                              dialog.template findChild<QDoubleSpinBox *>("i2cReadLength")->setValue(4);
                              select(dialog, "i2cFormat", "f32le");
                              text(dialog, "i2cWrite")->setText("01 a0");
                              text(dialog, "simulationValues")->setText("0,0,128,63");
                          })
                         .value("settings")
                         .toObject();
    check(i2c.value("i2cAddress7bit").toInt() == 42 && i2c.value("i2cFormat").toString() == "f32le" &&
              i2c.value("i2cWrite").toString() == "01A0" &&
              i2c.value("simulationValues").toArray() == QJsonArray({0, 0, 128, 63}),
          "generic I2C preserves explicit address format command and simulation response");
    edit(QJsonObject{{"type", "ir"}, {"port", 3}}, [](auto &dialog) {
        select(dialog, "sensorInitialMode", "remoteAdvanced");
        auto *channel = dialog.template findChild<QDoubleSpinBox *>("channel");
        check(channel && channel->value() == 1 && !channel->isEnabled(),
              "changing to advanced IR mode constrains channel one immediately");
        select(dialog, "sensorInitialMode", "seeker");
        check(channel->isEnabled(), "other infrared modes allow channel selection");
    });
    const auto compass = edit(QJsonObject{{"type", "compass"}, {"port", 4}}, [](auto &dialog) {
        check(!dialog.template findChild<QLabel *>("sensorPhysicalSupport"),
              "the supported EV3 compass does not show a missing-driver warning");
        dialog.template findChild<QCheckBox *>("manualSimulationHeading")->setChecked(true);
        dialog.template findChild<QDoubleSpinBox *>("simulationHeading")->setValue(123.4);
    });
    check(compass.value("settings").toObject().value("simulationHeading").toDouble() == 123.4 &&
              studio::SensorCatalog::find("compass").physicalSupported &&
              !studio::SensorCatalog::find("irseeker").physicalSupported,
          "simulated compass heading preserves the distinction between supported compass and unsupported seeker");
    const auto automaticCompass = edit(compass, [](auto &dialog) {
        dialog.template findChild<QCheckBox *>("manualSimulationHeading")->setChecked(false);
    });
    check(!automaticCompass.value("settings").toObject().contains("simulationHeading"),
          "automatic compass removes the manual override so model direction is used");
    const auto seeker = edit(QJsonObject{{"type", "irseeker"}, {"port", 4}}, [](auto &dialog) {
        select(dialog, "sensorInitialMode", "ac");
        dialog.template findChild<QDoubleSpinBox *>("simulationDirection")->setValue(5);
        text(dialog, "simulationStrengths")->setText("10, 20, 80, 30, 15");
    });
    check(seeker.value("mode").toString() == "ac" &&
              seeker.value("settings").toObject().value("simulationDirection").toInt() == 5 &&
              seeker.value("settings").toObject().value("simulationStrengths").toArray() ==
                  QJsonArray({10, 20, 80, 30, 15}),
          "IR seeker saves explicit direction and five receiver strengths");
    for (const auto &entry : studio::SensorCatalog::all()) {
        select(ports, "sensorType2", entry.id);
        const auto *mode = combo(ports, "sensorMode2");
        check(mode->count() == (entry.modes.isEmpty() ? 1 : entry.modes.size()) &&
                  mode->isEnabled() == !entry.modes.isEmpty(),
              "all port types expose only applicable modes");
        if (entry.id != "none")
            edit(QJsonObject{{"type", entry.id}, {"port", 2}}, [](auto &) {});
    }
    for (const auto &type :
         QStringList{"color", "ultrasonic", "gyro", "touch", "ir", "irseeker", "compass"}) {
        const QImage image(studio::SensorCatalog::imagePath(type));
        check(!image.isNull() && image.hasAlphaChannel(), "supplied sensor PNG loads with transparency");
    }
    check(studio::SensorCatalog::imagePath("color", "forward") !=
                  studio::SensorCatalog::imagePath("color", "down") &&
              !QImage(studio::SensorCatalog::imagePath("color", "forward")).isNull(),
          "forward and down optical mounting use their separate supplied images");
    auto carRobot = original;
    carRobot["drive"] = QJsonObject{{"type", "car"}, {"tractionPort", "D"}, {"steeringPort", "A"}};
    carRobot["motorDevices"] = QJsonArray{};
    carRobot["motorTypes"] = QJsonObject{{"A", "large"}, {"B", "none"}, {"C", "none"}, {"D", "large"}};
    carRobot["reverseLeft"] = false;
    carRobot["motorReverse"] = QJsonObject{{"D", true}, {"A", false}};
    studio::PortsDialog carPorts(carRobot);
    check(carPorts.findChild<QCheckBox *>("motorReverseD")->isChecked(),
          "explicit physical port reversal survives reassignment from legacy wheel role");
    check(combo(carPorts, "motorRoleD")->currentText() == "Тяга" &&
              combo(carPorts, "motorRoleA")->currentText() == "Руль",
          "car roles describe traction and steering");
    const auto carResult = carPorts.configuration();
    check(carResult.value("drive").toObject().value("tractionPort").toString() == "D" &&
              carResult.value("drive").toObject().value("steeringPort").toString() == "A" &&
              carResult.value("motorReverse").toObject().value("D").toBool(),
          "applying unchanged car ports retains assignments and explicit reversal");
    for (const auto &name : {QString("RoboMost"), QString("RoboMostProgram")})
        check(!studio::SensorCatalog::aliasError({name}).isEmpty(),
              "port aliases cannot collide with generated block namespaces");

    auto nxtRobot = original;
    nxtRobot["platform"] = "ev3"; nxtRobot["controller"] = "NXT";
    auto nxtSensor = initialSensor; nxtSensor["type"] = "nxt_color";
    nxtRobot["sensors"] = QJsonArray{nxtSensor};
    nxtRobot["motorTypes"] = QJsonObject{{"A","none"},{"B","large"},{"C","large"},{"D","large"}};
    nxtRobot["motorNames"] = QJsonObject{{"D","STALE_D"}};
    nxtRobot["motorReverse"] = QJsonObject{{"D",true}};
    nxtRobot["motorDevices"] = QJsonArray{QJsonObject{{"port","D"},{"type","large"}}};
    const auto beforeNxt = nxtRobot;
    studio::PortsDialog nxtPorts(nxtRobot);
    check(nxtPorts.windowTitle().contains("NXT") && !nxtPorts.windowTitle().contains("EV3"),"NXT ports have their own controller title");
    check(!nxtPorts.findChild<QComboBox*>("motorTypeD") && !nxtPorts.findChild<QLineEdit*>("motorNameD"),"NXT has no motor D controls");
    check(combo(nxtPorts,"motorTypeA")->findData("medium")<0 && combo(nxtPorts,"motorTypeA")->findData("large")>=0,"NXT exposes its compatible motor");
    auto *nxtApply = nxtPorts.findChild<QPushButton*>("applyPorts");
    check(nxtApply->isEnabled(),"compatible NXT configuration applies");
    for(int port=1;port<=4;++port){
        const auto *picker = combo(nxtPorts,"sensorType"+QString::number(port));
        check(picker->count()==studio::SensorCatalog::forRobot(nxtRobot).size(),"NXT picker is the controller-filtered catalog");
        for(const auto &entry:studio::SensorCatalog::forRobot(nxtRobot))check(picker->findData(entry.id)>=0,"NXT compatible sensor is selectable");
        for(const auto &type:QStringList{"color","gyro","ir","energy","i2c"})check(picker->findData(type)<0,"NXT excludes EV3-only sensor choices");
    }
    auto nxtResult = nxtPorts.configuration();
    check(!nxtResult["motorTypes"].toObject().contains("D") && !nxtResult["motorNames"].toObject().contains("D") && !nxtResult["motorReverse"].toObject().contains("D") && nxtResult["motorDevices"].toArray().size()==2,"NXT output removes stale unavailable motor D metadata");
    select(nxtPorts,"motorTypeA","large");
    auto *roleA = combo(nxtPorts,"motorRoleA");
    const auto left = roleA->model()->index(roleA->findData("left"),0);
    check(left.isValid() && !(left.flags() & Qt::ItemIsEnabled),"NXT blocks duplicate left drive assignments before selection");
    select(nxtPorts,"motorRoleB","aux");select(nxtPorts,"motorRoleC","aux");
    select(nxtPorts,"motorRoleA","left");select(nxtPorts,"motorRoleB","right");
    check(nxtApply->isEnabled(),"NXT drive can be reassigned among A-C");
    nxtResult=nxtPorts.configuration();
    check(nxtResult["leftPort"]=="A"&&nxtResult["rightPort"]=="B","NXT drive assignments roundtrip");
    check(sensor(nxtResult,1)["type"]=="nxt_color"&&nxtRobot==beforeNxt,"NXT sensor and original source remain intact");
    auto invalidNxt=nxtRobot;invalidNxt["sensors"]=QJsonArray{initialSensor};
    studio::PortsDialog unsupportedNxt(invalidNxt);
    check(!unsupportedNxt.findChild<QPushButton*>("applyPorts")->isEnabled()&&unsupportedNxt.findChild<QLabel*>("portValidation")->text().contains("NXT"),"imported EV3-only active sensor blocks NXT apply with explanation");
    check(combo(unsupportedNxt,"sensorType1")->currentData().toString()=="color","incompatible imported sensor is retained until user resolves it");
    select(unsupportedNxt,"sensorType1","nxt_touch");
    check(unsupportedNxt.findChild<QPushButton*>("applyPorts")->isEnabled(),"choosing compatible NXT sensor resolves imported mismatch");

    auto spikeRobot = original; spikeRobot["controller"] = "SPIKE";
    spikeRobot["sensors"] = QJsonArray{QJsonObject{{"port",6},{"type","color"},{"controller","SPIKE"}}};
    spikeRobot["motorTypes"] = QJsonObject{{"B","large"},{"C","large"}};
    spikeRobot["motorNames"] = QJsonObject{};
    studio::PortsDialog spikePorts(spikeRobot);
    check(spikePorts.windowTitle().contains("SPIKE"),"SPIKE ports name the selected controller");
    check(combo(spikePorts,"motorTypeF") && combo(spikePorts,"sensorType6"),"SPIKE exposes six shared motor/sensor sockets");
    auto *spikeApply=spikePorts.findChild<QPushButton*>("applyPorts");
    check(spikeApply->isEnabled(),"SPIKE motors B/C and sensor F can coexist");
    for(const auto &type:QStringList{"gyro","ir","nxt_color","nxt_touch","compass"})check(combo(spikePorts,"sensorType1")->findData(type)<0,"SPIKE device picker excludes other-controller hardware");
    text(spikePorts,"sensorName6")->setText("COLOR_FRONT");
    auto spikeResult=spikePorts.configuration();
    check(sensor(spikeResult,6)["controller"]=="SPIKE"&&sensor(spikeResult,6)["type"]=="color"&&spikeResult["sensorNames"].toObject()["6"]=="COLOR_FRONT","SPIKE six-port sensor and alias roundtrip with artwork controller");
    select(spikePorts,"motorTypeF","medium");
    check(!spikeApply->isEnabled()&&spikePorts.findChild<QLabel*>("portValidation")->text().contains("занят"),"SPIKE rejects motor and sensor on the same physical F socket");
    select(spikePorts,"motorTypeF","none");check(spikeApply->isEnabled(),"SPIKE shared socket conflict resolves without losing sensor");
    select(spikePorts,"motorTypeE","medium");text(spikePorts,"motorNameE")->setText("ARM_MOTOR");
    spikeResult=spikePorts.configuration();check(spikeResult["motorTypes"].toObject()["E"]=="medium"&&spikeResult["motorNames"].toObject()["E"]=="ARM_MOTOR","SPIKE motor E and named alias persist");

    const QJsonObject spikeProfile{{"controller","SPIKE"}};
    check(studio::SensorCatalog::normaliseMode("color","rgbRaw",spikeProfile)=="rgbi"&&studio::SensorCatalog::normaliseMode("ultrasonic","distanceCm",spikeProfile)=="distanceMm","SPIKE legacy internal modes migrate to its own API names");
    auto *spikeColorMode=combo(spikePorts,"sensorMode6");
    check(spikeColorMode->count()==3&&spikeColorMode->findData("reflection")>=0&&spikeColorMode->findData("rgbi")>=0&&spikeColorMode->findData("ambient")<0,"SPIKE color exposes only reflection/color/RGBI modes");
    spikeColorMode->setCurrentIndex(spikeColorMode->findData("rgbi"));
    check(sensor(spikePorts.configuration(),6)["mode"]=="rgbi","SPIKE color mode survives ports apply");
    const auto spikeDistance=edit(QJsonObject{{"type","ultrasonic"},{"controller","SPIKE"},{"port",4},{"mode","distanceMm"}},[](auto &dialog){
        auto *mode=dialog.template findChild<QComboBox*>("sensorInitialMode");
        auto *maximum=dialog.template findChild<QDoubleSpinBox*>("maxDistanceMm");
        check(mode&&mode->count()==1&&mode->currentData().toString()=="distanceMm"&&maximum,"SPIKE distance editor uses millimetres");
        check(!dialog.template findChild<QCheckBox*>("simulationListen")&&!dialog.template findChild<QDoubleSpinBox*>("maxDistance"),"SPIKE has no EV3 listen/cm controls");maximum->setValue(1500);
    });
    check(spikeDistance["mode"]=="distanceMm"&&spikeDistance["settings"].toObject()["maxDistanceMm"].toInt()==1500,"SPIKE distance mode and range persist");
    const auto spikeForce=edit(QJsonObject{{"type","touch"},{"controller","SPIKE"},{"port",5},{"mode","pressed"},{"settings",QJsonObject{{"simulationForce",37}}}},[](auto &dialog){
        auto *mode=dialog.template findChild<QComboBox*>("sensorInitialMode");
        check(mode&&mode->findData("force")>=0&&mode->findData("pressed")>=0&&mode->currentData().toString()=="pressed","SPIKE force editor exposes its own API");
        check(!dialog.template findChild<QCheckBox*>("resetBumpsAtStart")&&!dialog.template findChild<QDoubleSpinBox*>("debounceMs"),"SPIKE force has no EV3 bump controls");
    });
    check(spikeForce["mode"]=="pressed"&&spikeForce["settings"].toObject()["simulationForce"].toInt()==37,"SPIKE force manual value and mode roundtrip");

    QPalette light = app.palette();
    light.setColor(QPalette::Window, Qt::white);
    light.setColor(QPalette::Base, QColor(245, 245, 245));
    light.setColor(QPalette::Text, Qt::black);
    light.setColor(QPalette::WindowText, Qt::black);
    app.setPalette(light);
    app.setProperty("studioLightTheme", true);
    studio::PortsDialog lightPorts(original);
    studio::SensorPropertiesDialog lightProperties(initialSensor);
    check(lightPorts.styleSheet().isEmpty() && lightProperties.styleSheet().isEmpty() &&
              lightProperties.findChild<studio::SensorPropertiesEditor *>()->palette().color(
                  QPalette::Window) == Qt::white,
          "ports and field properties inherit the application light palette");
    if (argc > 1) {
        lightPorts.resize(900, 500);
        lightPorts.grab().save(QString::fromLocal8Bit(argv[1]) + "/ports-v04-light.png");
        lightProperties.grab().save(QString::fromLocal8Bit(argv[1]) + "/sensor-v04-light.png");
    }
    qInfo() << checks << "port configuration checks passed";
    return 0;
}
