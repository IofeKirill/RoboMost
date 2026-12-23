#include "../app/ApplicationPaths.h"
#include "BlocksEditor.h"
#include "../app/EV3VisualCode.h"
#include "../app/E6CProgram.h"
#include "../app/ControllerProfile.h"
#include "../app/Localization.h"
#include "../app/ProgramDevices.h"
#include "../app/UserPaths.h"
#include "BlocksWebView.h"
#include "app/OwnershipNotice.h"
#include <QCoreApplication>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLockFile>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QShowEvent>
#include <QScopedPointer>
#include <QScopedValueRollback>
#include <QStackedLayout>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <algorithm>
#include <utility>

namespace studio {
namespace {
constexpr int maxProjectBytes = 2 * 1024 * 1024;
bool zmroboController(const QString &controller) {
    return QStringList{QStringLiteral("E6"), QStringLiteral("M6"), QStringLiteral("E7"), QStringLiteral("M5"), QStringLiteral("C6")}.contains(controller);
}
QString documentName(const QJsonObject &project) {
    if (VisualProgram::kind(project) == "diagram") return QStringLiteral("diagram.html");
    const auto controller=project.value("controller").toString();
    if(controller=="SPIKE")return QStringLiteral("spike.html");
    if(controller=="NXT")return QStringLiteral("nxt.html");
    if (VexIQ::isController(controller)) return QStringLiteral("vex.html");
    return zmroboController(controller) ? QStringLiteral("zmrobo.html") : QStringLiteral("index.html");
}
QStringList stringList(const QJsonValue &value) {
    QStringList result;
    for (const auto &entry : value.toArray()) {
        const auto text = entry.isObject() ? entry.toObject().value("message").toString()
                                          : entry.toString();
        if (!text.isEmpty()) result.append(text);
    }
    return result;
}
bool validInitialSensorModes(const QJsonValue &value) {
    if (!value.isObject()) return false;
    static const QRegularExpression modeKey("^[a-zA-Z0-9_]{1,64}$");
    const auto modes = value.toObject();
    for (auto it = modes.begin(); it != modes.end(); ++it)
        if (!QStringList{"1", "2", "3", "4"}.contains(it.key()) ||
            !modeKey.match(it.value().toString()).hasMatch()) return false;
    return true;
}
}

BlocksEditor::BlocksEditor(QWidget *parent) : QWidget(parent), m_project(emptyProject()) {
    setObjectName("blocksEditor");
    m_stack = new QStackedLayout(this);
    m_stack->setContentsMargins(0, 0, 0, 0);
    m_view = new BlocksWebView(this);
    m_view->setObjectName("blocksWebView");
    m_view->installEventFilter(this);
    m_stack->addWidget(m_view);
    m_statusPage = new QWidget(this);
    auto *layout = new QVBoxLayout(m_statusPage);
    layout->addStretch();
    auto *title = new QLabel(studio::Localization::text("Блочный редактор"), m_statusPage);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet("font-size:24px;font-weight:600");
    layout->addWidget(title);
    m_status = new QLabel(studio::Localization::text("Открываем программу из блоков…"), m_statusPage);
    m_status->setObjectName("blocksStatus");
    m_status->setWordWrap(true);
    m_status->setAlignment(Qt::AlignCenter);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_status);
    auto *retry = new QPushButton(studio::Localization::text("Повторить"), m_statusPage);
    retry->setObjectName("blocksRetry");
    retry->setMaximumWidth(180);
    connect(retry, &QPushButton::clicked, this, &BlocksEditor::reload);
    layout->addWidget(retry, 0, Qt::AlignHCenter);
    layout->addStretch();
    m_stack->addWidget(m_statusPage);
    m_stack->setCurrentWidget(m_statusPage);
    // Receive snapshots in wire order. Only user-action signals are deferred
    // below, after the browser callback has returned (required by WebView2).
    connect(m_view, &BlocksWebView::messageReceived, this, &BlocksEditor::receive);
    connect(m_view, &BlocksWebView::failed, this, &BlocksEditor::showFailure);
    m_startTimer = new QTimer(this);
    m_startTimer->setObjectName("blocksStartupTimer");
    m_startTimer->setSingleShot(true);
    connect(m_startTimer, &QTimer::timeout, this, [this] {
        if (m_active && m_started && m_loadingProject)
            showFailure(studio::Localization::text("Не удалось открыть блоки текущей программы за 30 секунд. Нажми «Повторить» ниже."));
    });
}

QJsonObject BlocksEditor::emptyProject(const QString &controller) {
    const bool zmrobo = zmroboController(controller);
    return {{"format", "robomost-blocks"}, {"version", 1}, {"platform", zmrobo ? "zmrobo" : VexIQ::isController(controller) ? "vex" : "ev3"},
            {"language", zmrobo || controller == "SPIKE" ? "python" : controller == "NXT" ? "nxc" : "cpp"}, {"controller", controller},
            {"workspace", QJsonObject{{"xml", "<xml xmlns=\"http://www.w3.org/1999/xhtml\"><block type=\"rc_start\" x=\"45\" y=\"55\"><field name=\"TASK\">1</field></block></xml>"}}}};
}

