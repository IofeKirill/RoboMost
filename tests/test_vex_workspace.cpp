#include <QtWidgets>
#include <QtNetwork>
#define private public
#include "app/MainWindow.h"
#include "blocks/BlocksEditor.h"
#undef private
#include "sim/World.h"
#include "sim/Canvas.h"
#include "app/ControllerProfile.h"
#include "editor/CodeEditor.h"
#include "ui/RobotSettingsPanel.h"
#include "ui/SensorProperties.h"
#include "device/SensorGeometry.h"
#include <cmath>
#include <iostream>

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("VexWorkspace");
    qputenv("XDG_DATA_HOME", (temporary.path() + "/data").toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings().setValue("onboarding/enabled", false);
    QStringList recent;
    for (int i = 0; i < 6; ++i) {
        QFile project(temporary.filePath(QStringLiteral("Project %1.robomost").arg(i)));
        if (!project.open(QIODevice::WriteOnly)) return 16;
        project.write("{}");
        recent.append(project.fileName());
    }
    QSettings().setValue("projects/recent", recent);
    QSettings().setValue("commands/favorites/IQ2", QStringList{"zm:vex.motor.spin.port6"});
    studio::MainWindow window;
    window.show();
    auto *vexCard = window.findChild<QPushButton *>("homeVexIQ");
    const QImage artwork(":/home/card-layers-2x/vex-sprint.png");
    if (!vexCard || artwork.isNull()) return 9;
    for (int y = 0; y < artwork.height(); ++y)
        for (int x = 0; x < qCeil(artwork.width() * .38); ++x)
            if (qAlpha(artwork.pixel(x,y)) != 0) return 9;
    for (const QSize size : {QSize(640, 360), QSize(800, 450), QSize(1024, 600),
                             QSize(1366, 768), QSize(1920, 1080), QSize(2560, 1080)}) {
        window.resize(size);
        QApplication::processEvents();
        QApplication::processEvents();
        if (!vexCard->isVisible() || vexCard->grab().isNull()) return 9;
        auto *scroll = window.findChild<QScrollArea *>("homeScroll");
        if (!scroll || scroll->verticalScrollBar()->maximum() > 0) {
            std::cerr << "Home needs scrolling at " << size.width() << 'x' << size.height()
                      << " (range " << (scroll ? scroll->verticalScrollBar()->maximum() : -1) << ")\n";
            return 16;
        }
        for (const auto *name : {"homeBrand", "homeNewProject", "homeOpenProgram", "homeOpenProject",
                                "homeCreateProject", "homeZMROBO", "homeVexIQ", "homeArduinoCircuits",
                                "homeCreateField", "homeOpen3D", "homeWaterPolygons"}) {
            const auto *widget = window.findChild<QWidget *>(name);
            if (!widget || !widget->isVisible() ||
                !scroll->viewport()->rect().contains(QRect(widget->mapTo(scroll->viewport(), QPoint()), widget->size()))) {
                std::cerr << name << " is outside the viewport at " << size.width() << 'x' << size.height() << '\n';
                return 16;
            }
        }
    }
    window.resize(1152, 720);

    bool chassisFiltered = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto *family = dialog->findChild<QComboBox *>("addRobotPlatform");
        auto *controller = dialog->findChild<QComboBox *>("addRobotController");
        auto *chassis = dialog->findChild<QComboBox *>("addRobotChassis");
        if (family && controller && chassis) {
            family->setCurrentIndex(family->findData("zmrobo"));
            controller->setCurrentIndex(controller->findData("E6"));
            const bool e6 = chassis->count() == 3 && chassis->findData("m6") < 0;
            controller->setCurrentIndex(controller->findData("M6"));
            const bool m6 = chassis->count() == 1 && chassis->currentData() == "m6";
            controller->setCurrentIndex(controller->findData("E7"));
            chassisFiltered = e6 && m6 && chassis->count() == 1 && chassis->currentText() == "E7";
        }
        dialog->reject();
    });
    window.addRobot(QString());
    if (!chassisFiltered) return 10;

    bool projectGenerationChecked = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto *controller = dialog->findChild<QComboBox *>("projectController");
        auto *kind = dialog->findChild<QComboBox *>("projectProgramKind");
        if (!controller || !kind || controller->currentData() != "IQ2" ||
            controller->findData("IQ1") < 0 || kind->findData("python") < 0) {
            dialog->reject();
            return;
        }
        controller->setCurrentIndex(controller->findData("IQ1"));
        const bool firstGenerationAvailable = controller->currentData() == "IQ1" && kind->findData("python") < 0;
        controller->setCurrentIndex(controller->findData("IQ2"));
        if (!firstGenerationAvailable || kind->findData("python") < 0) {
            dialog->reject();
            return;
        }
        kind->setCurrentIndex(kind->findData("python"));
        projectGenerationChecked = true;
        dialog->accept();
    });
    vexCard->click();
    if (!projectGenerationChecked) {
        std::cerr << "The VEX IQ project dialog must default to IQ2 and allow selecting IQ1.\n";
        return 13;
    }
    const auto config = window.m_world->robotConfig(window.m_contextRobot);
    const auto file = window.activeProgramPath();
    if (!studio::VexIQ::matches(config) || !file.endsWith(".py") || !window.programCompatible(window.m_contextRobot)) {
        std::cerr << "IQ2 Python project failed to bind.\n";
        return 2;
    }
    const int id = window.m_contextRobot;
    QString error;
    auto *code = window.editor();
    if (!code) return 14;
    for (int attempt = 0; attempt < 2; ++attempt) {
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *name = dialog->findChild<QLineEdit *>("vexPortName1");
            auto *sensor = dialog->findChild<QComboBox *>("vexPortDevice12");
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            if (!name || !sensor || !buttons || sensor->findData("sonar") < 0 ||
                sensor->findData("distance") < 0 || sensor->findData("color") < 0 ||
                sensor->findData("optical") < 0) {
                dialog->reject();
                return;
            }
            name->setText("left_wheel");
            sensor->setCurrentIndex(sensor->findData("sonar"));
            buttons->button(QDialogButtonBox::Apply)->click();
        });
        window.configureVexPorts(id, nullptr, code);
    }
    if (code->source().count("left_wheel = vex.Motor(vex.Ports.PORT1, False)") != 1 ||
        code->source().count("RoboMost VEX devices begin") != 1 ||
        code->source().contains("motor_1 =")) {
        std::cerr << "Applying VEX ports must update one declaration for the named motor.\n";
        return 14;
    }
    bool namedCommand = false, groupedSensor = false;
    int spinRows = 0;
    QComboBox *motorTarget = nullptr, *rangeTarget = nullptr;
    const auto selection = [&] {
        motorTarget = nullptr;
        rangeTarget = nullptr;
        for (auto *combo : window.m_commands->findChildren<QComboBox *>("vexCommandTarget")) {
            const auto section = combo->property("vexTargetSection").toString();
            if (section == "Моторы") motorTarget = combo;
            if (section.endsWith(" / Расстояние")) rangeTarget = combo;
        }
    };
    for (QTreeWidgetItemIterator it(window.m_commands); *it; ++it) {
        const auto command = (*it)->data(0, Qt::UserRole + 2).toJsonObject();
        auto *group = (*it)->parent();
        if (!group || !group->parent()) continue;
        if (command.value("id") == "vex.motor.spin") {
            ++spinRows;
            namedCommand = group->text(0) == "Вращение и остановка" && group->parent()->text(0) == "Моторы" &&
                           command.value("snippet").toString().startsWith("left_wheel.spin(");
        }
        if (command.value("id") == "vex.optical.brightness")
            groupedSensor = group->text(0) == "Линия и цвет" && group->parent()->text(0) == "Датчики";
    }
    selection();
    if (!namedCommand || spinRows != 1 || !groupedSensor || !motorTarget || !rangeTarget ||
        motorTarget->count() != 2 || rangeTarget->count() != 2 || !motorTarget->currentText().startsWith("left_wheel"))
        return 15;
    motorTarget->setCurrentIndex(motorTarget->findData("motor:6"));
    QApplication::processEvents();
    selection();
    if (!rangeTarget) return 15;
    rangeTarget->setCurrentIndex(rangeTarget->findData("sonar:12"));
    QApplication::processEvents();
    window.m_commandScope->setChecked(false);
    bool secondMotor = false, sonar = false;
    for (QTreeWidgetItemIterator it(window.m_commands); *it; ++it) {
        const auto command = (*it)->data(0, Qt::UserRole + 2).toJsonObject();
        const auto *group = (*it)->parent();
        if (!group || (*it)->isHidden()) continue;
        if (command.value("id") == "vex.motor.spin" && group->text(0) == "Моторы")
            secondMotor = command.value("snippet").toString().startsWith("motor_6.spin(");
        if (command.value("id") == "vex.distance.distance")
            sonar = command.value("snippet").toString().startsWith("sonar_12.distance(");
    }
    if (!secondMotor || !sonar || QSettings().value("commands/favorites/IQ2").toStringList() !=
                                  QStringList{"zm:vex.motor.spin"}) return 15;
    const auto sensors = config.value("sensors").toArray();
    if (sensors.size() != 3 || !config.value("frontSensorPlate").toBool() ||
        sensors.at(0).toObject().value("vexDevice") != "optical" ||
        std::abs(sensors.at(0).toObject().value("height").toDouble() - 7.5) > 1 ||
        sensors.at(2).toObject().value("vexDevice") != "distance" ||
        !window.m_world->vexCommand(id, "vex_sensor_installed", {5}, &error).toBool()) {
        std::cerr << "The 2D IQ2 model is missing the front sensors.\n";
        return 12;
    }
    auto *panel = window.findChild<studio::RobotSettingsPanel *>();
    if (!panel) return 17;
    panel->setRobotId(id);
    panel->selectSensor(id, 5);
    auto *controller = panel->findChild<QComboBox *>("robotController");
    auto *sensor = panel->findChild<QComboBox *>("robotSensorPicker");
    if (!controller || controller->currentData() != "IQ2" || controller->count() != 2 ||
        controller->findData("EV3") >= 0 || !sensor || sensor->findData(12) < 0 || sensor->currentData() != 5 ||
        !sensor->currentText().contains("Лазерный")) return 17;
    controller->setCurrentIndex(controller->findData("IQ1"));
    QApplication::processEvents();
    const auto swapped = window.m_world->robotConfig(id);
    if (swapped.value("controller") != "IQ1" || swapped.value("sensors").toArray().size() != 4 ||
        swapped.value("motorTypes").toObject().value("F") != "large") return 17;
    controller->setCurrentIndex(controller->findData("IQ2"));
    QApplication::processEvents();

    studio::World rangeWorld;
    for (const auto *brain : {"IQ1", "IQ2"}) {
        for (const auto *device : {"sonar", "distance"}) {
            auto fixture = studio::World::defaultScene("empty");
            auto robot = studio::VexIQ::baseBot(brain, 0);
            robot["id"] = 0;
            robot["x"] = 400;
            robot["y"] = 500;
            robot["angle"] = 0;
            robot["sensors"] = QJsonArray{QJsonObject{{"port",5},{"type","ultrasonic"},{"vexDevice",device},
                {"x",100},{"y",0},{"direction","forward"},{"settings",QJsonObject{{"maxDistanceMm",400}}}}};
            fixture["robots"] = QJsonArray{robot};
            fixture["items"] = QJsonArray{QJsonObject{{"type","wall"},{"x",700},{"y",518},{"x2",700},{"y2",551},
                {"strokeWidth",12},{"color","#46667f"}}};
            if (!rangeWorld.loadScene(fixture, &error)) {
                std::cerr << error.toStdString() << '\n';
                return 18;
            }
            const auto state = rangeWorld.snapshot().value("sensorValues").toObject().value("5").toObject();
            const auto zone = state.value("optical").toObject();
            const auto reading = rangeWorld.vexCommand(0, "vex_sensor", {5, "distance"}, &error).toDouble();
            const bool sonar = QByteArray(device) == "sonar";
            if (zone.value("beamHalfAngle").toDouble() != (sonar ? 15 : 0) ||
                !zone.value("active").toBool() || state.value("unit") != "мм" ||
                std::abs(zone.value("distance").toDouble() - reading) > .001 ||
                (sonar ? reading < 180 || reading > 240 : reading != 400)) {
                std::cerr << "Unexpected " << brain << " " << device << " result: " << reading << '\n';
                return 18;
            }
            const auto mounted = rangeWorld.robotConfig(0).value("sensors").toArray().first().toObject();
            if (studio::SensorGeometry::sprite(mounted).resourcePath !=
                QStringLiteral(":/vex/field/%1-forward.png").arg(device)) return 18;
        }
    }
    if (!window.m_world->vexCommand(id, "vex_motor_installed", {6}, &error).toBool() ||
        window.m_world->vexCommand(id, "vex_motor_installed", {12}, &error).toBool()) {
        std::cerr << "VEX IQ Smart Port mapping failed.\n";
        return 3;
    }
    const auto left = window.m_world->vexCommand(id, "vex_motor", {1,35}, &error);
    const auto right = window.m_world->vexCommand(id, "vex_motor", {6,35}, &error);
    if (!left.toBool() || !right.toBool() || !error.isEmpty()) return 4;
    window.m_world->step(.2);
    if (window.m_world->vexCommand(id, "vex_encoder", {1}, &error).toDouble() < 5) return 5;
    const auto rejected = studio::BlocksEditor::emptyProject("IQ1");
    auto python = rejected;
    python["codeLanguage"] = "python";
    if (studio::BlocksEditor::validateProject(python)) return 6;

    auto singleMotor = config;
    singleMotor["motorTypes"] = QJsonObject{{"A", "large"}};
    singleMotor["vexLeftPorts"] = QJsonArray{1};
    singleMotor["vexRightPorts"] = QJsonArray{};
    singleMotor["motorNames"] = QJsonObject{{"A", "LiftMotor"}};
    if (!window.m_world->replaceRobot(id, singleMotor, &error) ||
        !window.m_world->vexCommand(id, "vex_motor_installed", {1}, &error).toBool() ||
        window.m_world->vexCommand(id, "vex_motor_installed", {6}, &error).toBool() ||
        window.m_world->robotConfig(id).value("motorNames").toObject().value("A") != "LiftMotor") {
        std::cerr << "A single named Smart Motor could not be configured.\n";
        return 7;
    }

