#include "NativeReport.h"
#include "VexIQ.h"
#include "ApplicationPaths.h"
#include <utility>
#include "Simulation3DPage.h"
#include "Localization.h"
#include <QDialogButtonBox>
#include <QComboBox>
#include <QPushButton>
#include "../ui/PortMapWidget.h"

#include "BuildManager.h"
#include "EV3PythonCompiler.h"
#include "InstalledComponents.h"
#include "PythonPortDeclarations.h"
#include "ProgramPortNames.h"
#include "ProgramDevices.h"
#include "ProjectResources.h"
#include "PythonRunner.h"
#include "../arduino/UnoRobotWiring.h"
#include "../blocks/BlocksEditor.h"
#include "../blocks/BlocksWebView.h"
#include "../device/SensorCatalog.h"
#include "../editor/CodeEditor.h"
#include "../sim/ZMRobotData.h"

#include <QCoreApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

namespace studio {
namespace {
constexpr int messageLimit = 64 * 1024 * 1024;

QString filters(const QJsonObject &options) {
    QStringList entries;
    const auto types = options.value("filters").toObject();
    for (auto it = types.begin(); it != types.end(); ++it) {
        QStringList patterns;
        for (const auto ext : it.value().toArray())
            patterns.append("*." + ext.toString());
        if (!patterns.isEmpty()) entries.append(it.key() + " (" + patterns.join(' ') + ')');
    }
    return entries.join(";;");
}

struct ImportedPrograms {
    QDir directory;
    QMap<QString, QString> &paths;

    QString portablePath(const QString &name) const {
        const QFileInfo file(name);
        if (!file.isFile() || file.isSymLink()) return {};
        const auto canonical = file.canonicalFilePath();
        const auto relative = directory.relativeFilePath(canonical);
        if (!relative.startsWith("scene-") || !ProjectResources::safeRelativePath(relative)) return {};
        const auto target = QStringLiteral("programs/3d/") + relative;
        paths[target] = canonical;
        return target;
    }
};

QJsonValue projectReferences(const QJsonValue &value, const QDir &directory, bool relative, bool reference = false,
                             const ImportedPrograms *imports = nullptr) {
    if (value.isArray()) {
        QJsonArray result;
        for (const auto item : value.toArray())
            result.append(projectReferences(item, directory, relative, false, imports));
        return result;
    }
    if (!value.isObject()) return value;
    auto object = value.toObject();
    if (reference && object.value("path").isString()) {
        const auto path = object.value("path").toString();
        if (path.isEmpty() || QDir::isAbsolutePath(path) != relative) return object;
        if (imports && relative) {
            const auto imported = imports->portablePath(path);
            if (!imported.isEmpty()) {
                object["path"] = imported;
                return object;
            }
        }
        const auto local = relative ? directory.relativeFilePath(path) : QDir::cleanPath(path);
        if (!QDir::isAbsolutePath(local) && local != ".." && !local.startsWith("../"))
            object["path"] = relative ? local : directory.absoluteFilePath(local);
        return object;
    }
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.key() != "robotAssets")
            it.value() = projectReferences(it.value(), directory, relative,
                                            it.key() == "programReference" || it.key() == "reference", imports);
    }
    if (relative && (ProjectResources::safeRelativePath(object.value("reference").toObject().value("path").toString()) ||
                     ProjectResources::safeRelativePath(object.value("programReference").toObject().value("path").toString()))) {
        object.remove("source");
        object.remove("snapshot");
    }
    return object;
}

void collectRobotAssets(const QJsonValue &value, QSet<QString> &ids) {
    if (value.isArray()) {
        for (const auto item : value.toArray()) collectRobotAssets(item, ids);
    } else if (value.isObject()) {
        const auto object = value.toObject();
        const auto id = object.value("glbRef").toString();
        if (!id.isEmpty()) ids.insert(id);
        for (auto it = object.begin(); it != object.end(); ++it)
            if (it.key() != "robotAssets") collectRobotAssets(it.value(), ids);
    }
}
}

Simulation3DPage::Simulation3DPage(QWidget *parent)
    : QWidget(parent),
      m_view(new BlocksWebView(this, messageLimit)),
      m_status(new QLabel(tr("Подготовка 3D-модели…"), this)),
      m_host(new QProcess(this)),
      m_ev3Builder(new BuildManager(this)),
      m_media(QDir(ApplicationPaths::dataDirectory()).filePath("resources/simulator3d")) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_status->setWordWrap(true);
    m_status->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_status);
    layout->addWidget(m_view, 1);
    m_view->hide();
    connect(m_view, &BlocksWebView::failed, this, &Simulation3DPage::showFailure);
    connect(m_view, &BlocksWebView::messageReceived, this, [this](const QJsonObject &message) {
        const auto type = message.value("type").toString();
        if (type == "error") {
            if (message.value("fatal").toBool()) {
                auto error = message.value("message").toString();
                error.replace("Блочный редактор:", "3D-модель:");
                showFailure(error);
            }
            return;
        }
        if (type == "boot")
            m_view->send({{"type", "theme"}, {"light", m_light}, {"blue", m_blueAccent}});
        if (type == "state") {
            receiveProjectState(message.value("state").toObject());
        } else if (type == "scene") {
            const auto data = message.value("message").toObject();
            const auto kind = data.value("kind").toString();
            if (kind == "ready") {
                m_frontendReady = true;
                QTimer::singleShot(0, this, &Simulation3DPage::deliverPending);
                emit frontendReady();
            } else if (kind == "desktopProjectRestored") {
                if (data.value("requestId").toInt() == m_projectLoadId) {
                    m_projectLoadId = 0;
                    if (!m_projectLoadPending && data.value("success").toBool() && !m_restoredProjectState.isEmpty())
                        m_projectState = m_restoredProjectState;
                    m_restoredProjectState = {};
                    deliverPending();
                }
                return;
            } else if (kind == "desktopProgramCellsEdited") {
                const auto path = data.value("path").toString();
                if (!path.isEmpty() && !boundRobotName(path).isEmpty() && data.value("cells").isObject())
                    emit programCellsEdited(path, data.value("cells").toObject());
                return;
            } else if (kind == "desktopProgramRobots") {
                QTimer::singleShot(0, this, [this, data] { chooseProgramRobot(data); });
                return;
            } else if (kind == "desktopProgramResult") {
                if (!m_programRequest.isEmpty() && data.value("requestId") == m_programRequest.value("requestId")) {
                    const auto path = m_programRequest.value("path").toString();
                    m_programRequest = {};
                    const auto name = data.value("name").toString();
                    if (!name.isEmpty()) emit programAssigned(path, name);
                }
                return;
            } else if (kind == "editorPortsData" || kind == "editorPortsSaved") {
                QTimer::singleShot(0, this, [this, data] { receiveEditorPorts(data); });
                return;
            } else if (kind == "desktopFormaOpen") {
                if (!m_waterOnly && isVisible() && !m_projectLoadPending && !m_projectLoadId && !m_formaId) {
                    auto intent = data;
                    if (data.value("offer").toBool() && m_programRequest["kind"] == "desktopOfferMatchingRobot") {
                        intent["program"] = m_programRequest;
                        m_programRequest = {};
                    }
                    emit formaRequested(intent);
                }
                return;
            } else if (kind == "desktopFormaResult") {
                if (m_formaId && data.value("requestId").toInt() == m_formaId) {
                    m_formaId = 0;
                    const auto path = m_formaPending.value("program").toObject().value("path").toString();
                    m_formaPending = {};
                    if (data.value("success").toBool() && !path.isEmpty()) emit programAssigned(path, data.value("name").toString());
                    emit formaFinished(data.value("success").toBool(), data.value("error").toString());
                }
                return;
            } else if (kind == "desktopRobotDevices") {
                if (isVisible()) QTimer::singleShot(0, this, [this, data] {
                    if (!isVisible()) return;
                    const auto id = data.value("robotId").toString();
                    if (data.value("controller") == "UNO") editProgramPorts({}, "UNO", id, m_waterOnly, this);
                    else emit robotDevicesRequested(id, data.value("device").toString());
                });
                return;
            } else if (kind == "desktopRobotDevicesApplied") {
                emit robotDevicesApplied(data.value("requestId").toInt(), data.value("error").toString());
                return;
            } else if (kind == "openArduinoSchematic" || kind == "unoPinsChanged" || kind == "exportUnoHeader") {
                QJsonObject pins;
                if (isVisible() && arduino::normalizeUnoPins(data.value("pins"), &pins)) {
                    if (kind == "exportUnoHeader") QTimer::singleShot(0, this, [this, pins, water = data.value("water").toBool()] {
                        emit arduinoHeaderRequested(pins, water);
                    });
                    else emit arduinoSchematicRequested(data.value("robotId").toString(), pins, kind == "openArduinoSchematic");
                }
                return;
            }
        }
        if (type == "boot" || type == "asset" || type == "scene" || type == "state" || type == "response")
            send(message);
    });
    connect(m_host, &QProcess::readyReadStandardOutput, this, &Simulation3DPage::readHost);
    connect(m_host, &QProcess::readyReadStandardError, this, [this] { m_host->readAllStandardError(); });
    connect(m_host, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            showFailure(tr("Не удалось запустить компонент 3D-модели. ") + m_host->errorString());
    });
    connect(m_host, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this] {
        cancelEv3Build();
        if (isVisible()) showFailure(tr("Компонент 3D-модели завершил работу."));
    });
    const auto collectBuildLog = [this](const QString &message) {
        m_ev3BuildLog = (m_ev3BuildLog + message).right(12000);
    };
    connect(m_ev3Builder, &BuildManager::output, this, collectBuildLog);
    connect(m_ev3Builder, &BuildManager::installationIncomplete, this, collectBuildLog);
    connect(m_ev3Builder, &BuildManager::finished, this,
            [this](bool success, const QString &executable, BuildManager::Target) {
        if (m_ev3BuildId.isNull()) return;
        const auto id = m_ev3BuildId;
        m_ev3BuildId = QJsonValue();
        const auto source = m_ev3Source;
        m_ev3Source.clear();
        const QDir stage(QFileInfo(executable).absolutePath());
        respond(id, success ? QJsonObject{{"executable", executable}, {"source", source},
                                 {"config", stage.absoluteFilePath("studio-config.txt")}}
                            : QJsonObject{{"error", tr("Не удалось собрать программу EV3 для 3D-модели.\n") +
                                                       m_ev3BuildLog.trimmed()}});
    });
}