QJsonObject BlocksEditor::emptyDiagram(const QString &controller, const QString &spikeProfile) {
    if (!VisualProgram::supportsDiagram(controller)) return {};
    const bool zmrobo = zmroboController(controller);
    const bool spike = controller == "SPIKE";
    const QJsonArray nodes{
        QJsonObject{{"id", "start"}, {"kind", "start"}, {"x", 96}, {"y", 120}, {"fields", QJsonObject{}}},
        QJsonObject{{"id", "end"}, {"kind", "end"}, {"x", 240}, {"y", 120}, {"fields", QJsonObject{}}},
    };
    const QJsonArray edges{QJsonObject{{"id", "entry"}, {"from", "start"}, {"to", "end"}, {"output", "next"}}};
    QJsonObject project{{"format", "robomost-diagram"}, {"version", 1}, {"platform", zmrobo ? "zmrobo" : VexIQ::isController(controller) ? "vex" : "ev3"},
                        {"language", zmrobo || spike ? "python" : "cpp"}, {"controller", controller},
                        {"main", QJsonObject{{"nodes", nodes}, {"edges", edges}}},
                        {"functions", QJsonArray{}}, {"tasks", QJsonArray{}}};
    if (spike) project["spikeProfile"] = VisualProgram::validSpikeProfile(spikeProfile) ? spikeProfile : QStringLiteral("lego-prime");
    return project;
}

bool BlocksEditor::validateProject(const QJsonObject &project, QString *error) {
    QString reason;
    const auto format = project.value("format").toString();
    const auto controller = project.value("controller").toString();
    const bool vex = VexIQ::isController(controller);
    const auto selection = project.value("codeLanguage").toString("cpp");
    const bool vexLanguage = !vex || (selection == "cpp" || (controller == "IQ2" && selection == "python"));
    if (format == "robomost-diagram") {
        const bool zmrobo = zmroboController(controller);
        const bool spike = controller == "SPIKE";
        const auto graph = project.value("main").toObject();
        if (project.value("version").toInt() != 1 || !VisualProgram::supportsDiagram(controller) ||
            project.value("platform") != (zmrobo ? "zmrobo" : vex ? "vex" : "ev3") || !vexLanguage ||
            project.value("language") != (zmrobo || spike ? "python" : "cpp") ||
            (spike && !VisualProgram::validSpikeProfile(project.value("spikeProfile").toString())) ||
            !graph.value("nodes").isArray() || !graph.value("edges").isArray() ||
            !project.value("functions").isArray() ||
            (project.contains("tasks") && !project.value("tasks").isArray())) {
            reason = "Некорректный формат блок-схемы.";
        } else if (project.contains("initialSensorModes") &&
                   (controller != "EV3" || !validInitialSensorModes(project.value("initialSensorModes")))) {
            reason = "Некорректные начальные режимы датчиков EV3.";
        } else if (QJsonDocument(project).toJson(QJsonDocument::Compact).size() > maxProjectBytes) {
            reason = "Блок-схема превышает 2 МБ.";
        }
        if (error) *error = reason;
        return reason.isEmpty();
    }
    const bool zmrobo = zmroboController(controller);
    const bool platformMatches = zmrobo
        ? project.value("platform").toString() == "zmrobo" || format == "zmrobo-blocks"
        : vex ? project.value("platform") == "vex" && project.value("language") == "cpp" && vexLanguage
        : QStringList{QStringLiteral("EV3"), QStringLiteral("NXT"), QStringLiteral("SPIKE")}.contains(controller) &&
          QStringList{QStringLiteral("ev3"), QStringLiteral("lego")}.contains(project.value("platform").toString("ev3"));
    if (controller == QStringLiteral("H"))
        reason = "Контроллер H-RCU больше не поддерживается в RoboMost.";
    else if ((format != "robomost-blocks" && format != "zmrobo-blocks") ||
        (format == "zmrobo-blocks" && !zmrobo) ||
        project.value("version").toInt() != 1 || !platformMatches)
        reason = "Неизвестный формат программы из блоков.";
    const auto workspace = project.value("workspace");
    const bool legacy = format == "zmrobo-blocks" && workspace.isObject() &&
                        !workspace.toObject().contains("xml") &&
                        workspace.toObject().value("blocks").isObject() &&
                        workspace.toObject().value("blocks").toObject().value("blocks").isArray();
    if (reason.isEmpty() && (!workspace.isObject() ||
                            (!legacy && !workspace.toObject().value("xml").isString())))
        reason = "В проекте отсутствует рабочее поле блоков.";
    if (reason.isEmpty() && QJsonDocument(project).toJson(QJsonDocument::Compact).size() > maxProjectBytes)
        reason = "Программа из блоков превышает 2 МБ.";
    if (reason.isEmpty() && legacy) {
        int nodes = 0;
        const auto bounded = [&](const auto &self, const QJsonValue &value, int depth) -> bool {
            if (++nodes > 20000 || depth > 128) return false;
            if (value.isObject()) { for (const auto &entry : value.toObject()) if (!self(self, entry, depth + 1)) return false; }
            else if (value.isArray()) { for (const auto &entry : value.toArray()) if (!self(self, entry, depth + 1)) return false; }
            return true;
        };
        if (!bounded(bounded, workspace, 0)) reason = "Рабочее поле блоков слишком сложное.";
    }
    if (reason.isEmpty() && !legacy) {
        QXmlStreamReader xml(workspace.toObject().value("xml").toString());
        int depth = 0, nodes = 0;
        bool root = false;
        while (!xml.atEnd() && reason.isEmpty()) {
            const auto token = xml.readNext();
            if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference)
                reason = "Рабочее поле блоков содержит недопустимое XML-объявление.";
            if (token == QXmlStreamReader::StartElement) {
                if (!root) { root = true; if (xml.name() != QLatin1String("xml")) reason = "Некорректное рабочее поле блоков."; }
                // A flat Scratch sequence nests <next><block> for every card.
                // Keep ordinary long student programs valid while bounding
                // malformed/deep workspace input before it reaches the DOM.
                if (++depth > 2048 || ++nodes > 20000)
                    reason = "Рабочее поле блоков слишком сложное.";
            } else if (token == QXmlStreamReader::EndElement) --depth;
        }
        if (reason.isEmpty() && (!root || xml.hasError())) reason = "Некорректный XML программы из блоков.";
    }
    if (error) *error = reason;
    return reason.isEmpty();
}

