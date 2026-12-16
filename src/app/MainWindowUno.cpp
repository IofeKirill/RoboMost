#include "Localization.h"
#include "ApplicationPaths.h"
#include "MainWindow.h"
#include "../ui/PortMapWidget.h"
#include "InstalledComponents.h"
#include "Simulation3DPage.h"
#include "UserPaths.h"
#include "PythonRunner.h"
#include "../arduino/ArduinoReference.h"
#include "../arduino/CircuitWorkspace.h"
#include "../arduino/SchematicWorkspace.h"
#include "../arduino/SketchFiles.h"
#include "../arduino/UnoRobotWiring.h"
#include "../editor/CodeEditor.h"
#include "../sim/Canvas.h"
#include "../sim/UnoRobotGeometry.h"
#include "../sim/World.h"
#include "../ui/Theme.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace studio {
namespace {
QString appData(const QString &subdirectory) {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(subdirectory);
}
void processMessage(QProcess *process, const QJsonObject &message) {
    process->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
}
class RobotSketchDialog final : public QDialog {
public:
    RobotSketchDialog(QWidget *parent, const QString &path) : QDialog(parent), editor(new CodeEditor(this)), path(path) {
        setObjectName("unoSketchEditorDialog");
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(QFileInfo(path).fileName() + QStringLiteral(" · Arduino Uno"));
        editor->setProperty("path", path);
        editor->setLanguage("cpp");
        editor->setCppCommands(arduino::ArduinoReference::completionCommands());
        editor->setLightTheme(Theme::isLight());
        resize(920, 650);
    }
    CodeEditor *editor;
    QString path;
    QString robotId;
    QJsonObject pins;
    QPushButton *send2D = nullptr;
    QPushButton *send3D = nullptr;
    bool from3D = false;
    bool water = false;
    void context(const QJsonObject &sourcePins, bool waterModel, bool sceneProgram, const QString &sceneRobotId) {
        pins = sourcePins;
        water = waterModel;
        from3D = sceneProgram;
        robotId = sceneRobotId;
        setWindowTitle(QFileInfo(path).fileName() + (water ? studio::Localization::text(" · Arduino Uno · Аквароботы") : " · Arduino Uno"));
        if (send2D) send2D->setVisible(!from3D);
        if (send3D) send3D->setText(from3D ? studio::Localization::text("Вернуться в 3D-модель") : studio::Localization::text("В 3D-модель"));
    }
    bool save() {
        QSaveFile file(path);
        const auto source = editor->source().toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(source) != source.size() || !file.commit()) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение скетча"), file.errorString());
            return false;
        }
        editor->markSaved();
        return true;
    }
    bool confirmChanges() {
        if (!editor->isModified()) return true;
        QMessageBox question(QMessageBox::Question, "Скетч Arduino", "Сохранить изменения скетча?",
                             QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
        question.button(QMessageBox::Save)->setText(studio::Localization::text("Сохранить"));
        question.button(QMessageBox::Discard)->setText(studio::Localization::text("Без сохранения"));
        question.button(QMessageBox::Cancel)->setText(studio::Localization::text("Отмена"));
        const auto answer = question.exec();
        return answer == QMessageBox::Discard || (answer == QMessageBox::Save && save());
    }
protected:
    void closeEvent(QCloseEvent *event) override {
        if (confirmChanges()) event->accept();
        else event->ignore();
    }
};
}

void MainWindow::showSchematicEditor(const QString &path) {
    if (!m_schematic) {
        m_schematic = new arduino::SchematicWorkspace(false, m_stack);
        m_schematic->setObjectName("schematicEditorWorkspace");
        m_stack->addWidget(m_schematic);
    }
    if (!path.isEmpty()) {
        if (!m_schematic->openPath(path)) return;
        UserPaths::rememberOpenedFile(path);
    }
    if (m_running || buildBusy() || !m_unoProcesses.isEmpty()) stop();
    m_schematic->setLightTheme(Theme::isLight());
    m_stack->setCurrentWidget(m_schematic);
    setWindowTitle(studio::Localization::text("Редактор схем · RoboMost"));
}