Simulation3DPage::~Simulation3DPage() {
    cancelEv3Build();
    if (m_host->state() == QProcess::NotRunning) return;
    m_host->disconnect(this);
    m_host->closeWriteChannel();
    if (!m_host->waitForFinished(1200)) {
        m_host->kill();
        m_host->waitForFinished(500);
    }
}

void Simulation3DPage::setLightTheme(bool light, bool blue) {
    m_light = light;
    m_blueAccent = blue;
    m_view->send({{"type", "theme"}, {"light", light}, {"blue", blue}});
}

QString Simulation3DPage::waterProfile() const {
    const auto options = m_projectState.value("options").toObject();
    const auto aqua = options.value("aqua").toObject();
    const auto roster = (aqua.value("active").toBool() ? options.value("participants") : aqua.value("slots")).toArray();
    return roster.isEmpty() ? QString() : roster.first().toObject().value("options").toObject().value("profile").toString();
}

void Simulation3DPage::selectWaterRobot(const QString &profile, const QString &controller) {
    if (profile == waterProfile() || !InstalledComponents::availableIn3D(controller, true)) return;
    // Use the same state as the scene loader. readAquaSlots fills in the
    // profile's ports and devices. Keep the land roster and pool settings.
    auto options = m_projectState.value("options").toObject();
    auto aqua = options.value("aqua").toObject();
    const QJsonObject robotOptions{{"profile", profile}, {"controller", controller}};
    const QJsonArray roster{QJsonObject{{"id", "robot-1"}, {"name", tr("Робот 1")},
        {"options", robotOptions}, {"cells", QJsonObject{}}, {"program", QJsonValue::Null}}};
    if (aqua.value("active").toBool()) {
        options["participants"] = roster;
        options["activeRobotId"] = "robot-1";
        options["profile"] = profile;
        options["controller"] = controller;
        aqua.remove("slots");
    } else {
        aqua["slots"] = roster;
    }
    options["aqua"] = aqua;
    m_projectState["options"] = options;
    m_projectLoadPending = true;
    emit projectStateChanged();
}

void Simulation3DPage::setWaterOnly(bool waterOnly) {
    if (m_waterOnly == waterOnly) return;
    m_waterOnly = waterOnly;
    cancelEv3Build();
    m_projectLoadPending = true;
    cancelProgramAssignment();
    m_robotOffer = {};
    m_editorPortsRequest = {};
    m_editorPortsOwner.clear();
    deliverPending();
}

QJsonObject Simulation3DPage::projectState(const QString &projectDirectory) const {
    auto state = m_projectState;
    const auto assets = state.take("robotAssets").toObject();
    if (!assets.isEmpty()) {
        QSet<QString> ids;
        collectRobotAssets(state, ids);
        QJsonObject used;
        for (const auto &id : ids)
            if (assets.contains(id)) used.insert(id, assets.value(id));
        if (!used.isEmpty()) state["robotAssets"] = used;
    }
    if (!projectDirectory.isEmpty())
        state = projectReferences(state, QDir(projectDirectory), true).toObject();
    return state;
}

QJsonObject Simulation3DPage::projectStateForSave(const QString &projectDirectory,
                                                  QMap<QString, QString> &importedPrograms) const {
    importedPrograms.clear();
    if (!m_importedPrograms.isValid()) return projectState(projectDirectory);
    const ImportedPrograms imports{QDir(QFileInfo(m_importedPrograms.path()).canonicalFilePath()), importedPrograms};
    return projectReferences(projectState(), QDir(projectDirectory), true, false, &imports).toObject();
}

QString Simulation3DPage::activeController() const {
    const auto options = m_projectState.value("options").toObject();
    if (options.value("activeRobotId").toString().isEmpty()) return {};
    return options.value("controller").toString();
}

void Simulation3DPage::setProjectState(const QJsonObject &state, const QString &projectDirectory) {
    if (m_formaId) { m_formaId = 0; m_formaPending = {}; emit formaFinished(false, tr("Проект изменился.")); }
    m_projectDirectory = projectDirectory;
    m_projectState = projectDirectory.isEmpty() ? state :
        projectReferences(state, QDir(projectDirectory), false).toObject();
    m_projectLoadPending = true;
    cancelProgramAssignment();
    m_pendingCells.clear();
    m_robotOffer = {};
    m_editorPortsRequest = {};
    m_editorPortsOwner.clear();
    deliverPending();
}

void Simulation3DPage::receiveProjectState(const QJsonObject &value) {
    if (m_projectLoadPending) return;
    auto state = value;
    state.remove("robotLibrary");
    if (m_projectLoadId != 0) {
        m_restoredProjectState = state;
        return;
    }
    if (state == m_projectState) return;
    m_projectState = state;
    if (m_frontendReady) emit projectStateChanged();
}

QString Simulation3DPage::boundRobotName(const QString &path) const {
    const auto participants = m_projectState.value("options").toObject().value("participants").toArray();
    for (const auto slot : participants) {
        const auto robot = slot.toObject();
        const auto binding = robot.value("program").toObject();
        const auto assigned = binding.value("reference").toObject().value("path").toString();
        if (binding.value("assigned").toBool() && !assigned.isEmpty() && QFileInfo(assigned) == QFileInfo(path)) {
            const auto name = robot.value("name").toString();
            const auto id = robot.value("id").toString();
            const auto prefix = QStringLiteral("robot-");
            if (id.startsWith(prefix)) {
                bool numeric = false;
                const int number = id.mid(prefix.size()).toInt(&numeric);
                if (numeric && number > 0 && name == QStringLiteral("Робот %1").arg(number))
                    return Localization::text("Робот %1").arg(number);
            }
            return name;
        }
    }
    return {};
}