void BlocksEditor::setProject(const QJsonObject &project) {
    QString error;
    const auto next = project.isEmpty() ? emptyProject() : project;
    if (!validateProject(next, &error)) {
        emit errorOccurred(error);
        return;
    }
    m_project = next;
    ++m_revision;
    m_code.clear();
    m_errors.clear();
    m_loadingProject = true;
    if (m_ready) { m_ready = false; emit readyChanged(false); }
    if (m_active && m_started) m_stack->setCurrentWidget(m_statusPage);
    if (m_active && m_started) m_startTimer->start(30000);
    if (m_active && m_started && m_document != documentName(m_project)) reload();
    else if (m_active && m_transportReady) synchronize();
}
QJsonObject BlocksEditor::project() const { return m_project; }
QJsonObject BlocksEditor::diagramMenuState() const { return m_diagramMenuState; }
void BlocksEditor::setActive(bool active) {
    if (m_active == active) return;
    m_active = active;
    if (!active) {
        m_startTimer->stop();
        ++m_revision;
        // Reject already queued page snapshots and user actions. An empty
        // token would accept legacy untagged callbacks, so use a retired UUID.
        m_documentSession = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_started = false;
        m_transportReady = false;
        m_loadingProject = true;
        if (m_ready) { m_ready = false; emit readyChanged(false); }
        return;
    }
    if (isVisible()) reload();
}
bool BlocksEditor::isActive() const { return m_active; }
void BlocksEditor::setRobotConfiguration(const QJsonObject &robot) {
    if (m_robot == robot) return;
    m_robot = robot;
    if (!m_active) return;
    const auto controller=robot.value("controller").toString();
    if(!controller.isEmpty() && controller!=m_project.value("controller").toString()) {
        // Selecting a robot/controller is not loading a foreign program. Keep
        // its existing workspace intact, and suspend snapshots until the host
        // binds the matching program. In particular, do not initialize the old
        // document with ports belonging to a newly created project.
        ++m_revision;
        m_loadingProject = true;
        m_startTimer->stop();
        if (m_ready) { m_ready = false; emit readyChanged(false); }
        return;
    }
    if(m_started&&!m_transportReady&&!m_ready){reload();return;}
    if (m_transportReady) {
        if (m_loadingProject) synchronize();
        else m_view->send({{"type", "ports"}, {"robot", robotForGenerator()}});
    }
}
void BlocksEditor::setProgramPortNames(const QJsonObject &names) {
    if (m_project.value("portNames") == names) return;
    m_project["portNames"] = names;
    if (m_active && m_transportReady) m_view->send({{"type", "ports"}, {"robot", robotForGenerator()}});
    emit workspaceChanged();
}

void BlocksEditor::setDeviceConfiguration(const QJsonObject &configuration) {
    const auto devices = ProgramDevices::extract(configuration);
    if (m_project.value("deviceConfiguration") == devices) return;
    m_project["deviceConfiguration"] = devices;
    if (m_active && m_transportReady) m_view->send({{"type", "ports"}, {"robot", robotForGenerator()}});
    emit workspaceChanged();
}

void BlocksEditor::setInitialSensorModes(const QJsonObject &modes) {
    if (VisualProgram::kind(m_project) != "diagram" || m_project.value("controller") != "EV3" ||
        m_project.value("initialSensorModes").toObject() == modes) return;
    m_project["initialSensorModes"] = modes;
    if (m_active && m_transportReady) m_view->send({{"type", "ports"}, {"robot", robotForGenerator()}});
    emit workspaceChanged();
}

