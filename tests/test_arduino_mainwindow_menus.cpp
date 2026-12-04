#include <QtWidgets>
#include <QtNetwork>
#include <QtTest/QTest>
#include <iostream>
#include <stdexcept>
#define private public
#include "app/MainWindow.h"
#undef private
#include "app/Simulation3DPage.h"
#include "arduino/CircuitWorkspace.h"
#include "editor/CodeEditor.h"
#include "sim/World.h"
#include "ui/Theme.h"

namespace {
int checks = 0;
void require(bool ok, const char *message) {
    ++checks;
    std::cerr << checks << " " << message << '\n';
    if (!ok) throw std::runtime_error(message);
}
void settle() {
    for (int n = 0; n < 5; ++n) {
        QApplication::processEvents(QEventLoop::AllEvents, 30);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
}
QAction *action(studio::MainWindow &window, const char *name) {
    auto *found = window.findChild<QAction *>(QString::fromLatin1(name));
    require(found, name);
    return found;
}
void capture(studio::MainWindow &window, const char *name) {
    const auto directory = qEnvironmentVariable("ROBOMOST_TEST_ARTIFACT_DIR");
    if (directory.isEmpty()) return;
    QDir().mkpath(directory);
    window.grab().save(QDir(directory).filePath(QString::fromLatin1(name)));
}
}
int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostArduinoTests");
    QCoreApplication::setApplicationName("ArduinoMenus");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    QSettings().setValue("ui/theme", "dark");
    try {
        studio::MainWindow window; window.resize(1460, 940); window.show(); settle();
        const auto robotScene = window.m_world->scene();
        const bool oldRunEnabled = window.m_runAction->isEnabled();
        window.showArduinoCircuits(); settle();
        auto *workspace = window.m_arduino;
        require(workspace && workspace->isCodePage(), "Arduino opens on its code page");
        auto *ports = window.findChild<QToolButton *>("codeDevicesPortsButton");
        require(ports && ports->isVisible() && ports->isEnabled(), "Arduino Code exposes the ports button");
        require(window.menuBar()->isVisible(), "Arduino has a normal visible application menu bar");
        for (const auto &name : {"arduinoProjectMenu", "arduinoEditMenu", "arduinoProgramMenu", "arduinoViewMenu", "arduinoHelpMenu"}) {
            auto *menu = window.findChild<QMenu *>(QString::fromLatin1(name));
            require(menu && menu->menuAction()->isVisible(), "Every standard Arduino menu is visible");
        }
        for (auto *old : window.m_arduinoRobotMenus) require(!old->isVisible(), "Robot menus do not appear in Arduino");
        require(!window.m_runAction->isEnabled(), "The hidden robot run shortcut cannot dispatch in Arduino");
        require(window.m_arduinoCommandsDock && window.m_arduinoCommandsDock->isVisible() &&
                window.dockWidgetArea(window.m_arduinoCommandsDock) == Qt::RightDockWidgetArea,
                "Arduino code shows its own command list on the right");
        require(window.m_arduinoCommands && window.m_arduinoCommands->topLevelItemCount() >= 2, "Commands have standard API and library folders");
        auto *commandTabs = window.findChild<QTabBar *>("arduinoCommandTabs");
        require(commandTabs && commandTabs->currentIndex() == 0 && commandTabs->tabText(0) == "Основное",
                "Arduino opens the basics tab by default");
        QTreeWidgetItem *digitalWrite = nullptr;
        QTreeWidgetItem *pinMode = nullptr;
        QSet<QString> libraries;
        int basicCommands = 0;
        for (QTreeWidgetItemIterator it(window.m_arduinoCommands); *it; ++it) {
            const auto command = (*it)->data(0, Qt::UserRole + 2).toJsonObject();
            const auto *group = (*it)->parent();
            if (!command.isEmpty() && group && !group->isHidden()) ++basicCommands;
            if (command.value("name").toString() == "digitalWrite") digitalWrite = *it;
            if (command.value("name").toString() == "pinMode") pinMode = *it;
            if (!command.value("library").toString().isEmpty()) libraries.insert(command.value("library").toString());
        }
        require(basicCommands == 28, "The first tab has 28 curated fundamentals");
        require(digitalWrite && libraries.size() >= 26, "Standard Arduino command and all bundled library folders are present");
        commandTabs->setCurrentIndex(1); settle();
        const auto servoGroups = window.m_arduinoCommands->findItems("Servo", Qt::MatchExactly);
        require(digitalWrite->parent()->isHidden() && !servoGroups.isEmpty() && !servoGroups.first()->isHidden(),
                "The second tab displays compact library groups without the fundamentals");
        auto *scope = window.findChild<QPushButton *>("arduinoCommandScope");
        auto *search = window.findChild<QLineEdit *>("arduinoCommandSearch");
        require(scope && scope->isChecked() && search, "Arduino text editor has the shared command scope picker");
        scope->click();
        require(commandTabs->currentIndex() == 0 && !commandTabs->isTabEnabled(1) && !digitalWrite->isHidden(),
                "Compact Arduino commands leave the basic GPIO API visible and close library browsing");
        search->setText("Servo.attach"); QTest::qWait(150); settle();
        require(commandTabs->currentIndex() == 1 && !servoGroups.first()->isHidden(),
                "Arduino search still finds library commands while compact mode is active");
        search->clear(); QTest::qWait(150); settle();
        scope->click();
        require(commandTabs->isTabEnabled(1), "Full Arduino command scope restores library browsing");
        commandTabs->setCurrentIndex(0); settle();
        const auto command = digitalWrite->data(0, Qt::UserRole + 2).toJsonObject();
        window.m_arduinoCommands->setCurrentItem(digitalWrite);
        emit workspace->commandHelpRequested(command); settle();
        auto *helpDock = window.findChild<QDockWidget *>("commandHelpDock");
        auto *help = window.findChild<QTextBrowser *>("commandHelpBrowser");
        require(helpDock && helpDock->isVisible() && help && help->toPlainText().contains("digitalWrite"), "Command information opens in the common help dock");
        require(window.dockWidgetArea(helpDock) == Qt::RightDockWidgetArea &&
                helpDock->geometry().left() > window.m_arduinoCommandsDock->geometry().right(),
                "Arduino command help appears to the right of its command list");
        require(pinMode, "The command list contains a second command to inspect");
        const auto beforeBrowse = workspace->document().toJson();
        window.m_arduinoCommands->setCurrentItem(pinMode); settle();
        require(help->toPlainText().contains("pinMode"), "Selecting another command updates the open help card");
        emit window.m_arduinoCommands->itemClicked(digitalWrite, 0); settle();
        require(help->toPlainText().contains("digitalWrite") && workspace->document().toJson() == beforeBrowse,
                "A click while help is open changes the card without inserting code");
        emit workspace->componentHelpRequested("stepper-driver-a4988"); settle();
        require(window.findChild<QDockWidget *>("commandHelpDock") == helpDock && help->toPlainText().contains("A4988") && help->toPlainText().contains("VMOT"), "Component information reuses the right help pane with its real contacts");
        const auto darkHtml = help->toHtml();
        capture(window, "arduino-mainwindow-code-dark.png");
        const auto original = workspace->document().toJson();
        window.setTheme(true); settle();
        require(help->toPlainText().contains("A4988") && help->toHtml() != darkHtml, "Open component help refreshes for the light theme");
        require(workspace->document().toJson() == original, "Menu and help theme changes preserve circuit and source buffers");
        capture(window, "arduino-mainwindow-code-light.png");
        auto *tabs = workspace->findChild<QTabWidget *>("arduinoSectionTabs");
        tabs->setCurrentIndex(1); settle();
        require(!window.m_arduinoCommandsDock->isVisible() && window.menuBar()->isVisible(), "Assembly retains menus and releases the code command dock space");
        require(!ports->isVisible(), "The editor ports button is hidden on the Arduino assembly page");
        capture(window, "arduino-mainwindow-assembly-light.png");
        action(window, "circuitToggleOutputMenu")->trigger(); settle();
        auto *outputTarget = workspace->findChild<QAction *>("circuitToggleOutput");
        require(outputTarget && outputTarget->isCheckable() && outputTarget->isChecked() == action(window, "circuitToggleOutputMenu")->isChecked(), "Menu lower-panel visibility mirrors the actual workspace action");
        action(window, "arduinoCodePageMenu")->trigger(); settle();
        require(workspace->isCodePage() && window.m_arduinoCommandsDock->isVisible(), "The Code menu restores its command dock without rebuilding buffers");
        workspace->setSourceFile("sketch.ino", "void setup() {}\nvoid loop() {}\n");
        auto *sources = workspace->findChild<QTabWidget *>("arduinoSources");
        auto *editor = qobject_cast<studio::CodeEditor *>(sources->currentWidget());
        require(editor, "Menu insertion targets the current Arduino editor");
        helpDock->close(); settle();
        const auto beforeInsert = editor->source();
        emit window.m_arduinoCommands->itemClicked(digitalWrite, 0); settle();
        require(editor->source() != beforeInsert && editor->source().contains("digitalWrite"), "One click inserts into the active Arduino source");
        int activeSaveBindings = 0;
        for (auto *candidate : window.findChildren<QAction *>())
            if (candidate->isEnabled() && candidate->shortcuts().contains(QKeySequence("Ctrl+S"))) ++activeSaveBindings;
        require(activeSaveBindings == 1, "Both menu systems retain exactly one active Save shortcut");
        QString error;
        const auto path = temporary.filePath("menus.rmcircuit");
        require(workspace->saveProject(path, &error), "Save the menu fixture to a concrete project path");
        editor->insertPlainText("// save shortcut probe\n"); settle();
        require(workspace->isModified(), "Editing marks the Arduino project dirty");
        window.activateWindow(); editor->setFocus(); settle();
        QTest::keyClick(editor, Qt::Key_S, Qt::ControlModifier); settle();
        require(!workspace->isModified(), "Ctrl+S saves the Arduino project through the shared application action");
        const auto saved = workspace->document().toJson();
        emit workspace->closeRequested(); settle();
        require(window.m_stack->currentIndex() == 0 && !window.m_arduinoCommandsDock->isVisible(), "Home hides Arduino-only menus and command dock");
        for (auto *menu : window.m_arduinoMenus) require(!menu->isVisible(), "Arduino menus do not remain on Home");
        require(window.m_runAction->isEnabled() == oldRunEnabled, "Leaving Arduino restores the original robot shortcut state");
        require(window.m_world->scene() == robotScene, "Arduino menus preserve the shared robot world");
        window.showArduinoCircuits(); settle();
        require(workspace->document().toJson() == saved && window.m_arduinoCommandsDock->isVisible(), "Returning to Arduino preserves the project and restores its own menus");
        window.resize(window.minimumWidth(), window.height()); settle();
        int controlY = -1, rightEdge = -1;
        for (const auto *name : {"arduinoCodeTo2D", "arduinoCodeTo3D", "arduinoExportSketch", "arduinoCodeMinimap", "arduinoAddSource"}) {
            auto *control = workspace->findChild<QPushButton *>(name);
            require(control && control->isVisible(), "The Arduino code header control is visible at minimum window width");
            const auto origin = control->mapTo(&window, QPoint{});
            const auto centerY = origin.y() + control->height() / 2;
            require((controlY < 0 || controlY == centerY) && origin.x() > rightEdge &&
                        origin.x() + control->width() <= window.width(),
                    "Model transfer, export, minimap and add-file controls fit in one row");
            controlY = centerY;
            rightEdge = origin.x() + control->width() - 1;
        }
        auto *returnButton = window.findChild<QPushButton *>("workspaceReturnToArduino");
        require(returnButton && !returnButton->isVisible(), "The return button is reserved for models opened from Arduino");
        emit workspace->closeRequested();
        window.open2D(); settle();
        require(!returnButton->isVisible(), "Opening 2D from Home does not expose the Arduino return button");
        window.showArduinoCircuits(); settle();
        editor->insertPlainText("// unsaved round-trip edit\n");
        const auto edited = workspace->document().toJson();
        require(workspace->isModified(), "The Arduino project has an unsaved source change to preserve");
        for (bool threeDimensional : {false, true}) {
            const auto *model = threeDimensional ? window.m_simulation3D : window.m_workspace->widget(1);
            auto *send = workspace->findChild<QPushButton *>(threeDimensional ? "arduinoCodeTo3D" : "arduinoCodeTo2D");
            require(send && send->isEnabled(), "The model can be opened from the Arduino editor");
            send->click(); settle();
            require(window.m_stack->currentWidget() == window.m_workspace && window.m_workspace->currentWidget() == model &&
                        returnButton->isVisible() && returnButton->isEnabled(),
                    "The Arduino model exposes an enabled return button in the navigation bar");
            if (!threeDimensional) {
                const int robot = window.m_robotCombo->currentData().toInt();
                require(window.m_world->removeRobot(robot), "The sent Arduino sketch has a 2D robot");
                window.refreshRobots(); settle();
                require(returnButton->isVisible(), "Removing the robot keeps the return to the open project available");
            }
            returnButton->click(); settle();
            require(window.m_stack->currentWidget() == workspace && workspace->isCodePage() &&
                        sources->currentWidget() == editor && workspace->projectPath() == path &&
                        workspace->document().toJson() == edited && workspace->isModified() && !returnButton->isVisible(),
                    "The return button keeps the same Arduino editor and its unsaved changes");
        }
        std::cout << "PASS arduino_mainwindow_menus_tests " << checks << " checks\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n'; return 1;
    }
}