QString Simulation3DPage::boundRobotId(const QString &path, const QString &preferred) const {
    if (path.isEmpty()) return {};
    const auto options = m_projectState.value("options").toObject();
    if (options.value("aqua").toObject().value("active").toBool() != m_waterOnly) return {};
    const auto active = options.value("activeRobotId").toString();
    QStringList matches;
    for (const auto &value : options.value("participants").toArray()) {
        const auto slot = value.toObject();
        const auto program = slot.value("program").toObject();
        const auto reference = program.value("reference").toObject().value("path").toString();
        const auto id = slot.value("id").toString();
        if (id.isEmpty() || reference.isEmpty() || !program.value("assigned").toBool() ||
            QFileInfo(reference) != QFileInfo(path)) continue;
        if (id == preferred) return id;
        matches.append(id);
    }
    if (matches.contains(active)) return active;
    return matches.size() == 1 ? matches.first() : QString();
}

QJsonObject Simulation3DPage::portsRobotConfiguration(const QString &robotId) const {
    if (robotId.isEmpty()) return {};
    const auto scene = m_projectState.value("options").toObject();
    if (scene.value("aqua").toObject().value("active").toBool() != m_waterOnly) return {};
    for (const auto &value : scene.value("participants").toArray()) {
        const auto slot = value.toObject();
        if (slot.value("id").toString() != robotId) continue;
        const auto options = slot.value("options").toObject();
        const auto controller = options.value("controller").toString(
            scene.value("activeRobotId") == robotId ? scene.value("controller").toString() : QString());
        if (controller.isEmpty() || controller == "UNO") return {};
        const bool zm = ZMRobotData::supportedController(controller);
        const bool vex=VexIQ::isController(controller);
        const auto ports = options.value("ports").toArray();
        const auto reversed = options.value("reversed").toArray();
        const auto models = options.value("motorModels").toArray();
        QJsonObject robot{{"controller", controller}, {"platform", vex ? "vex" : zm ? "zmrobo" : "ev3"},
                          {"name", slot.value("name")}, {"simulation3D", true}, {"aqua3D", m_waterOnly}};
        if (options.value("drive") == "car" || options.value("geometry").toObject().value("kind") == "car")
            robot["drive"] = QJsonObject{{"type", "car"}};
        auto types = options.value("nativeMotorTypes").toObject();
        auto motorReverse = options.value("nativeMotorReverse").toObject();
        auto vexReversed = options.value("vexMotorReverse").toObject();
        if (m_waterOnly && !options.value("nativePortSetup").toBool()) {
            for (int port = 0; port < 4; ++port) types[ZMRobotData::portName(port)] = "large";
        }
        for (int i = 0; i < ports.size(); ++i) {
            const auto port = ports.at(i).toInt();
            const auto key = port > 0 ? ZMRobotData::portName(port - 1) : QString();
            if (i < 2) {
                robot[i == 0 ? "leftPort" : "rightPort"] = key;
                robot[i == 0 ? "reverseLeft" : "reverseRight"] = reversed.at(i).toBool();
                if (vex) {
                    if (port > 0) robot[i == 0 ? "vexLeftPort" : "vexRightPort"] = port;
                    robot[i == 0 ? "vexLeftPorts" : "vexRightPorts"] = port > 0 ? QJsonArray{port} : QJsonArray{};
                }
            }
            if (port <= 0) continue;
            if (!types.contains(key)) types[key] = models.at(i).toString().contains("medium") ? "medium" : "large";
            motorReverse[key] = reversed.at(i).toBool();
            if (vex) vexReversed[QString::number(ports.at(i).toInt())]=reversed.at(i).toBool(i==1);
        }
        if (vex) {
            const auto profile=options.value("profile").toString();
            const auto joints=options.value("jointPorts").toObject();
            const auto grip = joints.value("left-jaw").toInt(joints.value("right-jaw").toInt(4));
            const auto lift = joints.value("lift").toInt(10);
            const auto ensureMotor = [&](int port) {
                const auto key = ZMRobotData::portName(port - 1);
                if (!types.contains(key)) types[key] = "large";
            };
            QJsonObject mechanisms;
            if (profile == "vex-grip" || profile == "vex-lift") {
                ensureMotor(grip);
                mechanisms["grip"] = grip;
            }
            if (profile == "vex-lift") {
                ensureMotor(lift);
                mechanisms["lift"] = lift;
            }
            if (!mechanisms.isEmpty()) robot["vexMechanismPorts"] = mechanisms;
            robot["vexMotorReverse"]=vexReversed;
            for (const auto *key : {"vexMotorGroups","motorNames","sensorNames","vexInertialDirection"})
                if (options.contains(key)) robot[key]=options.value(key);
        }
        robot["motorTypes"] = types;
        robot["motorReverse"] = motorReverse;
        if (ports.size() > 2) {
            robot["driveMotorPorts"] = ports;
            robot["driveMotorReverse"] = reversed;
        }
        QJsonArray sensors;
        const auto devices = options.value("devices").toObject();
        for (auto item = devices.constBegin(); item != devices.constEnd(); ++item) {
            const auto device = item.value().toObject();
            auto type = device.value("kind").toString();
            if (type == "camera") type = "ai_camera";
            if (!zm) {
                if (type == "sonar") type = controller == "NXT" ? "nxt_ultrasonic" : "ultrasonic";
                if (type == "light") type = "nxt_light";
                if (type == "touch" && controller == "NXT") type = "nxt_touch";
                if (type == "color" && controller == "NXT") type = "nxt_color";
                if (type == "irSeeker") type = "irseeker";
            }
            const double height = device.value("height").toDouble(0.01) * 1000;
            QJsonObject sensor{{"port", item.key().toInt()}, {"type", type}, {"x", device.value("x").toDouble(0.1) * 1000},
                               {"y", device.value("z").toDouble() * 1000}, {"height", height},
                               {"angle", device.value("angle").toDouble()}, {"mode", device.value("mode")},
                               {"heightModules", qBound(1, qRound(height / (zm ? 10 : 8)), 5)},
                               {"direction", device.value("direction") == "down" ? "down" : "forward"}};
            sensor["scenePort"] = item.key().toInt();
            if (device.contains("cameraModel")) sensor["cameraModel"] = device.value("cameraModel");
            if (vex) {
                const auto vexDevice=device.value("vexDevice").toString(
                    type=="ai_camera" ? "vision" : VexIQ::sensorDevice(sensor));
                sensor["vexDevice"]=vexDevice;
                const auto type=VexIQ::hardware(vexDevice).value("sensor").toString();
                if (!type.isEmpty()) sensor["type"]=type;
                const auto alias=robot.value("sensorNames").toObject().value(item.key());
                if (alias.isString()) sensor["name"]=alias;
            }
            if (device.contains("settings")) sensor["settings"] = device.value("settings");
            sensors.append(sensor);
        }
        robot["sensors"] = sensors;
        robot = ProgramDevices::apply(robot, options.value("pendingPortDevices").toObject());
        if (m_waterOnly && controller == "EV3") {
            auto connected = robot.value("motorTypes").toObject();
            for (const auto &port : {"A", "B", "C", "D"}) {
                const auto type = connected.value(port).toString();
                if (type.isEmpty() || type == "none") {
                    const bool drive = robot.value("leftPort") == port || robot.value("rightPort") == port;
                    connected[port] = drive ? "large" : "medium";
                }
            }
            robot["motorTypes"] = connected;
        }
        return robot;
    }
    return {};
}