QJsonObject BlocksEditor::robotForGenerator() const {
    auto robot = m_robot;
    if (robot.isEmpty() && m_project.value("deviceConfiguration").isObject()) {
        const auto devices = m_project.value("deviceConfiguration").toObject();
        robot = {{"controller", m_project.value("controller")}, {"platform", m_project.value("platform")}};
        robot = ProgramDevices::apply(robot, devices);
    }
    if (m_project.contains("initialSensorModes")) robot["programInitialSensorModes"] = m_project.value("initialSensorModes");
    if (VisualProgram::kind(m_project) == "diagram" && m_project.value("controller") == "SPIKE" &&
        m_project.value("spikeProfile").toString().startsWith("pybricks-")) {
        static const auto commands = [] {
            const QString suffix = QStringLiteral("/resources/spike/commands-pybricks.json");
            QStringList candidates{ApplicationPaths::dataDirectory() + suffix};
#ifdef STUDIO_SOURCE_DIR
            candidates.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + suffix);
#endif
            for (const auto &path : candidates) {
                QFile input(path);
                if (input.open(QIODevice::ReadOnly)) return QJsonDocument::fromJson(input.readAll()).array();
            }
            return QJsonArray{};
        }();
        robot["spikeCommands"] = commands;
    }
    if (!m_project.contains("portNames")) return robot;
    const auto names = m_project.value("portNames").toObject();
    auto motors = names.value("motorNames").toObject();
    const auto sensors = names.value("sensorNames").toObject();
    if (m_project.value("controller") == "SPIKE") {
        for (int port = 1; port <= 6; ++port)
            motors[QString(QChar('A' + port - 1))] = sensors.value(QString::number(port));
    }
    robot["motorNames"] = motors;
    robot["sensorNames"] = sensors;
    robot["programPortNames"] = names;
    return robot;
}
void BlocksEditor::setDarkTheme(bool dark, bool blue) {
    m_dark = dark;
    m_blueAccent = blue;
    if (m_active && m_transportReady) m_view->send({{"type", "theme"}, {"dark", dark}, {"blue", blue}});
}
void BlocksEditor::setDeviceConnected(bool connected, const QString &name) {
    m_connected = connected;
    m_deviceName = name;
    if (m_active && m_transportReady) m_view->send({{"type", "connection"}, {"connected", connected}, {"name", name},
        {"available", (m_project["controller"] == "EV3" || m_project["controller"] == "IQ2" || (m_project["controller"] == "SPIKE" && m_robot["spikeModel"] != "Essential" && m_robot["spikeFirmware"] != "pybricks"))}});
}
void BlocksEditor::setBusy(bool busy, const QString &text) {
    m_busy = busy;
    m_busyText = text;
    if (m_active && m_transportReady) m_view->send({{"type", "busy"}, {"busy", busy}, {"text", text}});
}
QString BlocksEditor::cppSource() const { return m_code; }
QJsonObject BlocksEditor::ev3Configuration() const {
    auto robot = robotForGenerator();
    robot["controller"] = "EV3";
    return ProgramDevices::apply(robot, m_project.value("deviceConfiguration").toObject());
}

QString BlocksEditor::ev3Source(const QString &language, QString *error) const {
    if (m_project.value("controller") != "EV3") return {};
    if (!m_errors.isEmpty()) {
        if (error) *error = m_errors.join('\n');
        return {};
    }
    return EV3VisualCode::generate(m_code, ev3Configuration(), language, error);
}
QString BlocksEditor::e6CSource(QString *error) const {
    if (!ControllerProfile::zmDevice(m_project.value("controller").toString())) return {};
    if (!m_errors.isEmpty()) {
        if (error) *error = m_errors.join('\n');
        return {};
    }
    return E6CProgram::convert(m_code, error, m_project.value("controller").toString());
}
QStringList BlocksEditor::errors() const { return m_errors; }
bool BlocksEditor::isReady() const { return m_ready; }
bool BlocksEditor::flush(QString *error, int timeoutMs) {
    if (error) error->clear();
    // Browser actions carry their complete workspace/code snapshot. Asking the
    // same browser for a second synchronous snapshot from that action can defer
    // IPC until a nested native dialog returns. The supplied snapshot is already
    // current and validated; host toolbar/close operations still round-trip.
    if (m_dispatchingSnapshot) return true;
    if (!m_active || !m_started || (!m_ready && m_loadingProject)) return true; // No browser has accepted edits to this project.
    if (!m_ready || m_flushing) {
        if (error) *error = m_flushing ? "Сохранение блоков уже выполняется."
                                      : "Блочный редактор ещё не готов к сохранению.";
        return false;
    }
    m_flushing = true;
    const auto requestId = QString::number(++m_syncCounter);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    bool received = false;
    const auto connection = connect(this, &BlocksEditor::stateSynchronized, &loop,
        [&](const QString &id) { if (id == requestId) { received = true; loop.quit(); } });
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(std::clamp(timeoutMs, 100, 15000));
    m_view->send({{"type", "flush"}, {"requestId", requestId}});
    if (!received) loop.exec(QEventLoop::ExcludeUserInputEvents);
    disconnect(connection);
    m_flushing = false;
    if (!received && error) *error = "Не удалось получить последние изменения блоков. Проект не заменён.";
    return received;
}

bool BlocksEditor::waitForSnapshot(QString *error) {
    if (error) error->clear();
    if (!m_ready && m_active && m_loadingProject) {
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(this, &BlocksEditor::readyChanged, &loop, [&](bool ready) {
            if (ready) loop.quit();
        });
        connect(this, &BlocksEditor::errorOccurred, &loop, [&](const QString &message) {
            if (error) *error = message;
            loop.quit();
        });
        timer.start(8000);
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    }
    if (!m_active || !m_ready) {
        if (error && error->isEmpty()) *error = Localization::text("Блочный редактор не ответил. Повтори попытку.");
        return false;
    }
    // Blockly sends 'initialized' after publishing its project. Diagrams do
    // this in the opposite order. Require a fresh snapshot in both cases.
    QScopedValueRollback<bool> snapshot(m_dispatchingSnapshot, false);
    return flush(error) && m_ready;
}