void MainWindow::showLinkedSchematic(const arduino::SchematicDocument &document, const QString &origin) {
    if (!m_linkedSchematic) {
        auto *dialog = new QDialog(this);
        dialog->setObjectName("linkedSchematicDialog");
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(studio::Localization::text("Принципиальная схема · RoboMost"));
        dialog->resize(1060, 690);
        auto *layout = new QVBoxLayout(dialog);
        layout->setContentsMargins(0,0,0,0);
        m_linkedSchematic = new arduino::SchematicWorkspace(true, dialog);
        layout->addWidget(m_linkedSchematic);
        connect(m_linkedSchematic, &arduino::SchematicWorkspace::copyRequested, this, [this, dialog] {
            if (!m_schematic) {
                m_schematic = new arduino::SchematicWorkspace(false, m_stack);
                m_schematic->setObjectName("schematicEditorWorkspace");
                m_stack->addWidget(m_schematic);
            }
            const auto source = m_linkedSchematic->document();
            const auto origin = m_schematicOrigin;
            const QPointer<QWidget> sourcePage = m_stack->currentWidget();
            const auto sourceTitle = windowTitle();
            const bool sourceModelReturn = m_arduinoModelReturn;
            if (!m_schematic->startCopy(source, [this, source, origin, sourcePage, sourceTitle, sourceModelReturn] {
                if (sourcePage && m_stack->indexOf(sourcePage) != -1) {
                    m_arduinoModelReturn = sourceModelReturn;
                    m_stack->setCurrentWidget(sourcePage);
                    setWindowTitle(sourceTitle);
                }
                showLinkedSchematic(source, origin);
            })) return;
            showSchematicEditor();
            m_linkedSchematic.clear();
            dialog->close();
        });
    }
    m_schematicOrigin = origin;
    m_linkedSchematic->setLightTheme(Theme::isLight());
    m_linkedSchematic->setLinkedDocument(document);
    auto *dialog = m_linkedSchematic->parentWidget();
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::updateLinkedSchematic(const arduino::SchematicDocument &document, const QString &origin) {
    if (m_linkedSchematic && m_schematicOrigin == origin) m_linkedSchematic->setLinkedDocument(document);
}

void MainWindow::showUno2DSchematic(int id) {
    const auto config = m_world->robotConfig(id);
    if (UnoRobotGeometry::matches(config))
        showLinkedSchematic(arduino::SchematicDocument::fromUno(config.value("arduinoPins").toObject()),
                            "2d-" + QString::number(id));
}

void MainWindow::exportUnoHeader(const QJsonObject &pins, bool water) {
    const auto header = arduino::unoPinsHeader(pins, water).toUtf8();
    if (header.isEmpty()) return;
    QFileDialog dialog(this, "Сохранить пины робота", UserPaths::programSuggestion("RoboMostPins.h"), "Заголовок C++ (*.h)");
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix("h");
    if (dialog.exec() != QDialog::Accepted) return;
    QSaveFile output(dialog.selectedFiles().value(0));
    if (!output.open(QIODevice::WriteOnly) || output.write(header) != header.size() || !output.commit())
        QMessageBox::warning(this, studio::Localization::text("Сохранение пинов"), output.errorString());
}

void MainWindow::configureUnoPins(int id) {
    if (m_running || buildBusy() || !m_unoProcesses.isEmpty()) return;
    const auto config = m_world->robotConfig(id);
    if (!UnoRobotGeometry::matches(config)) return;
    QJsonObject pins = config.value("arduinoPins").toObject();
    if (!editUnoPins(pins, this)) return;
    auto changed = config;
    changed["arduinoPins"] = pins;
    if (m_canvas->applyRobotConfiguration(id, changed)) {
        m_dirty = true;
        captureSharedScene();
        refreshConfiguration();
    }
}

int MainWindow::unoRobotForProgram(const QString &reference) const {
    if (reference.isEmpty()) return -1;
    const auto matches = [this, &reference](int id, const QString &path) {
        return !path.isEmpty() && QFileInfo(path).absoluteFilePath() == reference &&
               UnoRobotGeometry::matches(m_world->robotConfig(id));
    };
    if (matches(m_contextRobot, m_programs.value(m_contextRobot))) return m_contextRobot;
    for (auto it = m_programs.cbegin(); it != m_programs.cend(); ++it)
        if (matches(it.key(), it.value())) return it.key();
    return -1;
}

bool MainWindow::editUnoPins(QJsonObject &pins, QWidget *parent) {
    arduino::normalizeUnoPins(pins, &pins);
    QDialog dialog(parent);
    dialog.setWindowTitle(studio::Localization::text("Пины Arduino Uno"));
    dialog.setObjectName("uno2DPinsDialog");
    dialog.resize(480, 670);
    auto *layout = new QVBoxLayout(&dialog);
    auto *hint = new QLabel(studio::Localization::text("Выбери контакты. При запуске RoboMost подставит их в RoboMostPins.h."), &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto *panel = new QWidget(scroll);
    auto *body = new QVBoxLayout(panel);
    QMap<QString,QComboBox *> controls;
    QList<QPair<QString, QComboBox *>> signalsForMap;
    const auto syncChoices = [&] {
        QSet<QString> assigned;
        for (auto *box : controls)
            if (!box->currentData().toString().isEmpty()) assigned.insert(box->currentData().toString());
        for (auto *box : controls) {
            auto *model = qobject_cast<QStandardItemModel *>(box->model());
            if (!model) continue;
            for (int i = 1; i < box->count(); ++i)
                model->item(i)->setEnabled(i == box->currentIndex() || !assigned.contains(box->itemData(i).toString()));
        }
    };
    for (const auto &device : arduino::unoDevices()) {
        auto *group = new QGroupBox(device.label, panel);
        auto *form = new QFormLayout(group);
        for (const auto &signal : device.connections) {
            auto *box = new QComboBox(group);
            box->setObjectName("unoPin_" + signal.id);
            box->addItem(studio::Localization::text("Не подключён"), QString());
            for (const auto &pin : signal.choices) box->addItem(pin, pin);
            box->setCurrentIndex(box->findData(pins.value(signal.id).toString()));
            controls.insert(signal.id, box);
            signalsForMap.append({device.label + " · " + signal.label, box});
            form->addRow(signal.label, box);
            connect(box, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, syncChoices);
        }
        body->addWidget(group);
    }
    scroll->setWidget(panel);
    auto *tabs = new QTabWidget(&dialog);
    auto *map = new PortMapWidget(tabs);
    tabs->addTab(map, Localization::text("Подключения"));
    tabs->addTab(scroll, Localization::text("Сигналы устройств"));
    layout->addWidget(tabs, 1);
    const auto loadMap = [map, signalsForMap] { map->loadPins(signalsForMap); };
    connect(tabs, &QTabWidget::currentChanged, &dialog, [loadMap](int index) { if (index == 0) loadMap(); });
    loadMap();
    syncChoices();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Apply)->setText(studio::Localization::text("Применить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
    auto *exportButton = buttons->addButton(studio::Localization::text("Скачать RoboMostPins.h…"), QDialogButtonBox::ActionRole);
    const auto selectedPins = [&] {
        QJsonObject selected;
        for (auto it = controls.cbegin(); it != controls.cend(); ++it)
            selected[it.key()] = it.value()->currentData().toString();
        return selected;
    };
    connect(exportButton, &QPushButton::clicked, &dialog, [&] { exportUnoHeader(selectedPins()); });
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return false;
    pins = selectedPins();
    return true;
}

QString MainWindow::resolveArduinoSketch(const QString &reference, QString *error) {
    const QFileInfo source(reference);
    if (source.isFile() && source.suffix().compare("ino", Qt::CaseInsensitive) == 0) return source.absoluteFilePath();
    if (source.suffix().compare("rmcircuit", Qt::CaseInsensitive) != 0) {
        if (error) *error = QStringLiteral("Выбери скетч .ino или проект Arduino .rmcircuit.");
        return {};
    }
    arduino::CircuitDocument document;
    const auto activeFile = m_arduino ? m_arduino->projectPath() : QString();
    const auto full = source.absoluteFilePath();
    if (m_arduino && (activeFile == full || m_arduinoDraft == full)) document = m_arduino->document();
    else if (!arduino::CircuitDocument::load(full, &document, error)) return {};
    return arduino::stageSketch(document, appData("robot-sketch-cache"), error);
}

bool MainWindow::arduinoSceneProgramActive() const {
    if (!m_arduino || m_arduinoSceneProgram.isEmpty()) return false;
    const auto path = m_arduino->projectPath();
    return path.isEmpty() ? m_arduinoDraft == m_arduinoSceneProgram : QFileInfo(path).absoluteFilePath() == m_arduinoSceneProgram;
}

void MainWindow::openCircuitRobotModel(bool threeDimensional) {
    if (!m_arduino) return;
    const bool water = arduinoSceneProgramActive() && m_arduinoSceneWater;
    if (!threeDimensional && (water || waterWorkspaceActive())) return;
    if (threeDimensional ? !InstalledComponents::availableIn3D("UNO", water) :
                          !InstalledComponents::available(InstalledComponents::Component::Uno)) return;
    auto reference = m_arduino->projectPath();
    if (threeDimensional && arduinoSceneProgramActive()) {
        m_arduinoModelReturn = m_stack->currentWidget() == m_arduino;
        if (water) {
            openWaterPolygons();
            setWindowTitle("RoboMost");
            return;
        }
        const QSignalBlocker guard(m_workspace);
        m_workspace->setCurrentWidget(m_simulation3D);
        m_stack->setCurrentIndex(1);
        setWindowTitle("RoboMost");
        return;
    }
    if (!reference.endsWith(".rmcircuit", Qt::CaseInsensitive)) {
        if (m_arduinoDraft.isEmpty())
            m_arduinoDraft = QDir(appData("robot-sketch-links/" + arduino::CircuitDocument::newId())).filePath("Скетч.rmcircuit");
        reference = m_arduinoDraft;
        QString error;
        if (!QDir().mkpath(QFileInfo(reference).absolutePath()) || !m_arduino->document().save(reference, &error)) {
            QMessageBox::warning(this, studio::Localization::text("Скетч Arduino"), error.isEmpty() ? studio::Localization::text("Не удалось сохранить черновик скетча.") : error);
            return;
        }
    }
    const int id = unoRobotForProgram(reference);
    const auto pins = id >= 0 ? m_world->robotConfig(id).value("arduinoPins").toObject() :
                                arduinoSceneProgramActive() ? m_arduinoCodePins : QJsonObject{};
    sendArduinoSketch(reference, threeDimensional, pins);
}

void MainWindow::returnToArduinoFromModel() {
    if (!m_arduinoModelReturn || !m_arduino || m_stack->currentWidget() != m_workspace) return;
    if (m_workspace->currentWidget() == m_simulation3D && isFullScreen()) {
        if (property("simulation3DWasMaximized").toBool()) showMaximized();
        else showNormal();
    }
    showArduinoCircuits({}, arduinoSceneProgramActive() && m_arduinoSceneWater);
}

void MainWindow::sendArduinoSketch(const QString &reference, bool threeDimensional, const QJsonObject &pins) {
    const bool water = waterWorkspaceActive();
    if (!threeDimensional && water) return;
    if (threeDimensional ? !InstalledComponents::availableIn3D("UNO", water) :
                          !InstalledComponents::available(InstalledComponents::Component::Uno)) return;
    QString error;
    if (resolveArduinoSketch(reference, &error).isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Программа Arduino"), error);
        return;
    }
    const auto source = QFileInfo(reference).absoluteFilePath();
    const bool fromArduino = m_stack->currentWidget() == m_arduino;
    if (m_running || buildBusy() || !m_unoProcesses.isEmpty()) stop();
    if (threeDimensional) {
        m_simulation3D->attachArduinoSketch(source, pins);
        {
            const QSignalBlocker guard(m_workspace);
            m_workspace->setCurrentWidget(m_simulation3D);
        }
        if (fromArduino) m_arduinoModelReturn = true;
        m_stack->setCurrentIndex(1);
        updateWorkspaceVisibility();
        return;
    }
    int selected = m_robotCombo->currentIndex() < 0 ? -1 : m_robotCombo->currentData().toInt();
    if (!UnoRobotGeometry::matches(m_world->robotConfig(selected))) {
        selected = -1;
        for (const auto &item : m_world->scene().value("robots").toArray()) {
            const auto robot = item.toObject();
            if (UnoRobotGeometry::matches(robot)) { selected = robot["id"].toInt(-1); break; }
        }
    }
    if (selected < 0) {
        auto config = UnoRobotGeometry::configuration(0);
        if (!pins.isEmpty()) config["arduinoPins"] = pins;
        selected = m_world->addRobot(config);
        if (selected < 0) {
            QMessageBox::information(this, studio::Localization::text("2D-модель"), studio::Localization::text("Освободи место для Arduino Uno на поле."));
            return;
        }
    }
    if (fromArduino) m_arduinoModelReturn = true;
    m_stack->setCurrentIndex(1);
    refreshRobots();
    m_robotCombo->setCurrentIndex(m_robotCombo->findData(selected));
    bindArduinoSketch(selected, source, false);
    m_workspace->setCurrentIndex(1);
    m_robotPanel->setCurrentWidget(m_robotConfiguration);
    m_robotProgramPanel->show();
}

void MainWindow::bindArduinoSketch(int id, const QString &reference, bool edit) {
    if (m_projectDir.isEmpty()) m_projectDir = projectWorkspace();
    m_programs[id] = reference;
    m_programKinds[id] = "ino";
    m_programScopes[id] = QFileInfo(reference).absolutePath();
    m_blockProjects.remove(id);
    m_pendingImportedBlocks.remove(id);
    m_contextRobot = -1;
    switchProgramContext(id);
    if (!m_sourceFiles.contains(reference)) m_sourceFiles.append(reference);
    m_dirty = true;
    captureSharedScene();
    refreshFiles();
    refreshConfiguration();
    if (edit) {
        if (reference.endsWith(".ino", Qt::CaseInsensitive)) m_workspace->setCurrentIndex(0);
        else openArduinoRobotCode(reference, m_world->robotConfig(id)["arduinoPins"].toObject());
    }
}

void MainWindow::openArduinoRobotCode(const QString &reference, const QJsonObject &pins, bool water,
                                     bool from3D, const QString &robotId) {
    const auto full = QFileInfo(reference).absoluteFilePath();
    if (full.endsWith(".rmcircuit", Qt::CaseInsensitive)) {
        if (m_arduino && (m_arduino->projectPath() == full || m_arduinoDraft == full)) showArduinoCircuits({}, from3D && water);
        else showArduinoCircuits(full, from3D && water);
        if (m_arduino && m_stack->currentWidget() == m_arduino &&
            (m_arduino->projectPath() == full || m_arduinoDraft == full)) {
            m_arduinoCodePins = pins;
            m_arduinoSceneProgram = from3D ? full : QString{};
            m_arduinoSceneRobotId = robotId;
            m_arduinoSceneWater = water;
            m_arduino->showCode();
        }
        return;
    }
    if (!full.endsWith(".ino", Qt::CaseInsensitive)) return;
    if (m_folderProject || !m_standaloneProgram.isEmpty()) {
        if (!QFileInfo(full).isFile()) return;
        rememberProgramController(full, "UNO");
        m_stack->setCurrentWidget(m_workspace);
        openSource(full, from3D ? QString("UNO") : QString());
        if (auto *tab = m_editors->currentWidget(); tab && tab->property("path").toString() == full && from3D) {
            tab->setProperty("robot3D", robotId);
            tab->setProperty("water3D", water);
        }
        updateWorkspaceVisibility();
        return;
    }
    for (auto *widget : m_editors->findChildren<CodeEditor *>()) {
        if (from3D || widget->property("path").toString() != full || m_programs.value(m_contextRobot) != full) continue;
        m_stack->setCurrentIndex(1);
        m_workspace->setCurrentIndex(0);
        m_editors->setCurrentWidget(widget);
        return;
    }
    for (auto *existing : findChildren<QDialog *>("unoSketchEditorDialog")) {
        auto *dialog = static_cast<RobotSketchDialog *>(existing);
        if (dialog->path != full) continue;
        dialog->context(pins, water, from3D, robotId);
        dialog->show();
        dialog->raise();
        dialog->activateWindow();
        return;
    }
    QFile file(full);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) {
        QMessageBox::warning(this, studio::Localization::text("Скетч Arduino"), studio::Localization::text("Не удалось открыть скетч: ") + full);
        return;
    }
    auto *dialog = new RobotSketchDialog(this, full);
    dialog->editor->setSource(QString::fromUtf8(file.readAll()));
    dialog->editor->markSaved();
    auto *layout = new QVBoxLayout(dialog);
    auto *tools = new QHBoxLayout;
    layout->addLayout(tools);
    const auto add = [&](const QString &caption, auto action) {
        auto *button = new QPushButton(caption, dialog);
        tools->addWidget(button);
        connect(button, &QPushButton::clicked, dialog, action);
        return button;
    };
    auto *saveButton = add("Сохранить .ino", [dialog] { dialog->save(); });
    saveButton->setShortcut(QKeySequence::Save);
    add("Устройства и порты…", [this, dialog] {
        if (dialog->from3D) {
            m_simulation3D->editProgramPorts(dialog->path, "UNO", dialog->robotId, dialog->water, dialog);
            return;
        }
        const int id = unoRobotForProgram(dialog->path);
        if (id >= 0) {
            configureUnoPins(id);
            dialog->pins = m_world->robotConfig(id).value("arduinoPins").toObject();
        } else {
            editUnoPins(dialog->pins, dialog);
        }
    })->setObjectName("unoSketchDevicesPortsButton");
    connect(m_simulation3D, &Simulation3DPage::editorPinsChanged, dialog,
            [dialog](const QString &path, const QString &id, const QJsonObject &pins) {
        if (dialog->from3D && dialog->path == path && dialog->robotId == id) dialog->pins = pins;
    });
    dialog->send2D = add("В 2D-модель", [this, dialog, full] {
        if (!dialog->editor->isModified() || dialog->save()) {
            sendArduinoSketch(full, false, dialog->pins);
            dialog->close();
        }
    });
    dialog->send3D = add("В 3D-модель", [this, dialog, full] {
        if (dialog->from3D) {
            const QSignalBlocker guard(m_workspace);
            m_workspace->setCurrentWidget(m_simulation3D);
            m_stack->setCurrentIndex(1);
            updateWorkspaceVisibility();
        } else sendArduinoSketch(full, true, dialog->pins);
        dialog->hide();
    });
    add("Скачать RoboMostPins.h…", [this, dialog] { exportUnoHeader(dialog->pins, dialog->water); });
    tools->addStretch();
    layout->addWidget(dialog->editor, 1);
    dialog->context(pins, water, from3D, robotId);
    dialog->show();
}

bool MainWindow::confirmArduinoRobotEditors() {
    for (auto *widget : findChildren<QDialog *>("unoSketchEditorDialog"))
        if (!static_cast<RobotSketchDialog *>(widget)->confirmChanges()) return false;
    return true;
}

void MainWindow::startUnoProcess(int id, const QString &reference, bool compileOnly) {
    QString error;
    const auto source = resolveArduinoSketch(reference, &error);
    const QDir runtime(QDir(ApplicationPaths::dataDirectory()).filePath("runtime/zmrobo3d"));
    const auto node = ApplicationPaths::nodeExecutable(runtime);
    const auto script = runtime.filePath("arduino-robot-host.cjs");
    if (source.isEmpty() || node.isEmpty() || !QFileInfo::exists(node) || !QFileInfo::exists(script)) {
        log(source.isEmpty() ? error : studio::Localization::text("В установке RoboMost отсутствует среда запуска Arduino."));
        m_stateLabel->setText(studio::Localization::text("Ошибка Arduino"));
        return;
    }
    auto *process = new QProcess(this);
    process->setObjectName("unoRuntimeProcess");
    if (compileOnly) m_unoCompiler = process;
    else m_unoProcesses[id] = process;
    QJsonObject buffers;
    const auto folder = QFileInfo(source).absolutePath() + QDir::separator();
    for (auto *edit : findChildren<CodeEditor *>()) {
        const auto path = edit->property("path").toString();
        if (edit->isModified() && QDir::toNativeSeparators(path).startsWith(QDir::toNativeSeparators(folder)))
            buffers.insert(QDir::toNativeSeparators(path), edit->source());
    }
    const QJsonObject request{{"kind","start"},{"source",QDir::toNativeSeparators(source)},{"compileOnly",compileOnly},
        {"pins",m_world->robotConfig(id).value("arduinoPins")},{"buffers",buffers}};
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.remove("NODE_OPTIONS");
    environment.remove("NODE_PATH");
    ApplicationPaths::useBundledAvrHelper(environment);
    process->setProcessEnvironment(environment);
    const auto current = [this, process, id, compileOnly] {
        return compileOnly ? m_unoCompiler == process : m_unoProcesses.value(id) == process;
    };
    const auto finish = [this, process, current, id, compileOnly](bool success) {
        if (!current()) { process->deleteLater(); return; }
        if (compileOnly) {
            m_unoCompiler.clear();
            m_stateLabel->setText(success ? studio::Localization::text("Скетч Uno скомпилирован") : studio::Localization::text("Ошибка сборки Arduino"));
        } else {
            m_unoProcesses.remove(id);
            m_world->applyArduinoFrame(id, QJsonArray{0,0}, QJsonArray{QJsonValue(),QJsonValue()});
            if (m_unoProcesses.isEmpty() && m_processes.isEmpty() && !m_python->running()) {
                stop();
                m_stateLabel->setText(success ? studio::Localization::text("Скетч завершён") : studio::Localization::text("Ошибка Arduino"));
            }
        }
        process->deleteLater();
        syncWorkspaceLanguage();
    };
    connect(process, &QProcess::started, this, [process,request] { processMessage(process,request); });
    connect(process, &QProcess::readyReadStandardOutput, this, [this,process,current,id] {
        while (process->canReadLine()) {
            const auto event = QJsonDocument::fromJson(process->readLine(1048576)).object();
            if (!current()) continue;
            const auto kind = event.value("kind").toString();
            if (kind == "log") log(event.value("text").toString());
            else if (kind == "error") { process->setProperty("unoFailed",true); log(event.value("text").toString()); }
            else if (kind == "compiled") process->setProperty("unoCompiled",true);
            else if (kind == "started") m_stateLabel->setText(m_running ? studio::Localization::text("Arduino Uno · выполнение в 2D") : studio::Localization::text("Пауза"));
            else if (kind == "arduinoFrame") {
                m_world->applyArduinoFrame(id,event.value("motors").toArray(),event.value("servos").toArray());
                if (m_unoFrameClock && m_running) m_world->step(std::clamp(event.value("cycles").toDouble() / 16000000., 0., .02));
                auto response = m_world->arduinoSensors(id);
                response["kind"] = "arduinoFrameReply";
                response["id"] = event.value("id");
                processMessage(process,response);
            }
        }
    });
    connect(process, &QProcess::readyReadStandardError, this, [this,process,current] {
        const auto error = process->readAllStandardError();
        if (current() && !error.isEmpty()) log(QString::fromUtf8(error));
    });
    connect(process, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this, [=](int exitCode, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit && exitCode == 0 && !process->property("unoFailed").toBool() &&
               (!compileOnly || process->property("unoCompiled").toBool()));
    });
    connect(process,&QProcess::errorOccurred,this,[this,process,finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) { log(process->errorString()); finish(false); }
    });
    m_stateLabel->setText(studio::Localization::text("Сборка скетча для Arduino Uno…"));
    process->start(node,{script,appData("simulator2d")});
    syncWorkspaceLanguage();
}

void MainWindow::pauseUnoProcesses(bool paused) {
    for (auto *process : m_unoProcesses) processMessage(process,{{"kind","pause"},{"value",paused}});
}

void MainWindow::stopUnoProcesses() {
    auto processes = m_unoProcesses.values();
    if (m_unoCompiler) processes.append(m_unoCompiler);
    m_unoCompiler.clear();
    m_unoProcesses.clear();
    m_unoFrameClock = false;
    for (auto *process : processes) {
        if (process->state() == QProcess::NotRunning) { process->deleteLater(); continue; }
        processMessage(process,{{"kind","stop"}});
        process->closeWriteChannel();
        QTimer::singleShot(1500, process, [process] { if (process->state() != QProcess::NotRunning) process->kill(); });
    }
}
}