bool Simulation3DPage::applyRobotDevices(const QString &robotId, const QString &path,
                                         const QJsonObject &configuration, QWidget *owner) {
    if (robotId.isEmpty()) return false;
    if (!m_frontendReady || m_projectLoadPending || m_projectLoadId != 0) {
        auto scene = m_projectState.value("options").toObject();
        auto participants = scene.value("participants").toArray();
        for (int i = 0; i < participants.size(); ++i) {
            auto slot = participants.at(i).toObject();
            if (slot.value("id") != robotId || (!path.isEmpty() && boundRobotId(path, robotId) != robotId)) continue;
            auto options = slot.value("options").toObject();
            options["pendingPortDevices"] = ProgramDevices::extract(configuration);
            slot["options"] = options;
            participants.replace(i, slot);
            scene["participants"] = participants;
            m_projectState["options"] = scene;
            emit projectStateChanged();
            return true;
        }
        return false;
    }
    const int request = ++m_editorPortsSequence;
    QString error = tr("Модель не ответила. Открой 3D-полигон и повтори.");
    QEventLoop reply;
    bool received = false;
    connect(this, &Simulation3DPage::robotDevicesApplied, &reply,
            [&](int id, const QString &message) {
        if (id != request) return;
        error = message;
        received = true;
        reply.quit();
    });
    QTimer::singleShot(5000, &reply, &QEventLoop::quit);
    m_view->send({{"type", "scene"}, {"message", QJsonObject{{"kind", "desktopApplyRobotDevices"},
                  {"requestId", request}, {"robotId", robotId}, {"path", path}, {"water", m_waterOnly},
                  {"configuration", ProgramDevices::extract(configuration)}}}});
    if (!received) reply.exec(QEventLoop::ExcludeUserInputEvents);
    if (!error.isEmpty()) QMessageBox::information(owner, tr("Устройства и порты"), error);
    return error.isEmpty();
}

QMap<QString, QJsonObject> Simulation3DPage::linkedProgramCells() const {
    QMap<QString, QJsonObject> cells;
    const auto options = m_projectState.value("options").toObject();
    for (const auto &robots : {options.value("participants").toArray(),
                              options.value("landParticipants").toArray(),
                              options.value("aqua").toObject().value("slots").toArray()}) {
        for (const auto &entry : robots) {
            const auto robot = entry.toObject();
            const auto program = robot.value("program").toObject();
            const auto path = program.value("reference").toObject().value("path").toString();
            if (!program.value("assigned").toBool() || path.isEmpty()) continue;
            const auto suffix = QFileInfo(path).suffix().toLower();
            const auto controller = robot.value("options").toObject().value("controller").toString();
            const bool zmDiagram = QStringList{"rmdiagram", "c", "cpp", "cc", "cxx"}.contains(suffix) && QStringList{"E6", "M6", "E7"}.contains(controller);
            if ((suffix == "py" || suffix == "zmblocks" || zmDiagram) && cells.value(path).isEmpty())
                cells[path] = robot.value("cells").toObject();
        }
    }
    return cells;
}

void Simulation3DPage::setProgramCells(const QString &path, const QJsonObject &cells) {
    auto options = m_projectState.value("options").toObject();
    auto aqua = options.value("aqua").toObject();
    bool changed = false;
    const auto updated = [&](QJsonArray robots) {
        for (int i = 0; i < robots.size(); ++i) {
            auto robot = robots.at(i).toObject();
            const auto program = robot.value("program").toObject();
            const auto reference = program.value("reference").toObject().value("path").toString();
            if (!program.value("assigned").toBool() || reference.isEmpty() || QFileInfo(reference) != QFileInfo(path))
                continue;
            if (robot.value("cells").toObject() == cells) continue;
            robot["cells"] = cells;
            robots[i] = robot;
            changed = true;
        }
        return robots;
    };
    if (options.contains("participants")) options["participants"] = updated(options.value("participants").toArray());
    if (options.contains("landParticipants"))
        options["landParticipants"] = updated(options.value("landParticipants").toArray());
    if (aqua.contains("slots")) {
        aqua["slots"] = updated(aqua.value("slots").toArray());
        options["aqua"] = aqua;
    }
    if (!changed) return;
    m_projectState["options"] = options;
    m_pendingCells[path] = cells;
    deliverPending();
}

void Simulation3DPage::assignProgramFromEditor(const QString &path, const QString &controller) {
    if (!QFileInfo(path).isFile() || controller.isEmpty() || !boundRobotName(path).isEmpty()) return;
    cancelProgramAssignment();
    const QFileInfo program(path);
    m_programRequest = {{"kind", "desktopCompatibleRobots"}, {"requestId", ++m_projectSequence},
                        {"path", program.absoluteFilePath()}, {"controller", controller}, {"name", program.fileName()},
                        {"deviceConfiguration", ProgramDevices::readFile(program.absoluteFilePath())}};
    m_programSelectionPending = true;
    deliverPending();
}

void Simulation3DPage::focusProgram(const QString &path, const QString &controller) {
    if (path.isEmpty()) return;
    m_robotOffer = {{"kind", "desktopFocusProgram"}, {"path", QFileInfo(path).absoluteFilePath()},
                    {"controller", controller}};
    deliverPending();
}

void Simulation3DPage::chooseProgramRobot(const QJsonObject &data) {
    if (!isVisible() || m_programRequest.value("kind").toString() != "desktopCompatibleRobots" ||
        data.value("requestId") != m_programRequest.value("requestId")) return;
    const auto request = m_programRequest;
    const auto controller = request.value("controller").toString();
    if (data.value("busy").toBool()) {
        m_programRequest = {};
        QMessageBox::information(this, tr("Передать в 3D"), tr("Останови 3D-модель перед назначением программы."));
        return;
    }
    const auto robots = data.value("robots").toArray();
    QStringList choices, ids;
    for (const auto value : robots) {
        const auto robot = value.toObject();
        if (robot.value("assigned").toBool()) continue;
        choices.append(robot.value("name").toString());
        ids.append(robot.value("id").toString());
    }
    if (!m_waterOnly && InstalledComponents::available(InstalledComponents::Component::RoboForma)) {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Передать в 3D"));
        auto *layout = new QVBoxLayout(&dialog);
        layout->addWidget(new QLabel(choices.isEmpty() ? tr("На поле нет свободного робота с контроллером %1.").arg(controller)
                                                        : tr("Выбери робота"), &dialog));
        auto *combo = new QComboBox(&dialog);
        combo->addItems(choices);
        if (!choices.isEmpty()) layout->addWidget(combo); else combo->hide();
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        auto action = [&](const char *name,int id) {
            auto *b = buttons->addButton(Localization::text(name), QDialogButtonBox::ActionRole);
            connect(b,&QPushButton::clicked,&dialog,[&dialog,id]{ dialog.done(id); });
        };
        if (!choices.isEmpty()) action("Выбрать", 1);
        action("Добавить робота", 2);
        action("Создать робота", 3);
        action("Мои роботы", 4);
        const int result = dialog.exec();
        if (m_programRequest != request) return;
        if (!result || !isVisible() || m_projectLoadPending || m_projectLoadId) { m_programRequest = {}; return; }
        if (result >= 3) {
            m_programRequest = {};
            emit formaRequested({{"program", request}, {"controller", controller}, {"library", result == 4}});
            return;
        }
        m_programRequest["kind"] = result == 1 ? "desktopAssignProgram" : "desktopOfferMatchingRobot";
        if (result == 1) m_programRequest["robotId"] = ids.value(combo->currentIndex());
        m_view->send({{"type", "scene"}, {"message", m_programRequest}});
        return;
    }
    if (choices.isEmpty()) {
        if (!robots.isEmpty()) {
            m_programRequest = {};
            QMessageBox::information(this, tr("Передать в 3D"),
                tr("У подходящих роботов уже есть программы. Для замены выбери робота на поле и нажми «Открыть программу»."));
            return;
        }
        QMessageBox dialog(QMessageBox::Information, tr("Передать в 3D"),
                           tr("На поле нет робота с контроллером %1.").arg(controller), QMessageBox::Cancel, this);
        auto *add = dialog.addButton(tr("Добавить робота"), QMessageBox::AcceptRole);
        dialog.exec();
        if (m_programRequest != request) return;
        if (dialog.clickedButton() != add || !isVisible() || m_projectLoadId != 0 || m_projectLoadPending) {
            m_programRequest = {};
            return;
        }
        m_programRequest["kind"] = "desktopOfferMatchingRobot";
        m_view->send({{"type", "scene"}, {"message", m_programRequest}});
        return;
    }
    bool accepted = false;
    const auto selected = QInputDialog::getItem(this, tr("Передать в 3D"), tr("Выбери робота"),
                                               choices, 0, false, &accepted);
    if (m_programRequest != request) return;
    if (!accepted || !choices.contains(selected)) {
        m_programRequest = {};
        return;
    }
    m_programRequest["kind"] = "desktopAssignProgram";
    m_programRequest["robotId"] = ids.value(choices.indexOf(selected));
    m_view->send({{"type", "scene"}, {"message", m_programRequest}});
}