bool BlocksEditor::switchZmProject(const QJsonObject &candidate, bool previewOnly, QString *error) {
    if (!m_ready || !m_active || m_flushing || property("switchingZm").toBool() ||
        !ControllerProfile::zmDevice(m_project.value("controller").toString()) ||
        !ControllerProfile::zmDevice(candidate.value("controller").toString()) ||
        VisualProgram::kind(m_project) != VisualProgram::kind(candidate) ||
        !validateProject(candidate, error)) return false;
    const auto original = m_project, robot = m_robot;
    const auto scene = property("scene3D");
    const auto before = m_errors;
    setProperty("switchingZm", true);
    const auto load = [&](const QJsonObject &project, const QJsonObject &configuration, QVariant context) {
        m_robot = configuration;
        setProperty("scene3D", context);
        // The 3D Blockly page takes its toolbar mode from the URL at startup.
        const bool navigate = scene.toBool() || !m_transportReady;
        if (navigate) m_transportReady = false;
        setProject(project);
        if (navigate) reload();
    };
    load(candidate, {}, false);
    bool ok = waitForSnapshot(error);
    if (ok && m_project != candidate) {
        ok = false;
        if (error) *error = Localization::text("Редактор изменил блоки или параметры команд. Проверь порты. Исходная программа сохранена.");
    }
    if (ok && !m_errors.isEmpty() && m_errors != before) {
        ok = false;
        if (error) *error = m_errors.join('\n');
    }
    if (!ok || previewOnly) load(original, robot, scene);
    setProperty("switchingZm", QVariant());
    if (ok && !previewOnly) emit workspaceChanged();
    return ok;
}


QString BlocksEditor::assetDirectory() {
    QStringList candidates{ApplicationPaths::dataDirectory() + "/resources/blocks"};
#ifdef STUDIO_SOURCE_DIR
    candidates.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/blocks");
#endif
    for (const auto &path : candidates)
        if (QFileInfo::exists(path + "/index.html") &&
            QFileInfo::exists(path + "/native-bridge.js") &&
            QFileInfo::exists(path + "/ui-icons.js") &&
            QFileInfo::exists(path + "/ev3-generator.js") &&
            QFileInfo::exists(path + "/zmrobo.html") &&
            QFileInfo::exists(path + "/zmrobo-generator.js")) return QDir(path).absolutePath();
    return {};
}
bool BlocksEditor::eventFilter(QObject *watched, QEvent *event) {
    if (watched != m_view || event->type() != EmbeddedKeyEvent::eventType() ||
        !m_active || VisualProgram::kind(m_project) != "diagram")
        return QWidget::eventFilter(watched, event);

    const auto *key = static_cast<EmbeddedKeyEvent *>(event);
    constexpr auto save = Qt::ControlModifier;
    constexpr auto saveAs = Qt::ControlModifier | Qt::ShiftModifier;
    // The Windows accelerator reports a physical scan code even when the
    // keyboard layout maps this key to a letter other than Latin S.
    if (key->scanCode != 0x1f || (key->modifiers != save && key->modifiers != saveAs))
        return QWidget::eventFilter(watched, event);

    if (!key->released && !key->repeat) {
        const auto revision = m_revision;
        const auto action = key->modifiers == saveAs ? QStringLiteral("saveAs") : QStringLiteral("save");
        // WebView2 must return from the accelerator callback before it can
        // process the action and send the committed editor snapshot back.
        QMetaObject::invokeMethod(this, [this, revision, action] {
            if (m_revision == revision) requestAction(action);
        }, Qt::QueuedConnection);
    }
    event->accept();
    return true;
}
void BlocksEditor::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (m_active && !m_started) reload();
}
void BlocksEditor::reload() {
    if (!m_active) return;
    if (m_ready) { m_ready = false; emit readyChanged(false); }
    m_started = true;
    m_transportReady = false;
    m_loadingProject = true;
    ++m_revision;
    const bool diagram = VisualProgram::kind(m_project) == "diagram";
    m_status->setText(diagram ? studio::Localization::text("Открываем блок-схему…") : studio::Localization::text("Открываем программу из блоков…"));
    m_startTimer->start(30000);
    m_stack->setCurrentWidget(m_statusPage);
    const auto assets = assetDirectory();
    if (assets.isEmpty() || (diagram && !QFileInfo::exists(assets + "/diagram.html"))) {
        showFailure(diagram ? studio::Localization::text("Не найдены файлы редактора блок-схем. Распакуй обновление целиком с папкой resources.")
                            : studio::Localization::text("Не найдены файлы блочного редактора. Распакуй обновление целиком с папкой resources."));
        return;
    }
    // A hidden native child can initialize its browser while the status page is
    // shown. The editor becomes visible only after its own ready handshake.
    m_document = documentName(m_project);
    // Ready/error callbacks can remain queued after navigation in either web
    // backend. A page identity is independent of the workspace revision: an old
    // EV3 page must never accept initialization for a new NXT project.
    m_documentSession = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto url = QUrl::fromLocalFile(assets + "/" + m_document);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("robomostSession"), m_documentSession);
    if (VexIQ::isController(m_project.value("controller").toString()))
        query.addQueryItem(QStringLiteral("vexController"), m_project.value("controller").toString());
    if (property("scene3D").toBool()) query.addQueryItem(QStringLiteral("scene"), QStringLiteral("3d"));
    url.setQuery(query);
    m_view->load(url);
}
void BlocksEditor::showFailure(const QString &message) {
    if (!m_active || !m_started) return;
    if (!m_ready && !m_transportReady && !m_loadingProject && m_status->text() == message) return;
    m_startTimer->stop();
    if (m_ready) { m_ready = false; emit readyChanged(false); }
    m_status->setText(message);
    m_transportReady = false;
    m_loadingProject = false;
    m_stack->setCurrentWidget(m_statusPage);
    emit errorOccurred(message);
}
void BlocksEditor::synchronize() {
    if (!m_active) return;
    const auto controller = m_robot.value("controller").toString();
    if (!controller.isEmpty() && controller != m_project.value("controller").toString()) return;
    m_view->send({{"type", "initialize"}, {"project", m_project}, {"robot", robotForGenerator()},
                  {"scene3D", property("scene3D").toBool()}, {"hostZmSelector", true},
                  {"dark", m_dark}, {"blue", m_blueAccent}, {"revision", QString::number(m_revision)}});
    m_view->send({{"type", "connection"}, {"connected", m_connected}, {"name", m_deviceName},
        {"available", (m_project["controller"] == "EV3" || m_project["controller"] == "IQ2" || (m_project["controller"] == "SPIKE" && m_robot["spikeModel"] != "Essential" && m_robot["spikeFirmware"] != "pybricks"))}});
    m_view->send({{"type", "busy"}, {"busy", m_busy}, {"text", m_busyText}});
}
void BlocksEditor::requestAction(const QString &action) {
    if (!m_active) return;
    const auto controller = m_robot.value("controller").toString();
    if (!controller.isEmpty() && controller != m_project.value("controller").toString()) {
        emit errorOccurred("Эта программа из блоков предназначена для другого контроллера. Назначь выбранному роботу совместимую программу. Блоки сохранены.");
        return;
    }
    if (!m_ready) {
        emit errorOccurred("Блочный редактор ещё открывается. Дождись появления рабочего поля.");
        return;
    }
    m_view->send({{"type", "action"}, {"action", action}});
}
void BlocksEditor::requestCompile() { requestAction("compile"); }
void BlocksEditor::requestUpload() { requestAction("upload"); }
void BlocksEditor::requestOpen2D() { requestAction("open2d"); }

