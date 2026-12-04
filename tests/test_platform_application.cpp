// Integration assertions inspect the real MainWindow state, not a second model
// of its persistence/navigation logic. Qt headers precede the access override.
#include <QtWidgets>
#include <QtNetwork>
#define private public
#include "app/MainWindow.h"
#undef private
#include "app/ProjectBundle.h"
#include "app/PythonRunner.h"
#include "blocks/BlocksEditor.h"
#include "editor/CodeEditor.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include "sim/Canvas.h"
#include "ui/ControllerConsole.h"
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool condition, const char *text) {
    ++checks;
    if (!condition) throw std::runtime_error(text);
}
void write(const QString &path, const QByteArray &bytes) {
    QFile file(path); check(file.open(QIODevice::WriteOnly), "Fixture opens");
    check(file.write(bytes) == bytes.size(), "Fixture writes fully");
}
template<class F> bool until(F condition, int ms = 3000) {
    QElapsedTimer clock; clock.start();
    while (!condition() && clock.elapsed() < ms) { QApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2); }
    return condition();
}
QJsonObject block(const QString &controller, const QString &identity) {
    auto project = studio::BlocksEditor::emptyProject(controller);
    auto workspace = project["workspace"].toObject();
    workspace["xml"] = workspace["xml"].toString().replace("</xml>", "<!--" + identity + "--></xml>");
    project["workspace"] = workspace;
    return project;
}
bool completionContains(studio::CodeEditor *editor, const QString &word) {
    auto *completer = editor ? editor->findChild<QCompleter *>() : nullptr;
    if (!completer || !completer->model()) return false;
    const auto *model = completer->model();
    for (int row = 0; row < model->rowCount(); ++row)
        if (model->index(row, 0).data(Qt::UserRole).toString() == word) return true;
    return false;
}
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostPlatformTests");
    // Preferences remain isolated below, while repeated integration runs reuse
    // the same content-addressed compiler cache as a normal application run.
    QCoreApplication::setApplicationName("Mixed-controller-integration");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    QSettings().setValue("ui/theme", "dark");
    int unexpectedDialogs = 0;
    QMessageBox::StandardButton requestedAnswer = QMessageBox::NoButton;
    bool sawRussianButtons = false;
    QTimer guard;
    QObject::connect(&guard, &QTimer::timeout, &app, [&] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (requestedAnswer != QMessageBox::NoButton) {
                sawRussianButtons = box->button(QMessageBox::Save) && box->button(QMessageBox::Save)->text() == "Сохранить" &&
                    box->button(QMessageBox::Discard)->text() == "Не сохранять" && box->button(QMessageBox::Cancel)->text() == "Отмена";
                const auto answer = requestedAnswer; requestedAnswer = QMessageBox::NoButton; box->done(answer);
            } else { ++unexpectedDialogs; std::cerr << box->text().toStdString() << '\n'; box->done(QMessageBox::Cancel); }
        }
    });
    guard.start(20);
    try {
        {
            studio::MainWindow window;
            window.show();
            QApplication::processEvents();
            auto *home = window.findChild<QPushButton *>("workspaceHomeButton");
            check(home && !home->isVisible(), "The global home button stays off the welcome screen");
            window.findChild<QPushButton *>("homeCreateField")->click();
            check(home->isVisible() && window.m_workspace->currentIndex() == 1 &&
                  window.m_world->scene()["robots"].toArray().isEmpty(), "A field opened from Home has no default robot");
            QTimer::singleShot(0, &window, [] {
                if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    dialog && dialog->objectName() == "addRobotDialog") dialog->accept();
            });
            window.findChild<QPushButton *>("addFieldRobot")->click();
            check(window.m_world->scene()["robots"].toArray().size() == 1 &&
                  window.m_robotPanel->currentWidget() == window.m_robotConfiguration &&
                  window.m_robotProgramPanel->isVisible() && window.m_programs.isEmpty(),
                  "Adding a robot selects its program panel and starts without a program");
            window.m_workspace->setCurrentIndex(0);
            window.open2D();
            check(window.m_workspace->currentIndex() == 1 && window.m_world->scene()["robots"].toArray().size() == 1 &&
                  window.m_programs.isEmpty() && window.m_robotPanel->currentWidget() == window.m_robotConfiguration &&
                  window.m_robotProgramPanel->isVisible(),
                  "Opening 2D retains the robot the user placed and its empty program panel");
            QPushButton *skipProgram = nullptr;
            for (auto *candidate : window.m_robotProgramPanel->findChildren<QPushButton *>())
                if (candidate->text() == "Готово") skipProgram = candidate;
            check(skipProgram, "The program panel offers to continue without a program");
            skipProgram->click();
            check(window.m_world->scene()["robots"].toArray().size() == 1 && window.m_programs.isEmpty(),
                  "Skipping the program keeps the robot");
            window.findChild<QPushButton *>("removeFieldRobot")->click();
            check(window.m_world->scene()["robots"].toArray().isEmpty() && window.m_contextRobot == -1,
                  "Removing the last robot restores the empty field and clears the context");
            window.m_dirty = false;
            home->click();
            check(window.m_stack->currentIndex() == 0 && !home->isVisible(), "The global button returns from 2D to Home");
        }

        studio::MainWindow window;
        window.resize(1280, 800);
        window.show(); QApplication::processEvents();
        const QString screenshotDirectory = qEnvironmentVariable("STUDIO_TEST_SCREENSHOTS");
        auto capture = [&](const QString &name, bool source = false) {
            if (screenshotDirectory.isEmpty()) return;
            QDir().mkpath(screenshotDirectory); window.resize(1440, 900);
            window.m_workspace->setCurrentIndex(source ? 0 : 1);
            if (!source) window.m_canvas->fitToView();
            QApplication::processEvents();
            check(window.grab().save(QDir(screenshotDirectory).filePath(name + ".png")), "Instruction screenshot saves");
        };
        check(window.m_stack->currentIndex() == 0, "App starts at home");
        check(!window.menuBar()->isVisible(), "Home hides project menus");
        check(!window.statusBar()->isVisible(), "Home hides simulator state");
        check(window.findChild<QPushButton *>("homeCreateProject") && window.findChild<QPushButton *>("homeZMROBO") && window.findChild<QPushButton *>("homeCreateField"), "Home exposes both project families and the shared 2D action");
        check(window.m_world->scene()["robots"].toArray().isEmpty() && window.m_contextRobot == -1,
              "Startup contains no phantom EV3 actor or active program context");
        const auto cpp = temporary.filePath("ev3.cpp"), python = temporary.filePath("zm.py");
        write(cpp, "int main(){ Motor(B,30); Motor(C,30); Print(\"EV3-mixed-ok\"); Wait(180); StopAllMotors(); return 0; }\n");
        write(python, "import rcu\nrcu.SetMotor(1,30)\nrcu.SetMotor(3,30)\nrcu.SetDisplayString(1,'ZM-screen')\nvalue = 321\nprint('ZM-mixed-ok')\nrcu.SetWaitForTime(.18)\nrcu.SetRcuStop()\n");
        write(temporary.filePath("spike.py"), "from hub import port\nimport motor_pair\nimport runloop\nasync def main():\n    motor_pair.pair(motor_pair.PAIR_1,port.B,port.C)\n    await motor_pair.move_for_time(motor_pair.PAIR_1,200,0,velocity=300)\n    motor_pair.stop(motor_pair.PAIR_1)\n    print('SPIKE-mixed-ok')\nrunloop.run(main())\n");
        write(temporary.filePath("actual.nxc"), "task main()\n{\n    OnFwd(OUT_BC, 30);\n    TextOut(0, LCD_LINE1, \"NXT-mixed-ok\");\n    Wait(180);\n    Off(OUT_BC);\n}\n");
        write(temporary.filePath("blocks_ev3.cpp"), "int main(){ return 0; }\n");
        write(temporary.filePath("blocks_e7.py"), "# Generated output of the saved empty start block.\npass\n");
        write(temporary.filePath("helper.py"), "# Python helper is never an input to the C++ linker.\n");
        auto scene = studio::World::defaultScene("empty");
        scene["width"] = 3000; scene["height"] = 1600;
        auto ev3 = scene["robots"].toArray()[0].toObject();
        ev3["id"] = 0; ev3["x"] = 300.; ev3["y"] = 400.; ev3["platform"] = "ev3"; ev3["controller"] = "EV3";
        auto zm = studio::ZMRobotData::defaults("E6", "e6-standard", 1); zm["x"] = 750.; zm["y"] = 400.;
        auto ev3Blocks = ev3; ev3Blocks["id"] = 2; ev3Blocks["x"] = 1200.; ev3Blocks["name"] = "EV3 3";
        auto zmBlocks = studio::ZMRobotData::defaults("E7", "m6", 3); zmBlocks["x"] = 1600.; zmBlocks["y"] = 400.;
        QJsonObject spike{{"id", 4}, {"platform", "ev3"}, {"controller", "SPIKE"}, {"name", "SPIKE 5"}, {"x", 2000}, {"y", 400}, {"sensors", QJsonArray{}}};
        QJsonObject nxt{{"id", 5}, {"platform", "ev3"}, {"controller", "NXT"}, {"name", "NXT 6"}, {"x", 2400}, {"y", 400}, {"sensors", QJsonArray{}}};
        scene["robots"] = QJsonArray{ev3, zm, ev3Blocks, zmBlocks, spike, nxt};
        const auto ev3Block = block("EV3", "EV3-own-blocks"), zmBlock = block("E7", "E7-own-blocks");
        const QJsonObject manifest{{"format", "ev3-studio-project"}, {"version", 2}, {"activeRobot", 1}, {"language", "python"},
            {"entry", "zm.py"}, {"files", QJsonArray{"ev3.cpp", "zm.py", "spike.py", "actual.nxc", "blocks_ev3.cpp", "blocks_e7.py", "helper.py"}}, {"assets", QJsonArray{}},
            {"programs", QJsonArray{QJsonObject{{"robot", 0}, {"file", "ev3.cpp"}, {"kind", "cpp"}},
                QJsonObject{{"robot", 1}, {"file", "zm.py"}, {"kind", "python"}},
                QJsonObject{{"robot", 2}, {"kind", "blocks"}, {"file", "blocks_ev3.cpp"}, {"blockProject", ev3Block}},
                QJsonObject{{"robot", 3}, {"kind", "blocks"}, {"file", "blocks_e7.py"}, {"blockProject", zmBlock}},
                QJsonObject{{"robot", 4}, {"kind", "python"}, {"file", "spike.py"}},
                QJsonObject{{"robot", 5}, {"kind", "nxc"}, {"file", "actual.nxc"}}}}, {"scene", scene}};
        const auto bundle = temporary.filePath("Mixed.robomost"); QString error;
        check(studio::ProjectBundle::save(bundle, manifest, temporary.path(), {"ev3.cpp", "zm.py", "spike.py", "actual.nxc", "blocks_ev3.cpp", "blocks_e7.py", "helper.py"}, &error), qPrintable(error));
        QFile bundleBytes(bundle); check(bundleBytes.open(QIODevice::ReadOnly), "New bundle can be read");
        const auto portableBytes = bundleBytes.readAll(); bundleBytes.close();
        check(portableBytes.startsWith("ROBOMST\n"), "New .robomost files use neutral container signature");
        window.openProject(bundle);
        check(unexpectedDialogs == 0, "Mixed project opens without error dialogs");
        check(window.m_world->scene()["robots"].toArray().size() == 6, "One shared scene contains EV3, ZMROBO, SPIKE and NXT controllers");
        check(window.m_contextRobot == 1 && window.m_kind == "python", "Saved active robot and Python language are restored");
        check(window.activePlatform() == "zmrobo" && window.m_workspace->tabText(0) == "Код", "Python context shows the matching platform in the shared Code tab");
        check(window.editor() && QFileInfo(window.editor()->property("path").toString()).fileName() == "zm.py", "Active source tab follows saved program context");
        check(window.editor()->language() == "python", "Actual source editor uses Python syntax and completion");
        check(completionContains(window.editor(), "motor.SetMotor") && !completionContains(window.editor(), "motor.run"), "Preloaded ZM editor keeps its own completion catalog when SPIKE source is also open");
        capture("v06-zmrobo-python", true);
        check(window.menuBar()->isVisible(), "Project restores working menus");
        auto *firmwareAction = window.findChild<QAction *>("zmFirmwareAction");
        auto *firmwareTool = window.findChild<QAction *>("codeZmFirmwareTool");
        auto *firmwareButton = window.findChild<QToolButton *>("codeZmFirmwareButton");
        QApplication::processEvents();
        check(firmwareAction && firmwareAction->isVisible() && firmwareAction->isEnabled() &&
              firmwareAction->text() == "Обновление прошивки ZMROBO…" &&
              window.findChild<QMenu *>("mainProgramMenu")->actions().contains(firmwareAction),
              "The installed ZMROBO updater appears in the Program menu");
        check(firmwareTool && firmwareTool->isVisible() && firmwareButton && firmwareButton->isVisible() &&
              firmwareButton->defaultAction() == firmwareAction,
              "ZMROBO Python has a visible shortcut to the same firmware updater");
        check(window.m_commands->property("commandControllerContext").toString() == "zmrobo/E6", "Command catalog uses selected controller");
        check(!window.helperSources().contains(QDir(window.m_projectDir).filePath("helper.py")), "Python helper is excluded from EV3 compilation inputs");

        window.m_robotCombo->setCurrentIndex(window.m_robotCombo->findData(0));
        check(window.m_contextRobot == 0 && window.m_kind == "cpp" && window.activePlatform() == "ev3", "Selecting EV3 switches program language and platform");
        QApplication::processEvents();
        check(!firmwareTool->isVisible() && !firmwareButton->isVisible() && firmwareAction->isVisible(),
              "The EV3 toolbar stays focused while the ZMROBO updater remains in the Program menu");
        check(window.m_workspace->tabText(0) == "Код" && window.m_commands->property("commandControllerContext").toString().startsWith("lego/"), "EV3 receives its own commands in the shared Code tab");
        check(window.editor() && window.editor()->language() == "cpp", "EV3 source restores C++ syntax and completion");
        window.m_robotCombo->setCurrentIndex(window.m_robotCombo->findData(2));
        check(window.m_kind == "blocks" && window.m_blocks->project()["controller"].toString() == "EV3", "EV3 has its own block workspace");
        check(window.m_blocks->project()["workspace"].toObject()["xml"].toString().contains("EV3-own-blocks"), "EV3 block snapshot survived program switching");
        window.m_robotCombo->setCurrentIndex(window.m_robotCombo->findData(3));
        check(window.m_kind == "blocks" && window.m_blocks->project()["controller"].toString() == "E7", "E7-RCU block workspace switches independently");
        window.showCodePage(true);
        QApplication::processEvents();
        check(firmwareTool->isVisible() && firmwareButton->isVisible(), "ZMROBO blocks have the firmware shortcut as well as Python");
        check(window.m_blocks->project()["workspace"].toObject()["xml"].toString().contains("E7-own-blocks"), "E7 block data never receives EV3 workspace");
        window.m_robotCombo->setCurrentIndex(window.m_robotCombo->findData(4));
        check(window.m_kind == "python" && window.m_workspace->tabText(0) == "Код" && window.editor() && window.editor()->language() == "python", "SPIKE selects Python in the shared Code tab");
        check(window.m_commands->property("commandControllerContext").toString() == "lego/SPIKE" && window.m_entry.endsWith("spike.py"), "SPIKE receives its own official Python command catalog and source");
        auto *spikeEditor = window.editor();
        check(completionContains(spikeEditor, "motor.run") && !completionContains(spikeEditor, "motor.SetMotor"), "Preloaded SPIKE editor has only its own motor completion API");
        capture("v06-spike-python", true);
        window.m_robotCombo->setCurrentIndex(window.m_robotCombo->findData(5));
        check(window.m_kind == "nxc" && window.m_workspace->tabText(0) == "Код" && window.editor() && window.editor()->language() == "nxc", "NXT selects its own NXC editor language in the shared Code tab");
        check(window.m_commands->property("commandControllerContext").toString() == "lego/NXT" && window.m_entry.endsWith("actual.nxc"), "NXT restores its own source and command catalog");
        capture("v06-nxt-nxc", true);
        window.m_robotCombo->setCurrentIndex(window.m_robotCombo->findData(1));
        check(window.m_kind == "python" && window.m_entry.endsWith("zm.py"), "Returning to ZM source restores assigned file");
        check(completionContains(window.editor(), "motor.SetMotor") && !completionContains(window.editor(), "motor.run") && completionContains(spikeEditor, "motor.run") && !completionContains(spikeEditor, "motor.SetMotor"), "Switching from SPIKE to ZM preserves both active and inactive Python completion catalogs");
        check(window.m_blockProjects[2]["workspace"].toObject()["xml"].toString().contains("EV3-own-blocks") && window.m_blockProjects[3]["workspace"].toObject()["xml"].toString().contains("E7-own-blocks"), "Both inactive block snapshots remain distinct");
        const auto roundtrip = temporary.filePath("Roundtrip.robomost");
        check(window.saveSources(), "Program files are saved before the project roundtrip");
        check(window.writeProject(roundtrip), "Mixed project saves as one .robomost file");
        window.m_dirty = false;
        window.openProject(roundtrip);
        check(unexpectedDialogs == 0, "Reopening the saved project prompts for no unsaved work");
        check(window.m_world->scene()["robots"].toArray().size() == 6,
              "Reopening the saved shared-scene identity reuses the same six actors");
        check(window.m_contextRobot == 1 && window.m_programKinds[2] == "blocks" && window.m_programKinds[3] == "blocks", "Portable roundtrip preserves per-robot program kinds and active context");
        check(window.m_blockProjects[2]["workspace"].toObject()["xml"].toString().contains("EV3-own-blocks") && window.m_blockProjects[3]["controller"].toString() == "E7", "Portable roundtrip preserves both platform block documents");

        window.m_builder->setDeveloperCompilerOverride(true);
        window.m_output->clear();
        window.runSimulation();
        const bool allFinished = until([&] { return window.m_output->toPlainText().contains("ZM-mixed-ok") && window.m_output->toPlainText().contains("EV3-mixed-ok") && window.m_output->toPlainText().contains("SPIKE-mixed-ok") && window.m_output->toPlainText().contains("[NXT 6] Завершено, код 0") && !window.m_running; }, 180000);
        if (!allFinished) {
            std::cerr << window.m_output->toPlainText().toStdString() << '\n'
                      << "Model time=" << window.m_world->simulationTime() << " running=" << window.m_running
                      << " factor=" << window.m_factor << " buildBusy=" << window.buildBusy()
                      << " nativeProcesses=" << window.m_processes.size() << " Python=" << window.m_python->running() << '\n';
        }
        check(allFinished, "Real EV3 and NXC executables and separate ZMROBO/SPIKE Python workers finish on one simulator");
        check(window.m_output->toPlainText().contains("Завершено, код 0") && !window.m_output->toPlainText().contains("Traceback"), "All controllers finish successfully rather than only printing before a runtime error");
        check(!window.m_python->running() && window.m_processes.isEmpty(), "Both platform processes are reaped after completion");
        check(window.m_world->snapshot(1)["variables"].toObject()["value"].toInt() == 321, "ZM variables appear in native monitor state");
        const auto lcd = window.m_world->zmDisplayImage(1);
        bool textVisible = false;
        for (int y = 0; y < qMin(16, lcd.height()); ++y)
            for (int x = 0; x < lcd.width(); ++x)
                textVisible = textVisible || lcd.pixel(x, y) != qRgb(0, 0, 0);
        check(lcd.size() == QSize(240, 320) && textVisible, "ZM text reaches the first row of the native LCD frame");
        const auto *controllerConsole = window.findChild<studio::ControllerConsole *>("controllerConsole");
        check(controllerConsole && until([&] { return controllerConsole->displayPixels() == lcd; }),
              "The visible robot console receives the rendered LCD frame");
        check(QJsonDocument(window.m_world->snapshot(5)["screen"].toArray()).toJson().contains("NXT-mixed-ok"), "Actual NXC TextOut reaches the native NXT screen");
        capture("v06-mixed-scene");

        const auto commonSceneBeforeClose = window.m_world->scene();
        const auto assignmentsBeforeClose = window.m_programs;
        const auto kindsBeforeClose = window.m_programKinds;
        window.m_dirty = true; requestedAnswer = QMessageBox::Cancel;
        window.closeProjectToHome();
        check(window.m_stack->currentIndex() == 1 && !window.m_projectPath.isEmpty(), "Cancel on return home keeps project open");
        check(sawRussianButtons, "Unsaved-work choices use Russian labels");
        requestedAnswer = QMessageBox::Discard;
        window.closeProjectToHome();
        check(window.m_stack->currentIndex() == 0 && window.windowTitle() == "RoboMost", "Returning home closes project and clears its title");
        check(window.m_projectPath.isEmpty() && window.m_entry.isEmpty() && window.m_contextRobot == -1 && window.m_editors->count() == 0,
              "Home clears the active editor identity without discarding the common field");
        check(window.m_world->scene() == commonSceneBeforeClose && window.m_programs == assignmentsBeforeClose &&
              window.m_programKinds == kindsBeforeClose,
              "Closing the editor preserves all shared actors and their assigned programs");
        check(!window.menuBar()->isVisible() && !window.statusBar()->isVisible(), "Home does not retain project menus or running state");
        check(window.maybeSave() && unexpectedDialogs == 0, "Home never asks to save a previously closed project");

        // The following legacy-format cases are independent matrix fixtures.
        // Only an explicit new field discards the shared actors and mappings.
        auto freshField = [&] {
            window.m_dirty = false;
            if (window.m_stack->currentIndex() != 0) window.closeProjectToHome();
            window.newField();
            check(window.m_world->scene()["robots"].toArray().isEmpty() && window.m_programs.isEmpty() &&
                  window.m_programKinds.isEmpty(),
                  "An explicit new field starts the next independent compatibility fixture empty");
            window.m_dirty = false;
        };

        const auto legacy = temporary.filePath("Legacy.ev3project");
        auto oldRobot = ev3; oldRobot.remove("platform"); oldRobot.remove("controller");
        auto oldScene = scene; oldScene["robots"] = QJsonArray{oldRobot};
        const QJsonObject oldManifest{{"format", "ev3-studio-project"}, {"version", 1}, {"language", "cpp"}, {"entry", "ev3.cpp"}, {"files", QJsonArray{"ev3.cpp"}}, {"scene", oldScene}};
        write(legacy, QJsonDocument(oldManifest).toJson());
        freshField();
        window.openProject(legacy);
        check(window.activePlatform() == "ev3" && window.m_kind == "cpp", "Legacy project with no platform metadata remains EV3");
        window.m_dirty = false; window.closeProjectToHome();
        const auto iofe = temporary.filePath("Legacy.iofe");
        auto oldBytes = portableBytes; oldBytes.replace(0, 8, QByteArray("IOFEPRJ\n", 8));
        write(iofe, oldBytes);
        freshField();
        window.openProject(iofe);
        check(window.m_contextRobot == 1 && window.activePlatform() == "zmrobo", "Legacy .iofe extension stays readable without conversion loss");
        check(unexpectedDialogs == 0, "Integration checks finish without unexpected prompts");
        window.m_dirty = false; window.closeProjectToHome();
        guard.stop();
        std::cout << checks << " platform application checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