void Simulation3DPage::cancelProgramAssignment() {
    m_programSelectionPending = false;
    const auto request = std::exchange(m_programRequest, {});
    if (request.value("kind").toString() == "desktopOfferMatchingRobot")
        m_view->send({{"type", "scene"}, {"message", QJsonObject{{"kind", "desktopCancelProgramOffer"},
                      {"requestId", request.value("requestId")}}}});
}

void Simulation3DPage::offerRobot(const QString &controller, const QString &chassis) {
    m_robotOffer = {{"kind", "offerRobot"}, {"controller", controller}, {"chassis", chassis}};
    deliverPending();
}

void Simulation3DPage::attachArduinoSketch(const QString &reference, const QJsonObject &pins) {
    m_robotOffer = QJsonObject{{"kind", "attachArduinoSketch"}, {"reference", reference}, {"pins", pins}};
    deliverPending();
}

void Simulation3DPage::editProgramPorts(const QString &path, const QString &controller, const QString &robotId,
                                       const QJsonValue &water, QWidget *owner, BlocksEditor *diagram, CodeEditor *code) {
    if (!m_frontendReady) {
        QMessageBox::information(owner, tr("Устройства и порты"), tr("Открой 3D-модель и дождись загрузки полигона."));
        return;
    }
    m_editorPortsOwner = owner;
    m_editorPortsDiagram = diagram;
    m_editorPortsCode = code;
    m_editorPortsRequest = {{"kind", "requestEditorPorts"}, {"requestId", ++m_editorPortsSequence},
                            {"path", path}, {"controller", controller}, {"robotId", robotId}, {"water", water}};
    m_view->send({{"type", "scene"}, {"message", m_editorPortsRequest}});
}