void BlocksEditor::transferSubprogram(const QString &action, const QJsonObject &subprogram, quint64 revision) {
    const bool saving = action == "saveSubprogramLibrary" || action == "saveSubprogramFile";
    const bool library = action == "saveSubprogramLibrary" || action == "loadSubprogramLibrary";
    if (!saving && !library && action != "loadSubprogramFile") return;
    const auto title = Localization::text("Подпрограммы");
    const auto extension = QStringLiteral(".rmsub");
    const auto filter = Localization::text("Подпрограмма RoboMost (*.rmsub)");
    const auto platform = m_project.value("platform").toString();
    const QDir directory(QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                             .filePath("subprograms/" + platform));
    const auto validPackage = [](const QJsonObject &object) {
        return object.value("format") == "robomost-diagram-subprogram" &&
               object.value("version").toInt() == 1 && object.value("functions").isArray() &&
               object.value("tasks").isArray() && !object.value("name").toString().isEmpty();
    };

    QString path;
    if (saving) {
        const auto bytes = QJsonDocument(subprogram).toJson(QJsonDocument::Compact);
        if (!validPackage(subprogram) || subprogram.value("platform") != platform || bytes.size() > maxProjectBytes) {
            emit errorOccurred(Localization::text("Подпрограмма не помещается в файл .rmsub или имеет неверный формат."));
            return;
        }
        const auto filename = UserPaths::safeFileName(subprogram.value("name").toString()) + extension;
        QScopedPointer<QLockFile> lock;
        if (library) {
            if (!QDir().mkpath(directory.absolutePath())) {
                emit errorOccurred(Localization::text("Не удалось создать папку библиотеки подпрограмм."));
                return;
            }
            path = directory.filePath(filename);
            lock.reset(new QLockFile(path + ".lock"));
            if (!lock->tryLock()) {
                emit errorOccurred(Localization::text("Эту запись библиотеки сейчас сохраняет другое окно."));
                return;
            }
            if (QFileInfo::exists(path) &&
                QMessageBox::question(this, title, Localization::text("Заменить подпрограмму «%1» в библиотеке?")
                                      .arg(subprogram.value("name").toString()), QMessageBox::Yes | QMessageBox::No,
                                      QMessageBox::No) != QMessageBox::Yes) return;
        } else {
            QFileDialog dialog(this, Localization::text("Сохранить в файл"), UserPaths::programSuggestion(filename), filter);
            dialog.setAcceptMode(QFileDialog::AcceptSave);
            dialog.setDefaultSuffix(extension.mid(1));
            if (dialog.exec() != QDialog::Accepted) return;
            path = dialog.selectedFiles().value(0);
        }
        if (path.isEmpty() || !m_ready || m_revision != revision) return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            emit errorOccurred(Localization::text("Не удалось сохранить подпрограмму. %1").arg(file.errorString()));
            return;
        }
        m_view->send({{"type", "diagram-subprogram-status"}, {"revision", QString::number(revision)},
                      {"text", Localization::text("Подпрограмма сохранена.")}});
        return;
    }

    if (library) {
        const auto files = directory.entryList({"*" + extension}, QDir::Files | QDir::Readable, QDir::Name);
        if (files.isEmpty()) {
            QMessageBox::information(this, title, Localization::text("Библиотека подпрограмм для этой платформы пуста."));
            return;
        }
        QStringList names;
        for (const auto &file : files) names.append(QFileInfo(file).completeBaseName());
        bool accepted = false;
        const auto name = QInputDialog::getItem(this, Localization::text("Загрузить из библиотеки"),
                                               Localization::text("Подпрограмма"), names, 0, false, &accepted);
        if (!accepted) return;
        path = directory.filePath(files.value(names.indexOf(name)));
    } else {
        path = QFileDialog::getOpenFileName(this, Localization::text("Загрузить из файла"),
                                            UserPaths::programDirectory(), filter);
    }
    if (path.isEmpty() || !m_ready || m_revision != revision) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        emit errorOccurred(Localization::text("Не удалось прочитать подпрограмму. %1").arg(file.errorString()));
        return;
    }
    const auto bytes = file.read(maxProjectBytes + 1);
    const auto object = bytes.size() <= maxProjectBytes ? QJsonDocument::fromJson(bytes).object() : QJsonObject{};
    if (!validPackage(object)) {
        emit errorOccurred(Localization::text("Выбери корректный файл подпрограммы RoboMost (.rmsub)."));
        return;
    }
    m_view->send({{"type", "diagram-subprogram-import"}, {"revision", QString::number(revision)}, {"subprogram", object}});
}

