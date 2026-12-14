#include <QtWidgets>
#include <QtNetwork>
#define private public
#include "app/MainWindow.h"
#undef private
#include "app/ProjectBundle.h"
#include "app/BuildManager.h"
#include "app/PersonalFields.h"
#include "app/UserPaths.h"
#include "blocks/BlocksEditor.h"
#include "device/SensorCatalog.h"
#include "editor/CodeEditor.h"
#include "sim/Canvas.h"
#include "sim/FieldLibrary.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include "ui/BrickWidget.h"
#include "ui/CommandBrowser.h"
#include "ui/PortsDialog.h"
#include "ui/RobotSettingsPanel.h"
#include "ui/Theme.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSet>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QDebug>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QSettings>
#include <QScrollArea>
#include <QStandardPaths>
#include <QUuid>
#include <QSlider>
#include <QSpinBox>
#include <QProcess>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QToolBar>
#include <functional>

namespace {
int checks = 0;

void check(bool condition, const char *description) {
    ++checks;
    if (!condition)
        qFatal("Application UI check failed: %s", description);
}

bool waitFor(const std::function<bool()> &condition, int milliseconds = 1500) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!condition() && elapsed.elapsed() < milliseconds) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return condition();
}

bool visibleThroughParents(QWidget *widget) {
    if (!widget || !widget->isVisible()) return false;
    const auto centre = widget->mapToGlobal(widget->rect().center());
    for (auto *parent = widget; parent; parent = parent->parentWidget())
        if (!parent->rect().contains(parent->mapFromGlobal(centre))) return false;
    return true;
}

QTabWidget *tabsWithFirstLabel(QObject &root, const QString &label) {
    for (auto *tabs : root.findChildren<QTabWidget *>())
        if (tabs->count() > 0 && tabs->tabText(0) == label)
            return tabs;
    return nullptr;
}

QComboBox *comboContaining(QObject &root, const QString &value) {
    for (auto *combo : root.findChildren<QComboBox *>())
        if (combo->findData(value) >= 0)
            return combo;
    return nullptr;
}

QCheckBox *checkbox(QObject &root, const QString &label) {
    for (auto *control : root.findChildren<QCheckBox *>())
        if (control->text() == label)
            return control;
    return nullptr;
}

QToolButton *toolButton(QObject &root, const QString &tool) {
    for (auto *button : root.findChildren<QToolButton *>())
        if (button->property("tool").toString() == tool)
            return button;
    return nullptr;
}

QPushButton *button(QObject &root, const QString &label) {
    for (auto *entry : root.findChildren<QPushButton *>())
        if (entry->text() == label)
            return entry;
    return nullptr;
}

QAction *action(QObject &root, const QString &label) {
    for (auto *entry : root.findChildren<QAction *>())
        if (entry->text() == label)
            return entry;
    return nullptr;
}

QJsonObject readObject(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "saved project opens");
    return QJsonDocument::fromJson(file.readAll()).object();
}

QJsonObject sensor(const QJsonObject &robot, int port) {
    for (const auto &entry : robot.value("sensors").toArray())
        if (entry.toObject().value("port").toInt() == port)
            return entry.toObject();
    return {};
}

void sendKey(QWidget &widget, QEvent::Type type, int key) {
    QKeyEvent event(type, key, Qt::NoModifier);
    QApplication::sendEvent(&widget, &event);
}

void drag(studio::Canvas &canvas, const QPointF &from, const QPointF &to) {
    QMouseEvent press(QEvent::MouseButtonPress, from, from, canvas.mapToGlobal(from.toPoint()),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent move(QEvent::MouseMove, to, to, canvas.mapToGlobal(to.toPoint()), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, to, to, canvas.mapToGlobal(to.toPoint()), Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&canvas, &press);
    QApplication::sendEvent(&canvas, &move);
    QApplication::sendEvent(&canvas, &release);
}

void writeFile(const QString &path, const QByteArray &contents) {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly), "temporary project fixture opens");
    check(file.write(contents) == contents.size(), "temporary project fixture writes completely");
}
} // namespace

