#include "LocalAccount.h"
#include "../ui/KeyboardShortcuts.h"
#if (defined(__APPLE__) || defined(__linux__)) && !defined(ROBOMOST_BUILD_UPDATE_TESTS)
#include "../update/UnixClient.h"
#else
#include "../update/Client.h"
#endif
#include "../update/Update.h"
#include "NativeCheck.h"
#include "ApplicationPaths.h"
#include <QPainter>
#include "../device/NXTSetupDialog.h"
#include "MainWindow.h"
#include "Localization.h"
#include "InstalledComponents.h"
#include "EV3VisualCode.h"
#include "E6CProgram.h"
#include "InstalledComponents.h"
#include "arduino/CircuitWorkspace.h"
#include "arduino/ArduinoReference.h"
#include "arduino/UnoRobotWiring.h"
#include "arduino/SchematicWorkspace.h"
#include "../sim/UnoRobotGeometry.h"
#include "ProjectResources.h"
#include "ProjectBundle.h"
#include "RoboCodeImport.h"
#include "PersonalFields.h"
#include "UserPaths.h"
#include "PortDeclarations.h"
#include "ProgramPortNames.h"
#include "ProgramDevices.h"
#include "PythonPortDeclarations.h"
#include "ControllerProfile.h"
#include "NXCCompiler.h"
#include "EV3BasicCompiler.h"
#include "EV3PythonCompiler.h"
#include "../device/SensorCatalog.h"
#include "../ui/DesktopSound.h"
#include "SimulationServer.h"
#include "Simulation3DPage.h"
#include "RoboFormaWorkspace.h"
#include "RoboFormaStore.h"
#include "PythonRunner.h"
#include "../device/ZMROBOConnection.h"
#include "../device/SpikeConnection.h"
#include "../sim/ZMRobotData.h"
#include "../sim/PlanarSimulationTiming.h"
#include "../editor/CodeEditor.h"
#include "../device/EV3Connection.h"
#include "../sim/World.h"
#include "../sim/Canvas.h"
#include "../ui/GraphWidget.h"
#include "../ui/PortsDialog.h"
#include "../ui/BrickWidget.h"
#include "../ui/Theme.h"
#include "../ui/PresentationViewer.h"
#include "../ui/WelcomeWidgets.h"
#include "../ui/SensorProperties.h"
#include "../ui/CommandFavorites.h"
#include "../ui/CommandBrowser.h"
#include "../ui/FeedbackDialog.h"
#include "../ui/RobotSettingsPanel.h"
#include "../ui/MemoryGrid.h"
#include "../ui/ControllerConsole.h"
#include "../blocks/BlocksEditor.h"
#include "../editor/CommandCatalog.h"
#include "../sim/FieldLibrary.h"
#include "../sim/LegoModelData.h"
#include "../sim/TaskEditor.h"
#include <QtWidgets>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSaveFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QDesktopServices>
#include <QUrl>
#include <QScreen>
#include <QStyleHints>
#include <cmath>
#include <tuple>
#include <QRandomGenerator>

namespace studio {

static const char *starter = R"CPP(int main()
{
    return 0;
}
)CPP";

static bool portableProject(const QString &path) {
    return path.endsWith(".robomost", Qt::CaseInsensitive);
}

static QString sourcePathIdentity(const QString &path) {
    if (path.isEmpty()) return {};
    const QFileInfo file(path);
    auto key = file.canonicalFilePath();
    if (key.isEmpty()) key = file.absoluteFilePath();
#ifdef Q_OS_WIN
    key = key.toCaseFolded();
#endif
    return key;
}

static QStringList recentProjectPaths() {
    static const QStringList supported{"robomost", "rmcircuit", "rmschematic"};
    const QSettings settings;
    const auto controllers = settings.value("projects/recentControllers").toMap();
    QStringList projects;
    for (const auto &path : settings.value("projects/recent").toStringList()) {
        const QFileInfo file(path);
        if (!file.isFile() || (!supported.contains(file.suffix().toLower()) &&
                              controllers.value(file.absoluteFilePath()).toString() != "ARDUINO")) continue;
        projects.append(path);
        if (projects.size() == 6) break;
    }
    return projects;
}

struct RecentProjectPresentation {
    QString icon;
    QString type;
};

static RecentProjectPresentation recentProjectPresentation(const QFileInfo &info, const QVariantMap &cachedControllers) {
    const auto suffix = info.suffix().toLower();
    if (suffix == "rmschematic")
        return {"schematic", Localization::text("Принципиальная электросхема")};
    if (suffix == "rmcircuit" || cachedControllers.value(info.absoluteFilePath()).toString() == "ARDUINO")
        return {"arduino", Localization::text("Схема Arduino")};

    QStringList controllers;
    // The welcome screen only reads plain manifests. Portable bundles already
    // have controller metadata from their last successful open or save.
    QFile file(info.absoluteFilePath());
    if (file.open(QIODevice::ReadOnly) && file.size() <= 8 * 1024 * 1024 && !ProjectBundle::isBundle(file.fileName())) {
        const auto manifest = QJsonDocument::fromJson(file.readAll()).object();
        const auto format = manifest.value("format").toString();
        if (format == "robomost-folder-project" || format == "ev3-studio-project") {
            const auto scene = manifest.value("scene3D").toObject();
            const auto options = scene.value("options").toObject();
            if (options.value("aqua").toObject().value("active").toBool() ||
                scene.value("aqua").toObject().value("active").toBool())
                return {"water", Localization::text("Водный проект")};
            controllers.append(manifest.value("controller").toString());
            for (const auto &robot : manifest.value("scene").toObject().value("robots").toArray())
                controllers.append(robot.toObject().value("controller").toString());
            controllers.removeAll(QString());
            if (controllers.isEmpty()) controllers.append(options.value("controller").toString());
        }
    }
    controllers.removeAll(QString());
    if (controllers.isEmpty())
        controllers = cachedControllers.value(info.absoluteFilePath()).toString().split('/', Qt::SkipEmptyParts);

    static const QStringList lego{"EV3", "NXT", "SPIKE"};
    static const QStringList zmrobo{"E6", "M6", "E7"};
    QString icon;
    QStringList labels;
    for (const auto &entry : controllers) {
        const auto id = entry.trimmed().toUpper();
        QString label;
        auto iconName = id.toLower();
        if (lego.contains(id)) label = "LEGO " + id;
        else if (zmrobo.contains(id)) label = "ZMROBO " + id;
        else if (VexIQ::isController(id)) label = id=="IQ1" ? QStringLiteral("VEX IQ 1") : QStringLiteral("VEX IQ 2");
        else if (id == "UNO" || id == "ARDUINO") {
            label = id == "UNO" ? QStringLiteral("Arduino Uno") : QStringLiteral("Arduino");
            iconName = "arduino";
        }
        if (label.isEmpty() || labels.contains(label)) continue;
        if (icon.isEmpty()) icon = iconName;
        labels.append(label);
    }
    return {icon, labels.join(" / ")};
}

static QMessageBox::StandardButton askSave(QWidget *parent, const QString &title, const QString &text) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, parent);
    box.button(QMessageBox::Save)->setText(studio::Localization::text("Сохранить"));
    box.button(QMessageBox::Discard)->setText(studio::Localization::text("Не сохранять"));
    box.button(QMessageBox::Cancel)->setText(studio::Localization::text("Отмена"));
    box.setDefaultButton(QMessageBox::Save);
    return static_cast<QMessageBox::StandardButton>(box.exec());
}
QString MainWindow::projectWorkspace() {
    const auto base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/workspaces";
    const auto folder = base + "/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDir().mkpath(folder);
    return folder;
}

static QPushButton *button(const QString &text, QLayout *l, std::function<void()> fn) {
    auto *b = new QPushButton(studio::Localization::displayText(text));
    l->addWidget(b);
    QObject::connect(b, &QPushButton::clicked, b, std::move(fn));
    return b;
}


static QJsonObject studioScene(QJsonObject scene, bool bare = false) {
    QJsonArray robots;
    for (auto value : scene.value("robots").toArray()) {
        auto r = value.toObject();
        if (ZMRobotData::isZM(r)) { robots.append(ZMRobotData::normalize(r)); continue; }
        if (!r.contains("platform")) r["platform"] = "ev3";
        if (!r.contains("controller")) r["controller"] = "EV3";
        if (r["controller"] == "EV3" && !r.contains("profile")) {
            r["profile"] = "ev3-five-minute";
            r["bodyOffsetX"] = -.252 * r.value("bodyLength").toDouble(160);
        }
        if (r["controller"] == "EV3" && r.value("profile").toString() == "ev3-five-minute" &&
            qFuzzyCompare(r.value("bodyLength").toDouble(160), 160.) &&
            qFuzzyCompare(r.value("bodyWidth").toDouble(120), 120.)) {
            r["bodyLength"] = 124.; r["bodyWidth"] = 164.;
            r["bodyOffsetX"] = -.252 * 124.;
        }
        if (bare) {
            r["sensors"] = QJsonArray{};
            const double track = r.value("track").toDouble(120);
            r["motorTypes"] = QJsonObject{{"A", "none"}, {"B", "large"}, {"C", "large"}, {"D", "none"}};
            r["motorDevices"] = QJsonArray{QJsonObject{{"port", "B"},
                                                       {"type", "large"},
                                                       {"role", "left"},
                                                       {"x", 0},
                                                       {"y", -track / 2 - 38},
                                                       {"angle", 0}},
                                           QJsonObject{{"port", "C"},
                                                       {"type", "large"},
                                                       {"role", "right"},
                                                       {"x", 0},
                                                       {"y", track / 2 + 38},
                                                       {"angle", 0}}};
        }
        robots.append(r);
    }
    scene["robots"] = robots;
    return scene;
}

QJsonObject MainWindow::rallyRobot(const QJsonObject &pose) {
    auto robot = pose;
    robot["profile"] = "ev3-rally";
    robot["name"] = "EV3 · Ралли";
    robot["bodyLength"] = 311.6;
    robot["bodyWidth"] = 180.;
    robot["bodyOffsetX"] = 0.;
    robot["wheelDiameter"] = 56.;
    robot["track"] = 134.456;
    robot["leftPort"] = "B";
    robot["rightPort"] = "A";
    robot["drive"] = LegoModelData::rallyDriveDefaults();
    robot["motorTypes"] = QJsonObject{{"A", "large"}, {"B", "large"}, {"C", "none"}, {"D", "none"}};
    robot["motorNames"] = QJsonObject{};
    robot["motorReverse"] = QJsonObject{};
    robot["motorDevices"] = QJsonArray{QJsonObject{{"port", "A"}, {"type", "large"}, {"role", "right"}},
                                          QJsonObject{{"port", "B"}, {"type", "large"}, {"role", "left"}}};
    robot["sensorNames"] = QJsonObject{};
    QJsonObject profiles;
    int index = 0;
    // Cable assignments are editable. The mounts themselves come from the .io.
    const int ports[] = {3, 4, 1, 2};
    for (const auto &value : LegoModelData::rallySensorPlacements()) {
        auto sensor = value.toObject();
        sensor["port"] = ports[index++];
        profiles[QString::number(sensor.value("port").toInt())] = sensor;
    }
    robot["sensorPortProfiles"] = profiles;
    robot.remove("mechanism");
    return robot;
}

static QIcon drawingIcon(const QString &tool) {
    QPixmap pix(28, 28);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Theme::isLight() ? QColor("#174B42") : QColor("#b7cadf"), 2.4, Qt::SolidLine, Qt::RoundCap));
    if (tool == "programStart") {
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::isLight() ? QColor("#13734b") : QColor("#6ce2aa"));
        p.drawPolygon(QPolygonF() << QPointF(6, 3) << QPointF(24, 14) << QPointF(6, 25));
    } else if (tool == "programStop") {
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::isLight() ? QColor("#38566a") : QColor("#c2d2e2"));
        p.drawRoundedRect(QRectF(5, 5, 18, 18), 2, 2);
    } else if (tool == "programUpload") {
        p.setPen(QPen(Theme::isLight() ? QColor("#0d634f") : QColor("#86dfc3"), 2.6,
                      Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(14, 4, 14, 17);
        p.drawPolyline(QPolygonF() << QPointF(8, 10) << QPointF(14, 4) << QPointF(20, 10));
        p.drawPolyline(QPolygonF() << QPointF(4, 17) << QPointF(4, 24) << QPointF(24, 24) << QPointF(24, 17));
    } else if (tool == "minimap") {
        p.drawRoundedRect(QRectF(4, 3, 20, 22), 2, 2);
        p.drawLine(8, 8, 19, 8);
        p.drawLine(8, 14, 17, 14);
        p.drawLine(8, 20, 20, 20);
    } else if (tool == "select") {
        p.setBrush(Theme::isLight() ? QColor("#174B42") : QColor("#b7cadf"));
        QPolygonF polygon;
        polygon << QPointF(7, 4) << QPointF(22, 16) << QPointF(15, 17) << QPointF(11, 24);
        p.drawPolygon(polygon);
    } else if (tool == "line" || tool == "wall") {
        p.setPen(QPen(QColor(tool == "wall" ? (Theme::isLight() ? "#915624" : "#dba77c") : (Theme::isLight() ? "#365370" : "#b7cadf")), tool == "wall" ? 7 : 3));
        p.drawLine(5, 23, 23, 5);
    } else if (tool == "undo" || tool == "redo") {
        if (tool == "redo") { p.translate(28, 0); p.scale(-1, 1); }
        QPainterPath path;
        path.moveTo(7, 9); path.cubicTo(26, 3, 29, 24, 12, 24);
        p.setPen(QPen(Theme::isLight() ? QColor("#174B42") : QColor("#b7cadf"), 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
        p.drawLine(7, 9, 13, 3); p.drawLine(7, 9, 14, 13);
    } else if (tool == "curve" || tool == "curvedWall") {
        if (tool == "curvedWall") p.setPen(QPen(QColor(Theme::isLight() ? "#915624" : "#dba77c"), 6, Qt::SolidLine, Qt::RoundCap));
        QPainterPath path;
        path.moveTo(4, 23);
        path.cubicTo(23, 24, 3, 4, 24, 5);
        p.drawPath(path);
    } else if (tool == "can") {
        QLinearGradient metal(6, 0, 23, 0);
        metal.setColorAt(0, QColor("#a74349"));
        metal.setColorAt(.35, QColor("#f59496"));
        metal.setColorAt(1, QColor("#bc4b53"));
        p.setPen(QPen(QColor("#80333a"), 1.1));
        p.setBrush(metal);
        p.drawRoundedRect(QRectF(6, 7, 17, 16), 2, 2);
        p.drawEllipse(QRectF(6, 19, 17, 6));
        p.setBrush(QColor("#ebc9cc"));
        p.drawEllipse(QRectF(6, 4, 17, 6));
        p.setPen(QPen(QColor("#8f7478"), 1));
        p.drawEllipse(QRectF(12, 5.8, 5, 2.2));
    } else if (tool == "ball") {
        QRadialGradient glow(11, 9, 16);
        glow.setColorAt(0, QColor("#f5ffd0"));
        glow.setColorAt(.4, QColor("#bfdb67"));
        glow.setColorAt(1, QColor("#608a25"));
        p.setPen(QPen(QColor("#547b22"), 1.1));
        p.setBrush(glow);
        p.drawEllipse(QRectF(4, 4, 21, 21));
        p.setPen(QPen(QColor("#f3fbd9"), 1.3));
        p.drawArc(QRectF(6, 6, 17, 17), 125*16, 145*16);
    } else if (tool == "circle" || tool == "zoneEllipse") {
        if (tool.startsWith("zone"))
            p.setPen(QPen(QColor("#61c9a4"), 2, Qt::DashLine));
        p.drawEllipse(QRectF(4, 7, 21, 15));
    } else {
        if (tool == "zone")
            p.setPen(QPen(QColor("#61c9a4"), 2, Qt::DashLine));
        p.drawRect(QRectF(4, 6, 21, 17));
    }
    return QIcon(pix);
}

static QIcon simulationControlIcon(const QString &control, const QColor &ink) {
    QPixmap pixels(48, 48);
    pixels.setDevicePixelRatio(2);
    pixels.fill(Qt::transparent);
    QPainter painter(&pixels);
    painter.setRenderHint(QPainter::Antialiasing);
    if (control == "simulationStart") {
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawPolygon(QPolygonF() << QPointF(7, 4) << QPointF(21, 12) << QPointF(7, 20));
    } else if (control == "simulationStop") {
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawRoundedRect(QRectF(5, 5, 14, 14), 1, 1);
    } else if (control == "simulationGraphs") {
        painter.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(QPolygonF() << QPointF(4, 4) << QPointF(4, 20) << QPointF(21, 20));
        painter.drawPolyline(QPolygonF() << QPointF(7, 15) << QPointF(11, 10)
                                        << QPointF(15, 13) << QPointF(21, 6));
    } else {
        QPainterPath flag;
        flag.moveTo(5, 21);
        flag.lineTo(5, 3);
        flag.moveTo(5, 4);
        flag.lineTo(19, 4);
        flag.lineTo(15, 8);
        flag.lineTo(19, 12);
        flag.lineTo(5, 12);
        flag.moveTo(9, 18);
        flag.lineTo(19, 18);
        flag.moveTo(16, 15);
        flag.lineTo(19, 18);
        flag.lineTo(16, 21);
        painter.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(flag);
    }
    painter.end();
    QPixmap disabled(pixels.size());
    disabled.setDevicePixelRatio(pixels.devicePixelRatio());
    disabled.fill(Qt::transparent);
    painter.begin(&disabled);
    painter.setOpacity(.4);
    painter.drawPixmap(0, 0, pixels);
    painter.end();
    QIcon icon(pixels);
    icon.addPixmap(disabled, QIcon::Disabled);
    return icon;
}

static void styleSimulationControls(QWidget *controls) {
    const bool light = Theme::isLight();
    const bool blue = Theme::isBlue();
    const auto accent = Theme::accent();
    const auto accentHover = light ? (blue ? "#216e9e" : "#205e53") : (blue ? "#9dd7fb" : "#d5f498");
    const QColor surface = light ? QColor(255, 255, 255, 240) : QColor(48, 48, 54, 217);
    const QColor border(light ? "#bbc7d1" : "#54545e");
    const auto cssColor = [](const QColor &color, double opacity = 1) {
        return QStringLiteral("rgba(%1,%2,%3,%4)")
            .arg(color.red()).arg(color.green()).arg(color.blue()).arg(qRound(color.alpha() * opacity));
    };
    controls->setStyleSheet(QStringLiteral(R"CSS(
QPushButton {
    background: %1;
    border: 1px solid %2;
    border-radius: 5px;
    padding: 0;
}
QPushButton:hover { background: %3; }
QPushButton#simulationStart { background: %4; border-color: %4; }
QPushButton#simulationStart:hover { background: %5; }
QPushButton:focus { border-color: %4; }
QPushButton:disabled { background: %6; border-color: %7; }
QPushButton#simulationStart:disabled { background: %8; border-color: %8; }
)CSS").arg(cssColor(surface), border.name(), light ? "#e0eaf0" : "#3b3b45", accent.name(), accentHover,
           cssColor(surface, .4), cssColor(border, .4), cssColor(accent, .4)));
    for (auto *control : controls->findChildren<QPushButton *>()) {
        const auto ink = control->objectName() == "simulationStart"
            ? (light ? "#ffffff" : (blue ? "#122c3e" : "#1b1b1f"))
            : (light ? "#172b37" : "#ececf0");
        control->setIcon(simulationControlIcon(control->objectName(), QColor(ink)));
    }
}

MainWindow::MainWindow(QWidget *p, bool autoGuidedTours)
    : QMainWindow(p), m_world(new World(this)), m_canvas(new Canvas(m_world)),
      m_builder(new BuildManager(this)), m_server(new SimulationServer(m_world, this)),
      m_device(new EV3Connection(this)), m_python(new PythonRunner(m_world, this)),
      m_zmDevice(new ZMROBOConnection(this)), m_autoGuidedTours(autoGuidedTours) {
    setWindowTitle("RoboMost");
    setWindowIcon(QIcon(":/icons/robomost.ico"));
    resize(1460, 940);
    setMinimumSize(560, 350);
    applyTheme();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (Theme::mode() == Theme::Mode::System && Theme::systemIsLight() != Theme::isLight())
            applyTheme();
    }, Qt::QueuedConnection);
#endif
    m_stack = new QStackedWidget;
    setCentralWidget(m_stack);
    auto *navigation = new QToolBar(this);
    navigation->setObjectName("workspaceNavigation");
    navigation->setMovable(false);
    navigation->setFloatable(false);
    navigation->setContextMenuPolicy(Qt::PreventContextMenu);
    auto *homeButton = new QPushButton(studio::Localization::text("На главную"), navigation);
    homeButton->setObjectName("workspaceHomeButton");
    navigation->addWidget(homeButton);
    const auto projectButton = [this, navigation](const QString &label, const char *name, void (MainWindow::*action)()) {
        auto *control = new QPushButton(Localization::displayText(label), navigation);
        control->setObjectName(name);
        control->setMinimumHeight(32);
        connect(control, &QPushButton::clicked, this, action);
        return navigation->addWidget(control);
    };
    projectButton("Создать проект…", "workspaceNewProject", &MainWindow::newProject);
    projectButton("Открыть проект…", "workspaceOpenProject", &MainWindow::openProjectDialog);
    m_openProgramNavigation = projectButton("Открыть программу…", "workspaceOpenProgram",
                                            &MainWindow::openStandaloneProgramDialog);
    m_returnToArduinoNavigation = projectButton("В Arduino", "workspaceReturnToArduino",
                                                  &MainWindow::returnToArduinoFromModel);
    m_returnToArduinoNavigation->setVisible(false);
    auto *modes = new QWidget(navigation);
    modes->setObjectName("workspaceModeControls");
    auto *modesLayout = new QHBoxLayout(modes);
    modesLayout->setContentsMargins(0, 0, 0, 0);
    modesLayout->setSpacing(5);
    auto *codeMode = button("Код", modesLayout, [this] {
        m_workspace->setCurrentWidget(m_codeWorkspace);
        updateFileWorkspaceControls();
    });
    codeMode->setObjectName("workspaceCode");
    codeMode->setCheckable(true);
    m_sendTo2D = button("2D", modesLayout, [this] {
        if (m_workspace->currentWidget() == m_codeWorkspace) transferCurrentProgram(false);
        else open2D();
        updateFileWorkspaceControls();
    });
    m_sendTo2D->setObjectName("workspace2D");
    m_sendTo2D->setCheckable(true);
    m_sendTo3D = button("3D", modesLayout, [this] {
        if (m_workspace->currentWidget() == m_codeWorkspace) transferCurrentProgram(true);
        else open3D();
        updateFileWorkspaceControls();
    });
    m_sendTo3D->setObjectName("workspace3D");
    m_sendTo3D->setCheckable(true);
    // Embedded robot programs have no file toolbar. Both visual editors share the mode strip.
    auto *visualController = new QComboBox(modes);
    visualController->setObjectName("zmVisualController");
    visualController->addItems({"E6", "M6", "E7"});
    visualController->setToolTip(studio::Localization::text("Сменить контроллер программы"));
    visualController->hide();
    modesLayout->addWidget(visualController);
    connect(visualController, &QComboBox::textActivated, this, [this](const QString &target) {
        if (!switchZmController(target)) updateFileWorkspaceControls();
    });
    auto *modesTool = navigation->addWidget(modes);
    modesTool->setObjectName("workspaceModesTool");
    modesTool->setVisible(false);
    addToolBar(Qt::TopToolBarArea, navigation);
    connect(homeButton, &QPushButton::clicked, this, &MainWindow::returnToHome);
    m_stack->addWidget(welcomePage());
    m_workspace = new QTabWidget;
    m_workspace->tabBar()->hide();
    m_editors = new QTabWidget;
    m_editors->setTabsClosable(true);
    m_editors->setTabBarAutoHide(true);
    m_editors->setDocumentMode(true);
    auto *assignment = new QWidget;
    assignment->setObjectName("codeToolbar");
    auto *assignmentLayout = new QHBoxLayout(assignment);
    assignmentLayout->setContentsMargins(6, 4, 6, 4);
    assignmentLayout->setSpacing(5);
    m_connectRobotButton = button("Подключить", assignmentLayout, [this] { connectDevice(); });
    m_connectRobotButton->setObjectName("codeConnectRobot");
    connect(m_editors, &QTabWidget::tabCloseRequested, this, [this](int i) {
        auto *w = m_editors->widget(i);
        if (!w) return;
        if (w->property("controller3D").isValid()) {
            if (!confirm3DProgram(w)) return;
            if (m_editors->count() == 1 && editing3DProgram())
                m_workspace->setCurrentWidget(m_simulation3D);
        } else if (auto *e = qobject_cast<CodeEditor *>(w); e && e->isModified()) {
            auto answer =
                askSave(this, "Закрыть файл", "Сохранить изменения?");
            if (answer == QMessageBox::Cancel)
                return;
            if (answer == QMessageBox::Save && !saveSources())
                return;
        }
        m_editors->removeTab(i);
        w->deleteLater();
        refreshFiles();
    });
    m_codeWorkspace = new QStackedWidget;
    m_textCodePage = new QWidget;
    auto *codeLayout = new QVBoxLayout(m_textCodePage);
    codeLayout->setContentsMargins(0, 0, 0, 0);
    codeLayout->setSpacing(0);
    const auto tool = [assignment, assignmentLayout](const QString &name, const QString &hint, const QString &icon) {
        auto *control = new QToolButton(assignment);
        control->setObjectName(name);
        const auto label = Localization::displayText(hint);
        control->setToolTip(label);
        control->setAccessibleName(label);
        control->setProperty("tool", icon);
        control->setIcon(drawingIcon(icon));
        control->setIconSize(QSize(24, 24));
        control->setFixedSize(42, 36);
        control->setStyleSheet(QStringLiteral("QToolButton { padding: 4px; }"));
        assignmentLayout->addWidget(control);
        return control;
    };
    m_startRobotButton = tool("codeStartRobot", "Запустить программу", "programStart");
    connect(m_startRobotButton, &QToolButton::clicked, this, [this] {
        if (editingSpike()) {
            runOnSpike();
        } else if (activePlatform() == "zmrobo") {
            runOnZMROBO();
        } else if (m_device->isConnected() && !m_device->uploadedProgramPath().isEmpty()) {
            if (m_device->startProgram(m_device->uploadedProgramPath()))
                log(Localization::text("Команда запуска отправлена"));
            else
                statusBar()->showMessage(m_device->lastError(), 6500);
        } else {
            statusBar()->showMessage(studio::Localization::text("Сначала загрузи программу на робота."), 6000);
        }
    });
    m_stopRobotButton = tool("codeStopRobot", "Остановить программу", "programStop");
    connect(m_stopRobotButton, &QToolButton::clicked, this, [this] {
        if (editingSpike()) m_spikeDevice->request("stop");
        else if (activePlatform() == "zmrobo") stopOnZMROBO();
        else m_device->stopProgram();
    });
    m_uploadRobotButton = tool("codeUploadRobot", "Загрузить на робота", "programUpload");
    connect(m_uploadRobotButton, &QToolButton::clicked, this, &MainWindow::upload);
    m_programMemoryButton = button("Ячейки памяти", assignmentLayout, [this] { configureProgramMemory(); });
    m_programMemoryButton->setObjectName("programMemoryButton");
    m_programMemoryButton->hide();
    m_modelProgramStatus = new QLabel(assignment);
    m_modelProgramStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto *zmChoice = new QComboBox(assignment);
    zmChoice->setObjectName("zmProgramController");
    zmChoice->addItems({"E6","M6","E7"});
    zmChoice->setToolTip(studio::Localization::text("Сменить контроллер программы"));
    zmChoice->hide();
    assignmentLayout->addWidget(zmChoice);
    connect(zmChoice, &QComboBox::textActivated, this, [this](const QString &target) {
        if (!switchZmController(target)) updateFileWorkspaceControls();
    });
    assignmentLayout->addWidget(m_modelProgramStatus, 1);
    m_codeMinimapButton = tool("codeMinimapButton", "Миникарта кода", "minimap");
    m_codeMinimapButton->setCheckable(true);
    connect(m_codeMinimapButton, &QToolButton::toggled, this, [this](bool visible) {
        if (auto *code = editor()) code->setMinimapVisible(visible);
    });
    codeLayout->addWidget(assignment);
    codeLayout->addWidget(m_editors, 1);
    m_codeWorkspace->addWidget(m_textCodePage);
    m_workspace->addTab(m_codeWorkspace, studio::Localization::text("Код"));
    m_workspace->addTab(simulationPage(), "2D");
    m_blocks = new BlocksEditor;
    m_blocks->setActive(false);
    m_blocks->setObjectName("blocksEditor");
    m_codeWorkspace->addWidget(m_blocks);
    m_simulation3D = new Simulation3DPage;
    connect(m_simulation3D, &Simulation3DPage::formaRequested, this, [this](const QJsonObject &intent) {
        if (m_simulation3D->isVisible()) openForma(intent);
    }, Qt::QueuedConnection);
    connect(m_simulation3D, &Simulation3DPage::frontendReady, this, &MainWindow::scheduleGuidedTour);
    m_simulation3D->setLightTheme(Theme::isLight(), Theme::isBlue());
    const int simulation3DTab = m_workspace->addTab(m_simulation3D, "3D");
    if (!InstalledComponents::available(InstalledComponents::Component::Simulation3D)) {
        m_workspace->setTabEnabled(simulation3DTab, false);
        m_workspace->setTabToolTip(simulation3DTab,
            InstalledComponents::unavailableReason(InstalledComponents::Component::Simulation3D));
    }
    connect(m_simulation3D, &Simulation3DPage::projectStateChanged, this, [this] {
        if (!m_loading) m_dirty = true;
        reconcileProgramCells();
        updateFileWorkspaceControls();
    });
    connect(m_simulation3D, &Simulation3DPage::programAssigned, this, [this](const QString &, const QString &) {
        reconcileProgramCells();
        updateFileWorkspaceControls();
    });
    connect(m_simulation3D, &Simulation3DPage::programCellsEdited, this,
            [this](const QString &path, const QJsonObject &values) { setProgramCells(path, values); });
    connect(m_simulation3D, &Simulation3DPage::adoptProgramFileRequested, this,
            [this](const QString &path, QString *target) { *target = adoptProgramFile(path); });
    connect(m_simulation3D, &Simulation3DPage::openEditorRequested, this, &MainWindow::open3DProgram);
    connect(m_simulation3D, &Simulation3DPage::robotDevicesRequested, this, [this](const QString &robotId, const QString &device) {
        auto robot = m_simulation3D->portsRobotConfiguration(robotId);
        if (robot.isEmpty()) return;
        const auto controller = robot.value("controller").toString();
        const bool vex = VexIQ::matches(robot), zm = ZMRobotData::isZM(robot);
        const auto part = device.section(':', 1);
        if (device.startsWith("sensor:") && part.toInt() > 0) {
            robot["portMapSelection"] = vex ? "smart:" + part : controller == "SPIKE"
                ? "smart:" + QString(QChar('A' + part.toInt() - 1)) : zm ? "input:P" + part : "input:" + part;
        } else if (device.startsWith("drive:")) {
            const int index = part.toInt();
            const auto mapped = robot.value("driveMotorPorts").toArray();
            const auto value = index < mapped.size() ? mapped.at(index) : robot.value(index == 0 ? "leftPort" : "rightPort");
            const auto label = value.toString();
            const int port = vex && label.size() == 1 ? label.front().unicode() - 'A' + 1
                                                       : ZMRobotData::motorIndex(value) + 1;
            if (port > 0) robot["portMapSelection"] = vex ? "smart:" + QString::number(port)
                : zm ? "motor:M" + QString::number(port) : "motor:" + QString(QChar('A' + port - 1));
        } else if (vex && device.startsWith("joint:")) {
            const int port = robot.value("vexMechanismPorts").toObject().value(part == "lift" ? "lift" : "grip").toInt();
            if (port > 0) robot["portMapSelection"] = "smart:" + QString::number(port);
        }
        const auto apply = [this, robotId](const QJsonObject &configuration) {
            return m_simulation3D->applyRobotDevices(robotId, {}, configuration, this);
        };
        if (VexIQ::matches(robot)) editVexPorts(robot, nullptr, apply);
        else editPortDevices(robot, nullptr, nullptr, apply);
    });
    connect(m_simulation3D, &Simulation3DPage::blocksBufferRequested, this,
            [this](const QString &path, QJsonValue *buffer) {
        const auto full = QFileInfo(path).absoluteFilePath();
        for (int index = 0; index < m_editors->count(); ++index) {
            auto *blocks = qobject_cast<BlocksEditor *>(m_editors->widget(index));
            if (!blocks || blocks->property("path").toString() != full) continue;
            QString error;
            if (!blocks->flush(&error)) *buffer = QJsonObject{{"error", error}};
            else *buffer = QJsonObject{{"project", blocks->project()}};
            break;
        }
    });
    connect(m_simulation3D, &Simulation3DPage::vexBlocksRequested, this, &MainWindow::compileVexSceneBlocks);
    connect(m_simulation3D, &Simulation3DPage::editorBufferRequested, this,
            [this](const QString &path, QJsonValue *buffer) {
        const auto full = QFileInfo(path).absoluteFilePath();
        for (auto *edit : findChildren<CodeEditor *>()) {
            if (edit->property("path").toString() == full && edit->isModified()) {
                *buffer = edit->source();
                break;
            }
        }
    });
    connect(m_simulation3D, &Simulation3DPage::arduinoSchematicRequested, this,
            [this](const QString &id, const QJsonObject &pins, bool open) {
        const auto origin = "3d-" + id;
        if (open) showLinkedSchematic(arduino::SchematicDocument::fromUno(pins), origin);
        else if (m_linkedSchematic && m_schematicOrigin == origin)
            updateLinkedSchematic(arduino::SchematicDocument::fromUno(pins), origin);
    });
    connect(m_simulation3D, &Simulation3DPage::arduinoEditorRequested, this,
        [this](const QString &path, const QJsonObject &pins, bool water, const QString &robotId) {
            openArduinoRobotCode(path, pins, water, true, robotId);
        });
    connect(m_simulation3D, &Simulation3DPage::editorPinsChanged, this,
        [this](const QString &path, const QString &robotId, const QJsonObject &pins) {
            if (arduinoSceneProgramActive() && path == m_arduinoSceneProgram && robotId == m_arduinoSceneRobotId)
                m_arduinoCodePins = pins;
        });
    connect(m_simulation3D, &Simulation3DPage::arduinoHeaderRequested, this, &MainWindow::exportUnoHeader);
    connect(m_simulation3D, &Simulation3DPage::arduinoSketchResolution, this,
            [this](const QString &reference, QString *source, QString *error) {
        *source = resolveArduinoSketch(reference, error);
    });
    connect(m_world, &World::sceneChanged, this, [this] {
        if (!m_linkedSchematic || !m_schematicOrigin.startsWith("2d-")) return;
        const auto cfg = m_world->robotConfig(m_schematicOrigin.mid(3).toInt());
        if (UnoRobotGeometry::matches(cfg))
            updateLinkedSchematic(arduino::SchematicDocument::fromUno(cfg["arduinoPins"].toObject()), m_schematicOrigin);
    });
    connect(m_simulation3D, &Simulation3DPage::fullscreenRequested, this, [this](bool enabled) {
        if (enabled) {
            setProperty("simulation3DWasMaximized", isMaximized());
            showFullScreen();
        } else if (isFullScreen()) {
            if (property("simulation3DWasMaximized").toBool()) showMaximized();
            else showNormal();
        }
        updateWorkspaceVisibility();
    });
    m_stack->addWidget(m_workspace);
    createDocks();
    createMenus();
    connect(m_runAction, &QAction::changed, this, &MainWindow::refreshSimulationControls);
    connect(m_stopAction, &QAction::changed, this, &MainWindow::refreshSimulationControls);
    syncWorkspaceLanguage();
    connect(m_stack, &QStackedWidget::currentChanged, this, [this] {
        if (m_stack->currentWidget() != m_workspace && m_stack->currentWidget() != m_forma) m_arduinoModelReturn = false;
        if (m_stack->currentIndex() == 0 && m_simulation3D->waterOnly()) {
            m_simulation3D->setWaterOnly(false);
            m_workspace->setTabText(m_workspace->indexOf(m_simulation3D), "3D");
        }
        if (m_arduino && m_stack->currentWidget() != m_arduino) m_arduino->setSimulationRunning(false);
        m_blocks->setActive(!m_loading && m_stack->currentIndex() == 1 && VisualProgram::isVisual(m_kind));
        updateWorkspaceVisibility();
        updateFileWorkspaceControls();
    });
    connect(m_workspace, &QTabWidget::currentChanged, this, [this] {
        if (m_workspace->currentIndex() == 1 && waterWorkspaceActive()) {
            m_workspace->setCurrentWidget(m_simulation3D);
            return;
        }
        if (m_workspace->currentWidget() == m_simulation3D && (m_running || !m_unoProcesses.isEmpty())) stop();
        syncWorkspaceLanguage();
        refreshPlatformCommands();
        updateWorkspaceVisibility();
        updateFileWorkspaceControls();
    });
    updateWorkspaceVisibility();
    connect(m_editors, &QTabWidget::currentChanged, this, [this](int) {
        if (m_loading) return;
        if (!m_folderProject && m_standaloneProgram.isEmpty() && editor() && !editor()->property("controller3D").isValid()) {
            const auto path = editor()->property("path").toString();
            for (auto it = m_programs.cbegin(); it != m_programs.cend(); ++it)
                if (it.value() == path && it.key() != m_contextRobot) { m_robotCombo->setCurrentIndex(m_robotCombo->findData(it.key())); break; }
        }
        syncWorkspaceLanguage();
        refreshPlatformCommands();
        updateWorkspaceVisibility();
    });
    auto synchronizeBlocks = [this] {
        if (m_loading || m_blocks->property("switchingZm").toBool() || !VisualProgram::isVisual(m_kind) || m_contextRobot < 0 || !m_blocks->isReady() ||
            m_blockProgramFiles.contains(m_contextRobot) || !programCompatible(m_contextRobot)) return;
        m_blockProjects[m_contextRobot] = m_blocks->project();
        if (!m_blocks->errors().isEmpty() || m_blocks->cppSource().trimmed().isEmpty()) m_programs.remove(m_contextRobot);
        else prepareBlocksSource(m_blocks->cppSource());
    };
    connect(m_blocks, &BlocksEditor::workspaceChanged, this, [this, synchronizeBlocks] {
        if (!m_loading && VisualProgram::isVisual(m_kind)) { m_dirty = true; synchronizeBlocks(); }
    });
    connect(m_blocks, &BlocksEditor::generatedCodeChanged, this, [synchronizeBlocks](const QString &) { synchronizeBlocks(); });
    connect(m_blocks, &BlocksEditor::readyChanged, this, [this, synchronizeBlocks](bool ready) {
        if (!ready) m_pendingBlocksAction.clear();
        if (!m_blocks->isActive()) return;
        syncWorkspaceLanguage();
        if (ready) QTimer::singleShot(0, this, synchronizeBlocks);
    });
    connect(m_blocks, &BlocksEditor::diagramMenuStateChanged, this, &MainWindow::updateDiagramMenu);
    connect(m_blocks, &BlocksEditor::compileRequested, this, [this](const QString &code) {
        const auto action = m_pendingBlocksAction;
        m_pendingBlocksAction.clear();
        if (action.isEmpty() && !robotBlocksPageActive()) return;
        if (action.isEmpty() && VexIQ::isController(m_blocks->project().value("controller").toString())) { buildVex(false, m_blocks); return; }
        if (action.isEmpty() && activeE6Visual() == m_blocks && QStringList{"c", "cpp"}.contains(m_blocks->project().value("codeLanguage").toString())) {
            buildE6C(false, m_blocks);
            return;
        }
        if (action.isEmpty() && activeZMVisualForHardware() == m_blocks) {
            processZMVisual(m_blocks, ZMVisualAction::Check, code);
            return;
        }
        if (!prepareBlocksSource(code)) return;
        QScopedValueRollback<bool> dispatch(m_dispatchingBlocks, true);
        if (action == "simulation") runSimulation();
        else if (action == "desktop") buildOnly();
        else if (action == "zmplay") runOnZMROBO();
        else if (action == "spikeplay") runOnSpike();
        else buildBrick(false);
    });
    connect(m_blocks, &BlocksEditor::uploadRequested, this, [this](const QString &code) {
        if (!robotBlocksPageActive()) return;
        m_pendingBlocksAction.clear();
        if (VexIQ::isController(m_blocks->project().value("controller").toString())) { buildVex(true, m_blocks); return; }
        if (activeZMVisualForHardware() == m_blocks) { upload(); return; }
        if (activeEv3Visual() == m_blocks && ev3VisualUploadLanguage() != "cpp") {
            uploadEv3Visual(m_blocks);
            return;
        }
        if (!prepareBlocksSource(code)) return;
        QScopedValueRollback<bool> dispatch(m_dispatchingBlocks, true);
        buildBrick(true);
    });
    connect(m_blocks, &BlocksEditor::ev3UploadMenuRequested, this, &MainWindow::showEv3VisualUploadMenu);
    connect(m_blocks, &BlocksEditor::open2DRequested, this, [this](const QString &) {
        if (!m_preparingImportedBlocks) transferCurrentProgram(false);
    });
    connect(m_blocks, &BlocksEditor::run2DRequested, this, [this](const QString &code) {
        m_pendingBlocksAction.clear();
        if (!prepareBlocksSource(code)) return;
        QScopedValueRollback<bool> dispatch(m_dispatchingBlocks, true);
        runSimulation();
    });
    connect(m_blocks, &BlocksEditor::connectDeviceRequested, this, &MainWindow::connectDevice);
    connect(m_blocks, &BlocksEditor::stopRequested, this, &MainWindow::stopSimulationByUser);
    connect(m_blocks, &BlocksEditor::themeToggleRequested, this, [this] { setTheme(!Theme::isLight()); });
    connect(m_blocks, &BlocksEditor::errorOccurred, this, [this](const QString &error) {
        if (!m_blocks->isActive() || !VisualProgram::isVisual(m_kind)) return;
        m_pendingBlocksAction.clear();
        if (!m_blocks->isReady() && m_stack->currentIndex() == 1)
            showCodePage(true);
        log(error);
        statusBar()->showMessage(error, 9000);
    });
    connect(m_blocks, &BlocksEditor::fileActionRequested, this, [this](const QString &action) {
        const bool diagram = VisualProgram::kind(m_blocks->project()) == "diagram";
        if (action == "new" && diagram)
            createDiagramFile(BlocksEditor::emptyDiagram(m_blocks->project().value("controller").toString(),
                                                        m_blocks->project().value("spikeProfile").toString()), "Новая блок-схема.rmdiagram");
        else if (action == "new") newProject();
        else if (action == "open" && diagram) openStandaloneProgramDialog();
        else if (action == "open") openProjectDialog();
        else if (action == "saveAs") saveProjectAs();
        else if (action == "save") saveProject();
        else if (action == "ports") configureProgramPorts();
        else if (action == "devices") configurePorts();
        else if (action == "exampleRegulator") openDiagramExample("line-regulator.rmdiagram");
        else if (action == "exampleMove") openDiagramExample("move-and-limit.rmdiagram");
        else if (action == "spikePlay" && editingSpike()) {
            if (!prepareBlocksSource(m_blocks->cppSource())) return;
            QScopedValueRollback<bool> dispatch(m_dispatchingBlocks, true);
            runOnSpike();
        }
        else if (action == "spikeStop" && editingSpike() && m_spikeDevice->connected()) m_spikeDevice->request("stop");
        else if (action == "exportCpp" || action == "exportPython" || action.compare("exportNXC", Qt::CaseInsensitive) == 0) {
            const auto native = activeE6Visual() == m_blocks ? m_blocks->project().value("codeLanguage").toString() : QString();
            const bool nativeZm = native == "c" || native == "cpp";
            const bool python = !nativeZm && activeLanguage() == "python";
            const auto ext = nativeZm ? "." + native : python ? QString(".py") : activeLanguage() == "nxc" ? QString(".nxc") : QString(".cpp");
            const auto language = native == "c" ? QString("C") : python ? QString("Python") : activeLanguage() == "nxc" ? QString("NXC") : QString("C++");
            const auto title = "Экспорт " + language;
            QString error;
            if (!m_blocks->flush(&error) || !m_blocks->errors().isEmpty()) {
                if (error.isEmpty()) error = m_blocks->errors().join('\n');
                QMessageBox::warning(this, title, error);
                return;
            }
            const auto exported = nativeZm ? m_blocks->e6CSource(&error) : m_blocks->cppSource();
            if (!error.isEmpty()) { QMessageBox::warning(this, title, error); return; }
            if (exported.trimmed().isEmpty()) return;
            const auto suggested = python && diagram && activeZMVisualForHardware() == m_blocks
                ? zmroboDiagramProgramName(activeProgramPath()) : "program" + ext;
            auto path = QFileDialog::getSaveFileName(this, studio::Localization::text("Экспорт программы ") + language,
                UserPaths::programSuggestion(suggested), native == "c" ? "C (*.c)" : python ? "Python (*.py)" : activeLanguage() == "nxc" ? "NXC (*.nxc)" : "C++ (*.cpp)");
            if (path.isEmpty()) return;
            if (!path.endsWith(ext, Qt::CaseInsensitive)) path += ext;
            QSaveFile output(path);
            const auto bytes = exported.toUtf8();
            if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit())
                QMessageBox::warning(this, title, output.errorString());
            else UserPaths::rememberProgramFile(path);
        }
    });
    m_blocks->setDarkTheme(!Theme::isLight(), Theme::isBlue());
    connect(m_python, &PythonRunner::output, this, [this](int id, const QString &text) { log(QString("[%1 %2] ").arg(ControllerProfile::title(m_world->robotConfig(id))).arg(id + 1) + text); });
    connect(m_python, &PythonRunner::errorOccurred, this, [this](int id, const QString &text) {
        const auto report=m_python->property("nativeReport").toJsonObject();
        if(!report.isEmpty()){
            const auto path=report["path"].toString();
            const auto summary=NativeReport::show(this,report,[this,path](int n,const QString &reason){
                for(auto *code:findChildren<CodeEditor*>()){
                    if(code->property("path").toString()!=path)continue;
                    m_workspace->setCurrentWidget(m_codeWorkspace);
                    m_codeWorkspace->setCurrentWidget(m_textCodePage);
                    m_editors->setCurrentWidget(code);
                    code->setDiagnostic(n,reason);
                    code->goToLine(n);
                    break;
                }
            });
            log(summary);
            showSimulationError(summary.section('\n',0,0));
            return;
        }
        log(QString("[%1 %2] ").arg(ControllerProfile::title(m_world->robotConfig(id))).arg(id + 1) + text);
        showSimulationError(text);
    });
    connect(m_python, &PythonRunner::finished, this, [this](int, bool success) {
        if (!success) showSimulationError(tr("Ошибка выполнения Python. Подробности во вкладке «Вывод»."));
        programFinished();
    });
    connect(m_python, &PythonRunner::variablesChanged, this, [this](int id, const QJsonObject &values) {
        for (auto it = values.begin(); it != values.end(); ++it) {
            const auto value = it.value(); const auto text = value.isString() ? value.toString() : value.isObject() ? QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact)) : value.isArray() ? QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)) : value.isDouble() ? QString::number(value.toDouble(), 'g', 14) : value.toBool() ? QString("True") : QString("False");
            m_world->command(id, "watch", {it.key(), text});
        }
    });
    m_timeLabel = new QLabel("0.00 s");
    m_stateLabel = new QLabel(studio::Localization::text("Готово"));
    statusBar()->addWidget(m_stateLabel, 1);
    statusBar()->addPermanentWidget(m_timeLabel);
    m_graph = new GraphWidget; // owned by graph dialog on demand; delete in destructor
    connect(m_world, &World::sceneChanged, this, [this] {
        if (!m_loading)
            m_dirty = true;
        if (!m_loading)
            syncFieldControls();
        refreshRobots();
        if (!m_loading && m_kind == "cpp") synchronizePortDeclarations(false);
    });
    connect(m_canvas, &Canvas::statusMessage, this,
            [this](const QString &message) { statusBar()->showMessage(message, 5000); });
    connect(m_canvas, &Canvas::sensorSettingsRequested, this,
            [this](int robotId, int port, const QPoint &) {
        if (m_running) return;
        const int index = m_robotCombo->findData(robotId);
        if (index >= 0) m_robotCombo->setCurrentIndex(index);
        m_robotPanel->setCurrentWidget(m_robotConfiguration);
        if (m_robotSettings) m_robotSettings->selectSensor(robotId, port);
    });
    connect(m_canvas, &Canvas::selectedRobotChanged, this, [this](int id) {
        int i = m_robotCombo->findData(id);
        if (i >= 0)
            m_robotCombo->setCurrentIndex(i);
    });
    connect(m_builder, &BuildManager::output, this, [this](const QString &text) {
        log(text);
        QRegularExpression gcc("([^\\n]+\\.(?:cpp|cc|cxx|c|py|bas|sb|bp)):(\\d+):(\\d+): (?:fatal )?error: ([^\\n]+)", QRegularExpression::CaseInsensitiveOption);
        QRegularExpression msvc(
            "([^\\n]+\\.(?:cpp|cc|cxx|c|py|bas|sb|bp))\\((\\d+)(?:,\\d+)?\\): (?:fatal )?error[^:]*: ([^\\n]+)", QRegularExpression::CaseInsensitiveOption);
        auto match = gcc.match(text);
        bool isGcc = match.hasMatch();
        if (!isGcc)
            match = msvc.match(text);
        if (match.hasMatch()) {
            auto file = match.captured(1).trimmed();
            for (int i = 0; i < m_editors->count(); ++i) {
                auto *e = qobject_cast<CodeEditor *>(m_editors->widget(i));
                if (e && QFileInfo(file).fileName() == QFileInfo(e->property("path").toString()).fileName()) {
                    m_editors->setCurrentIndex(i);
                    m_workspace->setCurrentIndex(0);
                    e->setDiagnostic(match.captured(2).toInt(), match.captured(isGcc ? 4 : 3));
                    break;
                }
            }
        }
    });
    connect(m_builder, &BuildManager::installationIncomplete, this, &MainWindow::showInstallationError);
    connect(m_builder, &BuildManager::brickToolchainSetupRequired, this,
            &MainWindow::showBrickToolchainSetup);
    connect(m_builder, &BuildManager::finished, this,
            [this](bool success, const QString &binary, BuildManager::Target target) {
                if (!success) {
                    m_pythonBrickProjectName.clear();
                    m_visualBrickProjectName.clear();
                    if (m_runAfterBuild) showSimulationError(tr("Ошибка сборки. Подробности во вкладке «Вывод»."));
                    m_uploadAfterBrickBuild = false;
                    m_buildQueue.clear();
                    m_runAfterBuild = false;
                    m_stateLabel->setText(target == BuildManager::Brick && m_armSetupDialog &&
                                                  m_armSetupDialog->isVisible()
                                              ? studio::Localization::text("Настрой компилятор для EV3")
                                              : studio::Localization::text("Ошибка сборки"));
                    syncWorkspaceLanguage();
                    return;
                }
                syncWorkspaceLanguage();
                log(studio::Localization::text("Сборка завершена: ") + binary + "\n");
                if (target == BuildManager::Brick) {
                    m_lastArmSetupReason.clear();
                    m_pendingBrick = binary;
                    m_stateLabel->setText(studio::Localization::text("Программа для EV3 собрана"));
                    const bool uploadAfterBuild = std::exchange(m_uploadAfterBrickBuild, false);
                    const auto pythonName = std::exchange(m_pythonBrickProjectName, QString{});
                    const auto visualName = std::exchange(m_visualBrickProjectName, QString{});
                    if (!pythonName.isEmpty() &&
                        !saveEv3Vm(EV3Connection::nativeLauncherForProject(pythonName),
                                   QFileInfo(binary).dir().filePath("program.rbf")))
                        return;
                    if (!uploadAfterBuild) {
                        log(studio::Localization::text("Проверка завершена. Программа собрана без загрузки на EV3.\n"));
                        return;
                    }
                    const auto name = !visualName.isEmpty() ? visualName : pythonName.isEmpty()
                        ? QFileInfo(m_projectPath.isEmpty() ? m_entry : m_projectPath).completeBaseName() : pythonName;
                    continueWithEv3([this, binary, name] {
                        QApplication::setOverrideCursor(Qt::WaitCursor);
                        const bool ok = deployProgram(binary, name);
                        QApplication::restoreOverrideCursor();
                        if (ok)
                            m_stateLabel->setText(studio::Localization::text("Программа загружена на EV3"));
                    });
                    return;
                }
                m_binaries[m_buildingRobot] = binary;
                buildNext();
            });
    m_audio = new DesktopSound(this);
    connect(m_world, &World::soundRequested, this,
            [this](int robotId, const QString &path, int frequency, int milliseconds, int volume) {
                m_audioRobot = robotId;
                if (path.isEmpty())
                    m_audio->playTone(frequency, int(milliseconds / m_factor), volume);
                else {
                    auto actual = path;
                    if (!QFileInfo::exists(actual))
                        actual = QDir(m_projectDir).absoluteFilePath(path);
                    if (!m_audio->playFile(actual, volume))
                        log(m_audio->lastError());
                }
            });
    connect(m_world, &World::soundStopped, this, [this](int robotId) {
        if (robotId == m_audioRobot)
            m_audio->stop();
    });
    connect(m_device, &EV3Connection::log, this, &MainWindow::log);
    connect(m_device, &EV3Connection::connectionChanged, this, [this](bool on) {
        m_stateLabel->setText(on ? studio::Localization::text("EV3 подключён: ") + m_device->name() : studio::Localization::text("EV3 отключён"));
        if (activePlatform() != "zmrobo" && !editingSpike()) m_blocks->setDeviceConnected(on, on ? m_device->name() : QString());
        refreshHardwareControls();
    });
    connect(m_zmDevice, &ZMROBOConnection::output, this, &MainWindow::log);
    connect(m_zmDevice, &ZMROBOConnection::errorOccurred, this, [this](const QString &error) {
        log(error);
        statusBar()->showMessage(error, 9000);
    });
    connect(m_zmDevice, &ZMROBOConnection::connectedChanged, this, [this](bool on, const QString &name) {
        if (activePlatform() == "zmrobo") m_blocks->setDeviceConnected(on, name);
        m_stateLabel->setText(on ? studio::Localization::text("ZMROBO подключён: ") + name : studio::Localization::text("ZMROBO отключён"));
        refreshHardwareControls();
    });
    connect(m_zmDevice, &ZMROBOConnection::operationFinished, this, [this](const QString &action, bool ok) {
        refreshHardwareControls();
        if (action != m_zmPendingProgram.connectAction || m_zmPendingProgram.path.isEmpty()) return;
        if (!ok && action == "connect_usb" && m_zmPendingProgram.play && m_zmPendingProgram.controller == "M6") {
            QTimer::singleShot(0, this, [this] {
                if (m_zmPendingProgram.connectAction == "connect_usb" && !m_zmPendingProgram.path.isEmpty())
                    connectZMROBO();
            });
            return;
        }
        if (!ok) { m_zmPendingProgram = {}; return; }
        QTimer::singleShot(0, this, [this, action] {
            if (m_zmPendingProgram.connectAction == action) sendPendingZMROBOProgram();
        });
    });
    connect(m_zmDevice, &ZMROBOConnection::uploadFinished, this, [this](bool ok) {
        if (ok) showUploadToast();
    });
    connect(m_server, &SimulationServer::log, this, &MainWindow::log);
    initializeSpikeConnection();
    if (!m_server->listen())
        log(studio::Localization::text("Не удалось открыть локальный канал симулятора.\n"));
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(PlanarSimulationTiming::nominalStepMs);
    const auto advancePlanar = [this] {
        const int multiplier = m_running && m_unoProcesses.isEmpty() ? int(m_factor) : 1;
        if (!m_running || m_unoFrameClock)
            return;
        m_server->setClockRate(multiplier);
        const bool pythonOnly = m_processes.isEmpty() && m_unoProcesses.isEmpty() && m_python->running();
        const bool synchronized = pythonOnly && m_python->synchronizedTiming();
        const bool precise = pythonOnly || !m_processes.isEmpty() || m_python->running();
        const int interval = PlanarSimulationTiming::wallIntervalMs(multiplier, precise);
        if (m_timer.interval() != interval)
            m_timer.setInterval(interval);
        const auto elapsed = m_clock.nsecsElapsed();
        m_clock.restart();
        double step = PlanarSimulationTiming::synchronizedStep(*m_python, elapsed, multiplier, m_shortWaitCarry, synchronized);
        // A late UI tick can cover several short deadlines. Execute each
        // separately so the controller reads sensors between physics steps.
        for(int count=0;step>0 && count<16;++count) {
            m_world->step(step);
            if (m_world->relayRestartRequired()) {
                stop();
                launchPrograms();
                break;
            }
            if (m_world->relayAttemptFinished()) {
                stop();
                updateMonitor();
                break;
            }
            if (!synchronized || !m_running || count==15 || !(m_shortWaitCarry >= .000999)) break;
            step=PlanarSimulationTiming::synchronizedStep(*m_python,0,multiplier,m_shortWaitCarry);
        }
    };
    connect(&m_timer, &QTimer::timeout, this, advancePlanar);
    // Queue this outside receive(): a relay restart can destroy the current worker.
    connect(m_python, &PythonRunner::scanReady, this, [this, advancePlanar] {
        if (m_running && m_python->running()) advancePlanar();
    }, Qt::QueuedConnection);
    m_monitorTimer.setInterval(100);
    connect(&m_monitorTimer, &QTimer::timeout, this, [this] {
        // Keep recording active simulations even when their tab is hidden. In
        // all other cases, only sample the world while its page is on screen.
        if (m_running || (m_workspace->currentIndex() == 1 && m_workspace->isVisible() && !isMinimized()))
            updateMonitor();
    });
    m_monitorTimer.start();
    m_loading = true;
    auto initialScene = FieldLibrary::load("wide", 1, "tasks");
    if (initialScene.isEmpty()) initialScene = World::defaultScene("empty");
    initialScene["robotStarts"] = initialScene.value("robots").toArray();
    initialScene["robots"] = QJsonArray{};
    m_world->loadScene(initialScene);
    syncFieldControls();
    m_kind = "field";
    m_contextRobot = -1;
    m_loading = false;
    m_canvas->clearHistory();
    refreshRobots();
    QSettings s;
    restoreGeometry(s.value("window/geometry").toByteArray());
    updateWorkspaceVisibility();
}

MainWindow::~MainWindow() {
    stopGuidedTour();
    disconnect(m_runAction, &QAction::changed, this, &MainWindow::refreshSimulationControls);
    disconnect(m_stopAction, &QAction::changed, this, &MainWindow::refreshSimulationControls);
    stop();
    QElapsedTimer wait;
    wait.start();
    for (auto *process : findChildren<QProcess *>("unoRuntimeProcess")) {
        if (process->state() == QProcess::NotRunning) continue;
        if (!process->waitForFinished(qMax(0, 1200 - int(wait.elapsed())))) {
            process->kill();
            process->waitForFinished(300);
        }
    }
    // QAction children can be destroyed by QWidget after MainWindow members.
    // Their Arduino shortcut bookkeeping must stop while those maps still live.
    for(auto *action:m_arduinoRobotShortcuts)QObject::disconnect(action,nullptr,this,nullptr);
    delete m_graph;
}

void MainWindow::applyTheme() {
    const auto mode = Theme::mode();
    const auto accent = Theme::accentPreference();
    const bool systemLight = Theme::systemIsLight();
    Theme::apply(mode == Theme::Mode::Light || (mode == Theme::Mode::System && systemLight), accent);
    for (auto *edit : findChildren<CodeEditor *>())
        edit->setLightTheme(Theme::isLight());
    for (auto *control : findChildren<QToolButton *>())
        if (control->property("tool").isValid())
            control->setIcon(drawingIcon(control->property("tool").toString()));
    for (auto *control : findChildren<QPushButton *>())
        if (control->property("drawingHistory").isValid())
            control->setIcon(drawingIcon(control->property("drawingHistory").toString()));
    if (auto *controls = findChild<QWidget *>("simulationRunControls"))
        styleSimulationControls(controls);
    if (m_simulationErrorLabel)
        m_simulationErrorLabel->setStyleSheet(Theme::isLight() ? "color:#982823; padding:4px;"
                                                             : "color:#ffaaa3; padding:4px;");
    for (auto *label : findChildren<QLabel *>())
        if (label->property("homeIcon").isValid())
            label->setPixmap(style()->standardIcon(QStyle::StandardPixmap(label->property("homeIcon").toInt()))
                                 .pixmap(30, 30));
    if (m_blocks) m_blocks->setDarkTheme(!Theme::isLight(), Theme::isBlue());
    for (int index = 0; m_editors && index < m_editors->count(); ++index)
        if (auto *blocks = qobject_cast<BlocksEditor *>(m_editors->widget(index)))
            blocks->setDarkTheme(!Theme::isLight(), Theme::isBlue());
    if (m_simulation3D) m_simulation3D->setLightTheme(Theme::isLight(), Theme::isBlue());
    if (m_arduino) m_arduino->setLightTheme(Theme::isLight());
    if (m_schematic) m_schematic->setLightTheme(Theme::isLight());
    if (m_linkedSchematic) m_linkedSchematic->setLightTheme(Theme::isLight());
    refreshCommandTheme();
    refreshArduinoCommandTheme();
    CommandBrowser::refreshHelpTheme(this);
    for (auto *action : findChildren<QAction *>()) {
        const auto actionMode = action->property("appearanceMode");
        const auto actionAccent = action->property("appearanceAccent");
        if (actionMode.isValid()) action->setChecked(actionMode.toInt() == int(mode));
        if (actionAccent.isValid()) action->setChecked(actionAccent.toInt() == int(accent));
    }
    for (auto *widget : qApp->allWidgets())
        widget->update();
    if (m_stack && m_stack->count() > 0) refreshWelcome();
}

void MainWindow::setTheme(bool light) {
    Theme::setMode(light ? Theme::Mode::Light : Theme::Mode::Dark);
    applyTheme();
}

void MainWindow::addAppearanceMenus(QMenu *parent, bool mainMenu) {
    const auto addChoice = [this, mainMenu](QMenu *menu, QActionGroup *group, const QString &label, const char *name,
                                           const char *property, int value, bool selected, auto update) {
        auto *action = menu->addAction(Localization::displayText(label));
        if (mainMenu) action->setObjectName(name);
        action->setProperty(property, value);
        action->setCheckable(true);
        action->setChecked(selected);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, update] { update(); applyTheme(); });
    };

    auto *languageMenu = parent->addMenu(Localization::text("Язык интерфейса"));
    auto *languages = new QActionGroup(languageMenu);
    const auto preferred = QSettings().value(QStringLiteral("ui/language"), Localization::language()).toString();
    for (const auto &choice : Localization::availableLanguages()) {
        auto *action = languageMenu->addAction(choice.second);
        languages->addAction(action);
        action->setCheckable(true);
        action->setChecked(choice.first == preferred);
        connect(action, &QAction::triggered, this, [this, code = choice.first] {
            QSettings().setValue(QStringLiteral("ui/language"), code);
            if (code != Localization::language()) {
                QMessageBox::information(this, Localization::text("Язык интерфейса"),
                    Localization::text("Язык изменится при следующем запуске RoboMost."));
            }
        });
    }

    auto *modes = parent->addMenu(studio::Localization::text("Тема"));
    auto *modeGroup = new QActionGroup(modes);
    const auto mode = Theme::mode();
    for (const auto &[value, label, name] : {
             std::make_tuple(Theme::Mode::System, "Системная", "themeSystem"),
             std::make_tuple(Theme::Mode::Light, "Светлая", "themeLight"),
             std::make_tuple(Theme::Mode::Dark, "Тёмная", "themeDark")}) {
        addChoice(modes, modeGroup, QString::fromUtf8(label), name, "appearanceMode", int(value), value == mode,
                  [value] { Theme::setMode(value); });
    }

    auto *colors = parent->addMenu(studio::Localization::text("Цвет оформления"));
    auto *accentGroup = new QActionGroup(colors);
    const auto accent = Theme::accentPreference();
    for (const auto &[value, label, name] : {
             std::make_tuple(Theme::Accent::Green, "Лаймовый", "themeGreen"),
             std::make_tuple(Theme::Accent::Blue, "Синий", "themeBlue")}) {
        addChoice(colors, accentGroup, QString::fromUtf8(label), name, "appearanceAccent", int(value), value == accent,
                  [value] { Theme::setAccent(value); });
    }
}

void MainWindow::refreshCommandTheme() {
    // Context includes theme and the colour preference. Rebuilds preserve open
    // branches, selection and scroll position for the same controller.
    refreshPlatformCommands();
    for (auto *code : findChildren<CodeEditor *>())
        code->setColouredCommands(CommandBrowser::coloured());
    CommandBrowser::refreshHelpTheme(this);
}

void MainWindow::refreshHardwareControls() {
    if (!m_connectRobotButton || !m_startRobotButton || !m_zmDevice || !m_spikeDevice || !m_device) return;
    const bool zm = activePlatform() == "zmrobo";
    const auto profile = editorRobotProfile(editor()).value("controller").toString("EV3");
    const auto component = InstalledComponents::forController(profile);
    const bool installed = InstalledComponents::available(component);
    const bool ev3 = profile == "EV3";
    const bool spike = profile == "SPIKE";
    const bool vex = VexIQ::isController(profile);
    const auto activeProgram = activeProgramPath();
    const auto filename = activeZMVisualForHardware() ? zmroboDiagramProgramName(activeProgram)
                                                : QFileInfo(activeProgram).fileName();
    const bool hasProgram = !filename.isEmpty();
    const auto vexName = profile == "IQ2" ? vexConnectionName() : QString();
    const bool connected = vex ? !vexName.isEmpty() : zm ? m_zmDevice->isConnected() :
        spike ? m_spikeDevice->connected() : ev3 && m_device->isConnected();
    const bool ready = installed && !buildBusy() && (!zm || !m_zmDevice->busy()) && (!spike || !m_spikeDevice->busy());
    m_connectRobotButton->setVisible(hasProgram && activeLanguage() != "ino");
    m_connectRobotButton->setEnabled(ready);
    const auto deviceName = vex ? vexName : zm ? m_zmDevice->name() : spike ? m_spikeDevice->state()["name"].toString() : m_device->name();
    QString connectionLabel = connected ? deviceName : Localization::text("Подключить");
    if (zm && connected) {
        if (m_zmDevice->transport() == ZMROBOConnection::USBStorage) connectionLabel = Localization::text("Загрузка программы");
        else if (m_zmDevice->transport() == ZMROBOConnection::USBSerial) connectionLabel = Localization::text("Отладка по USB");
    }
    m_connectRobotButton->setText(connectionLabel);
    if (m_blocks) m_blocks->setDeviceConnected(connected, deviceName);
    if (auto *activeVisual = qobject_cast<BlocksEditor *>(m_editors->currentWidget());
        activeVisual && activeVisual != m_blocks)
        activeVisual->setDeviceConnected(connected, deviceName);
    m_connectRobotButton->setToolTip(!installed ? InstalledComponents::unavailableReason(component) :
        connected ? studio::Localization::text("Робот подключён · ") + deviceName : studio::Localization::text("Подключить робота"));
    QPixmap indicator(12, 12);
    indicator.fill(Qt::transparent);
    QPainter painter(&indicator);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(connected ? QColor("#49b979") : QColor("#e77378"));
    painter.drawEllipse(QRect(2, 2, 8, 8));
    painter.end();
    m_connectRobotButton->setIcon(QIcon(indicator));
    m_startRobotButton->setEnabled(hasProgram && ready && (zm || spike || (ev3 && connected)));
    const bool nativeZM = zm && (activeLanguage() == "c" || activeLanguage() == "cpp");
    m_startRobotButton->setToolTip(!nativeZM ? studio::Localization::text("Запустить программу") :
        profile == "E6" && !activeDiagramEditor() && !activeE6Visual() ?
        studio::Localization::text("Запустить C/C++ на E6 через отладчик Python. Для .bin используй F6 и меню контроллера.") :
        studio::Localization::text("Загрузи файл .bin клавишей F6 и запусти его из меню контроллера."));
    m_stopRobotButton->setEnabled(ready && connected && !vex &&
                                 (!zm || m_zmDevice->transport() != ZMROBOConnection::USBStorage));
    const auto *visual = activeEv3Visual();
    const auto *e6Visual = activeE6Visual();
    const bool visualUpload = (e6Visual && e6Visual->isReady() && ready && !editing3DProgram() &&
        (e6VisualUploadLanguage() != "python" || (m_uploadAction && m_uploadAction->isEnabled()))) ||
        (visual && visual->isReady() && ready &&
        (ev3VisualUploadLanguage() != "cpp" || (m_uploadAction && m_uploadAction->isEnabled())));
    m_uploadRobotButton->setEnabled(visualUpload || (hasProgram && ready && m_uploadAction && m_uploadAction->isEnabled()));
    auto *menu = profile == "IQ2" ? vexUploadMenu() : visual ? ev3VisualUploadMenu() : e6Visual ? e6VisualUploadMenu() : nullptr;
    m_uploadRobotButton->setMenu(menu);
    m_uploadRobotButton->setPopupMode(menu ? QToolButton::MenuButtonPopup : QToolButton::DelayedPopup);
    m_uploadRobotButton->setFixedWidth(menu ? 56 : 42);
    const auto uploadLabel = profile == "IQ1" ? Localization::text("Экспорт в VEXcode IQ") : hasProgram ? Localization::text("Загрузить «%1»").arg(filename)
                                        : Localization::text("Загрузить на робота");
    m_uploadRobotButton->setAccessibleName(uploadLabel);
    const auto language = visual ? QStringLiteral(" · ") + EV3VisualCode::languageName(ev3VisualUploadLanguage())
        : e6Visual ? (e6VisualUploadLanguage() == "cpp" ? QStringLiteral(" · C++") : e6VisualUploadLanguage() != "python" ? QStringLiteral(" · C") : QStringLiteral(" · Python")) : QString();
    m_uploadRobotButton->setToolTip(uploadLabel + language + QStringLiteral(" · F6"));
}

void MainWindow::refreshSimulationControls() {
    auto *start = findChild<QPushButton *>("simulationStart");
    auto *stopControl = findChild<QPushButton *>("simulationStop");
    if (!start || !stopControl)
        return;
    const bool busy = buildBusy() || m_runAfterBuild || !m_buildQueue.isEmpty() ||
        m_running || !m_processes.isEmpty() || m_python->running() || !m_unoProcesses.isEmpty();
    const auto hasAssignedProgram = [this](const QMap<int, QString> &assignments) {
        for (auto it = assignments.cbegin(); it != assignments.cend(); ++it)
            if (!it.value().isEmpty() && !m_world->robotConfig(it.key()).isEmpty()) return true;
        return false;
    };
    start->setEnabled(m_runAction && m_runAction->isEnabled() && !waterWorkspaceActive() && !busy &&
        (hasAssignedProgram(m_programs) || hasAssignedProgram(m_blockProgramFiles)) && programCompatible(m_contextRobot));
    stopControl->setEnabled(m_stopAction && m_stopAction->isEnabled() && busy);
}

void MainWindow::showSimulationError(const QString &details) {
    if (!m_simulationErrorLabel || !m_simulationErrorLabel->text().isEmpty()) return;
    const auto lines = details.split('\n', Qt::SkipEmptyParts);
    QString summary = lines.isEmpty() ? QString() : lines.constLast().trimmed();
    static const QRegularExpression exception(QStringLiteral("^\\s*(?:[\\w.]*Error|[\\w.]*Exception):"));
    for (auto line = lines.crbegin(); line != lines.crend(); ++line) {
        if (exception.match(*line).hasMatch()) {
            summary = line->trimmed();
            break;
        }
    }
    if (summary.isEmpty()) summary = tr("Ошибка выполнения программы.");
    if (summary.size() > 200) summary = summary.left(199) + QChar(0x2026);
    m_simulationErrorLabel->setText(summary);
    m_simulationErrorLabel->setToolTip(details.toHtmlEscaped().replace('\n', "<br>"));
    m_simulationErrorLabel->show();
}

void MainWindow::updateSimulationTimeLabel() {
    const auto elapsed = QLocale(QLocale::Russian).toString(m_world->simulationTime(), 'f', 2);
    m_simulationTimeLabel->setText(tr("Время модели · %1 с").arg(elapsed));
}

void MainWindow::showUploadToast() {
    showSuccessToast(studio::Localization::text("✓  Программа загружена"),
                     QStringLiteral("programUploadedToast"));
}

void MainWindow::showSuccessToast(const QString &message, const QString &objectName) {
    if (!m_uploadToast) {
        m_uploadToast = new QLabel(this);
        m_uploadToast->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_uploadToastTimer.setSingleShot(true);
        connect(&m_uploadToastTimer, &QTimer::timeout, m_uploadToast, &QWidget::hide);
    }
    m_uploadToast->setObjectName(objectName);
    m_uploadToast->setText(message);
    m_uploadToast->setStyleSheet(Theme::isLight() ?
        "QLabel {background:#e2f5e9; color:#19452e; border:1px solid #82b394; border-radius:7px; padding:9px 14px;}" :
        "QLabel {background:#203e32; color:#daf5e4; border:1px solid #497e60; border-radius:7px; padding:9px 14px;}");
    m_uploadToast->adjustSize();
    const QPoint edge = m_editors->isVisible() ? m_editors->mapTo(this, QPoint(m_editors->width(), 44))
                                               : QPoint(width(), menuBar()->height() + 46);
    m_uploadToast->move(qMax(8, edge.x() - m_uploadToast->width() - 12), edge.y());
    m_uploadToast->show();
    m_uploadToast->raise();
    m_uploadToastTimer.start(2000);
}

void MainWindow::syncWorkspaceLanguage() {
    if (!m_workspace)
        return;
    if (m_blocks) m_blocks->setActive(!m_loading && m_stack->currentIndex() == 1 && VisualProgram::isVisual(m_kind));
    const bool blocks = VisualProgram::isVisual(m_kind);
    const bool modelProgram = editing3DProgram();
    const bool zm = activePlatform() == "zmrobo";
    const auto language = activeLanguage();
    const bool ev3Python = ControllerProfile::ev3Python(editorRobotProfile(editor()), activeProgramPath());
    auto *activeDiagram = activeDiagramEditor();
    const bool sceneDiagram = modelProgram && activeDiagram;
    const auto *hardwareVisual = activeZMVisualForHardware();
    if (m_compileAction) {
        m_compileAction->setText(sceneDiagram ? studio::Localization::text("Проверить блок-схему") :
            (language == "python" && !ev3Python) ? studio::Localization::text("Проверить программу") : studio::Localization::text("Скомпилировать программу"));
        m_compileAction->setIconText(sceneDiagram || (language == "python" && !ev3Python)
            ? Localization::text("Проверить") : Localization::text("Компилировать"));
    }
    for (auto *action : findChildren<QAction *>()) {
        if (action->property("zmOnly").toBool()) action->setVisible(zm);
        if (action->property("spikeOnly").toBool()) action->setVisible(editingSpike());
        if (action->property("ev3Only").toBool()) action->setVisible(!zm && m_world->robotConfig(m_contextRobot)["controller"].toString("EV3") == "EV3");
        if (action->objectName() == "ev3LoadElfAction") action->setEnabled(!buildBusy());
        if (action->property("sourceFile").toBool()) {
            action->setEnabled(!modelProgram && language != "basic");
            action->setText(language == "python" ? studio::Localization::text("Добавить файл Python…") : language == "nxc" ? studio::Localization::text("Добавить файл NXC…") : language == "ino" ? studio::Localization::text("Добавить файл скетча…") : studio::Localization::text("Добавить файл C++…"));
        }
        if (action->property("toolSettings").toBool()) action->setText(language == "python" ? studio::Localization::text("Средства Python…") : studio::Localization::text("Компиляторы и пути…"));
        if (action->property("connectRobot").toBool()) {
            const auto controller = m_world->robotConfig(m_contextRobot)["controller"].toString();
            const bool useControllerName = controller == "NXT" || controller == "SPIKE";
            const bool vex = VexIQ::isController(controller);
            const auto label = vex ? Localization::text("Подключить VEX IQ…") : zm ? Localization::text("Подключить ZMROBO…") : useControllerName
                ? Localization::text("Подключить %1…").arg(controller) : Localization::text("Подключить EV3…");
            action->setText(label);
            action->setEnabled(language != "ino" && !m_ev3Connecting);
        }
    }
    const bool compatible = programCompatible(m_contextRobot);
    const bool ino = language == "ino";
    auto *diagram = qobject_cast<BlocksEditor *>(m_editors->currentWidget());
    const bool diagramOpen = !robotBlocksPageActive() && diagram && activeProgramPath() == diagram->property("path").toString() &&
        VisualProgram::kind(diagram->project()) == "diagram";
    const bool code = m_kind != "field" && !blocks && compatible &&
        !(ino && m_programs.value(m_contextRobot).endsWith(".rmcircuit", Qt::CaseInsensitive));
    const bool executable = !modelProgram && !buildBusy() && (hardwareVisual ? hardwareVisual->isReady() : diagramOpen ? diagram->isReady()
        : compatible && ((!activeProgramPath().isEmpty() && !blocks) || code || (ino && !m_programs.value(m_contextRobot).isEmpty()) ||
          (blocks && m_blocks && m_blocks->isReady())));
    if (auto *menu = findChild<QMenu *>("mainProgramMenu")) menu->setEnabled(!modelProgram || sceneDiagram);
    if (auto *action = findChild<QAction *>("mainSaveAction"))
        action->setText(!m_standaloneProgram.isEmpty() && m_projectPath.isEmpty() ? studio::Localization::text("Сохранить программу") : studio::Localization::text("Сохранить проект"));
    if (auto *action = findChild<QAction *>("mainSaveAsAction"))
        action->setText((diagramOpen && (!UserPaths::isDraftProject(m_projectPath) || modelProgram)) ||
                        (!m_standaloneProgram.isEmpty() && !activeProgramPath().isEmpty())
                            ? studio::Localization::text("Сохранить копию программы…") : studio::Localization::text("Сохранить проект как…"));
    if (auto *action = findChild<QAction *>("saveProgramCopyAction"))
        action->setEnabled(!activeProgramPath().isEmpty() && (editor() || activeDiagramEditor()));
    if (m_compileAction)
        m_compileAction->setEnabled(sceneDiagram ? activeDiagram->isReady() && !buildBusy() : executable);
    if (m_uploadAction) {
        const auto active = activeProgramPath();
        const auto file = hardwareVisual ? zmroboDiagramProgramName(active) : QFileInfo(active).fileName();
        const auto label = file.isEmpty()
            ? (zm ? Localization::text("Загрузка программы") : Localization::text("Загрузить на робота"))
            : Localization::text("Загрузить «%1»").arg(file);
        m_uploadAction->setToolTip(label);
        m_uploadAction->setText(QString(label).replace('&', "&&"));
        const auto *visual = activeEv3Visual();
        const auto *e6 = activeE6Visual();
        const bool visualUpload = (visual && visual->isReady() && !buildBusy() && !modelProgram &&
            (ev3VisualUploadLanguage() != "cpp" || (compatible && m_world->robotConfig(m_contextRobot)["controller"].toString() == "EV3"))) ||
            (e6 && e6->isReady() && !buildBusy() && !modelProgram &&
             (e6VisualUploadLanguage() != "python" || (zm && (compatible || hardwareVisual))));
        m_uploadAction->setEnabled(visualUpload || (executable && (activePlatform() == "vex" || ev3Python || zm || editingSpike() || QStringList{"EV3","NXT"}.contains(m_world->robotConfig(m_contextRobot)["controller"].toString("EV3")))));
    }
    refreshHardwareControls();
    refreshSimulationControls();
    const auto busyText = m_ev3Connecting ? Localization::text("Подключение EV3…") :
        buildBusy() ? Localization::text("Компиляция…") : m_running ? Localization::text("Выполнение в 2D") : QString();
    if (m_blocks) m_blocks->setBusy(!busyText.isEmpty(), busyText);
    if (diagramOpen) diagram->setBusy(!busyText.isEmpty(), busyText);
    if (m_robotSettings) m_robotSettings->setEditingEnabled(!buildBusy() && !m_running);
    refreshRobotMemory();
    if (m_speed) m_speed->setEnabled(m_unoProcesses.isEmpty());
    const QString compatibilityMessage = "Для выбранного контроллера назначь совместимую программу. Исходная программа сохранена.";
    // Choosing a controller only changes the available editor/actions. Report
    // compatibility when the user explicitly assigns or runs a program.
    if (statusBar()->currentMessage() == compatibilityMessage) statusBar()->clearMessage();
    updateFileWorkspaceControls();
    updateDiagramMenu();
}

QWidget *MainWindow::welcomePage() {
    auto *page = new QWidget;
    page->setObjectName("welcomePage");
    const bool light = Theme::isLight();
    const bool blue = Theme::isBlue();
    const auto accent = blue ? QColor(light ? "#087887" : "#41cbdb") : Theme::accent();
    const auto muted = Theme::muted().name();
    const auto colors = QApplication::palette();
    const auto surface = (light ? colors.color(QPalette::Base).lighter(106) :
                                  colors.color(QPalette::AlternateBase)).name();
    const auto hover = colors.color(QPalette::Button).name();
    const auto border = colors.color(QPalette::Mid).name();
    const bool lime = !light && !blue;
    const QString primaryText = light || lime ? "#ffffff" : "#102231";
    const QString primaryHover = lime ? QStringLiteral("#3d5845") :
        (light ? accent.darker(120).name() : accent.lighter(112).name());
    const QString primaryBackground = lime ? colors.color(QPalette::Highlight).name() : accent.name();
    const QString primaryBorder = lime ? QStringLiteral("#607f5b") : accent.name();
    page->setStyleSheet(QStringLiteral(
        "QLabel#homeBrand {font-size:36px;font-weight:600;}"
        "QLabel[role=homeSubtitle] {font-size:13px;color:%1;}"
        "QLabel[role=homeSection] {font-size:16px;font-weight:600;}"
        "QLabel[role=homeActionTitle] {font-size:15px;font-weight:600;}"
        "QLabel[role=homeDetail] {font-size:13px;color:%1;}"
        "QLabel[role=homeVersion] {font-size:11px;color:%1;border:1px solid %3;"
        " border-radius:4px;padding:3px 7px;}"
        "QPushButton[homeAction=true],QPushButton[recentProject=true],QPushButton[homeCommand=true]"
        " {background:%5;border:1px solid %3;border-radius:9px;padding:0;text-align:left;}"
        "QPushButton[homeAction=true]:hover,QPushButton[recentProject=true]:hover,"
        "QPushButton[homeCommand=true]:hover {background:%2;border-color:%4;}"
        "QPushButton[homeAction=true]:focus,QPushButton[recentProject=true]:focus,"
        "QPushButton[homeCommand=true]:focus {border-color:%4;}"
        "QPushButton[homeAction=true] QLabel,QPushButton[recentProject=true] QLabel"
        " {background:transparent;border:0;}"
        "QPushButton[homeAction=true] QLabel[role=modeIcon] {background:%2;border-radius:8px;}"
        "QPushButton[recentProject=true] QLabel[role=projectIcon] {background:%2;border-radius:7px;}"
        "QPushButton[homeAction=true]:disabled {background:%8;border-color:%3;}"
        "QPushButton[homeAction=true] QLabel:disabled {background:transparent;color:%9;}"
        "QPushButton[homeAction=true] QLabel[role=modeIcon]:disabled {background:%8;}"
        "QPushButton[homeCommand=true] {font-size:15px;font-weight:600;padding:0 14px;}"
        "QPushButton[homeCommand=true][homePrimary=true] {background:%10;color:%6;border-color:%11;}"
        "QPushButton[homeCommand=true][homePrimary=true]:hover {background:%7;}"
        "QPushButton[homeCommand=true][homePrimary=true]:focus {border:2px solid %6;}"
        "QScrollArea#homeScroll,QWidget#homeSurface {background:transparent;border:0;}"
        "QLabel[role=projectTitle] {font-size:14px;font-weight:500;}")
        .arg(muted, hover, border, accent.name(), surface, primaryText, primaryHover,
             colors.color(QPalette::AlternateBase).name(), colors.color(QPalette::Disabled, QPalette::Text).name())
        .arg(primaryBackground, primaryBorder));
    auto icon = [themeAccent = accent](const QString &kind, QColor accent = {}) {
        if (!accent.isValid()) accent = themeAccent;
        QPixmap pixels(64, 64);
        pixels.fill(Qt::transparent);
        QPainter painter(&pixels);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(2, 2);
        painter.setPen(QPen(accent, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        if (kind == "lego") {
            painter.drawRoundedRect(QRectF(6, 6, 20, 22), 3, 3);
            painter.drawLine(11, 3, 11, 6); painter.drawLine(16, 3, 16, 6); painter.drawLine(21, 3, 21, 6);
            painter.drawRoundedRect(QRectF(10, 10, 12, 7), 1, 1);
            painter.drawLine(13, 22, 19, 22); painter.drawLine(16, 19, 16, 25);
        } else if (kind == "zmrobo") {
            QPolygonF caseOutline;
            caseOutline << QPointF(5, 9) << QPointF(9, 5) << QPointF(27, 5)
                        << QPointF(27, 24) << QPointF(23, 28) << QPointF(5, 28);
            painter.drawPolygon(caseOutline);
            painter.drawRoundedRect(QRectF(8, 10, 10, 7), 1, 1);
            painter.drawLine(8, 22, 17, 22);
            for (const int y : {10, 16, 22}) painter.drawEllipse(QPointF(22.5, y), 1.2, 1.2);
        } else if (kind == "vex") {
            painter.drawRoundedRect(QRectF(5.5, 6, 21, 21), 3, 3);
            painter.drawRoundedRect(QRectF(10, 9.5, 12, 8), 1.4, 1.4);
            painter.drawLine(13.5,22,18.5,22);
            painter.drawLine(16,19.5,16,24.5);
            for (const int x : {8, 13, 19, 24}) painter.drawLine(x,3.5,x,6);
        } else if (kind == "arduino") {
            QPolygonF board;
            board << QPointF(5, 5) << QPointF(24, 5) << QPointF(28, 9)
                  << QPointF(28, 23) << QPointF(24, 27) << QPointF(5, 27);
            painter.drawPolygon(board);
            painter.drawRoundedRect(QRectF(2.5, 11.5, 7, 9), 1, 1);
            painter.drawRoundedRect(QRectF(13, 12, 10, 8), 1, 1);
            for (const int x : {12, 16, 20, 24}) {
                painter.drawPoint(x, 8); painter.drawPoint(x, 24);
            }
        } else if (kind == "schematic") {
            painter.drawRect(QRectF(10, 12.5, 12, 7));
            painter.drawLine(5.5, 16, 10, 16); painter.drawLine(22, 16, 26.5, 16);
            painter.drawEllipse(QPointF(3.5, 16), 2, 2); painter.drawEllipse(QPointF(28.5, 16), 2, 2);
        } else if (kind == "2d") {
            painter.drawRoundedRect(QRectF(3.5, 5.5, 25, 21), 2, 2);
            auto gridColour = accent;
            gridColour.setAlpha(85);
            painter.setPen(QPen(gridColour, 1));
            painter.drawLine(12, 6, 12, 26); painter.drawLine(20, 6, 20, 26);
            painter.drawLine(4, 12.5, 28, 12.5); painter.drawLine(4, 19.5, 28, 19.5);
            painter.setPen(QPen(accent, 2.1, Qt::SolidLine, Qt::RoundCap));
            QPainterPath route;
            route.moveTo(8, 21); route.cubicTo(17, 23, 15, 9, 24, 11);
            painter.drawPath(route);
        } else if (kind == "3d") {
            QPolygonF cube;
            cube << QPointF(16, 3.5) << QPointF(27, 10) << QPointF(27, 22)
                 << QPointF(16, 28.5) << QPointF(5, 22) << QPointF(5, 10);
            painter.drawPolygon(cube);
            painter.drawLine(5, 10, 16, 16.5); painter.drawLine(27, 10, 16, 16.5);
            painter.drawLine(16, 16.5, 16, 28.5);
        } else if (kind == "water") {
            for (const int y : {9, 16, 23}) {
                QPainterPath wave;
                wave.moveTo(3.5, y);
                wave.cubicTo(7.5, y - 5, 11.5, y - 5, 16, y);
                wave.cubicTo(20.5, y + 5, 24.5, y + 5, 28.5, y);
                painter.drawPath(wave);
            }
        } else if (kind == "open") {
            QPainterPath path;
            path.moveTo(4, 10); path.lineTo(4, 7); path.lineTo(13, 7); path.lineTo(16, 10);
            path.lineTo(28, 10); path.lineTo(28, 26); path.lineTo(4, 26); path.closeSubpath();
            painter.drawPath(path); painter.drawLine(4, 13, 28, 13);
        } else if (kind == "code") {
            painter.drawLine(10, 10, 4, 16); painter.drawLine(4, 16, 10, 22);
            painter.drawLine(22, 10, 28, 16); painter.drawLine(28, 16, 22, 22);
            painter.drawLine(19, 8, 13, 24);
        } else if (kind == "example") {
            painter.drawEllipse(QPointF(16, 16), 12, 12);
            QPolygonF play;
            play << QPointF(13, 10) << QPointF(22, 16) << QPointF(13, 22);
            painter.drawPolygon(play);
        } else {
            QPainterPath path;
            path.moveTo(8, 4); path.lineTo(19, 4); path.lineTo(25, 10);
            path.lineTo(25, 28); path.lineTo(8, 28); path.closeSubpath();
            painter.drawPath(path); painter.drawLine(19, 4, 19, 10); painter.drawLine(19, 10, 25, 10);
            if (kind == "new") {
                painter.drawLine(12, 18.5, 21, 18.5); painter.drawLine(16.5, 14, 16.5, 23);
            } else {
                painter.drawLine(12, 16, 21, 16); painter.drawLine(12, 21, 19, 21);
            }
        }
        painter.end();
        pixels.setDevicePixelRatio(2);
        return QIcon(pixels);
    };
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new WelcomeScrollArea;
    scroll->setObjectName("homeScroll");
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new WelcomeSurface(light);
    content->setObjectName("homeSurface");
    auto *centre = new QVBoxLayout(content);
    centre->setContentsMargins(24, 22, 24, 22);
    auto *body = new QWidget(content);
    body->setObjectName("homeContent");
    body->setMinimumWidth(0);
    body->setMaximumWidth(1364);
    body->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
    content->setContent(body);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);
    auto *brandPanel = new QWidget;
    auto *heading = new QHBoxLayout(brandPanel);
    heading->setContentsMargins(0, 0, 0, 0);
    heading->setSpacing(14);
    auto *mark = new QLabel;
    auto logo = QPixmap(QStringLiteral(":/home/logo.png")).scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    logo.setDevicePixelRatio(2);
    mark->setPixmap(logo);
    mark->setFixedSize(50, 50);
    heading->addWidget(mark);
    auto *brand = new QVBoxLayout;
    brand->setSpacing(4);
    auto *brandLine = new QHBoxLayout;
    auto *title = new QLabel("RoboMost");
    title->setObjectName("homeBrand");
    brandLine->addWidget(title);
    const auto version = QCoreApplication::applicationVersion();
    if (!version.isEmpty()) {
        auto *tag = new QLabel(version);
        tag->setObjectName("homeVersion"); tag->setProperty("role", "homeVersion");
        brandLine->addWidget(tag, 0, Qt::AlignVCenter);
    }
    brandLine->addStretch();
    brand->addLayout(brandLine);
    auto *subtitle = new QLabel(studio::Localization::text("Программирование и моделирование роботов"));
    subtitle->setProperty("role", "homeSubtitle"); subtitle->setWordWrap(true);
    brand->addWidget(subtitle);
    heading->addLayout(brand, 1);
    auto *controls = new QWidget;
    auto *actionRows = new QBoxLayout(QBoxLayout::LeftToRight, controls);
    actionRows->setContentsMargins(0, 0, 0, 0);
    actionRows->setSpacing(14);
    auto *actions = new QHBoxLayout;
    actionRows->addLayout(actions);
    actionRows->setAlignment(actions, Qt::AlignRight | Qt::AlignTop);
    actions->setSpacing(14);
    auto *overview = new QPushButton(QStringLiteral("?"));
    overview->setObjectName("homeRoboMostOverview");
    overview->setFixedSize(28, 28);
    const auto overviewTitle = presentationTitle(PresentationDeck::Overview);
    overview->setToolTip(overviewTitle);
    overview->setAccessibleName(overviewTitle);
    connect(overview, &QPushButton::clicked, this, [this] { showPresentation(PresentationDeck::Overview); });
    actions->addWidget(overview, 0, Qt::AlignTop);
    const bool english = Localization::language() == QStringLiteral("en");
    auto *changes = new QPushButton(Localization::text("Список изменений"));
    changes->setObjectName("homeChangelog");
    connect(changes, &QPushButton::clicked, this, [this, changes, english] {
        QFile source(QStringLiteral(":/home/changelog.json"));
        if (!source.open(QIODevice::ReadOnly)) return;
        QDialog dialog(this);
        dialog.setObjectName("homeChangelogDialog");
        dialog.setWindowTitle(changes->text());
        dialog.resize(640, 500);
        auto *layout = new QVBoxLayout(&dialog);
        auto *browser = new QTextBrowser(&dialog);
        browser->setObjectName("homeChangelogContent");
        QString html;
        const auto releases = QJsonDocument::fromJson(source.readAll()).array();
        for (const auto &entry : releases) {
            const auto release = entry.toObject();
            const auto version = release.value("version").toString();
            auto heading = version.toHtmlEscaped();
            if (version == QCoreApplication::applicationVersion())
                heading += QStringLiteral(" · ") + Localization::text("Установлена");
            html += QStringLiteral("<h2>%1</h2><ul>").arg(heading);
            const auto language = Localization::language();
            QStringList lines;
            const auto localized = release.value(language);
            const auto bundled = localized.isArray() ? localized.toArray() : release.value(english ? "en" : "ru").toArray();
            for (const auto &line : bundled) lines.append(Localization::text(line.toString()));
#if defined(Q_OS_WIN) || defined(ROBOMOST_BUILD_UPDATE_TESTS)
            // The original signed 1.1.0 feed contains superseded copy.
            // Keep the corrected localized history even on upgraded Windows installations.
            if (version != "1.1.0") {
                const auto saved = updates::cachedReleaseNotes(version, language, updates::pinnedKey());
                if (!saved.isEmpty() && (version != "1.0.0" || saved.size() >= lines.size()))
                    lines = saved;
            }
#endif
            for (const auto &line : lines)
                html += QStringLiteral("<li>%1</li>").arg(line.toHtmlEscaped());
            html += QStringLiteral("</ul>");
        }
        browser->setHtml(html);
        layout->addWidget(browser);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(buttons);
        dialog.exec();
    });
    actions->addWidget(changes, 0, Qt::AlignTop);
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX) || defined(Q_OS_MACOS) || defined(ROBOMOST_BUILD_UPDATE_TESTS)
    if (auto *action = studio::updates::versionAction(this)) {
        auto *updates = new QPushButton(Localization::text("Проверить обновления"));
        updates->setObjectName("homeCheckUpdates");
        updates->setEnabled(action->isEnabled());
        connect(action, &QAction::enabledChanged, updates, &QPushButton::setEnabled);
        connect(updates, &QPushButton::clicked, action, &QAction::trigger);
        actions->addWidget(updates, 0, Qt::AlignTop);
    }
#endif
    auto *settingsActions = new QHBoxLayout;
    settingsActions->setSpacing(14);
    actionRows->addLayout(settingsActions);
    actionRows->setAlignment(settingsActions, Qt::AlignRight | Qt::AlignTop);
    if(!account201)account201=new LocalAccount(this,[this]{applyTheme();});
    auto *accountButton = new QPushButton(Localization::text("Вход"));
    connect(accountButton,&QPushButton::clicked,this,[this]{account201->open(this);});

    auto *preferences = new QPushButton(Localization::text("Настройки…"));
    preferences->setObjectName("homeSettings");
    connect(preferences, &QPushButton::clicked, this, [this] {
        if (auto *action = findChild<QAction *>("applicationSettings")) action->trigger();
    });
    settingsActions->addWidget(preferences, 0, Qt::AlignTop);
    auto *appearance = new QPushButton(studio::Localization::text("Оформление"));
    appearance->setObjectName("homeTheme");
    auto *appearanceMenu = new QMenu(appearance);
    addAppearanceMenus(appearanceMenu);
    appearance->setMenu(appearanceMenu);
    settingsActions->addWidget(appearance, 0, Qt::AlignTop);
    settingsActions->addWidget(accountButton,0,Qt::AlignTop);
    account201->attach(accountButton,appearance);
    auto *header = new WelcomeHeader(brandPanel, controls);
    layout->addWidget(header);

    auto *commands = new WelcomeCardGrid(3, 171);
    auto command = [&](const QString &name, const QString &text, const QString &symbol,
                       bool primary, std::function<void()> callback) {
        const auto label = Localization::displayText(text);
        auto *choice = new QPushButton(label);
        choice->setObjectName(name);
        choice->setAccessibleName(label);
        choice->setProperty("homeCommand", true);
        choice->setProperty("homePrimary", primary);
        choice->setIcon(icon(symbol, primary ? QColor(primaryText) : accent));
        choice->setIconSize(QSize(22, 22));
        choice->setMinimumWidth(0);
        choice->setCursor(Qt::PointingHandCursor);
        choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        connect(choice, &QPushButton::clicked, choice, std::move(callback));
        commands->addCard(choice);
    };
    command("homeNewProject", "Создать проект", "new", true, [this] { newProject(); });
    command("homeOpenProject", "Открыть проект…", "open", false, [this] { openProjectDialog(); });
    command("homeOpenProgram", "Открыть программу…", "code", false, [this] { openStandaloneProgramDialog(); });
    layout->addWidget(commands);

    auto *modes = new WelcomeCardGrid(3, 220);
    modes->setObjectName("homeModes");
    const QHash<QString, QPair<QString, QColor>> artwork{
        {"lego", {"lego-ev3", QColor("#53616a")}},
        {"zmrobo", {"zmrobo-mecanum", QColor("#53616a")}},
        {"vex", {"vex-sprint", QColor("#53616a")}},
        {"arduino", {"arduino-uno", QColor("#53616a")}},
        {"2d", {light ? "model-2d-light" : "model-2d-dark", QColor("#52616a")}},
        {"3d", {"model-3d-big-journey", QColor("#53616a")}},
        {"forma", {"roboforma-e7", QColor("#52616a")}},
        {"water", {"aqua-pool", QColor("#53616a")}}
    };
    auto makeCard = [&](const QString &name, const QString &text, const QString &detail,
                        const QString &symbol, std::function<void()> callback) {
        const auto label = Localization::displayText(text);
        const auto summary = Localization::displayText(detail);
        const auto layer = artwork.value(symbol);
        auto *choice = new WelcomeArtworkButton(layer.first, layer.second, light);
        choice->setObjectName(name);
        choice->setProperty("homeAction", true);
        choice->setAccessibleName(label);
        choice->setAccessibleDescription(summary);
        choice->setCursor(Qt::PointingHandCursor);
        choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        auto *row = new QHBoxLayout(choice);
        row->setContentsMargins(16, 14, 16, 14);
        row->setSpacing(16);
        auto *art = new QLabel;
        art->setProperty("role", "modeIcon");
        auto modeIcon = icon(symbol);
        if (symbol == "forma") {
            const QIcon mark(QDir(ApplicationPaths::dataDirectory()).filePath("resources/roboforma/app/mark.svg"));
            modeIcon = mark.pixmap(34, 34).isNull() ? icon("3d") : mark;
        }
        art->setPixmap(modeIcon.pixmap(34, 34));
        art->setFixedSize(46, 46);
        art->setAlignment(Qt::AlignCenter);
        row->addWidget(art, 0, Qt::AlignVCenter);
        auto *textArea = new QWidget(choice);
        textArea->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *words = new QVBoxLayout(textArea);
        words->setContentsMargins(0, 0, 0, 0);
        words->setSpacing(4);
        words->setAlignment(Qt::AlignVCenter);
        auto *caption = new QLabel(label);
        caption->setProperty("role", "homeActionTitle");
        caption->setWordWrap(true);
        words->addWidget(caption);
        auto *description = new QLabel(summary);
        description->setProperty("role", "homeDetail");
        description->setWordWrap(true);
        words->addWidget(description);
        row->addWidget(textArea, 1);
        row->addStretch();
        choice->setContent(textArea, caption, description, art, modeIcon);
        for (auto *label : choice->findChildren<QLabel *>()) label->setAttribute(Qt::WA_TransparentForMouseEvents);
        connect(choice, &QPushButton::clicked, choice, std::move(callback));
        return choice;
    };
    using InstalledComponents::Component;
    const auto addComponentCard = [modes](QPushButton *card, Component component) {
        if (!InstalledComponents::available(component)) {
            const auto reason = InstalledComponents::unavailableReason(component);
            card->setEnabled(false);
            card->setToolTip(reason);
            card->setAccessibleDescription(reason);
            for (auto *label : card->findChildren<QLabel *>()) {
                if (label->property("role") != "modeIcon") continue;
                auto *opacity = new QGraphicsOpacityEffect(label);
                opacity->setOpacity(0.45);
                label->setGraphicsEffect(opacity);
            }
        }
        modes->addCard(card);
    };
    addComponentCard(makeCard("homeCreateProject", "LEGO Mindstorms", "EV3, NXT и SPIKE", "lego",
                              [this] { newPlatformProject("ev3"); }), Component::Lego);
    addComponentCard(makeCard("homeZMROBO", "ZMROBO", "E6, M6 и E7", "zmrobo",
                              [this] { newPlatformProject("zmrobo"); }), Component::Zmrobo);
    addComponentCard(makeCard("homeVexIQ", "VEX IQ", "IQ 1, IQ 2", "vex",
                              [this] { newPlatformProject("vex"); }), Component::VexIQ);
    addComponentCard(makeCard("homeArduinoCircuits", "Arduino — схемы", "Сборка цепей для Uno, Nano и Mega", "arduino",
                              [this] { newPlatformProject("arduino"); }), Component::Arduino);
    modes->addCard(makeCard("homeCreateField", "2D-модель", "Поле и трассы для роботов", "2d",
                            [this] { open2D(); }));
    addComponentCard(makeCard("homeOpen3D", "3D-модель", "Пространственные полигоны и физика", "3d",
                              [this] { open3D(); }), Component::Simulation3D);
    addComponentCard(makeCard("homeWaterPolygons", "Аквароботы", "Водные полигоны и испытания в бассейне", "water",
                              [this] { chooseWaterRobot(); }), Component::Aquarobots);
    addComponentCard(makeCard("homeRoboForma", "Конструктор роботов", "Сборка, инструкции и запуск в 3D", "forma",
                              [this] { openForma(); }), Component::RoboForma);
    layout->addWidget(modes);

    auto *recent = new WelcomeCardGrid(2, 268);
    recent->setObjectName("homeRecentPane");
    const auto controllers = QSettings().value("projects/recentControllers").toMap();
    const auto projects = recentProjectPaths();
    for (const auto &path : projects) {
        const QFileInfo info(path);
        const auto presentation = recentProjectPresentation(info, controllers);
        const auto fullPath = QDir::toNativeSeparators(info.absoluteFilePath());
        const auto description = presentation.type.isEmpty() ? fullPath : presentation.type + '\n' + fullPath;
        auto *choice = new QPushButton;
        choice->setProperty("recentProject", true);
        choice->setProperty("projectPath", path);
        choice->setMinimumWidth(0);
        choice->setCursor(Qt::PointingHandCursor);
        choice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        choice->setAccessibleName(info.completeBaseName());
        choice->setAccessibleDescription(description);
        choice->setToolTip(description);
        auto *row = new QHBoxLayout(choice);
        row->setContentsMargins(14, 8, 14, 8);
        row->setSpacing(12);
        const auto projectIcon = presentation.icon.isEmpty() ? QIcon() :
            QIcon(QStringLiteral(":/home/project-icons/%1.png").arg(presentation.icon));
        auto *art = new QLabel;
        art->setObjectName("homeRecentIcon");
        art->setProperty("role", "projectIcon");
        const auto recentIcon = projectIcon.isNull() ? icon("file") : projectIcon;
        art->setProperty("sourceIcon", recentIcon);
        art->setPixmap(recentIcon.pixmap(32, 32));
        art->setAlignment(Qt::AlignCenter);
        art->setFixedSize(40, 40);
        row->addWidget(art);
        auto *words = new QVBoxLayout;
        words->setSpacing(3);
        auto *name = new WelcomePathLabel(info.completeBaseName());
        name->setProperty("role", "projectTitle");
        words->addWidget(name);
        words->addWidget(new WelcomePathLabel(fullPath));
        row->addLayout(words, 1);
        for (auto *label : choice->findChildren<QLabel *>()) label->setAttribute(Qt::WA_TransparentForMouseEvents);
        connect(choice, &QPushButton::clicked, this, [this, path] { openProject(path); });
        if (info.suffix().compare("robomost", Qt::CaseInsensitive) == 0) {
            choice->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(choice, &QPushButton::customContextMenuRequested, this, [this, choice, path](const QPoint &position) {
                QMenu menu(choice);
                auto *remove = menu.addAction(studio::Localization::text("Удалить проект…"));
                if (menu.exec(choice->mapToGlobal(position)) == remove) deleteRecentProject(path);
            });
        }
        recent->addCard(choice);
    }
    QWidget *recentHeader = nullptr;
    QToolButton *recentMore = nullptr;
    if (!projects.isEmpty()) {
        recentHeader = new QWidget;
        auto *recentHeading = new QHBoxLayout(recentHeader);
        recentHeading->setContentsMargins(0, 0, 0, 0);
        auto *recentTitle = new QLabel(studio::Localization::text("Недавние проекты"));
        recentTitle->setObjectName("homeRecentTitle");
        recentTitle->setProperty("role", "homeSection");
        recentHeading->addWidget(recentTitle, 1);
        recentMore = new QToolButton(recentHeader);
        recentMore->setObjectName("homeAllRecent");
        recentMore->setText(Localization::text("Все проекты"));
        recentMore->setPopupMode(QToolButton::InstantPopup);
        auto *allProjects = new QMenu(recentMore);
        for (const auto &path : projects) {
            auto *action = allProjects->addAction(QFileInfo(path).completeBaseName());
            action->setToolTip(QDir::toNativeSeparators(path));
            connect(action, &QAction::triggered, this, [this, path] { openProject(path); });
        }
        recentMore->setMenu(allProjects);
        recentHeading->addWidget(recentMore);
        layout->addWidget(recentHeader);
        layout->addWidget(recent);
    } else {
        delete recent;
        recent = nullptr;
    }
    auto *bodyRow = new QHBoxLayout;
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->addStretch(); bodyRow->addWidget(body, 1); bodyRow->addStretch();
    centre->addLayout(bodyRow);
    centre->addStretch();
    scroll->setWidget(content); outer->addWidget(scroll);
    scroll->setViewportLayout([=](QSize viewport) {
        const int horizontalMargin = qBound(10, viewport.width() / 55, 32);
        const int verticalMargin = qBound(6, viewport.height() / 52, 24);
        const int gap = qBound(6, viewport.height() / 67, 18);
        centre->setContentsMargins(horizontalMargin, verticalMargin, horizontalMargin, verticalMargin);
        layout->setSpacing(gap);
        commands->setSpacing(gap);
        modes->setSpacing(gap);
        if (recent) recent->setSpacing(gap);

        const bool compact = viewport.height() < 630;
        const int emblem = compact ? 38 : 50;
        mark->setFixedSize(emblem, emblem);
        mark->setPixmap(logo.scaled(emblem * 2, emblem * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        title->setStyleSheet(compact ? QStringLiteral("font-size:26px;") : QString());
        const int actionHeight = qBound(34, viewport.height() / 16, 52);
        commands->setCardHeight(actionHeight);
        for (auto *card : commands->cards()) {
            auto *button = static_cast<QPushButton *>(card);
            const int size = qBound(16, actionHeight / 2, 22);
            button->setIconSize(QSize(size, size));
        }

        // Budget against the whole recent grid, including every row and gap.
        const int scrollbar = scroll->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, scroll);
        const int width = qBound(1, viewport.width() - horizontalMargin * 2 - scrollbar,
                                 body->maximumWidth());
        const bool stacked = actions->sizeHint().width() + settingsActions->sizeHint().width() + 14 > width;
        actionRows->setDirection(stacked ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        actionRows->setSpacing(stacked ? 6 : 14);
        int remaining = viewport.height() - verticalMargin * 2 - gap * 2
            - header->heightAtWidth(width) - commands->heightAtWidth(width, actionHeight);
        const int minimumModeHeight = compact ? 48 : 86;
        if (recentHeader) {
            const int titleHeight = qMax(23, recentMore->sizeHint().height());
            recentHeader->setFixedHeight(titleHeight);
            remaining -= titleHeight + gap;
            const int recentHeight = qBound(34, viewport.height() / 15, 58);
            const int budget = remaining - modes->heightAtWidth(width, minimumModeHeight) - gap;
            int visible = recent->cards().size();
            while (visible > 0 && recent->heightAtWidth(width, recentHeight, visible) > budget) --visible;
            recent->setVisibleCount(visible);
            recent->setVisible(visible > 0);
            recentMore->setVisible(visible < recent->cards().size());
            if (visible > 0) remaining -= recent->heightAtWidth(width, recentHeight, visible) + gap;
            recent->setCardHeight(recentHeight);
            for (auto *card : recent->cards()) {
                const int size = qBound(22, recentHeight - 14, 40);
                card->layout()->setContentsMargins(10, 4, 10, 4);
                auto *art = card->findChild<QLabel *>("homeRecentIcon");
                art->setFixedSize(size, size);
                art->setPixmap(art->property("sourceIcon").value<QIcon>().pixmap(size - 6, size - 6));
                for (auto *label : card->findChildren<QLabel *>())
                    if (label->property("role") == "homeDetail") label->setVisible(recentHeight >= 47);
            }
        }
        modes->setCardHeight(modes->heightForSpace(width, remaining, minimumModeHeight, 234));
    });
    return page;
}
void MainWindow::refreshWelcome() {
    auto *old = m_stack->widget(0);
    auto *current = m_stack->currentWidget();
    QSignalBlocker guard(m_stack);
    m_stack->removeWidget(old);
    auto *page = welcomePage();
    m_stack->insertWidget(0, page);
    m_stack->setCurrentWidget(current == old ? page : current);
    old->deleteLater();
}

QWidget *MainWindow::simulationPage() {
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(6, 6, 6, 6);
    l->setSpacing(6);
    auto *fieldSide = new QWidget;
    auto *fieldLayout = new QVBoxLayout(fieldSide);
    fieldLayout->setContentsMargins(0, 0, 0, 0);
    fieldLayout->setSpacing(6);
    auto *bar = new QHBoxLayout;
    bar->setObjectName("simulationHeader");
    bar->setSpacing(6);
    m_mode = new QComboBox;
    m_mode->setObjectName("fieldsMode");
    m_mode->addItem(studio::Localization::text("Мои полигоны"), "polygons");
    m_mode->addItem(studio::Localization::text("Задания"), "tasks");
    m_mode->addItem(studio::Localization::text("Соревнования"), "competitions");
    m_mode->setCurrentIndex(m_mode->findData("tasks"));
    bar->addWidget(m_mode);
    m_preset = new QComboBox;
    m_preset->setObjectName("fieldPreset");
    m_preset->setMinimumContentsLength(10);
    m_preset->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    bar->addWidget(m_preset, 1);
    button("Загрузить", bar, [this] { loadPreset(); })->setObjectName("loadFieldPreset");
    button("Новый вариант", bar, [this] { loadNextFieldVariant(); })->setObjectName("newFieldVariant");
    button("В мои полигоны", bar, [this] { copyFieldToPersonal(); })->setObjectName("copyToPersonal");
    button("Удалить", bar, [this] { removePersonalField(); })->setObjectName("removePersonalField");
    button("Пустое поле", bar, [this] { clearField(); })->setObjectName("clearField");
    auto *settings = new QToolButton(w);
    settings->setText(studio::Localization::text("Настройки 2D"));
    settings->setObjectName("simulationViewOptions");
    settings->setPopupMode(QToolButton::InstantPopup);
    auto *settingsMenu = new QMenu(settings);
    settings->setMenu(settingsMenu);
    auto *optionWidgets = new QWidget;
    auto *options = new QVBoxLayout(optionWidgets);
    options->setContentsMargins(10, 6, 10, 6);
    auto *settingsAction = new QWidgetAction(settingsMenu);
    settingsAction->setDefaultWidget(optionWidgets);
    settingsMenu->addAction(settingsAction);
    bar->addWidget(settings);
    auto *grid = new QCheckBox(studio::Localization::text("Сетка"));
    grid->setChecked(true);
    options->addWidget(grid);
    connect(grid, &QCheckBox::toggled, m_canvas, &Canvas::setGrid);
    auto *snap = new QCheckBox(studio::Localization::text("Привязка 10 см"));
    options->addWidget(snap);
    connect(snap, &QCheckBox::toggled, m_canvas, &Canvas::setSnap);
    m_fieldLock = new QCheckBox(studio::Localization::text("Блокировка элементов"));
    options->addWidget(m_fieldLock);
    connect(m_fieldLock, &QCheckBox::toggled, this, [this](bool enabled) {
        m_canvas->setLocked(enabled);
        m_world->setFieldLocked(enabled);
    });
    m_regions = new QCheckBox(studio::Localization::text("Регионы"));
    m_regions->setChecked(false);
    options->addWidget(m_regions);
    connect(m_regions, &QCheckBox::toggled, m_canvas, &Canvas::setShowRegions);
    connect(m_canvas, &Canvas::showRegionsChanged, m_regions, &QCheckBox::setChecked);
    m_realism = new QCheckBox(studio::Localization::text("Реалистичность"));
    options->addWidget(m_realism);
    connect(m_realism, &QCheckBox::toggled, this, [this](bool v) { m_world->setRealistic(v); });
    m_wear = new QSlider(Qt::Horizontal);
    m_wear->setRange(0, 100);
    m_wear->setValue(25);
    m_wear->setMinimumWidth(85);
    m_wear->setToolTip(studio::Localization::text("Изношенность, %"));
    auto *wearRow = new QHBoxLayout;
    wearRow->addWidget(new QLabel(studio::Localization::text("Изношенность")));
    wearRow->addWidget(m_wear, 1);
    options->addLayout(wearRow);
    connect(m_wear, &QSlider::valueChanged, this, [this](int v) {
        if (m_loading) return;
        if (activePlatform() == "zmrobo" && m_contextRobot >= 0) m_world->setRobotWear(m_contextRobot, v);
        else m_world->setWear(v);
    });
    auto *dirtRow = new QHBoxLayout;
    const auto dirtLabel = Localization::text("Загрязнение полигона");
    auto *dirtCaption = new QLabel(dirtLabel);
    m_fieldDirt = new QSpinBox;
    m_fieldDirt->setObjectName("fieldDirt");
    m_fieldDirt->setAccessibleName(dirtLabel);
    m_fieldDirt->setRange(0, 100);
    m_fieldDirt->setSuffix(QStringLiteral(" %"));
    m_fieldDirt->setKeyboardTracking(false);
    dirtCaption->setBuddy(m_fieldDirt);
    dirtRow->addWidget(dirtCaption, 1);
    dirtRow->addWidget(m_fieldDirt);
    options->addLayout(dirtRow);
    connect(m_fieldDirt, qOverload<int>(&QSpinBox::valueChanged), this,
            [this](int value) { if (!m_loading) m_world->setFieldDirt(value); });
    m_speed = new QComboBox;
    for (int n : {1, 2, 4, 8})
        m_speed->addItem(QString::number(n) + "×", n);
    m_speed->setToolTip(studio::Localization::text("Скорость симуляции"));
    bar->addWidget(m_speed);
    connect(m_speed, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this] { m_factor = m_speed->currentData().toDouble(); });
    fieldLayout->addLayout(bar);
    auto *body = new QSplitter(Qt::Horizontal);
    body->setObjectName("simulationToolsSplitter");
    body->setChildrenCollapsible(false);
    body->setHandleWidth(7);
    auto *toolContent = new QWidget;
    auto *tools = new QVBoxLayout(toolContent);
    tools->setContentsMargins(5, 2, 5, 2);
    tools->setSpacing(6);
    auto *group = new QButtonGroup(w);
    group->setExclusive(true);
    auto *toolGrid = new QGridLayout;
    toolGrid->setSpacing(4);
    const QList<QPair<QString, QString>> names = {{"Выбор / перемещение", "select"},
                                                  {"Стена", "wall"},
                                                  {"Кривая стена", "curvedWall"},
                                                  {"Линия", "line"},
                                                  {"Кривая Безье", "curve"},
                                                  {"Прямоугольник", "rect"},
                                                  {"Эллипс", "circle"},
                                                  {"Банка", "can"},
                                                  {"Мяч", "ball"},
                                                  {"Регион — прямоугольник", "zone"},
                                                  {"Регион — эллипс", "zoneEllipse"}};
    int toolIndex = 0;
    for (auto pair : names) {
        auto *b = new QToolButton;
        b->setIcon(drawingIcon(pair.second));
        b->setStyleSheet("padding:4px 3px;");
        b->setIconSize(QSize(29, 29));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        static const QMap<QString, QString> labels{{"select", "Выбор"}, {"wall", "Стена"},
            {"curvedWall", "Кривая стена"}, {"line", "Линия"}, {"curve", "Кривая"}, {"rect", "Прямоуг."}, {"circle", "Эллипс"},
            {"can", "Банка"}, {"ball", "Мяч"}, {"zone", "Регион"}, {"zoneEllipse", "Область"}};
        b->setText(labels.value(pair.second));
        b->setMinimumSize(88, 62);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setToolTip(pair.first);
        b->setCheckable(true);
        b->setProperty("tool", pair.second);
        group->addButton(b);
        toolGrid->addWidget(b, toolIndex / 2, toolIndex % 2);
        ++toolIndex;
        connect(b, &QToolButton::clicked, this, [this, tool = pair.second] {
            m_canvas->setTool(tool);
            if (tool != "select")
                m_canvas->showToolProperties();
        });
        if (pair.second == "select")
            b->setChecked(true);
    }
    tools->addLayout(toolGrid);
    auto *history = new QHBoxLayout;
    auto *undo = button({}, history, [this] { m_canvas->undo(); });
    auto *redo = button({}, history, [this] { m_canvas->redo(); });
    for (auto *control : {undo, redo}) {
        const auto tool = control == undo ? QString("undo") : QString("redo");
        control->setObjectName(tool == "undo" ? "fieldUndo" : "fieldRedo");
        control->setProperty("drawingHistory", tool);
        control->setIcon(drawingIcon(tool));
        control->setIconSize(QSize(32, 32));
        control->setMinimumHeight(42);
        control->setToolTip(tool == "undo" ? studio::Localization::text("Отменить") : studio::Localization::text("Повторить"));
    }
    tools->addLayout(history);
    button("Фон…", tools, [this] {
        auto p = QFileDialog::getOpenFileName(this, studio::Localization::text("Фон поля"), {}, "Изображения (*.png *.jpg *.bmp)");
        if (!p.isEmpty())
            m_canvas->setBackgroundImage(p);
    });
    m_simulationErrorLabel = new QLabel;
    m_simulationErrorLabel->setObjectName("simulationError");
    m_simulationErrorLabel->setAccessibleName(tr("Ошибка запуска или выполнения программы"));
    m_simulationErrorLabel->setTextFormat(Qt::PlainText);
    m_simulationErrorLabel->setWordWrap(true);
    m_simulationErrorLabel->setStyleSheet(Theme::isLight() ? "color:#982823; padding:4px;"
                                                         : "color:#ffaaa3; padding:4px;");
    m_simulationErrorLabel->hide();
    tools->addWidget(m_simulationErrorLabel);
    tools->addStretch();
    auto *toolScroll = new QScrollArea;
    toolScroll->setWidget(toolContent);
    toolScroll->setWidgetResizable(true);
    toolScroll->setFrameShape(QFrame::NoFrame);
    toolScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *toolRail = new QWidget;
    toolRail->setMinimumWidth(196);
    auto *railLayout = new QVBoxLayout(toolRail);
    railLayout->setContentsMargins(0, 0, 0, 0);
    railLayout->setSpacing(5);
    railLayout->addWidget(toolScroll, 1);
    body->addWidget(toolRail);
    body->addWidget(m_canvas);
    auto *runControls = new QWidget(toolRail);
    runControls->setObjectName("simulationRunControls");
    auto *runRow = new QHBoxLayout(runControls);
    runRow->setContentsMargins(0, 0, 0, 0);
    runRow->setSpacing(6);
    const auto addRunControl = [runRow](const QString &name, const QString &label, const QString &tip,
                                       std::function<void()> run) {
        auto *control = button({}, runRow, std::move(run));
        control->setObjectName(name);
        control->setAccessibleName(label);
        control->setToolTip(tip);
        control->setFixedSize(42, 42);
        control->setIconSize(QSize(24, 24));
    };
    addRunControl("simulationStart", "Запустить программу", "Запустить программу в 2D · Ctrl+F5",
                  [this] { if (m_runAction) m_runAction->trigger(); });
    addRunControl("simulationStop", "Остановить программу", "Остановить программу · Shift+F5",
                  [this] { if (m_stopAction) m_stopAction->trigger(); });
    addRunControl("simulationReset", "На старт", "На старт", [this] {
        stop();
        m_world->reset();
        // Fitting the field is a separate action. Keep the current pan and zoom.
        updateMonitor();
    });
    addRunControl("simulationGraphs", "Графики", "Графики показаний", [this] { showGraphs(); });
    styleSimulationControls(runControls);
    railLayout->addWidget(runControls, 0, Qt::AlignHCenter);
    m_simulationTimeLabel = new QLabel;
    m_simulationTimeLabel->setObjectName("simulationTime");
    m_simulationTimeLabel->setAlignment(Qt::AlignCenter);
    m_simulationTimeLabel->setToolTip(tr("Время симуляции с начала запуска"));
    railLayout->addWidget(m_simulationTimeLabel);
    updateSimulationTimeLabel();
    button("Вписать поле", railLayout, [this] { m_canvas->fitToView(); })
        ->setObjectName("simulationFitField");
    m_taskLabel = new QLabel(studio::Localization::text("Свободный полигон"));
    m_taskLabel->setAlignment(Qt::AlignCenter);
    m_taskLabel->setWordWrap(true);
    railLayout->addWidget(m_taskLabel);
    body->setStretchFactor(1, 1);
    body->setSizes({210, 690});
    body->restoreState(QSettings().value("workspace/2D/toolsSplitter").toByteArray());
    connect(body, &QSplitter::splitterMoved, this, [body] {
        QSettings().setValue("workspace/2D/toolsSplitter", body->saveState());
    });
    fieldLayout->addWidget(body, 1);
    auto *split = new QSplitter;
    split->setObjectName("simulationWorkspaceSplitter");
    split->setChildrenCollapsible(false);
    split->setHandleWidth(7);
    split->addWidget(fieldSide);
    auto *panel = new QTabWidget;
    panel->setMinimumWidth(290);
    panel->setStyleSheet("QTabBar::tab {padding:8px 5px;}");
    m_robotPanel = panel;
    m_robotCombo = new QComboBox;
    m_robotCombo->setObjectName("robotPicker");
    m_robotCombo->setMinimumContentsLength(8);
    m_robotCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    connect(m_robotCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        const int id = m_robotCombo->currentIndex() < 0 ? -1 : m_robotCombo->currentData().toInt();
        m_canvas->setSelectedRobot(id);
        switchProgramContext(id);
        refreshConfiguration();
    });
    auto *values = new QWidget;
    auto *vl = new QVBoxLayout(values);
    m_readings = new QTableWidget(0, 2);
    m_readings->setHorizontalHeaderLabels({studio::Localization::text("Канал"), studio::Localization::text("Значение")});
    m_readings->verticalHeader()->hide();
    m_readings->horizontalHeader()->setStretchLastSection(true);
    m_readings->setEditTriggers(QAbstractItemView::NoEditTriggers);
    vl->addWidget(m_readings);
    button("Прочитать показания", vl, [this] { updateMonitor(); });
    panel->addTab(values, studio::Localization::text("Показания"));
    m_robotConfiguration = configurationPage();
    panel->addTab(m_robotConfiguration, studio::Localization::text("Робот"));
    m_robotMemory = new MemoryGrid([this](const QJsonObject &cells) {
        if (m_robotCombo->currentIndex() < 0 || m_running || !m_processes.isEmpty()) return;
        const int id = m_robotCombo->currentData().toInt();
        const auto path = robotProgramFile(id);
        if (!path.isEmpty()) setProgramCells(path, cells);
        else {
            m_world->setInitialCells(id, cells, true);
            m_dirty = true;
        }
    });
    m_robotMemory->setObjectName("robotMemoryGrid");
    panel->addTab(m_robotMemory, studio::Localization::text("Ячейки"));
    m_brick = new BrickWidget;
    m_controllerStack = new QStackedWidget;
    m_controllerStack->addWidget(m_brick);
    m_controllerConsole = new ControllerConsole;
    m_controllerStack->addWidget(m_controllerConsole);
    connect(m_controllerConsole, &ControllerConsole::buttonChanged, this, [this](int bit, bool pressed) { m_world->setButton(m_controllerConsole->robotId(), bit, pressed); });
    m_controllerStack->hide();
    connect(m_brick, &BrickWidget::buttonChanged, this,
            [this](int bit, bool on) { m_world->setButton(m_brick->robotId(), bit, on); });
    auto *taskPage = new QWidget;
    auto *tl = new QVBoxLayout(taskPage);
    m_taskInfo = new QTextBrowser;
    m_taskInfo->setOpenExternalLinks(false);
    tl->addWidget(m_taskInfo);
    m_training = new QCheckBox(studio::Localization::text("Отключить ограничения (без баллов)"));
    tl->addWidget(m_training);
    connect(m_training, &QCheckBox::toggled, this, [this](bool enabled) {
        if (!m_processes.isEmpty()) {
            QSignalBlocker block(m_training);
            m_training->setChecked(!enabled);
            return;
        }
        auto scene = m_world->scene();
        scene["training"] = enabled;
        m_world->editScene(scene);
    });
    button("Редактор задания…", tl, [this] { editTask(); });
    button("Проверить условия", tl, [this] {
        m_world->step(.001);
        updateMonitor();
    });
    panel->addTab(taskPage, studio::Localization::text("Задание"));
    m_robotProgramPanel = new QWidget;
    auto *program = new QVBoxLayout(m_robotProgramPanel);
    m_robotProgramStatus = new QLabel;
    m_robotProgramStatus->setWordWrap(true);
    program->addWidget(m_robotProgramStatus);
    button("Создать программу…", program, [this] { assignProgram(RobotProgramAction::Create); })
        ->setObjectName("robotCreateProgram2D");
    button("Открыть программу…", program, [this] { assignProgram(RobotProgramAction::Open); });
    button("Создать из блоков", program, [this] { assignProgram(RobotProgramAction::Blocks); })->setObjectName("robotProgramBlocks");
    button("Создать блок-схему", program, [this] { assignProgram(RobotProgramAction::Diagram); })->setObjectName("robotProgramDiagram");
    button("Открыть в редакторе", program, [this] { showRobotProgram2D(m_robotCombo->currentData().toInt()); })
        ->setObjectName("robotEditProgram2D");
    button("Убрать программу", program, [this] { removeRobotProgram2D(m_robotCombo->currentData().toInt()); })
        ->setObjectName("robotUnbindProgram2D");
    button("Готово", program, [this] { m_robotProgramPanel->hide(); });
    program->setContentsMargins(2, 2, 2, 6);
    auto *configurationBody = qobject_cast<QScrollArea *>(m_robotConfiguration)->widget();
    auto *configurationLayout = qobject_cast<QVBoxLayout *>(configurationBody->layout());
    configurationLayout->insertWidget(1, m_robotProgramPanel);
    m_robotProgramPanel->hide();
    m_controllerStack->setParent(configurationBody);
    configurationLayout->insertWidget(configurationLayout->indexOf(configurationBody->findChild<QPushButton *>("fieldControllerButton")) + 1, m_controllerStack);
    m_fieldOutput = new QPlainTextEdit;
    m_fieldOutput->setReadOnly(true);
    m_fieldOutput->setObjectName("fieldOutput");
    panel->addTab(m_fieldOutput, studio::Localization::text("Вывод"));
    panel->setCurrentWidget(m_robotConfiguration);
    auto *robotSide = new QWidget;
    robotSide->setMinimumWidth(290);
    auto *side = new QVBoxLayout(robotSide);
    side->setContentsMargins(0, 0, 0, 0);
    auto *robotPickerRow = new QHBoxLayout;
    robotPickerRow->addWidget(m_robotCombo, 1);
    auto *add = button("+", robotPickerRow, [this] { addRobot(); });
    add->setObjectName("addFieldRobot");
    add->setToolTip(studio::Localization::text("Добавить робота"));
    add->setAccessibleName(studio::Localization::text("Добавить робота"));
    auto *remove = button("−", robotPickerRow, [this] { removeSelectedRobot(); });
    remove->setObjectName("removeFieldRobot");
    remove->setToolTip(studio::Localization::text("Убрать робота"));
    remove->setAccessibleName(studio::Localization::text("Убрать робота"));
    side->addLayout(robotPickerRow);
    side->addWidget(panel, 1);
    split->addWidget(robotSide);
    split->setStretchFactor(0, 1);
    split->setSizes({900, 340});
    split->restoreState(QSettings().value("workspace/2D/workspaceSplitter").toByteArray());
    connect(split, &QSplitter::splitterMoved, this, [split] {
        QSettings().setValue("workspace/2D/workspaceSplitter", split->saveState());
    });
    l->addWidget(split, 1);
    connect(m_mode, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        refreshFieldCatalogue();
        if (!m_loading)
            loadPreset();
    });
    connect(m_preset, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { refreshVariants(); });
    refreshFieldCatalogue();
    connect(m_canvas, &Canvas::toolChanged, group, [group](const QString &tool) {
        for (auto *b : group->buttons())
            b->setChecked(b->property("tool").toString() == tool);
    });
    return w;
}

QWidget *MainWindow::configurationPage() {
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(8, 7, 8, 7);
    button("Программа робота…", l, [this] {
        m_robotProgramPanel->setVisible(!m_robotProgramPanel->isVisible());
    })->setObjectName("robotProgramButton");
    button("Устройства и порты…", l, [this] { configurePorts(); })->setObjectName("robotPortSettings");
    button("Принципиальная схема", l, [this] { showUno2DSchematic(m_robotCombo->currentData().toInt()); })
        ->setObjectName("openUno2DSchematic");
    button("Экран контроллера", l, [this] {
        m_controllerStack->setVisible(!m_controllerStack->isVisible());
    })->setObjectName("fieldControllerButton");
    auto *construction = new QToolButton;
    construction->setText(studio::Localization::text("Файл конструкции"));
    construction->setObjectName("robotConstructionMenuButton");
    construction->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    construction->setPopupMode(QToolButton::InstantPopup);
    auto *constructionMenu = new QMenu(construction);
    construction->setMenu(constructionMenu);
    l->addWidget(construction);
    constructionMenu->addAction(studio::Localization::text("Открыть конструкцию…"), this, [this] {
        if (m_running || buildBusy() || m_robotCombo->currentIndex() < 0) return;
        const auto directory = m_projectDir.isEmpty() ? UserPaths::programDirectory() : m_projectDir;
        const auto path = QFileDialog::getOpenFileName(this, studio::Localization::text("Конструкция"), directory, "Конструкция (*.ev3robot)");
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, studio::Localization::text("Конструкция"), file.errorString());
            return;
        }
        auto robot = QJsonDocument::fromJson(file.readAll()).object();
        if (robot.isEmpty()) {
            QMessageBox::warning(this, studio::Localization::text("Конструкция"), studio::Localization::text("Файл не содержит конструкцию робота."));
            return;
        }
        const int id = m_robotCombo->currentData().toInt();
        const auto current = m_world->robotConfig(id);
        for (const auto key : {"id", "name", "x", "y", "angle"}) robot[key] = current[key];
        QString error;
        if (!m_world->replaceRobot(id, robot, &error)) QMessageBox::warning(this, studio::Localization::text("Конструкция"), error);
    });
    constructionMenu->addAction(studio::Localization::text("Сохранить конструкцию…"), this, [this] {
        if (m_robotCombo->currentIndex() < 0) return;
        const auto directory = m_projectDir.isEmpty() ? UserPaths::programDirectory() : m_projectDir;
        const auto path = QFileDialog::getSaveFileName(this, studio::Localization::text("Конструкция"), QDir(directory).filePath("robot.ev3robot"),
                                                      "Конструкция (*.ev3robot)");
        if (path.isEmpty()) return;
        const auto bytes = QJsonDocument(m_world->robotConfig(m_robotCombo->currentData().toInt())).toJson();
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            QMessageBox::warning(this, studio::Localization::text("Конструкция"), file.errorString());
    });
    m_robotSettings = new RobotSettingsPanel(m_world, m_canvas);
    l->addWidget(m_robotSettings);
    connect(m_robotSettings, &RobotSettingsPanel::errorOccurred, this, [this](const QString &error) {
        statusBar()->showMessage(error, 7000);
    });
    connect(m_robotSettings, &RobotSettingsPanel::configurationEdited, this, [this](int) {
        m_dirty = true;
        refreshPortAliases();
        refreshPlatformCommands(); syncWorkspaceLanguage();
        refreshConfiguration();
    });
    scroll->setWidget(w);
    return scroll;
}

BlocksEditor *MainWindow::activeDiagramEditor() const {
    if (!m_stack || !m_workspace || m_stack->currentWidget() != m_workspace ||
        m_workspace->currentWidget() != m_codeWorkspace || !m_editors) return nullptr;
    auto *blocks = robotBlocksPageActive() ? m_blocks : qobject_cast<BlocksEditor *>(m_editors->currentWidget());
    return blocks && VisualProgram::kind(blocks->project()) == "diagram" ? blocks : nullptr;
}

void MainWindow::updateDiagramMenu() {
    auto *diagram = activeDiagramEditor();
    if (auto *menu = findChild<QMenu *>("projectDiagramMenu")) menu->menuAction()->setVisible(diagram != nullptr);
    if (auto *menu = findChild<QMenu *>("subprogramMenu")) menu->menuAction()->setVisible(diagram != nullptr);
    const auto state = diagram ? diagram->diagramMenuState() : QJsonObject{};
    const bool python = diagram && diagram->project().value("language") == "python";
    for (auto *action : findChildren<QAction *>()) {
        const auto command = action->property("diagramMenuAction").toString();
        if (command.isEmpty()) continue;
        if (command == "toggleCode")
            action->setText(python ? studio::Localization::text("Показать Python блок-схемы") : studio::Localization::text("Показать C++ блок-схемы"));
        const bool history = command == "undo" || command == "redo";
        const bool saveSubprogram = command == "saveSubprogramLibrary" || command == "saveSubprogramFile";
        const bool visible = diagram && (command != "exportPython" || python) && (command != "exportCpp" || !python);
        action->setVisible(visible);
        action->setEnabled(diagram && diagram->isReady() && (!history || state.value(command).toBool()) &&
                           (!saveSubprogram || state.value("hasSubprograms").toBool()));
        if (action->isCheckable()) action->setChecked(state.value(command).toBool());
    }
}

void MainWindow::updateWorkspaceVisibility() {
    bool work = m_stack->currentIndex() == 1;
    const bool hasCode = !m_projectPath.isEmpty() || m_editors->count() > 0 || VisualProgram::isVisual(m_kind);
    const bool water = waterWorkspaceActive();
    m_workspace->setTabVisible(m_workspace->indexOf(m_codeWorkspace), hasCode);
    m_workspace->setTabVisible(1, !water);
    const int simulation3D = m_workspace->indexOf(m_simulation3D);
    const auto simulationComponent = InstalledComponents::for3DSection(water);
    const bool has3D = InstalledComponents::available(simulationComponent);
    m_workspace->setTabEnabled(simulation3D, has3D);
    m_workspace->setTabToolTip(simulation3D,
        has3D ? QString{} : InstalledComponents::unavailableReason(simulationComponent));
    const bool circuits = m_arduino && m_stack->currentWidget() == m_arduino;
    const bool schematic = m_schematic && m_stack->currentWidget() == m_schematic;
    const bool codePage = work && m_workspace->currentWidget() == m_codeWorkspace;
    const bool scene2D = work && m_workspace->currentIndex() == 1;
    const bool scene3D = work && m_workspace->currentWidget() == m_simulation3D;
    m_openProgramNavigation->setVisible(!scene2D && !scene3D);
    m_returnToArduinoNavigation->setVisible(m_arduinoModelReturn && (scene2D || scene3D));
    const bool source3D = work && editing3DProgram();
    const auto *visualEditor = qobject_cast<BlocksEditor *>(m_editors->currentWidget());
    const bool visualTab = codePage && visualEditor && (source3D || VisualProgram::kind(visualEditor->project()) == "diagram");
    const bool sceneDiagram = source3D && activeDiagramEditor();
    const bool full3D = scene3D && isFullScreen();
    fitToScreen();
    updateArduinoUiVisibility(circuits);
    menuBar()->setVisible((work || circuits) && !full3D);
    statusBar()->setVisible(work && !scene3D);
    if (!work && m_projectFilesDialog) m_projectFilesDialog->hide();
    for (auto *action : findChildren<QAction *>()) if (action->property("editorOnly").toBool()) action->setEnabled(work && !scene3D && !visualTab && !robotBlocksPageActive());
    for (auto *d : findChildren<QDockWidget *>()) {
        if (d->objectName() == "outputDock") {
            d->setVisible(work && !scene3D && !scene2D);
            continue;
        }
        const bool help = d->objectName() == "commandHelpDock";
        if (d == m_arduinoCommandsDock) {
            d->setVisible(circuits && m_arduino->isCodePage());
            continue;
        }
        if (d == m_commandsDock) {
            d->setVisible(codePage && !visualTab && !robotBlocksPageActive());
            continue;
        }
        d->setVisible((circuits && help && d->property("helpRequested").toBool()) ||
                     (codePage &&
                      (!help || d->property("helpRequested").toBool())));
    }
    CommandBrowser::alignHelpWithCommands(this);
    for (auto *t : findChildren<QToolBar *>()) {
        if (t->objectName() == "workspaceNavigation") {
            t->setVisible((work || circuits || schematic) && !full3D);
            continue;
        }
        if (m_arduino && m_arduino->isAncestorOf(t)) continue;
        t->setVisible(work && !scene3D && !source3D && !robotBlocksPageActive());
    }
    for (const auto *name : {"codeCompileTool", "codeUploadTool"})
        if (auto *action = findChild<QAction *>(name)) action->setVisible(codePage && !source3D);
    const bool editing = work && !scene3D && m_workspace->currentIndex() != 1;
    if (auto *action = findChild<QAction *>("codeDevicesPortsTool"))
        action->setVisible((editing && !activeDiagramEditor()) || (circuits && m_arduino->isCodePage()));
    if (auto *action = findChild<QAction *>("arduinoSchematicEditorAction"))
        action->setVisible(circuits);
    if (auto *action = findChild<QAction *>("codeEv3RecoveryTool")) {
        const auto *v = robotBlocksPageActive() ? m_blocks : visualEditor;
        const auto name = v ? v->project().value("controller").toString() :
            codePage ? editorRobotProfile(editor()).value("controller").toString("EV3") : QString();
        action->setVisible(codePage && name == "EV3");
    }
    if (auto *action = findChild<QAction *>("codeZmFirmwareTool")) {
        const auto *blocks = robotBlocksPageActive() ? m_blocks : visualEditor;
        const bool zmrobo = blocks ? ZMRobotData::supportedController(blocks->project().value("controller").toString())
                                   : activePlatform() == "zmrobo";
        action->setVisible(codePage && zmrobo);
    }
    if (auto *action = findChild<QAction *>("open2DAction"))
        action->setVisible(editing && !source3D && !water);
    if (auto *action = findChild<QAction *>("build2DAction"))
        action->setVisible(!water && !sceneDiagram);
    if (auto *action = findChild<QAction *>("pause2DAction"))
        action->setVisible(!sceneDiagram);
    if (m_runAction) m_runAction->setVisible(!water && !sceneDiagram);
    if (m_uploadAction) m_uploadAction->setVisible(!sceneDiagram);
    if (m_arduino)
        if (auto *button = m_arduino->findChild<QPushButton *>("arduinoCodeTo2D"))
            button->setVisible(!water);
    if (auto *action = findChild<QAction *>("editorStopProxy"))
        action->setVisible(editing && !source3D);
    updateDiagramMenu();
    scheduleGuidedTour();
}

void MainWindow::refreshVariants() {
    m_fieldVariant = 1;
    m_fieldVariantCount = 0;
    const bool builtIn = m_mode->currentIndex() > 0;
    auto *controls = m_mode->parentWidget();
    const auto presetId = m_preset->currentData().toString();
    if (builtIn) {
        for (const auto &preset : FieldLibrary::all(m_mode->currentData().toString())) {
            if (preset.id != presetId) continue;
            m_fieldVariantCount = preset.variants.size();
            if (presetId.startsWith("rally") || presetId.startsWith("course:rally")) {
                m_fieldVariantCount = 100000000;
                m_fieldVariant = QRandomGenerator::global()->bounded(m_fieldVariantCount) + 1;
            }
            break;
        }
    }
    if (auto *control = controls->findChild<QPushButton *>("newFieldVariant")) {
        control->setVisible(builtIn);
        control->setEnabled(m_fieldVariantCount > 1);
    }
    if (auto *control = controls->findChild<QPushButton *>("loadFieldPreset"))
        control->setEnabled(!presetId.isEmpty());
    if (auto *control = controls->findChild<QPushButton *>("copyToPersonal")) {
        control->setVisible(builtIn);
        control->setEnabled(builtIn && !presetId.isEmpty());
    }
    if (auto *control = controls->findChild<QPushButton *>("removePersonalField")) {
        control->setVisible(!builtIn);
        control->setEnabled(!builtIn && !presetId.isEmpty());
    }
}

void MainWindow::loadNextFieldVariant() {
    if (m_fieldVariantCount < 2 || m_loading) return;
    const auto id = m_preset->currentData().toString();
    if (id == "travelJunior" || id == "travelSenior") {
        // The circular deck guarantees a different face even at the wrap-around.
        m_fieldVariant = m_fieldVariant % m_fieldVariantCount + 1;
        loadPreset();
        return;
    }
    const int next = QRandomGenerator::global()->bounded(m_fieldVariantCount - 1) + 1;
    m_fieldVariant = next >= m_fieldVariant ? next + 1 : next;
    loadPreset();
}

void MainWindow::refreshFieldCatalogue() {
    const auto previous = m_preset->currentData().toString();
    QSignalBlocker block(m_preset);
    m_preset->clear();
    const bool personal = m_mode->currentIndex() == 0;
    if (personal) {
        const auto entries = PersonalFields::all();
        for (const auto &entry : entries)
            m_preset->addItem(entry.title, entry.path);
        if (entries.isEmpty())
            m_preset->addItem(studio::Localization::text("Пока нет сохранённых полигонов"), QString());
        m_preset->setEnabled(!entries.isEmpty());
    } else {
        m_preset->setEnabled(true);
        const auto presets = FieldLibrary::all(m_mode->currentData().toString());
        for (const auto &p : presets)
            if (p.category != "Ралли") m_preset->addItem(p.title, p.id);
        bool separator = false;
        for (const auto &p : presets)
            if (p.category == "Ралли") {
                if (!separator) { m_preset->insertSeparator(m_preset->count()); separator = true; }
                m_preset->addItem(p.title + studio::Localization::text(" · Автомобиль"), p.id);
            }
    }
    int ix = m_preset->findData(previous);
    m_preset->setCurrentIndex(ix < 0 ? 0 : ix);
    refreshVariants();
}

void MainWindow::syncFieldControls() {
    if (!m_training)
        return;
    const auto scene = m_world->scene(), profile = scene.value("fieldProfile").toObject();
    const bool personal = !m_fieldPath.isEmpty() && UserPaths::ownsField(m_fieldPath);
    const bool hasTask = !scene.value("task").toObject().isEmpty();
    const auto loadedMode = personal ? QStringLiteral("polygons") :
        profile.value("mode").toString(hasTask ? QStringLiteral("tasks") : QString());
    QSignalBlocker a(m_mode), b(m_preset), c(m_realism), d(m_wear), e(m_fieldLock), f(m_training), g(m_fieldDirt);
    const auto mode = loadedMode.isEmpty() ? m_mode->currentData().toString() : loadedMode;
    int modeIndex = m_mode->findData(mode);
    if (modeIndex >= 0 && modeIndex != m_mode->currentIndex()) {
        m_mode->setCurrentIndex(modeIndex);
        refreshFieldCatalogue();
    }
    const auto selected = personal ? m_fieldPath : mode == QStringLiteral("polygons") ? QString() : profile.value("id").toString();
    int preset = m_preset->findData(selected);
    if (loadedMode == QStringLiteral("polygons") && !personal && !m_preset->currentData().toString().isEmpty())
        preset = -1;
    else if (preset < 0)
        preset = m_preset->currentIndex();
    if (preset != m_preset->currentIndex()) {
        m_preset->setCurrentIndex(preset);
        refreshVariants();
    }
    m_fieldVariant = std::clamp(profile.value("seed").toInt(m_fieldVariant), 1, std::max(1, m_fieldVariantCount));
    m_realism->setChecked(scene.value("realistic").toBool());
    m_wear->setValue(scene.value("wear").toInt(25));
    m_fieldDirt->setValue(qRound(scene.value("fieldDirt").toDouble()));
    m_training->setChecked(scene.value("training").toBool());
    const bool judged = loadedMode == "tasks" || loadedMode == "competitions";
    m_realism->setEnabled(!judged);
    m_wear->setEnabled(!judged);
    m_fieldLock->setChecked(scene.value("fieldLocked").toBool() && !m_training->isChecked());
    m_fieldLock->setEnabled(!judged || m_training->isChecked());
    m_canvas->setLocked(m_fieldLock->isChecked());
}

void MainWindow::refreshPortAliases() {
    for (int i = 0; i < m_editors->count(); ++i) {
        auto *ed = qobject_cast<CodeEditor *>(m_editors->widget(i));
        if (!ed)
            continue;
        const auto path = ed->property("path").toString();
        const auto robot = editorRobotProfile(ed);
        ed->setLanguage(ControllerProfile::sourceKind(path));
        if (VexIQ::matches(robot)) {
            const auto commands = VexIQ::catalogue(dataDirectory("blocks") + "/vex-catalog.js",
                robot, ed->language() == "python");
            if (ed->language() == "python") ed->setPythonCommands(commands);
            else ed->setCppCommands(commands);
            continue;
        }
        if (ed->language() == "basic") ed->setBasicCommands(EV3BasicCompiler::catalog());
        if (ed->language() == "nxc") ed->setNXCCommands(NXCCompiler::catalog());
        if (ed->language() == "python") {
            ed->setPythonCommands(ControllerProfile::ev3Python(robot, path) ? ev3PythonCommands()
                : ControllerProfile::python(robot) ? textCommandCatalog(robot) : QJsonArray{});
        }
        ed->setPortAliases(ProgramPortNames::identifiers(ProgramPortNames::read(ed, robot)));
    }
}

bool MainWindow::synchronizePortDeclarations(bool showErrors, const QString &onlyFile) {
    struct Change { CodeEditor *editor; QString text; };
    QList<Change> changes;
    for (int i = 0; i < m_editors->count(); ++i) {
        auto *ed = qobject_cast<CodeEditor *>(m_editors->widget(i));
        if (!ed)
            continue;
        const auto path = QFileInfo(ed->property("path").toString()).absoluteFilePath();
        if ((!onlyFile.isEmpty() && path != onlyFile) || ControllerProfile::basicSource(path)) continue;
        int robotId = -1;
        for (auto it = m_programs.cbegin(); it != m_programs.cend(); ++it)
            if (QFileInfo(it.value()).absoluteFilePath() == path) {
                robotId = it.key();
                break;
            }
        if (robotId < 0 && path == QFileInfo(m_entry).absoluteFilePath())
            robotId = m_robotCombo->currentData().toInt();
        if (VisualProgram::isVisual(m_programKinds.value(robotId)) || m_programKinds.value(robotId) == "ino") continue;
        auto robot = m_world->robotConfig(robotId);
        if (robotId < 0) {
            const auto configuration = ProgramDevices::readText(ed->source(), ed->language() == "python");
            const auto controller = configuration.value("controller").toString();
            if (VexIQ::isController(controller))
                robot = ProgramDevices::apply(QJsonObject{{"platform", "vex"}, {"controller", controller}}, configuration);
        }
        if (VexIQ::matches(robot) && ed->language() != "python") {
            if (robotId >= 0 && !ProgramDevices::readText(ed->source()).isEmpty())
                ed->setDeviceConfiguration(robot);
            continue;
        }
        if (VexIQ::matches(robot) && (robot.contains("motorTypes") || robot.contains("sensors"))) {
            const auto update = VexIQ::synchronizeDeclarations(ed->source(), robot, ed->language() == "python");
            if (!update.error.isEmpty()) {
                if (showErrors) QMessageBox::warning(this, Localization::text("Устройства и порты"),
                                                    Localization::displayText(update.error));
                else log(update.error);
                return false;
            }
            if (update.text != ed->source()) changes.append({ed, update.text});
            continue;
        }
        if (robotId < 0 || VexIQ::matches(robot)) continue;
        if (ControllerProfile::sourceKind(path) == "python" && !ControllerProfile::python(robot)) continue;
        if (ControllerProfile::zmNative(robot.value("controller").toString(), ControllerProfile::sourceKind(path))) continue;
        const auto update = path.endsWith(".py") ? PythonPortDeclarations::synchronize(ed->source(), robot) : path.endsWith(".nxc") ? NXCCompiler::synchronizeAliases(ed->source(), robot) : PortDeclarations::synchronize(ed->source(), robot);
        if (!update.error.isEmpty()) {
            if (showErrors)
                QMessageBox::warning(this, studio::Localization::text("Имена портов"), update.error);
            else
                log(studio::Localization::text("Имена портов: ") + update.error);
            return false;
        }
        if (update.changed)
            changes.append({ed, update.text});
    }
    for (const auto &change : changes) applyPortDeclarationText(change.editor, change.text);
    return true;
}

void MainWindow::applyPortDeclarationText(CodeEditor *code, const QString &text) {
    const auto old = code->source();
    if (old == text) return;
    int prefix = 0, suffix = 0;
    while (prefix < old.size() && prefix < text.size() && old[prefix] == text[prefix])
        ++prefix;
    while (suffix < old.size() - prefix && suffix < text.size() - prefix &&
           old[old.size() - suffix - 1] == text[text.size() - suffix - 1])
        ++suffix;
    const int oldAnchor = code->textCursor().anchor();
    const int oldPosition = code->textCursor().position();
    QTextCursor edit(code->document());
    edit.beginEditBlock();
    edit.setPosition(prefix);
    edit.setPosition(old.size() - suffix, QTextCursor::KeepAnchor);
    edit.insertText(text.mid(prefix, text.size() - prefix - suffix));
    edit.endEditBlock();
    const auto position = [&](int index) {
        if (index <= prefix) return index;
        if (index >= old.size() - suffix) return index + int(text.size() - old.size());
        return int(text.size()) - suffix;
    };
    QTextCursor restored(code->document());
    const int lastPosition = code->document()->characterCount() - 1;
    restored.setPosition(std::clamp(position(oldAnchor), 0, lastPosition));
    restored.setPosition(std::clamp(position(oldPosition), 0, lastPosition), QTextCursor::KeepAnchor);
    code->setTextCursor(restored);
    if (!m_loading) m_dirty = true;
}

QStringList MainWindow::helperSources(int robotId) const {
    if (robotId < 0) robotId = m_contextRobot;
    auto scope = m_programScopes.value(robotId);
    if (scope.isEmpty()) scope = m_projectDir.isEmpty() ? QFileInfo(m_programs.value(robotId)).absolutePath() : m_projectDir;
    auto helpers = m_sourceFiles;
    auto boundaries = m_sourceScopes;
    for (const auto &other : m_programScopes) if (!boundaries.contains(other)) boundaries.append(other);
    helpers.removeAll(m_entry);
    for (const auto &program : m_programs) helpers.removeAll(program);
    for (const auto &bank : m_robotProgramBanks)
        for (const auto &program : bank) helpers.removeAll(program);
    for (auto it = helpers.begin(); it != helpers.end();) {
        const auto suffix = QFileInfo(*it).suffix().toLower();
        bool helper = suffix == "cpp" || suffix == "cc" || suffix == "cxx" || suffix == "c";
        const auto full = QDir::fromNativeSeparators(QFileInfo(*it).absoluteFilePath());
        auto within = [&](const QString &directory) {
            auto prefix = QDir::fromNativeSeparators(QDir(directory).absolutePath());
            if (!prefix.endsWith('/')) prefix += '/';
#ifdef Q_OS_WIN
            return full.startsWith(prefix, Qt::CaseInsensitive);
#else
            return full.startsWith(prefix);
#endif
        };
        if (!scope.isEmpty()) helper = helper && within(scope);
        for (const auto &otherScope : boundaries) {
            if (otherScope.isEmpty() || QDir(otherScope).absolutePath() == QDir(scope).absolutePath()) continue;
            const auto nested = QDir(scope).relativeFilePath(otherScope);
            if ((scope.isEmpty() || ProjectResources::safeRelativePath(nested)) && within(otherScope)) helper = false;
        }
        if (helper) {
            QFile file(*it); if (file.open(QIODevice::ReadOnly)) {
                auto text = QString::fromUtf8(file.readAll());
                text.remove(QRegularExpression("/\\*[\\s\\S]*?\\*/|//[^\\n]*"));
                helper = !QRegularExpression("\\b(?:int|auto|task)\\s+main\\s*\\(").match(text).hasMatch();
            }
        }
        if (!helper) it = helpers.erase(it); else ++it;
    }
    return helpers;
}

void MainWindow::configureBuild(int id) {
    m_builder->setRobotConfiguration(robotConfigurationForBuild(id));
    const auto scope = m_programScopes.value(id, m_projectDir);
    QStringList assets;
    const QDir directory(scope);
    for (const auto &relative : m_assetFiles) {
        const auto scoped = directory.relativeFilePath(QDir(m_projectDir).absoluteFilePath(relative));
        if (ProjectResources::safeRelativePath(scoped) && !assets.contains(scoped)) assets.append(scoped);
    }
    m_builder->setProjectAssets(scope, assets);
}

QJsonObject MainWindow::robotConfigurationForBuild(int id) const {
    return SensorCatalog::applyInitialModes(
        m_world->robotConfig(id), m_blockProjects.value(id).value("initialSensorModes").toObject());
}

void MainWindow::addAssets() {
    const int id = m_robotCombo->currentData().toInt();
    const auto scope = m_programScopes.value(id, m_projectDir);
    if (scope.isEmpty()) {
        QMessageBox::information(this, studio::Localization::text("Ресурсы"), studio::Localization::text("Сначала создай или открой проект."));
        return;
    }
    const auto files =
        QFileDialog::getOpenFileNames(this, studio::Localization::text("Добавить ресурсы проекта"), scope,
                                      "Все файлы (*);;Изображения (*.png *.bmp *.jpg);;Звук (*.wav *.rsf)");
    for (const auto &source : files) {
        const auto relative = "assets/" + QFileInfo(source).fileName(),
                   destination = QDir(scope).absoluteFilePath(relative);
        QDir().mkpath(QFileInfo(destination).absolutePath());
        if (QFileInfo(source).absoluteFilePath() != QFileInfo(destination).absoluteFilePath()) {
            if (QFileInfo::exists(destination)) {
                QMessageBox::warning(this, studio::Localization::text("Ресурсы"), studio::Localization::text("Файл уже есть: ") + relative);
                continue;
            }
            if (!QFile::copy(source, destination)) {
                QMessageBox::warning(this, studio::Localization::text("Ресурсы"), studio::Localization::text("Не удалось скопировать ") + source);
                continue;
            }
        }
        if (!m_assetFiles.contains(destination))
            m_assetFiles.append(destination);
        m_dirty = true;
    }
    captureSharedScene();
    refreshFiles();
}

bool MainWindow::deployProgram(const QString &binary, const QString &name) {
    QString error;
    QString directory = QFileInfo(binary).absolutePath();
    if (!QFileInfo::exists(QDir(directory).filePath("studio-config.txt"))) {
        directory = QDir(m_projectDir.isEmpty() ? QDir::tempPath() + "/ev3studio-upload" : m_projectDir)
                        .filePath(".build/deploy");
        QDir().mkpath(directory);
        ProjectResources::writeDeviceConfig(m_world->robotConfig(m_robotCombo->currentData().toInt()),
                                            QDir(directory).filePath("studio-config.txt"), &error);
        if (error.isEmpty()) {
            const auto scope = m_programScopes.value(m_robotCombo->currentData().toInt(), m_projectDir);
            QStringList assets;
            for (const auto &asset : m_assetFiles) {
                const auto relative = QDir(scope).relativeFilePath(QDir(m_projectDir).absoluteFilePath(asset));
                if (ProjectResources::safeRelativePath(relative) && !assets.contains(relative)) assets.append(relative);
            }
            ProjectResources::stageAssets(scope, assets, directory, &error);
        }
    }
    if (!error.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Ресурсы EV3"), error);
        return false;
    }
    if (!m_device->uploadProgram(binary, name, ProjectResources::stagedFiles(directory))) {
        QMessageBox::warning(this, "EV3", m_device->lastError());
        return false;
    }
    log(Localization::text("Программа загружена на EV3"));
    showUploadToast();
    refreshHardwareControls();
    return true;
}

void MainWindow::configurePorts() {
    if (m_arduino && m_stack->currentWidget() == m_arduino) {
        if (arduinoSceneProgramActive())
            m_simulation3D->editProgramPorts(m_arduinoSceneProgram, "UNO", m_arduinoSceneRobotId, m_arduinoSceneWater, this);
        else if (const auto id = unoRobotForProgram(m_arduino->projectPath()); id >= 0) configureUnoPins(id);
        else configureCircuitConnection();
        return;
    }
    const bool programPage = m_workspace->currentWidget() == m_codeWorkspace;
    auto *visual = programPage ? (robotBlocksPageActive() ? m_blocks
                 : qobject_cast<BlocksEditor *>(m_editors->currentWidget())) : nullptr;
    auto *code = programPage && !visual ? editor() : nullptr;
    if (visual && visual->isReady()) {
        QString error;
        if (!visual->flush(&error)) {
            QMessageBox::warning(this, tr("Устройства и порты"), error);
            return;
        }
    }
    const auto path = activeProgramPath();
    const bool explicit3D = editing3DProgram();
    const int selected = m_robotCombo && m_robotCombo->currentIndex() >= 0 ? m_robotCombo->currentData().toInt() : -1;
    const int id = programPage ? (explicit3D ? -1 : robotBoundToProgram2D(path)) : selected;
    if (id < 0 && programPage && !path.isEmpty()) {
        const auto *tab = m_editors->currentWidget();
        const auto preferred = explicit3D && tab->property("water3D").toBool() == m_simulation3D->waterOnly()
            ? tab->property("robot3D").toString() : QString();
        const auto robotId = m_simulation3D->boundRobotId(path, preferred);
        const auto robot = m_simulation3D->portsRobotConfiguration(robotId);
        if (!robot.isEmpty()) {
            if (VexIQ::matches(robot)) {
                editVexPorts(robot,visual,[this,robotId,path](const QJsonObject &configuration) {
                    return m_simulation3D->applyRobotDevices(robotId,path,configuration,this);
                }, code);
                return;
            }
            const bool modeless = code && ZMRobotData::isZM(robot);
            editPortDevices(robot, visual, code, [this, robotId, path, robot, modeless](const QJsonObject &configuration) {
                if (modeless && (m_simulation3D->boundRobotId(path, robotId) != robotId ||
                                 m_simulation3D->portsRobotConfiguration(robotId) != robot))
                    return false;
                return m_simulation3D->applyRobotDevices(robotId, path, configuration, this);
            });
            return;
        }
    }
    auto robot = m_world->robotConfig(id);
    if (!robot.isEmpty()) {
        if (VexIQ::matches(robot)) { configureVexPorts(id, visual, code); return; }
        if (ControllerProfile::arduino(robot)) { configureUnoPins(id); return; }
        if (m_running || !m_processes.isEmpty()) {
            QMessageBox::information(this, tr("Устройства и порты"), tr("Останови программу перед изменением подключений."));
            return;
        }
        const bool modeless = code && ZMRobotData::isZM(robot);
        auto editRobot = robot;
        const int sensor = m_canvas->selectedRobot() == id ? m_canvas->selectedSensorPort() : -1;
        if (sensor > 0) {
            editRobot["portMapSelection"] = robot.value("controller") == "SPIKE"
                ? "smart:" + QString(QChar('A' + sensor - 1)) : ZMRobotData::isZM(robot)
                    ? "input:P" + QString::number(sensor) : "input:" + QString::number(sensor);
        }
        editPortDevices(editRobot, visual, code, [this, id, path, robot, modeless](const QJsonObject &configuration) {
            if (modeless) {
                auto current = m_world->robotConfig(id);
                // The canvas retains the current pose when applying port changes.
                for (const auto *key : {"x", "y", "angle", "startPose"}) current[key] = robot.value(key);
                if (robotBoundToProgram2D(path) != id || current != robot) return false;
            }
            return m_canvas->applyRobotConfiguration(id, configuration);
        });
    } else if (visual || code) {
        auto controller = visual ? visual->project().value("controller").toString()
                                 : editorRobotProfile(code).value("controller").toString();
        if (code && !VexIQ::isController(controller)) {
            const auto language = ControllerProfile::sourceKind(path);
            if (language == "nxc") controller = "NXT";
            else if (language == "cpp") controller = "EV3";
            else if (!ZMRobotData::supportedController(controller) && controller != "SPIKE" && controller != "EV3") controller = "E6";
        }
        if (VexIQ::isController(controller)) {
            const auto previous=visual ? visual->project().value("deviceConfiguration").toObject() :
                code ? ProgramDevices::readText(code->source(),path.endsWith(".py",Qt::CaseInsensitive)) : QJsonObject{};
            const QJsonObject empty{{"platform", "vex"}, {"controller", controller},
                                    {"motorTypes", QJsonObject{}}, {"sensors", QJsonArray{}}};
            editVexPorts(ProgramDevices::apply(empty, previous), visual,
                         [visual,code](const QJsonObject &configuration) {
                if (visual) {
                    auto project=visual->project();
                    project["deviceConfiguration"]=ProgramDevices::extract(configuration);
                    visual->setProject(project);
                    return true;
                }
                return code!=nullptr;
            }, code);
            return;
        }
        if (ZMRobotData::supportedController(controller)) {
            robot = ZMRobotData::defaults(controller, controller == "M6" ? "m6" : "e6-standard");
        } else if (controller == "NXT") {
            robot = LegoModelData::nxtGeometryDefaults();
        } else if (controller == "SPIKE") {
            robot = LegoModelData::spikeGeometryDefaults();
        }
        robot["controller"] = controller;
        robot["platform"] = ZMRobotData::supportedController(controller) ? "zmrobo" : "ev3";
        robot["sensors"] = QJsonArray{};
        const auto configuration = visual ? visual->project().value("deviceConfiguration").toObject()
            : code->language() == "basic" ? ProgramDevices::readBasicText(code->source())
            : ProgramDevices::readText(code->source(), code->language() == "python");
        const bool modeless = code && ZMRobotData::isZM(robot);
        editPortDevices(ProgramDevices::apply(robot, configuration), visual, code,
                        [this, path, explicit3D, modeless](const QJsonObject &) {
            return !modeless || ((explicit3D || robotBoundToProgram2D(path) < 0) &&
                                m_simulation3D->boundRobotId(path).isEmpty());
        });
    } else {
        QMessageBox::information(this, tr("Устройства и порты"), tr("Добавь робота, чтобы настроить его устройства и порты."));
    }
}

void MainWindow::editPortDevices(const QJsonObject &robot, BlocksEditor *visual, CodeEditor *code,
                                 const ApplyPortDevices &applyRobot) {
    if (ZMRobotData::isZM(robot)) {
        configureZMPorts(robot, visual, code, applyRobot);
        return;
    }
    const auto project = visual ? visual->project() : QJsonObject{};
    const auto scope = visual && VisualProgram::kind(project) == "diagram" ? PortsDialog::Scope::Diagram
        : code || visual ? PortsDialog::Scope::Code : PortsDialog::Scope::Robot;
    PortsDialog::PortValidator validate;
    if (code) validate = [code](const QJsonObject &configuration, const QJsonObject &names) {
        return ProgramPortNames::prepare(code, configuration, names).error;
    };
    const auto names = code ? QJsonValue(ProgramPortNames::read(code, robot)) : project.value("portNames");
    PortsDialog dlg(robot, this, scope, project.value("initialSensorModes").toObject(), names, validate);
    if (dlg.exec() != QDialog::Accepted) return;
    const auto configuration = visual ? SensorCatalog::applyInitialModes(dlg.configuration(), dlg.initialSensorModes())
                                      : dlg.configuration();
    if (!applyRobot(configuration)) return;
    if (visual) {
        if (dlg.programPortNamesChanged()) visual->setProgramPortNames(dlg.programPortNames());
        visual->setInitialSensorModes(dlg.initialSensorModes());
        visual->setDeviceConfiguration(configuration);
        visual->setRobotConfiguration(configuration);
    }
    if (code) {
        const auto names = dlg.programPortNames();
        ProgramPortNames::apply(code,
            ProgramPortNames::prepareDevices(code, configuration, names, dlg.programPortNamesChanged()), names, configuration);
    }
    if (m_kind == "cpp") synchronizePortDeclarations();
    refreshConfiguration();
}

void MainWindow::editTask() {
    if (!m_processes.isEmpty())
        return;
    TaskEditor dlg(m_world->scene(), this);
    if (dlg.exec() == QDialog::Accepted) {
        QString error;
        auto scene = dlg.configuration();
        if (!m_world->editScene(scene, &error))
            QMessageBox::warning(this, studio::Localization::text("Задание"), error);
        else {
            m_canvas->clearHistory();
            updateMonitor();
        }
    }
}

void MainWindow::createDocks() {
    m_projectFilesDialog = new QDialog(this);
    m_projectFilesDialog->setObjectName("projectFilesDialog");
    m_projectFilesDialog->setWindowTitle(studio::Localization::text("Файлы проекта"));
    m_projectFilesDialog->resize(540, 560);
    auto *projectFilesLayout = new QVBoxLayout(m_projectFilesDialog);
    m_files = new QTreeWidget(m_projectFilesDialog);
    m_files->setHeaderHidden(true);
    projectFilesLayout->addWidget(m_files);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, m_projectFilesDialog);
    buttons->button(QDialogButtonBox::Close)->setText(studio::Localization::text("Закрыть"));
    projectFilesLayout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, m_projectFilesDialog, &QDialog::reject);
    configureWorkspaceTree();
    auto *commands = m_commandsDock = CommandBrowser::createCommandDock(this, "Команды EV3");
    m_commands = new QTreeWidget;
    m_commands->setObjectName("commandsTree");
    m_commands->setMinimumWidth(250);
    m_commands->setHeaderHidden(true);
    auto *commandPanel = new QWidget(commands);
    auto *commandLayout = new QVBoxLayout(commandPanel);
    commandLayout->setContentsMargins(6, 6, 6, 6);
    commandLayout->setSpacing(5);
    m_commandScope = CommandBrowser::createScopeButton(commandPanel);
    m_commandScope->setObjectName(QStringLiteral("commandScope"));
    commandLayout->addWidget(m_commandScope);
    commandLayout->addWidget(m_commands, 1);
    commands->setWidget(commandPanel);
    connect(m_commandScope, &QPushButton::toggled, this, [this] {
        if (m_commands->property("commandControllerContext").toString().startsWith("vex/"))
            refreshPlatformCommands();
        else
            filterPlatformCommands();
    });
    commands->setMinimumHeight(180);
    addDockWidget(Qt::RightDockWidgetArea, commands);
    QMap<QString, QTreeWidgetItem *> categories, sensorGroups;
    for (const auto &cmd : CommandCatalog::visible()) {
        auto *parent = categories.value(cmd.category);
        if (!parent) {
            parent = new QTreeWidgetItem(m_commands, {cmd.category});
            parent->setIcon(0, CommandCatalog::categoryIcon(cmd.category));
            const auto color = CommandCatalog::categoryColor(cmd.category);
            parent->setData(0, Qt::UserRole + 1, color.name());
            parent->setForeground(0, CommandCatalog::displayColor(color, Theme::isLight()));
            categories[cmd.category] = parent;
        }
        if (cmd.category == "Датчики") {
            const auto groupName = cmd.sensorGroup.isEmpty() ? QString("Общие") : cmd.sensorGroup;
            auto *group = sensorGroups.value(groupName);
            if (!group) {
                group = new QTreeWidgetItem(parent, {groupName});
                group->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
                group->setData(0, Qt::UserRole + 1, cmd.color.name());
                group->setForeground(0, CommandCatalog::displayColor(cmd.color, Theme::isLight()));
                sensorGroups[groupName] = group;
            }
            parent = group;
        }
        auto *item = new QTreeWidgetItem(parent, {cmd.signature});
        item->setIcon(0, CommandCatalog::icon(cmd));
        item->setData(0, Qt::UserRole + 1, cmd.color.name());
        item->setForeground(0, CommandCatalog::displayColor(cmd.color, Theme::isLight()));
        item->setToolTip(0, cmd.signature + "\n" + Localization::displayText(cmd.description));
        item->setData(0, Qt::UserRole, cmd.id);
    }
    m_commands->setIndentation(13);
    m_commands->setIconSize(QSize(18, 18));
    m_commands->collapseAll();
    m_favorites = new CommandFavorites(m_commands, this);
    const auto showCommandHelp = [this](const QString &id, const QJsonObject &entry) {
        if (id.startsWith("zm:") || id.startsWith("ino:")) {
            if (entry.isEmpty()) return;
            CommandBrowser::showHelp(this, entry["title"].toString(), [entry, id] {
                return id.startsWith("ino:") ? arduino::ArduinoReference::helpHtml(entry, Theme::isLight())
                                             : CommandBrowser::helpHtml(entry);
            });
            return;
        }
        const auto cmd = CommandCatalog::find(id);
        if (!cmd.id.isEmpty())
            CommandBrowser::showHelp(this, cmd.title, [cmd] { return CommandCatalog::helpHtml(cmd); });
    };
    connect(m_commands, &QTreeWidget::currentItemChanged, this, [this, showCommandHelp](QTreeWidgetItem *item) {
        if (item && m_commands->currentColumn() == 0 && CommandBrowser::isHelpVisible(this))
            showCommandHelp(item->data(0, Qt::UserRole).toString(), item->data(0, Qt::UserRole + 2).toJsonObject());
    });
    connect(m_commands, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *i, int column) {
        if (column != 0)
            return;
        const auto id = i->data(0, Qt::UserRole).toString();
        if (id.startsWith("zm:") || id.startsWith("ino:")) {
            if (editor()) {
                const auto command = i->data(0, Qt::UserRole + 2).toJsonObject();
                if (command.value("controlTemplate").toBool()) {
                    CommandBrowser::insertControlTemplate(*editor(), command);
                    return;
                }
                if (command.value("requiresVexConfiguration").toBool()) {
                    statusBar()->showMessage(Localization::text("Сначала настрой устройство в «Устройства и порты»."), 6500);
                    return;
                }
                auto snippet = command.value("snippet").toString();
                if (snippet.isEmpty()) return;
                snippet.replace("\\n", "\n").replace("\\t", "\t");
                snippet.replace(QRegularExpression("\\$\\{[0-9]+:([^}]+)\\}"), "\\1");
                auto *code = editor();
                auto cursor = code->textCursor();
                cursor.beginEditBlock();
                if (code->language() == "python") {
                    cursor.removeSelectedText();
                    QStringList requiredImports;
                    for (const auto &statement : command.value("imports").toArray()) requiredImports << statement.toString();
                    const auto plan = PythonPortDeclarations::commandInsertion(
                        code->source(), editorRobotProfile(code), snippet, requiredImports);
                    snippet = plan.snippet;
                    if (!plan.imports.isEmpty()) {
                        QTextCursor import(code->document());
                        import.setPosition(plan.importOffset);
                        import.insertText(plan.imports);
                    }
                    snippet = CommandBrowser::indentSnippet(cursor, snippet);
                }
                cursor.insertText(snippet);
                cursor.endEditBlock();
                code->setTextCursor(cursor);
                code->setFocus();
            }
            return;
        }
        const auto cmd = CommandCatalog::find(id);
        if (editor() && !cmd.id.isEmpty()) {
            editor()->insertPlainText(cmd.snippet);
            editor()->setFocus();
        }
    });
    m_commands->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_commands, &QTreeWidget::customContextMenuRequested, this, [this, showCommandHelp](QPoint pos) {
        auto *i = m_commands->itemAt(pos);
        if (!i)
            return;
        if (const auto id = i->data(0, Qt::UserRole).toString(); id.startsWith("zm:") || id.startsWith("ino:")) {
            const auto cmd = i->data(0, Qt::UserRole + 2).toJsonObject();
            QMenu menu; auto *info = menu.addAction(studio::Localization::text("Информация о команде…")); auto *copy = menu.addAction(studio::Localization::text("Копировать пример"));
            auto *favorite = menu.addAction(m_favorites->isFavorite(id)
                                               ? studio::Localization::text("★ Убрать из избранного") : studio::Localization::text("☆ Добавить в избранное"));
            auto *choice = menu.exec(m_commands->viewport()->mapToGlobal(pos));
            if (choice == favorite) m_favorites->toggle(id);
            if (choice == copy) QApplication::clipboard()->setText(CommandBrowser::example(cmd));
            if (choice == info) showCommandHelp(id, cmd);
            return;
        }
        auto cmd = CommandCatalog::find(i->data(0, Qt::UserRole).toString());
        if (cmd.id.isEmpty())
            return;
        QMenu menu;
        auto *info = menu.addAction(studio::Localization::text("Информация о команде…"));
        auto *copy = menu.addAction(studio::Localization::text("Копировать пример"));
        auto *favorite = menu.addAction(m_favorites->isFavorite(cmd.id)
                                           ? studio::Localization::text("★ Убрать из избранного") : studio::Localization::text("☆ Добавить в избранное"));
        auto *action = menu.exec(m_commands->viewport()->mapToGlobal(pos));
        if (action == favorite)
            m_favorites->toggle(cmd.id);
        if (action == copy)
            QApplication::clipboard()->setText(cmd.example);
        if (action == info) showCommandHelp(cmd.id, {});
    });
    auto *output = new QDockWidget(studio::Localization::text("Вывод и сборка"), this);
    output->setObjectName("outputDock");
    m_output = new QPlainTextEdit;
    m_output->setReadOnly(true);
    m_output->setMaximumBlockCount(5000);
    m_output->setFont(QFont("Consolas", 10));
    if (m_fieldOutput) {
        m_fieldOutput->setFont(m_output->font());
        m_fieldOutput->setDocument(m_output->document());
    }
    output->setWidget(m_output);
    addDockWidget(Qt::BottomDockWidgetArea, output);
    connect(output, &QDockWidget::visibilityChanged, this, [this, output] {
        if (m_stack->currentWidget() == m_workspace && m_workspace->currentIndex() == 1)
            if (auto *toggle = findChild<QPushButton *>("simulationOutputToggle"))
                toggle->setChecked(!output->isHidden());
    });
    resizeDocks({output}, {160}, Qt::Vertical);
    resizeDocks({commands}, {290}, Qt::Horizontal);
}

void MainWindow::addRecentProjectsMenu(QMenu *parent, const QString &name) {
    auto *menu = parent->addMenu(Localization::text("Недавние проекты"));
    menu->setObjectName(name);
    menu->setToolTipsVisible(true);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        for (const auto &path : recentProjectPaths()) {
            const QFileInfo info(path);
            auto *action = menu->addAction(info.completeBaseName().replace('&', "&&"),
                                           this, [this, path] { openProject(path); });
            action->setToolTip(QDir::toNativeSeparators(info.absoluteFilePath()));
        }
        if (menu->actions().isEmpty()) menu->addAction(Localization::text("Нет недавних проектов"))->setEnabled(false);
    });
}

void MainWindow::rememberArduinoProject(const QString &path) {
    const auto full = QFileInfo(path).absoluteFilePath();
    const auto key = sourcePathIdentity(full);
    const auto localData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const auto robotSketches = sourcePathIdentity(QDir(localData).filePath("robot-sketch-links"));
    if (UserPaths::isDraftProject(full) || key.startsWith(robotSketches + '/')) return;

    QSettings settings;
    auto recent = settings.value("projects/recent").toStringList();
    recent.erase(std::remove_if(recent.begin(), recent.end(), [&key](const auto &candidate) {
        return sourcePathIdentity(candidate) == key;
    }), recent.end());
    recent.prepend(full);
    settings.setValue("projects/recent", recent.mid(0, 10));
    if (!full.endsWith(".rmcircuit", Qt::CaseInsensitive)) {
        auto controllers = settings.value("projects/recentControllers").toMap();
        controllers.insert(full, QStringLiteral("ARDUINO"));
        settings.setValue("projects/recentControllers", controllers);
    }
    UserPaths::rememberProgramFile(full);
    refreshWelcome();
}

void MainWindow::createMenus() {
    const auto addDiagramAction = [this](QMenu *menu, const QString &title, const QString &command, bool checkable = false) {
        auto *action = menu->addAction(title, this, [this, command] {
            if (auto *diagram = activeDiagramEditor()) diagram->requestAction(command);
        });
        action->setObjectName("diagramMenu_" + command);
        action->setProperty("diagramMenuAction", command);
        action->setCheckable(checkable);
        action->setVisible(false);
        return action;
    };
    auto *file = menuBar()->addMenu(studio::Localization::text("Проект"));
    file->addAction(studio::Localization::text("Создать проект…"), this, &MainWindow::newProject, QKeySequence::New);
    file->addAction(studio::Localization::text("Открыть проект…"), this, &MainWindow::openProjectDialog, QKeySequence::Open);
    file->addAction(studio::Localization::text("Импортировать папку ZMROBO…"), this, [this] {
        importZmroboFolder();
    })->setObjectName("importZmroboFolder");
    file->addAction(studio::Localization::text("Импортировать из RoboCode…"), this, [this] {
        importRoboCodeProject();
    })->setObjectName("importRoboCodeProject");
    addRecentProjectsMenu(file, QStringLiteral("recentProjectsMenu"));
    auto *files = file->addMenu(studio::Localization::text("Файлы"));
    files->addAction(studio::Localization::text("Открыть программу…"), this, &MainWindow::openStandaloneProgramDialog);
    files->addAction(studio::Localization::text("Открыть папку…"), this, &MainWindow::openWorkspaceFolder)->setObjectName("openWorkspaceFolder");
    files->addAction(studio::Localization::text("Файлы проекта…"), this, &MainWindow::showWorkspaceFiles)->setObjectName("showProjectFiles");
    files->addSeparator();
    files->addAction(studio::Localization::text("Добавить файл C++…"), this, &MainWindow::addSource)->setProperty("sourceFile", true);
    files->addAction(studio::Localization::text("Добавить ресурс…"), this, &MainWindow::addAssets);
    files->addAction(studio::Localization::text("Сохранить копию программы…"), this, [this] {
        if (auto *diagram = activeDiagramEditor(); diagram && diagram != m_blocks)
            save3DProgram(diagram, true);
        else if (auto *code = editor(); code && !activeProgramPath().isEmpty())
            save3DProgram(code, true);
    })->setObjectName("saveProgramCopyAction");
    file->addSeparator();
    auto *saveAction=file->addAction(studio::Localization::text("Сохранить"), this, [this] {
        saveProject();
    }, QKeySequence::Save);
    file->addAction(studio::Localization::text("Сохранить проект как…"), this, &MainWindow::saveProjectAs)
        ->setObjectName("mainSaveProjectAsAction");
    // Keep the contextual shortcut for standalone program copies and recovery.
    auto *saveAsAction = new QAction(studio::Localization::text("Сохранить как…"), this);
    saveAsAction->setShortcuts(QKeySequence::SaveAs);
    connect(saveAsAction, &QAction::triggered, this, [this] {
        if (UserPaths::isDraftProject(m_projectPath) && !editing3DProgram()) {
            saveProjectAs();
            return;
        }
        ensureFolderProjectLocation(false);
        const auto source = activeProgramPath();
        if (auto *diagram = activeDiagramEditor(); diagram && diagram != m_blocks)
            save3DProgram(diagram, true);
        else if (!m_standaloneProgram.isEmpty() && m_projectPath.isEmpty() && !source.isEmpty())
            save3DProgram(m_editors->currentWidget(), true);
        else if (!source.isEmpty() && m_stack->currentWidget() == m_workspace &&
                 m_codeWorkspace->currentWidget() == m_textCodePage && editor() && !QFileInfo(source).isFile())
            save3DProgram(editor(), true);
        else saveProjectAs();
    });
    // Both workspaces share these actions and retain one shortcut registration.
    saveAction->setObjectName("mainSaveAction");saveAsAction->setObjectName("mainSaveAsAction");
    const auto ensureBinding=[](QAction *action,const QString &binding){
        auto shortcuts=action->shortcuts();const QKeySequence key(binding,QKeySequence::PortableText);
        if(!shortcuts.contains(key))shortcuts.prepend(key);action->setShortcuts(shortcuts);
    };
    ensureBinding(saveAction,QStringLiteral("Ctrl+S"));ensureBinding(saveAsAction,QStringLiteral("Ctrl+Shift+S"));
    addAction(saveAction);addAction(saveAsAction);
    auto *diagrams = file->addMenu(studio::Localization::text("Блок-схемы"));
    diagrams->setObjectName("projectDiagramMenu");
    diagrams->menuAction()->setVisible(false);
    addDiagramAction(diagrams, studio::Localization::text("Новая блок-схема…"), "new");
    addDiagramAction(diagrams, studio::Localization::text("Пример: движение по линии…"), "exampleRegulator");
    addDiagramAction(diagrams, studio::Localization::text("Пример: подпрограммы…"), "exampleMove");
    diagrams->addSeparator();
    addDiagramAction(diagrams, studio::Localization::text("Экспорт C++…"), "exportCpp");
    addDiagramAction(diagrams, studio::Localization::text("Экспорт Python…"), "exportPython");
    file->addSeparator();
    file->addAction(studio::Localization::text("Закрыть проект"), this, &MainWindow::closeProjectToHome);
    file->addAction(studio::Localization::text("Выход"), this, &QWidget::close, QKeySequence::Quit)->setObjectName("mainQuitAction");
    auto *edit = menuBar()->addMenu(studio::Localization::text("Правка"));
    edit->addAction(
        studio::Localization::text("Отменить"), this,
        [this] {
            if (m_workspace->currentIndex() == 1)
                m_canvas->undo();
            else if (editor())
                editor()->undo();
        },
        QKeySequence::Undo);
    edit->addAction(
        studio::Localization::text("Повторить"), this,
        [this] {
            if (m_workspace->currentIndex() == 1)
                m_canvas->redo();
            else if (editor())
                editor()->redo();
        },
        QKeySequence::Redo);
    edit->addAction(
        studio::Localization::text("Найти…"), this,
        [this] {
            if (auto *code = editor()) code->openSearch();
        },
        QKeySequence::Find);
    edit->addAction(studio::Localization::text("Заменить…"), this, [this] {
        if (auto *code = editor()) code->openSearch(true);
    });
    for (auto *action : edit->actions()) action->setProperty("editorOnly", true);
    addActions(edit->actions());
    menuBar()->removeAction(edit->menuAction());
    auto *run = menuBar()->addMenu(studio::Localization::text("Программа"));
    auto *changeZm = run->addAction(studio::Localization::text("Сменить контроллер…"));
    changeZm->setVisible(false);
    changeZm->setObjectName("changeZmController");
    connect(changeZm, &QAction::triggered, this, [this] {
        auto *choice = findChild<QComboBox *>(activeE6Visual() ? "zmVisualController" : "zmProgramController");
        if (choice && choice->isVisible() && choice->isEnabled()) choice->showPopup();
    });
    run->setObjectName("mainProgramMenu");
    m_runAction =
        run->addAction(studio::Localization::text("▶ Старт в 2D"), this, &MainWindow::runSimulation, QKeySequence(Qt::CTRL | Qt::Key_F5));
    auto *open2DAction = run->addAction(studio::Localization::text("Открыть 2D"), this,
                                       [this] { transferCurrentProgram(false); }, QKeySequence(Qt::Key_F5));
    open2DAction->setObjectName("open2DAction");
    run->addAction(studio::Localization::text("Открыть 3D-модель"), this, [this] { transferCurrentProgram(true); });
    run->addAction(studio::Localization::text("Собрать для 2D"), this, &MainWindow::buildOnly, QKeySequence(Qt::CTRL | Qt::Key_B))
        ->setObjectName("build2DAction");
    run->addAction(
        studio::Localization::text("Пауза / Продолжить модель"), this,
        [this] {
            if (m_processes.isEmpty() && !m_python->running() && m_unoProcesses.isEmpty())
                return;
            setPlanarRunning(!m_running);
            pauseUnoProcesses(!m_running);
            m_stateLabel->setText(m_running ? studio::Localization::text("Выполнение в 2D") : studio::Localization::text("Пауза"));
        },
        QKeySequence(Qt::Key_F8))->setObjectName("pause2DAction");
    m_stopAction = run->addAction(studio::Localization::text("■ Стоп"), this, &MainWindow::stopSimulationByUser, QKeySequence(Qt::SHIFT | Qt::Key_F5));
    addDiagramAction(run, studio::Localization::text("Отменить действие в схеме"), "undo");
    addDiagramAction(run, studio::Localization::text("Повторить действие в схеме"), "redo");
    run->addSeparator();
    auto *devicesPortsAction = run->addAction(studio::Localization::text("Настроить порты…"), this, &MainWindow::configureProgramPorts);
    devicesPortsAction->setObjectName("devicesPortsAction");
    auto *navigation = findChild<QToolBar *>("workspaceNavigation");
    auto *ports = new QToolButton(navigation);
    ports->setObjectName("codeDevicesPortsButton");
    ports->setToolButtonStyle(Qt::ToolButtonTextOnly);
    ports->setDefaultAction(devicesPortsAction);
    navigation->addWidget(ports)->setObjectName("codeDevicesPortsTool");
    auto *schematic = new QToolButton(navigation);
    schematic->setObjectName("arduinoSchematicEditorButton");
    schematic->setToolButtonStyle(Qt::ToolButtonTextOnly);
    schematic->setText(Localization::text("Редактор схем"));
    connect(schematic, &QToolButton::clicked, this, [this] { showSchematicEditor(); });
    auto *schematicAction = navigation->addWidget(schematic);
    schematicAction->setObjectName("arduinoSchematicEditorAction");
    schematicAction->setVisible(false);
    run->addAction(studio::Localization::text("Подключить EV3…"), this, [this] { openRobotConnection(true); })->setProperty("connectRobot", true);
    auto *firmwareAction = run->addAction(studio::Localization::text("Обновление прошивки ZMROBO…"), this, &MainWindow::checkZMROBOFirmware);
    firmwareAction->setObjectName("zmFirmwareAction");
    firmwareAction->setIconText(Localization::text("Прошивка…"));
    const auto zmComponent = InstalledComponents::Component::Zmrobo;
    firmwareAction->setEnabled(InstalledComponents::available(zmComponent));
#ifdef Q_OS_WIN
    const auto firmwareHint = Localization::text("Скачать прошивку на USB-диск контроллера.");
#else
    const auto firmwareHint = Localization::text("Проверить версию и обновить ZMROBO по USB");
#endif
    firmwareAction->setToolTip(firmwareAction->isEnabled() ? firmwareHint
                                                          : InstalledComponents::unavailableReason(zmComponent));
    auto *firmware = new QToolButton(navigation);
    firmware->setObjectName("codeZmFirmwareButton");
    firmware->setToolButtonStyle(Qt::ToolButtonTextOnly);
    firmware->setDefaultAction(firmwareAction);
    auto *firmwareTool = navigation->addWidget(firmware);
    firmwareTool->setObjectName("codeZmFirmwareTool");
    firmwareTool->setVisible(false);
    auto *ev3Recovery = run->addAction(QStringLiteral("Прошивка EV3…"), this, [this] {
        for (;;) {
            auto normal = EV3Connection::discoverUSB(), recovery = EV3Connection::discoverUpdateUSB();
            QMessageBox box(this);
            box.setWindowTitle(QStringLiteral("Прошивка LEGO EV3"));
            const QString state = normal.size()+recovery.size()>1 ? QStringLiteral("Найдено несколько устройств. Оставьте один EV3.") :
                !recovery.isEmpty() ? QStringLiteral("EV3 в режиме Updating… (USB 0694:0006).") :
                !normal.isEmpty() ? QStringLiteral("EV3 подключён (USB 0694:0005). Сохраните файлы с блока перед восстановлением.") :
                QStringLiteral("EV3 не обнаружен. Подключите блок к компьютеру кабелем USB.");
            box.setText(state);
            box.setInformativeText(QStringLiteral("Тестовая версия только проверяет подключение. Запись прошивки отключена. Для восстановления доступна инструкция LEGO."));
            box.setDetailedText(QStringLiteral("Если EV3 не загружается, удерживайте кнопки «Назад», центральную и правую. При перезапуске отпустите «Назад». Когда появится Updating…, отпустите остальные кнопки. Дальнейшие действия выполняйте по инструкции LEGO."));
            auto *refresh = box.addButton(QStringLiteral("Проверить ещё раз"), QMessageBox::ActionRole);
            auto *manual = box.addButton(QStringLiteral("Инструкция LEGO"), QMessageBox::HelpRole);
            box.addButton(QMessageBox::Close);
            box.exec();
            if (box.clickedButton() == refresh) continue;
            if (box.clickedButton() == manual)
                QDesktopServices::openUrl(QUrl(QStringLiteral("https://education.lego.com/en-gb/product-resources/mindstorms-ev3/downloads/firmware-update/")));
            break;
        }
    });
    ev3Recovery->setIconText(QStringLiteral("Прошивка…"));
    auto *ev3Button = new QToolButton(navigation);
    ev3Button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    ev3Button->setDefaultAction(ev3Recovery);
    auto *ev3Tool = navigation->addWidget(ev3Button);
    ev3Tool->setObjectName("codeEv3RecoveryTool");
    ev3Tool->setVisible(false);
    m_compileAction = run->addAction(studio::Localization::text("Скомпилировать программу"), this, &MainWindow::compileProgram,
                                    QKeySequence(Qt::Key_F7));
    m_compileAction->setObjectName("compileProgramAction");
    m_uploadAction =
        run->addAction(studio::Localization::text("Загрузить на робота"), this, &MainWindow::upload, QKeySequence(Qt::Key_F6));
    m_uploadAction->setObjectName("uploadProgramAction");
    m_uploadAction->setIconText(Localization::text("Загрузить"));
    run->addAction(studio::Localization::text("Запустить на ZMROBO"), this, &MainWindow::runOnZMROBO)->setProperty("zmOnly", true);
    run->addAction(studio::Localization::text("Остановить ZMROBO"), this, &MainWindow::stopOnZMROBO)->setProperty("zmOnly", true);
    run->addAction(studio::Localization::text("Запустить на SPIKE"), this, &MainWindow::runOnSpike)->setProperty("spikeOnly", true);
    run->addAction(studio::Localization::text("Остановить SPIKE"), this, [this] {
        if (m_spikeDevice->connected()) m_spikeDevice->request("stop");
    })->setProperty("spikeOnly", true);
    run->addAction(studio::Localization::text("Память ZMROBO…"), this, [this] {
        if (!activeProgramPath().isEmpty()) configureProgramMemory();
        else { open2D(); m_robotPanel->setCurrentWidget(m_robotMemory); }
    })->setProperty("zmOnly", true);
    auto *elfAction = run->addAction(studio::Localization::text("Загрузить готовый ELF…"), this, [this] {
        if (buildBusy()) return;
        auto file = QFileDialog::getOpenFileName(this, studio::Localization::text("Программа для EV3"), UserPaths::programDirectory(),
                                                 "ARM ELF (*.elf)");
        if (file.isEmpty())
            return;
        continueWithEv3([this, file] {
            QApplication::setOverrideCursor(Qt::WaitCursor);
            deployProgram(file, QFileInfo(file).completeBaseName());
            QApplication::restoreOverrideCursor();
        });
    });
    elfAction->setObjectName("ev3LoadElfAction");
    elfAction->setProperty("ev3Only", true);
    run->addAction(studio::Localization::text("Остановить программу EV3"), this, [this] { m_device->stopProgram(); })->setProperty("ev3Only", true);
    run->addAction(studio::Localization::text("Прочитать вывод EV3"), this, [this] {
        if (!m_device->isConnected()) {
            QMessageBox::information(this, "EV3", studio::Localization::text("Подключи кирпич."));
            return;
        }
        auto directory = m_device->activeProgramDirectory();
        if (directory.isEmpty()) {
            QMessageBox::information(this, "EV3", m_device->uploadedProgramPath().isEmpty()
                ? studio::Localization::text("Сначала загрузи программу из этой среды.")
                : studio::Localization::text("У программы в байткоде EV3 нет файла вывода. Результат виден на экране контроллера."));
            return;
        }
        auto bytes = m_device->downloadFile(directory + "/output.log");
        if (bytes.isEmpty() && !m_device->lastError().isEmpty())
            QMessageBox::warning(this, "EV3", m_device->lastError());
        else
            log(studio::Localization::text("[Вывод EV3]\n") + QString::fromUtf8(bytes));
    });
    run->addAction(studio::Localization::text("Напряжение аккумулятора EV3"), this, [this] {
        if (!m_device->isConnected()) {
            QMessageBox::information(this, "EV3", studio::Localization::text("Подключи кирпич."));
            return;
        }
        auto volts = m_device->readBattery();
        if (volts < 0)
            QMessageBox::warning(this, "EV3", m_device->lastError());
        else
            QMessageBox::information(this, studio::Localization::text("Аккумулятор EV3"), QString::number(volts, 'f', 2) + studio::Localization::text(" В"));
    });
    for (auto *action : run->actions()) if (action->text().contains("EV3") && !action->property("connectRobot").toBool()) action->setProperty("ev3Only", true);
    auto *field = new QMenu(studio::Localization::text("Полигон"), this);
    field->setObjectName("fieldMenu");
    field->addAction(studio::Localization::text("Создать"), this, &MainWindow::newField);
    field->addAction(studio::Localization::text("Открыть полигон…"), this, &MainWindow::openField);
    field->addAction(studio::Localization::text("Сохранить полигон…"), this, &MainWindow::exportField);
    field->addAction(studio::Localization::text("Сохранить в мои полигоны"), this, &MainWindow::saveField);
    auto *subprograms = menuBar()->addMenu(Localization::text("Подпрограммы"));
    subprograms->setObjectName("subprogramMenu");
    subprograms->menuAction()->setVisible(false);
    addDiagramAction(subprograms, Localization::text("Сохранить в библиотеку"), "saveSubprogramLibrary");
    addDiagramAction(subprograms, Localization::text("Загрузить из библиотеки"), "loadSubprogramLibrary");
    addDiagramAction(subprograms, Localization::text("Сохранить в файл"), "saveSubprogramFile");
    addDiagramAction(subprograms, Localization::text("Загрузить из файла"), "loadSubprogramFile");
    auto *tools = menuBar()->addMenu(studio::Localization::text("Вид"));
    addDiagramAction(tools, studio::Localization::text("Показывать сетку"), "showGrid", true);
    addDiagramAction(tools, studio::Localization::text("Привязка к сетке"), "snapToGrid", true);
    addDiagramAction(tools, studio::Localization::text("Показывать параметры блоков"), "showLabels", true);
    addDiagramAction(tools, studio::Localization::text("Показать C++ блок-схемы"), "toggleCode", true);
    auto *colourCommands = tools->addAction(studio::Localization::text("Цветные команды"));
    colourCommands->setObjectName("colouredCommandsAction");
    colourCommands->setCheckable(true);
    colourCommands->setChecked(CommandBrowser::coloured());
    connect(colourCommands, &QAction::toggled, this, [this](bool enabled) {
        QSettings().setValue("commands/coloured", enabled);
        refreshPlatformCommands();
        refreshCommandTheme();
    });
    auto *preferences = tools->addAction(studio::Localization::text("Настройки…"), this, [this] {
        QDialog dialog(this);
        dialog.setObjectName("applicationSettingsDialog");
        dialog.setWindowTitle(studio::Localization::text("Настройки RoboMost"));
        dialog.setMinimumWidth(580);
        auto *layout = new QVBoxLayout(&dialog);
        auto *languageCaption = new QLabel(Localization::text("Язык интерфейса"), &dialog);
        auto *interfaceLanguage = new QComboBox(&dialog);
        interfaceLanguage->setObjectName("interfaceLanguage");
        for (const auto &choice : Localization::availableLanguages())
            interfaceLanguage->addItem(choice.second, choice.first);
        const auto savedLanguage = QSettings().value(QStringLiteral("ui/language"), Localization::language()).toString();
        interfaceLanguage->setCurrentIndex(qMax(0, interfaceLanguage->findData(savedLanguage)));
        languageCaption->setBuddy(interfaceLanguage);
        layout->addWidget(languageCaption);
        layout->addWidget(interfaceLanguage);
        auto *languageHint = new QLabel(Localization::text("Язык изменится при следующем запуске RoboMost."), &dialog);
        languageHint->setWordWrap(true);
        layout->addWidget(languageHint);
        auto *coloured = new QCheckBox(studio::Localization::text("Цветные команды в текстовом редакторе"));
        coloured->setObjectName("colouredCommands");
        coloured->setChecked(CommandBrowser::coloured());
        coloured->setToolTip(studio::Localization::text("Сними флажок, чтобы список и названия команд в коде были одноцветными."));
        layout->addWidget(coloured);
        auto *editorOptions = new QFormLayout;
        auto *editorFontSize = new QSpinBox(&dialog);
        editorFontSize->setObjectName("editorFontSize");
        editorFontSize->setRange(CodeEditor::minimumFontSize, CodeEditor::maximumFontSize);
        editorFontSize->setValue(CodeEditor::preferredFontSize());
        editorFontSize->setSuffix(" пт");
        editorOptions->addRow(studio::Localization::text("Размер шрифта в редакторе кода"), editorFontSize);
        layout->addLayout(editorOptions);
        auto *tourOptions = new QHBoxLayout;
        auto *tourEnabled = new QCheckBox(Localization::text("Показывать обучение"), &dialog);
        tourEnabled->setObjectName("guidedTourEnabled");
        tourEnabled->setChecked(guidedToursEnabled());
        auto *resetTour = new QPushButton(Localization::text("Сбросить обучение"), &dialog);
        resetTour->setObjectName("guidedTourReset");
        resetTour->setAutoDefault(false);
        bool resetTourOnSave = false;
        connect(resetTour, &QPushButton::clicked, &dialog, [&, tourEnabled, resetTour] {
            resetTourOnSave = true;
            tourEnabled->setChecked(true);
            resetTour->setText(Localization::text("Сбросить после сохранения"));
            resetTour->setEnabled(false);
        });
        tourOptions->addWidget(tourEnabled);
        tourOptions->addWidget(resetTour);
        tourOptions->addStretch();
        layout->addLayout(tourOptions);
        auto *folderLabel = new QLabel(studio::Localization::text("Папка для новых проектов и программ"));
        layout->addWidget(folderLabel);
        auto *folder = new QLineEdit(UserPaths::programDirectory());
        folder->setObjectName("programSaveDirectory");
        folder->setReadOnly(true);
        auto *row = new QHBoxLayout;
        row->addWidget(folder, 1);
        auto *browse = new QPushButton(studio::Localization::text("Выбрать…"));
        row->addWidget(browse);
        connect(browse, &QPushButton::clicked, &dialog, [&dialog, folder] {
            const auto path = QFileDialog::getExistingDirectory(&dialog, studio::Localization::text("Папка программ"), folder->text());
            if (!path.isEmpty()) folder->setText(path);
        });
        layout->addLayout(row);
        auto *reset = new QPushButton(studio::Localization::text("Использовать Документы / RoboMost"));
        layout->addWidget(reset, 0, Qt::AlignLeft);
        connect(reset, &QPushButton::clicked, &dialog, [folder] { folder->setText(UserPaths::rootDirectory()); });
        auto *fields = new QLabel(studio::Localization::text("Мои полигоны: ") + QDir::toNativeSeparators(UserPaths::fieldDirectory()));
        fields->setWordWrap(true);
        layout->addWidget(fields);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Save)->setText(studio::Localization::text("Сохранить"));
        buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) {
            QSettings settings;
            const auto nextLanguage = interfaceLanguage->currentData().toString();
            settings.setValue(QStringLiteral("ui/language"), nextLanguage);
            settings.setValue("commands/coloured", coloured->isChecked());
            CodeEditor::setPreferredFontSize(editorFontSize->value());
            UserPaths::setProgramDirectory(folder->text());
            if (auto *action = findChild<QAction *>("colouredCommandsAction")) {
                QSignalBlocker guard(action);
                action->setChecked(coloured->isChecked());
            }
            refreshPlatformCommands();
            refreshCommandTheme();
            saveGuidedTourSettings(tourEnabled->isChecked(), resetTourOnSave);
            if (nextLanguage != savedLanguage && nextLanguage != Localization::language())
                QMessageBox::information(this, Localization::text("Язык интерфейса"),
                    Localization::text("Язык изменится при следующем запуске RoboMost."));
        }
    });
    preferences->setObjectName("applicationSettings");
    addAppearanceMenus(tools, true);
    tools->addSeparator();
    tools->addAction(studio::Localization::text("Компиляторы и пути…"), this, &MainWindow::settings)->setProperty("toolSettings", true);
    auto *help = menuBar()->addMenu(studio::Localization::text("Справка"));
    addDiagramAction(help, studio::Localization::text("Команды блок-схемы"), "textHelp");
    help->addAction(studio::Localization::text("Команды и первый запуск"), this, &MainWindow::showHelp);
    help->addAction(Localization::text("Горячие клавиши"), this, [this] { KeyboardShortcuts::show(this); })
        ->setObjectName("keyboardShortcutsAction");
    auto *presentation = help->addAction(QString(), this, [this] { showPresentation(workspacePresentation()); });
    presentation->setObjectName("workspacePresentationAction");
    presentation->setVisible(false);
    connect(help, &QMenu::aboutToShow, this, [this, presentation] {
        const auto deck = workspacePresentation();
        presentation->setText(presentationTitle(deck));
        presentation->setVisible(deck != PresentationDeck::None);
    });
    help->addAction(tr("Сообщить об ошибке или предложить улучшение…"), this, &MainWindow::reportFeedback)
        ->setObjectName("reportFeedbackAction");
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX) || defined(Q_OS_MACOS) || defined(ROBOMOST_BUILD_UPDATE_TESTS)
    studio::updates::addVersionAction(help, this);
#endif
    help->addAction(studio::Localization::text("О программе"), this, [this] {
        const auto about = QStringLiteral(
            "<p><b>RoboMost %1</b><br>%2</p>"
            "<p>LEGO Mindstorms, SPIKE, ZMROBO, VEX IQ, Arduino.<br>%3</p>"
            "<p><b>%4</b></p><p><small>%5</small></p>")
            .arg(QCoreApplication::applicationVersion().toHtmlEscaped(),
                 studio::Localization::text("Среда программирования и моделирования роботов.").toHtmlEscaped(),
                 studio::Localization::text("Код, блоки, блок-схемы и конструктор роботов.").toHtmlEscaped(),
                 studio::Localization::text("RoboMost разработан с помощью искусственного интеллекта (ИИ).").toHtmlEscaped(),
                 studio::Localization::text("Сторонние компоненты перечислены в THIRD_PARTY_NOTICES.md.").toHtmlEscaped());
        QMessageBox::about(this, "RoboMost", about);
    });
    const auto addProgramButton = [navigation](QAction *action, const char *name) {
        auto *control = new QToolButton(navigation);
        control->setToolButtonStyle(Qt::ToolButtonTextOnly);
        control->setDefaultAction(action);
        auto *entry = navigation->addWidget(control);
        entry->setObjectName(name);
        entry->setVisible(false);
    };
    addProgramButton(m_compileAction, "codeCompileTool");
    addProgramButton(m_uploadAction, "codeUploadTool");
    m_projectName = new QLabel(navigation);
    m_projectName->setObjectName("workspaceProjectName");
    m_projectName->setMaximumWidth(144);
    navigation->addWidget(m_projectName);
    auto *fieldButton = new QToolButton;
    fieldButton->setText(studio::Localization::text("Полигоны"));
    fieldButton->setObjectName("fieldMenuButton");
    fieldButton->setMenu(field);
    fieldButton->setPopupMode(QToolButton::InstantPopup);
    if (auto *layout = m_workspace->widget(1)->findChild<QHBoxLayout *>("simulationHeader")) layout->insertWidget(0, fieldButton);


}

MainWindow::PresentationDeck MainWindow::presentationForPlatform(const QString &platform) {
    if (platform == "ev3") return PresentationDeck::Lego;
    if (platform == "zmrobo") return PresentationDeck::Zmrobo;
    if (platform == "arduino") return PresentationDeck::Arduino;
    if (platform == "vex") return PresentationDeck::VexIQ;
    return PresentationDeck::None;
}

QString MainWindow::presentationTitle(PresentationDeck deck) {
    switch (deck) {
    case PresentationDeck::Overview: return Localization::text("Обзор RoboMost");
    case PresentationDeck::Lego: return Localization::text("Презентация LEGO");
    case PresentationDeck::Zmrobo: return Localization::text("Презентация ZMROBO");
    case PresentationDeck::Arduino: return Localization::text("Презентация Arduino");
    case PresentationDeck::VexIQ: return Localization::text("Презентация VEX IQ");
    case PresentationDeck::Aquarobots: return Localization::text("Презентация «Аквароботы»");
    case PresentationDeck::None: return {};
    }
    return {};
}

MainWindow::PresentationDeck MainWindow::workspacePresentation() const {
    if (m_stack->currentWidget() != m_workspace) return PresentationDeck::None;
    if (waterWorkspaceActive()) return PresentationDeck::Aquarobots;
    if (m_workspace->currentWidget() == m_simulation3D) {
        const auto controller = m_simulation3D->activeController();
        if (ZMRobotData::supportedController(controller)) return PresentationDeck::Zmrobo;
        if (controller == "UNO") return PresentationDeck::Arduino;
        if (VexIQ::isController(controller)) return PresentationDeck::VexIQ;
        if (controller == "EV3" || controller == "NXT" || controller == "SPIKE") return PresentationDeck::Lego;
        return PresentationDeck::None;
    }
    return presentationForPlatform(activePlatform());
}

void MainWindow::showPresentation(PresentationDeck deck, QWidget *owner) {
    QString folder;
    switch (deck) {
    case PresentationDeck::Overview: folder = QStringLiteral("overview"); break;
    case PresentationDeck::Lego: folder = QStringLiteral("lego"); break;
    case PresentationDeck::Zmrobo: folder = QStringLiteral("zmrobo"); break;
    case PresentationDeck::Arduino: folder = QStringLiteral("arduino"); break;
    case PresentationDeck::VexIQ: folder = QStringLiteral("vex"); break;
    case PresentationDeck::Aquarobots: folder = QStringLiteral("water"); break;
    case PresentationDeck::None: return;
    }
    auto *parent = owner ? owner : this;
    for (auto *existing : parent->findChildren<QDialog *>(QStringLiteral("presentationViewer"), Qt::FindDirectChildrenOnly)) {
        if (existing->property("deck").toString() != folder) continue;
        existing->showNormal();
        existing->raise();
        existing->activateWindow();
        return;
    }
    const QDir directory(QDir(dataDirectory(QStringLiteral("presentations"))).filePath(folder));
    const auto slides = directory.entryList({QStringLiteral("slide-*.jpg")}, QDir::Files, QDir::Name);
    const auto title = presentationTitle(deck);
    if (slides.isEmpty()) {
        QMessageBox::warning(parent, title, Localization::text("Не удалось открыть презентацию."));
        return;
    }
    auto *viewer = new PresentationViewer(title, directory, slides, parent);
    viewer->setProperty("deck", folder);
    if (owner)
        viewer->open();
    else
        viewer->show();
}

void MainWindow::reportFeedback() {
    if (auto *draft = findChild<QDialog *>("feedbackDialog", Qt::FindDirectChildrenOnly)) {
        draft->showNormal();
        draft->raise();
        draft->activateWindow();
        return;
    }
    QString mode, controller;
    if (m_arduino && m_stack->currentWidget() == m_arduino) {
        mode = m_arduino->isCodePage() ? "Код Arduino" : "Схема Arduino";
        controller = QStringLiteral("Arduino %1").arg(m_arduino->document().boardId.toUpper());
    } else if (m_workspace->currentWidget() == m_simulation3D) {
        mode = "3D";
        controller = m_simulation3D->activeController();
    } else if (m_workspace->currentWidget() == m_codeWorkspace) {
        auto *blocks = qobject_cast<BlocksEditor *>(m_editors->currentWidget());
        if (robotBlocksPageActive()) blocks = m_blocks;
        mode = blocks ? (VisualProgram::kind(blocks->project()) == "diagram" ? "Блок-схема" : "Блоки") : "Код";
        controller = blocks ? blocks->project().value("controller").toString()
                            : editorRobotProfile(editor()).value("controller").toString();
    } else {
        mode = "2D";
        controller = m_world->robotConfig(m_contextRobot).value("controller").toString();
    }
    const QUrl endpoint(QStringLiteral("https://xn----9sbhi5bbbhefcna.xn--p1ai/api/robomost/feedback"));
    auto *dialog = new FeedbackDialog(endpoint, mode, controller, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this] {
        showSuccessToast(studio::Localization::text("Сообщение отправлено"),
                         QStringLiteral("feedbackSentToast"));
    });
    dialog->show();
}

QString MainWindow::dataDirectory(const QString &part) const {
    QString root = ApplicationPaths::dataDirectory() + "/resources/" + part;
    if (QDir(root).exists())
        return root;
    return QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/" + part;
}

CodeEditor *MainWindow::editor() const {
    return qobject_cast<CodeEditor *>(m_editors->currentWidget());
}

QString MainWindow::currentSource() const {
    return editor() ? editor()->property("path").toString() : m_entry;
}

void MainWindow::log(const QString &text) {
    if (!m_output)
        return;
    auto c = m_output->textCursor();
    c.movePosition(QTextCursor::End);
    c.insertText(text.endsWith('\n') ? text : text + "\n");
    m_output->setTextCursor(c);
    if (m_fieldOutput && m_fieldOutput->isVisible())
        m_fieldOutput->moveCursor(QTextCursor::End);
}

bool MainWindow::has3DPrograms() const {
    for (int index = 0; m_editors && index < m_editors->count(); ++index)
        if (m_editors->widget(index)->property("controller3D").isValid()) return true;
    return false;
}

bool MainWindow::editing3DProgram() const {
    return m_workspace && m_workspace->currentWidget() == m_codeWorkspace && m_codeWorkspace->currentWidget() == m_textCodePage && m_editors->currentWidget()
        && m_editors->currentWidget()->property("controller3D").isValid();
}

bool MainWindow::save3DProgram(QWidget *tab, bool copy, bool onlyIfChanged, QString *savedPath) {
    if (!copy && !ensureFolderProjectLocation()) return false;
    const auto source = tab->property("path").toString();
    QFileInfo file(source);
    QString path = source;
    if (copy) {
        const auto suffix = file.suffix();
        auto directory = file.absoluteDir();
        if (!directory.exists()) directory = QDir(UserPaths::programDirectory());
        if (!directory.exists()) directory = QDir::home();
        path = QFileDialog::getSaveFileName(this, studio::Localization::text("Сохранить копию программы"),
                                          directory.absoluteFilePath(file.fileName()),
                                          QString("Программа (*.%1)").arg(suffix));
        if (path.isEmpty()) return false;
        if (QFileInfo(path).suffix().isEmpty()) path += "." + suffix;
        if (savedPath && QFileInfo(path).suffix().compare(suffix, Qt::CaseInsensitive) != 0) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение программы"), studio::Localization::text("Выбери файл с расширением .") + suffix + ".");
            return false;
        }
        if (savedPath && sourcePathIdentity(path) == sourcePathIdentity(source)) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение программы"), studio::Localization::text("Выбери другое место для копии."));
            return false;
        }
    }
    QByteArray bytes;
    auto *code = qobject_cast<CodeEditor *>(tab);
    auto *blocks = qobject_cast<BlocksEditor *>(tab);
    if (code) bytes = code->source().toUtf8();
    else if (blocks) {
        QString error;
        if (!blocks->flush(&error)) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение блоков"), error);
            return false;
        }
        const auto project = blocks->project();
        if (onlyIfChanged && !tab->property("modified3D").toBool() &&
            tab->property("savedBlockProject").toJsonObject() == project) return true;
        bytes = QJsonDocument(project).toJson();
    } else return false;
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
        QMessageBox::warning(this, studio::Localization::text("Сохранение программы"),
            studio::Localization::text("Не удалось сохранить файл:\n%1\n\n%2")
                .arg(QDir::toNativeSeparators(path), output.errorString()));
        return false;
    }
    if (!copy || sourcePathIdentity(path) == sourcePathIdentity(source)) {
        if (code) code->markSaved();
        else {
            tab->setProperty("savedBlockProject", blocks->project());
            tab->setProperty("modified3D", false);
        }
        const int index = m_editors->indexOf(tab);
        if (index >= 0) m_editors->setTabText(index, file.fileName());
    }
    if (savedPath) *savedPath = QFileInfo(path).absoluteFilePath();
    statusBar()->showMessage(studio::Localization::text("Программа сохранена"), 3500);
    return true;
}

bool MainWindow::confirm3DProgram(QWidget *tab) {
    if (auto *code = qobject_cast<CodeEditor *>(tab)) {
        if (!code->isModified()) return true;
    } else if (auto *blocks = qobject_cast<BlocksEditor *>(tab)) {
        QString error;
        if (!blocks->flush(&error)) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение блоков"), error);
            return false;
        }
        if (!tab->property("modified3D").toBool()) return true;
    }
    const auto answer = askSave(this, "Программа 3D-модели",
        "Сохранить изменения в файле «" + QFileInfo(tab->property("path").toString()).fileName() + "»?");
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && save3DProgram(tab));
}

void MainWindow::open3DProgram(const QString &path, const QString &controller, const QString &robotId,
                               const QJsonValue &water, const QJsonObject &robot) {
    QFileInfo file(path);
    if (!file.isAbsolute() || !file.isFile() ||
        !InstalledComponents::availableIn3D(controller.isEmpty() ? "EV3" : controller, water.toBool())) return;
    const auto full = file.absoluteFilePath();
    if (!VisualProgram::fileKind(full).isEmpty()) {
        openVisualProgram(full, controller, true);
    } else {
        auto selected = controller;
        const auto language = ControllerProfile::sourceKind(full);
        if (selected.isEmpty()) selected = programController(full);
        if (selected.isEmpty()) selected = language == "python" ? "E6" : language == "nxc" ? "NXT" : "EV3";
        const bool zm = QStringList{"E6", "E7", "M6"}.contains(selected);
        const bool supported = VexIQ::isController(selected)
            ? language == "cpp" || (selected == "IQ2" && language == "python")
            : language == "python" ? zm || selected == "SPIKE" || selected == "EV3"
            : language == "nxc" ? selected == "NXT"
            : selected == "EV3" || (ControllerProfile::zmNative(selected, language));
        if (!supported) return;
        openSource(full, selected);
    }
    if (auto *tab = m_editors->currentWidget(); tab && tab->property("path").toString() == full) {
        tab->setProperty("robot3D", robotId);
        tab->setProperty("water3D", water.toBool(m_simulation3D->waterOnly()));
        auto configuration = m_simulation3D->portsRobotConfiguration(robotId);
        if (configuration.isEmpty()) configuration = robot;
        if (auto *editor = qobject_cast<BlocksEditor *>(tab);
            editor && configuration.value("controller") == editor->project().value("controller")) {
            editor->setRobotConfiguration(configuration);
        }
    }
    refreshFiles();
    syncWorkspaceLanguage();
    refreshPlatformCommands();
    updateWorkspaceVisibility();
}

void MainWindow::openVisualProgram(const QString &path, const QString &controller, bool scene3D) {
    const QFileInfo file(path);
    if (!file.isAbsolute() || !file.isFile()) return;
    const auto full = file.absoluteFilePath();
    const auto kind = VisualProgram::fileKind(full);
    const bool diagram = kind == "diagram";
    const QString title = diagram ? "Блок-схема" : "Программа из блоков";
    auto selected = controller;
    QString error;
    const auto project = readBlockProgramFile(full, &error);
    if (selected.isEmpty()) selected = project.value("controller").toString();
    if (project.isEmpty() || VisualProgram::kind(project) != kind || project.value("controller") != selected) {
        QMessageBox::warning(this, title, error.isEmpty() ? studio::Localization::text("Программа предназначена для другого контроллера.") : error);
        return;
    }
    // A standalone ZMROBO program can target a physical controller, just like a diagram.
    const bool hardwareCapable = diagram || ControllerProfile::zmDevice(selected);
    BlocksEditor *blocks = nullptr;
    for (int index = 0; index < m_editors->count(); ++index) {
        auto *other = qobject_cast<BlocksEditor *>(m_editors->widget(index));
        if (other && other->property("path").toString() == full) {
            blocks = other;
            break;
        }
    }
    if (!blocks) {
        blocks = new BlocksEditor;
        blocks->setProperty("path", full);
        blocks->setProperty("scene3D", scene3D || !hardwareCapable);
        blocks->setProperty("savedBlockProject", project);
        blocks->setDarkTheme(!Theme::isLight(), Theme::isBlue());
        blocks->setProject(project);
        m_editors->addTab(blocks, file.fileName());
        connect(blocks, &BlocksEditor::workspaceChanged, this, [this, blocks] {
            blocks->setProperty("modified3D", true);
            const int index = m_editors->indexOf(blocks);
            if (index >= 0) m_editors->setTabText(index, QFileInfo(blocks->property("path").toString()).fileName() + " *");
        });
        connect(blocks, &BlocksEditor::open2DRequested, this, [this, blocks](const QString &) {
            if (m_editors->currentWidget() == blocks)
                transferCurrentProgram(blocks->property("controller3D").isValid());
        });
        connect(blocks, &BlocksEditor::compileRequested, this, [this, blocks, diagram](const QString &code) {
            if (m_editors->currentWidget() != blocks) return;
            if (VexIQ::isController(blocks->project().value("controller").toString()))
                buildVex(false, blocks);
            else if (activeE6Visual() == blocks && QStringList{"c", "cpp"}.contains(blocks->project().value("codeLanguage").toString()))
                buildE6C(false, blocks);
            else if (activeZMVisualForHardware() == blocks)
                processZMVisual(blocks, ZMVisualAction::Check, code);
            else if (blocks->property("scene3D").toBool())
                statusBar()->showMessage(diagram ? studio::Localization::text("Блок-схема проверена. Запуск доступен в 3D-модели.")
                                                 : studio::Localization::text("Программа из блоков проверена. Запуск доступен в 3D-модели."), 5000);
            else compileProgram();
        });
        if (hardwareCapable) {
            connect(blocks, &BlocksEditor::run2DRequested, this, [this, blocks](const QString &) {
                if (blocks->property("scene3D").toBool()) m_workspace->setCurrentWidget(m_simulation3D);
                else runSimulation();
            });
            connect(blocks, &BlocksEditor::uploadRequested, this, [this, blocks](const QString &) {
                if (activeDiagramEditor() != blocks && activeZMVisualForHardware() != blocks) return;
                if (VexIQ::isController(blocks->project().value("controller").toString())) { buildVex(true, blocks); return; }
                if (activeEv3Visual() == blocks && ev3VisualUploadLanguage() != "cpp") return;
                if (!blocks->property("scene3D").toBool()) upload();
            });
            connect(blocks, &BlocksEditor::connectDeviceRequested, this, &MainWindow::connectDevice);
            connect(blocks, &BlocksEditor::stopRequested, this, &MainWindow::stopSimulationByUser);
        }
        connect(blocks, &BlocksEditor::themeToggleRequested, this, [this] { setTheme(!Theme::isLight()); });
        connect(blocks, &BlocksEditor::errorOccurred, this, [this](const QString &message) {
            statusBar()->showMessage(message, 9000);
        });
        connect(blocks, &BlocksEditor::readyChanged, this, [this](bool) { syncWorkspaceLanguage(); });
        connect(blocks, &BlocksEditor::ev3UploadMenuRequested, this, &MainWindow::showEv3VisualUploadMenu);
        connect(blocks, &BlocksEditor::uploadRequested, this, [this, blocks] {
            if (VisualProgram::kind(blocks->project()) != "diagram" && VexIQ::isController(blocks->project().value("controller").toString())) buildVex(true, blocks);
            else if (activeEv3Visual() == blocks && ev3VisualUploadLanguage() != "cpp") uploadEv3Visual(blocks);
            else if (activeE6Visual() == blocks && !editing3DProgram() && e6VisualUploadLanguage() != "python") buildE6C(true, blocks);
        });
        if (diagram) connect(blocks, &BlocksEditor::diagramMenuStateChanged, this, &MainWindow::updateDiagramMenu);
        connect(blocks, &BlocksEditor::fileActionRequested, this, [this, blocks, diagram](const QString &action) {
            if ((action == "save" || action == "saveAs") && UserPaths::isDraftProject(m_projectPath) &&
                !blocks->property("scene3D").toBool())
                saveProject();
            else if (action == "save" || action == "saveAs") save3DProgram(blocks, action == "saveAs");
            else if (action == "new" && diagram)
                createDiagramFile(BlocksEditor::emptyDiagram(blocks->project().value("controller").toString(),
                                                            blocks->project().value("spikeProfile").toString()), "Новая блок-схема.rmdiagram");
            else if (action == "open" && diagram) openStandaloneProgramDialog();
            else if (action == "ports") configureProgramPorts();
            else if (action == "devices") configurePorts();
            else if (action == "exampleRegulator") openDiagramExample("line-regulator.rmdiagram");
            else if (action == "exampleMove") openDiagramExample("move-and-limit.rmdiagram");
            else if ((action == "exportPython" || action == "exportCpp") && !blocks->cppSource().trimmed().isEmpty() && blocks->errors().isEmpty()) {
                const bool cpp = action == "exportCpp";
                const QString extension = cpp ? ".cpp" : ".py";
                const QString language = cpp ? "C++" : "Python";
                const auto title = "Экспорт " + language;
                const auto path = QFileDialog::getSaveFileName(this, title + "…",
                    UserPaths::programSuggestion(QFileInfo(blocks->property("path").toString()).completeBaseName() + extension),
                    language + " (*" + extension + ")");
                if (path.isEmpty()) return;
                QSaveFile output(path.endsWith(extension, Qt::CaseInsensitive) ? path : path + extension);
                const auto bytes = blocks->cppSource().toUtf8();
                if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit())
                    QMessageBox::warning(this, title, output.errorString());
            }
        });
    }
    if (hardwareCapable) {
        const bool newScene = blocks->property("scene3D").toBool() != scene3D;
        blocks->setProperty("scene3D", scene3D);
        blocks->setProperty("controller3D", scene3D ? QVariant(selected) : QVariant());
        const auto configuration = scene3D ? QJsonObject{} : m_world->robotConfig(robotBoundToProgram2D(full));
        blocks->setRobotConfiguration(configuration);
        if (newScene) blocks->reload();
    } else {
        blocks->setProperty("controller3D", selected);
        blocks->setProperty("scene3D", true);
    }
    m_editors->setCurrentWidget(blocks);
    showCodePage();
}


void MainWindow::openSource(const QString &path, const QString &controller3D) {
    QString full = QFileInfo(path).absoluteFilePath();
    if (full.endsWith(".rmcircuit", Qt::CaseInsensitive)) { openArduinoRobotCode(full); return; }
    const auto select = [this, &controller3D](QWidget *tab) {
        if (!controller3D.isEmpty()) tab->setProperty("controller3D", controller3D);
        m_editors->setCurrentWidget(tab);
        refreshPortAliases();
        showCodePage();
    };
    if ((controller3D.isEmpty() || m_folderProject) && !m_sourceFiles.contains(full)) {
        m_sourceFiles.append(full);
        if (!m_loading && m_standaloneProgram.isEmpty())
            m_dirty = true;
    }
    for (int i = 0; i < m_editors->count(); ++i)
        if (m_editors->widget(i)->property("path").toString() == full) {
            select(m_editors->widget(i));
            return;
        }
    if (auto *retained = takeSharedEditor(full)) {
        m_editors->addTab(retained, QFileInfo(full).fileName() + (retained->isModified() ? " *" : ""));
        retained->show();
        select(retained);
        return;
    }
    QFile f(full);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, studio::Localization::text("Файл"), f.errorString());
        return;
    }
    auto *e = new CodeEditor;
    connect(e, &CodeEditor::pythonDiagnosticsRequested, this,
            [this, e](quint64 revision, const QString &source, const QStringList &commands) {
        const auto robot = editorRobotProfile(e);
        const auto path = e->property("path").toString();
        if(e->language()=="cpp"){
            NativeCheck::start(e,revision,path,source,robot);
            return;
        }
        const bool ev3 = ControllerProfile::ev3Python(robot, path);
        e->setPortAliases(ProgramPortNames::identifiers(ProgramPortNames::read(e, robot)));
        m_python->checkInEditor(e, path, source, commands,
                                 [guard = QPointer<CodeEditor>(e), revision, ev3](const QJsonArray &diagnostics) {
            if (guard)
                guard->setPythonDiagnostics(revision, ev3 ? EV3PythonCompiler::editorDiagnostics(diagnostics) : diagnostics);
        }, ev3 ? PythonRunner::EditorTarget::EV3 : PythonRunner::EditorTarget::Generic);
    });
    if (!controller3D.isEmpty()) e->setProperty("controller3D", controller3D);
    e->setLanguage(ControllerProfile::sourceKind(full));
    if (e->language() == "basic") e->setBasicCommands(EV3BasicCompiler::catalog());
    if (full.endsWith(".ino", Qt::CaseInsensitive)) e->setCppCommands(arduino::ArduinoReference::completionCommands());
    e->setProperty("path", full);
    e->setSource(QString::fromUtf8(f.readAll()));
    e->markSaved();
    m_editors->addTab(e, QFileInfo(full).fileName());
    const auto updateModifiedState = [this, e] {
        if (!m_loading && m_standaloneProgram.isEmpty())
            m_dirty = true;
        int i = m_editors->indexOf(e);
        if (i >= 0)
            m_editors->setTabText(i, QFileInfo(e->property("path").toString()).fileName() +
                                         (e->isModified() ? " *" : ""));
    };
    connect(e, &QPlainTextEdit::textChanged, this, updateModifiedState);
    connect(e, &CodeEditor::deviceConfigurationChanged, this, updateModifiedState);
    if (controller3D.isEmpty()) synchronizePortDeclarations(false);
    select(e);
}

void MainWindow::clearEditors(bool include3D) {
    for (int index = m_editors->count() - 1; index >= 0; --index) {
        auto *w = m_editors->widget(index);
        if (!include3D && w->property("controller3D").isValid()) continue;
        m_editors->removeTab(index);
        delete w;
    }
}

void MainWindow::openProject(const QString &path) {
    if (path.endsWith(".rforma", Qt::CaseInsensitive)) { openForma({}, path); return; }
    if (RoboCodeImport::supportedExtension(path)) {
        if (importRoboCodeProject(path)) UserPaths::rememberOpenedFile(path);
        return;
    }
    if (path.endsWith(".rmschematic", Qt::CaseInsensitive)) { showSchematicEditor(path); return; }
    if (!VisualProgram::fileKind(path).isEmpty() ||
        (ControllerProfile::basicSource(path) || QStringList{"cpp", "c", "cc", "cxx", "py", "ino", "nxc"}.contains(QFileInfo(path).suffix().toLower()))) {
        openStandaloneProgram(path);
        return;
    }
    if (path.endsWith(".rmcircuit", Qt::CaseInsensitive) ||
        arduino::CircuitDocument::isCircuitFile(path)) { showArduinoCircuits(path); return; }
    if (!workspaceSwitching() && !maybeSave())
        return;
    QJsonObject obj;
    QString root;
    const bool bundledSource = ProjectBundle::isBundle(path);
    if (bundledSource) {
        root = projectWorkspace();
        QString error;
        if (!ProjectBundle::open(path, root, &obj, &error)) {
            QMessageBox::warning(this, studio::Localization::text("Открытие проекта"), error);
            return;
        }
    } else if (path.endsWith(".xml", Qt::CaseInsensitive) || path.endsWith(".zmproject", Qt::CaseInsensitive)) {
        QString error;
        obj = FieldLibrary::loadFile(path, &error);
        if (obj.isEmpty()) {
            QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
            return;
        }
        root = QFileInfo(path).absolutePath();
    } else {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, studio::Localization::text("Открытие"), file.errorString());
            return;
        }
        QJsonParseError parse;
        obj = QJsonDocument::fromJson(file.readAll(), &parse).object();
        if (parse.error != QJsonParseError::NoError) {
            const bool known=QStringList{"robomost","ev3project","ev3field","zmfield","json"}.contains(QFileInfo(path).suffix().toLower());
            QMessageBox::warning(this, studio::Localization::text("Открытие"),
                known ? parse.errorString() : studio::Localization::text("Неподдерживаемый тип файла"));
            return;
        }
        root = QFileInfo(path).absolutePath();
        if (obj.value("format") != "ev3-studio-project" && obj.value("format") != "robomost-folder-project") {
            QString error; const auto typed = FieldLibrary::loadFile(path, &error);
            if (typed.isEmpty()) { QMessageBox::warning(this, studio::Localization::text("Открытие поля"), error); return; }
            obj = typed;
        }
    }
    if (obj.value("format")!="robomost-folder-project" && obj.contains("scene3D") &&
        !RoboFormaStore::restore(obj,QDir(root))) {
        QMessageBox::warning(this,Localization::text("Открыть проект"),Localization::text("Не удалось открыть сборку."));
        return;
    }
    if (obj.value("format") == "robomost-folder-project") {
        QString manifestPath=path;
        if (bundledSource) {
            // A packaged folder project keeps its field files beside the
            // extracted manifest. The original bundle is never overwritten.
            const auto draft=QDir(UserPaths::draftDirectory()).filePath("draft-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
            manifestPath=QDir(draft).filePath("Untitled/Untitled.robomost");
            if(!QDir().mkpath(draft) || !QDir().rename(root,QFileInfo(manifestPath).absolutePath()) ||
               QFileInfo::exists(manifestPath) || !RoboFormaStore::write(manifestPath,QJsonDocument(obj).toJson(QJsonDocument::Compact))) {
                QMessageBox::warning(this,Localization::text("Открыть проект"),Localization::text("Не удалось открыть сборку."));
                return;
            }
        }
        if (loadFolderProject(manifestPath, obj) && !workspaceSwitching()) UserPaths::rememberOpenedFile(path);
        return;
    }
    QMap<int, QString> blockFiles;
    QMap<int, QJsonObject> fileBlockProjects;
    QMap<int, QString> robotControllers;
    for (const auto &value : obj.value("scene").toObject().value("robots").toArray()) {
        const auto robot = value.toObject();
        robotControllers.insert(robot.value("id").toInt(-1), robot.value("controller").toString("EV3"));
    }
    for (const auto &value : obj.value("programs").toArray()) {
        const auto row = value.toObject();
        if (!row.contains("blockFile")) continue;
        const auto relative = row.value("blockFile").toString();
        const auto id = row.value("robot").toInt(-1);
        const auto kind = row.value("kind").toString();
        if (id < 0 || blockFiles.contains(id) || !VisualProgram::isVisual(kind) ||
            !robotControllers.contains(id) || !ProjectResources::safeRelativePath(relative) ||
            VisualProgram::fileKind(relative) != kind) {
            QMessageBox::warning(this, studio::Localization::text("Открытие проекта"), studio::Localization::text("Некорректная ссылка на файл визуальной программы."));
            return;
        }
        const auto absolute = QDir(root).absoluteFilePath(relative);
        QString error;
        const auto project = readBlockProgramFile(absolute, &error);
        if (project.isEmpty() || VisualProgram::kind(project) != kind || project.value("controller") != robotControllers.value(id)) {
            QMessageBox::warning(this, studio::Localization::text("Открытие проекта"), error.isEmpty()
                ? studio::Localization::text("Формат программы или контроллер робота не совпадает.") : error);
            return;
        }
        blockFiles[id] = absolute;
        fileBlockProjects[id] = project;
    }
    // Keep the previous workspace identity until its scene has been captured.
    // In particular, standalone files must never be merged into a portable project.
    const auto resetFileBindings = [this] {
        m_folderProject = false;
        m_standaloneProgram.clear();
        m_defaultProgramController.clear();
        m_programControllers.clear();
        m_blockProgramFiles.clear();
        m_simulation3D->setProjectState({});
    };
    const bool portableImport = obj.value("importedPrograms").isArray();
    if (portableImport) {
        root = projectWorkspace(); const QDir workspace(root); auto scene = obj; scene.remove("importedPrograms");
        QMap<int, QJsonObject> robots; for (const auto &value : scene["robots"].toArray()) robots[value.toObject()["id"].toInt()] = value.toObject();
        QJsonArray files, programs; QString entry, activeKind = "field"; int activeRobot = -1;
        for (const auto &value : obj["importedPrograms"].toArray()) {
            const auto imported = value.toObject(); const int id = imported["robot"].toInt(-1); if (!robots.contains(id)) continue;
            QString kind = imported["kind"].toString(ControllerProfile::language(robots[id]));
            const auto blockProject = imported["blockProject"].toObject();
            if (!blockProject.isEmpty()) { QString error; if (!BlocksEditor::validateProject(blockProject, &error)) { QMessageBox::warning(this, studio::Localization::text("Импорт блоков"), error); return; } kind = VisualProgram::kind(blockProject); }
            QString file;
            const auto source = imported["source"].toString();
            if (!source.isEmpty()) {
                file = QString("robot_%1").arg(id + 1) + (kind == "c" ? QString(".c") : kind == "cpp" ? QString(".cpp") : ControllerProfile::extension(robots[id]));
                QSaveFile output(workspace.filePath(file)); const auto bytes = source.toUtf8();
                if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) { QMessageBox::warning(this, studio::Localization::text("Импорт программы"), output.errorString()); return; }
                files.append(file);
            }
            if (file.isEmpty() && blockProject.isEmpty()) continue;
            programs.append(QJsonObject{{"robot", id}, {"file", file}, {"kind", kind}, {"blockProject", blockProject}});
            if (activeRobot < 0) { activeRobot = id; activeKind = kind; entry = file; }
        }
        obj = QJsonObject{{"format", "ev3-studio-project"}, {"version", 2}, {"language", activeKind}, {"activeRobot", activeRobot}, {"entry", entry}, {"files", files}, {"programs", programs}, {"scene", scene}};
    }
    if (obj.value("format").toString() != "ev3-studio-project") {
        QString error; stop(); m_loading = true;
        if (!m_world->loadScene(studioScene(obj), &error)) { m_loading = false; QMessageBox::warning(this, studio::Localization::text("Полигон"), error); return; }
        resetFileBindings();
        m_blocks->setActive(false); CommandBrowser::clearHelp(this);
        clearEditors(); m_sourceFiles.clear(); m_sourceScopes.clear(); m_assetFiles.clear(); m_programs.clear(); m_programKinds.clear(); m_blockProjects.clear(); m_programScopes.clear(); m_pendingImportedBlocks.clear();
        m_robotBanks.clear(); m_robotProgramBanks.clear(); m_projectDir = projectWorkspace(); m_projectPath.clear(); m_entry.clear(); m_kind = "field";
        m_fieldPath = UserPaths::ownsField(path) ? QFileInfo(path).absoluteFilePath() : QString();
        const auto robots = m_world->scene()["robots"].toArray(); m_contextRobot = robots.isEmpty() ? -1 : robots.first().toObject()["id"].toInt();
        const auto robot = m_world->robotConfig(m_contextRobot); m_blocks->setRobotConfiguration(robot); m_blocks->setProject(BlocksEditor::emptyProject(robot["controller"].toString("EV3")));
        replaceSharedScene();
        m_loading = false; m_dirty = false; m_canvas->clearHistory(); refreshRobots(); syncFieldControls(); refreshFiles(); syncWorkspaceLanguage();
        m_stack->setCurrentIndex(1); m_workspace->setCurrentIndex(1); m_canvas->fitToView(); setWindowTitle(QFileInfo(path).completeBaseName() + " — RoboMost");
        return;
    }
    auto resolve = [&root](QString p) {
        return QFileInfo(p).isAbsolute() ? p : QDir(root).absoluteFilePath(p);
    };
    auto resolveScope = [&](const QString &scope) {
        if (scope.isEmpty() || scope == ".") return root;
        if (ProjectResources::safeRelativePath(scope) || !bundledSource) return QDir::cleanPath(resolve(scope));
        return QString();
    };
    QString entry =
        obj.value("entry").toString().isEmpty() ? QString() : resolve(obj.value("entry").toString());
    if (!VisualProgram::isVisual(obj.value("language").toString("cpp")) && !entry.isEmpty() && !QFileInfo::exists(entry)) {
        QMessageBox::warning(this, studio::Localization::text("Проект"), studio::Localization::text("Не найден основной файл: ") + entry);
        return;
    }
    if (VisualProgram::isVisual(obj.value("language").toString())) {
        const auto project = obj.value("blockProject").toObject();
        QString error;
        if (!project.isEmpty() && !BlocksEditor::validateProject(project, &error)) {
            QMessageBox::warning(this, studio::Localization::text("Проект из блоков"), error);
            return;
        }
    }
    QString worldError;
    auto scene = obj.value("scene").toObject();
    if (scene.isEmpty())
        scene = World::defaultScene("line");
    scene = studioScene(scene);
    const auto incomingRobots = scene["robots"].toArray();
    const int firstIncomingId = incomingRobots.isEmpty() ? 0 : incomingRobots.first().toObject()["id"].toInt();
    const auto identity = obj["workspaceProgramIdentity"].toString(path);
    QJsonObject commonScene;
    if (!prepareSharedProgramScene(scene, identity, obj["sharedSceneId"].toString(), &commonScene, &worldError)) {
        QMessageBox::warning(this, studio::Localization::text("Открытие проекта"), worldError); return;
    }
    stop();
    m_loading = true; m_blocks->setActive(false); CommandBrowser::clearHelp(this);
    if (!m_world->loadScene(commonScene, &worldError)) {
        m_loading = false;
        QMessageBox::warning(this, studio::Localization::text("Проект"), worldError);
        return;
    }
    resetFileBindings();
    m_canvas->clearHistory();
    m_sourceFiles.clear(); m_sourceScopes.clear();
    m_projectPath = portableImport ? QString() : QFileInfo(path).absoluteFilePath();
    m_projectDir = root;
    m_simulation3D->setProjectState(obj.value("scene3D").toObject(),root);
    for (const auto &value : obj["sourceScopes"].toArray()) {
        const auto scope = resolveScope(value.toString());
        if (!scope.isEmpty()) m_sourceScopes.append(scope);
    }
    m_fieldPath.clear();
    m_assetFiles.clear();
    for (auto value : obj.value("assets").toArray()) {
        const auto path = value.toString();
        if (ProjectResources::safeRelativePath(path) && !RoboFormaStore::isAssemblyAsset(path))
            m_assetFiles.append(path);
    }
    m_regions->setChecked(obj.value("regionsVisible").toBool(false));
    m_kind = obj.value("language").toString("cpp");
    syncWorkspaceLanguage();
    m_entry = entry;
    if (m_blocks) m_blocks->setProject(obj.value("blockProject").toObject());
    restoreRobotBanks(obj.value("robotBanks").toObject());
    m_programs.clear(); m_programKinds.clear(); m_blockProjects.clear(); m_programScopes.clear(); m_pendingImportedBlocks.clear(); m_contextRobot = -1;
    for (auto val : obj.value("programs").toArray()) {
        auto row = val.toObject();
        const int id = row.value("robot").toInt();
        if (!row.value("file").toString().isEmpty()) m_programs[id] = resolve(row.value("file").toString());
        m_programKinds[id] = row.value("kind").toString(ControllerProfile::sourceKind(m_programs.value(id)));
        if (const auto project = row.value("blockProject").toObject(); !project.isEmpty())
            m_blockProjects[id] = project;
        const auto sourceRoot = row["sourceRoot"].toString();
        auto scope = resolveScope(sourceRoot);
        if (!bundledSource && sourceRoot.isEmpty() && !m_programs.value(id).isEmpty() &&
            !ProjectResources::safeRelativePath(QDir(root).relativeFilePath(m_programs.value(id))))
            scope = QFileInfo(m_programs.value(id)).absolutePath();
        if (!scope.isEmpty()) m_programScopes[id] = scope;
        if (VisualProgram::isVisual(m_programKinds[id]) && row["compileRequired"].toBool()) m_pendingImportedBlocks.insert(id);
    }
    for (auto file = blockFiles.cbegin(); file != blockFiles.cend(); ++file) {
        const int id = file.key();
        m_blockProgramFiles[id] = file.value();
        m_blockProjects[id] = fileBlockProjects.value(id);
        m_pendingImportedBlocks.insert(id);
    }
    const int firstId = firstIncomingId;
    if (m_programKinds.isEmpty()) { m_programKinds[firstId] = m_kind; if (!m_entry.isEmpty()) m_programs[firstId] = m_entry; }
    const int activeId = obj["activeRobot"].toInt(firstId);
    bool hasActive = false;
    for (const auto &entry : incomingRobots) hasActive |= entry.toObject()["id"].toInt() == activeId;
    m_contextRobot = hasActive ? activeId : firstId;
    const auto activeBlocks = obj["blockProject"].toObject();
    if (VisualProgram::isVisual(m_kind) && !activeBlocks.isEmpty() && !m_blockProjects.contains(m_contextRobot)) {
        m_blockProjects[m_contextRobot] = activeBlocks;
        m_programKinds[m_contextRobot] = VisualProgram::kind(activeBlocks);
    }
    m_kind = m_programKinds.value(m_contextRobot, "field"); m_entry = m_programs.value(m_contextRobot);
    finishSharedProgramChange();
    m_blocks->setRobotConfiguration(m_world->robotConfig(m_contextRobot));
    m_blocks->setProject(m_blockProjects.value(m_contextRobot, BlocksEditor::emptyProject(m_world->robotConfig(m_contextRobot)["controller"].toString("EV3"))));
    clearEditors();
    QStringList projectFiles;
    for (const auto &file : obj.value("files").toArray()) {
        const auto source = resolve(file.toString());
        if (QFileInfo(source).isFile()) {
            projectFiles.append(source);
            if (!m_sourceFiles.contains(source)) m_sourceFiles.append(source);
        }
    }
    for (const auto &value : obj.value("programs").toArray()) {
        const auto program = value.toObject();
        const auto block = program.value("blockFile").toString();
        if (!block.isEmpty())
            projectFiles.append(resolve(block));
        else if (!VisualProgram::isVisual(program.value("kind").toString()))
            projectFiles.append(resolve(program.value("file").toString()));
    }
    const auto savedTab = obj.value("activeProgram").toString();
    const auto savedPath = !savedTab.isEmpty() && (!bundledSource || ProjectResources::safeRelativePath(savedTab))
        ? resolve(savedTab) : QString();
    const bool embeddedBlocks = !QFileInfo(savedPath).isFile() && VisualProgram::isVisual(m_kind) &&
                                !m_blockProgramFiles.contains(m_contextRobot);
    const auto activePath = QFileInfo(savedPath).isFile() ? savedPath : robotProgramFile(m_contextRobot);
    const bool hasProgramTabs = restoreProjectProgramTabs(projectFiles, embeddedBlocks ? QString() : activePath);
    m_mode->setCurrentIndex(obj.value("mode").toInt());

    {
        auto preset = obj.value("preset").toString();
        int ix = m_preset->findData(preset);
        if (ix < 0) {
            for (int i = 0; i < m_preset->count(); ++i)
                if (QFileInfo(m_preset->itemData(i).toString()).fileName() == QFileInfo(preset).fileName()) {
                    ix = i;
                    break;
                }
        }
        if (ix >= 0)
            m_preset->setCurrentIndex(ix);
    }
    m_robotCombo->setCurrentIndex(m_robotCombo->findData(m_contextRobot));
    syncWorkspaceLanguage();
    m_loading = false;
    syncFieldControls();
    if (!m_world->scene().value("fieldProfile").toObject().contains("seed"))
        m_fieldVariant = std::clamp(obj.value("variant").toInt() + 1, 1, std::max(1, m_fieldVariantCount));
    m_dirty = sharedSceneDirty();
    for (int i = 0; i < m_editors->count(); ++i)
        if (auto *edit = qobject_cast<CodeEditor *>(m_editors->widget(i)))
            m_dirty = m_dirty || edit->isModified();
    m_stack->setCurrentIndex(1);
    m_blocks->setActive(VisualProgram::isVisual(m_kind));
    if (embeddedBlocks) showCodePage(true);
    else if (hasProgramTabs) showCodePage();
    else m_workspace->setCurrentIndex(1);
    refreshFiles();
    refreshRobots();
    m_canvas->fitToView();
    if (!programCompatible(m_contextRobot)) {
        const QString message = "Программа предназначена для другого контроллера. Назначь выбранному роботу совместимую программу. Исходная программа сохранена.";
        log(message);
        statusBar()->showMessage(message, 9000);
    }
    setWindowTitle(QFileInfo(path).completeBaseName() + " — RoboMost");
    auto recent = QSettings().value("projects/recent").toStringList();
    const auto recentPath = portableImport ? QFileInfo(path).absoluteFilePath() : m_projectPath;
    recent.removeAll(recentPath);
    recent.prepend(recentPath);
    while (recent.size() > 10)
        recent.removeLast();
    QSettings().setValue("projects/recent", recent);
    if (!workspaceSwitching()) UserPaths::rememberOpenedFile(path);
}

bool MainWindow::saveSources() {
    if (!ensureFolderProjectLocation()) return false;
    for (int index = 0; index < m_editors->count(); ++index) {
        auto *tab = m_editors->widget(index);
        if (!qobject_cast<BlocksEditor *>(tab)) continue;
        // A native Save may arrive before the browser publishes its debounced edit.
        if ((tab == m_editors->currentWidget() || tab->property("modified3D").toBool()) &&
            !save3DProgram(tab, false, true)) return false;
    }
    if (VisualProgram::isVisual(m_kind) && m_blocks && !m_blockProgramFiles.contains(m_contextRobot)) {
        QString error;
        if (m_blocks->isReady() && !m_blocks->flush(&error)) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение блоков"), error);
            return false;
        }
        if (m_blocks->isReady() && m_blocks->errors().isEmpty() && !m_blocks->cppSource().trimmed().isEmpty())
            if (!prepareBlocksSource(m_blocks->cppSource())) return false;
        m_blockProjects[m_contextRobot] = m_blocks->project();
        if (!m_blocks->errors().isEmpty()) m_programs.remove(m_contextRobot);
    }
    if (!synchronizePortDeclarations())
        return false;
    QSet<QString> sharedSources;
    for (const auto &path : m_sourceFiles) sharedSources.insert(sourcePathIdentity(path));
    for (const auto &path : m_programs) sharedSources.insert(sourcePathIdentity(path));
    QMap<QString, CodeEditor *> pending;
    const auto editors = findChildren<CodeEditor *>();
    for (auto *editor : editors) {
        const auto path = editor->property("path").toString();
        if (path.isEmpty() || !editor->isModified()) continue;
        const auto key = sourcePathIdentity(path);
        if (m_editors->indexOf(editor) < 0 && !sharedSources.contains(key)) continue;
        if (pending.contains(key) && pending.value(key)->source() != editor->source()) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение"), studio::Localization::text("В разных открытых проектах есть несовпадающие изменения одного файла: ") + path);
            return false;
        }
        pending[key] = editor;
    }
    for (auto it = pending.cbegin(); it != pending.cend(); ++it) {
        auto *e = it.value();
        QSaveFile f(e->property("path").toString());
        const auto bytes = e->source().toUtf8();
        if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение"),
                studio::Localization::text("Не удалось сохранить файл:\n%1\n\n%2")
                    .arg(QDir::toNativeSeparators(f.fileName()), f.errorString()));
            return false;
        }
        for (auto *saved : editors)
            if (sourcePathIdentity(saved->property("path").toString()) == it.key() && saved->source() == e->source())
                saved->markSaved();
        const int index = m_editors->indexOf(e);
        if (index >= 0) m_editors->setTabText(index, QFileInfo(f.fileName()).fileName());
    }
    return true;
}

QJsonObject MainWindow::projectJson() const {
    QJsonArray files, programs, assets, scopes;
    QDir root(m_projectDir);
    const auto *selectedTab = m_codeWorkspace->currentWidget() == m_textCodePage ? m_editors->currentWidget() : nullptr;
    const auto selectedProgram = selectedTab ? selectedTab->property("path").toString() : QString();
    for (const auto &path : m_sourceFiles)
        files.append(root.relativeFilePath(path));
    for (const auto &scope : m_sourceScopes) {
        const auto relative = root.relativeFilePath(scope);
        scopes.append(relative == "." ? QString() : ProjectResources::safeRelativePath(relative) ? relative : scope);
    }
    for (const auto &path : m_assetFiles) {
        const auto full = root.absoluteFilePath(path), relative = root.relativeFilePath(full);
        assets.append(ProjectResources::safeRelativePath(relative) ? relative : full);
    }
    for (auto it = m_blockProgramFiles.cbegin(); it != m_blockProgramFiles.cend(); ++it)
        programs.append(QJsonObject{{"robot", it.key()}, {"kind", m_programKinds.value(it.key())}, {"blockFile", root.relativeFilePath(it.value())}});
    for (auto it = m_programs.cbegin(); it != m_programs.cend(); ++it) {
        if (m_blockProgramFiles.contains(it.key())) continue;
        programs.append(QJsonObject{{"robot", it.key()}, {"file", root.relativeFilePath(it.value())},
            {"sourceRoot", m_programScopes.value(it.key()).isEmpty() ? QString() : root.relativeFilePath(m_programScopes.value(it.key()))},
            {"compileRequired", m_pendingImportedBlocks.contains(it.key())},
            {"kind", m_programKinds.value(it.key(), ControllerProfile::sourceKind(it.value()))},
            {"blockProject", VisualProgram::isVisual(m_kind) && m_contextRobot == it.key() ? m_blocks->project() : m_blockProjects.value(it.key())}});
    }
    for (auto it = m_programKinds.cbegin(); it != m_programKinds.cend(); ++it)
        if (!m_programs.contains(it.key()) && !m_blockProgramFiles.contains(it.key()) && VisualProgram::isVisual(it.value())) programs.append(QJsonObject{{"robot", it.key()}, {"kind", it.value()},
            {"sourceRoot", m_programScopes.value(it.key()).isEmpty() ? QString() : root.relativeFilePath(m_programScopes.value(it.key()))},
            {"compileRequired", m_pendingImportedBlocks.contains(it.key())},
            {"blockProject", m_contextRobot == it.key() ? m_blocks->project() : m_blockProjects.value(it.key())}});
    return {{"format", "ev3-studio-project"},
            {"version", 2},
            {"sharedSceneId", sharedSceneId()},
            {"activeRobot", m_contextRobot},
            {"language", m_entry.isEmpty() && !VisualProgram::isVisual(m_kind) ? QString("field") : m_kind},
            {"entry", m_entry.isEmpty() ? QString() : root.relativeFilePath(m_entry)},
            {"activeProgram", selectedProgram.isEmpty() ? QString() : root.relativeFilePath(selectedProgram)},
            {"files", files},
            {"assets", assets},
            {"sourceScopes", scopes},
            {"regionsVisible", m_regions->isChecked()},
            {"blockProject", VisualProgram::isVisual(m_kind) && m_blocks ? m_blocks->project() : QJsonObject{}},
            {"robotBanks", robotBanksJson()},
            {"programs", programs},
            {"scene", m_world->scene()},
            {"mode", m_mode->currentIndex()},
            {"variant", m_fieldVariantCount > 0 ? m_fieldVariant - 1 : -1},
            {"preset", m_preset->currentData().toString()}};
}

bool MainWindow::writeBundle(const QString &path, QString *error) {
    QTemporaryDir staging;
    if (!staging.isValid()) { *error = "Не удалось подготовить проект."; return false; }
    const QDir project(m_projectDir), stage(staging.path());
    const auto clean = [](const QString &path) {
        const QFileInfo file(path); const auto resolved = file.canonicalFilePath();
        return QDir::fromNativeSeparators(resolved.isEmpty() ? file.absoluteFilePath() : resolved);
    };
    const auto within = [](const QString &directory, const QString &file) {
#ifdef Q_OS_WIN
        return file.compare(directory, Qt::CaseInsensitive) == 0 || file.startsWith(directory + '/', Qt::CaseInsensitive);
#else
        return file == directory || file.startsWith(directory + '/');
#endif
    };
    QStringList roots;
    auto addRoot = [&](const QString &path) {
        if (path.isEmpty()) return;
        const auto directory = clean(path);
        if (QFileInfo(directory).isDir() && !roots.contains(directory)) roots.append(directory);
    };
    addRoot(m_projectDir);
    for (const auto &root : m_programScopes) addRoot(root);
    for (const auto &root : m_sourceScopes) addRoot(root);
    for (const auto &source : m_sourceFiles) addRoot(QFileInfo(source).absolutePath());
    for (const auto &source : m_blockProgramFiles) addRoot(QFileInfo(source).absolutePath());
    if (!m_entry.isEmpty()) addRoot(QFileInfo(m_entry).absolutePath());
    std::sort(roots.begin(), roots.end(), [](const QString &a, const QString &b) { return a.size() < b.size(); });
    const auto base = m_projectDir.isEmpty() ? QString() : clean(m_projectDir);
    QMap<QString, QString> prefixes;
    QSet<QString> externalPrefixes;
    const auto portableKey = [](const QString &name) {
        return name.normalized(QString::NormalizationForm_C).toCaseFolded();
    };
    auto occupiedPrefix = [&](const QString &candidate) {
        const auto key = portableKey(candidate);
        for (const auto &prefix : externalPrefixes) {
            const auto allocated = portableKey(prefix);
            if (!allocated.isEmpty() && (allocated == key || allocated.startsWith(key + '/') || key.startsWith(allocated + '/'))) return true;
        }
        if (base.isEmpty()) return false;
        auto directory = base;
        for (const auto &part : candidate.split('/')) {
            QString existing;
            for (const auto &entry : QDir(directory).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden))
                if (portableKey(entry.fileName()) == portableKey(part)) { existing = entry.absoluteFilePath(); break; }
            if (existing.isEmpty()) return false;
            directory = existing;
        }
        return true;
    };
    for (const auto &root : roots) {
        QString prefix; bool located = false;
        if (!base.isEmpty() && within(base, root)) { prefix = QDir(base).relativeFilePath(root); located = true; }
        for (auto it = prefixes.cbegin(); !located && it != prefixes.cend(); ++it)
            if (within(it.key(), root)) {
                prefix = QDir(it.value()).filePath(QDir(it.key()).relativeFilePath(root)); located = true;
            }
        if (!located) {
            const auto stem = "participants/" + QString::fromLatin1(QCryptographicHash::hash(root.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
            prefix = stem;
            for (int suffix = 2; occupiedPrefix(prefix); ++suffix) prefix = stem + '-' + QString::number(suffix);
            externalPrefixes.insert(prefix);
        }
        prefix = QDir::cleanPath(prefix);
        prefixes[root] = prefix == "." ? QString() : prefix;
    }
    auto bundlePath = [&](const QString &file) -> QString {
        const auto full = clean(file);
        QString selected;
        for (const auto &root : roots) if (within(root, full) && root.size() > selected.size()) selected = root;
        if (selected.isEmpty()) return {};
        const auto relative = QDir(selected).relativeFilePath(full);
        if (relative == ".") return prefixes.value(selected);
        const auto result = QDir::cleanPath(QDir(prefixes.value(selected)).filePath(relative));
        return ProjectResources::safeRelativePath(result) ? result : QString();
    };
    QStringList entries; QMap<QString, QString> mapping, portableNames;
    QSet<QString> assetNames;
    qint64 totalBytes = 0;
    auto write = [&](const QString &original, const QString &relative, const QByteArray &bytes) {
        if (!ProjectResources::safeRelativePath(relative)) { *error = "Недопустимый путь проекта: " + relative; return false; }
        const auto key = relative.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (portableNames.contains(key) && portableNames.value(key) != clean(original)) {
            *error = "Совпадают имена файлов проекта: " + relative; return false;
        }
        portableNames[key] = clean(original);
        totalBytes += bytes.size();
        if (bytes.size() > 128ll * 1024 * 1024 || totalBytes > 512ll * 1024 * 1024 || entries.size() >= 4096) {
            *error = "Проект превышает допустимый размер."; return false;
        }
        const auto destination = stage.absoluteFilePath(relative);
        QDir().mkpath(QFileInfo(destination).absolutePath()); QSaveFile output(destination);
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
            *error = output.errorString(); return false;
        }
        if (!entries.contains(relative)) entries.append(relative);
        return true;
    };
    std::function<bool(const QString &)> copySource;
    copySource = [&](const QString &original) {
        const QFileInfo info(original); const auto full = clean(original);
        if (mapping.contains(full)) return true;
        const auto relative = bundlePath(full);
        if (info.isSymLink() || relative.isEmpty()) { *error = "Исходник выходит за пределы папок программы: " + original; return false; }
        QFile input(original);
        if (!input.open(QIODevice::ReadOnly)) { *error = input.errorString(); return false; }
        if (input.size() > 128ll * 1024 * 1024) { *error = "Исходник больше 128 МБ."; return false; }
        mapping[full] = relative;
        if (full.endsWith(".rmcircuit", Qt::CaseInsensitive)) {
            if (m_arduino && (clean(m_arduino->projectPath()) == full || clean(m_arduinoDraft) == full))
                return write(original, relative, QJsonDocument(m_arduino->document().toJson()).toJson());
            return write(original, relative, input.readAll());
        }
        if (!VisualProgram::fileKind(full).isEmpty())
            return write(original, relative, input.readAll());
        auto code = QString::fromUtf8(input.readAll());
        if (!full.endsWith(".py", Qt::CaseInsensitive)) {
            auto found = QRegularExpression("(^[ \\t]*#[ \\t]*include[ \\t]*\\\")([^\\\"\\n]+)(\\\")", QRegularExpression::MultilineOption).globalMatch(code);
            QList<QRegularExpressionMatch> matches;
            while (found.hasNext()) matches.prepend(found.next());
            for (const auto &match : matches) {
                auto include = match.captured(2); include.replace('\\', '/');
                const auto header = QDir(info.absolutePath()).absoluteFilePath(include);
                if (!QFileInfo::exists(header)) continue;
                const auto sdk = clean(BuildManager::runtimeDirectory());
                if (within(sdk, clean(header))) {
                    code.replace(match.capturedStart(2), match.capturedLength(2), QFileInfo(header).fileName());
                    continue;
                }
                if (!copySource(header)) return false;
                const auto rewritten = QDir(stage.absoluteFilePath(QFileInfo(relative).path())).relativeFilePath(stage.absoluteFilePath(mapping.value(clean(header))));
                code.replace(match.capturedStart(2), match.capturedLength(2), rewritten);
            }
        }
        return write(original, relative, code.toUtf8());
    };
    auto copyBinary = [&](const QString &original) {
        const auto full = clean(original), relative = bundlePath(full);
        if (mapping.contains(full)) { assetNames.insert(mapping.value(full)); return true; }
        if (QFileInfo(original).isSymLink() || relative.isEmpty()) { *error = "Ресурс выходит за пределы папок программы: " + original; return false; }
        QFile input(original);
        if (!input.open(QIODevice::ReadOnly)) { *error = input.errorString(); return false; }
        if (input.size() > 128ll * 1024 * 1024) { *error = "Файл проекта больше 128 МБ."; return false; }
        if (!write(original, relative, input.readAll())) return false;
        mapping[full] = relative; assetNames.insert(relative); return true;
    };
    for (const auto &source : m_sourceFiles) if (!copySource(source)) return false;
    for (const auto &source : m_blockProgramFiles) if (!copySource(source)) return false;
    if (!m_entry.isEmpty() && !copySource(m_entry)) return false;
    for (const auto &source : m_programs) if (!source.isEmpty() && !copySource(source)) return false;
    for (const auto &bank : m_robotProgramBanks)
        for (const auto &source : bank) if (!source.isEmpty() && !copySource(source)) return false;
    QSet<QString> pythonRoots;
    for (auto it = m_programKinds.cbegin(); it != m_programKinds.cend(); ++it)
        if (ControllerProfile::language(m_world->robotConfig(it.key())) == "python")
            pythonRoots.insert(clean(m_programScopes.value(it.key(), m_projectDir)));
    for (const auto &root : pythonRoots) {
        QDirIterator modules(root, {"*.py"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (modules.hasNext()) {
            const auto file = modules.next(), relative = QDir(root).relativeFilePath(file);
            const auto parts = relative.split('/'); bool skip = false;
            for (const auto &part : parts)
                skip |= part.startsWith('.') || part == "__pycache__" || part == "venv" || part == "node_modules" || part == "build" || part.startsWith("build-") || part.startsWith("build_");
            if (!skip && !copySource(file)) return false;
        }
    }
    for (const auto &asset : m_assetFiles) if (!copyBinary(project.absoluteFilePath(asset))) return false;
    for (const auto &root : roots) {
        const QDir data(QDir(root).filePath("data"));
        if (!data.exists()) continue;
        QDirIterator files(data.absolutePath(), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (files.hasNext()) if (!copyBinary(files.next())) return false;
    }
    auto manifest = projectJson();
    manifest["entry"] = m_entry.isEmpty() ? QString() : mapping.value(clean(m_entry));
    const auto activeProgram = manifest.value("activeProgram").toString();
    if (!activeProgram.isEmpty())
        manifest["activeProgram"] = mapping.value(clean(project.absoluteFilePath(activeProgram)));
    QJsonArray sources, programs, scopes;
    for (const auto &source : m_sourceFiles) sources.append(mapping.value(clean(source)));
    for (const auto &value : manifest["programs"].toArray()) {
        auto row = value.toObject(); const int id = row["robot"].toInt();
        if (!m_programs.value(id).isEmpty()) row["file"] = mapping.value(clean(m_programs.value(id)));
        if (m_blockProgramFiles.contains(id)) row["blockFile"] = mapping.value(clean(m_blockProgramFiles.value(id)));
        const auto root = m_programScopes.value(id, m_projectDir);
        row["sourceRoot"] = root.isEmpty() ? QString() : bundlePath(root);
        programs.append(row);
    }
    manifest["files"] = sources; manifest["programs"] = programs;
    for (const auto &scope : m_sourceScopes) scopes.append(bundlePath(scope));
    manifest["sourceScopes"] = scopes;
    auto assets = assetNames.values(); assets.sort(); manifest["assets"] = QJsonArray::fromStringList(assets);
    auto banks = manifest.value("robotBanks").toObject();
    for (const auto &name : {QString("normal"), QString("rally")}) {
        auto bank = banks.value(name).toObject(); QJsonArray rows;
        for (const auto &entry : bank.value("programs").toArray()) {
            auto row = entry.toObject(); const auto full = project.absoluteFilePath(row["file"].toString());
            const auto target = mapping.value(clean(full));
            if (!target.isEmpty()) { row["file"] = target; rows.append(row); }
        }
        bank["programs"] = rows; if (!bank.isEmpty()) banks[name] = bank;
    }
    manifest["robotBanks"] = banks;
    QSet<QString> keys;
    const auto scene = m_simulation3D->projectState(m_projectDir);
    RoboFormaStore::collect(scene,keys);
    if (!keys.isEmpty()) {
        manifest["scene3D"] = scene;
        QMap<QString,QString> copies;
        if(!RoboFormaStore::attach(manifest,project,copies)){*error=Localization::text("Не удалось сохранить сборку.");return false;}
        for(auto it=copies.cbegin();it!=copies.cend();++it)
            if(!entries.contains(it.key())&&!write(it.value(),it.key(),RoboFormaStore::read(it.value())))return false;
    }
    return ProjectBundle::save(path, manifest, staging.path(), entries, error);
}

bool MainWindow::writeProject(const QString &p) {
    QDir().mkpath(QFileInfo(p).absolutePath());
    QString error;
    if (m_folderProject) {
        if (!writeFolderProject(p)) return false;
    } else if (portableProject(p)) {
        if (!writeBundle(p, &error)) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение проекта"), error);
            return false;
        }
    } else {
        QSaveFile file(p);
        if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(projectJson()).toJson()) < 0 ||
            !file.commit()) {
            QMessageBox::warning(this, studio::Localization::text("Проект"), file.errorString());
            return false;
        }
    }
    m_dirty = false;
    if (!UserPaths::isDraftProject(p)) {
        m_stateLabel->setText(Localization::text("Проект сохранён"));
        auto recent = QSettings().value("projects/recent").toStringList();
        recent.removeAll(p);
        recent.prepend(p);
        while (recent.size() > 10)
            recent.removeLast();
        QSettings().setValue("projects/recent", recent);
        rememberSharedProject(p);
    }
    updateFileWorkspaceControls();
    return true;
}

void MainWindow::saveProject() {
    if (m_forma && m_forma->isVisible()) { m_forma->save(); return; }
    if (m_schematic && m_stack->currentWidget() == m_schematic) { m_schematic->saveInteractive(); return; }
    if (m_arduino && m_stack->currentWidget() == m_arduino) { m_arduino->saveProjectInteractive(); return; }
    if (UserPaths::isDraftProject(m_projectPath)) {
        saveFolderProjectAs();
        return;
    }
    if (!saveSources())
        return;
    if (m_folderProject) { writeProject(m_projectPath); return; }
    if (!m_standaloneProgram.isEmpty() && m_projectPath.isEmpty()) {
        QSet<QString> models;
        RoboFormaStore::collect(m_simulation3D->projectState(),models);
        if (!models.isEmpty()) { saveFolderProjectAs(); return; }
        statusBar()->showMessage(studio::Localization::text("Программа сохранена"), 4000);
        return;
    }
    bool needsPortable = m_projectPath.isEmpty();
    if (!portableProject(m_projectPath))
        for (const auto &root : m_programScopes)
            if (QDir(root).absolutePath() != QDir(m_projectDir).absolutePath() &&
                !ProjectResources::safeRelativePath(QDir(m_projectDir).relativeFilePath(root))) needsPortable = true;
    if (needsPortable) {
        saveProjectAs();
        return;
    }
    writeProject(m_projectPath);
}

void MainWindow::saveProjectAs() {
    if (m_forma && m_forma->isVisible()) { m_forma->save(true); return; }
    if (m_schematic && m_stack->currentWidget() == m_schematic) { m_schematic->saveInteractive(true); return; }
    if (m_arduino && m_stack->currentWidget() == m_arduino) { m_arduino->saveProjectInteractive(true); return; }
    saveFolderProjectAs();
}

bool MainWindow::maybeSave() {
    if (m_stack->currentIndex() == 0) return true;
    if (VisualProgram::isVisual(m_kind) && m_blocks && m_blocks->isReady()) {
        QString error;
        if (!m_blocks->flush(&error)) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение блоков"), error);
            return false;
        }
    }
    bool modified = m_dirty;
    for (int i = 0; i < m_editors->count(); ++i) {
        auto *tab = m_editors->widget(i);
        if (auto *blocks = qobject_cast<BlocksEditor *>(tab)) {
            QString error;
            if (blocks->isReady() && !blocks->flush(&error)) {
                QMessageBox::warning(this, studio::Localization::text("Сохранение блоков"), error);
                return false;
            }
        }
        const auto *text = qobject_cast<CodeEditor *>(tab);
        modified |= (text && text->isModified()) || tab->property("modified3D").toBool();
    }
    if (!modified) return true;
    const auto answer = askSave(this, "Несохранённая работа",
        m_dirty || !m_projectPath.isEmpty() ? "Сохранить изменения проекта?" : "Сохранить изменения программы?");
    if (answer == QMessageBox::Cancel) return false;
    if (answer == QMessageBox::Save) {
        if (UserPaths::isDraftProject(m_projectPath)) return saveFolderProjectAs();
        if (!saveSources()) return false;
        if (!m_projectPath.isEmpty()) return writeProject(m_projectPath);
        if (m_dirty) return saveFolderProjectAs();
    }
    return true;
}

void MainWindow::addSource() {
    const int id = m_contextRobot;
    const auto directory = m_programScopes.value(id, m_projectDir);
    if (directory.isEmpty()) {
        QMessageBox::information(this, studio::Localization::text("Добавить файл"), studio::Localization::text("Сначала создай проект или открой программу."));
        return;
    }
    const auto language = editor() ? activeLanguage() : ControllerProfile::language(editorRobotProfile(nullptr));
    const bool python = language == "python", nxc = language == "nxc";
    const auto extension = language == "python" ? ".py" : language == "nxc" ? ".nxc" : language == "ino" ? ".ino" : ".cpp";
    bool accepted = false;
    auto name = QInputDialog::getText(this, python ? studio::Localization::text("Добавить файл Python") : nxc ? studio::Localization::text("Добавить файл NXC") : studio::Localization::text("Добавить файл C++"),
                                     studio::Localization::text("Имя файла"), QLineEdit::Normal, QString("functions") + extension, &accepted).trimmed();
    if (!accepted || name.isEmpty()) return;
    if (QFileInfo(name).suffix().isEmpty()) name += extension;
    const auto suffix = QFileInfo(name).suffix().toLower();
    const bool validType = python ? suffix == "py" : nxc ? QStringList{"nxc", "nqh"}.contains(suffix)
                                   : QStringList{"cpp", "cc", "cxx", "h", "hpp", "hh", "hxx"}.contains(suffix);
    if (!validType || name != QFileInfo(name).fileName() || !ProjectResources::safeRelativePath(name) ||
        name.contains(QRegularExpression("[\\\\/:*?\"<>|]")) || name.endsWith('.')) {
        QMessageBox::warning(this, studio::Localization::text("Добавить файл"), studio::Localization::text("Укажи имя файла подходящего типа без пути и запрещённых символов."));
        return;
    }
    const auto file = QDir(directory).filePath(name);
    if (QFileInfo::exists(file) && QMessageBox::question(this, studio::Localization::text("Добавить файл"), studio::Localization::text("Заменить существующий файл «") + name + "»?",
                                                       QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
    QSaveFile output(file);
    const QByteArray contents = python ? "# Дополнительные функции проекта\n" : "// Дополнительные функции проекта\n";
    if (!output.open(QIODevice::WriteOnly) || output.write(contents) != contents.size() || !output.commit()) {
        QMessageBox::warning(this, studio::Localization::text("Добавить файл"), output.errorString()); return;
    }
    rememberProgramController(file, editorRobotProfile(editor()).value("controller").toString());
    openSource(file); m_dirty = true; captureSharedScene(); refreshFiles();
}


void MainWindow::newField() {
    if (!maybeSave()) return;
    const bool fromHome = m_stack->currentIndex() == 0;
    if (fromHome) {
            m_projectDir = projectWorkspace(); m_projectPath.clear(); m_entry.clear(); m_kind = "field";
        clearEditors(); m_programs.clear(); m_programKinds.clear(); m_blockProjects.clear(); m_programScopes.clear(); m_pendingImportedBlocks.clear(); m_contextRobot = -1;
        m_robotBanks.clear(); m_robotProgramBanks.clear(); m_sourceFiles.clear(); m_sourceScopes.clear(); m_assetFiles.clear();
    }
    if (m_projectDir.isEmpty() && m_entry.isEmpty()) {
        m_kind = "field";
        syncWorkspaceLanguage();
    }
    stop();
    rememberRobotBank();
    m_fieldPath.clear();
    m_loading = true;
    m_mode->setCurrentIndex(m_mode->findData("tasks"));
    m_regions->setChecked(false);
    m_fieldLock->setChecked(false);
    m_canvas->setLocked(false);
    auto scene = studioScene(World::defaultScene("empty"), true);
    scene["training"] = true;
    scene["fieldLocked"] = false;
    const auto saved = m_robotBanks.value("normal");
    if (!saved.isEmpty()) {
        const auto spawn = scene.value("robots").toArray().first().toObject();
        const auto previous = saved.first().toObject();
        QJsonArray placed;
        for (const auto &entry : saved) {
            auto robot = entry.toObject();
            robot["x"] = spawn.value("x").toDouble() + robot.value("x").toDouble() - previous.value("x").toDouble();
            robot["y"] = spawn.value("y").toDouble() + robot.value("y").toDouble() - previous.value("y").toDouble();
            placed.append(robot);
        }
        scene["robots"] = placed;
    }
    m_programs = m_robotProgramBanks.value("normal", m_programs);
    m_activeRobotBank = "normal";
    if (fromHome || saved.isEmpty()) scene["robots"] = QJsonArray{};
    m_world->loadScene(scene);
    refreshFieldCatalogue();
    syncFieldControls();
    m_canvas->clearHistory();
    m_loading = false;
    m_dirty = true;
    syncWorkspaceLanguage();
    m_stack->setCurrentIndex(1);
    m_workspace->setCurrentIndex(1);
    m_canvas->fitToView();
    replaceSharedScene();
}

void MainWindow::clearField() {
    stop();
    const auto current = m_world->scene();
    auto blank = World::defaultScene("empty");
    for (const auto *key : {"width", "height", "fieldOriginX", "fieldOriginY", "robots", "realistic", "wear"})
        blank[key] = current.value(key);
    blank["training"] = true;
    blank["fieldLocked"] = false;
    QString error;
    {
        QScopedValueRollback<bool> loading(m_loading, true);
        if (!m_world->loadScene(blank, &error)) {
            QMessageBox::warning(this, Localization::text("Полигон"), error);
            return;
        }
        m_fieldPath.clear();
        m_regions->setChecked(false);
        syncFieldControls();
    }
    m_canvas->clearHistory();
    m_canvas->fitToView();
    rememberRobotBank();
    m_dirty = true;
    replaceSharedScene();
    refreshFiles();
    updateMonitor();
}

void MainWindow::openField() {
    if (m_projectPath.isEmpty()) UserPaths::ensureFieldDirectory();
    const auto directory = m_projectPath.isEmpty() ? UserPaths::fieldDirectory() : m_projectDir;
    const auto path = QFileDialog::getOpenFileName(this, studio::Localization::text("Открыть полигон"), directory, FieldLibrary::fileFilter());
    if (path.isEmpty())
        return;
    if (!QStringList{"ev3field", "json", "xml"}.contains(QFileInfo(path).suffix().toLower())) {
        QMessageBox::warning(this, studio::Localization::text("Полигон"), studio::Localization::text("Выбери файл полигона в формате .ev3field, .json или .xml."));
        return;
    }
    QString error;
    QStringList warnings;
    auto scene = FieldLibrary::loadFile(path, &error, &warnings);
    if (scene.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
        return;
    }
    stop();
    rememberRobotBank();
    const bool personal = UserPaths::ownsField(path);
    if (personal) {
        scene["training"] = true;
        scene["fieldLocked"] = false;
        auto profile = scene["fieldProfile"].toObject();
        profile["mode"] = "polygons";
        profile["myFile"] = QFileInfo(path).fileName();
        scene["fieldProfile"] = profile;
    }
    scene = FieldLibrary::withRobots(FieldLibrary::fieldOnly(scene), m_world->scene()["robots"].toArray());
    if (!m_world->loadScene(studioScene(scene), &error))
        QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
    else {
        m_fieldPath = personal ? QFileInfo(path).absoluteFilePath() : QString();
        m_activeRobotBank = scene.value("fieldProfile").toObject().value("id").toString().startsWith("rally") ? "rally" : "normal";
        rememberRobotBank();
        m_dirty = true;
        m_stack->setCurrentIndex(1);
        m_workspace->setCurrentIndex(1);
        m_canvas->clearHistory();
        m_canvas->fitToView();
        refreshFieldCatalogue();
        syncFieldControls();
        for (auto warning : warnings)
            log(warning);
        replaceSharedScene();
    }
}

void MainWindow::saveField() {
    auto scene = m_world->scene();
    const auto profile = scene["fieldProfile"].toObject();
    QString title = profile["title"].toString();
    if (title.isEmpty())
        for (const auto &preset : FieldLibrary::all(profile["mode"].toString("tasks")))
            if (preset.id == profile["id"].toString()) {
                title = preset.title;
                break;
            }
    if (title.isEmpty()) title = QStringLiteral("Новый полигон");
    QString path, error;
    QJsonObject saved;
    const auto existing = UserPaths::ownsField(m_fieldPath) ? m_fieldPath : QString();
    if (!PersonalFields::save(scene, existing, title, &path, &saved, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
        return;
    }
    saved["robots"] = scene["robots"];
    stop();
    {
        QScopedValueRollback<bool> loading(m_loading, true);
        m_fieldPath = path;
        if (!m_world->editScene(saved, &error)) {
            QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
            return;
        }
        QSignalBlocker mode(m_mode);
        m_mode->setCurrentIndex(0);
        refreshFieldCatalogue();
        syncFieldControls();
    }
    m_canvas->setLocked(false);
    m_dirty = true;
    statusBar()->showMessage(studio::Localization::text("Полигон сохранён: ") + QFileInfo(path).fileName(), 5000);
}

void MainWindow::copyFieldToPersonal() {
    if (m_mode->currentIndex() == 0 || m_preset->currentData().toString().isEmpty())
        return;
    QString error;
    const int variant = m_fieldVariant;
    auto scene = FieldLibrary::load(m_preset->currentData().toString(), variant,
                                    m_mode->currentData().toString(), &error);
    if (scene.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
        return;
    }
    scene = FieldLibrary::withRobots(scene, m_world->scene()["robots"].toArray(), true);
    scene = studioScene(scene);
    QString path;
    QJsonObject saved;
    const auto title = m_preset->currentText() + " — вариант " + QString::number(variant);
    if (!PersonalFields::save(scene, QString(), title, &path, &saved, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
        return;
    }
    saved["robots"] = scene["robots"];
    stop();
    {
        QScopedValueRollback<bool> loading(m_loading, true);
        if (!m_world->editScene(saved, &error)) {
            QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
            return;
        }
        m_fieldPath = path;
        QSignalBlocker mode(m_mode);
        m_mode->setCurrentIndex(0);
        refreshFieldCatalogue();
        syncFieldControls();
    }
    rememberRobotBank();
    m_canvas->setLocked(false);
    m_canvas->clearHistory();
    m_canvas->fitToView();
    m_dirty = true;
    refreshFiles();
    updateMonitor();
    statusBar()->showMessage(studio::Localization::text("Создана копия: ") + QFileInfo(path).fileName(), 5000);
}

void MainWindow::removePersonalField() {
    const auto path = m_preset->currentData().toString();
    if (m_mode->currentData().toString() != "polygons" || path.isEmpty())
        return;
    const auto title = Localization::text("Полигон");
    const auto question = Localization::text("Удалить") + QStringLiteral(" «%1»?").arg(m_preset->currentText());
    if (QMessageBox::question(this, title, question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    const bool active = QFileInfo(m_fieldPath) == QFileInfo(path);
    QString error;
    if (!PersonalFields::remove(path, &error)) {
        QMessageBox::warning(this, title, error);
        refreshFieldCatalogue();
        return;
    }
    if (active) {
        m_fieldPath.clear();
        clearField();
    }
    refreshFieldCatalogue();
}

void MainWindow::exportField() {
    if (m_projectPath.isEmpty()) UserPaths::ensureFieldDirectory();
    const auto directory = m_projectPath.isEmpty() ? UserPaths::fieldDirectory() : m_projectDir;
    QString filter;
    auto path = QFileDialog::getSaveFileName(this, studio::Localization::text("Сохранить полигон"), QDir(directory).filePath("Полигон"),
                                             "Полигон EV3 (*.ev3field);;Полигон ZMROBO (*.xml)", &filter);
    if (path.isEmpty())
        return;
    const auto scene = FieldLibrary::fieldOnly(m_world->scene());
    QString error;
    if (filter.contains("xml") || path.endsWith(".xml", Qt::CaseInsensitive)) {
        if (!path.endsWith(".xml", Qt::CaseInsensitive))
            path += ".xml";
        if (!FieldLibrary::saveXml(path, scene, &error))
            QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
        return;
    }
    if (!path.endsWith(".ev3field", Qt::CaseInsensitive))
        path += ".ev3field";
    QSaveFile f(path);
    const auto bytes = QJsonDocument(scene).toJson();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
        QMessageBox::warning(this, studio::Localization::text("Полигон"), f.errorString());
}

void MainWindow::rememberRobotBank() {
    m_robotBanks[m_activeRobotBank] = m_world->scene().value("robots").toArray();
    m_robotProgramBanks[m_activeRobotBank] = m_programs;
}

QJsonObject MainWindow::robotBanksJson() const {
    auto robots = m_robotBanks;
    auto programs = m_robotProgramBanks;
    robots[m_activeRobotBank] = m_world->scene().value("robots").toArray();
    programs[m_activeRobotBank] = m_programs;
    QJsonObject result{{"version", 1}, {"active", m_activeRobotBank}};
    QDir root(m_projectDir);
    for (const auto &name : {QString("normal"), QString("rally")}) {
        if (!robots.contains(name)) continue;
        QJsonArray assignments;
        for (auto it = programs[name].cbegin(); it != programs[name].cend(); ++it)
            if (!it.value().isEmpty() && !root.relativeFilePath(it.value()).startsWith(".build/blocks/")) assignments.append(QJsonObject{{"robot", it.key()}, {"file", root.relativeFilePath(it.value())}});
        result[name] = QJsonObject{{"robots", robots[name]}, {"programs", assignments}};
    }
    return result;
}

void MainWindow::restoreRobotBanks(const QJsonObject &object) {
    m_robotBanks.clear(); m_robotProgramBanks.clear();
    m_activeRobotBank = object.value("active").toString("normal") == "rally" ? "rally" : "normal";
    for (const auto &name : {QString("normal"), QString("rally")}) {
        const auto bank = object.value(name).toObject();
        if (bank.value("robots").isArray()) m_robotBanks[name] = bank.value("robots").toArray();
        for (const auto &entry : bank.value("programs").toArray()) {
            const auto row = entry.toObject(); const auto file = row.value("file").toString();
            if (ProjectResources::safeRelativePath(file)) {
                const auto full = QDir(m_projectDir).absoluteFilePath(file);
                if (QFileInfo::exists(full)) m_robotProgramBanks[name][row.value("robot").toInt()] = full;
            }
        }
    }
}

void MainWindow::open3D() {
    if (!InstalledComponents::available(InstalledComponents::for3DSection(waterWorkspaceActive()))) return;
    if (m_arduino && m_stack->currentWidget() == m_arduino) { openCircuitRobotModel(true); return; }
    if (m_stack->currentIndex() == 0) {
        m_simulation3D->setWaterOnly(false);
        m_workspace->setTabText(m_workspace->indexOf(m_simulation3D), "3D");
    }
    if (editing3DProgram()) { m_workspace->setCurrentWidget(m_simulation3D); return; }
    m_workspace->setCurrentWidget(m_simulation3D);
    m_stack->setCurrentIndex(1);
}

void MainWindow::openWaterPolygons() {
    if (!InstalledComponents::available(InstalledComponents::Component::Aquarobots)) return;
    m_simulation3D->setWaterOnly(true);
    const int tab = m_workspace->indexOf(m_simulation3D);
    m_workspace->setTabText(tab, studio::Localization::text("Аквароботы"));
    m_workspace->setTabEnabled(tab, true);
    m_stack->setCurrentIndex(1);
    m_workspace->setCurrentWidget(m_simulation3D);
}

bool MainWindow::waterWorkspaceActive() const {
    return m_simulation3D && m_simulation3D->waterOnly() && m_stack->currentIndex() != 0;
}

void MainWindow::open2D() {
    if (waterWorkspaceActive()) return;
    if (m_arduino && m_stack->currentWidget() == m_arduino) { openCircuitRobotModel(false); return; }
    const bool fromHome = m_stack->currentIndex() == 0;
    if (!fromHome) m_stack->setCurrentIndex(1);
    refreshRobots();
    m_workspace->setCurrentIndex(1);
    if (fromHome) m_stack->setCurrentIndex(1);
}

bool MainWindow::prepareBlocksSource(const QString &code) {
    if (!VisualProgram::isVisual(m_kind) || m_contextRobot < 0 || !programCompatible(m_contextRobot)) return false;
    return writeBlocksSource(m_contextRobot, code);
}

QString MainWindow::generatedBlockSourcePath(int robotId) const {
    const auto robot = m_world->robotConfig(robotId);
    const auto project = robotId == m_contextRobot && m_blocks && VexIQ::isController(m_blocks->project().value("controller").toString())
        ? m_blocks->project() : m_blockProjects.value(robotId);
    const auto extension = robot.value("controller") == "IQ2" && project.value("codeLanguage") == "python"
        ? QStringLiteral(".py") : ControllerProfile::extension(robot);
    if (UserPaths::isDraftProject(m_projectPath) &&
        QFileInfo(m_blockProgramFiles.value(robotId)).completeBaseName() == "Untitled")
        return QDir(m_projectDir).absoluteFilePath(QString(".build/blocks/robot-%1/Untitled").arg(robotId) + extension);
    return QDir(m_projectDir).absoluteFilePath(QString(".build/blocks/robot-%1").arg(robotId) + extension);
}

bool MainWindow::writeBlocksSource(int robotId, const QString &code) {
    if (code.trimmed().isEmpty()) { log(studio::Localization::text("В программе нет исполняемых блоков.")); return false; }
    if (m_projectDir.isEmpty()) m_projectDir = projectWorkspace();
    const bool canonical = m_blockProgramFiles.contains(robotId);
    auto entry = robotId == m_contextRobot ? m_entry : m_programs.value(robotId);
    if (canonical) {
        entry = generatedBlockSourcePath(robotId);
        if (!QDir().mkpath(QFileInfo(entry).absolutePath())) {
            log(studio::Localization::text("Не удалось создать папку для подготовки блоков."));
            return false;
        }
    } else if (entry.isEmpty()) {
        const auto extension = ControllerProfile::extension(m_world->robotConfig(robotId));
        entry = QDir(m_programScopes.value(robotId, m_projectDir))
            .filePath(QString("block_program_%1").arg(robotId) + extension);
    }
    // The generator already declares current port aliases under the shared guard.
    // Text-editor synchronization would treat those declarations as manual conflicts.
    const auto bytes = code.toUtf8();
    QFile old(entry); const bool unchanged = old.open(QIODevice::ReadOnly) && old.readAll() == bytes;
    old.close();
    if (!unchanged) {
        QSaveFile output(entry);
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
            log(studio::Localization::text("Не удалось сохранить программу из блоков: ") + output.errorString()); return false;
        }
    }
    if (!canonical && !m_sourceFiles.contains(entry)) m_sourceFiles.append(entry);
    m_programs[robotId] = entry;
    if (robotId == m_contextRobot) m_entry = entry;
    return true;
}

void MainWindow::loadPreset() {
    if (m_loading)
        return;
    const auto preset = m_preset->currentData().toString(), mode = m_mode->currentData().toString();
    if (preset.isEmpty())
        return;
    if (m_mode->currentIndex() == 0) {
        QString error;
        auto scene = FieldLibrary::loadFile(preset, &error);
        if (scene.isEmpty()) {
            QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
            refreshFieldCatalogue();
            return;
        }
        stop();
        rememberRobotBank();
        scene = FieldLibrary::withRobots(FieldLibrary::fieldOnly(scene), m_world->scene()["robots"].toArray());
        scene["training"] = true;
        scene["fieldLocked"] = false;
        auto profile = scene["fieldProfile"].toObject();
        profile["mode"] = "polygons";
        profile["myFile"] = QFileInfo(preset).fileName();
        scene["fieldProfile"] = profile;
        {
            QScopedValueRollback<bool> loading(m_loading, true);
            if (!m_world->loadScene(studioScene(scene), &error)) {
                QMessageBox::warning(this, studio::Localization::text("Полигон"), error);
                return;
            }
            m_fieldPath = UserPaths::ownsField(preset) ? QFileInfo(preset).absoluteFilePath() : QString();
            syncFieldControls();
        }
        rememberRobotBank();
        m_canvas->setLocked(false);
        m_canvas->clearHistory();
        m_canvas->fitToView();
        m_dirty = true;
        refreshFiles();
        updateMonitor();
        return;
    }
    const int variant = m_fieldVariant;
    QScopedValueRollback<bool> loading(m_loading, true);
    if (!m_processes.isEmpty() || buildBusy())
        stop();
    QString error;
    auto scene = FieldLibrary::load(preset, variant, mode, &error);
    if (scene.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Поле"), error);
        return;
    }
    bool preserveControllers = !m_programScopes.isEmpty();
    for (const auto &value : m_world->scene()["robots"].toArray()) {
        const auto robot = value.toObject();
        preserveControllers |= ZMRobotData::isZM(robot) || robot["controller"].toString("EV3") != "EV3";
    }
    const QString nextBank = preserveControllers ? m_activeRobotBank : preset.startsWith("rally") ? "rally" : "normal";
    rememberRobotBank();
    auto spawned = scene.value("robots").toArray();
    scene["robotStarts"] = spawned;
    auto existing = preserveControllers ? m_world->scene()["robots"].toArray() : m_robotBanks.value(nextBank);
    if (existing.isEmpty()) existing = m_world->scene()["robots"].toArray();
    QJsonArray robots;
    const int count = int(existing.size());
    for (int i = 0; i < count; ++i) {
        auto robot = existing[i].toObject();
        auto pose = spawned.isEmpty() ? robot : spawned[std::min(i, int(spawned.size()) - 1)].toObject();
        if (!spawned.isEmpty() && i >= spawned.size()) {
            const auto first = existing.first().toObject();
            const double angle = (pose.value("angle").toDouble() - first.value("angle").toDouble()) * 3.14159265358979323846 / 180.;
            const double dx = robot.value("x").toDouble() - first.value("x").toDouble();
            const double dy = robot.value("y").toDouble() - first.value("y").toDouble();
            pose["x"] = pose.value("x").toDouble() + dx * std::cos(angle) - dy * std::sin(angle);
            pose["y"] = pose.value("y").toDouble() + dx * std::sin(angle) + dy * std::cos(angle);
        }
        for (auto key : {"x", "y", "angle"}) if (pose.contains(key)) robot[key] = pose[key];
        robots.append(robot);
    }
    scene["robots"] = robots;
    const auto nextPrograms = preserveControllers ? m_programs : m_robotProgramBanks.value(nextBank, m_programs);
    scene = studioScene(scene);
    FieldLibrary::alignTennisStarts(scene);
    scene = FieldLibrary::compactBounds(scene);
    m_fieldPath.clear();
    if (!m_world->loadScene(scene, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Поле"), error);
        return;
    }
    m_programs = nextPrograms;
    m_activeRobotBank = nextBank;
    {
        QSignalBlocker a(m_realism), b(m_wear), c(m_fieldLock);
        m_realism->setChecked(scene.value("realistic").toBool());
        m_wear->setValue(scene.value("wear").toInt(25));
        m_fieldLock->setChecked(scene.value("fieldLocked").toBool());
    }
    syncFieldControls();
    m_canvas->setLocked(m_fieldLock->isChecked());
    m_canvas->clearHistory();
    m_canvas->fitToView();
    if (m_kind == "cpp") synchronizePortDeclarations(false);
    m_dirty = true;
    refreshFiles();
    updateMonitor();
}

void MainWindow::refreshRobots(int preferredRobot) {
    if (!m_robotCombo)
        return;
    const int previous = m_robotCombo->currentIndex() < 0 ? -1 : m_robotCombo->currentData().toInt();
    const int selected = preferredRobot < 0 ? previous : preferredRobot;
    QSignalBlocker block(m_robotCombo);
    m_robotCombo->clear();
    for (auto v : m_world->scene().value("robots").toArray()) {
        auto r = v.toObject();
        m_robotCombo->addItem(r.value("name").toString("EV3"), r.value("id").toInt());
    }
    int index = m_robotCombo->findData(selected);
    m_robotCombo->setCurrentIndex(index < 0 ? 0 : index);
    const int id = m_robotCombo->currentIndex() < 0 ? -1 : m_robotCombo->currentData().toInt();
    if (m_canvas->selectedRobot() >= 0 && m_world->robotConfig(m_canvas->selectedRobot()).isEmpty())
        m_canvas->setSelectedRobot(id);
    if (!m_loading && id >= 0) switchProgramContext(id);
    refreshConfiguration();
}

void MainWindow::refreshConfiguration() {
    refreshPortAliases();
    const int id = m_robotCombo->currentIndex() < 0 ? -1 : m_robotCombo->currentData().toInt();
    const bool hasRobot = id >= 0;
    const bool uno = ControllerProfile::arduino(m_world->robotConfig(id));
    if (m_robotSettings) { m_robotSettings->setRobotId(id); m_robotSettings->setVisible(!uno); }
    if (auto *ports = findChild<QPushButton *>("robotPortSettings")) ports->setText(uno ? studio::Localization::text("Пины Arduino Uno…") : studio::Localization::text("Устройства и порты…"));
    if (auto *schematic = findChild<QPushButton *>("openUno2DSchematic")) schematic->setVisible(uno);
    if (auto *remove = findChild<QPushButton *>("removeFieldRobot")) remove->setEnabled(hasRobot);
    if (auto *construction = findChild<QToolButton *>("robotConstructionMenuButton")) construction->setEnabled(hasRobot);
    if (m_robotProgramPanel) {
        if (!hasRobot) m_robotProgramPanel->hide();
        if (auto *program = findChild<QPushButton *>("robotProgramButton")) program->setEnabled(hasRobot);
        if (auto *screen = findChild<QPushButton *>("fieldControllerButton")) {
            screen->setVisible(!uno);
            screen->setEnabled(hasRobot);
        }
        const auto file = robotProgramFile(id);
        const auto kind = m_programKinds.value(id);
        const bool blocks = VisualProgram::isVisual(kind);
        const bool assigned = hasRobot && (!file.isEmpty() || blocks);
        m_robotProgramStatus->setText(!file.isEmpty() ? QFileInfo(file).fileName() :
            kind == "diagram" ? studio::Localization::text("Блок-схема") : blocks ? studio::Localization::text("Программа из блоков") : studio::Localization::text("Программа не назначена"));
        m_robotProgramStatus->setToolTip(file);
        findChild<QPushButton *>("robotCreateProgram2D")->setVisible(!assigned);
        findChild<QPushButton *>("robotProgramBlocks")->setVisible(!assigned && !uno);
        findChild<QPushButton *>("robotProgramDiagram")->setVisible(hasRobot && !assigned &&
            VisualProgram::supportsDiagram(m_world->robotConfig(id).value("controller").toString("EV3")));
        findChild<QPushButton *>("robotEditProgram2D")->setVisible(assigned);
        findChild<QPushButton *>("robotUnbindProgram2D")->setVisible(assigned);
    }
    if (m_robotCombo->currentIndex() >= 0) {
        const int id = m_robotCombo->currentData().toInt();
        const auto snapshot = m_world->snapshot(id);
        if (m_brick) m_brick->setSnapshot(snapshot);
        if (m_controllerStack) {
            const bool alternate = snapshot["platform"] == "zmrobo" || snapshot["controller"] != "EV3";
            if (uno) m_controllerStack->hide();
            else m_controllerStack->setCurrentIndex(alternate ? 1 : 0);
            if (!uno && alternate && m_controllerConsole) m_controllerConsole->setSnapshot(snapshot, m_world->zmDisplayImage(id));
        }
        if (m_wear) { QSignalBlocker block(m_wear); const auto robot = m_world->robotConfig(id); m_wear->setValue(int(ZMRobotData::isZM(robot) ? robot["wear"].toDouble(m_world->scene()["wear"].toDouble(25)) : m_world->scene()["wear"].toDouble(25))); }
        if (m_robotSettings) m_robotSettings->setRobotId(id);
        if (m_blocks) m_blocks->setRobotConfiguration(m_world->robotConfig(id));
        refreshPlatformCommands();
    }
    for (int index = 0; index < m_editors->count(); ++index) {
        auto *diagram = qobject_cast<BlocksEditor *>(m_editors->widget(index));
        if (!diagram || diagram->property("scene3D").toBool() ||
            VisualProgram::kind(diagram->project()) != "diagram") continue;
        const int robotId = robotBoundToProgram2D(diagram->property("path").toString());
        diagram->setRobotConfiguration(m_world->robotConfig(robotId));
    }
    refreshRobotMemory();
}

void MainWindow::applyConfiguration() {
    open2D();
    m_robotPanel->setCurrentWidget(m_robotConfiguration);
    refreshConfiguration();
}

void MainWindow::assignProgram(RobotProgramAction action) {
    if (m_running || buildBusy() || !m_unoProcesses.isEmpty()) return;
    const int id = m_robotCombo->currentIndex() < 0 ? -1 : m_robotCombo->currentData().toInt();
    const auto robot = m_world->robotConfig(id);
    if (robot.isEmpty()) {
        QMessageBox::information(this, studio::Localization::text("Программа робота"), studio::Localization::text("Сначала добавь и выбери робота на поле."));
        return;
    }
    const auto language = ControllerProfile::language(robot);
    const auto controller = robot.value("controller").toString("EV3");
    const bool diagram = action == RobotProgramAction::Diagram;
    const bool blocks = diagram || action == RobotProgramAction::Blocks;
    if ((blocks && language == "ino") || (diagram && !VisualProgram::supportsDiagram(controller))) return;
    const auto extension = diagram ? VisualProgram::extension("diagram")
        : blocks ? VisualProgram::extension("blocks") : ControllerProfile::extension(robot);
    auto filter = diagram ? QString("Блок-схема (*.rmdiagram)") :
                 blocks ? QString("Программа из блоков (*.zmblocks)") :
                 language == "ino" ? QString("Скетч Arduino (*.ino)") :
                 language == "python" ? QString("Python (*.py)") :
                 language == "nxc" ? QString("NXC (*.nxc)") : QString("C/C++ (*.cpp *.cc *.cxx *.c)");
    QString file;
    const auto directory = m_projectDir.isEmpty() ? UserPaths::programDirectory() : m_projectDir;
    if (action == RobotProgramAction::Open) {
        if (controller == "EV3") filter += ";;Python (*.py);;BASIC (*.bas *.sb *.bp)";
        filter += language == "ino" ? ";;Проект Arduino (*.rmcircuit)" : ";;Программа из блоков (*.zmblocks)";
        if (VisualProgram::supportsDiagram(controller)) filter += ";;Блок-схема (*.rmdiagram)";
        file = QFileDialog::getOpenFileName(this, studio::Localization::text("Открыть программу робота"), directory, filter);
    } else {
        QFileDialog dialog(this, "Создать программу", directory, filter);
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(extension.mid(1));
        dialog.selectFile(QString("Робот %1%2").arg(id + 1).arg(extension));
        if (dialog.exec() != QDialog::Accepted) return;
        file = dialog.selectedFiles().value(0);
        const auto suffix = QFileInfo(file).suffix().toLower();
        if (suffix != extension.mid(1) && !(language == "cpp" && !blocks && QStringList{"cc", "cxx", "c"}.contains(suffix))) {
            QMessageBox::warning(this, studio::Localization::text("Создать программу"), studio::Localization::text("Укажи имя файла с расширением ") + extension + ".");
            return;
        }
        QByteArray contents;
        if (diagram) contents = QJsonDocument(BlocksEditor::emptyDiagram(controller, ControllerProfile::spikeProfile(robot))).toJson();
        else if (blocks) contents = QJsonDocument(BlocksEditor::emptyProject(controller)).toJson();
        else if (language == "ino") contents = arduino::unoRobotStarter().toUtf8();
        else if (language == "nxc") contents = NXCCompiler::starter().toUtf8();
        else if (language == "python") contents = controller == "SPIKE"
            ? QByteArray("import runloop\n\nasync def main():\n    pass\n\nrunloop.run(main())\n")
            : ZMRobotData::pythonStarter();
        else contents = QByteArray(starter);
        QSaveFile output(file);
        if (!output.open(QIODevice::WriteOnly) || output.write(contents) != contents.size() || !output.commit()) {
            QMessageBox::warning(this, studio::Localization::text("Создать программу"), output.errorString());
            return;
        }
    }
    if (!file.isEmpty() && setRobotProgram2D(id, file)) {
        UserPaths::rememberProgramFile(robotProgramFile(id));
        showRobotProgram2D(id);
    }
}

QString MainWindow::robotProgramFile(int id) const {
    return VisualProgram::isVisual(m_programKinds.value(id)) ? m_blockProgramFiles.value(id) : m_programs.value(id);
}

int MainWindow::robotBoundToProgram2D(const QString &path) const {
    if (path.isEmpty()) return -1;
    const QFileInfo file(path);
    const auto full = file.canonicalFilePath();
    if (full.isEmpty()) return -1;
    if (m_contextRobot >= 0 && !m_world->robotConfig(m_contextRobot).isEmpty() &&
        QFileInfo(robotProgramFile(m_contextRobot)).canonicalFilePath() == full) return m_contextRobot;
    for (const auto &value : m_world->scene().value("robots").toArray()) {
        const int id = value.toObject().value("id").toInt(-1);
        if (id >= 0 && QFileInfo(robotProgramFile(id)).canonicalFilePath() == full) return id;
    }
    return -1;
}

QString MainWindow::bound2DRobotName(const QString &path) const {
    const int id = robotBoundToProgram2D(path);
    return id < 0 ? QString() : m_world->robotConfig(id).value("name").toString(QString("Робот %1").arg(id + 1));
}

void MainWindow::transferProgramTo2D(const QString &path, const QString &controller) {
    if (waterWorkspaceActive()) return;
    auto showRobot = [this](int id) {
        m_stack->setCurrentIndex(1);
        m_workspace->setCurrentIndex(1);
        m_robotCombo->setCurrentIndex(m_robotCombo->findData(id));
        switchProgramContext(id);
        m_canvas->setSelectedRobot(id);
        m_robotPanel->setCurrentWidget(m_robotConfiguration);
        m_robotProgramPanel->show();
    };
    const int assigned = robotBoundToProgram2D(path);
    if (assigned >= 0) {
        if (VisualProgram::isVisual(m_programKinds.value(assigned))) {
            QString error;
            const auto project = readBlockProgramFile(path, &error);
            if (project.isEmpty()) {
                QMessageBox::warning(this, studio::Localization::text("Программа робота"), error);
                return;
            }
            if (project != m_blockProjects.value(assigned) || !QFileInfo(m_programs.value(assigned)).isFile()) {
                m_blockProjects[assigned] = project;
                m_pendingImportedBlocks.insert(assigned);
                m_dirty = true;
            }
        }
        showRobot(assigned);
        return;
    }
    if (m_running || buildBusy() || !m_unoProcesses.isEmpty()) {
        QMessageBox::information(this, studio::Localization::text("Передать в 2D"), studio::Localization::text("Останови 2D-модель перед назначением программы."));
        return;
    }
    if (!QFileInfo(path).isFile() || controller.isEmpty()) return;
    QDialog dialog(this);
    dialog.setObjectName("choose2DRobot");
    dialog.setWindowTitle(studio::Localization::text("Передать в 2D"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *caption = new QLabel(studio::Localization::text("Выбери робота для программы «%1».").arg(QFileInfo(path).fileName()));
    caption->setTextFormat(Qt::PlainText);
    caption->setWordWrap(true);
    layout->addWidget(caption);
    auto *choices = new QComboBox;
    choices->setObjectName("compatible2DRobots");
    layout->addWidget(choices);
    auto fill = [&] {
        choices->clear();
        bool hasCompatible = false;
        for (const auto &item : m_world->scene().value("robots").toArray()) {
            const auto robot = item.toObject();
            const int id = robot.value("id").toInt(-1);
            if (id < 0 || robot.value("controller").toString("EV3").compare(controller, Qt::CaseInsensitive) != 0)
                continue;
            hasCompatible = true;
            if (!robotProgramFile(id).isEmpty() || VisualProgram::isVisual(m_programKinds.value(id))) continue;
            choices->addItem(robot.value("name").toString(QString("Робот %1").arg(id + 1)), id);
        }
        return hasCompatible;
    };
    const bool hasCompatible = fill();
    if (choices->count() == 0) {
        if (hasCompatible) {
            QMessageBox::information(this, studio::Localization::text("Передать в 2D"),
                studio::Localization::text("У совместимых роботов уже есть программы. Замени программу у нужного робота в 2D через «Открыть программу»."));
            return;
        }
        QMessageBox prompt(QMessageBox::Question, "Передать в 2D",
            QString("На 2D-поле нет робота с контроллером %1.").arg(controller), QMessageBox::NoButton, this);
        auto *add = prompt.addButton(studio::Localization::text("Добавить робота"), QMessageBox::AcceptRole);
        prompt.addButton(studio::Localization::text("Отмена"), QMessageBox::RejectRole);
        prompt.exec();
        if (prompt.clickedButton() != add) return;
        m_stack->setCurrentIndex(1);
        m_workspace->setCurrentIndex(1);
        addRobot(controller);
        fill();
        if (choices->count() == 0) return;
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(studio::Localization::text("Передать"));
    buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    const int id = choices->currentData().toInt();
    if (setRobotProgram2D(id, path)) showRobot(id);
}

QJsonObject MainWindow::readBlockProgramFile(const QString &path, QString *error) {
    const auto full = QFileInfo(path).absoluteFilePath();
    for (int index = 0; index < m_editors->count(); ++index) {
        auto *blocks = qobject_cast<BlocksEditor *>(m_editors->widget(index));
        if (!blocks || blocks->property("path").toString() != full) continue;
        if (!blocks->flush(error)) return {};
        return blocks->project();
    }
    QFile input(full);
    if (!input.open(QIODevice::ReadOnly) || input.size() > 2 * 1024 * 1024) {
        *error = QString("Не удалось прочитать программу «%1».").arg(QFileInfo(full).fileName());
        return {};
    }
    const auto project = QJsonDocument::fromJson(input.readAll()).object();
    if (!BlocksEditor::validateProject(project, error)) return {};
    if (VisualProgram::kind(project) != VisualProgram::fileKind(full)) {
        if (error) *error = "Расширение файла не соответствует формату программы.";
        return {};
    }
    return project;
}

bool MainWindow::setRobotProgram2D(int id, const QString &path) {
    const auto robot = m_world->robotConfig(id);
    if (robot.isEmpty()) return false;
    const auto controller = robot.value("controller").toString("EV3");
    const QFileInfo source(path);
    const auto suffix = source.suffix().toLower();
    const auto language = ControllerProfile::language(robot);
    const auto visualKind = VisualProgram::fileKind(source.absoluteFilePath());
    const bool blocks = !visualKind.isEmpty();
    QString error;
    QJsonObject blockProgram;
    QJsonObject deviceConfiguration;
    if (!source.isFile()) {
        error = "Файл программы недоступен.";
    } else if (blocks && language != "ino") {
        blockProgram = readBlockProgramFile(source.absoluteFilePath(), &error);
        deviceConfiguration = blockProgram.value("deviceConfiguration").toObject();
        if (error.isEmpty() && blockProgram.value("controller").toString() != controller)
            error = "Программа предназначена для другого контроллера.";
        else if (error.isEmpty() && controller == "SPIKE" && visualKind == "diagram" &&
                 blockProgram.value("spikeProfile") != ControllerProfile::spikeProfile(robot))
            error = "Блок-схема предназначена для другого профиля SPIKE.";
    } else {
        const QStringList supported{"cpp", "cc", "cxx", "c", "py", "nxc", "ino", "rmcircuit", "bas", "bp", "sb"};
        const auto configuredController = programController(source.absoluteFilePath());
        if (!supported.contains(suffix) || !ControllerProfile::acceptsText(robot, ControllerProfile::sourceKind(path)) ||
            (!configuredController.isEmpty() && configuredController.compare(controller, Qt::CaseInsensitive) != 0))
            error = "Выбери программу для контроллера " + controller + ".";
        else if (language != "ino") {
            CodeEditor *sourceEditor = nullptr;
            for (int index = 0; index < m_editors->count(); ++index) {
                auto *code = qobject_cast<CodeEditor *>(m_editors->widget(index));
                if (code && code->property("path").toString() == source.absoluteFilePath()) {
                    sourceEditor = code;
                    break;
                }
            }
            QString contents;
            if (sourceEditor) {
                contents = sourceEditor->source();
            } else {
                QFile input(path);
                if (!input.open(QIODevice::ReadOnly)) error = input.errorString();
                else if (input.size() <= 2 * 1024 * 1024 || language == "python")
                    contents = QString::fromUtf8(input.readAll());
            }
            const bool pythonSource = ControllerProfile::sourceKind(path) == "python";
            deviceConfiguration = language == "basic" ? ProgramDevices::readBasicText(contents)
                                                        : ProgramDevices::readText(contents, pythonSource);
            if (pythonSource && error.isEmpty() && !ControllerProfile::pythonCompatible(robot, contents))
                error = "Выбери программу Python для контроллера " + controller + ".";
        } else if (language == "ino" && resolveArduinoSketch(path, &error).isEmpty() && error.isEmpty()) {
            error = "Не удалось прочитать скетч Arduino.";
        }
    }
    if (error.isEmpty() && !deviceConfiguration.isEmpty() && deviceConfiguration.value("controller") != controller)
        error = tr("Настройки устройств программы предназначены для другого контроллера.");
    if (!error.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Программа робота"), error);
        return false;
    }
    if (m_contextRobot >= 0 && VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot)) {
        if (m_blocks->isReady() && !m_blocks->flush(&error)) {
            QMessageBox::warning(this, studio::Localization::text("Программа робота"), error);
            return false;
        }
        m_blockProjects[m_contextRobot] = m_blocks->project();
    }
    const auto program = adoptProgramFile(source.absoluteFilePath());
    if (program.isEmpty()) return false;
    if (!deviceConfiguration.isEmpty() &&
        !m_canvas->applyRobotConfiguration(id, ProgramDevices::apply(robot, deviceConfiguration))) return false;
    if (m_projectDir.isEmpty()) m_projectDir = QFileInfo(program).absolutePath();
    rememberProgramController(program, controller);
    if (!m_sourceFiles.contains(program)) m_sourceFiles.append(program);
    m_programKinds[id] = blocks ? visualKind : ControllerProfile::sourceKind(program);
    m_programScopes[id] = QFileInfo(program).absolutePath();
    if (blocks) {
        m_programs.remove(id);
        m_blockProjects[id] = blockProgram;
        m_blockProgramFiles[id] = program;
        m_pendingImportedBlocks.insert(id);
    } else {
        m_programs[id] = program;
        m_blockProjects.remove(id);
        m_blockProgramFiles.remove(id);
        m_pendingImportedBlocks.remove(id);
    }
    if (ZMRobotData::isZM(robot)) setProgramCells(program, programCells(program, robot.value("cells").toObject()), false);
    m_blocks->setActive(false);
    CommandBrowser::clearHelp(this);
    m_contextRobot = -1;
    m_dirty = true;
    captureSharedScene();
    switchProgramContext(id);
    refreshFiles();
    refreshConfiguration();
    return true;
}

void MainWindow::openBlockProgramFile(const QString &path, const QString &controller) {
    openVisualProgram(path, controller, false);
    const auto full = QFileInfo(path).absoluteFilePath();
    const auto *tab = m_editors->currentWidget();
    if (tab && tab->property("path").toString() == full && !m_sourceFiles.contains(full)) {
        m_sourceFiles << full;
        if (!m_loading && m_standaloneProgram.isEmpty()) m_dirty = true;
        refreshFiles();
    }
}

void MainWindow::showRobotProgram2D(int id) {
    const auto program = robotProgramFile(id);
    const auto robot = m_world->robotConfig(id);
    if (robot.isEmpty()) return;
    switchProgramContext(id);
    if (VisualProgram::isVisual(m_programKinds.value(id))) {
        if (program.isEmpty()) showCodePage(true);
        else openBlockProgramFile(program, robot.value("controller").toString("EV3"));
    } else if (program.endsWith(".rmcircuit", Qt::CaseInsensitive)) {
        openArduinoRobotCode(program, robot.value("arduinoPins").toObject());
    } else if (!program.isEmpty()) {
        openSource(program);
        auto *code = editor();
        if (code && QFileInfo(code->property("path").toString()) == QFileInfo(program) &&
            code->property("controller3D").isValid()) {
            code->setProperty("controller3D", QVariant());
            code->setProperty("robot3D", QVariant());
            code->setProperty("water3D", QVariant());
            refreshPortAliases();
            updateWorkspaceVisibility();
        }
    }
}

void MainWindow::removeRobotProgram2D(int id) {
    if (m_running || buildBusy() || !m_unoProcesses.isEmpty() || m_world->robotConfig(id).isEmpty()) return;
    m_programs.remove(id);
    m_programKinds.remove(id);
    m_programScopes.remove(id);
    m_blockProjects.remove(id);
    m_blockProgramFiles.remove(id);
    m_pendingImportedBlocks.remove(id);
    m_robotProgramBanks[m_activeRobotBank].remove(id);
    if (m_contextRobot == id) {
        m_entry.clear();
        m_kind = "field";
        m_blocks->setActive(false);
    }
    m_dirty = true;
    captureSharedScene();
    syncWorkspaceLanguage();
    refreshConfiguration();
}

void MainWindow::updateMonitor() {
    if (!m_readings)
        return;
    const int id = m_robotCombo->currentIndex() < 0 ? -1 : m_robotCombo->currentData().toInt();
    auto r = m_world->snapshot(id);
    const bool hasMemory = ZMRobotData::isZM(r);
    const int memoryTab = m_robotPanel->indexOf(m_robotMemory);
    if (memoryTab >= 0 && m_robotPanel->isTabVisible(memoryTab) != hasMemory)
        refreshRobotMemory();
    auto state = m_world->state();
    double t = state.value("time").toDouble();
    auto task = state.value("taskResult").toObject();
    QString status = task.value("status").toString("Свободный полигон");
    if (status == "running")
        status = "Задание выполняется";
    if (status == "success")
        status = "Задание выполнено";
    if (status == "failed")
        status = "Задание не выполнено";
    if (task.contains("score"))
        status += " · " + QString::number(task.value("score").toDouble(), 'g', 6) + " балл.";
    const auto scene = m_world->scene();
    const auto setup = scene.value("task").toObject();
    QString details = "<h3>" + scene.value("title").toString("Полигон").toHtmlEscaped() + "</h3>";
    details += "<p>" +
               scene.value("description")
                   .toString(setup.value("description").toString())
                   .toHtmlEscaped()
                   .replace("\n", "<br>") +
               "</p>";
    details += "<p><b>" + status.toHtmlEscaped() + "</b></p><p>" +
               task.value("reason").toString().toHtmlEscaped() + "</p>";
    if (setup.value("limitSeconds").toDouble() > 0)
        details += "<p>Лимит времени: " + QString::number(setup.value("limitSeconds").toDouble()) + " с.</p>";
    auto variables = task.value("variables").toObject();
    if (!variables.isEmpty()) {
        details += "<table cellpadding='3'>";
        for (auto it = variables.begin(); it != variables.end(); ++it) {
            if (!it.value().isDouble() && !it.value().isString())
                continue;
            QString value = it.value().isDouble() ? QString::number(it.value().toDouble(), 'g', 7)
                                                  : it.value().toString();
            details +=
                "<tr><td>" + it.key().toHtmlEscaped() + "</td><td>" + value.toHtmlEscaped() + "</td></tr>";
        }
        details += "</table>";
    }
    auto tennis = task.value("tennis").toObject();
    if (!tennis.isEmpty()) {
        auto names = tennis.value("names").toArray(), scores = tennis.value("scores").toArray();
        for (int i = 0; i < names.size(); ++i)
            details += "<p><b>" + names[i].toString().toHtmlEscaped() +
                       "</b>: " + QString::number(i < scores.size() ? scores[i].toInt() : 0) + "</p>";
        int winner = tennis.value("winner").toInt(-1);
        if (winner >= 0 && winner < names.size())
            details += "<p>Победитель: <b>" + names[winner].toString().toHtmlEscaped() + "</b></p>";
        if (tennis.value("result").toString() == "review")
            details += "<p>Нужно решение судьи. Можно повторить сет кнопкой «На старт».</p>";
    }
    for (auto value : task.value("messages").toArray())
        details += "<p>" + value.toString().toHtmlEscaped() + "</p>";
    if (task.isEmpty())
        details += "<p>Свободное редактирование и отладка. Выбери «Задания» или открой редактор задания для "
                   "проверки условий.</p>";
    if (m_taskInfo->property("content").toString() != details) {
        m_taskInfo->setHtml(details);
        m_taskInfo->setProperty("content", details);
    }
    if (m_taskLabel) {
        m_taskLabel->setText(status);
        m_taskLabel->setToolTip(QString());
    }
    if (m_running && !task.isEmpty() && !scene.value("training").toBool() &&
        (task.value("finished").toBool() || task.value("timedOut").toBool() ||
         task.value("failed").toBool())) {
        stop();
        m_stateLabel->setText(task.value("status").toString());
    }
    const auto elapsed = QString::number(t / 1000., 'f', 2);
    m_timeLabel->setText(elapsed + " s");
    if (m_running) updateSimulationTimeLabel();
    QList<QPair<QString, QString>> rows;
    QMap<QString, double> series;
    auto add = [&](const QString &name, QJsonValue v) {
        QString text = v.isBool()     ? (v.toBool() ? "1" : "0")
                       : v.isDouble() ? QString::number(v.toDouble(), 'g', 7)
                       : v.isString()
                           ? v.toString()
                           : QString::fromUtf8(QJsonDocument(v.isArray() ? v.toArray() : QJsonArray{v})
                                                   .toJson(QJsonDocument::Compact));
        rows.append({name, text});
        if (v.isDouble())
            series[name] = v.toDouble();
    };
    auto motors = r.value("motors").toArray(), enc = r.value("encoders").toArray();
    const bool uno = ControllerProfile::arduino(r);
    if (uno) {
        if (motors.size() >= 2) {
            add("Левый мотор · %", motors[0]);
            add("Правый мотор · %", motors[1]);
        }
        const auto readings = r.value("unoSensors").toObject(), pins = r.value("arduinoPins").toObject();
        const auto light = readings.value("line").toArray();
        for (int i = 0; i < light.size(); ++i) {
            const auto pin = UnoRobotGeometry::linePin(pins, i);
            if (pin.isEmpty()) continue;
            const auto value = light[i].toDouble();
            add(QString("Линейка %1 · %2").arg(i + 1).arg(pin),
                pin.startsWith('A') ? qRound(value * 1023. / 100.) : int(value >= 50.));
        }
        if (UnoRobotGeometry::hasSonar(pins))
            add("HC-SR04 · см", readings.value("distance").toDouble() * 100.);
        add("Подъём · градусы", r.value("unoLiftAngle"));
        add("Захват · градусы", r.value("mechanismAngle"));
    } else {
    for (int i = 0; i < motors.size(); ++i)
        add("Мотор " + (r["platform"] == "zmrobo" ? QString("M%1").arg(i + 1) : QString(QChar('A' + i))), motors[i]);
    for (int i = 0; i < enc.size(); ++i)
        add("Энкодер " + (r["platform"] == "zmrobo" ? QString("M%1").arg(i + 1) : QString(QChar('A' + i))), enc[i]);
    }
    const auto wheelDirt = r.value("wheelDirt").toArray();
    if (wheelDirt.size() == 2) {
        add(Localization::text("Загрязнение левого колеса, %"), qRound(wheelDirt[0].toDouble() * 100.));
        add(Localization::text("Загрязнение правого колеса, %"), qRound(wheelDirt[1].toDouble() * 100.));
    }
    auto sensors = r.value("sensorValues").toObject();
    for (auto i = sensors.begin(); i != sensors.end(); ++i) {
        auto data = i.value().toObject();
        const auto port = r["controller"] == "SPIKE" ? QString(QChar('A' + i.key().toInt() - 1))
            : (ZMRobotData::isZM(r) ? "P" : "S") + i.key();
        auto type = SensorCatalog::find(data.value("type").toString(), r["platform"].toString());
        for (const auto &candidate : SensorCatalog::forRobot(r)) if (candidate.id == data.value("type").toString()) { type = candidate; break; }
        add(port + " · " + type.title, data.value("value"));
        if (data.value("type").toString() == "color") {
            const QString caption = port + " · ";
            for (auto pair : QList<QPair<QString, QString>>{{"mode", "Режим"},
                                                            {"reflected", "Отражение %"},
                                                            {"ambient", "Свет %"},
                                                            {"color", "Номер цвета"},
                                                            {"reflectedRaw", "RAW отражение"},
                                                            {"rgbRaw", "RAW RGB"},
                                                            {"hsv", "HSV исходный"}})
                if (data.contains(pair.first)) add(caption + pair.second, data.value(pair.first));
        }
    }
    for (auto it = variables.begin(); it != variables.end(); ++it)
        add("Задание · " + it.key(), it.value());
    if (hasMemory) {
        const auto cells = r["cells"].toObject();
        for (auto it = cells.begin(); it != cells.end(); ++it) add("Память · ячейка " + it.key(), it.value());
    }
    auto watch = r.value("watch").toObject();
    for (auto i = watch.begin(); i != watch.end(); ++i)
        add(i.key(), i.value());
    m_readings->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        for (int col = 0; col < 2; ++col) {
            const auto &text = col ? rows[i].second : rows[i].first;
            auto *cell = m_readings->item(i, col);
            if (!cell) m_readings->setItem(i, col, new QTableWidgetItem(text));
            else if (cell->text() != text) cell->setText(text);
        }
    }
    m_brick->setSnapshot(r);
    const bool alternate = r["platform"] == "zmrobo" || VexIQ::matches(r) ||
        r["controller"] == "NXT" || r["controller"] == "SPIKE";
    m_controllerStack->setCurrentIndex(uno ? 2 : alternate ? 1 : 0);
    if (!uno && alternate) m_controllerConsole->setSnapshot(r, m_world->zmDisplayImage(id));
    if (m_running) {
        QMap<QString, double> all;
        for (auto v : state.value("robots").toArray()) {
            auto rob = v.toObject();
            QString prefix = rob.value("name").toString() + " / ";
            auto e = rob.value("encoders").toArray();
            for (int n = 0; n < e.size(); ++n)
                all[prefix + "Энкодер " + QString(QChar('A' + n))] = e[n].toDouble();
            for (auto key : QStringList{"sensorValues", "watch"}) {
                auto data = rob.value(key).toObject();
                for (auto it = data.begin(); it != data.end(); ++it) {
                    auto value = key == "sensorValues" ? it.value().toObject().value("value") : it.value();
                    if (value.isDouble())
                        all[prefix + (key == "sensorValues" ? (rob["controller"] == "SPIKE" ? QString(QChar('A' + it.key().toInt() - 1)) : (ZMRobotData::isZM(rob) ? "P" : "S") + it.key()) : it.key())] = value.toDouble();
                }
            }
        }
        m_graph->append(t / 1000., all);
    }
}

void MainWindow::buildOnly() {
    if (waterWorkspaceActive()) return;
    if (m_arduino && m_stack->currentWidget() == m_arduino) return;
    if (!selectDiagramRobot()) return;
    if (!programCompatible(m_contextRobot)) { log(studio::Localization::text("Назначь программу для выбранного контроллера.")); return; }
    if (robotBlocksPageActive() && VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot) && !m_dispatchingBlocks) {
        m_pendingBlocksAction = "desktop";
        m_blocks->requestCompile();
        return;
    }
    if (buildBusy())
        return;
    if (!prepareActiveBoundBlocks()) return;
    if (!saveSources())
        return;
    if (!m_folderProject && portableProject(m_projectPath) && !writeProject(m_projectPath))
        return;
    auto source = m_programs.value(m_robotCombo->currentData().toInt(), m_entry.isEmpty() ? currentSource() : m_entry);
    if (!QFileInfo::exists(source)) {
        QMessageBox::information(this, studio::Localization::text("Сборка"), studio::Localization::text("Создай или открой программу."));
        return;
    }
    stop();
    m_runAfterBuild = false;
    m_buildQueue.clear();
    m_buildQueue.enqueue({m_robotCombo->currentData().toInt(), source});
    buildNext();
}

void MainWindow::runSimulation() {
    if (waterWorkspaceActive() || m_preparingImportedBlocks) return;
    if (m_arduino && m_stack->currentWidget() == m_arduino) return;
    if (!selectDiagramRobot()) return;
    if (qEnvironmentVariableIsSet("ROBOMOST_BUILD_TRACE") && (!m_dispatchingBlocks || !m_simulationLaunchTrace.isValid()))
        m_simulationLaunchTrace.start();
    if (m_simulationErrorLabel) {
        m_simulationErrorLabel->clear();
        m_simulationErrorLabel->setToolTip({});
        m_simulationErrorLabel->hide();
    }
    if (!programCompatible(m_contextRobot)) { log(studio::Localization::text("Программа предназначена для другого контроллера. Назначь совместимую программу. Исходная программа сохранена.")); return; }
    if (robotBlocksPageActive() && VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot) && !m_dispatchingBlocks) {
        m_pendingBlocksAction = "simulation";
        m_blocks->requestCompile();
        return;
    }
    if (buildBusy())
        return;
    if (!saveSources())
        return;
    QString importedBlocksError;
    if (!prepareImportedBlocks(&importedBlocksError)) {
        QMessageBox::warning(this, studio::Localization::text("Блоки добавленного робота"), importedBlocksError);
        return;
    }
    if (m_simulationLaunchTrace.isValid())
        qInfo() << "2D source preparation ms" << m_simulationLaunchTrace.elapsed();
    if (!m_folderProject && portableProject(m_projectPath) && !writeProject(m_projectPath))
        return;
    for (auto it = m_programKinds.cbegin(); it != m_programKinds.cend(); ++it) {
        if (VisualProgram::isVisual(it.value()) && m_world->robotConfig(it.key()).contains("id") && m_programs.value(it.key()).isEmpty()) {
            QMessageBox::information(this, studio::Localization::text("Блоки робота"), studio::Localization::text("Открой блоки робота «") + m_world->robotConfig(it.key())["name"].toString() + studio::Localization::text("» и исправь ошибки перед запуском.")); return;
        }
    }
    if (m_programs.isEmpty()) {
        QMessageBox::information(this, studio::Localization::text("Запуск"), studio::Localization::text("Создай или открой программу."));
        return;
    }
    const auto scene = m_world->scene();
    if (!scene["training"].toBool() && scene["courseRules"].toObject()["relayVersion"] == "5.3") {
        const auto robots = scene["robots"].toArray();
        if (robots.size() != 2 || m_programs.value(robots.at(0).toObject()["id"].toInt()).isEmpty() ||
            m_programs.value(robots.at(1).toObject()["id"].toInt()).isEmpty()) {
            QMessageBox::information(this, studio::Localization::text("Эстафета"), studio::Localization::text("Назначь программу каждому из двух роботов."));
            return;
        }
    }
    stop();
    reconcileProgramCells();
    if (m_world->scene().value("fieldProfile").toObject().value("mode") == "competitions" && !m_training->isChecked()) {
        bool regenerate = false;
        for (auto p : FieldLibrary::all("competitions"))
            if (p.id == m_preset->currentData().toString())
                regenerate = p.mutableVariants && p.id != "rescue";
        if (regenerate) loadNextFieldVariant();
        m_world->setRealistic(true);
        m_world->setWear(75);
    }
    m_runAfterBuild = true;
    m_buildQueue.clear();
    m_binaries.clear();
    for (auto v : m_world->scene().value("robots").toArray()) {
        int id = v.toObject().value("id").toInt();
        const auto source = m_programs.value(id);
        if (!source.isEmpty()) {
            const auto component = InstalledComponents::forController(v.toObject().value("controller").toString("EV3"));
            if (!InstalledComponents::available(component)) {
                m_buildQueue.clear();
                m_runAfterBuild = false;
                QMessageBox::information(this, studio::Localization::text("Запуск"), InstalledComponents::unavailableReason(component));
                return;
            }
            if (!programCompatible(id)) { m_buildQueue.clear(); m_runAfterBuild = false; QMessageBox::information(this, studio::Localization::text("Программа робота"), studio::Localization::text("Программа робота «") + v.toObject()["name"].toString() + studio::Localization::text("» относится к другому контроллеру. Назначь совместимую программу.")); return; }
            m_buildQueue.enqueue({id, source});
        }
    }
    if (m_buildQueue.isEmpty()) {
        m_runAfterBuild = false;
        QMessageBox::information(this, studio::Localization::text("Запуск"), studio::Localization::text("Назначь роботу программу."));
        return;
    }
    refreshSimulationControls();
    buildNext();
}

void MainWindow::buildNext() {
    if (m_buildQueue.isEmpty()) {
        if (m_runAfterBuild)
            launchPrograms();
        else
            m_stateLabel->setText(studio::Localization::text("Сборка завершена"));
        return;
    }
    auto pair = m_buildQueue.dequeue();
    m_buildingRobot = pair.first;
    QString dir = QDir(m_projectDir.isEmpty() ? QFileInfo(pair.second).absolutePath() : m_projectDir)
                      .filePath(".build/sim-" + QString::number(pair.first));
    for (int i = 0; i < m_editors->count(); ++i)
        if (auto *ed = qobject_cast<CodeEditor *>(m_editors->widget(i)))
            ed->clearDiagnostics();
    const auto robot = m_world->robotConfig(pair.first);
    if (!m_runAfterBuild && ControllerProfile::zmNative(robot.value("controller").toString(), ControllerProfile::sourceKind(pair.second))) {
        buildE6C(false);
        return;
    }
    if (ControllerProfile::arduino(robot)) {
        if (!m_runAfterBuild) { startUnoProcess(pair.first,pair.second,true); return; }
        m_binaries[pair.first] = pair.second;
        QTimer::singleShot(0, this, &MainWindow::buildNext);
        return;
    }
    if (ControllerProfile::zmDevice(robot.value("controller").toString()) && m_runAfterBuild &&
        (ControllerProfile::zmNative(robot.value("controller").toString(), ControllerProfile::sourceKind(pair.second)) ||
         (VisualProgram::isVisual(m_programKinds.value(pair.first)) &&
          QStringList{"c", "cpp"}.contains(m_blockProjects.value(pair.first).value("codeLanguage").toString())))) {
        m_binaries[pair.first] = pair.second;
        QTimer::singleShot(0, this, &MainWindow::buildNext);
        return;
    }
    if (ControllerProfile::ev3Python(robot, pair.second)) {
        QFile input(pair.second);
        EV3PythonCompiler::Result result;
        if (input.open(QIODevice::ReadOnly)) {
            const auto code = QString::fromUtf8(input.read(256 * 1024 + 1));
            const auto config = ProgramDevices::apply(robot, ProgramDevices::readText(code, true));
            result = EV3PythonCompiler::compile(code, config, PythonRunner::executable(),
                                               EV3PythonCompiler::Target::Simulation);
        } else {
            result.error = input.errorString();
        }
        if (result.nativeSource.isEmpty()) {
            const auto details = result.line > 0
                ? Localization::text("Строка %1: %2").arg(result.line).arg(result.error) : result.error;
            log(details);
            if (m_runAfterBuild) showSimulationError(details);
            m_buildQueue.clear();
            m_runAfterBuild = false;
            m_stateLabel->setText(Localization::text("Ошибка сборки Python для EV3"));
            for (auto *code : findChildren<CodeEditor *>())
                if (code->property("path").toString() == pair.second && result.line > 0)
                    code->setDiagnostic(result.line, result.error);
            refreshSimulationControls();
            return;
        }
        m_builder->setAdditionalSources({});
        configureBuild(pair.first);
        m_builder->setRobotConfiguration(result.robotConfiguration);
        m_stateLabel->setText(Localization::text("Сборка…"));
        m_builder->build(pair.second, dir, BuildManager::Desktop,
                         EV3PythonCompiler::sourceForPath(result.nativeSource, pair.second));
        syncWorkspaceLanguage();
        return;
    }
    const bool vexPython = VexIQ::matches(robot) && ControllerProfile::sourceKind(pair.second) == "python";
    if (VexIQ::matches(robot) && !vexPython) {
        QFile input(pair.second);
        if (!input.open(QIODevice::ReadOnly)) {
            showSimulationError(input.errorString());
            m_buildQueue.clear();
            m_runAfterBuild = false;
            refreshSimulationControls();
            return;
        }
        auto source = QString::fromUtf8(input.readAll());
        if (!VisualProgram::isVisual(m_programKinds.value(pair.first))) {
            const auto update = VexIQ::synchronizeDeclarations(source, robot, false);
            if (!update.error.isEmpty()) {
                showSimulationError(update.error);
                m_buildQueue.clear();
                m_runAfterBuild = false;
                refreshSimulationControls();
                return;
            }
            source = update.text;
        }
        const auto text = VexIQ::simulatorSource(source);
        m_builder->setAdditionalSources({});
        configureBuild(pair.first);
        m_builder->build(pair.second, dir, BuildManager::Desktop, text);
        return;
    }
    if (ControllerProfile::python(robot) || vexPython) {
        QFile source(pair.second); QString error;
        if (!source.open(QIODevice::ReadOnly) || !m_python->check(pair.second, QString::fromUtf8(source.readAll()), &error)) {
            const auto details = error.isEmpty() ? source.errorString() : error;
            log(details);
            if (m_runAfterBuild) showSimulationError(details);
            m_buildQueue.clear(); m_runAfterBuild = false;
            m_stateLabel->setText(studio::Localization::text("Ошибка Python"));
            refreshSimulationControls();
            return;
        }
        m_binaries[pair.first] = pair.second;
        QTimer::singleShot(0, this, &MainWindow::buildNext); return;
    }
    m_stateLabel->setText(studio::Localization::text("Сборка…"));
    m_builder->setAdditionalSources(m_world->robotConfig(pair.first)["controller"] == "NXT" ? QStringList{} : helperSources(pair.first));
    configureBuild(pair.first);
    QString source = pair.second;
    if (m_world->robotConfig(pair.first)["controller"] == "NXT" && source.endsWith(".nxc", Qt::CaseInsensitive)) {
        QString error; source = NXCCompiler::prepareSource(source, dir, m_world->robotConfig(pair.first), &error);
        if (source.isEmpty()) {
            log(error);
            m_buildQueue.clear();
            m_runAfterBuild = false;
            m_stateLabel->setText(studio::Localization::text("Ошибка NXC"));
            refreshSimulationControls();
            return;
        }
    }
    if (ControllerProfile::basicSource(source)) {
        QString error;
        source = EV3BasicCompiler::prepareSource(source, dir, m_world->robotConfig(pair.first), &error);
        if (source.isEmpty()) {
            log(error);
            if (m_runAfterBuild) showSimulationError(error);
            m_buildQueue.clear();
            m_runAfterBuild = false;
            m_stateLabel->setText(Localization::text("Ошибка BASIC"));
            refreshSimulationControls();
            return;
        }
    }
    m_builder->build(source, dir, BuildManager::Desktop);
    syncWorkspaceLanguage();
}

void MainWindow::setPlanarRunning(bool running) {
    // The precise clock can tick every millisecond. Never leave it armed
    // on the home screen, after a run, or while the simulation is paused.
    m_running = running;
    m_shortWaitCarry = running ? -1. : 0.;
    if (!running) {
        m_timer.stop();
        return;
    }
    m_clock.restart();
    m_timer.start(1);
}

void MainWindow::launchPrograms() {
    m_runAfterBuild = false;
    if (waterWorkspaceActive()) return;
    const auto launchTrace = m_simulationLaunchTrace;
    m_simulationLaunchTrace.invalidate();
    if (launchTrace.isValid())
        qInfo() << "2D preparation and compilation ms" << launchTrace.elapsed();
    if (m_world->relayRestartRequired()) {
        m_world->restartRelayAttempt();
    } else {
        m_world->reset();
        m_graph->clear();
    }
    if (m_world->relayAttemptFinished()) {
        updateMonitor();
        return;
    }
    for (auto it = m_binaries.cbegin(); it != m_binaries.cend(); ++it) {
        if (!m_world->snapshot(it.key()).value("blocked").toBool()) continue;
        const auto warning = Localization::text("На старте робот пересекается с препятствием. Измените стартовую позицию или выберите другую модель.");
        setPlanarRunning(false);
        m_canvas->setRunning(false);
        m_workspace->setCurrentIndex(1);
        m_stateLabel->setText(tr("Ошибка запуска"));
        showSimulationError(warning);
        log(m_world->robotConfig(it.key()).value("name").toString() + " — " + warning);
        refreshSimulationControls();
        return;
    }
    m_canvas->setRunning(true);
    setPlanarRunning(true);
    syncWorkspaceLanguage();
    updateSimulationTimeLabel();
    m_stateLabel->setText(studio::Localization::text("Выполнение в 2D"));
    m_stack->setCurrentIndex(1);
    m_workspace->setCurrentIndex(1);
    m_unoFrameClock = m_binaries.size() == 1 && ControllerProfile::arduino(m_world->robotConfig(m_binaries.firstKey()));
    for (auto it = m_binaries.cbegin(); it != m_binaries.cend(); ++it) {
        int id = it.key();
        if (ControllerProfile::arduino(m_world->robotConfig(id))) { startUnoProcess(id, it.value(), false); continue; }
        if (ControllerProfile::python(m_world->robotConfig(id)) ||
            (VexIQ::matches(m_world->robotConfig(id)) && ControllerProfile::sourceKind(it.value()) == "python")) {
            QFile source(it.value()); QString error;
            auto filename = it.value();
            QString program;
            if (source.open(QIODevice::ReadOnly)) {
                program = QString::fromUtf8(source.readAll());
                const auto board = m_world->robotConfig(id).value("controller").toString();
                const bool e6 = ControllerProfile::zmDevice(board);
                const bool cFile = ControllerProfile::zmNative(board, ControllerProfile::sourceKind(filename));
                const bool visualC = e6 && VisualProgram::isVisual(m_programKinds.value(id)) &&
                    QStringList{"c", "cpp"}.contains(m_blockProjects.value(id).value("codeLanguage").toString());
                if (visualC) program = E6CProgram::convert(program, &error, board);
                if ((visualC || cFile) && error.isEmpty()) {
                    program = E6CProgram::simulatorLauncher(filename, program, &error, board,
                        visualC ? m_blockProjects.value(id).value("codeLanguage").toString() : ControllerProfile::sourceKind(filename));
                    filename = QFileInfo(filename).absolutePath() + '/' + QFileInfo(filename).completeBaseName() + ".py";
                }
            }
            if (!source.isOpen() || !error.isEmpty() ||
                !m_python->start(id, filename, program, &error,
                                 m_folderProject ? m_projectDir : QString())) {
                const auto details = error.isEmpty() ? source.errorString() : error;
                log(details);
                showSimulationError(details);
            }
            continue;
        }
        auto *p = new QProcess(this);
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("EV3STUDIO_HOST", "127.0.0.1");
        env.insert("EV3STUDIO_PORT", QString::number(m_server->port()));
        env.insert("EV3STUDIO_TOKEN", m_server->token());
        m_server->setClockRate(m_unoProcesses.isEmpty() ? int(m_factor) : 1);
        env.insert("EV3STUDIO_FIELD_CLOCK", "1");
        env.insert("EV3STUDIO_ROBOT", QString::number(id));
        const auto stage = QFileInfo(it.value()).absolutePath();
        env.insert("EV3STUDIO_CONFIG", QDir(stage).filePath("studio-config.txt"));
        env.insert("EV3STUDIO_ASSET_DIR", stage);
        auto actorRoot = m_programScopes.value(id);
        if (actorRoot.isEmpty()) actorRoot = QFileInfo(m_programs.value(id)).absolutePath();
        if (actorRoot.isEmpty()) actorRoot = m_projectDir;
        const auto data = QDir(actorRoot).absoluteFilePath("data/robot-" + QString::number(id + 1));
        QDir().mkpath(data);
        env.insert("EV3STUDIO_DATA_DIR", data);
        p->setProcessEnvironment(env);
        p->setWorkingDirectory(actorRoot);
        p->setProcessChannelMode(QProcess::MergedChannels);
        if (launchTrace.isValid())
            connect(p, &QProcess::started, this, [launchTrace, id] {
                qInfo() << "2D program process started ms" << launchTrace.elapsed() << "robot" << id;
            });
        connect(p, &QProcess::readyReadStandardOutput, this, [this, p, id] {
            log("[" + ControllerProfile::title(m_world->robotConfig(id)) + " " + QString::number(id + 1) + "] " + QString::fromUtf8(p->readAllStandardOutput()));
        });
        connect(p, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this, p, id](int code, QProcess::ExitStatus status) {
                    if (m_processes.value(id) != p)
                        return;
                    m_processes.remove(id);
                    for (auto port : {"A", "B", "C", "D"})
                        m_world->command(id, "motor_stop", {port, "1"});
                    log(studio::Localization::text("[%1 %2] Завершено, код %3\n").arg(ControllerProfile::title(m_world->robotConfig(id))).arg(id + 1).arg(code));
                    p->deleteLater();
                    if (status != QProcess::NormalExit || code != 0)
                        showSimulationError(tr("Программа завершилась с ошибкой (код %1).").arg(code));
                    if (m_processes.isEmpty() && !m_python->running() && m_unoProcesses.isEmpty()) {
                        m_world->finishRelayAttemptEarly();
                        updateSimulationTimeLabel();
                        setPlanarRunning(false);
                        m_canvas->setRunning(false);
                        m_world->stopAll();
                        m_stateLabel->setText(m_simulationErrorLabel->text().isEmpty() ? tr("Программа завершена")
                                                                                     : tr("Ошибка выполнения"));
                        syncWorkspaceLanguage();
                        updateMonitor();
                        if (!m_folderProject && portableProject(m_projectPath))
                            writeProject(m_projectPath);
                    }
                });
        connect(p, &QProcess::errorOccurred, this, [this, p, id](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                log(p->errorString());
                showSimulationError(p->errorString());
                m_processes.remove(id);
                p->deleteLater();
                if (m_processes.isEmpty() && !m_python->running() && m_unoProcesses.isEmpty()) {
                    updateSimulationTimeLabel();
                    setPlanarRunning(false);
                    m_canvas->setRunning(false);
                    m_world->stopAll();
                    syncWorkspaceLanguage();
                }
            }
        });
        m_processes[id] = p;
        p->start(it.value(), QStringList{});
    }
    if (m_processes.isEmpty() && !m_python->running() && m_unoProcesses.isEmpty()) {
        setPlanarRunning(false);
        m_unoFrameClock = false;
        m_canvas->setRunning(false);
        if (!m_simulationErrorLabel->text().isEmpty()) m_stateLabel->setText(tr("Ошибка запуска"));
        syncWorkspaceLanguage();
    }
}

void MainWindow::stopSimulationByUser() {
    if (m_running || !m_processes.isEmpty() || m_python->running() || !m_unoProcesses.isEmpty())
        m_world->finishRelayAttemptEarly();
    stop();
    updateMonitor();
}

void MainWindow::stop() {
    if (m_running) updateSimulationTimeLabel();
    if (m_arduino && m_stack->currentWidget() == m_arduino) m_arduino->setSimulationRunning(false);
    if (m_zmBuilder) {
        m_zmBuilder->setProperty("cancelled", true);
        m_zmBuilder->kill();
    }
    if (m_nxcBuilder && m_nxcBuilder->state() != QProcess::NotRunning) { m_nxcBuilder->setProperty("cancelled", true); m_nxcBuilder->kill(); }
    const bool connectingZm = !m_zmPendingProgram.connectAction.isEmpty();
    m_zmPendingProgram = {};
    if (connectingZm) m_zmDevice->cancelConnectionAttempt();
    m_python->stopAll();
    stopUnoProcesses();
    if (m_audio)
        m_audio->stop();
    setPlanarRunning(false);
    m_canvas->setRunning(false);
    m_runAfterBuild = false;
    m_uploadAfterBrickBuild = false;
    m_pythonBrickProjectName.clear();
    m_visualBrickProjectName.clear();
    if (m_ev3Connecting) ++m_ev3ConnectionRequest;
    m_pendingBlocksAction.clear();
    m_buildQueue.clear();
    if (buildBusy())
        m_builder->cancel();
    m_world->stopAll();
    m_server->disconnectAll();
    auto processes = m_processes;
    m_processes.clear();
    for (auto *p : processes) {
        if (p->state() == QProcess::NotRunning) p->deleteLater();
        else { connect(p, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), p, &QObject::deleteLater); p->kill(); }
    }
    if (m_stateLabel)
        m_stateLabel->setText(studio::Localization::text("Остановлено"));
    syncWorkspaceLanguage();
}

void MainWindow::upload() {
    if (activeE6Visual() && editing3DProgram()) return;
    if ((editor() || activeE6Visual()) && m_zmDevice->isConnected()) {
        const auto model = m_zmDevice->controllerModel();
        const auto board = editorRobotProfile(editor()).value("controller").toString();
        if (ControllerProfile::zmDevice(model) && ControllerProfile::zmDevice(board) && model != board) {
            const auto language = activeE6Visual() ? e6VisualUploadLanguage() : QString();
            if (!switchZmController(model, true)) return;
            if (!language.isEmpty()) { queueZmVisualUpload(language); return; }
        }
    }
    if (VexIQ::matches(editorRobotProfile(editor()))) { buildVex(true); return; }
    if (auto *visual = activeE6Visual(); visual && e6VisualUploadLanguage() != "python") {
        buildE6C(true, visual);
        return;
    }
    if (ControllerProfile::zmNative(editorRobotProfile(editor()).value("controller").toString(), activeLanguage())) {
        buildE6C(true);
        return;
    }
    if (auto *visual = activeEv3Visual(); visual && ev3VisualUploadLanguage() != "cpp") {
        uploadEv3Visual(visual);
        return;
    }
    if (auto *diagram = activeZMVisualForHardware()) {
        processZMVisual(diagram, ZMVisualAction::Upload);
        return;
    }
    if (!selectDiagramRobot()) return;
    if (!programCompatible(m_contextRobot)) { log(studio::Localization::text("Программа предназначена для другого контроллера. Назначь совместимую программу. Исходная программа сохранена.")); return; }
    if (robotBlocksPageActive() && VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot) && !m_dispatchingBlocks) { m_blocks->requestUpload(); return; }
    if (!prepareActiveBoundBlocks()) return;
    buildBrick(true);
}

void MainWindow::compileProgram() {
    if (VexIQ::matches(editorRobotProfile(editor()))) { buildVex(false); return; }
    if (auto *visual = activeE6Visual(); visual && QStringList{"c", "cpp"}.contains(visual->project().value("codeLanguage").toString())) {
        buildE6C(false, visual);
        return;
    }
    if (ControllerProfile::zmNative(editorRobotProfile(editor()).value("controller").toString(), activeLanguage())) {
        buildE6C(false);
        return;
    }
    if (m_arduino && m_stack->currentWidget() == m_arduino) return;
    if (auto *diagram = activeZMVisualForHardware()) {
        processZMVisual(diagram, ZMVisualAction::Check);
        return;
    }
    if (auto *diagram = activeDiagramEditor(); diagram && editing3DProgram()) {
        diagram->requestCompile();
        return;
    }
    if (!selectDiagramRobot()) return;
    if (!programCompatible(m_contextRobot)) { log(studio::Localization::text("Программа предназначена для другого контроллера. Назначь совместимую программу. Исходная программа сохранена.")); return; }
    if (robotBlocksPageActive() && VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot) && !m_dispatchingBlocks) { m_pendingBlocksAction = "compile"; m_blocks->requestCompile(); return; }
    if (!prepareActiveBoundBlocks()) return;
    buildBrick(false);
}

bool MainWindow::readPythonUploadSource(QString &path, QString &source) {
    auto *code = qobject_cast<CodeEditor *>(m_editors->currentWidget());
    const QFileInfo original(path);
    const auto originalPath = sourcePathIdentity(path);
    const bool active = code && !originalPath.isEmpty() && sourcePathIdentity(code->property("path").toString()) == originalPath;
    const auto recover = [&](const QString &error) {
        QMessageBox message(QMessageBox::Warning, "Файл для загрузки",
            QStringLiteral("Не удалось подготовить файл:\n%1\n\n%2")
                .arg(QDir::toNativeSeparators(path), error), QMessageBox::Cancel, this);
        message.setTextFormat(Qt::PlainText);
        message.setObjectName("pythonUploadRecovery");
        auto *copy = active ? message.addButton(studio::Localization::text("Сохранить копию для загрузки…"), QMessageBox::AcceptRole) : nullptr;
        if (copy) copy->setObjectName("savePythonUploadCopy");
        message.exec();
        return copy && message.clickedButton() == copy && save3DProgram(code, true, false, &path);
    };
    if (active) {
        if (!synchronizePortDeclarations(true, original.absoluteFilePath())) return false;
        if (code->isModified() || !original.isFile()) {
            for (auto *other : findChildren<CodeEditor *>()) {
                if (other != code && other->isModified() && sourcePathIdentity(other->property("path").toString()) == originalPath &&
                    other->source() != code->source()) {
                    if (!recover("У этого файла есть разные несохранённые изменения в открытых вкладках.")) return false;
                    break;
                }
            }
            if (sourcePathIdentity(path) == originalPath) {
                const auto bytes = code->source().toUtf8();
                QSaveFile output(path);
                if (output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit()) {
                    code->markSaved();
                    m_editors->setTabText(m_editors->indexOf(code), original.fileName());
                } else {
                    const auto error = output.errorString();
                    if (output.isOpen()) output.cancelWriting();
                    if (!recover(error)) return false;
                }
            }
        }
    } else if (!saveSources()) return false;

    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) {
        if (!recover(input.errorString())) return false;
        input.setFileName(path);
        if (!input.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, studio::Localization::text("Файл для загрузки"),
                QDir::toNativeSeparators(path) + '\n' + input.errorString());
            return false;
        }
    }
    source = QString::fromUtf8(input.readAll());
    return true;
}

void MainWindow::buildBrick(bool uploadAfterBuild) {
    const auto controller = editorRobotProfile(editor()).value("controller").toString("EV3");
    const auto component = InstalledComponents::forController(controller);
    if (!InstalledComponents::available(component)) {
        QMessageBox::information(this, studio::Localization::text("Программа робота"), InstalledComponents::unavailableReason(component));
        return;
    }
    const auto program = activeProgramPath();
    const auto sourceFromEditor = !VisualProgram::fileKind(program).isEmpty() ? QString() : program;
    if (ControllerProfile::zmNative(controller, activeLanguage())) { buildE6C(uploadAfterBuild); return; }
    if (activeLanguage() == "ino") {
        if (uploadAfterBuild) log(studio::Localization::text("Для загрузки на плату открой Arduino — схемы или Arduino IDE."));
        else buildOnly();
        return;
    }
    if (!programCompatible(m_contextRobot)) { log(studio::Localization::text("Программа предназначена для другого контроллера. Назначь совместимую программу. Исходная программа сохранена.")); return; }
    if (activeLanguage() == "python") {
        if (controller == "EV3") {
            if (!buildBusy()) buildEv3Python(sourceFromEditor, uploadAfterBuild);
            return;
        }
        if (uploadAfterBuild && !editingSpike() &&
            (m_zmConnectionDialogOpen || m_zmDevice->busy() || !m_zmPendingProgram.path.isEmpty())) {
            statusBar()->showMessage(studio::Localization::text("Дождись завершения текущей команды ZMROBO."), 4000);
            return;
        }
        auto file = sourceFromEditor.isEmpty() ? m_programs.value(m_robotCombo->currentData().toInt(), m_entry) : sourceFromEditor;
        QString snapshotSource;
        if (uploadAfterBuild) {
            if (!readPythonUploadSource(file, snapshotSource)) return;
        } else {
            if (!saveSources()) return;
            QFile source(file);
            if (!source.open(QIODevice::ReadOnly)) { QMessageBox::warning(this, "Python", source.errorString()); return; }
            snapshotSource = QString::fromUtf8(source.readAll());
        }
        QString error;
        if (!m_python->check(file, snapshotSource, &error)) {
            QMessageBox::warning(this, "Python", error.isEmpty() ? tr("Не удалось проверить синтаксис Python.") : error);
            return;
        }
        if (uploadAfterBuild && editingSpike()) {
            statusBar()->showMessage(studio::Localization::text("Загрузка «%1» на контроллер…").arg(QFileInfo(file).fileName()), 6000);
            sendSpikeProgram(file, snapshotSource, false);
            return;
        }
        if (uploadAfterBuild) {
            const int robot = m_robotCombo->currentData().toInt();
            const bool diagram = sourceFromEditor.isEmpty() && m_programKinds.value(robot) == "diagram";
            const auto diagramPath = m_blockProgramFiles.value(robot);
            const auto destination = diagram ? zmroboDiagramProgramName(diagramPath) : QFileInfo(file).fileName();
            const auto validation = ZMROBOConnection::validFileName(destination);
            if (!validation.isEmpty()) {
                QMessageBox::warning(this, studio::Localization::text("Файл для загрузки"), validation);
                return;
            }
            statusBar()->showMessage(studio::Localization::text("Загрузка «%1» на контроллер…").arg(destination), 6000);
            m_zmPendingProgram = {diagram && !diagramPath.isEmpty() ? diagramPath : file,
                                  snapshotSource, controller, false, {}, destination};
            connectZMROBO();
        }
        else { log(studio::Localization::text("Python: синтаксис проверен.")); m_stateLabel->setText(studio::Localization::text("Python: проверка завершена")); }
        return;
    }
    if (activeLanguage() == "nxc") {
        if (!uploadAfterBuild) { compileNXCBrick(); return; }
        compileNXCBrick(true); return;
    }
    if (m_armSetupDialog && m_armSetupDialog->isVisible()) {
        m_armSetupDialog->raise();
        m_armSetupDialog->activateWindow();
        return;
    }
    if (buildBusy())
        return;
    auto source = sourceFromEditor.isEmpty() ? m_programs.value(m_robotCombo->currentData().toInt(), m_entry) : sourceFromEditor;
    if (!QFileInfo::exists(source)) {
        QMessageBox::information(this, "EV3", studio::Localization::text("Открой проект с программой."));
        return;
    }
    if (!saveSources())
        return;
    if (!m_folderProject && portableProject(m_projectPath) && !writeProject(m_projectPath))
        return;
    for (auto *edit : findChildren<CodeEditor *>())
        edit->clearDiagnostics();
    const int robotId = m_robotCombo->currentData().toInt();
    const auto directory = QDir(m_projectDir).filePath(".build/brick");
    const bool basic = ControllerProfile::basicSource(source);
    const auto name = QFileInfo(m_projectPath.isEmpty() ? source : m_projectPath).completeBaseName();
    QJsonObject basicConfiguration;
    if (basic) {
        const auto boundRobot = robotBoundToProgram2D(source);
        auto robot = robotConfigurationForBuild(boundRobot);
        if (robot.isEmpty()) robot = editorRobotProfile(editor());
        const bool direct = !QSettings().value("compiler/advancedCustom").toBool();
        QString error;
        const auto result = EV3BasicCompiler::prepareBrick(source, directory, robot, direct, &error);
        if (!result.bytecode.isEmpty()) {
            if (!saveEv3Vm(result.bytecode, QDir(directory).filePath(QFileInfo(source).completeBaseName() + ".rbf")))
                return;
            m_stateLabel->setText(Localization::text("Программа для EV3 собрана"));
            if (uploadAfterBuild) uploadEv3Vm(result.bytecode, name);
            return;
        }
        source = result.nativePath;
        if (source.isEmpty()) {
            log(error);
            m_stateLabel->setText(Localization::text("Ошибка BASIC"));
            return;
        }
        basicConfiguration = result.robot;
    }
    const auto helpers = basic ? QStringList{} : helperSources(robotId);
    if (!basic && controller == "EV3" && helpers.isEmpty() && m_assetFiles.isEmpty() &&
        buildEv3Vm(source, name, robotId, uploadAfterBuild))
        return;
    m_builder->setAdditionalSources(helpers);
    configureBuild(robotId);
    if (basic) m_builder->setRobotConfiguration(basicConfiguration);
    m_uploadAfterBrickBuild = uploadAfterBuild;
    m_compileAction->setEnabled(false);
    m_uploadAction->setEnabled(false);
    m_stateLabel->setText(studio::Localization::text("Компиляция программы для EV3"));
    m_builder->build(source, directory, BuildManager::Brick);
    syncWorkspaceLanguage();
}

QString MainWindow::deviceDisplayName(const QString &endpoint, bool usb, int index, int count) {
    if (usb)
        return count > 1 ? QString("LEGO EV3 — USB %1").arg(index + 1) : QString("LEGO EV3 — USB");
    if (QRegularExpression("^COM[0-9]+$", QRegularExpression::CaseInsensitiveOption)
            .match(endpoint)
            .hasMatch())
        return endpoint.toUpper() + " — последовательный порт";
    const auto name = QFileInfo(endpoint).fileName();
    return "Bluetooth — " + (name.isEmpty() ? endpoint : name);
}

QString MainWindow::selectedDeviceEndpoint(const QComboBox *picker) {
    if (!picker)
        return {};
    const auto selected = picker->currentIndex();
    if (selected >= 0 && (!picker->isEditable() || picker->currentText() == picker->itemText(selected)))
        return picker->itemData(selected).toString();
    return picker->isEditable() ? picker->currentText().trimmed() : QString();
}

void MainWindow::connectDevice() {
    openRobotConnection(false);
}

void MainWindow::openRobotConnection(bool chooseConnection) {
    const auto robot = editorRobotProfile(editor());
    if (VexIQ::matches(robot)) { connectVex(robot.value("controller").toString()); return; }
    const auto component = InstalledComponents::forController(
        editorRobotProfile(editor()).value("controller").toString("EV3"));
    if (!InstalledComponents::available(component)) {
        QMessageBox::information(this, studio::Localization::text("Подключение"), InstalledComponents::unavailableReason(component));
        return;
    }
    if (activeLanguage() == "ino") { statusBar()->showMessage(studio::Localization::text("Подключение платы доступно в «Arduino — схемы»."), 6000); return; }
    if (activePlatform() == "zmrobo") { connectZMROBO(); return; }
    if (m_world->robotConfig(m_contextRobot)["controller"].toString()=="NXT") { const int robotId=m_contextRobot; NXTSetupDialog dialog(this); dialog.exec(); if(dialog.firmwareChecked){auto config=m_world->robotConfig(robotId);config["nxtEnhancedFirmware"]=dialog.verifiedEnhanced;m_canvas->applyRobotConfiguration(robotId,config);} return; }
    if (editingSpike()) { connectSpike(); return; }
    if (m_ev3Connecting) return;
    if (chooseConnection || m_device->isConnected()) showEv3ConnectionDialog();
    else continueWithEv3();
}

void MainWindow::showEv3ConnectionDialog(const QStringList *detectedUsb) {
    QDialog d(this);
    d.setObjectName("ev3ConnectionDialog");
    d.setWindowTitle(studio::Localization::text("Подключение EV3"));
    d.setMinimumWidth(540);
    auto *layout = new QVBoxLayout(&d);
    auto *transport = new QComboBox;
    transport->setObjectName("ev3Transport");
    transport->addItem("USB", "usb");
    transport->addItem(studio::Localization::text("Bluetooth (последовательный порт)"), "bluetooth");
    if (m_device->transport() == EV3Connection::Transport::Bluetooth ||
        (!m_device->isConnected() && QSettings().value("ev3/transport").toString() == "bluetooth"))
        transport->setCurrentIndex(1);
    layout->addWidget(transport);
    auto *ports = new QComboBox;
    ports->setObjectName("ev3DevicePicker");
    ports->setMinimumContentsLength(28);
    ports->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    layout->addWidget(ports);
    auto *found = new QLabel;
    found->setObjectName("ev3DiscoveryStatus");
    found->setWordWrap(true);
    layout->addWidget(found);
    auto *technical = new QToolButton;
    technical->setObjectName("ev3TechnicalDetailsToggle");
    technical->setText(studio::Localization::text("Технические сведения"));
    technical->setCheckable(true);
    technical->setArrowType(Qt::RightArrow);
    technical->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    layout->addWidget(technical, 0, Qt::AlignLeft);
    auto *details = new QPlainTextEdit;
    details->setObjectName("ev3EndpointDetails");
    details->setReadOnly(true);
    details->setMaximumHeight(76);
    details->hide();
    layout->addWidget(details);
    connect(technical, &QToolButton::toggled, &d, [technical, details](bool open) {
        technical->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        details->setVisible(open);
    });
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *connectButton = buttons->button(QDialogButtonBox::Ok);
    connectButton->setText(studio::Localization::text("Подключить"));
    connectButton->setObjectName("connectEv3Device");
    buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
    auto updateSelection = [ports, details, connectButton] {
        const auto endpoint = selectedDeviceEndpoint(ports);
        details->setPlainText(endpoint.isEmpty() ? "Устройство не выбрано." : endpoint);
        connectButton->setEnabled(!endpoint.isEmpty());
        ports->setToolTip(endpoint);
    };
    auto refresh = [transport, ports, found, updateSelection](const QStringList *knownUsb = nullptr) {
        const bool usb = transport->currentData().toString() == "usb";
        const auto currentTransport = transport->currentData().toString();
        const auto previous = ports->property("transport").toString() == currentTransport
                                  ? selectedDeviceEndpoint(ports)
                                  : QString();
        QSignalBlocker block(ports);
        ports->clear();
        ports->setEditable(!usb);
        ports->setInsertPolicy(QComboBox::NoInsert);
        ports->setProperty("transport", currentTransport);
        const auto endpoints = usb ? (knownUsb ? *knownUsb : EV3Connection::discoverUSB())
                                   : EV3Connection::discoverBluetoothPorts();
        for (int i = 0; i < endpoints.size(); ++i) {
            ports->addItem(deviceDisplayName(endpoints[i], usb, i, endpoints.size()), endpoints[i]);
            ports->setItemData(i, endpoints[i], Qt::ToolTipRole);
        }
        const auto desired = !usb && previous.isEmpty()
            ? QSettings().value("ev3/bluetoothPort").toString() : previous;
        const auto oldIndex = ports->findData(desired);
        if (oldIndex >= 0)
            ports->setCurrentIndex(oldIndex);
        if (!usb && oldIndex < 0 && !desired.isEmpty())
            ports->setEditText(desired);
        else if (!usb && endpoints.isEmpty()) {
            ports->setCurrentIndex(-1);
            if (ports->lineEdit())
                ports->lineEdit()->setPlaceholderText(studio::Localization::text("Например, COM5"));
        }
        if (usb)
            found->setText(
                endpoints.isEmpty()
                    ? studio::Localization::text("EV3 по USB не найден. Подключи включённый кирпич кабелем и нажми «Обновить».")
                    : QString());
        else
            found->setText(studio::Localization::text("Выбери исходящий COM-порт сопряжённого EV3. Если его нет в списке, введи имя "
                           "порта вручную."));
        found->setVisible(!found->text().isEmpty());
        updateSelection();
    };
    connect(transport, qOverload<int>(&QComboBox::currentIndexChanged), &d, [refresh] { refresh(); });
    connect(ports, qOverload<int>(&QComboBox::currentIndexChanged), &d,
            [updateSelection] { updateSelection(); });
    connect(ports, &QComboBox::editTextChanged, &d, [updateSelection] { updateSelection(); });
    auto *row = new QHBoxLayout;
    button("Обновить", row, [refresh] { refresh(); })->setObjectName("refreshEv3Devices");
    button("Отключить", row, [this] { m_device->disconnectDevice(); })->setObjectName("disconnectEv3Device");
    layout->addLayout(row);
    auto *current = new QLabel;
    current->setObjectName("ev3CurrentConnection");
    current->setWordWrap(true);
    auto updateConnection = [this, current] {
        current->setText(m_device->isConnected() ? studio::Localization::text("Сейчас подключён: ") + m_device->name()
                                                 : studio::Localization::text("EV3 не подключён."));
    };
    connect(m_device, &EV3Connection::connectionChanged, &d, updateConnection);
    updateConnection();
    layout->addWidget(current);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &d, [this, &d, transport, ports] {
        const auto endpoint = selectedDeviceEndpoint(ports);
        if (endpoint.isEmpty())
            return;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const auto mode = transport->currentData().toString();
        QElapsedTimer elapsed;
        elapsed.start();
        bool ok = mode == "usb" ? m_device->connectUSB(endpoint) : m_device->connectBluetooth(endpoint);
        if (ok && m_device->readBattery() < 0) {
            ok = false;
            m_device->disconnectDevice();
        }
        QApplication::restoreOverrideCursor();
        if (ok) {
            QSettings().setValue("ev3/transport", mode);
            if (mode == "bluetooth") QSettings().setValue("ev3/bluetoothPort", endpoint);
            log(studio::Localization::text("Подключение EV3 подтверждено за %1 мс.").arg(elapsed.elapsed()));
            d.accept();
        } else
            QMessageBox::warning(&d, "EV3", m_device->lastError());
    });
    refresh(detectedUsb);
    d.exec();
}

namespace {
QString armSetupScript() {
    const auto app = QCoreApplication::applicationDirPath();
    const QStringList candidates = {app + "/scripts/setup-ev3-wsl.ps1", app + "/../scripts/setup-ev3-wsl.ps1",
                                    app + "/../../scripts/setup-ev3-wsl.ps1",
                                    QString::fromUtf8(STUDIO_SOURCE_DIR) + "/scripts/setup-ev3-wsl.ps1"};
    for (const auto &candidate : candidates) {
        QFileInfo file(candidate);
        if (file.exists() && file.isFile())
            return file.absoluteFilePath();
    }
    return {};
}

QString armSetupDocumentation() {
    const auto app = QCoreApplication::applicationDirPath();
    const QStringList candidates = {app + "/docs/EV3_TOOLCHAIN_WSL_RU.html",
                                    app + "/docs/EV3_TOOLCHAIN_WSL_RU.md",
                                    app + "/../../docs/EV3_TOOLCHAIN_WSL_RU.md",
                                    QString::fromUtf8(STUDIO_SOURCE_DIR) + "/docs/EV3_TOOLCHAIN_WSL_RU.md"};
    for (const auto &candidate : candidates)
        if (QFileInfo::exists(candidate))
            return QFileInfo(candidate).absoluteFilePath();
    return {};
}
} // namespace

void MainWindow::showInstallationError(const QString &reason) {
    if (m_lastInstallReason != reason) {
        m_lastInstallReason = reason;
        log(reason);
    }
    if (m_installDialog) {
        m_installDialog->show();
        m_installDialog->raise();
        return;
    }
    auto *message = new QMessageBox(QMessageBox::Warning, "Неполная установка RoboMost", reason,
                                    QMessageBox::Close, this);
    message->setObjectName("installationIncompleteDialog");
    message->setAttribute(Qt::WA_DeleteOnClose);
    message->setWindowModality(Qt::NonModal);
    message->button(QMessageBox::Close)->setText(studio::Localization::text("Закрыть"));
    m_installDialog = message;
    message->show();
}

void MainWindow::showBrickToolchainSetup(const QString &reason, const QString &setupCommand) {
    if (m_lastArmSetupReason != reason) {
        m_lastArmSetupReason = reason;
        log(studio::Localization::text("Компилятор EV3: ") + reason + studio::Localization::text("\nОткрыта настройка локальной сборки для EV3."));
    }
    if (m_armSetupDialog) {
        if (auto *label = m_armSetupDialog->findChild<QLabel *>("armToolchainReason"))
            label->setText(reason);
        if (auto *command = m_armSetupDialog->findChild<QPlainTextEdit *>("armToolchainCommand"))
            command->setPlainText(setupCommand);
        m_armSetupDialog->show();
        m_armSetupDialog->raise();
        m_armSetupDialog->activateWindow();
        return;
    }
    auto *dialog = new QDialog(this);
    m_armSetupDialog = dialog;
    dialog->setObjectName("armToolchainSetupDialog");
    dialog->setWindowTitle(studio::Localization::text("Подготовить компилятор EV3"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setProperty("setupScriptPath", armSetupScript());
    dialog->resize(690, 500);
    auto *layout = new QVBoxLayout(dialog);
    auto *intro = new QLabel(Localization::text("Для нативной сборки EV3 нужен ARM-компилятор. Его устанавливают на этот компьютер."));
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *detail = new QLabel(reason);
    detail->setObjectName("armToolchainReason");
    detail->setWordWrap(true);
    layout->addWidget(detail);
    auto *steps = new QLabel(
        studio::Localization::html("На Windows используется Ubuntu в WSL. Если Ubuntu ещё не установлена, выполни "
        "в PowerShell от имени администратора: <b>wsl --install -d Ubuntu</b>. После установки открой "
        "Ubuntu и создай пользователя "
        "Linux. "
        "Windows может предложить перезагрузку. Затем запусти настройку компилятора кнопкой ниже."));
    steps->setWordWrap(true);
    steps->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(steps);
    auto *command = new QPlainTextEdit(setupCommand);
    command->setObjectName("armToolchainCommand");
    command->setReadOnly(true);
    command->setMaximumHeight(86);
    command->setFont(QFont("Consolas", 10));
    layout->addWidget(command);
    auto *status = new QLabel;
    status->setObjectName("armToolchainSetupStatus");
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *actions = new QHBoxLayout;
    auto *run = button("Запустить настройку", actions, [this, dialog] { launchBrickToolchainSetup(dialog); });
    run->setObjectName("launchArmToolchainSetup");
    run->setProperty("primary", true);
#ifdef Q_OS_WIN
    run->setEnabled(!armSetupScript().isEmpty());
    if (!run->isEnabled())
        status->setText(studio::Localization::text("Скрипт scripts/setup-ev3-wsl.ps1 не найден рядом с приложением. Открой инструкцию "
                        "или укажи готовый компилятор в параметрах."));
#else
    run->setEnabled(false);
    run->setToolTip(
        studio::Localization::text("Этот сценарий предназначен для Windows. На Linux укажи готовый ARM-компилятор в параметрах."));
    status->setText(studio::Localization::text("На Linux путь к готовому ARM-компилятору задаётся в параметрах компилятора."));
#endif
    auto *copy = button("Копировать команду", actions,
                        [command] { QApplication::clipboard()->setText(command->toPlainText()); });
    copy->setObjectName("copyArmToolchainCommand");
    layout->addLayout(actions);
    auto *secondary = new QHBoxLayout;
    button("Параметры компилятора…", secondary, [this, guard = QPointer<QDialog>(dialog)] {
        nativeCompilerSettings();
        if (guard)
            if (auto *label = guard->findChild<QLabel *>("armToolchainSetupStatus"))
                label->setText(studio::Localization::text("После изменения настроек нажми «Проверить и загрузить»."));
    })->setObjectName("openArmCompilerSettings");
    button("Инструкция", secondary, [dialog] {
        const auto path = armSetupDocumentation();
        if (!path.isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        else if (auto *label = dialog->findChild<QLabel *>("armToolchainSetupStatus"))
            label->setText(studio::Localization::text("Инструкция находится в docs/EV3_TOOLCHAIN_WSL_RU.md в архиве исходников."));
    })->setObjectName("openArmToolchainInstructions");
    layout->addLayout(secondary);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *retry = buttons->addButton(studio::Localization::text("Проверить и загрузить"), QDialogButtonBox::ActionRole);
    retry->setObjectName("retryArmToolchainUpload");
    connect(retry, &QPushButton::clicked, dialog, [this, dialog] {
        QSettings settings;
        settings.sync();
        dialog->hide();
        upload();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    buttons->button(QDialogButtonBox::Close)->setText(studio::Localization::text("Закрыть"));
    layout->addWidget(buttons);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::launchBrickToolchainSetup(QDialog *dialog) {
    auto *status = dialog->findChild<QLabel *>("armToolchainSetupStatus");
#ifdef Q_OS_WIN
    const auto script = armSetupScript();
    if (script.isEmpty()) {
        if (status)
            status->setText(
                studio::Localization::text("Не найден scripts/setup-ev3-wsl.ps1. Открой инструкцию или выбери готовый компилятор."));
        return;
    }
    auto executable = QStandardPaths::findExecutable("powershell.exe");
    if (executable.isEmpty())
        executable = qEnvironmentVariable("WINDIR") + "/System32/WindowsPowerShell/v1.0/powershell.exe";
    QProcess process;
    process.setProgram(executable);
    QStringList arguments{
        "-NoProfile", "-ExecutionPolicy", "Bypass", "-NoExit", "-File", QDir::toNativeSeparators(script)};
    const auto distribution = QSettings().value("compiler/wslDistro").toString().trimmed();
    if (!distribution.isEmpty())
        arguments << "-Distribution" << distribution;
    process.setArguments(arguments);
    process.setWorkingDirectory(QFileInfo(script).absolutePath());
    process.setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *args) { args->flags |= 0x00000010; });
    qint64 pid = 0;
    if (!process.startDetached(&pid)) {
        if (status)
            status->setText(studio::Localization::text("Не удалось открыть PowerShell. Скопируй команду выше и выполни её вручную."));
        return;
    }
    if (auto *button = dialog->findChild<QPushButton *>("launchArmToolchainSetup"))
        button->setEnabled(false);
    if (status)
        status->setText(studio::Localization::text("Настройка открыта в окне PowerShell. Дождись её завершения и нажми «Проверить и "
                        "загрузить». Приложение проверит установленный компилятор перед сборкой."));
#else
    if (status)
        status->setText(studio::Localization::text("На Linux укажи ARM/Linux g++ в параметрах компилятора."));
#endif
}

void MainWindow::settings() {
    if (activeLanguage() == "nxc") {
        QDialog dialog(this); dialog.setWindowTitle(studio::Localization::text("Средства NXC")); dialog.resize(650, 230);
        auto *layout = new QVBoxLayout(&dialog); auto *label = new QLabel(studio::Localization::text("Компилятор NBC создаёт программы .rxe для NXT. Для 2D используется среда NXC из комплекта RoboMost.")); label->setWordWrap(true); layout->addWidget(label);
        const int robotId = m_contextRobot;
        auto *enhanced = new QCheckBox(studio::Localization::text("Расширенная прошивка NXC (-EF)")); enhanced->setObjectName("nxtEnhancedFirmware"); enhanced->setChecked(m_world->robotConfig(robotId)["nxtEnhancedFirmware"].toBool()); enhanced->setEnabled(!m_running); layout->addWidget(enhanced);
        auto *path = new QLineEdit(QSettings().value("tools/nbc").toString()); path->setPlaceholderText(studio::Localization::text("Автоматический поиск NBC")); layout->addWidget(path);
        auto *browse = new QPushButton(studio::Localization::text("Выбрать NBC…")); layout->addWidget(browse); connect(browse, &QPushButton::clicked, &dialog, [path, &dialog] { const auto selected = QFileDialog::getOpenFileName(&dialog, "NBC", path->text()); if (!selected.isEmpty()) path->setText(selected); });
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel); buttons->button(QDialogButtonBox::Ok)->setText(studio::Localization::text("Сохранить")); buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена")); layout->addWidget(buttons); connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept); connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) {
            QSettings().setValue("tools/nbc", path->text().trimmed());
            auto robot = m_world->robotConfig(robotId);
            if (robot["nxtEnhancedFirmware"].toBool() != enhanced->isChecked()) { robot["nxtEnhancedFirmware"] = enhanced->isChecked(); m_canvas->applyRobotConfiguration(robotId, robot); }
        }
        return;
    }
    if (activeLanguage() == "python") {
        QDialog dialog(this); dialog.setWindowTitle(studio::Localization::text("Средства Python")); dialog.resize(650, 230);
        auto *layout = new QVBoxLayout(&dialog);
        const bool ev3Python = ControllerProfile::ev3Python(editorRobotProfile(editor()), activeProgramPath());
        auto *intro = new QLabel(ev3Python
            ? Localization::text("Python на компьютере используется для разбора исходника при сборке программы EV3.")
            : Localization::text("Встроенный Python используется для запуска в 2D. При необходимости можно выбрать свой интерпретатор.")); intro->setWordWrap(true); layout->addWidget(intro);
        auto *path = new QLineEdit(QSettings().value("tools/python").toString()); path->setPlaceholderText(studio::Localization::text("Автоматически — Python из комплекта RoboMost")); layout->addWidget(path);
        auto *browse = new QPushButton(studio::Localization::text("Выбрать Python…")); layout->addWidget(browse);
        connect(browse, &QPushButton::clicked, &dialog, [path, &dialog] { const auto file = QFileDialog::getOpenFileName(&dialog, "Python", path->text()); if (!file.isEmpty()) path->setText(file); });
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel); buttons->button(QDialogButtonBox::Ok)->setText(studio::Localization::text("Сохранить")); buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена")); layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept); connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (ev3Python) {
            auto *compiler = buttons->addButton(Localization::text("Параметры компилятора…"), QDialogButtonBox::ActionRole);
            connect(compiler, &QPushButton::clicked, this, &MainWindow::nativeCompilerSettings);
        }
        if (dialog.exec() == QDialog::Accepted) QSettings().setValue("tools/python", path->text().trimmed());
        return;
    }
    nativeCompilerSettings();
}

void MainWindow::nativeCompilerSettings() {
    QDialog d(this);
    d.setObjectName("compilerSettingsDialog");
    d.setWindowTitle(studio::Localization::text("Компиляторы и пути"));
    d.resize(750, 350);
    auto *l = new QVBoxLayout(&d);
    auto *f = new QFormLayout;
    QSettings s;
    auto *explanation = new QLabel(studio::Localization::text("Обычный запуск использует встроенные компиляторы из папки RoboMost."));
    explanation->setWordWrap(true);
    l->addWidget(explanation);
    auto *advanced = new QGroupBox(studio::Localization::text("Использовать собственные средства сборки"));
    advanced->setObjectName("compilerAdvancedCustom");
    advanced->setCheckable(true);
    advanced->setChecked(s.value("compiler/advancedCustom", false).toBool());
    auto *advancedLayout = new QVBoxLayout(advanced);
    auto *wsl = new QCheckBox(studio::Localization::text("Собирать для EV3 через WSL (дополнительно)"));
    wsl->setObjectName("compilerArmUseWsl");
    wsl->setChecked(s.value("compiler/armUseWsl", false).toBool());
    advancedLayout->addWidget(wsl);
    QList<QPair<QString, QLineEdit *>> fields;
    for (auto pair :
         QList<QPair<QString, QString>>{{"compiler/desktop", "Компилятор ПК (cl.exe / g++)"},
                                        {"compiler/arm", "Компилятор EV3 (ARM Linux g++)"},
                                        {"runtime/path", "Папка runtime (пусто — автоматически)"},
                                        {"compiler/wslDistro", "Дистрибутив WSL (пусто — автоматически)"},
                                        {"compiler/cmake", "CMake (пусто — автоматически)"},
                                        {"compiler/ninja", "Ninja (пусто — автоматически)"},
                                        {"compiler/desktopFlags", "Дополнительные флаги ПК"},
                                        {"compiler/armFlags", "Дополнительные флаги EV3"}}) {
        auto *row = new QWidget;
        auto *rl = new QHBoxLayout(row);
        rl->setContentsMargins(0, 0, 0, 0);
        auto *e = new QLineEdit(s.value(pair.first).toString());
        e->setObjectName(pair.first);
        if (pair.first == "compiler/desktop")
            e->setPlaceholderText(BuildManager::desktopCompiler());
        rl->addWidget(e);
        if (!pair.first.endsWith("Flags") && pair.first != "compiler/wslDistro") {
            auto *b = new QPushButton("…");
            rl->addWidget(b);
            connect(b, &QPushButton::clicked, &d, [this, e, key = pair.first] {
                auto p = key == "runtime/path" ? QFileDialog::getExistingDirectory(this, studio::Localization::text("Папка runtime"))
                                               : QFileDialog::getOpenFileName(this, studio::Localization::text("Компилятор"));
                if (!p.isEmpty())
                    e->setText(p);
            });
        }
        f->addRow(pair.second, row);
        fields.append({pair.first, e});
    }
    advancedLayout->addLayout(f);
    auto *note = new QLabel(
        studio::Localization::text("Компилятор EV3 должен подходить для ARM9/Linux и штатной прошивки.\nОбычный ARM Embedded для "
        "микроконтроллеров не подходит.\nДля WSL укажи Linux-путь к g++ из проверенного комплекта."));
    note->setWordWrap(true);
    advancedLayout->addWidget(note);
    l->addWidget(advanced);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    l->addWidget(box);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(box, &QDialogButtonBox::accepted, &d, [this, &d, &fields, wsl, advanced] {
        QSettings settings;
        settings.setValue("compiler/advancedCustom", advanced->isChecked());
        settings.setValue("compiler/armUseWsl", wsl->isChecked());
        for (auto &pair : fields) {
            auto value = pair.second->text().trimmed();
            if (pair.first == "compiler/arm" && settings.value(pair.first).toString() != value)
                settings.remove("compiler/armC");
            settings.setValue(pair.first, value);
        }
        settings.sync();
        m_lastArmSetupReason.clear();
        d.accept();
    });
    d.exec();
}

void MainWindow::showGraphs() {
    QDialog d(this);
    d.setWindowTitle(studio::Localization::text("Графики показаний и переменных"));
    d.resize(1050, 650);
    auto *l = new QVBoxLayout(&d);
    auto *split = new QSplitter;
    auto *list = new QListWidget;
    QSet<QString> shownChannels;
    for (const auto &name : m_graph->channels())
        shownChannels.insert(name);
    m_graph->setChannels(shownChannels);
    for (auto &name : m_graph->channels()) {
        auto *i = new QListWidgetItem(name, list);
        i->setCheckState(Qt::Checked);
    }
    split->addWidget(list);
    split->addWidget(m_graph);
    split->setStretchFactor(1, 1);
    l->addWidget(split);
    connect(list, &QListWidget::itemChanged, &d, [this, list] {
        QSet<QString> set;
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked)
                set.insert(list->item(i)->text());
        m_graph->setChannels(set);
    });
    auto *row = new QHBoxLayout;
    button("Сохранить CSV…", row, [this] {
        auto p = QFileDialog::getSaveFileName(this, "CSV", m_projectDir + "/plot.csv", "CSV (*.csv)");
        if (!p.isEmpty() && !m_graph->saveCsv(p))
            QMessageBox::warning(this, "CSV", studio::Localization::text("Не удалось сохранить файл."));
    });
    button("Сохранить PNG…", row, [this] {
        auto p = QFileDialog::getSaveFileName(this, studio::Localization::text("График"), m_projectDir + "/plot.png", "PNG (*.png)");
        if (!p.isEmpty() && !m_graph->grab().save(p))
            QMessageBox::warning(this, "PNG", studio::Localization::text("Не удалось сохранить изображение."));
    });
    l->addLayout(row);
    d.exec();
    m_graph->setParent(nullptr);
}

void MainWindow::showHelp() {
    const auto renderHtml = [this] {
    QTextDocument document;
    auto *text = &document;
    const auto robot = editorRobotProfile(m_workspace->currentIndex() == 0 ? editor() : nullptr);
    const auto controller = robot["controller"].toString("EV3");
    if (controller != "EV3") {
        const bool zm = ZMRobotData::isZM(robot);
        QString introduction;
        if (controller == "NXT")
            introduction = "<p>Программа NXT использует NXC: точка входа <code>task main()</code>, моторы OUT_A–OUT_C, датчики IN_1–IN_4. "
                "Кнопка проверки собирает файл .rxe встроенным NBC; запуск в 2D использует поддерживаемую часть NXC. "
                "Подключение NXT открывает поиск USB-блоков, установку драйвера и Enhanced NXC 1.32, резервную копию и восстановление. «Проверить и загрузить» собирает RXE и открывает загрузку. После проверки прошивки 1.32 профиль компилятора переключается автоматически.</p>";
        else if (ControllerProfile::pybricks(robot))
            introduction = "<p>Программа использует Pybricks. Устройства создаются по портам, "
                "движение двух моторов задаёт DriveBase, а экран и гироскоп доступны через объект хаба. "
                "Справа в редакторе показаны команды для выбранной модели SPIKE.</p>";
        else if (controller == "SPIKE")
            introduction = "<p>Программа SPIKE использует Python и отдельные библиотеки LEGO API 3: <code>hub</code>, <code>motor</code>, <code>motor_pair</code>, "
                "<code>color_sensor</code>, <code>distance_sensor</code>, <code>force_sensor</code>, <code>runloop</code>. "
                "Разъёмы A–F общие для моторов и датчиков. Асинхронная программа запускается через <code>runloop.run(main())</code>. "
                "Для SPIKE Prime доступны SPIKE App 3 и Pybricks, для SPIKE Essential — Pybricks. "
                "Блоки создают программу SPIKE App 3 для Prime. Блок-схемы доступны для SPIKE App 3 и Pybricks. "
                "Тип хаба для 2D можно выбрать в настройках робота.</p>"
                "<pre>from pybricks.pupdevices import Motor\nfrom pybricks.parameters import Port\n\nMotor(Port.B).run_angle(360, 90)</pre>";
        else
            introduction = "<p>Программа ZMROBO использует Python и библиотеку контроллера <code>rcu</code>. "
                "Список команд и доступные порты зависят от выбранного контроллера. Проверка выполняет синтаксический разбор; "
                "2D воспроизводит возможности исходной модели ZMROBO. Команды, которым требуется физическое оборудование, остаются доступны для загрузки. "
                "USB и Bluetooth настраиваются через меню программы. F6 загружает файл, запуск на устройстве выполняется отдельной командой.</p>";
        const auto catalog = textCommandCatalog(robot, true);
        QString html = "<h1>" + ControllerProfile::title(robot).toHtmlEscaped() + "</h1>" + introduction +
            "<p>F5 открывает поле, Ctrl+F5 запускает программы роботов, Shift+F5 останавливает запуск. "
            "Описание, параметры и подсказки доступны у каждой команды.</p><h2>Команды контроллера</h2>";
        for (const auto &value : catalog) {
            const auto command = value.toObject();
            if (!command["visible"].toBool(true) || (zm && !command["controllers"].toArray().contains(controller)) || command["snippet"].toString().isEmpty()) continue;
            html += CommandBrowser::helpHtml(command);
        }
        text->setHtml(html);
    } else {
    QString path = dataDirectory("../docs") + "/QUICK_START_RU.html";
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        auto html = QString::fromUtf8(f.readAll());
        if (Theme::isLight()) {
            const QList<QPair<QString, QString>> colours = {
                {"#121923", "#d8ddd4"}, {"#d9e2ee", "#20312d"},
                {"#72c9ff", "#174b42"}, {"#1c2939", "#e5e8df"},
                {"#9cadc2", "#65756f"}, {"#9eafc3", "#65756f"},
                {"#dce4ef", "#20312d"}, {"#354b65", "#c5d0c1"},
                {"#aac0d7", "#65756f"}, {"#c792ea", "#7745a2"},
                {"#80d4c6", "#156b62"}, {"#8eb5f4", "#285f9c"},
                {"#f3b061", "#925300"}, {"#c3e88d", "#3b702c"},
                {"#f78c6c", "#a33d29"}, {"#f0ce80", "#7b5a10"}};
            for (const auto &colour : colours)
                html.replace(colour.first, colour.second, Qt::CaseInsensitive);
        }
        text->setHtml(html);
    } else
        text->setHtml(
            "<h2>Первый запуск</h2><p>Создай проект C++. Напиши команды внутри int main(). Открой 2D (F5), затем нажми Старт "
            "для запуска в модели.</p><p>Моторы: Motor(B, 40); StopMotor(B); Encoder(B). Время: Wait(1000). "
            "Датчики: ReadColorLight(S1), ReadUltrasonic(S2), ReadGyro(S3).</p><p>Функции и классы C++ "
            "доступны. Для параллельности: StartTask, WaitTask, StopTask, TaskShouldStop.</p><p>Перед F6 "
            "настрой ARM-компилятор и подключи EV3. Справочник API находится в runtime/ev3.h.</p>");
    }
    return text->toHtml();
    };
    CommandBrowser::showHelp(this, QStringLiteral("Справка RoboMost"), renderHtml);
}

void MainWindow::closeEvent(QCloseEvent *e) {
    if (m_forma && !m_forma->confirmClose()) { e->ignore(); return; }
    if (!maybeSaveArduino() || (m_schematic && !m_schematic->confirmChanges()) || !confirmArduinoRobotEditors()) { e->ignore(); return; }
    const int previousPage = m_stack->currentIndex();
    // A robot project can remain open behind the independent circuits workspace.
    if (previousPage != 1 && !m_projectDir.isEmpty()) m_stack->setCurrentIndex(1);
    if (!maybeSaveWorkspace()) {
        m_stack->setCurrentIndex(previousPage);
        e->ignore();
        return;
    }
    stop();
    QSettings().setValue("window/geometry", saveGeometry());
    e->accept();
}

#ifdef ROBOMOST_INTERNAL_CHECKS
void MainWindow::makeDemo() {
    stop();
    clearEditors();
    m_sourceFiles.clear();
    m_sourceScopes.clear();
    m_assetFiles.clear();
    m_programs.clear();
    m_programScopes.clear();
    m_pendingImportedBlocks.clear();
    m_robotBanks.clear();
    m_robotProgramBanks.clear();
    m_activeRobotBank = "normal";
    m_kind = "cpp";
    syncWorkspaceLanguage();
    m_loading = true;
    m_projectDir =
        QDir::tempPath() + "/ev3-studio-demo-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QDir().mkpath(m_projectDir);
    m_projectPath = m_projectDir + "/Demo.ev3project";
    m_entry = m_projectDir + "/main.cpp";
    QFile f(m_entry);
    f.open(QIODevice::WriteOnly);
    f.write(starter);
    f.close();
    m_programs[0] = m_entry;
    openSource(m_entry);
    m_stack->setCurrentIndex(1);
    m_workspace->setCurrentIndex(1);
    m_loading = false;
    m_dirty = false;
    refreshFiles();
    m_canvas->fitToView();
}

void MainWindow::showEditor() {
    m_stack->setCurrentIndex(1);
    m_workspace->setCurrentIndex(0);
}

#endif // ROBOMOST_INTERNAL_CHECKS

void MainWindow::takeScreenshot(const QString &path) {
    grab().save(path);
}

#ifdef ROBOMOST_INTERNAL_CHECKS
void MainWindow::runVerification(const QString &reportPath, bool pair) {
    m_builder->setDeveloperCompilerOverride(true);
    makeDemo();
    m_world->loadScene(World::defaultScene("line"));
    auto fixtureRobot = m_world->robotConfig(0);
    fixtureRobot["motorNames"] = QJsonObject{{"B", "DRIVE_LEFT"}, {"C", "DRIVE_RIGHT"}};
    fixtureRobot["sensorNames"] = QJsonObject{{"1", "FLOOR_SENSOR"}};
    m_world->replaceRobot(0, fixtureRobot);
    const char *test = R"VERIFY(
int HelperValue();
void Monitor(){while(!TaskShouldStop()){Watch("light", ReadColorLight(FLOOR_SENSOR)); Wait(20);}}
class Robot {public:void Forward(){SetMotorDegrees(DRIVE_LEFT, 40, 360, true, false);SetMotorDegrees(DRIVE_RIGHT, 40, 360, true, false);while(MotorBusy(DRIVE_LEFT)||MotorBusy(DRIVE_RIGHT))Wait(5);}};
int main(){
 auto task=StartTask(Monitor);
 Robot robot;robot.Forward();
 Watch("helper",HelperValue());Watch("touch",ReadTouch(S4)?1:0);
 Watch("final",GetMotorEncoder(DRIVE_LEFT));Print("E2E_OK");StopTask(task);WaitTask(task);StopAllMotors();
}
)VERIFY";
    auto *e = editor();
    e->setSource(QString::fromUtf8(test));
    e->document()->setModified(true);
    if (pair) {
        e->setSource("int main(){ConnectRobot(\"EV3 "
                     "2\");SendMessage(\"data\",21);while(!MessageAvailable(\"reply\"))Wait(5);Watch("
                     "\"reply\",ReadNumber(\"reply\"));Print(\"PAIR_OK\");return 0;}");
        e->document()->setModified(true);
        int second = m_world->addRobot();
        auto secondConfig = m_world->robotConfig(second);
        secondConfig["motorNames"] = fixtureRobot["motorNames"];
        secondConfig["sensorNames"] = fixtureRobot["sensorNames"];
        m_world->replaceRobot(second, secondConfig);
        QString receiver = m_projectDir + "/receiver.cpp";
        QFile receiverFile(receiver);
        receiverFile.open(QIODevice::WriteOnly);
        receiverFile.write("int main(){WaitForRobot();while(!MessageAvailable(\"data\"))Wait(5);auto "
                           "value=ReadNumber(\"data\");SendMessage(\"reply\",value*2);Watch(\"received\","
                           "value);Print(\"RECEIVER_OK\");return 0;}\n");
        receiverFile.close();
        m_programs[second] = receiver;
        m_sourceFiles << receiver;
    }
    QString helper = m_projectDir + "/helper.cpp";
    QFile f(helper);
    f.open(QIODevice::WriteOnly);
    f.write("int HelperValue(){return int(DRIVE_LEFT)+41;}\n");
    f.close();
    m_sourceFiles << helper;
    auto done = std::make_shared<bool>(false);
    auto seen = std::make_shared<bool>(false);
    auto finish = [this, reportPath, done, pair](const QString &error) {
        if (*done)
            return;
        *done = true;
        auto snapshot = m_world->snapshot(0);
        auto enc = snapshot["encoders"].toArray();
        auto watch = snapshot["watch"].toObject();
        bool ok = error.isEmpty() && enc.size() == 4 && std::abs(enc[1].toDouble() - 360) < 1 &&
                  std::abs(enc[2].toDouble() - 360) < 1 && watch["helper"].toInt() == 42 &&
                  m_output->toPlainText().contains("E2E_OK");
        if (pair)
            ok = error.isEmpty() && watch["reply"].toInt() == 42 &&
                 m_output->toPlainText().contains("PAIR_OK") &&
                 m_output->toPlainText().contains("RECEIVER_OK");
        QJsonObject report{{"passed", ok},
                           {"error", error},
                           {"snapshot", snapshot},
                           {"output", m_output->toPlainText()},
                           {"graphChannels", QJsonArray::fromStringList(m_graph->channels())}};
        QFile out(reportPath);
        if (out.open(QIODevice::WriteOnly))
            out.write(QJsonDocument(report).toJson());
        takeScreenshot(reportPath + ".png");
        m_dirty = false;
        for (int i = 0; i < m_editors->count(); ++i)
            if (auto *ed = qobject_cast<CodeEditor *>(m_editors->widget(i)))
                ed->markSaved();
        QCoreApplication::exit(ok ? 0 : 2);
    };
    connect(m_builder, &BuildManager::finished, this,
            [finish](bool ok, const QString &, BuildManager::Target) {
                if (!ok)
                    finish("Compilation failed");
            });
    auto *poll = new QTimer(this);
    poll->setInterval(40);
    connect(poll, &QTimer::timeout, this, [this, seen, done, finish] {
        if (*done)
            return;
        if (m_running)
            *seen = true;
        if (*seen && !m_running && !buildBusy())
            finish({});
    });
    poll->start();
    QTimer::singleShot(120000, this, [finish] { finish("Timed out"); });
    runSimulation();
}
#endif // ROBOMOST_INTERNAL_CHECKS

} // namespace studio