void Simulation3DPage::receiveEditorPorts(const QJsonObject &data) {
    if (!m_editorPortsOwner || !m_editorPortsOwner->isVisible() ||
        data.value("requestId") != m_editorPortsRequest.value("requestId")) return;
    const auto owner = m_editorPortsOwner;
    const auto request = m_editorPortsRequest;
    const QPointer<CodeEditor> code = m_editorPortsCode;
    const auto controller = request.value("controller").toString();
    auto profile = code ? code->property("robot3DConfig").toJsonObject() : QJsonObject();
    profile["controller"] = controller;
    if (ZMRobotData::supportedController(controller)) profile["platform"] = "zmrobo";
    const auto applyCodeNames = [&](const QJsonObject &names) {
        if (!code) return;
        const auto update = ProgramPortNames::prepare(code, profile, names);
        if (update.error.isEmpty()) ProgramPortNames::apply(code, update, names);
        else QMessageBox::warning(owner, tr("Имена портов"), update.error);
    };
    const auto error = data.value("error").toString();
    if (!error.isEmpty()) {
        m_editorPortsRequest = {};
        QMessageBox::information(owner, tr("Устройства и порты"), error);
        return;
    }
    if (data.value("kind") == "editorPortsSaved") {
        m_editorPortsRequest = {};
        if (m_editorPortsDiagram && request.value("programPortNames").isObject())
            m_editorPortsDiagram->setProgramPortNames(request.value("programPortNames").toObject());
        if (code && request.value("programPortNames").isObject())
            applyCodeNames(request.value("programPortNames").toObject());
        const auto pins = data.value("pins").toObject();
        if (!pins.isEmpty()) emit editorPinsChanged(request.value("path").toString(), request.value("robotId").toString(), pins);
        return;
    }

    const QPointer<BlocksEditor> diagram = m_editorPortsDiagram;
    const bool aliases = diagram || code;
    QDialog dialog(owner);
    dialog.setObjectName("sceneProgramPortsDialog");
    dialog.setWindowTitle(tr("Устройства и порты · %1").arg(data.value("title").toString()));
    dialog.resize(aliases ? 660 : 510, aliases ? 540 : 380);
    auto *layout = new QVBoxLayout(&dialog);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto *body = new QWidget(scroll);
    auto *form = new QFormLayout(body);
    QMap<QString, QComboBox *> fields;
    QList<QPair<QString, QComboBox *>> pinRows;
    QJsonObject originalValues;
    const auto rows = data.value("rows").toArray();
    for (const auto &value : rows) {
        const auto row = value.toObject();
        const auto caption = row.value("label").toString();
        const auto choices = row.value("choices").toArray();
        if (choices.isEmpty()) {
            form->addRow(caption, new QLabel(row.value("display").toString(), body));
            continue;
        }
        auto *select = new QComboBox(body);
        for (const auto &choice : choices) {
            const auto option = choice.toObject();
            select->addItem(option.value("label").toString(), option.value("id").toString());
        }
        select->setCurrentIndex(select->findData(row.value("value").toString()));
        const auto key = row.value("key").toString();
        originalValues[key] = row.value("value");
        fields.insert(key, select);
        if (controller == "UNO") pinRows.append({caption, select});
        form->addRow(caption, select);
    }
    if (fields.isEmpty()) {
        auto *hint = new QLabel(rows.isEmpty() ? tr("В модели нет подключённых устройств.") :
                                tr("Подключения заданы конструкцией этой сборки."), body);
        hint->setWordWrap(true);
        form->addRow(hint);
    }
    QMap<QString, QLineEdit *> motorNames, sensorNames;
    if (aliases) {
        const auto names = code ? ProgramPortNames::read(code, profile) : diagram->project().value("portNames").toObject();
        const bool zm = ZMRobotData::supportedController(controller);
        const bool spike = controller == "SPIKE";
        auto *group = new QGroupBox(diagram ? tr("Имена в блок-схеме") : tr("Имена в программе"), body);
        auto *grid = new QGridLayout(group);
        const auto addAliases = [&](const QString &kind, int count, int column, auto portKey,
                                    QMap<QString, QLineEdit *> &controls) {
            const auto previous = names.value(kind).toObject();
            for (int i = 0; i < count; ++i) {
                const auto key = portKey(i);
                const bool motor = kind == "motorNames";
                const auto label = zm ? QString(motor ? "M%1" : "P%1").arg(i + 1)
                    : motor || spike ? ZMRobotData::portName(i) : QStringLiteral("S%1").arg(i + 1);
                auto *field = new QLineEdit(previous.value(key).toString(), group);
                field->setObjectName(QString(kind == "motorNames" ? "motorName" : "sensorName") + key);
                field->setAccessibleName(label);
                field->setPlaceholderText(tr("Необязательно"));
                grid->addWidget(new QLabel(label, group), i, column);
                grid->addWidget(field, i, column + 1);
                controls[key] = field;
            }
        };
        const int motors = zm ? ZMRobotData::motorCount(profile) : spike ? 0 : controller == "NXT" ? 3 : 4;
        const int sensors = zm ? ZMRobotData::sensorCount(profile) : spike ? 6 : 4;
        addAliases("motorNames", motors, 0, ZMRobotData::portName, motorNames);
        addAliases("sensorNames", sensors, 2,
                   [](int i) { return QString::number(i + 1); }, sensorNames);
        form->addRow(group);
    }
    const auto readNames = [&] {
        const auto read = [](const QMap<QString, QLineEdit *> &fields) {
            QJsonObject names;
            for (auto it = fields.cbegin(); it != fields.cend(); ++it) names[it.key()] = it.value()->text().trimmed();
            return names;
        };
        return QJsonObject{{"motorNames", read(motorNames)}, {"sensorNames", read(sensorNames)}};
    };
    const auto originalNames = readNames();
    scroll->setWidget(body);
    if (!pinRows.isEmpty()) {
        auto *tabs = new QTabWidget(&dialog);
        auto *map = new PortMapWidget(tabs);
        tabs->addTab(map, Localization::text("Подключения"));
        tabs->addTab(scroll, Localization::text("Сигналы устройств"));
        layout->addWidget(tabs, 1);
        const auto load = [map, pinRows] { map->loadPins(pinRows); };
        connect(tabs, &QTabWidget::currentChanged, &dialog, [load](int index) { if (index == 0) load(); });
        load();
    } else {
        layout->addWidget(scroll, 1);
    }
    auto *status = new QLabel(&dialog);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(fields.isEmpty() && !aliases ? QDialogButtonBox::Close :
                                          QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    if (auto *apply = buttons->button(QDialogButtonBox::Ok)) apply->setText(tr("Применить"));
    if (auto *cancel = buttons->button(QDialogButtonBox::Cancel)) cancel->setText(tr("Отмена"));
    if (auto *close = buttons->button(QDialogButtonBox::Close)) close->setText(tr("Закрыть"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (code) {
            const auto names = readNames();
            if (names != originalNames) {
                const auto error = ProgramPortNames::prepare(code, profile, names).error;
                if (!error.isEmpty()) { status->setText(error); return; }
            }
        }
        if (diagram) {
            const auto names = readNames();
            for (const auto &group : names)
                for (const auto &name : group.toObject())
                    if (name.toString().contains(',')) {
                        status->setText(tr("Для блоков укажи одно имя на порт."));
                        return;
                    }
            auto profile = names;
            profile["controller"] = controller;
            profile["platform"] = "zmrobo";
            const auto error = PythonPortDeclarations::validatePortNames(profile);
            if (!error.isEmpty()) {
                status->setText(error);
                return;
            }
        }
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        if (m_editorPortsRequest == request) m_editorPortsRequest = {};
        return;
    }
    if (m_editorPortsRequest != request || !owner) return;
    QJsonObject values;
    for (auto it = fields.cbegin(); it != fields.cend(); ++it)
        values[it.key()] = it.value()->currentData().toString();
    const auto names = readNames();
    const bool namesChanged = aliases && names != originalNames;
    if (values == originalValues) {
        m_editorPortsRequest = {};
        if (namesChanged && diagram) diagram->setProgramPortNames(names);
        if (namesChanged && code) applyCodeNames(names);
        return;
    }
    if (namesChanged) m_editorPortsRequest["programPortNames"] = names;
    auto update = request;
    update["kind"] = "updateEditorPorts";
    update["revision"] = data.value("revision");
    update["values"] = values;
    m_view->send({{"type", "scene"}, {"message", update}});
}

void Simulation3DPage::deliverPending() {
    if (!m_frontendReady || !isVisible() || m_projectLoadId != 0) return;
    if (m_projectLoadPending) {
        m_projectLoadPending = false;
        m_projectLoadId = ++m_projectSequence;
        m_restoredProjectState = {};
        m_view->send({{"type", "scene"}, {"message", QJsonObject{{"kind", "desktopLoadProject"},
                      {"state", projectState()}, {"waterOnly", m_waterOnly}, {"requestId", m_projectLoadId}}}});
        return;
    }
    if (m_formaId && !m_formaPending.isEmpty() && !m_formaPending.contains("requestId")) {
        m_formaPending["requestId"] = m_formaId;
        m_view->send({{"type", "scene"}, {"message", m_formaPending}});
    }
    const auto pendingCells = std::exchange(m_pendingCells, {});
    for (auto it = pendingCells.cbegin(); it != pendingCells.cend(); ++it)
        m_view->send({{"type", "scene"}, {"message", QJsonObject{{"kind", "desktopProgramCells"},
                        {"path", it.key()}, {"cells", it.value()}}}});
    if (m_programSelectionPending) {
        m_programSelectionPending = false;
        m_view->send({{"type", "scene"}, {"message", m_programRequest}});
    }
    if (!m_robotOffer.isEmpty()) {
        m_view->send({{"type", "scene"}, {"message", m_robotOffer}});
        m_robotOffer = {};
    }
}

void Simulation3DPage::applyForma(const QJsonObject &model) {
    if (m_formaId || m_waterOnly) { emit formaFinished(false, tr("Останови 3D-модель.")); return; }
    m_formaPending = model;
    m_formaPending["kind"] = "desktopFormaApply";
    const auto request = m_formaId = ++m_projectSequence;
    QTimer::singleShot(90000, this, [this,request] {
        if (m_formaId != request) return;
        m_formaId = 0;
        m_formaPending = {};
        emit formaFinished(false, tr("Нет ответа от 3D-модели."));
    });
    deliverPending();
}

void Simulation3DPage::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (m_host->state() == QProcess::NotRunning) startHost();
    else { send({{"type", "visibility"}, {"visible", true}}); deliverPending(); }
}

void Simulation3DPage::hideEvent(QHideEvent *event) {
    QWidget::hideEvent(event);
    cancelEv3Build();
    cancelProgramAssignment();
    send({{"type", "visibility"}, {"visible", false}});
    if (m_fullscreen) {
        m_fullscreen = false;
        emit fullscreenRequested(false);
        m_view->send({{"type", "scene"}, {"message", QJsonObject{{"kind", "fullscreenStatus"}, {"enabled", false}}}});
    }
}

void Simulation3DPage::startHost() {
    m_frontendReady = false;
    m_projectLoadId = 0;
    m_restoredProjectState = {};
    const QDir runtime(QDir(ApplicationPaths::dataDirectory()).filePath("runtime/zmrobo3d"));
    const auto node = ApplicationPaths::nodeExecutable(runtime);
    const auto script = runtime.filePath("desktop-host.cjs");
    if (node.isEmpty() || !QFileInfo::exists(node) || !QFileInfo::exists(script) ||
        !QFileInfo::exists(QDir(m_media).filePath("index.html"))) {
        showFailure(tr("Не найдены файлы 3D-модели. Проверь, что обновление распаковано целиком."));
        return;
    }
    const auto storage = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                             .filePath("simulator3d");
    m_output.clear();
    m_view->hide();
    m_status->setText(tr("Подготовка 3D-модели…"));
    m_status->show();
    auto environment = PythonRunner::environment();
    environment.remove("NODE_OPTIONS");
    environment.remove("NODE_PATH");
    ApplicationPaths::useBundledAvrHelper(environment);
    m_host->setProcessEnvironment(environment);
    m_host->start(node, {script, m_media, storage, PythonRunner::executable(), m_importedPrograms.path()});
}

void Simulation3DPage::send(const QJsonObject &message) {
    if (m_host->state() != QProcess::Running) return;
    auto bytes = QJsonDocument(message).toJson(QJsonDocument::Compact);
    if (bytes.size() <= messageLimit) m_host->write(bytes + '\n');
}

void Simulation3DPage::readHost() {
    m_output += m_host->readAllStandardOutput();
    while (true) {
        const auto end = m_output.indexOf('\n');
        if (end < 0) break;
        const auto message = end <= messageLimit ? QJsonDocument::fromJson(m_output.left(end)).object() : QJsonObject{};
        m_output.remove(0, end + 1);
        const auto type = message.value("type").toString();
        if (type == "ready") {
            m_status->hide();
            m_view->show();
            m_view->load(QUrl::fromLocalFile(QDir(m_media).filePath("index.html")));
            if (!isVisible()) send({{"type", "visibility"}, {"visible", false}});
        } else if (type == "fatal") {
            showFailure(message.value("text").toString());
        } else if (type == "request") {
            QTimer::singleShot(0, this, [this, message] { handleRequest(message); });
        } else if (type == "boot") {
            const auto saved = message.value("state").toObject();
            auto boot = message;
            using InstalledComponents::Component;
            QJsonObject components{
                {"lego", InstalledComponents::available(Component::Lego)},
                {"zmrobo", InstalledComponents::available(Component::Zmrobo)},
                {"arduino", InstalledComponents::available(Component::Uno)},
                {"aquarobots", InstalledComponents::available(Component::Aquarobots)}};
            for (const auto *controller : {"EV3", "NXT", "SPIKE", "E6", "M6", "E7", "UNO", "IQ1", "IQ2"}) {
                const auto id = QString::fromLatin1(controller);
                components[id.toLower()] = InstalledComponents::available(InstalledComponents::forController(id));
            }
            components["roboforma"] = InstalledComponents::available(Component::RoboForma);
            QJsonObject state{{"desktopProject", projectState()}, {"desktopLibrary", saved},
                              {"desktopComponents", components}, {"desktopWaterOnly", m_waterOnly}};
            boot["state"] = state;
            // A large imported robot may be present in both the scene and the library.
            // Deliver them separately if their combined size exceeds the bridge limit.
            m_projectLoadPending = QJsonDocument(boot).toJson(QJsonDocument::Compact).size() > messageLimit;
            if (m_projectLoadPending) {
                state["desktopProject"] = QJsonObject{};
                boot["state"] = state;
            }
            m_view->send(boot);
        } else if (type == "asset" || type == "scene") {
            auto payload=message.value("message").toObject();
            if(type=="scene" && payload["kind"]=="error" && payload["native"].isObject()){
                const auto report=payload.take("native").toObject();
                const auto path=report["path"].toString();
                const auto id=boundRobotId(path,payload["robotId"].toString());
                QPointer<CodeEditor> code;
                for(auto *item:window()->findChildren<CodeEditor*>())
                    if(item->property("path").toString()==path){code=item;break;}
                std::function<void(int,QString)> jump;
                if(code || !id.isEmpty())jump=[this,path,id](int n,const QString &reason){
                    const auto board=portsRobotConfiguration(id)["controller"].toString("E6");
                    emit openEditorRequested(path,board,id);
                    for(auto *item:window()->findChildren<CodeEditor*>()){
                        if(item->property("path").toString()!=path)continue;
                        item->setDiagnostic(n,reason);
                        item->goToLine(n);
                        break;
                    }
                };
                payload["text"]=NativeReport::show(this,report,jump,code?code->toPlainText():QString());
                auto updated=message;
                updated["message"]=payload;
                m_view->send(updated);
            } else m_view->send(message);
        }
    }
    if (m_output.size() > messageLimit) m_host->kill();
}

void Simulation3DPage::respond(const QJsonValue &id, const QJsonValue &result) {
    send({{"type", "response"}, {"id", id}, {"result", result}});
}

void Simulation3DPage::buildEv3ForScene(const QJsonValue &id, const QJsonObject &data) {
    const QFileInfo source(data.value("path").toString());
    if (!isVisible() || m_ev3Builder->busy()) {
        respond(id, QJsonObject{{"error", tr("Сборка уже выполняется или 3D-модель закрыта.")}});
        return;
    }
    if (data.value("water").toBool() != m_waterOnly) {
        respond(id, QJsonObject{{"error", tr("Программа назначена роботу в другом разделе 3D-модели.")}});
        return;
    }
    const auto targetController = data.value("controller").toString("EV3");
    if (VexIQ::isController(targetController)) {
        const auto suffix = source.suffix().toLower();
        const bool visual = suffix == "rmdiagram" || suffix == "zmblocks";
        QJsonValue buffer = data.value("code");
        if (m_waterOnly || !InstalledComponents::availableIn3D(targetController, false) ||
            !source.isAbsolute() || !source.isFile() || source.size() > (visual ? 2 * 1024 * 1024 : 400000) ||
            (!visual && !QStringList{"cpp", "cc", "cxx"}.contains(suffix))) {
            respond(id, QJsonObject{{"error", tr("Открой программу VEX IQ для сухопутной модели.")}});
            return;
        }
        if (visual && buffer.toString().trimmed().isEmpty()) {
            respond(id, QJsonObject{{"error", tr("В программе VEX IQ нет исполняемых блоков.")}});
            return;
        }
        if (!visual) emit editorBufferRequested(source.absoluteFilePath(), &buffer);
        if (!buffer.isString()) {
            QFile file(source.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly)) { respond(id, QJsonObject{{"error", file.errorString()}}); return; }
            buffer = QString::fromUtf8(file.read(400001));
        }
        auto text = buffer.toString();
        if (!visual) {
            auto robot = portsRobotConfiguration(boundRobotId(source.absoluteFilePath(), data.value("robotId").toString()));
            if (robot.value("controller") != targetController) {
                robot = ProgramDevices::apply(QJsonObject{{"controller", targetController}, {"platform", "vex"}},
                                              ProgramDevices::readText(text));
            }
            const auto update = VexIQ::synchronizeDeclarations(text, robot, false);
            if (!update.error.isEmpty()) { respond(id, QJsonObject{{"error", update.error}}); return; }
            text = update.text;
        }
        const auto code = VexIQ::simulatorSource(text);
        if (code.trimmed().isEmpty() || code.toUtf8().size() > 400000) {
            respond(id, QJsonObject{{"error", tr("Проверь размер программы VEX IQ.")}});
            return;
        }
        const auto directoryId = QCryptographicHash::hash(source.absoluteFilePath().toUtf8(), QCryptographicHash::Sha256).toHex().left(24);
        const auto directory = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                                   .filePath("simulator3d/vex-build/" + QString::fromLatin1(directoryId));
        m_ev3Builder->setRobotConfiguration({});
        m_ev3BuildId = id;
        m_ev3Source = source.absoluteFilePath();
        m_ev3BuildLog.clear();
        m_ev3Builder->build(m_ev3Source, directory, BuildManager::Desktop, code);
        return;
    }
    if (!InstalledComponents::availableIn3D("EV3", m_waterOnly)) {
        const auto component = m_waterOnly ? InstalledComponents::Component::Aquarobots : InstalledComponents::Component::Ev3;
        respond(id, QJsonObject{{"error", InstalledComponents::unavailableReason(component)}});
        return;
    }
    const auto suffix = source.suffix().toLower();
    const bool diagram = suffix == "rmdiagram", python = suffix == "py";
    if (!source.isAbsolute() || !source.isFile() || source.size() > (diagram ? 2 * 1024 * 1024 : 400000) ||
        (!diagram && !python && !QStringList{"cpp", "cc", "cxx"}.contains(suffix))) {
        respond(id, QJsonObject{{"error", tr("Открой локальную программу EV3 в формате C++, Python или блок-схемы.")}});
        return;
    }
    if (diagram && data.value("code").toString().trimmed().isEmpty()) {
        respond(id, QJsonObject{{"error", tr("Блок-схема EV3 не содержит исполняемой программы.")}});
        return;
    }
    const auto ports = data.value("ports").toArray();
    const auto types = data.value("motorTypes").toObject();
    QJsonArray motors;
    QSet<int> seen;
    bool validPorts = data.value("ports").isArray();
    for (const auto port : ports) {
        const auto p = port.toInt(-1);
        if (p == 0) continue;
        if (p < 1 || p > 4 || seen.contains(p)) {
            validPorts = false;
            break;
        }
        seen.insert(p);
    }
    if (!validPorts || (m_waterOnly && ports.size() != 2 && ports.size() != 4)) {
        respond(id, QJsonObject{{"error", tr("Проверь моторные порты EV3 (A–D).")}});
        return;
    }
    QJsonObject motorTypes;
    for (int p = 1; p <= 4; ++p) {
        const auto name = QString(QChar('A' + p - 1));
        const auto type = types.value(name).toString(seen.contains(p) ? "large" : "none");
        if (type != "large" && type != "medium" && type != "none") {
            respond(id, QJsonObject{{"error", tr("Проверь тип мотора EV3.")}});
            return;
        }
        motorTypes[name] = type;
        if (type != "none") motors.append(QJsonObject{{"port", name}, {"type", type}});
    }
    const auto devices = data.value("devices").toObject();
    const QMap<QString, QStringList> settings{{"sonar", {"ultrasonic", "distanceCm"}},
                                              {"gyro", {"gyro", "angle"}},
                                              {"color", {"color", m_waterOnly ? "color" : "reflected"}},
                                              {"touch", {"touch", "touch"}},
                                              {"ir", {"ir", "proximity"}},
                                              {"light", {"nxt_light", "reflected"}},
                                              {"compass", {"compass", "heading"}},
                                              {"irSeeker", {"irseeker", "dc"}}};
    QJsonArray sensors;
    if (data.value("sensors").isArray()) {
        QSet<int> used;
        for (const auto &item : data.value("sensors").toArray()) {
            auto sensor = item.toObject();
            const auto port = sensor.value("port").toInt();
            const auto type = sensor.value("type").toString();
            const auto kind = devices.value(QString::number(port)).toObject().value("kind").toString();
            if (port < 1 || port > 4 || used.contains(port) || type.isEmpty() || settings.value(kind).value(0) != type) {
                respond(id, QJsonObject{{"error", tr("Проверь подключение датчиков EV3 в 3D.")}});
                return;
            }
            used.insert(port);
            sensor["mode"] = SensorCatalog::normaliseMode(type, sensor.value("mode"));
            sensors.append(sensor);
        }
    } else {
        for (int p = 1; p <= 4; ++p) {
            const auto kind = devices.value(QString::number(p)).toObject().value("kind").toString();
            const auto device = settings.value(kind);
            if (!device.isEmpty()) sensors.append(QJsonObject{{"port", p}, {"type", device[0]}, {"mode", device[1]}});
        }
    }
    auto configuration = SensorCatalog::applyInitialModes(
        QJsonObject{{"controller", "EV3"}, {"motorDevices", motors}, {"motorTypes", motorTypes}, {"sensors", sensors}},
        data.value("initialSensorModes").toObject());
    const auto directoryId = QCryptographicHash::hash(source.absoluteFilePath().toUtf8() +
                                QJsonDocument(configuration).toJson(QJsonDocument::Compact),
                                QCryptographicHash::Sha256).toHex().left(24);
    const auto directory = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                               .filePath("simulator3d/ev3-build/" + QString::fromLatin1(directoryId));
    QJsonValue buffer = diagram ? data.value("code") : QJsonValue();
    if (!diagram) emit editorBufferRequested(source.absoluteFilePath(), &buffer);
    if (buffer.isString() && buffer.toString().toUtf8().size() > 400000) {
        respond(id, QJsonObject{{"error", tr("Программа EV3 превышает допустимый размер.")}});
        return;
    }
    if (python) {
        if (!buffer.isString()) {
            QFile input(source.absoluteFilePath());
            if (!input.open(QIODevice::ReadOnly)) {
                respond(id, QJsonObject{{"error", input.errorString()}});
                return;
            }
            buffer = QString::fromUtf8(input.read(256 * 1024 + 1));
        }
        const auto result = EV3PythonCompiler::compile(buffer.toString(), configuration,
            PythonRunner::executable(), EV3PythonCompiler::Target::Simulation);
        if (result.nativeSource.isEmpty()) {
            const auto details = result.line > 0
                ? Localization::text("Строка %1: %2").arg(result.line).arg(result.error) : result.error;
            respond(id, QJsonObject{{"error", details}});
            return;
        }
        configuration = result.robotConfiguration;
        buffer = EV3PythonCompiler::sourceForPath(result.nativeSource, source.absoluteFilePath());
    }
    m_ev3Builder->setRobotConfiguration(configuration);
    m_ev3BuildId = id;
    m_ev3Source = source.absoluteFilePath();
    m_ev3BuildLog.clear();
    m_ev3Builder->build(m_ev3Source, directory, BuildManager::Desktop,
        buffer.isString() ? std::optional<QString>(buffer.toString()) : std::nullopt);
}