int main(int argc, char **argv) {
    QTemporaryDir temporary;
    check(temporary.isValid(), "isolated project and settings directory exists");
    const auto previousConfigHome = qgetenv("XDG_CONFIG_HOME");
#ifdef Q_OS_UNIX
    const auto configHome = temporary.filePath("xdg-config");
    const auto documents = temporary.filePath("Documents");
    check(QDir().mkpath(configHome) && QDir().mkpath(documents), "isolated user document paths exist");
    writeFile(configHome + "/user-dirs.dirs", "XDG_DOCUMENTS_DIR=\"" + documents.toUtf8() + "\"\n");
    qputenv("XDG_CONFIG_HOME", configHome.toUtf8());
#endif
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("EV3StudioTests");
    QCoreApplication::setApplicationName("ApplicationUi-" +
                                         QUuid::createUuid().toString(QUuid::WithoutBraces));
    // Test mode leaves DocumentsLocation pointing at the real user folder.
    // Redirect the desktop document config before QApplication instead.
    const bool personalStorageIsolated = studio::UserPaths::rootDirectory().startsWith(temporary.path() + "/");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    check(QDir().mkpath(temporary.filePath("Учебные проекты")), "recent-project fixture folder exists");
    const auto recentFixture = temporary.filePath("Учебные проекты/Первый проект.robomost");
    writeFile(recentFixture, "recent-card-layout-fixture");
    QSettings().setValue("onboarding/enabled", false);
    QSettings().setValue("projects/recent", QStringList{recentFixture});

    // Fail a broken navigation path promptly instead of waiting indefinitely in
    // a nested message-box event loop. None of these operations should prompt.
    QTimer dialogGuard;
    QObject::connect(&dialogGuard, &QTimer::timeout, &app, [] {
        for (auto *widget : QApplication::topLevelWidgets())
            if (auto *message = qobject_cast<QMessageBox *>(widget))
                if (message->isVisible())
                    qFatal("Unexpected application dialog: %s: %s", qPrintable(message->windowTitle()),
                           qPrintable(message->text()));
    });
    dialogGuard.start(50);

    studio::MainWindow window;
    window.show();
    QApplication::processEvents();
    // Bundles are opened as projects. Each independent fixture starts with an empty
    // shared scene, as on first launch. Scene merging has its own integration tests.
    auto openIndependentFieldProject = [&](const QString &path, bool showSource = true) {
        window.saveProject();
        window.closeProjectToHome();
        check(window.m_stack->currentIndex()==0,"Previous project returns to Home");
        window.m_folderWorkspace.reset();
        window.openProject(path);
        check(window.m_projectPath==path,"The selected project opens under its original name");
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        if (showSource) window.showEditor();
        QApplication::processEvents();
    };
    // Optional visual evidence uses this same real MainWindow and its live
    // controls. Ordinary regression runs create no screenshot artifacts.
    const auto screenshotDirectory = QString::fromLocal8Bit(qgetenv("ROBOMOST_UI_SCREENSHOT_DIR"));
    auto captureScreens = [&](const QString &page) {
        if (screenshotDirectory.isEmpty()) return;
        check(QDir().mkpath(screenshotDirectory), "visual QA destination exists");
        const auto previousSize = window.size();
        const bool previousLight = studio::Theme::isLight();
        auto *logDock = window.findChild<QDockWidget *>("outputDock");
        auto *logView = logDock ? logDock->findChild<QPlainTextEdit *>() : nullptr;
        const auto previousLog = logView ? logView->toPlainText() : QString();
        if (logView) logView->clear();
        for (bool light : {false, true}) {
            auto *theme = window.findChild<QAction *>(light ? "themeLight" : "themeDark");
            check(theme, "visual QA can select both real application themes");
            theme->trigger();
            for (const auto &size : {QSize(1460, 940), QSize(1120, 720)}) {
                window.resize(size);
                QApplication::processEvents();
                if (auto *view = window.findChild<studio::Canvas *>())
                    if (view->isVisible()) view->fitToView();
                QApplication::processEvents();
                const auto name = QString("v07-%1-%2-%3x%4.png")
                                      .arg(page, light ? "light" : "dark")
                                      .arg(size.width()).arg(size.height());
                check(window.grab().save(QDir(screenshotDirectory).filePath(name)),
                      "real application visual QA screenshot saves");
            }
        }
        window.findChild<QAction *>(previousLight ? "themeLight" : "themeDark")->trigger();
        window.resize(previousSize);
        if (logView) logView->setPlainText(previousLog);
        QApplication::processEvents();
    };
    auto captureDialog = [&](QWidget *dialog,const QString &page){
        if(screenshotDirectory.isEmpty())return;
        const bool previousLight=studio::Theme::isLight();
        for(bool light:{false,true}){
            auto *theme=window.findChild<QAction*>(light?"themeLight":"themeDark");
            check(theme,"dialog visual QA uses an actual theme action");theme->trigger();QApplication::processEvents();
            check(dialog->grab().save(QDir(screenshotDirectory).filePath(QString("v07-%1-%2.png").arg(page,light?"light":"dark"))),"actual project chooser screenshot saves");
        }
        window.findChild<QAction*>(previousLight?"themeLight":"themeDark")->trigger();QApplication::processEvents();
    };
    captureScreens("welcome");
    check(!window.menuBar()->isVisible()&&!window.statusBar()->isVisible(),"home hides project menus and simulator status");
    int homeCards=0;
    for(auto *card:window.findChildren<QPushButton*>())if(card->property("homeAction").toBool()){
        ++homeCards;bool illustrated=false;
        for(auto *label:card->findChildren<QLabel*>()){
#if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
            illustrated=illustrated||!label->pixmap().isNull();
#else
            illustrated=illustrated||!label->pixmap(Qt::ReturnByValue).isNull();
#endif
        }
        check(illustrated&&!card->accessibleName().isEmpty()&&card->height()>0&&card->height()<=234,"each home choice has a compact thematic icon and caption");
    }
    check(homeCards==7&&window.findChild<QPushButton*>("homeCreateField"),"home exposes seven controller and simulator choices");
    auto *initialMode=window.findChild<QComboBox*>("fieldsMode");
    auto *initialPreset=window.findChild<QComboBox*>("fieldPreset");
    auto *initialLoad=window.findChild<QPushButton*>("loadFieldPreset");
    check(initialMode&&initialPreset&&initialLoad&&initialMode->itemText(initialMode->findData("polygons"))=="Мои полигоны","mode zero is the personal field catalogue");
    check(initialMode->currentData() == "tasks", "the Tasks catalogue is selected initially");
    initialMode->setCurrentIndex(initialMode->findData("polygons"));
    check(initialPreset->findData("wide")<0&&initialPreset->findData("travelJunior")<0,"personal fields never contain built-in presets");
    if(personalStorageIsolated){
        check(studio::PersonalFields::all().isEmpty(),"a clean document folder has no saved personal fields");
        check(initialPreset->count()==1&&initialPreset->currentData().toString().isEmpty()&&!initialPreset->isEnabled()&&!initialLoad->isEnabled(),"empty personal catalogue shows a disabled placeholder");
    }
    int recentCards = 0;
    for (auto *card : window.findChildren<QPushButton *>()) {
        if (!card->property("recentProject").toBool())
            continue;
        ++recentCards;
        check(card->height() >= 34 && card->height() <= 58 && card->accessibleDescription().contains(QDir::toNativeSeparators(recentFixture)), "Recent projects retain accessible file paths at compact row heights");
        for (auto *label : card->findChildren<QLabel *>())
            if (label->property("role").toString() == "projectTitle")
                check(label->isVisible() && label->height() > 0,
                      "recent project title is visible within its card");
    }
    check(recentCards == 1, "welcome page shows the existing recent project");
    const auto docks = window.findChildren<QDockWidget *>();
    check(window.findChild<QDialog *>("projectFilesDialog") && window.findChild<QTreeWidget *>("commandsTree") &&
          window.findChild<QDockWidget *>("outputDock") && window.findChild<QDockWidget *>("commandsDock"),
          "Application provides project files, command palettes and output");
    for (auto *dock : docks)
        check(!dock->isVisible(), "welcome page hides workspace docks");
    for (auto *toolbar : window.findChildren<QToolBar *>())
        check(!toolbar->isVisible(), "welcome page hides editing toolbar");

    // Inspect the actual modal chooser without creating a project or opening
    // the platform's native save dialog.
    auto *createProject = action(window, "Создать проект…");
    check(createProject != nullptr, "new project action exists");
    bool chooserInspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto *chooser = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(chooser && chooser->objectName() == "projectLanguageDialog",
              "new project opens its language chooser");
        auto *controller=chooser->findChild<QComboBox*>("projectController");
        auto *kind=chooser->findChild<QComboBox*>("projectProgramKind");
        auto *buttons=chooser->findChild<QDialogButtonBox*>();
        check(controller && kind && buttons && buttons->button(QDialogButtonBox::Ok)->isEnabled(), "Chooser has controller and program controls and an enabled Create button");
        for (auto id : {"EV3","NXT","SPIKE","E6","M6","E7","IQ1","IQ2","UNO","NANO","MEGA"})
            check(controller->findData(id)>=0,"All installed controllers are available in the global chooser");
        controller->setCurrentIndex(controller->findData("NXT"));
        check(kind->itemText(0)=="NXC" && kind->findData("blocks")>=0,"NXT exposes NXC and blocks");
        controller->setCurrentIndex(controller->findData("SPIKE"));
        check(kind->itemText(0)=="Python" && kind->findData("diagram")>=0,"SPIKE exposes Python and diagrams");
        controller->setCurrentIndex(controller->findData("EV3"));
        check(kind->itemText(0)=="C++" && kind->findData("basic")>=0 && kind->findData("python")>=0,"EV3 exposes C++, BASIC and Python");
        captureDialog(chooser,"newproject-lego");
        chooserInspected = true;
        chooser->reject();
    });
    createProject->trigger();
    check(chooserInspected, "language chooser can be cancelled without creating a project");
    auto inspectFamilyCard = [&](const QString &cardName, const QString &platform) {
        auto *card=window.findChild<QPushButton*>(cardName);
        check(card&&card->isVisible(),"home exposes the chosen robot-family card");
        bool inspected=false;
        QTimer::singleShot(0,&window,[&]{
            auto *chooser=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            check(chooser&&chooser->objectName()=="projectLanguageDialog","home family opens the project chooser");
            auto *controller=chooser->findChild<QComboBox*>("projectController");
            auto *kind=chooser->findChild<QComboBox*>("projectProgramKind");
            check(controller&&kind&&controller->isVisible()&&kind->isVisible()&&controller->count()==3,"Controller family filters the chooser");
            const auto group = platform=="zmrobo" ? QStringList{"E6","M6","E7"} : QStringList{"EV3","NXT","SPIKE"};
            for (const auto &id: group) {
                controller->setCurrentIndex(controller->findData(id));
                check(controller->currentData()==id && kind->findData("blocks")>=0,"Each family offers its own controller choices");
                if(platform=="zmrobo")check(kind->itemText(0)=="Python"&&kind->findData("c")>=0&&kind->findData("cpp")>=0,"ZMROBO offers Python, C and C++");
            }
            captureDialog(chooser,platform=="zmrobo"?"newproject-zmrobo":"newproject-lego");
            inspected=true;chooser->reject();
        });
        card->click();check(inspected,"family-card chooser can be inspected and cancelled");
    };
    inspectFamilyCard("homeZMROBO","zmrobo");
    inspectFamilyCard("homeCreateProject","ev3");

    const QString hidEndpoint = QStringLiteral("\\\\?\\hid#vid_0694&pid_0005#fixture");
    const auto friendlyUsb = studio::MainWindow::deviceDisplayName(hidEndpoint, true);
    check(friendlyUsb.contains("LEGO EV3") && !friendlyUsb.contains("hid#"),
          "USB picker uses a friendly device name");
    QComboBox endpointPicker;
    endpointPicker.addItem(friendlyUsb, hidEndpoint);
    check(studio::MainWindow::selectedDeviceEndpoint(&endpointPicker) == hidEndpoint,
          "friendly USB label preserves the exact transport endpoint");
    endpointPicker.setEditable(true);
    endpointPicker.setEditText("COM7");
    check(studio::MainWindow::selectedDeviceEndpoint(&endpointPicker) == "COM7",
          "manually entered Bluetooth COM port remains usable");

    auto *connectEv3 = action(window, "Подключить EV3…");
    check(connectEv3 != nullptr, "EV3 connection action exists");
    bool connectionInspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        check(dialog && dialog->objectName() == "ev3ConnectionDialog",
              "connection action opens the device picker");
        auto *picker = dialog->findChild<QComboBox *>("ev3DevicePicker");
        auto *details = dialog->findChild<QPlainTextEdit *>("ev3EndpointDetails");
        check(picker && details && details->isHidden(),
              "technical endpoint is collapsed when the dialog opens");
        picker->clear();
        picker->addItem(friendlyUsb, hidEndpoint);
        check(picker->currentText() == friendlyUsb &&
                  studio::MainWindow::selectedDeviceEndpoint(picker) == hidEndpoint,
              "actual connection dialog separates display text from the endpoint");
        auto *technical = dialog->findChild<QToolButton *>("ev3TechnicalDetailsToggle");
        check(technical != nullptr, "technical details are available on request");
        technical->click();
        check(!details->isHidden() && details->toPlainText() == hidEndpoint,
              "technical details reveal the full unchanged endpoint");
        connectionInspected = true;
        dialog->reject();
    });
    connectEv3->trigger();
    check(connectionInspected, "connection dialog cancels without opening a physical transport");

    auto *setupBuilder = window.findChild<studio::BuildManager *>();
    check(setupBuilder != nullptr, "application owns its build manager");
    const QString setupReason = "Fixture: compiler is not configured";
    const QString setupCommand = "powershell -File setup-ev3-wsl.ps1";
    setupBuilder->brickToolchainSetupRequired(setupReason, setupCommand);
    QApplication::processEvents();
    auto *setupDialog = window.findChild<QDialog *>("armToolchainSetupDialog");
    check(setupDialog && setupDialog->isVisible() && !setupDialog->isModal(),
          "missing ARM compiler opens an actionable nonmodal setup dialog");
    check(setupDialog->findChild<QPushButton *>("launchArmToolchainSetup") &&
              setupDialog->findChild<QPushButton *>("retryArmToolchainUpload"),
          "compiler setup offers installation and a retry action");
    auto *setupCommandView = setupDialog->findChild<QPlainTextEdit *>("armToolchainCommand");
    check(setupCommandView && setupCommandView->isReadOnly() &&
              setupCommandView->toPlainText() == setupCommand,
          "compiler setup displays the exact copyable command");
    auto *outputDock = window.findChild<QDockWidget *>("outputDock");
    auto *outputText = outputDock ? outputDock->findChild<QPlainTextEdit *>() : nullptr;
    check(outputText != nullptr, "build output is available for setup diagnostics");
    const auto firstSetupLog = outputText->toPlainText();
    setupBuilder->brickToolchainSetupRequired(setupReason, setupCommand);
    QApplication::processEvents();
    check(window.findChildren<QDialog *>("armToolchainSetupDialog").size() == 1 &&
              window.findChild<QDialog *>("armToolchainSetupDialog") == setupDialog &&
              outputText->toPlainText() == firstSetupLog,
          "repeated missing-compiler errors reuse one dialog and do not duplicate the log");
    auto *uploadProgram = action(window, "Загрузить на робота");
    check(uploadProgram != nullptr, "EV3 upload action exists");
    auto *compileProgram = action(window, "Скомпилировать программу");
    check(compileProgram && compileProgram != uploadProgram &&
              compileProgram->shortcut() == QKeySequence(Qt::Key_F7) &&
              uploadProgram->shortcut() == QKeySequence(Qt::Key_F6),
          "physical compile and upload are distinct actions with distinct shortcuts");
    check(!action(window, "Загрузить и запустить на EV3"), "physical upload no longer promises automatic execution");
    uploadProgram->trigger();
    check(!setupBuilder->busy() && outputText->toPlainText() == firstSetupLog,
          "upload while setup is visible raises setup without starting another build");
    setupDialog->close();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    check(window.findChild<QDialog *>("armToolchainSetupDialog") == nullptr,
          "closing setup releases the dialog for a later attempt");

    QString error;
    auto restoredScene = studio::FieldLibrary::load("wide", 2, "competitions", &error);
    check(!restoredScene.isEmpty(), "competition fixture loads");
    restoredScene["training"] = true;
    restoredScene["realistic"] = true;
    restoredScene["wear"] = 42;
    restoredScene["fieldLocked"] = true;
    auto robots = restoredScene.value("robots").toArray();
    check(!robots.isEmpty(), "competition fixture includes a robot");
    auto robot = robots.first().toObject();
    const int robotId = robot.value("id").toInt();
    robot["sensors"] = QJsonArray{};
    robot["motorNames"] = QJsonObject{{"B", "MOTOR_LEFT"}};
    robot["sensorNames"] = QJsonObject{{"1", "COLOR_LEFT"}, {"4", "SPARE_SENSOR"}};
    robot["motorTypes"] = QJsonObject{{"A", "none"}, {"B", "large"}, {"C", "large"}, {"D", "none"}};
    robot["motorDevices"] = QJsonArray{};
    robots[0] = robot;
    restoredScene["robots"] = robots;
    writeFile(temporary.filePath("main.cpp"),
              "int main()\n{\n"
              "    ClearScreen();\n"
              "    ScreenTextLine(0, \"Первый маршрут\");\n\n"
              "    for (int side = 0; side < 4; ++side)\n    {\n"
              "        SetMotorSpeed(B, 35);\n"
              "        SetMotorSpeed(C, 35);\n"
              "        Wait(1200);\n"
              "        StopAllMotors();\n"
              "        SetMotorDegrees(B, 40, 180);\n"
              "    }\n\n"
              "    StopAllMotors();\n"
              "    ScreenTextLine(1, \"Готово\");\n"
              "    return 0;\n}\n");
    check(QDir().mkpath(temporary.filePath("assets")), "project assets directory created");
    writeFile(temporary.filePath("assets/data.txt"), "resource fixture\n");
    const QJsonObject project{{"format", "ev3-studio-project"},
                              {"version", 1},
                              {"language", "cpp"},
                              {"entry", "main.cpp"},
                              {"files", QJsonArray{"main.cpp"}},
                              {"assets", QJsonArray{"assets/data.txt"}},
                              {"programs", QJsonArray{QJsonObject{{"robot", robotId}, {"file", "main.cpp"}}}},
                              {"scene", restoredScene},
                              {"mode", 2},
                              {"preset", "wide"},
                              {"variant", 1}};
    const QString projectPath = temporary.filePath("Первый маршрут.ev3project");
    writeFile(projectPath, QJsonDocument(project).toJson());
    window.openProject(projectPath);
    QApplication::processEvents();

    auto *workspace = tabsWithFirstLabel(window, "Код");
    auto *robotPanel = tabsWithFirstLabel(window, "Показания");
    auto *world = window.findChild<studio::World *>();
    auto *canvas = window.findChild<studio::Canvas *>();
    check(workspace && robotPanel && world && canvas, "real project opens complete editor and simulator");
    check(workspace->currentIndex() == 0, "C++ project opens its editor");
    QStringList menus;for(auto *entry:window.menuBar()->actions())if(entry->isVisible())menus.append(entry->text());
    check(menus==QStringList{"Проект","Программа","Вид","Справка"},"workspace keeps four shared menus with context-specific commands");
    const QSize initialWindowSize = window.size();
    window.resize(1120, 720);
    QApplication::processEvents();
    auto *navigation = window.findChild<QToolBar *>("workspaceNavigation");
    check(navigation, "workspace has a shared navigation toolbar");
    const auto navigationButton = [navigation](const char *name) {
        return qobject_cast<QToolButton *>(navigation->widgetForAction(navigation->findChild<QAction *>(name)));
    };
    const auto *compileControl = navigationButton("codeCompileTool");
    const auto *uploadControl = navigationButton("codeUploadTool");
    check(compileControl && uploadControl && compileControl->isVisible() && uploadControl->isVisible() &&
              navigation->rect().contains(compileControl->geometry()) && navigation->rect().contains(uploadControl->geometry()) &&
              compileControl->defaultAction() == compileProgram && uploadControl->defaultAction() == uploadProgram,
          "both primary physical actions remain in the navigation row at minimum window width");
    window.resize(initialWindowSize);
    QApplication::processEvents();
    auto *open2D = window.findChild<QAction *>("open2DAction");
    check(open2D && open2D->shortcut() == QKeySequence(Qt::Key_F5),
          "F5 belongs to opening the model instead of starting it");
    const auto beforeOpenLog = outputText->toPlainText();
    const auto beforeOpenTime = world->snapshot(robotId).value("time");
    for (int attempt = 0; attempt < 2; ++attempt) {
        workspace->setCurrentIndex(0);
        open2D->trigger();
        QApplication::processEvents();
        bool processRunning = false;
        for (auto *process : window.findChildren<QProcess *>())
            processRunning = processRunning || process->state() != QProcess::NotRunning;
        check(workspace->currentIndex() == 1 && !setupBuilder->busy() && !processRunning &&
                  outputText->toPlainText() == beforeOpenLog &&
                  world->snapshot(robotId).value("time") == beforeOpenTime,
              "opening 2D repeatedly starts no compilation or program and leaves the model clock unchanged");
    }
    workspace->setCurrentIndex(0);
    QApplication::processEvents();
    auto *sourceEditor = window.findChild<studio::CodeEditor *>();
    check(sourceEditor && sourceEditor->portAliases().contains("MOTOR_LEFT") &&
              sourceEditor->portAliases().contains("COLOR_LEFT") &&
              sourceEditor->portAliases().contains("SPARE_SENSOR"),
          "saved aliases of both connected and disconnected ports reach editor");
    check(sourceEditor->source().contains("inline constexpr MotorPort MOTOR_LEFT = B;") &&
              sourceEditor->source().contains("inline constexpr SensorPort COLOR_LEFT = S1;") &&
              sourceEditor->source().contains("SPARE_SENSOR"),
          "configured names are visible as typed declarations in the main source");
    auto *completion = sourceEditor->findChild<QCompleter *>();
    check(completion && completion->model(), "editor exposes a live completion model");
    bool aliasCompletion = false;
    for (int row = 0; row < completion->model()->rowCount(); ++row)
        if (completion->model()->index(row, 0).data().toString().startsWith("COLOR_LEFT"))
            aliasCompletion = true;
    check(aliasCompletion, "named sensor can be completed in the actual editor");
    captureScreens("editor");
    auto *saveAction = window.findChild<QAction *>("mainSaveAction");
    check(saveAction, "project save action exists");
    saveAction->trigger();
    // Exercise the real compile-only action without a brick or an external compiler.
    // The build-cache test executable also implements a deterministic CMake child.
    const QString fakeCmake = QCoreApplication::applicationDirPath() + "/build_cache_tests"