#if defined(ROBOMOST_WEBENGINE) || defined(Q_OS_WIN)
    auto blocks = studio::BlocksEditor::emptyProject("IQ2");
    blocks["workspace"] = QJsonObject{{"xml",
        "<xml xmlns=\"http://www.w3.org/1999/xhtml\"><block type=\"rc_start\"><field name=\"TASK\">1</field>"
        "<next><block type=\"vex_wait\"><value name=\"time\"><shadow type=\"math_number\">"
        "<field name=\"NUM\">275</field></shadow></value></block></next></block></xml>"}};
    for (const auto &language : {"cpp", "python"}) {
        blocks["codeLanguage"] = language;
        QJsonValue result;
        window.compileVexSceneBlocks(blocks, config, &result);
        const auto generated = result.toObject().value("source").toString();
        const auto expected = blocks.value("codeLanguage") == "cpp" ? "wait(275, msec)" : "wait(275, MSEC)";
        if (!generated.contains(expected)) {
            std::cerr << "3D block source failed for " << language << "\n"
                      << QJsonDocument(result.toObject()).toJson().constData();
            return 8;
        }
    }
#endif
    studio::MainWindow cppWindow;
    cppWindow.resize(1152, 720);
    cppWindow.show();
    cppWindow.createProjectDraft("IQ2", "text");
    auto *cpp = cppWindow.editor();
    const int cppId = cppWindow.m_contextRobot;
    const auto cppRobot = cppWindow.m_world->robotConfig(cppId);
    if (!cpp || !cpp->source().startsWith("#include \"vex.h\"\n\nint main()") ||
        cpp->source().contains("vex::motor") || cpp->source().contains("RoboMost VEX devices")) return 19;
    const auto generated = studio::VexIQ::synchronizeDeclarations(cpp->source(), cppRobot, false);
    if (!generated.error.isEmpty() || !generated.text.contains("vex::brain Brain;") ||
        !generated.text.contains("vex::motor motor_1(vex::PORT1, false);")) return 19;
    QTreeWidgetItem *condition = nullptr;
    cppWindow.m_commandScope->setChecked(false);
    for (QTreeWidgetItemIterator it(cppWindow.m_commands); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == "zm:control.ifelse" && !(*it)->isHidden()) condition = *it;
    if (!condition) return 20;
    cppWindow.m_commands->itemClicked(condition, 0);
    if (!cpp->source().contains("    if (1) {\n        // ...\n    } else {") || cpp->textCursor().selectedText() != "1") return 20;

    bool swappedPorts = false;
    QTimer::singleShot(0, &cppWindow, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto *list = dialog->findChild<QListWidget *>("portMapDevices");
        auto *swap = dialog->findChild<QPushButton *>("swapPortDevices");
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        if (!list || !swap || !buttons) { dialog->reject(); return; }
        const auto first = list->findItems(" · 2", Qt::MatchContains);
        const auto second = list->findItems(" · 3", Qt::MatchContains);
        if (first.size() != 1 || second.size() != 1) { dialog->reject(); return; }
        auto *selected = first.first();
        auto *other = second.first();
        const int row = list->row(selected);
        list->setCurrentItem(selected);
        for (auto *port : dialog->findChildren<QPushButton *>())
            if (port->property("portId") == "smart:3") port->click();
        if (!swap->isVisible() || !selected->text().endsWith(" · 2")) { dialog->reject(); return; }
        swap->click();
        swappedPorts = list->row(selected) == row && selected->text().endsWith(" · 3") && other->text().endsWith(" · 2");
        buttons->button(QDialogButtonBox::Apply)->click();
    });
    cppWindow.configureVexPorts(cppId, nullptr, cpp);
    if (!swappedPorts || cpp->toPlainText().contains("RoboMost devices") || cpp->toPlainText().contains("motor_1")) {
        std::cerr << "A port swap must preserve device order and keep the student source clear.\n";
        return 21;
    }
    const auto devices = cppWindow.m_world->robotConfig(cppId).value("sensors").toArray();
    const auto leftSensor = cppRobot.value("sensors").toArray().at(0).toObject();
    QJsonObject moved;
    for (const auto &device : devices)
        if (device.toObject().value("port") == 3) moved = device.toObject();
    if (moved.value("y") != leftSensor.value("y")) {
        std::cerr << "The left optical sensor must retain its physical placement on port 3.\n";
        return 21;
    }
    studio::SensorPropertiesEditor properties(moved);
    auto *initialMode = properties.findChild<QComboBox *>("sensorInitialMode");
    if (!initialMode || !initialMode->isHidden()) return 22;
    cppWindow.open2D();
    cppWindow.activateWindow();
    cppWindow.m_canvas->selectSensor(cppId, 3);
    cppWindow.m_canvas->setFocus();
    emit cppWindow.m_canvas->sensorSettingsRequested(cppId, 3, QPoint());
    QApplication::processEvents();
    if (QApplication::focusWidget() != cppWindow.m_canvas) return 23;
    QKeyEvent remove(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    QApplication::sendEvent(QApplication::focusWidget(), &remove);
    if (cppWindow.m_world->robotConfig(cppId).value("sensors").toArray().size() != devices.size() - 1) return 23;
    cppWindow.m_canvas->undo();
    if (cppWindow.m_world->robotConfig(cppId).value("sensors").toArray() != devices) return 23;

    studio::MainWindow customWindow;
    customWindow.resize(1152, 720);
    customWindow.show();
    customWindow.createProjectDraft("IQ2", "text", {}, false);
    if (!customWindow.editor() || !customWindow.m_world->scene().value("robots").toArray().isEmpty()) return 24;
    bool emptyPorts = false;
    QTimer::singleShot(0, &customWindow, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto *list = dialog->findChild<QListWidget *>("portMapDevices");
        auto *motor = dialog->findChild<QComboBox *>("vexPortDevice1");
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        if (!list || !motor || !buttons) { dialog->reject(); return; }
        emptyPorts = list->count() == 0 && motor->currentData().toString().isEmpty();
        motor->setCurrentIndex(motor->findData("motor"));
        buttons->button(QDialogButtonBox::Apply)->click();
    });
    customWindow.configurePorts();
    const auto customRobot = customWindow.editorRobotProfile(customWindow.editor());
    if (!emptyPorts || customRobot.value("motorTypes").toObject().value("A") != "large" ||
        customRobot.value("motorTypes").toObject().value("F") != "none" ||
        customWindow.editor()->toPlainText().contains("RoboMost devices")) return 24;

    std::cout << "Responsive home, VEX port map, short C++ source, templates, Delete and ranging verified.\n";
    return 0;
}