void Simulation3DPage::cancelEv3Build() {
    if (m_ev3BuildId.isNull()) return;
    const auto id = m_ev3BuildId;
    m_ev3BuildId = QJsonValue();
    m_ev3Source.clear();
    m_ev3Builder->cancel();
    respond(id, QJsonObject{{"error", tr("Сборка EV3 остановлена.")}});
}

void Simulation3DPage::handleRequest(const QJsonObject &message) {
    const auto action = message.value("action").toString();
    const auto data = message.value("data").toObject();
    const auto id = message.value("id");
    QJsonValue result;
    if (action == "buildEv3ForScene" || action == "buildWaterEv3") {
        auto buildData = data;
        if (action == "buildWaterEv3") buildData["water"] = true;
        buildEv3ForScene(id, buildData);
        return;
    } else if (action == "cancelEv3Build" || action == "cancelWaterEv3Build") {
        cancelEv3Build();
    } else if (action == "editorBuffer") {
        emit editorBufferRequested(data.value("path").toString(), &result);
    } else if (action == "blocksBuffer") {
        emit blocksBufferRequested(data.value("path").toString(), &result);
    } else if (action == "vexRobotConfiguration") {
        result = portsRobotConfiguration(data.value("robotId").toString());
    } else if (action == "compileVexBlocks" && isVisible()) {
        emit vexBlocksRequested(data.value("project").toObject(),
                                portsRobotConfiguration(data.value("robotId").toString()), &result);
    } else if (action == "projectWorkingDirectory") {
        if (!m_projectDirectory.isEmpty() && QDir(m_projectDirectory).exists())
            result = QDir(m_projectDirectory).absolutePath();
    } else if (action == "resolveArduinoSketch") {
        QString source, error;
        emit arduinoSketchResolution(data.value("path").toString(), &source, &error);
        result = QJsonObject{{"source", source}, {"error", error}};
    } else if (action == "editArduinoSketch" && isVisible()) {
        QJsonObject pins;
        if (arduino::normalizeUnoPins(data.value("pins"), &pins))
            emit arduinoEditorRequested(data.value("path").toString(), pins, data.value("water").toBool(), data.value("robotId").toString());
    } else if (action == "compileBlocks") {
        m_view->send({{"type", "compileBlocks"}, {"id", id}, {"project", data.value("project")}});
        return;
    } else if (action == "adoptProgramFile" && isVisible()) {
        const QFileInfo file(data.value("path").toString());
        if (file.isFile()) {
            const auto original = file.absoluteFilePath();
            auto adopted = original;
            emit adoptProgramFileRequested(original, &adopted);
            result = adopted;
        }
    } else if (action == "openFile" && isVisible()) {
        const bool program = data.value("robotProgram").toBool();
        result = QFileDialog::getOpenFileName(this, program ? tr("Открыть программу") : tr("Открыть файл 3D-модели"),
                                              program ? m_projectDirectory : QString(), filters(data));
    } else if (action == "saveFile" && isVisible()) {
        const bool program = data.value("robotProgram").toBool();
        QFileDialog dialog(this, program ? tr("Создать программу") : tr("Сохранить файл 3D-модели"),
                           program ? m_projectDirectory : QString(), filters(data));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        const auto types = data.value("filters").toObject();
        if (types.size() == 1) {
            const auto extensions = types.begin().value().toArray();
            if (!extensions.isEmpty()) dialog.setDefaultSuffix(extensions.first().toString());
        }
        if (dialog.exec() == QDialog::Accepted) {
            auto filename = dialog.selectedFiles().value(0);
            if (!filename.isEmpty() && QFileInfo(filename).suffix().isEmpty() && types.size() > 1) {
                const auto filter = dialog.selectedNameFilter();
                for (auto it = types.begin(); it != types.end(); ++it) {
                    const auto extensions = it.value().toArray();
                    if (!extensions.isEmpty() && filter.startsWith(it.key() + " (")) {
                        filename += '.' + extensions.first().toString();
                        break;
                    }
                }
            }
            result = filename;
        }
    } else if (action == "input" && isVisible()) {
        bool accepted = false;
        const auto value = QInputDialog::getText(this, data.value("title").toString(),
            data.value("prompt").toString(tr("Название")), QLineEdit::Normal, data.value("value").toString(), &accepted);
        if (accepted) result = value;
    } else if (action == "openEditor" && isVisible()) {
        emit openEditorRequested(data.value("path").toString(), data.value("controller").toString(),
                                 data.value("robotId").toString(), data.value("water"), data.value("robot").toObject());
    } else if (action == "fullscreen" && isVisible()) {
        m_fullscreen = data.value("enabled").toBool();
        emit fullscreenRequested(m_fullscreen);
        result = m_fullscreen;
    }
    respond(id, result);
}

void Simulation3DPage::showFailure(const QString &message) {
    cancelProgramAssignment();
    m_status->setText(message);
    m_status->show();
    m_view->hide();
}
}