#ifdef Q_OS_WIN
                              ".exe"
#endif
        ;
    check(QFileInfo::exists(fakeCmake), "compile-action fixture tool is available");
    QMap<QString, QVariant> previousCompilerSettings;
    QSettings settings;
    for (const auto &key : {"compiler/arm", "compiler/armC", "compiler/cmake", "compiler/ninja",
                            "compiler/armFlags", "compiler/armUseWsl"})
        previousCompilerSettings[key] = settings.value(key);
    const auto originalInclude = qgetenv("INCLUDE");
    qputenv("INCLUDE", "EV3StudioOfflineTest");
    for (const auto &key : {"compiler/arm", "compiler/armC", "compiler/cmake", "compiler/ninja"})
        settings.setValue(key, fakeCmake);
    settings.setValue("compiler/armUseWsl", false);
    settings.setValue("compiler/armFlags", "");
    setupBuilder->setDeveloperCompilerOverride(true);
    outputText->clear();
    compileProgram->trigger();
    check(waitFor([&] { return !setupBuilder->busy(); }, 10000),
          "compile-only ARM action completes without a connected robot");
    check(outputText->toPlainText().contains("Проверка завершена") &&
              !outputText->toPlainText().contains("Передача на EV3") &&
              !outputText->toPlainText().contains("Команда запуска"),
          "compile-only success never uploads or starts a physical program");
    compileProgram->trigger();
    check(waitFor([&] { return !setupBuilder->busy(); }, 10000) &&
              outputText->toPlainText().contains("Используется кэш ARM-проекта"),
          "repeat compile-only action uses the cached ARM configuration");
    for (auto it = previousCompilerSettings.cbegin(); it != previousCompilerSettings.cend(); ++it)
        if (it.value().isValid()) settings.setValue(it.key(), it.value()); else settings.remove(it.key());
    if (originalInclude.isNull()) qunsetenv("INCLUDE"); else qputenv("INCLUDE", originalInclude);
    const auto saved = readObject(projectPath);
    check(saved.value("assets").toArray() == QJsonArray({"assets/data.txt"}),
          "project asset list survives open-save round trip");
    const auto savedRobot = saved.value("scene").toObject().value("robots").toArray().first().toObject();
    check(savedRobot.value("motorNames").toObject().value("B").toString() == "MOTOR_LEFT" &&
              savedRobot.value("sensorNames").toObject().value("4").toString() == "SPARE_SENSOR",
          "port aliases survive project save including disconnected ports");
    auto *regions = checkbox(window, "Регионы");
    check(regions && !regions->isChecked() && !canvas->showRegions(),
          "old project without visibility flag opens with all zones hidden");
    regions->setChecked(true);
    check(canvas->showRegions(), "region display is an explicit user choice");
    regions->setChecked(false);
    auto *commandTree = window.findChild<QTreeWidget *>("commandsTree");
    QDockWidget *commandDock = nullptr;
    for(auto *parent=commandTree?commandTree->parentWidget():nullptr;parent&&!commandDock;parent=parent->parentWidget())commandDock=qobject_cast<QDockWidget*>(parent);
    check(commandDock && commandDock->windowTitle() == "Команды LEGO · EV3",
          "command palette identifies the selected robot family and controller");
    QTreeWidgetItem *sensorsCategory = nullptr;
    int sensorGroups = 0;
    for (int row = 0; row < commandTree->topLevelItemCount(); ++row) {
        auto *category = commandTree->topLevelItem(row);
        const auto name = category->text(0);
        if (name == "Датчики") {
            sensorsCategory = category;
            ++sensorGroups;
        }
        check(
            !QStringList{"Датчик цвета", "Ультразвук", "Гироскоп", "Касание", "Инфракрасный датчик"}.contains(
                name),
            "sensor types are not separate top-level command groups");
    }
    check(sensorGroups == 1 && sensorsCategory, "all sensor commands share one category");
    QSet<QString> requiredSensorCommands{"GetColorHue", "GetUltrasonicDistance", "GetGyroAngle", "GetTouch",
                                         "GetIRProximity"};
    QSet<QString> seenGroups;
    for (int row = 0; row < sensorsCategory->childCount(); ++row) {
        auto *group = sensorsCategory->child(row);
        seenGroups.insert(group->text(0));
        check(group->data(0, Qt::UserRole).toString().isEmpty() && group->childCount() > 0,
              "sensor subfolders contain commands rather than insertion snippets");
        for (int command = 0; command < group->childCount(); ++command)
            requiredSensorCommands.remove(group->child(command)->data(0, Qt::UserRole).toString());
    }
    check(requiredSensorCommands.isEmpty(), "nested sensor folders contain each physical sensor family");
    check(seenGroups.contains("Цвет") && seenGroups.contains("Ультразвук") &&
              seenGroups.contains("Гироскоп") && seenGroups.contains("Касание") &&
              seenGroups.contains("ИК") && seenGroups.contains("Общие"),
          "sensor commands have clear per-device and universal folders");
    auto *commandScope = window.findChild<QPushButton *>("commandScope");
    QTreeWidgetItem *reflection = nullptr;
    QTreeWidgetItem *hue = nullptr;
    for (QTreeWidgetItemIterator it(commandTree); *it; ++it) {
        auto *item = *it;
        const auto id = item->data(0, Qt::UserRole).toString();
        if (id == "GetColorReflected") reflection = item;
        if (id == "GetColorHue") hue = item;
    }
    check(commandScope && commandScope->isChecked() && reflection && hue && !hue->isHidden(),
          "text commands initially display the complete EV3 palette");
    commandScope->click();
    check(!reflection->isHidden() && hue->isHidden(), "compact text commands retain commonly used sensor readings");
    commandScope->click();
    check(!hue->isHidden(), "full text commands restore advanced sensor readings");

    auto *mode = comboContaining(window, "polygons");
    auto *preset = window.findChild<QComboBox*>("fieldPreset");
    auto *realism = checkbox(window, "Реалистичность");
    auto *lock = checkbox(window, "Блокировка элементов");
    auto *training = checkbox(window, "Отключить ограничения (без баллов)");
    auto *wear = window.findChild<QSlider *>();
    check(mode && preset && realism && lock && training && wear && !window.findChild<QComboBox *>("fieldVariant"),
          "field selectors and scene options are present");
    check(mode->currentData().toString() == "competitions" && preset->currentData().toString() == "wide",
          "opening project restores field mode and preset");
    check(realism->isChecked() && wear->value() == 42 && training->isChecked(),
          "opening project restores realism, wear and training options");
    check(!lock->isChecked() && lock->isEnabled(), "training opens locked competition field for editing");
    check(world->scene().value("training").toBool() && world->scene().value("wear").toInt() == 42,
          "restoring scene controls preserves saved scene values");

    check(workspace->isTabVisible(0) && workspace->isTabVisible(1) && workspace->isTabVisible(2) && workspace->tabText(2)=="3D",
          "C++ project exposes Code, 2D and 3D");
    for (int tab : {0, 1, 0, 1}) {
        workspace->setCurrentIndex(tab);
        QApplication::processEvents();
        for (auto *dock : docks)
            check(dock->isVisible() == (tab == 0 && (dock->objectName() == "outputDock" || dock->objectName() == "commandsDock")),
                  "code and model navigation restores correct dock visibility");
        for (auto *toolbar : window.findChildren<QToolBar *>())
            check(toolbar->isVisible(), "workspace navigation retains main toolbar");
        check(canvas->isVisible() == (tab == 1), "canvas visibility follows selected workspace");
    }
    captureScreens("2d");
    auto *blocksEditor = window.findChild<studio::BlocksEditor *>("blocksEditor");
    check(blocksEditor && workspace->widget(0)->isAncestorOf(blocksEditor) &&
              !window.findChild<QWidget *>("blocksPlaceholder"),
          "the block workspace is the real embedded BlocksEditor");
    check(studio::BlocksEditor::validateProject(blocksEditor->project(), &error) &&
              blocksEditor->project().value("controller").toString() == "EV3",
          "the actual blocks workspace owns a valid EV3 project without initializing a hidden browser");
    window.resize(1280, 800);
    QApplication::processEvents();
    check(window.minimumSizeHint().height() <= 800, "drawing tools permit laptop-sized workspace");

    auto *select = toolButton(window, "select");
    auto *line = toolButton(window, "line");
    check(select && line, "drawing tools are available in 2D");
    line->click();
    check(canvas->tool() == "line" && line->isChecked(), "drawing button activates its canvas tool");
    sendKey(*canvas, QEvent::KeyPress, Qt::Key_Escape);
    check(canvas->tool() == "select" && select->isChecked() && !line->isChecked(),
          "Escape resets canvas and checked drawing tool together");

    for (auto *control : window.findChildren<QToolButton *>())
        check(!control->text().startsWith("Установить устройство"),
              "the obsolete independent installation menu is absent");
    auto *portsAction = window.findChild<QAction *>("devicesPortsAction");
    auto *portsButton = button(window, "Устройства и порты…");
    check(portsAction && portsButton, "program menu and robot panel expose the unified ports flow");
    auto configureSensor = [&](const QString &type, const std::function<void(studio::PortsDialog &)> &inspect) {
        bool inspected = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<studio::PortsDialog *>(QApplication::activeModalWidget());
            check(dialog, "device configuration opens the actual PortsDialog");
            auto *choice = dialog->findChild<QComboBox *>("sensorType1");
            auto *name = dialog->findChild<QLineEdit *>("sensorName1");
            auto *apply = dialog->findChild<QPushButton *>("applyPorts");
            check(choice && name && apply && choice->findData(type) >= 0,
                  "the unified dialog exposes sensor type, alias and apply controls");
            check(name->text() == "COLOR_LEFT", "the unified dialog retains a named disconnected port");
            choice->setCurrentIndex(choice->findData(type));
            if (inspect) inspect(*dialog);
            check(apply->isEnabled(), "valid sensor configuration enables applying the ports");
            inspected = true;
            apply->click();
        });
        portsButton->click();
        check(inspected, "the real toolbar ports flow applies the sensor configuration");
        QApplication::processEvents();
    };
    configureSensor("color", [](studio::PortsDialog &dialog) {
        check(dialog.findChild<QComboBox *>("motorTypeA") &&
                  dialog.findChild<QComboBox *>("sensorType4") &&
                  dialog.findChild<QComboBox *>("sensorMode1"),
              "one dialog contains all motor and sensor ports plus the initial sensor mode");
    });
    const auto installed = sensor(world->robotConfig(robotId), 1);
    check(installed.value("type").toString() == "color" &&
              installed.value("name").toString() == "COLOR_LEFT",
          "the unified ports action installs the named sensor");
    robotPanel->setCurrentIndex(1);
    canvas->selectSensor(robotId, 1);
    QApplication::processEvents();
    auto *settingsPanel = window.findChild<studio::RobotSettingsPanel *>("robotSettingsPanel");
    auto *height = settingsPanel ? settingsPanel->findChild<QSpinBox *>("sensorHeightModules") : nullptr;
    auto *millimetres = settingsPanel ? settingsPanel->findChild<QLabel *>("sensorHeightMillimetres") : nullptr;
    check(height && millimetres && height->isVisible() && height->minimum() == 1 && height->maximum() == 5,
          "selected color sensor exposes its height inline on the Robot tab");
    height->setValue(4);
    QApplication::processEvents();
    check(sensor(world->robotConfig(robotId), 1).value("heightModules").toInt() == 4 &&
              millimetres->text() == "32 мм",
          "inline module height updates the real sensor and shows its millimetre equivalent");
    const auto beforeSmallModel = window.size();
    window.resize(1120, 720);
    QApplication::processEvents();
    check(visibleThroughParents(window.findChild<QPushButton *>("simulationStart")) &&
              visibleThroughParents(window.findChild<QPushButton *>("simulationStop")),
          "model start and stop remain reachable without scrolling at 1120 by 720");
    check(visibleThroughParents(height),
          "the selected sensor's inline height is immediately visible at laptop size");
    window.resize(beforeSmallModel);
    QApplication::processEvents();
    captureScreens("sensor");
    saveAction->trigger();
    const auto savedHeightRobot = readObject(projectPath).value("scene").toObject()
                                      .value("robots").toArray().first().toObject();
    check(sensor(savedHeightRobot, 1).value("heightModules").toInt() == 4,
          "inline sensor height survives project save");
    configureSensor("gyro", {});
    const auto replaced = sensor(world->robotConfig(robotId), 1);
    check(replaced.value("type").toString() == "gyro" &&
              replaced.value("x").toDouble() == installed.value("x").toDouble() &&
              replaced.value("y").toDouble() == installed.value("y").toDouble() &&
              world->robotConfig(robotId).value("sensors").toArray().size() == 1,
          "changing sensor type through unified ports preserves placement without duplicates");
    bool panelFlowInspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<studio::PortsDialog *>(QApplication::activeModalWidget());
        check(dialog && dialog->findChild<QComboBox *>("sensorType1")->currentData().toString() == "gyro",
              "the Robot-tab ports button opens the same current sensor configuration");
        panelFlowInspected = true;
        dialog->reject();
    });
    portsButton->click();
    check(panelFlowInspected, "the Robot-tab ports flow can be cancelled without modifying devices");
    canvas->installMotor(robotId, "A", "medium");
    check(world->robotConfig(robotId).value("motorTypes").toObject().value("A").toString() == "medium" &&
              canvas->selectedMotorPort().isEmpty(),
          "legacy motor configuration remains supported without a field selection or icon");
    canvas->installMotor(robotId, "A", "none");
    check(canvas->selectedMotorPort().isEmpty(), "disconnecting a motor never creates a field selection");

    robotPanel->setCurrentIndex(1);
    auto *screenButton = window.findChild<QPushButton *>("fieldControllerButton");
    check(screenButton && screenButton->isVisible(),"The robot panel exposes the screen toggle");
    if (!window.findChild<studio::BrickWidget *>()->isVisible()) screenButton->click();
    QApplication::processEvents();
    auto *brick = window.findChild<studio::BrickWidget *>();
    check(brick && brick->isVisible(), "brick tab displays interactive brick");
    sendKey(*brick, QEvent::KeyPress, Qt::Key_Left);
    check(world->snapshot(robotId).value("buttons").toInt() == 16,
          "brick button press reaches selected simulated controller");
    sendKey(*brick, QEvent::KeyRelease, Qt::Key_Left);
    check(world->snapshot(robotId).value("buttons").toInt() == 0,
          "brick button release reaches simulated controller");
    sendKey(*brick, QEvent::KeyPress, Qt::Key_Return);
    robotPanel->setCurrentIndex(0);
    QApplication::processEvents();
    check(world->snapshot(robotId).value("buttons").toInt() == 0,
          "leaving brick tab releases held controller buttons");

    mode->setCurrentIndex(mode->findData("tasks"));
    robotPanel->setCurrentIndex(3);
    auto *conditions = robotPanel->widget(3)->findChild<QTextBrowser *>();
    check(conditions != nullptr, "task tab exposes condition description");
    const QString taskTitle = world->scene().value("task").toObject().value("title").toString();
    check(!taskTitle.isEmpty() && waitFor([&] { return conditions->toPlainText().contains(taskTitle); }),
          "loading task updates visible conditions for selected field");
    check(!training->isChecked() && lock->isChecked() && !lock->isEnabled(),
          "switching to task restores its editing restrictions");
    const int lockedItems = world->scene().value("items").toArray().size();
    line->click();
    const QPointF start(canvas->width() * .7, canvas->height() * .7);
    drag(*canvas, start, start + QPointF(40, 20));
    check(world->scene().value("items").toArray().size() == lockedItems,
          "loaded task restriction actually prevents drawing on canvas");

    auto freeScene = studio::FieldLibrary::load("wide", 3, "polygons", &error);
    check(!freeScene.isEmpty(), "plain field fixture loads");
    freeScene["training"] = false;
    freeScene["realistic"] = false;
    freeScene["wear"] = 7;
    freeScene["fieldLocked"] = false;
    check(world->loadScene(freeScene, &error), "loading another field updates application world");
    QApplication::processEvents();
    check(mode->currentData().toString() == "polygons" && preset->findData("wide")<0&&world->scene().value("fieldProfile").toObject().value("seed").toInt()==3,
          "an imported plain field keeps its scene variant without entering the personal catalogue");
    check(!realism->isChecked() && wear->value() == 7 && !training->isChecked() && !lock->isChecked() &&
              lock->isEnabled(),
          "loading field clears previous task and training options");
    check(!window.findChild<QLineEdit *>("drawingColor") &&
              !window.findChild<QDoubleSpinBox *>("drawingWidth"),
          "drawing rail has no permanent large color and width palette");
    line->click();
    QApplication::processEvents();
    auto *toolProperties = canvas->findChild<QWidget *>("canvasProperties");
    auto *toolColour = canvas->findChild<QPushButton *>("toolColor");
    auto *toolWidth = canvas->findChild<QDoubleSpinBox *>("toolStrokeWidth");
    check(toolProperties && toolProperties->isVisible() && toolColour && toolWidth,
          "drawing tool uses compact contextual properties");
    canvas->setColor(QColor("#e14c52"));
    toolWidth->setValue(37.5);
    sendKey(*toolWidth, QEvent::KeyPress, Qt::Key_Return);
    check(canvas->color() == QColor("#e14c52") && canvas->strokeWidth() == 37.5,
          "compact tool properties reach actual canvas defaults");
    const int freeItems = world->scene().value("items").toArray().size();
    drag(*canvas, start, start + QPointF(40, 20));
    check(world->scene().value("items").toArray().size() == freeItems + 1,
          "restoring unlocked field also restores canvas editing");
    const auto drawn = world->scene().value("items").toArray().last().toObject();
    check(drawn.value("color").toString() == "#e14c52" &&
              drawn.value("strokeWidth").toDouble(drawn.value("width").toDouble()) == 37.5,
          "new drawing uses chosen color and physical line thickness");
    auto *rectangle = toolButton(window, "rect");
    check(rectangle, "rectangle tool exists");
    rectangle->click();
    QApplication::processEvents();
    check(canvas->findChild<QPushButton *>("toolColor") &&
              !canvas->findChild<QDoubleSpinBox *>("toolStrokeWidth"),
          "compact shape properties contain only applicable controls");
    select->click();
    QApplication::processEvents();
    auto *hiddenProperties = canvas->findChild<QWidget *>("canvasProperties");
    check(!hiddenProperties || !hiddenProperties->isVisible(),
          "selection mode hides drawing-default properties");
    canvas->undo();
    check(world->scene().value("items").toArray().size() == freeItems,
          "canvas history remains usable after scene-control restoration");
    check(preset->toolTip().isEmpty(), "field selector has no oversized task-description tooltip");
    auto *startControl = window.findChild<QPushButton *>("simulationStart");
    auto *stopControl = window.findChild<QPushButton *>("simulationStop");
    check(startControl && stopControl && startControl->isVisible() && stopControl->isVisible(),
          "model start and stop are available on the lower left rail");
    for (auto *toolbar : window.findChildren<QToolBar *>())
        for (auto *nav : toolbar->actions())
            check(nav->text() != "2D" && nav->text() != "Блоки",
                  "toolbar has no duplicate workspace navigation");

    auto *newVariant = button(window, "Новый вариант");
    check(newVariant, "new variant button exists");
    for (const auto &kind : QStringList{"tasks", "competitions"}) {
        mode->setCurrentIndex(mode->findData(kind));
        QApplication::processEvents();
        const auto loaded = world->scene().value("fieldProfile").toObject().value("id").toString();
        const QString chosen = loaded == "mazeBeginner" ? "travelJunior" : "mazeBeginner";
        check(preset->findData(chosen) >= 0, "variant fixture exists in current mode");
        preset->setCurrentIndex(preset->findData(chosen));
        check(world->scene().value("fieldProfile").toObject().value("id").toString() != chosen,
              "variant button can be used after choosing a different not-yet-loaded field");
        int previous = 1;
        for (int i = 0; i < 3; ++i) {
            newVariant->click();
            QApplication::processEvents();
            const auto profile = world->scene().value("fieldProfile").toObject();
            check(preset->currentData().toString() == chosen && mode->currentData().toString() == kind &&
                      profile.value("id").toString() == chosen && profile.value("mode").toString() == kind,
                  "new variant preserves chosen field and mode across repeated requests");
            const int seed = profile.value("seed").toInt();
            check(seed > 0 && seed != previous, "new variant loads a different variant of the selected field");
            previous = seed;
        }
    }
    // Cancelling a running build may synchronously notify a monitor. That notification
    // must not restore the old scene's picker while a new field is being loaded.
    mode->setCurrentIndex(mode->findData("tasks"));
    preset->setCurrentIndex(preset->findData("travelJunior"));
    auto *builder = window.findChild<studio::BuildManager *>();
    if (builder) builder->setDeveloperCompilerOverride(true);
    check(builder, "application owns its build pipeline");
    builder->setRobotConfiguration(world->robotConfig(robotId));
    builder->setProjectAssets(temporary.path(), {});
    builder->build(temporary.filePath("main.cpp"), temporary.filePath("cancel-build"),
                   studio::BuildManager::Desktop);
    check(builder->busy(), "real local build starts before testing variant cancellation");
    bool notified = false;
    auto notice = QObject::connect(world, &studio::World::advanced, &window, [&] {
        if (!notified) {
            notified = true;
            world->setWear(world->scene().value("wear").toDouble());
        }
    });
    newVariant->click();
    QObject::disconnect(notice);
    check(notified, "stopping a busy build dispatches a scene-monitor notification");
    check(preset->currentData().toString() == "travelJunior" &&
              mode->currentData().toString() == "tasks" &&
              world->scene().value("fieldProfile").toObject().value("id").toString() == "travelJunior",
          "new variant preserves pending selection through stop-time notifications");
    check(waitFor([&] { return !builder->busy(); }, 5000),
          "cancelled compilation settles without leaving the application busy");

    // A copied .robomost file must remain a complete project after the original
    // source directory has gone, including local includes and binary resources.
    saveAction->trigger();
    const auto bundleSource = temporary.filePath("bundle-source"), delivery = temporary.filePath("delivery");
    check(QDir().mkpath(bundleSource + "/source") && QDir().mkpath(delivery),
          "bundle fixture directories created");
    const QByteArray classSource(
        "#include \"helper.h\"\nint main() { Counter value; Print(value.Get()); return 0; }\n");
    const QByteArray classHeader("#pragma once\nclass Counter { public: int Get() const { return 42; } };\n");
    const QByteArray binaryAsset = QByteArray::fromHex("0001ff8041420043");
    writeFile(bundleSource + "/source/main.cpp", classSource);
    writeFile(bundleSource + "/source/helper.h", classHeader);
    check(QDir().mkpath(bundleSource + "/assets"), "bundle binary asset directory created");
    writeFile(bundleSource + "/assets/data.bin", binaryAsset);
    auto bundleScene = studio::FieldLibrary::load("wide", 1, "polygons", &error);
    auto bundleRobots = bundleScene.value("robots").toArray();
    auto bundleRobot = bundleRobots.first().toObject();
    bundleRobot["motorNames"] = QJsonObject{{"B", "BUNDLE_LEFT"}};
    bundleRobot["sensorNames"] = QJsonObject{{"1", "BUNDLE_COLOR"}};
    bundleRobots[0] = bundleRobot;
    bundleScene["robots"] = bundleRobots;
    QJsonObject bundleManifest{
        {"format", "ev3-studio-project"},
        {"version", 1},
        {"language", "cpp"},
        {"entry", "source/main.cpp"},
        {"files", QJsonArray{"source/main.cpp"}},
        {"assets", QJsonArray{"assets/data.bin"}},
        {"programs", QJsonArray{QJsonObject{{"robot", 0}, {"file", "source/main.cpp"}}}},
        {"scene", bundleScene},
        {"mode", 0},
        {"preset", "wide"},
        {"variant", 0}};
    const auto bundlePath = delivery + "/Standalone.robomost";
    error.clear();
    check(studio::ProjectBundle::save(bundlePath, bundleManifest, bundleSource,
                                      {"source/main.cpp", "source/helper.h", "assets/data.bin"}, &error),
          "self-contained project fixture saved");
    check(QDir(bundleSource).removeRecursively(), "original bundle source directory removed");
    openIndependentFieldProject(bundlePath);
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto *bundleEditor = window.findChild<studio::CodeEditor *>();
    check(workspace->currentIndex() == 0 && bundleEditor &&
              bundleEditor->source().endsWith(QString::fromUtf8(classSource)),
          "copied bundle opens class-based C++ after source directory removal");
    check(bundleEditor->portAliases().contains("BUNDLE_LEFT") &&
              bundleEditor->portAliases().contains("BUNDLE_COLOR"),
          "bundle port aliases reach editor");
    const auto extractedEntry = bundleEditor->property("path").toString();
    QFile extractedHeader(QFileInfo(extractedEntry).absolutePath() + "/helper.h");
    check(extractedHeader.open(QIODevice::ReadOnly) && extractedHeader.readAll() == classHeader,
          "bundle restores locally included header beside source");
    bundleEditor->moveCursor(QTextCursor::End);
    bundleEditor->insertPlainText("// Saved from editor\n");
    saveAction->trigger();
    QJsonObject openedBundle;
    const auto inspect = temporary.filePath("inspect-bundle");
    error.clear();
    check(studio::ProjectBundle::open(bundlePath, inspect, &openedBundle, &error),
          "saved bundle can be opened independently");
    QFile storedSource(QDir(inspect).filePath(openedBundle.value("entry").toString()));
    check(storedSource.open(QIODevice::ReadOnly) && storedSource.readAll().contains("// Saved from editor"),
          "ordinary Save updates C++ inside the bundle");
    QFile storedHeader(QFileInfo(storedSource.fileName()).absolutePath() + "/helper.h");
    check(storedHeader.open(QIODevice::ReadOnly) && storedHeader.readAll() == classHeader,
          "ordinary Save recursively retains included headers");
    QFile storedAsset(QDir(inspect).filePath("assets/data.bin"));
    check(storedAsset.open(QIODevice::ReadOnly) && storedAsset.readAll() == binaryAsset,
          "binary project resource survives bundle open-edit-save");
    check(QDir(delivery).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty(),
          "opening and saving a bundle creates no adjacent project directory");

    // The common field keeps the current construction across all courses.
    // Legacy alternate banks remain passive project data: opening a rally
    // course must neither replace the current robot nor discard its saved bank.
    const auto banksSource = temporary.filePath("banks-source");
    check(QDir().mkpath(banksSource), "robot-bank fixture directory exists");
    const QByteArray normalSource("int main() { return 0; } // normal bank program\n");
    const QByteArray rallySource("int main() { return 0; } // rally bank program\n");
    writeFile(banksSource + "/normal.cpp", normalSource);
    writeFile(banksSource + "/rally.cpp", rallySource);
    auto normalRobot = bundleScene.value("robots").toArray().first().toObject();
    normalRobot["id"] = 1;
    normalRobot["profile"] = "fixture-normal";
    normalRobot["name"] = "Линейный помощник";
    normalRobot["bodyLength"] = 133;
    normalRobot["bodyWidth"] = 171;
    normalRobot["bodyOffsetX"] = -19;
    normalRobot["motorNames"] = QJsonObject{{"B", "NORMAL_DRIVE"}, {"A", "NORMAL_GRIP"}};
    normalRobot["motorTypes"] = QJsonObject{{"A", "medium"}, {"B", "large"}, {"C", "large"}, {"D", "none"}};
    normalRobot["motorDevices"] = QJsonArray{};
    normalRobot["sensorNames"] = QJsonObject{{"1", "NORMAL_EYE"}};
    normalRobot["sensors"] = QJsonArray{QJsonObject{{"port", 1}, {"type", "color"}, {"name", "NORMAL_EYE"},
                                                   {"x", 96}, {"y", -23}, {"angle", -7},
                                                   {"heightModules", 3}, {"direction", "down"}}};
    normalRobot["mechanism"] = QJsonObject{{"type", "gripper"}, {"port", "A"}, {"x", 91}, {"y", 5},
                                           {"angle", 12}, {"initialAngle", 11}, {"ratio", 1.4},
                                           {"width", 24}, {"maxOpening", 105}};
    auto rallyRobot = normalRobot;
    rallyRobot["profile"] = "ev3-rally";
    rallyRobot["name"] = "Раллийный помощник";
    rallyRobot["bodyLength"] = 311.6;
    rallyRobot["bodyWidth"] = 180;
    rallyRobot["bodyOffsetX"] = 0;
    rallyRobot["leftPort"] = "D";
    rallyRobot["rightPort"] = "A";
    rallyRobot["motorNames"] = QJsonObject{{"D", "RALLY_DRIVE"}, {"A", "RALLY_STEER"}, {"C", "RALLY_KICK"}};
    rallyRobot["motorTypes"] = QJsonObject{{"A", "medium"}, {"B", "none"}, {"C", "medium"}, {"D", "large"}};
    rallyRobot["sensorNames"] = QJsonObject{{"4", "RALLY_EYE"}};
    rallyRobot["sensors"] = QJsonArray{QJsonObject{{"port", 4}, {"type", "color"}, {"name", "RALLY_EYE"},
                                                  {"x", 166}, {"y", 24}, {"angle", 6},
                                                  {"heightModules", 5}, {"direction", "forward"}}};
    rallyRobot["drive"] = QJsonObject{{"type", "car"}, {"tractionPort", "D"}, {"steeringPort", "A"},
                                      {"wheelBase", 216}, {"frontTrack", 151.488}, {"rearTrack", 134.456},
                                      {"tractionRatio", .6}, {"steeringRatio", 1.3}, {"steeringLimit", 32},
                                      {"initialSteeringAngle", 5}, {"differential", true}};
    rallyRobot["mechanism"] = QJsonObject{{"type", "kicker"}, {"port", "C"}, {"x", 145}, {"y", -28},
                                          {"angle", -13}, {"initialAngle", -40}, {"ratio", 2.1},
                                          {"lengthPreset", "long"}};
    auto banksScene = bundleScene;
    banksScene["robots"] = QJsonArray{normalRobot};
    auto banksManifest = bundleManifest;
    banksManifest["entry"] = "normal.cpp";
    banksManifest["files"] = QJsonArray{"normal.cpp"};
    banksManifest["assets"] = QJsonArray{};
    banksManifest["scene"] = banksScene;
    banksManifest["programs"] = QJsonArray{QJsonObject{{"robot", 1}, {"file", "normal.cpp"}}};
    const QJsonObject normalBank{{"robots", QJsonArray{normalRobot}},
                                 {"programs", QJsonArray{QJsonObject{{"robot", 1}, {"file", "normal.cpp"}}}}};
    const QJsonObject rallyBank{{"robots", QJsonArray{rallyRobot}},
                                {"programs", QJsonArray{QJsonObject{{"robot", 1}, {"file", "rally.cpp"}}}}};
    banksManifest["robotBanks"] = QJsonObject{{"version", 1}, {"active", "normal"},
                                             {"normal", normalBank}, {"rally", rallyBank}};
    const auto banksPath = delivery + "/RobotBanks.robomost";
    check(studio::ProjectBundle::save(banksPath, banksManifest, banksSource,
                                      {"normal.cpp", "rally.cpp"}, &error),
          "two-bank project fixture saves with an inactive-only program file");
    check(QDir(banksSource).removeRecursively(), "robot-bank original sources are removed before opening");
    openIndependentFieldProject(banksPath);
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto verifyConstruction = [&](const QJsonObject &expected) {
        const auto actual = world->robotConfig(1);
        check(actual.value("id").toInt(-1) == 1 && world->scene().value("robots").toArray().size() == 1,
              "switching fields preserves a nonzero robot ID after the original first robot was deleted");
        check(actual.value("name") == expected.value("name") &&
                  actual.value("bodyLength") == expected.value("bodyLength") &&
                  actual.value("bodyWidth") == expected.value("bodyWidth") &&
                  actual.value("bodyOffsetX") == expected.value("bodyOffsetX"),
              "field switching preserves the current robot name and custom body dimensions");
        check(actual.value("motorNames") == expected.value("motorNames") &&
                  actual.value("sensorNames") == expected.value("sensorNames") &&
                  actual.value("motorTypes") == expected.value("motorTypes"),
              "field switching preserves the current motor types and both kinds of port alias");
        check(actual.value("mechanism") == expected.value("mechanism"),
              "field switching preserves the complete active mechanism configuration");
        const auto configured = expected.value("sensors").toArray().first().toObject();
        const auto actualSensor = sensor(actual, configured.value("port").toInt());
        check(actual.value("sensors").toArray().size() == 1 &&
                  actualSensor.value("type") == configured.value("type") &&
                  actualSensor.value("x") == configured.value("x") &&
                  actualSensor.value("y") == configured.value("y") &&
                  actualSensor.value("heightModules") == configured.value("heightModules") &&
                  actualSensor.value("direction") == configured.value("direction"),
              "field switching preserves the current sensor ports, mounting and height");
        const auto drive = expected.value("drive").toObject();
        for (auto it = drive.begin(); it != drive.end(); ++it)
            check(actual.value("drive").toObject().value(it.key()) == it.value(),
                  "the current construction retains steering, traction, differential and transmission settings");
    };
    auto loadBankField = [&](const QString &id, bool randomVariant) {
        mode->setCurrentIndex(mode->findData("tasks"));
        check(mode->currentData().toString() == "tasks" && preset->findData(id) >= 0,
              "robot-bank field is explicitly selected from the built-in task catalogue");
        preset->setCurrentIndex(preset->findData(id));
        auto *load = button(window, randomVariant ? "Новый вариант" : "Загрузить");
        check(load && load->isEnabled(), "a control is available to load the chosen field");
        load->click();
        QApplication::processEvents();
        const auto profile = world->scene().value("fieldProfile").toObject();
        check(profile.value("id").toString() == id,
              "the real field loader applies the requested course");
        const auto source = studio::FieldLibrary::load(id, profile.value("seed").toInt(), "tasks", &error)
                                .value("robots").toArray().first().toObject();
        const auto actual = world->robotConfig(1);
        check(actual.value("x") == source.value("x") && actual.value("y") == source.value("y") &&
                  actual.value("angle") == source.value("angle"),
              "remembered construction takes its start pose from the newly loaded field");
    };
    verifyConstruction(normalRobot);
    loadBankField("rallyCircle", false);
    verifyConstruction(normalRobot);
    // Change the current construction explicitly, as the Robot panel does.
    // Course selection itself is never an implicit robot/controller replacement.
    auto editedRobot = rallyRobot;
    const auto coursePose = world->robotConfig(1);
    for (const auto &key : {QString("x"), QString("y"), QString("angle")})
        editedRobot[key] = coursePose.value(key);
    editedRobot["name"] = "Робот после настройки";
    auto editedDrive = editedRobot.value("drive").toObject();
    editedDrive["steeringRatio"] = 1.75;
    editedRobot["drive"] = editedDrive;
    canvas->applyRobotConfiguration(1, editedRobot);
    QApplication::processEvents();
    check(world->robotConfig(1).value("name") == editedRobot.value("name") &&
              world->robotConfig(1).value("bodyLength") == editedRobot.value("bodyLength"),
          "explicit robot settings apply the edited construction before changing courses");
    verifyConstruction(editedRobot);
    loadBankField("rallyHard", true);
    verifyConstruction(editedRobot);
    loadBankField("wide", true);
    verifyConstruction(editedRobot);
    saveAction->trigger();
    QJsonObject savedBanks;
    const auto banksInspect = temporary.filePath("inspect-banks");
    check(studio::ProjectBundle::open(banksPath, banksInspect, &savedBanks, &error),
          "the saved normal-bank project can be inspected independently");
    const auto savedConfigurations = savedBanks.value("robotBanks").toObject();
    check(savedConfigurations.value("active").toString() == "normal" &&
              savedConfigurations.value("normal").toObject().value("robots").toArray().first()
                  .toObject().value("name") == editedRobot.value("name") &&
              savedConfigurations.value("rally").toObject().value("robots").toArray().first()
                  .toObject().value("name") == rallyRobot.value("name"),
          "Save retains the edited current construction and the passive alternate rally bank together");
    check(savedConfigurations.value("rally").toObject().value("robots").toArray().first().toObject() == rallyRobot,
          "the complete passive alternate bank retains dimensions, ports, sensors, drive and mechanism settings");
    for (const auto &name : {QString("normal"), QString("rally")}) {
        const auto assignments = savedConfigurations.value(name).toObject().value("programs").toArray();
        check(assignments.size() == 1 && assignments.first().toObject().value("robot").toInt(-1) == 1,
              "each bank retains its assignment to the nonzero robot ID");
        const auto path = assignments.first().toObject().value("file").toString();
        QFile program(QDir(banksInspect).filePath(path));
        check(!QFileInfo(path).isAbsolute() && program.open(QIODevice::ReadOnly) &&
                  program.readAll().contains(name == "normal" ? "normal bank program" : "rally bank program"),
              "both bank program paths are portable and their source bytes remain inside the bundle");
    }
    window.openProject(banksPath);
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    verifyConstruction(editedRobot);
    auto *reopenedBankEditor = window.findChild<studio::CodeEditor *>();
    check(reopenedBankEditor && reopenedBankEditor->toPlainText().contains("normal bank program"),
          "reopening the shared field restores its active program in the editor");
    reopenedBankEditor->moveCursor(QTextCursor::End);
    reopenedBankEditor->insertPlainText("// Active edit after reopening the shared field\n");
    loadBankField("rallyEight", 3);
    verifyConstruction(editedRobot);
    saveAction->trigger();
    QJsonObject savedAgain;
    const auto banksReinspect = temporary.filePath("inspect-banks-again");
    check(studio::ProjectBundle::open(banksPath, banksReinspect, &savedAgain, &error),
          "a shared project saves again after reopening its packaged participant sources");
    const auto savedAgainBanks = savedAgain.value("robotBanks").toObject();
    for (const auto &name : {QString("normal"), QString("rally")}) {
        const auto assignments = savedAgainBanks.value(name).toObject().value("programs").toArray();
        check(assignments.size() == 1, "repeated save retains one program assignment per robot bank");
        const auto path = assignments.first().toObject().value("file").toString();
        QFile program(QDir(banksReinspect).filePath(path));
        check(!QFileInfo(path).isAbsolute() && program.open(QIODevice::ReadOnly),
              "repeated save keeps both bank sources at valid portable paths");
        const auto bytes = program.readAll();
        check(name == "normal" ? bytes.contains("normal bank program") &&
                                     bytes.contains("Active edit after reopening the shared field")
                               : bytes == rallySource,
              "repeated save preserves the active source edit and the complete passive bank source");
    }
    check(savedAgainBanks.value("rally").toObject().value("robots").toArray().first().toObject() == rallyRobot,
          "repeated save preserves the complete passive robot construction");
    window.openProject(banksPath);
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    verifyConstruction(editedRobot);
    const auto liveAssignments = savedBanks.value("programs").toArray();
    check(liveAssignments.size() == 1 && liveAssignments.first().toObject().value("robot").toInt(-1) == 1,
          "the active runtime assignment also retains the nonzero robot ID");
    QMap<QString, QVariant> bankCompilerSettings;
    for (const auto &key : {"compiler/arm", "compiler/armC", "compiler/cmake", "compiler/ninja",
                            "compiler/armFlags", "compiler/armUseWsl", "compiler/advancedCustom"})
        bankCompilerSettings[key] = settings.value(key);
    const auto beforeBankInclude = qgetenv("INCLUDE");
    qputenv("INCLUDE", "EV3StudioOfflineTest");
    for (const auto &key : {"compiler/arm", "compiler/armC", "compiler/cmake", "compiler/ninja"})
        settings.setValue(key, fakeCmake);
    settings.setValue("compiler/armUseWsl", false);
    settings.setValue("compiler/armFlags", "");
    outputText->clear();
    // A trivial main also compiles directly to VM bytecode. Select the ARM
    // path for this test so we can inspect the exact selected source.
    settings.setValue("compiler/advancedCustom", true);
    QString bankBinary;
    bool bankBuildSucceeded = false;
    const auto bankBuildFinished = QObject::connect(setupBuilder, &studio::BuildManager::finished, &window,
        [&](bool success, const QString &executable, studio::BuildManager::Target target) {
            if (target == studio::BuildManager::Brick) {
                bankBuildSucceeded = success;
                bankBinary = executable;
            }
        });
    compileProgram->trigger();
    const bool bankDone = waitFor([&] { return !setupBuilder->busy(); }, 10000);
    check(bankDone &&
              outputText->toPlainText().contains("Проверка завершена") && bankBuildSucceeded &&
              !bankBinary.isEmpty(),
          "the reopened common-field robot can compile its assigned program for the nonzero robot ID");
    QObject::disconnect(bankBuildFinished);
    QFile bankWrapper(QDir(QFileInfo(bankBinary).absolutePath()).filePath("student_wrapper.cpp"));
    check(bankWrapper.open(QIODevice::ReadOnly), "the bank runtime compiler creates a student wrapper");
    const auto wrapperCode = bankWrapper.readAll();
    check(wrapperCode.contains("normal bank program") && !wrapperCode.contains("rally bank program"),
          "runtime compilation uses the active assignment rather than the passive alternate-bank program");
    for (auto it = bankCompilerSettings.cbegin(); it != bankCompilerSettings.cend(); ++it)
        if (it.value().isValid()) settings.setValue(it.key(), it.value()); else settings.remove(it.key());
    if (beforeBankInclude.isNull()) qunsetenv("INCLUDE"); else qputenv("INCLUDE", beforeBankInclude);
    loadBankField("wide", 1);
    verifyConstruction(editedRobot);
    saveAction->trigger();

    auto fieldManifest = bundleManifest;
    fieldManifest["language"] = "field";
    fieldManifest["entry"] = QString();
    fieldManifest["files"] = QJsonArray{};
    fieldManifest["programs"] = QJsonArray{};
    fieldManifest["assets"] = QJsonArray{};
    const auto fieldBundle = delivery + "/FieldOnly.robomost";
    const auto emptySource = temporary.filePath("empty-source");
    check(QDir().mkpath(emptySource), "field-only fixture source directory exists");
    error.clear();
    check(studio::ProjectBundle::save(fieldBundle, fieldManifest, emptySource, {}, &error),
          "field-only bundle saves without C++ source");
    openIndependentFieldProject(fieldBundle, false);
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    check(workspace->currentIndex() == 1 && window.findChildren<studio::CodeEditor *>().isEmpty(),
          "field-only bundle opens the 2D workspace without a phantom editor");
    check(workspace->isTabVisible(0) && workspace->isTabVisible(1) && workspace->isTabVisible(2) && workspace->tabText(2)=="3D",
          "an open field project keeps Code available for adding a program alongside 2D and 3D");
    saveAction->trigger();
    QJsonObject savedField;
    error.clear();
    check(
        studio::ProjectBundle::open(fieldBundle, temporary.filePath("inspect-field"), &savedField, &error) &&
            savedField.value("entry").toString().isEmpty() && savedField.value("files").toArray().isEmpty(),
        "field-only bundle saves without inventing a source file");
    check(QDir(delivery).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty(),
          "field-only bundle also needs no adjacent directory");
    if(personalStorageIsolated){
        mode->setCurrentIndex(mode->findData("tasks"));
        preset->setCurrentIndex(preset->findData("wide"));
        auto *loadPersonalSource=window.findChild<QPushButton*>("loadFieldPreset");
        auto *copyPersonal=window.findChild<QPushButton*>("copyToPersonal");
        auto *savePersonal=action(window, "Сохранить в мои полигоны");
        auto *newPersonalVariant=window.findChild<QPushButton*>("newFieldVariant");
        check(loadPersonalSource&&copyPersonal&&savePersonal&&newPersonalVariant,"field toolbar exposes copy, save and catalogue actions");
        loadPersonalSource->click();QApplication::processEvents();
        const auto builtinProfile=world->scene().value("fieldProfile").toObject();
        check(copyPersonal->isVisible()&&builtinProfile.value("id").toString()=="wide","a built-in task can be copied explicitly to personal fields");
        copyPersonal->click();QApplication::processEvents();
        const auto personalPath=preset->currentData().toString();
        check(mode->currentData()=="polygons"&&QFileInfo::exists(personalPath)&&studio::UserPaths::ownsField(personalPath),"copy switches to the owned personal XML file");
        check(studio::PersonalFields::all().size()==1&&preset->findData("wide")<0&&!copyPersonal->isVisible()&&!newPersonalVariant->isVisible(),"personal catalogue contains saved files without built-in or variant actions");
        check(world->scene().value("fieldProfile").toObject().value("sourceProfile").toObject().value("id")==builtinProfile.value("id")&&world->scene().value("training").toBool()&&!world->scene().value("fieldLocked").toBool(),"copied task retains its origin and becomes editable");
        world->setWear(61);savePersonal->trigger();QApplication::processEvents();
        QString personalError;const auto savedPersonal=studio::FieldLibrary::loadFile(personalPath,&personalError);
        check(!savedPersonal.isEmpty()&&savedPersonal.value("wear").toInt()==61&&studio::PersonalFields::all().size()==1&&preset->currentData().toString()==personalPath,"saving a personal field overwrites that file and retains catalogue identity");
        mode->setCurrentIndex(mode->findData("competitions"));QApplication::processEvents();
        check(preset->findData("wide")>=0&&copyPersonal->isVisible(),"competitions keep their separate built-in catalogue");
        mode->setCurrentIndex(mode->findData("polygons"));QApplication::processEvents();
        check(preset->findData(personalPath)>=0&&preset->findData("wide")<0,"returning to personal fields lists the saved copy only");
        preset->setCurrentIndex(preset->findData(personalPath));loadPersonalSource->click();QApplication::processEvents();
        check(world->scene().value("wear").toInt()==61&&world->scene().value("fieldProfile").toObject().value("id").toString().startsWith("user:"),"loading the saved copy restores its edited scene");
        captureScreens("myfields-copy");
        canvas->setTool("curvedWall");canvas->setStrokeWidth(38);canvas->setColor(QColor("#91633e"));
        const int beforeWall=world->scene().value("items").toArray().size();
        drag(*canvas,QPointF(canvas->width()*.38,canvas->height()*.35),QPointF(canvas->width()*.72,canvas->height()*.65));
        const int wallIndex=canvas->selectedItemIndex();
        check(world->scene().value("items").toArray().size()==beforeWall+1&&wallIndex>=0&&world->scene().value("items").toArray()[wallIndex].toObject().value("type")=="curvedWall","the actual drawing tool creates a solid cubic wall on a personal field");
        canvas->setTool("select");canvas->showSelectionProperties();QApplication::processEvents();
        auto *wallWidth=canvas->findChild<QDoubleSpinBox*>("objectStrokeWidth");
        check(wallWidth&&wallWidth->isVisible(),"curved wall selection exposes its physical thickness");
        wallWidth->setValue(54);sendKey(*wallWidth,QEvent::KeyPress,Qt::Key_Return);
        check(world->scene().value("items").toArray()[wallIndex].toObject().value("strokeWidth").toInt()==54,"curved wall property editing updates its saved solid geometry");
        captureScreens("curved-wall");
        const int mechanismRobot=world->scene().value("robots").toArray().first().toObject().value("id").toInt();
        canvas->setSelectedRobot(mechanismRobot);settingsPanel->setRobotId(mechanismRobot);robotPanel->setCurrentIndex(1);QApplication::processEvents();
        auto *construction = settingsPanel->findChild<QToolButton *>("robotConstructionToggle");
        check(construction, "robot construction settings are accessible");
        if (!construction->isChecked()) construction->click();
        QApplication::processEvents();
        auto *mechanismType=settingsPanel->findChild<QComboBox*>("robotMechanismType");
        auto *clawShape=settingsPanel->findChild<QComboBox*>("robotClawShape");
        auto *mechanismPort=settingsPanel->findChild<QComboBox*>("robotMechanismPort");
        auto *kickerLength=settingsPanel->findChild<QComboBox*>("robotKickerLength");
        auto *mechanismAngle=settingsPanel->findChild<QDoubleSpinBox*>("robotSetting_initialAngle");
        check(mechanismType&&clawShape&&mechanismPort&&kickerLength&&mechanismAngle,"native robot panel exposes static claws and kicker controls");
        mechanismType->setCurrentIndex(mechanismType->findData("fixed"));
        for(const auto &shape:QStringList{"small","large","narrow","straight"}){
            clawShape->setCurrentIndex(clawShape->findData(shape));QApplication::processEvents();
            const auto mechanism=world->robotConfig(mechanismRobot).value("mechanism").toObject();
            check(mechanism.value("type")=="fixed"&&mechanism.value("shape")==shape&&mechanism.value("artworkPreset")=="static-claw-v1","each pictured claw choice installs the corresponding fixed construction");
            for(auto *parent=clawShape->parentWidget();parent;parent=parent->parentWidget())if(auto *scroll=qobject_cast<QScrollArea*>(parent))scroll->ensureWidgetVisible(clawShape);
            captureScreens("claw-"+shape+"-settings");
        }
        mechanismPort->setCurrentIndex(mechanismPort->findData("A"));
        mechanismType->setCurrentIndex(mechanismType->findData("kicker"));
        for(const auto &length:QStringList{"short","medium","long","extraLong"}){
            kickerLength->setCurrentIndex(kickerLength->findData(length));QApplication::processEvents();
            check(world->robotConfig(mechanismRobot).value("mechanism").toObject().value("lengthPreset")==length,"each kicker length updates the mechanism construction");
        }
        kickerLength->setCurrentIndex(kickerLength->findData("long"));mechanismAngle->setValue(25);sendKey(*mechanismAngle,QEvent::KeyPress,Qt::Key_Return);
        check(world->robotConfig(mechanismRobot).value("mechanism").toObject().value("initialAngle").toInt()==25,"kicker initial angle uses the native robot setting");
        for(auto *parent=kickerLength->parentWidget();parent;parent=parent->parentWidget())if(auto *scroll=qobject_cast<QScrollArea*>(parent))scroll->ensureWidgetVisible(kickerLength);
        captureScreens("kicker-settings");
        savePersonal->trigger();QApplication::processEvents();
        const auto geometrySaved=studio::FieldLibrary::loadFile(personalPath,&personalError);
        check(geometrySaved["items"].toArray().at(wallIndex).toObject()["strokeWidth"].toInt() == 54 &&
                  geometrySaved["robots"].toArray().isEmpty() && !geometrySaved["robotStarts"].toArray().isEmpty(),
              "personal XML stores the curved wall and start poses independently of constructions");
        const auto mechanism = world->robotConfig(mechanismRobot)["mechanism"].toObject();
        check(mechanism["type"] == "kicker" && mechanism["initialAngle"].toInt() == 25,
              "saving the personal field retains the active robot mechanism");
        saveAction->trigger();
        QJsonObject withMechanism;
        check(studio::ProjectBundle::open(fieldBundle, temporary.filePath("inspect-mechanism"),
                                          &withMechanism, &error) &&
                  withMechanism["scene"].toObject()["robots"].toArray().first().toObject()["mechanism"] == mechanism,
              "the complete project retains the selected mechanism after saving the separate field");
    }
    auto *lightTheme = window.findChild<QAction *>("themeLight");
    auto *darkTheme = window.findChild<QAction *>("themeDark");
    check(lightTheme && darkTheme, "settings expose both application themes");
    for (bool light : {true, false, true}) {
        (light ? lightTheme : darkTheme)->trigger();
        QApplication::processEvents();
        check(studio::Theme::isLight() == light &&
                  QSettings().value("ui/theme").toString() == (light ? "light" : "dark"),
              "theme selection changes live palette and persists preference");
        check((window.palette().color(QPalette::Window).lightness() > 128) == light,
              "whole application window uses the selected theme palette");
        check((canvas->palette().color(QPalette::Window).lightness() > 128) == light,
              "canvas chrome receives the application palette");
        for (auto *edit : window.findChildren<studio::CodeEditor *>())
            check(edit->isLightTheme() == light, "open code editors follow theme changes");
    }
    darkTheme->trigger();
    const auto zmSource=temporary.filePath("zm-editor-source");
    check(QDir().mkpath(zmSource),"ZM editor screenshot fixture directory exists");
    writeFile(zmSource+"/smart_eye.py","import rcu\nimport sensor\n\n# Умный глаз: подсветка красным цветом\nsensor.SetSmartEyeMode(1, 1, 0xFF0000)\nrcu.SetDisplayString(1, 'RoboMost')\n");
    auto zmScene=studio::World::defaultScene("empty");zmScene["robots"]=QJsonArray{studio::ZMRobotData::defaults("E6","e6-standard",0)};
    const QJsonObject zmManifest{{"format","ev3-studio-project"},{"version",2},{"platform","zmrobo"},{"controller","E6"},{"activeRobot",0},{"language","python"},{"entry","smart_eye.py"},{"files",QJsonArray{"smart_eye.py"}},{"assets",QJsonArray{}},{"programs",QJsonArray{QJsonObject{{"robot",0},{"file","smart_eye.py"},{"kind","python"}}}},{"scene",zmScene},{"mode",0},{"preset",""}};
    const auto zmBundle=delivery+"/SmartEye.robomost";
    check(studio::ProjectBundle::save(zmBundle,zmManifest,zmSource,{"smart_eye.py"},&error),"ZM Python fixture saves through the actual project container");
    openIndependentFieldProject(zmBundle);QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    auto *zmEditor=window.findChild<studio::CodeEditor*>();
    check(zmEditor&&zmEditor->language()=="python"&&zmEditor->source().contains("sensor.SetSmartEyeMode")&&workspace->currentIndex()==0,"ZM project opens the Python text editor with its own program");
    check(commandDock->windowTitle().contains("ZMROBO")&&commandTree->topLevelItemCount()>1&&commandTree->topLevelItem(0)->text(0)=="Избранное","ZM editor identifies its controller and puts favorites first");
    for(int row=0;row<commandTree->topLevelItemCount();++row)check(!commandTree->topLevelItem(row)->isExpanded(),"a newly selected controller starts with every command category collapsed");
    auto *preferences=window.findChild<QAction*>("applicationSettings");
    check(preferences,"the application exposes a shared settings action");
    auto setCommandColours=[&](bool coloured){
        bool inspected=false;
        QTimer::singleShot(0,&window,[&]{
            auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            check(dialog&&dialog->objectName()=="applicationSettingsDialog","settings opens the actual preferences modal");
            auto *choice=dialog->findChild<QCheckBox*>("colouredCommands");
            auto *buttons=dialog->findChild<QDialogButtonBox*>();
            auto *folder=dialog->findChild<QLineEdit*>("programSaveDirectory");
            check(choice&&buttons&&folder&&folder->isReadOnly(),"preferences exposes command colour and the current program directory");
            choice->setChecked(coloured);captureDialog(dialog,"settings");inspected=true;buttons->button(QDialogButtonBox::Save)->click();
        });
        preferences->trigger();QApplication::processEvents();
        check(inspected&&QSettings().value("commands/coloured").toBool()==coloured&&studio::CommandBrowser::coloured()==coloured,"accepting preferences changes and persists command colour mode");
        int commandCount=0;bool hasCategoryColour=false;
        for(QTreeWidgetItemIterator it(commandTree);*it;++it){
            auto *item=*it;if(item->data(0,Qt::UserRole).toString().isEmpty())continue;++commandCount;
            const auto color=item->foreground(0).color();
            if(!coloured)check(color==QApplication::palette().color(QPalette::Text),"monochrome preference recolours every visible command immediately");
            else hasCategoryColour|=color!=QApplication::palette().color(QPalette::Text);
        }
        check(commandCount>0&&(!coloured||hasCategoryColour),"restored colour preference uses semantic category colours");
    };
    setCommandColours(false);captureScreens("zm-editor-monochrome");setCommandColours(true);
    captureScreens("zm-editor");
    QJsonObject helpCommand;
    for(QTreeWidgetItemIterator it(commandTree);*it;++it)if((*it)->data(0,Qt::UserRole).toString()=="zm:sensor.SetSmartEyeMode")helpCommand=(*it)->data(0,Qt::UserRole+2).toJsonObject();
    check(!helpCommand.isEmpty(),"the native command tree retains SmartEye help metadata");
    const auto editorText=zmEditor->source();
    studio::CommandBrowser::showHelp(&window,studio::CommandBrowser::title(helpCommand),[helpCommand]{return studio::CommandBrowser::helpHtml(helpCommand);});QApplication::processEvents();
    auto *helpDock=window.findChild<QDockWidget*>("commandHelpDock");auto *helpView=window.findChild<QTextBrowser*>("commandHelpBrowser");
    check(helpDock&&helpView&&helpDock->isVisible()&&!QApplication::activeModalWidget()&&zmEditor->source()==editorText&&!zmEditor->isReadOnly(),"command information opens beside the live editor without a modal or source change");
    const auto helpText=helpView->toPlainText(),helpDark=helpView->toHtml();
    lightTheme->trigger();QApplication::processEvents();
    check(helpDock->isVisible()&&helpView->toPlainText()==helpText&&helpView->toHtml()!=helpDark,"switching the application theme refreshes the open command help in place");
    captureScreens("zm-command-help");
    helpDock->close();darkTheme->trigger();QApplication::processEvents();
    check(!helpDock->isVisible()&&!helpDock->property("helpRequested").toBool(),"closing command help remains respected after a theme change");
    check(zmEditor->source()==editorText,"preferences, screenshots and help theme checks preserve the Python source");
    // Finish the inspection fixture through the normal Save action before
    // exercising close-project navigation and its clean-home contract.
    saveAction->trigger();QApplication::processEvents();
    check(!zmEditor->isModified(),"the final inspected project is saved before closing it");
    auto *closeProject = action(window, "Закрыть проект");
    check(closeProject, "project menu can return to the home screen");
    const auto sharedBeforeHome = world->scene();
    closeProject->trigger();
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    bool visibleEditor = false;
    for (auto *edit : window.findChildren<studio::CodeEditor *>()) visibleEditor |= edit->isVisible();
    check(window.windowTitle()=="RoboMost"&&!window.menuBar()->isVisible()&&!window.statusBar()->isVisible()&&
              !visibleEditor,
          "closing the project hides its editor context and workspace menus");
    check(world->scene() == sharedBeforeHome,
          "closing the program preserves the common field and its configured robots");
    for(auto *dock:window.findChildren<QDockWidget*>())check(!dock->isVisible(),"home hides every project dock after close");
    auto *emptyField = window.findChild<QPushButton *>("homeCreateField");
    check(emptyField&&emptyField->isVisible(),"closed project returns to the compact Open 2D action");
    emptyField->click();
    QApplication::processEvents();
    check(world->scene()==sharedBeforeHome&&workspace->currentIndex()==1&&workspace->isTabVisible(1),
          "Open 2D from home returns to the same field and existing robots");
    const auto internalTestData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (internalTestData.contains(QCoreApplication::applicationName()))
        QDir(internalTestData).removeRecursively();
#ifdef Q_OS_UNIX
    if(previousConfigHome.isNull())qunsetenv("XDG_CONFIG_HOME");else qputenv("XDG_CONFIG_HOME",previousConfigHome);
#endif

    qInfo() << checks << "application UI checks passed";
    return 0;
}
