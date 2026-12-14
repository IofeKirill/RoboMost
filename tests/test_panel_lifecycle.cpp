// Real inspector widgets must survive position-only model updates. Help belongs
// to its program/controller context and must not leak into a later project.
#include <QtWidgets>
#include <QtNetwork>
#define private public
#include "app/MainWindow.h"
#include "sim/Canvas.h"
#undef private
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include "ui/CommandBrowser.h"
#include "ui/RobotSettingsPanel.h"
#include "ui/SensorProperties.h"
#include <stdexcept>

namespace {
int checks = 0;
void check(bool condition, const char *message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void pump() {
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
}
QJsonObject sensor(const studio::World &world, int port) {
    for (const auto &value : world.robotConfig(0).value("sensors").toArray())
        if (value.toObject().value("port").toInt() == port) return value.toObject();
    return {};
}
void moveSensor(studio::World &world, studio::Canvas &canvas, int port, int step) {
    auto robot = world.robotConfig(0);
    auto sensors = robot.value("sensors").toArray();
    for (int i = 0; i < sensors.size(); ++i) {
        auto value = sensors[i].toObject();
        if (value.value("port").toInt() != port) continue;
        value["x"] = 100. + step * 2;
        value["y"] = -30. + step;
        value["angle"] = step * 3.;
        sensors[i] = value;
    }
    robot["sensors"] = sensors;
    check(canvas.applyRobotConfiguration(0, robot), "Sensor placement update applies through the real canvas");
}
}

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("PanelLifecycle");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    try {
        studio::World world;
        check(world.loadScene(studio::World::defaultScene("empty")), "Inspector fixture loads");
        studio::Canvas canvas(&world);
        canvas.resize(1000, 720);
        canvas.setSelectedRobot(0);
        QScrollArea scroll;
        scroll.setWidgetResizable(true);
        auto *settings = new studio::RobotSettingsPanel(&world, &canvas);
        scroll.setWidget(settings);
        scroll.resize(350, 620);
        scroll.show();
        QObject::connect(&world, &studio::World::sceneChanged, settings, &studio::RobotSettingsPanel::refresh);
        canvas.selectSensor(0, 2);
        settings->selectSensor(0, 2);
        pump();
        auto *editor = settings->findChild<studio::SensorPropertiesEditor *>("sensorPropertiesEditor");
        auto *maximum = editor ? editor->findChild<QDoubleSpinBox *>("maxDistance") : nullptr;
        check(editor && maximum, "Ultrasound editor is visible in the actual right-hand form");
        check(scroll.horizontalScrollBar()->maximum() == 0, "Ultrasound settings fit a laptop-width inspector without horizontal scrolling");
        QPointer<studio::SensorPropertiesEditor> original = editor;
        const auto initialGeometry = editor->geometry();
        const int initialHeight = settings->height();
        const int initialScroll = scroll.verticalScrollBar()->value();
        for (int step = 1; step <= 16; ++step) {
            moveSensor(world, canvas, 2, step);
            pump();
            check(original && settings->findChild<studio::SensorPropertiesEditor *>("sensorPropertiesEditor") == original,
                  "Dragging/rotating a sensor retains its existing properties editor");
            check(original->geometry() == initialGeometry && settings->height() == initialHeight,
                  "Position updates never collapse or move inspector sections between frames");
            check(scroll.verticalScrollBar()->value() == initialScroll && scroll.horizontalScrollBar()->maximum() == 0,
                  "Position updates keep scroll position and the fitted inspector width");
        }
        const auto placement = sensor(world, 2);
        maximum->setValue(123);
        pump();
        const auto edited = sensor(world, 2);
        check(edited.value("x") == placement.value("x") && edited.value("y") == placement.value("y") &&
                  edited.value("angle") == placement.value("angle") && edited.value("settings").toObject()["maxDistance"].toDouble() == 123,
              "Editing a retained form changes the setting without restoring an obsolete sensor position");

        const QJsonObject calibration{{"black", QJsonArray{12, 16, 20}}, {"white", QJsonArray{900, 910, 920}}};
        auto calibratedRobot = world.robotConfig(0);
        auto calibratedSensors = calibratedRobot.value("sensors").toArray();
        auto calibratedColor = sensor(world, 1);
        calibratedColor["settings"] = calibration;
        calibratedSensors[0] = calibratedColor;
        calibratedRobot["sensors"] = calibratedSensors;
        check(world.replaceRobot(0, calibratedRobot), "Existing EV3 color calibration loads for this fixture");
        settings->selectSensor(0, 1);
        pump();
        auto *colorEditor = settings->findChild<studio::SensorPropertiesEditor *>("sensorPropertiesEditor");
        auto *height = colorEditor ? colorEditor->findChild<QSpinBox *>("sensorHeightModules") : nullptr;
        auto *heightText = height ? height->findChild<QLineEdit *>() : nullptr;
        check(heightText && colorEditor != original && colorEditor->findChild<QComboBox *>("sensorInitialMode") &&
                  !colorEditor->findChild<QLineEdit *>("black") && !colorEditor->findChild<QLineEdit *>("white"),
              "The 2D EV3 color editor keeps mode and mounting options and omits black/white RGB controls");
        for (auto *label : colorEditor->findChildren<QLabel *>())
            check(!label->text().contains("Калибровка чёрного"), "The 2D EV3 color editor omits the RGB calibration explanation");
        heightText->setFocus();
        heightText->setCursorPosition(0);
        const auto typedHeight = heightText->text();
        for (int step = 17; step < 22; ++step) { moveSensor(world, canvas, 1, step); pump(); }
        check(settings->findChild<studio::SensorPropertiesEditor *>("sensorPropertiesEditor") == colorEditor &&
                  heightText->text() == typedHeight && heightText->cursorPosition() == 0 && heightText->hasFocus(),
              "A moving sensor preserves the mounting height input and its focus");
        canvas.undo();
        pump();
        check(settings->findChild<studio::SensorPropertiesEditor *>("sensorPropertiesEditor") == colorEditor &&
                  heightText->text() == typedHeight, "Undoing placement also preserves the properties form input");
        const int originalHeight = height->value();
        height->setValue(originalHeight == 5 ? 4 : originalHeight + 1);
        pump();
        const auto savedColor = sensor(world, 1);
        check(savedColor.value("heightModules").toInt() != originalHeight && savedColor.value("settings") == calibration,
              "Editing sensor height preserves the saved RGB calibration data");

        auto twoRobots = world.scene();
        auto robots = twoRobots.value("robots").toArray();
        auto second = robots.first().toObject(); second["id"] = 1; second["y"] = 1100.;
        robots.append(second); twoRobots["robots"] = robots;
        check(world.loadScene(twoRobots), "A second robot with identical sensor settings is added");
        QPointer<studio::SensorPropertiesEditor> firstColor = colorEditor;
        canvas.setSelectedRobot(1); settings->setRobotId(1); pump();
        auto *secondEditor = settings->findChild<studio::SensorPropertiesEditor *>("sensorPropertiesEditor");
        check(!firstColor && secondEditor && secondEditor->findChild<QSpinBox *>("sensorHeightModules"),
              "Switching to another robot builds a fresh mounting editor for that robot");

        if (const auto directory = QString::fromLocal8Bit(qgetenv("STUDIO_TEST_SCREENSHOTS")); !directory.isEmpty()) {
            settings->selectSensor(0, 2); pump();
            QDir().mkpath(directory);
            check(scroll.grab().save(QDir(directory).filePath("settings-panel-stable-021.png")), "Actual fitted inspector screenshot saves");
        }

        studio::MainWindow window;
        window.resize(1250, 800);
        window.show();
        window.m_loading = true;
        window.m_contextRobot = 0;
        window.m_kind = "cpp";
        window.m_workspace->setCurrentIndex(1);
        window.m_stack->setCurrentIndex(1);
        pump();
        auto *output = window.findChild<QDockWidget *>("outputDock");
        auto *fieldOutput = window.findChild<QPlainTextEdit *>("fieldOutput");
        auto *navigation = window.findChild<QToolBar *>("workspaceNavigation");
        auto *compileTool = navigation ? navigation->findChild<QAction *>("codeCompileTool") : nullptr;
        auto *uploadTool = navigation ? navigation->findChild<QAction *>("codeUploadTool") : nullptr;
        auto *fieldMenu = window.findChild<QToolButton *>("fieldMenuButton");
        check(output && fieldOutput && window.m_robotPanel->tabText(window.m_robotPanel->indexOf(fieldOutput)) == "Вывод" &&
                  !output->isVisible(), "2D output is a tab in the robot inspector");
        check(compileTool && !compileTool->isVisible() && uploadTool && !uploadTool->isVisible() &&
                  fieldMenu && fieldMenu->isVisible(), "2D shows field controls without code build buttons");
        auto *addRobot = window.findChild<QPushButton *>("addFieldRobot");
        auto *settingsMenu = window.findChild<QToolButton *>("simulationViewOptions");
        const auto right = [&](QWidget *item){ return item->mapTo(&window, QPoint(item->width(),0)).x(); };
        check(addRobot && settingsMenu && settingsMenu->isVisible() && window.m_speed->isVisible() &&
                  addRobot->mapTo(&window, QPoint()).x() >= right(window.m_canvas) &&
                  right(settingsMenu) <= window.m_speed->mapTo(&window,QPoint()).x() &&
                  right(window.m_speed) <= right(window.m_canvas),
              "The 2D settings and speed controls fit before the separate robot column");
        check(fieldMenu->menu()->actions().size() == 4 && window.findChild<QToolButton *>("robotConstructionMenuButton"),
              "Field and construction have separate menus");
        auto *runControls = window.findChild<QWidget *>("simulationRunControls");
        auto *fit = window.findChild<QPushButton *>("simulationFitField");
        check(runControls && runControls->isVisible() && fit && fit->isVisible() &&
                  runControls->findChild<QPushButton *>("simulationStart") &&
                  runControls->findChild<QPushButton *>("simulationStop") &&
                  runControls->findChild<QPushButton *>("simulationReset") &&
                  runControls->findChild<QPushButton *>("simulationGraphs") &&
                  runControls->mapTo(&window, QPoint(runControls->width(), 0)).x() <=
                      window.m_canvas->mapTo(&window, QPoint()).x() &&
                  fit->mapTo(&window, QPoint(fit->width(), 0)).x() <=
                      window.m_canvas->mapTo(&window, QPoint()).x(),
              "The fit and simulator buttons stay on the left rail outside the canvas and scale");
        const auto fittingZoom = window.m_canvas->zoom();
        auto *reset = runControls->findChild<QPushButton *>("simulationReset");
        const auto initialOffset = window.m_canvas->m_offset;
        window.m_canvas->zoomIn();
        window.m_canvas->m_offset += QPointF(97, -36);
        const auto userOffset = window.m_canvas->m_offset;
        const double userZoom = window.m_canvas->zoom();
        for (int attempt = 0; attempt < 2; ++attempt) {
            reset->click();
            pump();
            check(window.m_canvas->zoom() == userZoom && window.m_canvas->m_offset == userOffset &&
                      !window.m_canvas->m_autoFit,
                  "Returning the robot to the start preserves the selected scale and viewport");
        }
        fit->click();
        pump();
        check(window.m_canvas->m_autoFit && window.m_canvas->m_offset == initialOffset,
              "The separate fit command still centers the whole field");
        check(window.m_canvas->zoom() == fittingZoom, "The rail's fit button restores the fitted zoom");
        check(window.m_mode->currentData() == "tasks" && !window.findChild<QComboBox *>("fieldVariant"),
              "2D opens on the Tasks catalogue and has no variant selector");
        const int fieldHeight = window.m_canvas->height();
        window.m_robotPanel->setCurrentWidget(fieldOutput);
        window.log("field output test");
        pump();
        check(fieldOutput->isVisible() && fieldOutput->toPlainText().contains("field output test") &&
                  window.m_canvas->height() == fieldHeight, "The output tab keeps the full canvas height");
        window.m_robotPanel->setCurrentWidget(window.m_robotConfiguration);
        pump();
        const auto codePath = temporary.filePath("DockLayout.cpp");
        QFile code(codePath);
        check(code.open(QIODevice::WriteOnly) && code.write("int main() {}\n") > 0,
              "A source file is available for the dock layout test");
        code.close();
        window.m_loading = false;
        check(window.openStandaloneProgram(codePath), "Opening source activates the Code tab");
        pump();
        {
            const auto projectName = QString(100, QChar('W'));
            QScopedValueRollback projectPath(window.m_projectPath, temporary.filePath(projectName + ".robomost"));
            window.resize(1120, 720);
            window.updateFileWorkspaceControls();
            pump();
            const auto *home = navigation->findChild<QPushButton *>("workspaceHomeButton");
            const auto *compile = qobject_cast<QToolButton *>(navigation->widgetForAction(compileTool));
            const auto *upload = qobject_cast<QToolButton *>(navigation->widgetForAction(uploadTool));
            check(home && home->isVisible() && compile && upload && compile->isVisible() && upload->isVisible() &&
                      navigation->rect().contains(compile->geometry()) && navigation->rect().contains(upload->geometry()) &&
                      qAbs(home->geometry().center().y() - compile->geometry().center().y()) <= 1 &&
                      qAbs(compile->geometry().center().y() - upload->geometry().center().y()) <= 1 &&
                      compile->defaultAction() == window.m_compileAction && upload->defaultAction() == window.m_uploadAction,
                  "Project and code actions share one row at the minimum window width");
            const auto *name = navigation->findChild<QLabel *>("workspaceProjectName");
            check(name && name->toolTip() == projectName && name->text().size() < projectName.size(),
                  "A long project name is shortened without taking space from the toolbar controls");
        }
        window.updateFileWorkspaceControls();
        auto *commands = window.findChild<QDockWidget *>("commandsDock");
        auto *files = window.findChild<QDialog *>("projectFilesDialog");
        auto *showFiles = window.findChild<QAction *>("showProjectFiles");
        check(commands && commands->isVisible() && window.dockWidgetArea(commands) == Qt::RightDockWidgetArea &&
              output->isVisible() && window.dockWidgetArea(output) == Qt::BottomDockWidgetArea,
              "Text code shows commands on the right and output at the bottom");
        check(files && showFiles && !files->isVisible() && !window.findChild<QDockWidget *>("projectDock"),
              "Project files are available on demand without a dock");
        showFiles->trigger();
        pump();
        check(files->isVisible() && window.m_files->isVisible(), "The Project menu opens the file tree");
        files->close();
        window.m_workspace->setCurrentIndex(1);
        window.m_workspace->setCurrentIndex(0);
        pump();
        check(commands->isVisible() && !files->isVisible(),
              "Returning from 2D restores commands without opening the project files");
        int oldRenders = 0;
        studio::CommandBrowser::showHelp(&window, "EV3 command", [&] { ++oldRenders; return QString("<h1>EV3 old help</h1>"); });
        auto *help = window.findChild<QDockWidget *>("commandHelpDock");
        auto *browser = window.findChild<QTextBrowser *>("commandHelpBrowser");
        check(help && help->isVisible() && browser->toPlainText().contains("EV3 old help"), "A real command help dock opens");
        window.m_dirty = false;
        window.closeProjectToHome();
        pump();
        if (help->isVisible() || help->property("helpRequested").toBool() || !browser->toPlainText().isEmpty())
            qWarning() << "Closed help state" << help->isVisible() << help->property("helpRequested")
                       << browser->toPlainText() << "stack" << window.m_stack->currentIndex()
                       << "kind" << window.m_kind << "dirty" << window.m_dirty;
        check(!help->isVisible() && !help->property("helpRequested").toBool() && browser->toPlainText().isEmpty(),
              "Closing a project clears and hides its command help");
        const int rendersAfterClose = oldRenders;
        studio::CommandBrowser::refreshHelpTheme(&window);
        check(oldRenders == rendersAfterClose, "A later theme refresh cannot resurrect the old help provider");

        window.m_stack->setCurrentIndex(1);
        studio::CommandBrowser::showHelp(&window, "EV3 command", QString("<h1>EV3 old help</h1>"));
        window.m_loading = true;
        auto scene = studio::World::defaultScene("empty");
        scene["robots"] = QJsonArray{studio::ZMRobotData::defaults("E6")};
        check(window.m_world->loadScene(scene), "Next controller fixture loads");
        window.m_contextRobot = 0;
        window.m_kind = "python";
        window.m_loading = false;
        // Finish the same host refresh that follows a real controller change;
        // loading a fixture under m_loading intentionally suppressed that hook.
        window.refreshRobots();
        window.syncWorkspaceLanguage();
        pump();
        check(!help->isVisible() && browser->toPlainText().isEmpty(), "Changing the controller clears foreign command help");
        window.refreshPlatformCommands();
        QStringList controls;
        int groups = 0;
        for (int i = 0; i < window.m_commands->topLevelItemCount(); ++i) {
            auto *root = window.m_commands->topLevelItem(i);
            const auto path = root->data(0, studio::CommandBrowser::CategoryPathRole).toString();
            if (!path.startsWith("Циклы")) continue;
            ++groups;
            for (int j = 0; j < root->childCount(); ++j)
                controls << root->child(j)->data(0, Qt::UserRole).toString();
        }
        check(groups == 1, "ZMROBO Python has one group for conditions, loops and helper functions");
        check(controls == QStringList{"zm:control.if", "zm:control.ifelse", "zm:control.ifelifelse",
                                     "zm:control.while", "zm:control.whiletrue", "zm:control.for", "zm:control.sgn"},
              "All Python variants keep their stable action IDs in the combined group");
        studio::CommandBrowser::showHelp(&window, "ZMROBO command", QString("<h1>ZMROBO current help</h1>"));
        check(help->isVisible() && browser->toPlainText().contains("ZMROBO current help") &&
                  !browser->toPlainText().contains("EV3 old help"), "The new controller can open fresh help in the same dock");
        studio::CommandBrowser::clearHelp(&window);
        window.m_dirty = false;
        qInfo() << checks << "panel lifecycle checks passed";
    } catch (const std::exception &error) {
        qCritical() << "Panel lifecycle:" << error.what();
        return 1;
    }
    return 0;
}