void BlocksEditor::receive(const QJsonObject &message) {
    if (!m_active) return;
    if (!m_documentSession.isEmpty() && message.value("documentSession").toString() != m_documentSession) return;
    const auto type = message.value("type").toString();
    const auto defer = [this](auto callback) {
        const auto revision = m_revision;
        const auto session = m_documentSession;
        QMetaObject::invokeMethod(this, [this, callback = std::move(callback), revision, session] {
            if (m_active && m_revision == revision && m_documentSession == session) callback();
        }, Qt::QueuedConnection);
    };
    if (type == "ready") {
        m_transportReady = true;
        synchronize();
        return;
    }
    if (type == "initialized") {
        if (message.value("revision").toString() != QString::number(m_revision)) return;
        m_ready = true;
        m_startTimer->stop();
        m_loadingProject = false;
        m_stack->setCurrentWidget(m_view);
        QTimer::singleShot(0, this, [this] {
            if (m_ready) m_view->send({{"type", "activate"}});
        });
        emit readyChanged(true);
        return;
    }
    if (type == "error") {
        if (message.value("fatal").toBool() || !m_ready) showFailure(message.value("message").toString());
        else emit errorOccurred(message.value("message").toString());
        return;
    }
    if (type == "diagram-menu") {
        if (!m_ready || VisualProgram::kind(m_project) != "diagram" ||
            message.value("revision").toString() != QString::number(m_revision)) return;
        const auto reported = message.value("state").toObject();
        QJsonObject state;
        for (const auto *key : {"showGrid", "snapToGrid", "showLabels", "toggleCode", "undo", "redo", "hasSubprograms"})
            state[key] = reported.value(key).toBool();
        if (m_diagramMenuState != state) {
            m_diagramMenuState = state;
            emit diagramMenuStateChanged();
        }
        return;
    }
    if (type == "diagram-subprogram-file") {
        if (!m_ready || VisualProgram::kind(m_project) != "diagram" ||
            message.value("revision").toString() != QString::number(m_revision)) return;
        const auto action = message.value("action").toString();
        const auto subprogram = message.value("subprogram").toObject();
        const auto revision = m_revision;
        defer([this, action, subprogram, revision] { transferSubprogram(action, subprogram, revision); });
        return;
    }
    if (type == "file" && !message.contains("project")) {
        const auto action = message.value("action").toString();
        defer([this, action] { emit fileActionRequested(action); }); return;
    }
    if (type == "connect") { defer([this] { emit connectDeviceRequested(); }); return; }
    if (type == "stop") { defer([this] { emit stopRequested(); }); return; }
    if (type == "theme-toggle") { defer([this] { emit themeToggleRequested(); }); return; }
    if (type == "copy-code") {
        const auto language = message.value("language").toString();
        const auto code = m_project.value("controller") == "EV3" && (language == "python" || language == "basic")
            ? ev3Source(language, nullptr) : ControllerProfile::zmNative(m_project.value("controller").toString(), language)
                  ? e6CSource(nullptr) : m_code;
        if (!code.isEmpty()) defer([code] { QApplication::clipboard()->setText(code); });
        return;
    }
    if (type == "e6-preview" || type == "e6-upload-menu") {
        if (!m_ready || !ControllerProfile::zmDevice(m_project.value("controller").toString()) ||
            message.value("revision").toString() != QString::number(m_revision)) return;
        if (type == "e6-upload-menu") {
            defer([this] { emit ev3UploadMenuRequested(); });
        } else {
            QString error;
            const auto code = e6CSource(&error);
            m_view->send({{"type", "e6-preview"}, {"source", code}, {"error", error},
                          {"requestId", message.value("requestId")}});
        }
        return;
    }
    if (type == "ev3-preview" || type == "ev3-upload-menu") {
        if (!m_ready || m_project.value("controller") != "EV3" ||
            message.value("revision").toString() != QString::number(m_revision)) return;
        if (type == "ev3-upload-menu") {
            defer([this] { emit ev3UploadMenuRequested(); });
        } else {
            const auto language = message.value("language").toString();
            if (language != "cpp" && language != "python" && language != "basic") return;
            QString error;
            const auto source = ev3Source(language, &error);
            m_view->send({{"type", "ev3-preview"}, {"language", language}, {"source", source}, {"error", error},
                          {"requestId", message.value("requestId")}});
        }
        return;
    }
    if (type == "diagram-copy" || type == "diagram-paste") {
        if (!m_ready || VisualProgram::kind(m_project) != "diagram" ||
            message.value("revision").toString() != QString::number(m_revision)) return;
        const auto mimeType = QStringLiteral("application/x-robomost-diagram-selection");
        if (type == "diagram-copy") {
            const auto payload = QJsonDocument(message.value("clipboard").toObject()).toJson(QJsonDocument::Compact);
            if (payload.size() > maxProjectBytes) return;
            defer([mimeType, payload] {
                auto *data = new QMimeData;
                data->setData(mimeType, payload);
                QApplication::clipboard()->setMimeData(data);
            });
        } else {
            const auto revision = m_revision;
            const auto position = message.value("position").toObject();
            defer([this, mimeType, revision, position] {
                if (!m_ready || m_revision != revision) return;
                const auto *data = QApplication::clipboard()->mimeData();
                const auto payload = data ? data->data(mimeType) : QByteArray{};
                if (payload.isEmpty() || payload.size() > maxProjectBytes) return;
                auto selection = QJsonDocument::fromJson(payload).object();
                if (!selection.isEmpty())
                    m_view->send({{"type", "diagram-paste"}, {"revision", QString::number(revision)},
                                  {"clipboard", selection}, {"position", position}});
            });
        }
        return;
    }
    if (type != "change" && type != "state" && type != "compile" && type != "upload" && type != "open2d" && type != "run2d" && type != "file") return;
    if (message.value("revision").toString() != QString::number(m_revision)) return;
    auto next = message.value("project").toObject();
    // A document may publish its previous workspace while initialization is
    // being replaced. It cannot change the controller of the native program.
    if (next.value("controller") != m_project.value("controller") ||
        next.value("spikeProfile") != m_project.value("spikeProfile") ||
        VisualProgram::kind(next) != VisualProgram::kind(m_project)) return;
    const auto controller = m_robot.value("controller").toString();
    if (!controller.isEmpty() && controller != next.value("controller").toString()) return;
    QString error;
    if (m_project.contains("portNames")) next["portNames"] = m_project.value("portNames");
    if (m_project.contains("deviceConfiguration")) next["deviceConfiguration"] = m_project.value("deviceConfiguration");
    if (m_project.contains("initialSensorModes")) next["initialSensorModes"] = m_project.value("initialSensorModes");
    if (!validateProject(next, &error)) { emit errorOccurred(error); return; }
    const auto code = message.value("code").toString();
    if (code.size() > 4 * maxProjectBytes) { emit errorOccurred("Сгенерированная программа слишком велика."); return; }
    const bool changed = m_project != next;
    m_project = next;
    m_errors = stringList(message.value("errors"));
    if (m_code != code) { m_code = code; emit generatedCodeChanged(m_code); }
    if (changed && !property("switchingZm").toBool() && !message.value("initial").toBool()) emit workspaceChanged();
    if (type == "state") { emit stateSynchronized(message.value("requestId").toString()); return; }
    if (type == "change") return;
    const auto revision = m_revision;
    if (type == "file") {
        const auto action = message.value("action").toString();
        defer([this, action, revision] {
            if (m_revision != revision) return;
            QScopedValueRollback<bool> snapshot(m_dispatchingSnapshot, true);
            emit fileActionRequested(action);
        }); return;
    }
    if (type == "open2d") {
        defer([this, code, revision] {
            if (m_revision != revision) return;
            QScopedValueRollback<bool> snapshot(m_dispatchingSnapshot, true);
            emit open2DRequested(code);
        }); return;
    }
    if (!m_errors.isEmpty()) { emit errorOccurred(m_errors.join('\n')); return; }
    if (m_code.trimmed().isEmpty()) { emit errorOccurred("В программе нет исполняемых блоков."); return; }
    defer([this, type, code, revision] {
        if (m_revision != revision) return;
        QScopedValueRollback<bool> snapshot(m_dispatchingSnapshot, true);
        if (type == "compile") emit compileRequested(code);
        else if (type == "upload") emit uploadRequested(code);
        else if (type == "run2d") emit run2DRequested(code);
    });
}

} // namespace studio
