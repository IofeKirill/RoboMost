#include "Localization.h"
#include "EV3PythonCompiler.h"
#include "../device/NXTSetupDialog.h"
#include "MainWindow.h"
#include "../ui/PortMapWidget.h"
#include "UserPaths.h"
#include "InstalledComponents.h"
#include "PythonRunner.h"
#include "PythonPortDeclarations.h"
#include "ProgramPortNames.h"
#include "ProgramDevices.h"
#include "Simulation3DPage.h"
#include "ControllerProfile.h"
#include "E6CProgram.h"
#include "InstalledComponents.h"
#include "NXCCompiler.h"
#include "EV3BasicCompiler.h"
#include "../ui/MotorRoles.h"
#include "../arduino/UnoRobotWiring.h"
#include "../sim/World.h"
#include "../sim/Canvas.h"
#include "../sim/ZMRobotData.h"
#include "../sim/LegoModelData.h"
#include "../sim/UnoRobotGeometry.h"
#include "../blocks/BlocksEditor.h"
#include "../blocks/ZmVisualController.h"
#include "../device/ZMROBOConnection.h"
#include "../device/EV3Connection.h"
#include "../device/SensorCatalog.h"
#include "../editor/CodeEditor.h"
#include "../editor/CommandCatalog.h"
#include "../ui/CommandFavorites.h"
#include "../ui/CommandBrowser.h"
#include "../ui/Theme.h"
#include "../ui/MemoryGrid.h"
#include "../ui/ZMRobotMemoryExchange.h"
#include "../ui/ScrollSafeSpinBox.h"
#include "../ui/SensorProperties.h"
#include "../device/SensorGeometry.h"
#include "../arduino/CircuitWorkspace.h"
#include "../arduino/ArduinoReference.h"
#include "../arduino/SchematicWorkspace.h"
#include <QtWidgets>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <utility>

namespace studio {
QString MainWindow::activePlatform() const {
    if (activeE6Visual()) return "zmrobo";
    if (const auto *diagram = activeDiagramEditor())
        return diagram->project().value("platform").toString("ev3");
    if (m_workspace && m_workspace->currentIndex() == 0 && !activeProgramPath().isEmpty())
        return editorRobotProfile(editor()).value("platform").toString("ev3");
    const int id = m_contextRobot >= 0 ? m_contextRobot : m_robotCombo && m_robotCombo->currentIndex() >= 0 ? m_robotCombo->currentData().toInt() : 0;
    return m_world->robotConfig(id).value("platform").toString("ev3");
}

QString MainWindow::activeLanguage() const {
    if (activeE6Visual()) return "python";
    if (const auto *diagram = activeDiagramEditor()) {
        const auto project = diagram->project();
        if (project.value("controller") == "IQ2") return project.value("codeLanguage").toString("cpp");
        return project.value("language").toString("cpp");
    }
    const auto path = activeProgramPath();
    if (!path.isEmpty() && VisualProgram::fileKind(path).isEmpty())
        return ControllerProfile::sourceKind(path);
    return ControllerProfile::language(m_world->robotConfig(m_contextRobot));
}

QJsonObject MainWindow::editorRobotProfile(const CodeEditor *code) const {
    const auto *visual = activeE6Visual();
    if (const auto *diagram = visual ? visual : activeDiagramEditor()) {
        const auto project = diagram->project();
        const auto controller = project.value("controller");
        if (!editing3DProgram()) {
            const int id = diagram == m_blocks ? m_contextRobot
                : robotBoundToProgram2D(diagram->property("path").toString());
            const auto robot = m_world->robotConfig(id);
            if (robot.value("controller") == controller) return robot;
        }
        QJsonObject profile{{"platform", project.value("platform")}, {"controller", controller}};
        if (controller == "SPIKE") ControllerProfile::setSpikeProfile(profile, project.value("spikeProfile").toString());
        return profile;
    }
    if (code) {
        const auto path = QFileInfo(code->property("path").toString()).absoluteFilePath();
        for (auto it = m_programs.cbegin(); it != m_programs.cend(); ++it)
            if (!it.value().isEmpty() && QFileInfo(it.value()).absoluteFilePath() == path)
                return m_world->robotConfig(it.key());
        auto controller = programController(path);
        if (controller.isEmpty()) controller = code->property("controller3D").toString();
        if (controller.isEmpty()) controller = m_defaultProgramController;
        if (controller.isEmpty() && ControllerProfile::sourceKind(path) == "python") {
            const auto context = m_world->robotConfig(m_contextRobot);
            if (ControllerProfile::ev3Python(context, path) || ControllerProfile::python(context) ||
                context.value("controller") == "IQ2") return context;
            controller = "E6";
        }
        if (!controller.isEmpty()) {
            const bool zm = ZMRobotData::supportedController(controller);
            QJsonObject profile{{"platform", zm ? "zmrobo" : controller == "UNO" ? "arduino" : VexIQ::isController(controller) ? "vex" : "ev3"}, {"controller", controller}};
            if (VexIQ::matches(profile)) {
                if (m_simulation3D && !code->property("controller3D").toString().isEmpty()) {
                    const auto id = m_simulation3D->boundRobotId(path, code->property("robot3D").toString());
                    const auto configured = m_simulation3D->portsRobotConfiguration(id);
                    if (configured.value("controller") == controller) return configured;
                }
                return ProgramDevices::apply(profile, ProgramDevices::readText(code->source(),
                    ControllerProfile::sourceKind(path) == "python"));
            }
            if (controller == "SPIKE") {
                const auto configured = m_world->robotConfig(m_contextRobot);
                if (configured.value("controller") == "SPIKE") {
                    ControllerProfile::setSpikeProfile(profile, ControllerProfile::spikeProfile(configured));
                } else {
                    static const QRegularExpression pybricksImport(
                        R"((?:^|\n)[ \t]*(?:from[ \t]+pybricks\.|import[ \t]+pybricks(?:\b|\.)))");
                    if (pybricksImport.match(code->source()).hasMatch())
                        ControllerProfile::setSpikeProfile(profile, code->source().contains("EssentialHub")
                            ? QStringLiteral("pybricks-essential") : QStringLiteral("pybricks-prime"));
                }
            }
            return profile;
        }
    }
    const auto robot = m_world->robotConfig(m_contextRobot);
    if (robot.isEmpty() && !m_defaultProgramController.isEmpty()) {
        const auto &controller = m_defaultProgramController;
        const bool zm = ZMRobotData::supportedController(controller);
        return {{"platform", zm ? "zmrobo" : controller == "UNO" ? "arduino" : VexIQ::isController(controller) ? "vex" : "ev3"}, {"controller", controller}};
    }
    return robot;
}

bool MainWindow::buildBusy() const {
    return m_ev3Connecting || m_builder->busy() || m_vexBuilder || m_zmBuilder ||
           (m_nxcBuilder && m_nxcBuilder->state() != QProcess::NotRunning) || m_unoCompiler;
}

bool MainWindow::programCompatible(int id) const {
    const auto robot = m_world->robotConfig(id);
    const auto kind = m_programKinds.value(id, m_programs.value(id).isEmpty() ? "field" : ControllerProfile::sourceKind(m_programs.value(id)));
    if (kind == "field") return true;
    const auto controller = programController(robotProgramFile(id));
    if (!controller.isEmpty() && controller.compare(robot.value("controller").toString("EV3"), Qt::CaseInsensitive) != 0)
        return false;
    if (!VisualProgram::isVisual(kind)) {
        if (!ControllerProfile::acceptsText(robot, kind)) return false;
        if (kind == "python") {
            const auto path = QFileInfo(m_programs.value(id)).absoluteFilePath();
            for (auto *editor : findChildren<CodeEditor *>())
                if (QFileInfo(editor->property("path").toString()).absoluteFilePath() == path)
                    return ControllerProfile::pythonCompatible(robot, editor->source());
            QFile input(path);
            if (input.open(QIODevice::ReadOnly)) return ControllerProfile::pythonCompatible(robot, QString::fromUtf8(input.readAll()));
        }
        return true;
    }
    if (m_blockProgramFiles.contains(id)) {
        if (kind != "diagram") return true;
        const auto target = robot.value("controller").toString("EV3");
        if (target == "SPIKE")
            return m_blockProjects.value(id).value("spikeProfile") == ControllerProfile::spikeProfile(robot);
        return VisualProgram::supportsDiagram(target);
    }
    const auto project = id == m_contextRobot && m_blocks ? m_blocks->project() : m_blockProjects.value(id);
    return VisualProgram::kind(project) == kind && project["controller"].toString("EV3") == robot["controller"].toString("EV3");
}

void MainWindow::compileNXCBrick(bool uploadAfterBuild) {
    if (buildBusy() || !programCompatible(m_contextRobot) || !saveSources()) return;
    QString error; const auto compiler = NXCCompiler::brickCompiler(&error);
    if (compiler.isEmpty()) { log(error + studio::Localization::text("\nПроверяем программу для 2D.")); buildOnly(); return; }
    const auto active = activeProgramPath();
    const auto source = active.endsWith(".nxc", Qt::CaseInsensitive) ? active : m_programs.value(m_contextRobot, m_entry);
    if (!QFileInfo(source).isFile()) { log(studio::Localization::text("Открой программу NXC.")); return; }
    stop(); const auto directory = QDir(m_projectDir).filePath(".build/nxt"); QDir().mkpath(directory);
    const auto resultName = UserPaths::isDraftProject(m_projectPath)
        ? QStringLiteral("Untitled.rxe") : QString("robot-%1.rxe").arg(m_contextRobot + 1);
    const auto result = QDir(directory).filePath(resultName);
    QFile::remove(result);
    const auto robotId=m_contextRobot; const auto configAtBuild=m_world->robotConfig(robotId); const auto project=m_projectDir; QFile originalSource(source); originalSource.open(QIODevice::ReadOnly); const auto sourceBytes=originalSource.readAll();
    auto *process = new QProcess(this); m_nxcBuilder = process; process->setProcessChannelMode(QProcess::MergedChannels); process->setWorkingDirectory(m_projectDir);
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process] { log(QString::fromUtf8(process->readAllStandardOutput())); });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this, process, result, uploadAfterBuild, robotId, configAtBuild, project, source, sourceBytes](int code, QProcess::ExitStatus status) {
        const bool cancelled = process->property("cancelled").toBool();
        QFile artifact(result); const bool validRXE=artifact.open(QIODevice::ReadOnly)&&artifact.read(16).startsWith("MindstormsNXT");
        QFile currentSource(source); currentSource.open(QIODevice::ReadOnly);
        bool edited=false;for(int i=0;i<m_editors->count();++i){auto *ed=qobject_cast<CodeEditor*>(m_editors->widget(i));if(ed&&ed->isModified())edited=true;}
        const auto active = activeProgramPath();
        const auto currentPath = active.endsWith(".nxc", Qt::CaseInsensitive) ? active : m_programs.value(robotId, m_entry);
        const bool current=!edited&&m_world->robotConfig(robotId)==configAtBuild&&robotId==m_contextRobot&&project==m_projectDir&&currentPath==source&&currentSource.readAll()==sourceBytes;
        const bool ok = !cancelled && status == QProcess::NormalExit && code == 0 && validRXE;
        if (m_nxcBuilder == process) m_nxcBuilder.clear();
        if (ok) { log(studio::Localization::text("Программа NXT собрана: ") + result); m_stateLabel->setText(studio::Localization::text("NXC: сборка .rxe завершена")); }
        else if (!cancelled) { log(studio::Localization::text("NBC не собрал программу NXT.")); m_stateLabel->setText(studio::Localization::text("Ошибка NXC")); }
        process->deleteLater(); syncWorkspaceLanguage();
        if(ok&&uploadAfterBuild&&!current)log(studio::Localization::text("После начала сборки программа или настройки изменились. Повтори проверку перед загрузкой."));
        if(ok && uploadAfterBuild && current) { NXTSetupDialog dialog(this,result); dialog.exec(); if(dialog.firmwareChecked && robotId==m_contextRobot && project==m_projectDir){auto config=m_world->robotConfig(robotId);config["nxtEnhancedFirmware"]=dialog.verifiedEnhanced;m_canvas->applyRobotConfiguration(robotId,config);} }
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError code) {
        if (code == QProcess::FailedToStart) { log(process->errorString()); if (m_nxcBuilder == process) m_nxcBuilder.clear(); process->deleteLater(); syncWorkspaceLanguage(); }
    });
    m_stateLabel->setText(studio::Localization::text("Компиляция NXC для NXT…")); process->start(compiler, NXCCompiler::brickArguments(source, result, m_world->robotConfig(m_contextRobot)["nxtEnhancedFirmware"].toBool())); syncWorkspaceLanguage();
}

void MainWindow::returnToHome() {
    if (m_schematic && m_stack->currentWidget() == m_schematic) {
        m_stack->setCurrentIndex(0);
        setWindowTitle("RoboMost");
        return;
    }
    if (m_arduino && m_stack->currentWidget() == m_arduino) {
        emit m_arduino->closeRequested();
        return;
    }
    closeProjectToHome();
}

void MainWindow::closeProjectToHome() {
    if (!maybeSave()) return;
    if (m_folderProject || !m_standaloneProgram.isEmpty()) {
        workspaceProjectClosed();
        resetFileWorkspace({});
        m_output->clear();
        setWindowTitle("RoboMost");
        refreshWelcome();
        m_stack->setCurrentIndex(0);
        updateWorkspaceVisibility();
        return;
    }
    captureSharedScene();
    workspaceProjectClosed();
    stop();
    QScopedValueRollback<bool> loading(m_loading, true);
    m_blocks->setActive(false); CommandBrowser::clearHelp(this);
    clearEditors(true); m_contextRobot = -1;
    m_entry.clear(); m_projectPath.clear(); m_fieldPath.clear(); m_projectDir.clear(); m_kind = "field";
    m_blocks->setProject(BlocksEditor::emptyProject());
    restoreSharedScene();
    m_dirty = false; m_output->clear(); setWindowTitle("RoboMost");
    refreshWelcome(); m_stack->setCurrentIndex(0); updateWorkspaceVisibility();
}

void MainWindow::switchProgramContext(int id) {
    if (m_loading || id == m_contextRobot || m_world->robotConfig(id).isEmpty()) return;
    if (restoreSharedEditorForRobot(id)) return;
    QScopedValueRollback<bool> loading(m_loading, true);
    if (m_contextRobot >= 0 && VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot)) {
        QString error;
        if (m_blocks->isReady() && (!m_blocks->flush(&error) || (!m_blocks->cppSource().trimmed().isEmpty() && m_blocks->errors().isEmpty() && !prepareBlocksSource(m_blocks->cppSource())))) {
            log(error); QSignalBlocker block(m_robotCombo); m_robotCombo->setCurrentIndex(m_robotCombo->findData(m_contextRobot)); m_canvas->setSelectedRobot(m_contextRobot); return;
        }
        m_blockProjects[m_contextRobot] = m_blocks->project();
        if (!m_blocks->errors().isEmpty()) m_programs.remove(m_contextRobot);
    }
    m_blocks->setActive(false); CommandBrowser::clearHelp(this);
    m_contextRobot = id;
    m_entry = m_programs.value(id);
    m_kind = m_programKinds.value(id, m_entry.isEmpty() ? "field" : ControllerProfile::sourceKind(m_entry));
    const auto robot = m_world->robotConfig(id);
    m_blocks->setRobotConfiguration(robot);
    if (VisualProgram::isVisual(m_kind)) m_blocks->setProject(m_blockProjects.value(id, BlocksEditor::emptyProject(robot["controller"].toString("EV3"))));
    else if (m_workspace->currentIndex() != 1 && !m_entry.isEmpty() &&
             QFileInfo::exists(m_entry) && !m_entry.endsWith(".rmcircuit", Qt::CaseInsensitive))
        openSource(m_entry);
    syncWorkspaceLanguage(); refreshPlatformCommands();
    m_blocks->setActive(m_stack->currentIndex() == 1 && VisualProgram::isVisual(m_kind));
    const bool zm = activePlatform() == "zmrobo";
    m_blocks->setDeviceConnected(zm ? m_zmDevice->isConnected() : m_device->isConnected(), zm ? m_zmDevice->name() : m_device->name());
    updateWorkspaceVisibility();
}

void MainWindow::programFinished() {
    if (!m_processes.isEmpty() || m_python->running() || !m_unoProcesses.isEmpty()) {
        refreshSimulationControls();
        return;
    }
    const bool finishedRelay = m_world->finishRelayAttemptEarly();
    if (!m_running && !finishedRelay) {
        refreshSimulationControls();
        return;
    }
    updateSimulationTimeLabel();
    setPlanarRunning(false);
    m_canvas->setRunning(false);
    m_world->stopAll();
    m_stateLabel->setText(m_simulationErrorLabel->text().isEmpty() ? tr("Программа завершена")
                                                                 : tr("Ошибка выполнения"));
    syncWorkspaceLanguage();
    updateMonitor();
}

void MainWindow::addRobot(const QString &controllerFilter) {
    if (m_running || buildBusy() || !m_unoProcesses.isEmpty()) return;
    if (m_world->scene()["robots"].toArray().size() >= 8) {
        statusBar()->showMessage(studio::Localization::text("На поле допускается до восьми роботов."), 5000);
        return;
    }
    QDialog dlg(this); dlg.setObjectName("addRobotDialog"); dlg.setWindowTitle(studio::Localization::text("Добавить робота"));
    auto *layout = new QVBoxLayout(&dlg); auto *form = new QFormLayout;
    auto *family = new QComboBox; family->addItem("LEGO Mindstorms", "ev3"); family->addItem("ZMROBO", "zmrobo"); family->addItem("Arduino", "arduino"); family->addItem("VEX IQ", "vex");
    using InstalledComponents::Component;
    const Component families[] = {Component::Lego, Component::Zmrobo, Component::Uno, Component::VexIQ};
    int firstAvailable = -1;
    for (int row = 0; row < family->count(); ++row)
        if (InstalledComponents::configureItem(*family, row, families[row]) && firstAvailable < 0)
            firstAvailable = row;
    family->setCurrentIndex(firstAvailable);
    auto *controller = new QComboBox; auto *chassis = new QComboBox;
    family->setObjectName("addRobotPlatform"); controller->setObjectName("addRobotController"); chassis->setObjectName("addRobotChassis");
    form->addRow(studio::Localization::text("Конструктор"), family); form->addRow(studio::Localization::text("Контроллер"), controller); form->addRow(studio::Localization::text("Робот"), chassis); layout->addLayout(form);
    auto fillChassis = [=] {
        chassis->clear();
        if (family->currentData() == "zmrobo") {
            const auto selected = controller->currentData().toString();
            if (selected == "E6") {
                chassis->addItem(studio::Localization::text("E6 — обычная"), "e6-standard");
                chassis->addItem(studio::Localization::text("E6 — спортивная"), "e6-sport");
                chassis->addItem(studio::Localization::text("Автомобиль с рулём"), "car");
            } else if (selected == "M6") {
                chassis->addItem("M6", "m6");
            } else if (selected == "E7") {
                chassis->addItem("E7", "e6-standard");
            }
        } else if (family->currentData() == "arduino") {
            chassis->addItem(studio::Localization::text("Робот с захватом"), "arduino-uno");
        } else if (family->currentData() == "vex") {
            chassis->addItem(studio::Localization::text("Стандартный робот"), "vex-sprint");
        } else {
            chassis->addItem(studio::Localization::text("Двухколёсная"), "standard");
            if (controller->currentData() == "EV3") chassis->addItem(studio::Localization::text("Ралли"), "ev3-rally");
        }
    };
    auto fill = [=] {
        const QSignalBlocker block(controller);
        controller->clear();
        if (family->currentIndex() < 0) {
            chassis->clear();
            return;
        } else if (family->currentData() == "zmrobo")
            for (auto c : {"E6", "M6", "E7"}) controller->addItem(QString(c) + "-RCU", c);
        else if (family->currentData() == "arduino") controller->addItem("Arduino Uno", "UNO");
        else if (family->currentData() == "vex")
            for (const auto *c : {"IQ2", "IQ1"}) controller->addItem(VexIQ::title(c), c);
        else
            for (auto c : {"EV3", "NXT", "SPIKE"}) controller->addItem(c, c);
        int selected = -1;
        for (int row = 0; row < controller->count(); ++row) {
            const auto component = InstalledComponents::forController(controller->itemData(row).toString());
            if (InstalledComponents::configureItem(*controller, row, component) && selected < 0)
                selected = row;
        }
        controller->setCurrentIndex(selected);
        fillChassis();
    };
    if (!controllerFilter.isEmpty()) {
        const auto id = controllerFilter.toUpper();
        const auto component = InstalledComponents::forController(id);
        if (!InstalledComponents::available(component)) {
            statusBar()->showMessage(InstalledComponents::unavailableReason(component), 5000);
            return;
        }
        const auto platform = id == "UNO" ? "arduino" : VexIQ::isController(id) ? "vex" :
                              QStringList{"E6", "M6", "E7"}.contains(id) ? "zmrobo" : "ev3";
        family->setCurrentIndex(family->findData(platform));
        fill();
        const auto index = controller->findData(id);
        if (index >= 0) {
            controller->setCurrentIndex(index);
            family->setEnabled(false);
            controller->setEnabled(false);
            fillChassis();
        }
    } else {
        fill();
    }
    connect(controller, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, fillChassis);
    connect(family, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, fill);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(studio::Localization::text("Добавить")); buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена")); layout->addWidget(buttons);
    buttons->button(QDialogButtonBox::Ok)->setEnabled(firstAvailable >= 0);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept); connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    const int id = addBareRobot2D(controller->currentData().toString(), chassis->currentData().toString());
    if (id < 0) return;
    m_dirty = true;
    refreshRobots();
    m_robotCombo->setCurrentIndex(m_robotCombo->findData(id));
    m_canvas->setSelectedRobot(id);
    m_robotPanel->setCurrentWidget(m_robotConfiguration);
    m_robotProgramPanel->show();
}

int MainWindow::addBareRobot2D(const QString &controller, const QString &chassis, const QString &spikeProfile) {
    if (!InstalledComponents::available(InstalledComponents::forController(controller))) return -1;
    int id = 0;
    for (const auto &value : m_world->scene().value("robots").toArray())
        id = std::max(id, value.toObject().value("id").toInt() + 1);
    QJsonObject robot;
    if (controller == "UNO") {
        robot = UnoRobotGeometry::configuration(id);
        QJsonObject pins;
        for (const auto &device : arduino::unoDevices())
            if (device.key.startsWith("sensor:"))
                for (const auto &signal : device.connections) pins[signal.id] = QString();
        robot["arduinoPins"] = pins;
    } else if (VexIQ::isController(controller)) {
        robot = VexIQ::baseBot(controller, id);
    } else if (controller == "E6" || controller == "M6" || controller == "E7") {
        const auto model = chassis.isEmpty() ? (controller == "M6" ? "m6" : "e6-standard") : chassis;
        robot = ZMRobotData::defaults(controller, model, id);
    } else {
        if (controller == "NXT") robot = LegoModelData::nxtGeometryDefaults();
        if (controller == "SPIKE") {
            robot = LegoModelData::spikeGeometryDefaults();
            if (!spikeProfile.isEmpty()) ControllerProfile::setSpikeProfile(robot, spikeProfile);
            if (robot["spikeModel"] == "Essential") {
                robot["leftPort"] = "A";
                robot["rightPort"] = "B";
                robot["motorTypes"] = QJsonObject{{"A", "medium"}, {"B", "medium"}};
            }
        }
        robot["platform"] = "ev3";
        robot["controller"] = controller;
        robot["name"] = controller + " " + QString::number(id + 1);
        if (chassis == "ev3-rally") robot = rallyRobot(robot);
    }
    if (!VexIQ::isController(controller)) robot["sensors"] = QJsonArray{};
    return m_world->addRobot(robot);
}

void MainWindow::removeSelectedRobot() {
    if (m_running || buildBusy() || !m_unoProcesses.isEmpty() || m_robotCombo->currentIndex() < 0) return;
    const int id = m_robotCombo->currentData().toInt();
    if (!m_world->removeRobot(id)) return;
    m_programs.remove(id);
    m_programKinds.remove(id);
    m_programScopes.remove(id);
    m_blockProjects.remove(id);
    m_blockProgramFiles.remove(id);
    m_pendingImportedBlocks.remove(id);
    m_robotProgramBanks[m_activeRobotBank].remove(id);
    if (m_contextRobot == id) {
        m_contextRobot = -1;
        m_entry.clear();
        m_kind = "field";
        syncWorkspaceLanguage();
    }
    m_dirty = true;
    captureSharedScene();
    syncWorkspaceLanguage();
    refreshConfiguration();
}

QString MainWindow::ZMROBOProgram::filename() const {
    return destination.isEmpty() ? QFileInfo(path).fileName() : destination;
}

BlocksEditor *MainWindow::activeZMVisualForHardware() const {
    if (!m_stack || m_stack->currentIndex() != 1 || editing3DProgram()) return nullptr;
    return activeE6Visual();
}

QString MainWindow::zmroboDiagramProgramName(const QString &diagramPath) const {
    auto name = QFileInfo(diagramPath).completeBaseName();
    if (name.isEmpty()) name = QFileInfo(m_projectPath).completeBaseName();
    if (name.isEmpty()) name = QStringLiteral("program");
    return name + QStringLiteral(".py");
}

void MainWindow::processZMVisual(BlocksEditor *diagram, ZMVisualAction action, QString source,
                                 const QString &disk, const QString &volumeId) {
    if (!diagram || activeZMVisualForHardware() != diagram || buildBusy()) return;
    const bool sending = action != ZMVisualAction::Check;
    const auto controller = diagram->project().value("controller").toString();
    const auto component = InstalledComponents::forController(controller);
    if (!InstalledComponents::available(component)) {
        QMessageBox::information(this, studio::Localization::text("Программа робота"), InstalledComponents::unavailableReason(component));
        return;
    }
    if (!diagram->isReady()) {
        statusBar()->showMessage(studio::Localization::text("Блочный редактор ещё открывается. Дождись появления рабочего поля."), 5000);
        return;
    }
    const auto path = activeProgramPath();
    if (source.isNull()) {
        QString error;
        if (!diagram->flush(&error)) {
            statusBar()->showMessage(error, 9000);
            return;
        }
        if (activeZMVisualForHardware() != diagram || activeProgramPath() != path ||
            diagram->project().value("controller") != controller) return;
        if (!diagram->errors().isEmpty()) {
            statusBar()->showMessage(diagram->errors().join(' '), 9000);
            return;
        }
        source = diagram->cppSource();
    }
    if (sending && (m_zmConnectionDialogOpen || m_zmDevice->busy() || !m_zmPendingProgram.path.isEmpty())) {
        statusBar()->showMessage(studio::Localization::text("Дождись завершения текущей команды ZMROBO."), 4000);
        return;
    }
    if (source.trimmed().isEmpty()) {
        statusBar()->showMessage(studio::Localization::text("В программе нет исполняемых блоков."), 9000);
        return;
    }

    const auto filename = zmroboDiagramProgramName(path);
    QString error;
    if (!m_python->check(filename, source, &error)) {
        QMessageBox::warning(this, "Python", error);
        return;
    }
    if (!sending) {
        log(studio::Localization::text("Python: синтаксис проверен."));
        m_stateLabel->setText(studio::Localization::text("Python: проверка завершена"));
        statusBar()->showMessage(activeDiagramEditor() ? studio::Localization::text("Блок-схема проверена.")
                                                      : studio::Localization::text("Python: проверка завершена"), 5000);
        return;
    }
    const auto validation = ZMROBOConnection::validFileName(filename);
    if (!validation.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Файл для загрузки"), validation);
        return;
    }
    if (action == ZMVisualAction::Upload)
        statusBar()->showMessage(studio::Localization::text("Загрузка «%1» на контроллер…").arg(filename), 6000);
    auto sourcePath = path.isEmpty() ? m_projectPath : path;
    if (sourcePath.isEmpty()) sourcePath = filename;
    if (!disk.isEmpty()) {
        if (!m_zmDevice->uploadToUsb(filename, source, controller, disk, volumeId, sourcePath, {}))
            QMessageBox::warning(this, "ZMROBO", Localization::text("Выбранный USB-диск изменился или отключён. Повтори загрузку."));
        return;
    }
    m_zmPendingProgram = {sourcePath, source, controller, action == ZMVisualAction::Run, {}, filename, {}, "python"};
    connectZMROBO();
}

bool MainWindow::switchZmController(const QString &target, bool forUpload) {
    auto *visual = activeE6Visual();
    auto *code = visual ? nullptr : editor();
    QWidget *tab = visual ? static_cast<QWidget *>(visual) : code;
    const auto path = activeProgramPath();
    const bool embedded = visual && visual == m_blocks;
    if (!tab || (path.isEmpty() && !embedded) || !ControllerProfile::zmDevice(target)) return false;
    const auto profile = editorRobotProfile(code);
    const auto board = profile.value("controller").toString();
    if (!ControllerProfile::zmDevice(board)) return false;
    if (board == target) return true;
    const auto kind = visual ? VisualProgram::kind(visual->project()) : ControllerProfile::sourceKind(path);
    if (!visual && kind != "python" && !ControllerProfile::zmNative(target, kind)) return false;
    const auto current = [&] {
        return activeProgramPath() == path && (visual ? activeE6Visual() == visual : editor() == code) &&
            editorRobotProfile(code).value("controller").toString() == board;
    };
    const auto busy = [&] {
        return m_running || buildBusy() || !m_unoProcesses.isEmpty() || m_zmDevice->running() ||
            m_zmDevice->busy() || !m_zmPendingProgram.path.isEmpty();
    };
    if (busy()) {
        statusBar()->showMessage(Localization::text("Останови программу и дождись завершения сборки или загрузки."), 6500);
        return false;
    }
    const auto required = InstalledComponents::forController(target);
    if (!InstalledComponents::available(required)) {
        QMessageBox::warning(this, "ZMROBO", InstalledComponents::unavailableReason(required));
        return false;
    }
    QString error;
    if (visual && (!visual->isReady() || !visual->flush(&error) || !current())) {
        statusBar()->showMessage(error.isEmpty() ? Localization::text("Дождись открытия программы.") : error, 6500);
        return false;
    }
    const auto project = visual ? visual->project() : QJsonObject{};
    QList<int> bindings;
    const auto &files = visual ? m_blockProgramFiles : m_programs;
    if (!embedded)
        for (auto it = files.cbegin(); it != files.cend(); ++it)
            if (!it.value().isEmpty() && QFileInfo(it.value()) == QFileInfo(path)) bindings.append(it.key());
    const bool three = !embedded && !m_simulation3D->boundRobotName(path).isEmpty();
    const QJsonObject limits{{"controller",target}};
    const int motors = ZMRobotData::motorCount(limits), sensors = ZMRobotData::sensorCount(limits);
    auto cfg = visual ? project.value("deviceConfiguration").toObject()
                      : ProgramDevices::readText(code->source(), kind == "python");
    if (cfg.isEmpty() && (embedded || !bindings.isEmpty())) cfg = ProgramDevices::extract(profile);
    if (visual && cfg.isEmpty() && three) {
        const auto robot = m_simulation3D->portsRobotConfiguration(tab->property("robot3D").toString());
        if (robot.value("controller") == board) cfg = ProgramDevices::extract(robot);
    }
    const auto previous = cfg;
    auto perModel = embedded ? QJsonObject{} : tab->property("zmDeviceProfiles").toJsonObject();
    if (perModel.contains(target)) cfg = perModel.value(target).toObject();
    QStringList warnings;
    cfg = ZmVisualController::devicesFor(cfg, target, warnings);
    const auto text = visual ? visual->cppSource() : code->toPlainText();
    const QRegularExpression uses(R"((?:\bMotor\s+|\bSensor\s+|(?:motor\.|sensor\.)\w+\s*\(\s*)([1-8])\b)",QRegularExpression::CaseInsensitiveOption);
    auto matches = uses.globalMatch(text);
    while (matches.hasNext()) {
        const auto match = matches.next();
        bool sensor = match.captured().startsWith("sensor",Qt::CaseInsensitive);
        if (match.captured(1).toInt() > (sensor ? sensors : motors))
            warnings << (sensor ? "P" : "M") + match.captured(1);
    }
    warnings.removeDuplicates();
    QStringList unsupported;
    if (visual) {
        const auto catalog = [&](const QString &model) {
            QSet<QString> result;
            for (const auto row : textCommandCatalog({{"controller",model},{"platform","zmrobo"}}))
                result.insert(row.toObject().value("id").toString());
            return result;
        };
        auto unavailable = catalog(board);
        unavailable.subtract(catalog(target));
        const QRegularExpression call(R"(\b(\w+\.\w+)\s*\()");
        auto calls = call.globalMatch(text);
        while (calls.hasNext()) {
            const auto id = calls.next().captured(1);
            if (unavailable.contains(id) && !unsupported.contains(id)) unsupported << id;
        }
    }
    const bool review = visual && (!unsupported.isEmpty() || !warnings.isEmpty());
    QString prompt = (forUpload && !review ? Localization::text("Подключён %2. Переключить программу с %1 на %2 и загрузить её?") :
        Localization::text("Сменить контроллер программы с %1 на %2?")).arg(board,target);
    prompt += "\n\n" + (visual ? Localization::text("Блоки и связи сохранятся. Доступны M1–M%1 и P1–P%2.") :
        Localization::text("Текст программы сохранится. Проверь команды и порты. Доступны M1–M%1 и P1–P%2.")).arg(motors).arg(sensors);
    if (!warnings.isEmpty()) prompt += "\n" + Localization::text("Недоступные порты в настройках или коде") + " — " + warnings.join(", ");
    if (!unsupported.isEmpty()) prompt += "\n" + Localization::text("Проверь команды") + " — " + unsupported.join(", ");
    if (embedded) prompt += "\n" + Localization::text("Откроется отдельная копия программы. У модели останется исходная программа.");
    if (three || !bindings.isEmpty() || (!embedded && tab->property("controller3D").isValid()))
        prompt += "\n" + Localization::text("Программа отсоединится от прежних моделей. Сами модели останутся в проекте.");
    if (forUpload && review) prompt += "\n" + Localization::text("Загрузка приостановлена. Проверь программу и повтори загрузку.");
    else if (visual || kind != "python") prompt += "\n" + Localization::text("При загрузке программа будет собрана заново.");
    if (QMessageBox::question(this,"ZMROBO",prompt,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return false;
    if (!current() || busy()) return false;
    perModel[board] = previous;
    if (visual) {
        if (visual->project() != project) {
            statusBar()->showMessage(Localization::text("Программа изменилась. Повтори выбор контроллера."), 6500);
            return false;
        }
        const auto candidate = ZmVisualController::projectFor(project, target, cfg);
        if (!visual->switchZmProject(candidate, embedded, &error)) {
            QMessageBox::warning(this, "ZMROBO", error.isEmpty() ? Localization::text("Не удалось сменить контроллер.") : error);
            return false;
        }
        if (embedded) {
            // Inline programs belong to their 2D robot. Never overwrite another
            // robot's generated Python or change the shared editor's model.
            if (m_projectDir.isEmpty()) m_projectDir = projectWorkspace();
            const auto base = QString("robot-%1-%2").arg(m_contextRobot + 1).arg(target);
            const auto extension = VisualProgram::extension(kind);
            const QDir folder(m_projectDir);
            QString copy = folder.absoluteFilePath(base + extension);
            for (int n = 2; QFileInfo::exists(copy); ++n)
                copy = folder.absoluteFilePath(base + "-" + QString::number(n) + extension);
            QFile file(copy);
            const auto bytes = QJsonDocument(candidate).toJson();
            if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                QMessageBox::warning(this, "ZMROBO", file.errorString());
                return false;
            }
            if (file.write(bytes) != bytes.size() || !file.flush()) {
                error = file.errorString();
                file.remove();
                QMessageBox::warning(this, "ZMROBO", error);
                return false;
            }
            file.close();
            rememberProgramController(copy, target);
            openBlockProgramFile(copy, target);
            if (activeProgramPath() != copy || !activeE6Visual() || activeE6Visual() == m_blocks) return false;
            tab = activeE6Visual();
            setProgramCells(copy, programCells(path, profile.value("cells").toObject()), false);
        }
    }
    if (three) {
        auto state=m_simulation3D->projectState(m_projectDir);
        auto options=state.value("options").toObject();
        auto robots=options.value("participants").toArray();
        for (int i=0;i<robots.size();++i) {
            auto robot=robots.at(i).toObject();
            auto program=robot.value("program").toObject();
            auto ref=program.value("reference").toObject().value("path").toString();
            if (!ref.isEmpty() && QFileInfo(QDir(m_projectDir).absoluteFilePath(ref)) == QFileInfo(path)) {
                robot["program"]=QJsonObject{{"assigned",false}};
                robots[i]=robot;
            }
        }
        options["participants"]=robots;
        state["options"]=options;
        m_simulation3D->setProjectState(state,m_projectDir);
    }
    tab->setProperty("zmDeviceProfiles", perModel);
    tab->setProperty("controller3D",QVariant());
    tab->setProperty("robot3D",QVariant());
    tab->setProperty("water3D",QVariant());
    for (int id : bindings) removeRobotProgram2D(id);
    if (!embedded) {
        rememberProgramController(path,target);
        if (m_defaultProgramController == board && m_sourceFiles.size() <= 1) m_defaultProgramController=target;
    }
    if (code) {
        code->setDeviceConfiguration(cfg);
        code->clearDiagnostics();
    }
    syncWorkspaceLanguage();
    refreshPlatformCommands();
    refreshHardwareControls();
    updateFileWorkspaceControls();
    statusBar()->showMessage("ZMROBO · " + target, 4500);
    if (forUpload && review) {
        QMessageBox::information(this, "ZMROBO", Localization::text("Контроллер изменён. Проверь порты и команды перед повторной загрузкой."));
        return false;
    }
    return true;
}

bool MainWindow::retargetZmUpload(const QString &model, const ZMROBOProgram &program) {
    auto *visual = activeZMVisualForHardware();
    if (program.play || !ControllerProfile::zmDevice(model) ||
        (program.visualLanguage.isEmpty() ? (!editor() || visual) : !visual) ||
        editorRobotProfile(editor()).value("controller").toString() != program.controller) return false;
    auto path = activeProgramPath();
    if (path.isEmpty() && visual == m_blocks && visual) {
        path = program.binary.isEmpty() ? m_projectPath : m_programs.value(m_contextRobot, m_entry);
        if (path.isEmpty() && program.binary.isEmpty()) path = zmroboDiagramProgramName({});
    }
    if (path.isEmpty() || QFileInfo(path) != QFileInfo(program.path)) return false;
    return switchZmController(model, true);
}

void MainWindow::queueZmVisualUpload(const QString &language, const QString &disk, const QString &volumeId) {
    auto *visual = activeZMVisualForHardware();
    if (!visual) return;
    const auto path = activeProgramPath();
    const auto target = visual->project().value("controller").toString();
    // Complete the device dialog first. Never send the source or binary
    // generated before switching, even when both controllers support it.
    QTimer::singleShot(0, this, [this, guard=QPointer<BlocksEditor>(visual), path, target, language, disk, volumeId] {
        const auto current = [&] {
            return guard && activeZMVisualForHardware() == guard && activeProgramPath() == path &&
                guard->project().value("controller").toString() == target;
        };
        QString error;
        if (!current() || !guard->waitForSnapshot(&error) || !current() || !guard->errors().isEmpty()) {
            if (error.isEmpty() && current()) error = guard->errors().join('\n');
            statusBar()->showMessage(error.isEmpty() ? Localization::text("Загрузка отменена.") : error, 9000);
            return;
        }
        if (language == "python")
            processZMVisual(guard, ZMVisualAction::Upload, guard->cppSource(), disk, volumeId);
        else if (ControllerProfile::zmNative(target, language))
            buildE6C(true, guard, disk, volumeId, language);
    });
}

void MainWindow::sendPendingZMROBOProgram() {
    const auto program = std::exchange(m_zmPendingProgram, {});
    if (program.path.isEmpty()) return;
    if (!m_zmDevice->isConnected()) {
        statusBar()->showMessage(studio::Localization::text("Контроллер отключился. Повтори отправку программы."), 9000);
        return;
    }
    const auto transport = m_zmDevice->transport();
    const auto model = m_zmDevice->controllerModel();
    if (!model.isEmpty() && ZMRobotData::supportedController(program.controller) && model != program.controller) {
        if (retargetZmUpload(model, program)) {
            if (!program.visualLanguage.isEmpty()) { queueZmVisualUpload(program.visualLanguage); return; }
            QTimer::singleShot(0, this, [this, model, path=program.path] {
                if (editor() && QFileInfo(activeProgramPath())==QFileInfo(path) &&
                    editorRobotProfile(editor()).value("controller").toString()==model) upload();
            });
        } else statusBar()->showMessage(studio::Localization::text("Загрузка отменена."), 9000);
        return;
    }
    if (program.play && program.destination == "E6Play.py") {
        if (model != "E6" || (transport != ZMROBOConnection::USBSerial && transport != ZMROBOConnection::Bluetooth)) {
            const auto message = Localization::text("Для отладки подключи E6 по USB COM или Bluetooth.");
            log(message);
            statusBar()->showMessage(message, 9000);
            return;
        }
    }
    const auto filename = program.filename();
    if (!program.binary.isEmpty()) m_zmDevice->uploadBinary(filename, program.binary);
    else if (program.play) m_zmDevice->play(filename, program.source, program.path);
    else if (transport == ZMROBOConnection::USBStorage || transport == ZMROBOConnection::Bluetooth)
        m_zmDevice->upload(filename, program.source, program.path);
    else statusBar()->showMessage(studio::Localization::text("Для отправки файла выбери «Загрузка программы»."), 9000);
}

void MainWindow::connectZMROBO(bool usbOnly) {
    if (m_zmConnectionDialogOpen) return;
    if (m_zmDevice->busy()) {
        statusBar()->showMessage(studio::Localization::text("Дождись завершения текущей команды ZMROBO."), 4000);
        return;
    }
    const bool sendingProgram = !usbOnly && !m_zmPendingProgram.path.isEmpty();
    const bool playingProgram = sendingProgram && m_zmPendingProgram.play;
    const bool uploadingProgram = sendingProgram && !playingProgram;
#ifdef Q_OS_WIN
    const QString preferredMethodKey = QStringLiteral("zmrobo/preferredConnection");
    const auto preferredMethod = QSettings().value(preferredMethodKey).toString();
#else
    const QString preferredMethod;
#endif
    const auto currentTransport = m_zmDevice->transport();
    const bool bluetoothConnected = m_zmDevice->isConnected() && currentTransport == ZMROBOConnection::Bluetooth;
    const bool connectedDisk = m_zmDevice->isConnected() && currentTransport == ZMROBOConnection::USBStorage;
    const bool preferBluetooth = bluetoothConnected || (!connectedDisk && preferredMethod == "bluetooth");
    const bool chooseM6Port = playingProgram && m_zmPendingProgram.controller == "M6" &&
                              (connectedDisk || (preferredMethod == "storage" && !bluetoothConnected));
    const bool uploadOverUsb = uploadingProgram && !preferBluetooth;
    const auto sendOnUsbDisk = [this](const QString &address = {}, const QString &identity = {}) {
        const auto program = m_zmPendingProgram;
        if (program.path.isEmpty() || program.play ||
            !m_zmDevice->uploadToUsb(program.filename(), program.source, program.controller,
                                    address, identity, program.path, program.binary)) return false;
        m_zmPendingProgram = {};
        return true;
    };
    if (uploadOverUsb && sendOnUsbDisk()) return;
    if (sendingProgram && m_zmDevice->isConnected() &&
        (bluetoothConnected ||
         (uploadOverUsb && currentTransport == ZMROBOConnection::USBStorage &&
          QFileInfo(m_zmDevice->mountpoint()).isDir()) ||
         (playingProgram && !preferBluetooth && currentTransport == ZMROBOConnection::USBSerial))) {
        sendPendingZMROBOProgram();
        return;
    }
    if (sendingProgram && m_zmPendingProgram.connectAction.isEmpty()) {
        const bool recoverBluetooth = preferBluetooth ||
            (playingProgram && preferredMethod.isEmpty() && currentTransport == ZMROBOConnection::Bluetooth);
        if (recoverBluetooth && m_zmPendingProgram.controller == "E7") {
            m_zmPendingProgram.connectAction = QStringLiteral("reconnect");
            if (m_zmDevice->reconnectBluetooth(m_zmPendingProgram.controller)) {
                statusBar()->showMessage(studio::Localization::text("Восстанавливаем подключение по Bluetooth…"), 3000);
                return;
            }
        } else if (playingProgram && !chooseM6Port && (preferredMethod == "usb" || preferredMethod == "storage")) {
            m_zmPendingProgram.connectAction = QStringLiteral("connect_usb");
            if (m_zmDevice->connectUsb(m_zmPendingProgram.controller)) {
                statusBar()->showMessage(studio::Localization::text("Подключаем контроллер для отладки по USB…"), 3000);
                return;
            }
        }
        if (m_zmPendingProgram.path.isEmpty()) return;
        m_zmPendingProgram.connectAction.clear();
    }

    bool chooseMethod = false;
    if (!usbOnly && !sendingProgram && m_zmDevice->isConnected()) {
        const auto mode = currentTransport == ZMROBOConnection::USBStorage ? QStringLiteral("Загрузка программы")
                        : currentTransport == ZMROBOConnection::USBSerial ? QStringLiteral("Отладка по USB")
                                                                          : QStringLiteral("Bluetooth");
        QMessageBox connection(QMessageBox::Information, "ZMROBO", mode + " · " + m_zmDevice->name(), QMessageBox::Close, this);
        auto *methodsButton = connection.addButton(studio::Localization::text("Способы подключения…"), QMessageBox::ActionRole);
        auto *disconnectButton = connection.addButton(studio::Localization::text("Отключить"), QMessageBox::ActionRole);
        auto *firmwareButton = connection.addButton(studio::Localization::text("Обновление прошивки…"), QMessageBox::ActionRole);
        const auto component = InstalledComponents::Component::Zmrobo;
        const bool installed = InstalledComponents::available(component);
#ifdef Q_OS_WIN
        firmwareButton->setEnabled(installed);
        if (installed) firmwareButton->setToolTip(studio::Localization::text("Скачать прошивку на USB-диск контроллера."));
#else
        const bool serial = currentTransport == ZMROBOConnection::USBSerial;
        firmwareButton->setEnabled(installed && serial);
        if (installed && !serial) firmwareButton->setToolTip(studio::Localization::text("Для прошивки выбери «Отладка по USB»."));
#endif
        if (!installed) firmwareButton->setToolTip(InstalledComponents::unavailableReason(component));
        connection.exec();
        if (connection.clickedButton() == disconnectButton) m_zmDevice->disconnectDevice();
        else if (connection.clickedButton() == firmwareButton) checkZMROBOFirmware();
        chooseMethod = connection.clickedButton() == methodsButton;
        if (!chooseMethod) return;
    }

    QScopedValueRollback<bool> selecting(m_zmConnectionDialogOpen, true);
    QDialog dialog(this);
    dialog.setObjectName("zmConnectionDialog");
    dialog.setWindowTitle(uploadingProgram ? studio::Localization::text("Загрузка программы") : studio::Localization::text("Подключение к роботу"));
    dialog.setMinimumWidth(460);
    auto *layout = new QVBoxLayout(&dialog);
    if (uploadingProgram) {
        const QFileInfo file(m_zmPendingProgram.path);
        auto *source = new QLabel(studio::Localization::text("Файл для загрузки: %1").arg(m_zmPendingProgram.filename()), &dialog);
        source->setTextFormat(Qt::PlainText);
        source->setWordWrap(true);
        if (file.isAbsolute()) source->setToolTip(QDir::toNativeSeparators(file.absoluteFilePath()));
        source->setObjectName("zmUploadSource");
        layout->addWidget(source);
    }
    auto *pages = new QStackedWidget(&dialog);
    auto *methods = new QWidget(pages);
    auto *choices = new QVBoxLayout(methods);
    choices->addWidget(new QLabel(usbOnly ? studio::Localization::text("Выбери COM-порт для отладки по USB.")
                                         : studio::Localization::text("Выбери способ подключения"), methods));
    auto *tiles = new QHBoxLayout;
    auto *disk = new QPushButton(studio::Localization::text("Загрузка программы"), methods);
    auto *debug = new QPushButton(studio::Localization::text("Отладка по USB"), methods);
    auto *bluetooth = new QPushButton("Bluetooth", methods);
    disk->setObjectName("zmStorageMethod");
    debug->setObjectName("zmDebugMethod");
    bluetooth->setObjectName("zmBluetoothMethod");
    for (auto *tile : {disk, debug, bluetooth}) { tile->setMinimumHeight(76); tiles->addWidget(tile); }
    disk->setVisible(!usbOnly && !playingProgram);
    debug->setVisible(!uploadingProgram);
    bluetooth->setVisible(!usbOnly);
    choices->addLayout(tiles);
#ifdef Q_OS_WIN
    auto *rememberMethod = new QCheckBox(studio::Localization::text("Запомнить способ подключения"), methods);
    rememberMethod->setObjectName("zmRememberConnectionMethod");
    rememberMethod->setChecked(true);
    rememberMethod->setVisible(!usbOnly);
    choices->addWidget(rememberMethod);
    connect(rememberMethod, &QCheckBox::toggled, &dialog, [preferredMethodKey](bool checked) {
        if (!checked) QSettings().remove(preferredMethodKey);
    });
#endif
    choices->addStretch();
    pages->addWidget(methods);

    auto *results = new QWidget(pages);
    auto *foundLayout = new QVBoxLayout(results);
    auto *navigation = new QHBoxLayout;
    auto *back = new QPushButton(studio::Localization::text("← Способы подключения"), results);
    auto *scan = new QPushButton(studio::Localization::text("Найти снова"), results);
    back->setObjectName("zmConnectionMethods");
    scan->setObjectName("zmScanDevices");
    back->setVisible(!usbOnly);
    navigation->addWidget(back);
    navigation->addStretch();
    navigation->addWidget(scan);
    foundLayout->addLayout(navigation);
    auto *status = new QLabel(results);
    status->setObjectName("zmDiscoveryStatus");
    status->setWordWrap(true);
    foundLayout->addWidget(status);
    auto *devices = new QComboBox(results);
    devices->setObjectName("zmDevicePicker");
    foundLayout->addWidget(devices);
    auto *connectButton = new QPushButton(results);
    connectButton->setObjectName("connectZmDevice");
    foundLayout->addWidget(connectButton);
#ifdef Q_OS_WIN
    auto *browseDisk = new QPushButton(studio::Localization::text("Указать USB-диск вручную…"), results);
    browseDisk->setObjectName("zmBrowseUsbDisk");
    foundLayout->addWidget(browseDisk);
#endif
    foundLayout->addStretch();
    pages->addWidget(results);
    layout->addWidget(pages);

    auto transport = ZMROBOConnection::USBSerial;
    bool searching = false;
    bool connecting = false;
#ifdef Q_OS_WIN
    bool automaticDiskUpload = uploadOverUsb;
    bool browsingDisk = false;
#endif
    const auto updateControls = [&] {
        const bool ready = !searching && !connecting;
        back->setEnabled(!connecting);
        scan->setEnabled(ready);
        devices->setEnabled(ready && devices->count() > 0);
        connectButton->setEnabled(ready && devices->currentIndex() >= 0);
        connectButton->setText(transport == ZMROBOConnection::USBSerial ? studio::Localization::text("Отладка по USB")
            : transport == ZMROBOConnection::Bluetooth ? studio::Localization::text("Подключить по Bluetooth")
            : uploadingProgram ? studio::Localization::text("Загрузить на выбранный диск") : studio::Localization::text("Подключить выбранный диск"));
#ifdef Q_OS_WIN
        browseDisk->setVisible(transport == ZMROBOConnection::USBStorage);
        browseDisk->setEnabled(!connecting);
#endif
    };
    const auto discover = [&](ZMROBOConnection::Transport method, bool refresh = false) {
        if (method != transport || pages->currentWidget() != results) devices->clear();
        transport = method;
        searching = true;
        pages->setCurrentWidget(results);
        status->setText(transport == ZMROBOConnection::Bluetooth ? studio::Localization::text("Ищем роботов по Bluetooth…")
                        : transport == ZMROBOConnection::USBStorage ? studio::Localization::text("Ищем USB-диски роботов…")
                                                                    : studio::Localization::text("Ищем COM-порты для отладки по USB…"));
        updateControls();
        m_zmDevice->scan(transport, refresh);
    };
    connect(disk, &QPushButton::clicked, &dialog, [&] {
#ifdef Q_OS_WIN
        if (rememberMethod->isChecked()) QSettings().setValue(preferredMethodKey, "storage");
#endif
        discover(ZMROBOConnection::USBStorage);
    });
    connect(debug, &QPushButton::clicked, &dialog, [&] {
#ifdef Q_OS_WIN
        if (!usbOnly && rememberMethod->isChecked()) QSettings().setValue(preferredMethodKey, "usb");
#endif
        discover(ZMROBOConnection::USBSerial);
    });
    connect(bluetooth, &QPushButton::clicked, &dialog, [&] {
#ifdef Q_OS_WIN
        if (rememberMethod->isChecked()) QSettings().setValue(preferredMethodKey, "bluetooth");
#endif
        discover(ZMROBOConnection::Bluetooth);
    });
    connect(scan, &QPushButton::clicked, &dialog, [&] { discover(transport, true); });
    connect(back, &QPushButton::clicked, &dialog, [&] {
        m_zmDevice->cancelConnectionAttempt();
        pages->setCurrentWidget(methods);
        searching = false;
        updateControls();
    });
    connect(devices, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, updateControls);
    connect(m_zmDevice, &ZMROBOConnection::devicesFound, &dialog,
            [&](const QJsonArray &found, ZMROBOConnection::Transport method) {
        if (method != transport || pages->currentWidget() != results || connecting) return;
        const auto previous = devices->currentData().toString();
        const auto previousVolumeId = devices->currentData(Qt::UserRole + 1).toString();
        const QSignalBlocker guard(devices);
        devices->clear();
        for (const auto &value : found) {
            const auto device = value.toObject();
            if (!ZMROBOConnection::isSupportedDevice(device)) continue;
            const auto address = device.value("address").toString(
                device.value("port").toString(device.value("path").toString()));
            if (address.trimmed().isEmpty()) continue;
            const auto model = device.value("controller").toString();
            auto title = device.value("name").toString(address);
            if (method == ZMROBOConnection::USBStorage) {
                const auto expected = m_zmPendingProgram.controller;
                if (uploadingProgram && ZMRobotData::supportedController(expected) &&
                    ZMRobotData::supportedController(model) && model != expected) {
                    if ((!editor() && !activeZMVisualForHardware()) || !ControllerProfile::zmDevice(model)) continue;
                    title += " · " + expected + " → " + model;
                }
            } else if (method == ZMROBOConnection::USBSerial) {
                if (ZMRobotData::supportedController(model)) title = "ZMROBO " + model + " · " + address;
                else title = address + (device.value("identifying").toBool() ? " · определяем модель…"
                                                                             : " · модель не определена");
            }
            devices->addItem(title, address);
            devices->setItemData(devices->count() - 1, device.value("volumeId").toString(), Qt::UserRole + 1);
        }
        auto selection = devices->findData(previous);
        if (transport == ZMROBOConnection::USBStorage) {
            if (selection >= 0 && devices->itemData(selection, Qt::UserRole + 1).toString() != previousVolumeId) selection = -1;
            if (previous.isEmpty() && devices->count() == 1) selection = 0;
        } else {
            selection = qMax(0, selection);
        }
        devices->setCurrentIndex(selection);
        searching = false;
        if (transport == ZMROBOConnection::USBStorage) {
#ifdef Q_OS_WIN
            if (devices->count() > 1) automaticDiskUpload = false;
#endif
            if (devices->count()) status->setText(studio::Localization::text("Выбери USB-диск контроллера."));
#ifdef Q_OS_WIN
            else status->setText("USB-диск контроллера не найден автоматически. Если диск виден в Проводнике, укажи его вручную.");
#else
            else status->setText("USB-диск контроллера не найден. Подключи его и повтори поиск.");
#endif
        } else {
            status->setText(devices->count() ? studio::Localization::text("Выбери робота") : studio::Localization::text("Роботы не найдены. Проверь подключение и повтори поиск."));
        }
        updateControls();
    });
    connect(m_zmDevice, &ZMROBOConnection::errorOccurred, &dialog, [&](const QString &error) {
        searching = connecting = false;
        status->setText(error);
        updateControls();
    });
    connect(m_zmDevice, &ZMROBOConnection::pairingRequired, &dialog, [status](const QString &text) {
        status->setText(text);
    });
    connect(m_zmDevice, &ZMROBOConnection::operationFinished, &dialog, [&](const QString &action, bool ok) {
        const auto expected = transport == ZMROBOConnection::USBStorage ? "connect_storage" : "connect";
        if (connecting && ok && action == expected && m_zmDevice->isConnected()) dialog.accept();
    });
    const auto connectTarget = [&](const QString &address, const QString &identity) {
        if (address.isEmpty()) return;
        connecting = true;
        status->setText(transport == ZMROBOConnection::USBStorage ? studio::Localization::text("Выбираем USB-диск…") : studio::Localization::text("Подключаем робота…"));
        updateControls();
#ifdef Q_OS_WIN
        if (uploadingProgram && transport == ZMROBOConnection::USBStorage) {
            automaticDiskUpload = false;
            const auto selected = ZMROBOConnection::usbStorageDevice(address);
            const auto model = selected.value("controller").toString();
            if (ControllerProfile::zmDevice(model) && model != m_zmPendingProgram.controller &&
                !identity.isEmpty() && identity == selected.value("volumeId").toString()) {
                const auto pending = std::exchange(m_zmPendingProgram, {});
                if (!retargetZmUpload(model, pending)) { dialog.reject(); return; }
                if (!pending.visualLanguage.isEmpty()) {
                    dialog.accept();
                    queueZmVisualUpload(pending.visualLanguage, address, identity);
                    return;
                }
                if (!pending.binary.isEmpty()) {
                    dialog.accept();
                    QTimer::singleShot(0, this, [this, model, address, identity, path=pending.path] {
                        if (editor() && QFileInfo(activeProgramPath())==QFileInfo(path) &&
                            editorRobotProfile(editor()).value("controller").toString()==model) buildE6C(true, nullptr, address, identity);
                    });
                    return;
                }
                m_zmPendingProgram = pending;
                m_zmPendingProgram.controller = model;
            }
            if (sendOnUsbDisk(address, identity)) dialog.accept();
            else {
                connecting = false;
                status->setText(studio::Localization::text("Выбранный USB-диск изменился, недоступен для записи или принадлежит другому контроллеру. Повтори выбор."));
                updateControls();
            }
            return;
        }
#endif
        m_zmDevice->connectDevice(transport, address, {}, identity);
    };
    connect(connectButton, &QPushButton::clicked, &dialog, [&] {
        connectTarget(devices->currentData().toString(), devices->currentData(Qt::UserRole + 1).toString());
    });
#ifdef Q_OS_WIN
    connect(browseDisk, &QPushButton::clicked, &dialog, [&] {
        QScopedValueRollback<bool> selectingDisk(browsingDisk, true);
        automaticDiskUpload = false;
        const auto path = QFileDialog::getExistingDirectory(&dialog, studio::Localization::text("Выбрать корень USB-диска контроллера"),
            devices->currentData().toString(), QFileDialog::ShowDirsOnly);
        if (path.isEmpty()) return;
        const auto selected = ZMROBOConnection::usbStorageDevice(path);
        if (selected.isEmpty()) {
            status->setText(studio::Localization::text("Укажи корень доступного для записи USB-диска контроллера, например «E:\\»."));
            return;
        }
        connectTarget(selected.value("address").toString(), selected.value("volumeId").toString());
    });
    QTimer usbDiskWatch;
    if (uploadingProgram) {
        connect(&usbDiskWatch, &QTimer::timeout, &dialog, [&] {
            if (transport != ZMROBOConnection::USBStorage || pages->currentWidget() != results ||
                searching || connecting || browsingDisk || m_zmPendingProgram.path.isEmpty() || m_zmDevice->busy()) return;
            if (automaticDiskUpload && sendOnUsbDisk()) dialog.accept();
            else if (automaticDiskUpload && !devices->count()) discover(ZMROBOConnection::USBStorage);
        });
        usbDiskWatch.start(500);
    }
#endif
    if (usbOnly || chooseM6Port) discover(ZMROBOConnection::USBSerial);
    else if (!chooseMethod) {
        if (uploadOverUsb || (!sendingProgram && preferredMethod == "storage")) discover(ZMROBOConnection::USBStorage);
        else if (preferBluetooth) discover(ZMROBOConnection::Bluetooth);
        else if (preferredMethod == "usb" || (playingProgram && preferredMethod == "storage"))
            discover(ZMROBOConnection::USBSerial);
    }
    if (dialog.exec() == QDialog::Accepted) {
        if (sendingProgram) sendPendingZMROBOProgram();
    } else {
        m_zmDevice->cancelConnectionAttempt();
        if (sendingProgram) m_zmPendingProgram = {};
    }
}

void MainWindow::checkZMROBOFirmware() {
    const auto title = Localization::text("Обновление прошивки ZMROBO");
    const auto component = InstalledComponents::Component::Zmrobo;
    if (!InstalledComponents::available(component)) {
        QMessageBox::information(this, title, InstalledComponents::unavailableReason(component));
        return;
    }
    if (m_zmDevice->busy()) {
        QMessageBox::information(this, title, studio::Localization::text("Дождись завершения текущей команды ZMROBO."));
        return;
    }
#ifdef Q_OS_WIN
    ZMROBOConnection diskFirmware;
    auto *firmware = &diskFirmware;
#else
    auto *firmware = m_zmDevice;
    const auto usbConnected = [&] {
        return firmware->isConnected() && firmware->transport() == ZMROBOConnection::USBSerial;
    };
    if (!m_zmDevice->isConnected()) connectZMROBO();
    if (!m_zmDevice->isConnected()) return;
    if (!usbConnected()) {
        QMessageBox::information(this, title, studio::Localization::text("Для проверки прошивки подключи контроллер по USB."));
        return;
    }
#endif
    class FirmwareDialog : public QDialog {
      public:
        explicit FirmwareDialog(QWidget *parent) : QDialog(parent) {}
        void reject() override {
            if (!installing) QDialog::reject();
        }
        bool installing = false;
    };
    FirmwareDialog dialog(this);
    dialog.setObjectName("zmFirmwareDialog");
    dialog.setWindowTitle(title);
    dialog.setMinimumWidth(460);
    auto *layout = new QVBoxLayout(&dialog);
#ifdef Q_OS_WIN
    auto *diskPicker = new QComboBox(&dialog);
    diskPicker->setObjectName("zmFirmwareDiskPicker");
    diskPicker->setAccessibleName(studio::Localization::text("USB-диск контроллера"));
    diskPicker->hide();
    layout->addWidget(diskPicker);
#endif
    auto *status = new QLabel(&dialog);
    status->setObjectName("zmFirmwareStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    const auto setStatusText = [&](const QString &text) {
        status->setText(text);
        const auto margins = layout->contentsMargins();
        const auto minimumTextWidth = dialog.minimumWidth() - margins.left() - margins.right();
        status->setMinimumHeight(status->heightForWidth(minimumTextWidth));
    };
#ifndef Q_OS_WIN
    setStatusText(Localization::text("Проверяем версию подключённого контроллера…"));
#endif
    auto *progress = new QProgressBar(&dialog);
    progress->setRange(0, 0);
    progress->hide();
    layout->addWidget(progress);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto *close = buttons->button(QDialogButtonBox::Close);
    auto *install = buttons->addButton(studio::Localization::text("Загрузить прошивку"), QDialogButtonBox::ActionRole);
#ifdef Q_OS_WIN
    auto *retry = buttons->addButton(studio::Localization::text("Обновить список"), QDialogButtonBox::ActionRole);
    retry->setAutoDefault(false);
#endif
    install->setObjectName("zmInstallFirmware");
    install->setAutoDefault(false);
    install->setEnabled(false);
    close->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QJsonObject versions;
    bool checking = false;
    const auto showStatus = [&](const QString &message) {
        QStringList details;
        if (!versions.isEmpty()) {
            const auto model = versions["controller"].toString();
            if (!model.isEmpty()) details << Localization::text("Контроллер %1-RCU").arg(model);
            const auto current = versions["currentVersion"].toString();
            if (!current.isEmpty()) details << Localization::text("Установлена версия %1").arg(current);
            const auto latest = versions["latestVersion"].toString();
            if (!latest.isEmpty()) details << Localization::text("Версия на сервере %1").arg(latest);
            details << QString();
        }
        const auto lines = message.split('\n');
        for (const auto &line : lines) details << Localization::displayText(line);
        setStatusText(details.join('\n'));
    };
    const auto showProgress = [&](int percent = -1) {
        progress->setRange(0, percent < 0 ? 0 : 100);
        if (percent >= 0) progress->setValue(percent);
        progress->show();
    };
    const auto finish = [&] {
        checking = false;
        dialog.installing = false;
        progress->hide();
        close->setEnabled(true);
        install->setEnabled(false);
#ifdef Q_OS_WIN
        diskPicker->setEnabled(true);
        retry->setEnabled(true);
#endif
    };
    const auto startCheck = [&] {
        if (checking || dialog.installing) return;
#ifdef Q_OS_WIN
        const auto disk = diskPicker->currentData().toJsonObject();
        versions = {};
        if (disk.isEmpty()) {
            finish();
            showStatus(diskPicker->count() == 0
                ? Localization::text("Подключи USB-диск E6-RCU, M6-RCU или E7-RCU и нажми «Обновить список».")
                : Localization::text("Выбери USB-диск контроллера для записи прошивки."));
            return;
        }
        versions = {{"controller", disk.value("controller")}};
        diskPicker->setEnabled(false);
        retry->setEnabled(false);
        showStatus(Localization::text("Проверяем выбранный USB-диск…"));
#else
        if (!usbConnected()) return;
        versions = {};
        showStatus(Localization::text("Проверяем версию подключённого контроллера…"));
#endif
        checking = true;
        install->setEnabled(false);
        showProgress();
#ifdef Q_OS_WIN
        firmware->checkDiskFirmware(disk);
#else
        firmware->checkFirmware();
#endif
    };
#ifdef Q_OS_WIN
    const auto refreshDisks = [&] {
        if (checking || dialog.installing) return;
        const QSignalBlocker block(diskPicker);
        diskPicker->clear();
        const auto volumes = ZMROBOConnection::storageDevices();
        for (const auto &entry : volumes) {
            const auto disk = entry.toObject();
            const auto model = disk.value("controller").toString();
            if (model.isEmpty() || disk.value("volumeId").toString().isEmpty()) continue;
            const auto mount = QDir::toNativeSeparators(disk.value("mountpoint").toString());
            diskPicker->addItem(QStringLiteral("%1-RCU (%2)").arg(model, mount), disk);
        }
        diskPicker->setVisible(diskPicker->count() > 0);
        if (diskPicker->count() > 1) {
            diskPicker->insertItem(0, studio::Localization::text("Выбери USB-диск"));
            diskPicker->setCurrentIndex(0);
        }
        startCheck();
    };
    connect(retry, &QPushButton::clicked, &dialog, refreshDisks);
    connect(diskPicker, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, startCheck);
#endif
    connect(firmware, &ZMROBOConnection::errorOccurred, &dialog, [&](const QString &error) {
        finish();
        showStatus(error);
    });
#ifndef Q_OS_WIN
    connect(firmware, &ZMROBOConnection::connectedChanged, &dialog, [&](bool connected) {
        if (!connected && !dialog.installing && (checking || install->isEnabled())) {
            finish();
            showStatus(Localization::text("USB-подключение потеряно. Повтори проверку после подключения."));
        }
    });
#endif
    connect(firmware, &ZMROBOConnection::firmwareStatus, &dialog, [&](const QJsonObject &update) {
        const auto nextVersions = update["update"].toObject();
        if (!nextVersions.isEmpty()) versions = nextVersions;
        const auto stage = update["stage"].toString();
        QString message;
        if (stage == "server") message = Localization::text("Проверяем версию на сервере ZMROBO…");
        else if (stage == "disk") message = Localization::text("Проверяем выбранный USB-диск…");
        else if (stage == "download") message = Localization::text("Скачиваем прошивку…");
        else if (stage == "verifyDisk") message = Localization::text("Проверяем USB-диск перед записью…");
        else if (stage == "write") message = Localization::text("Записываем прошивку на USB-диск…");
        else if (stage == "commit") message = Localization::text("Проверяем USB-диск и завершаем запись…");
        else return;
        if (dialog.installing) message += Localization::text("\nОставь кабель подключённым.");
        showStatus(message);
        showProgress(update["percent"].toInt(-1));
    });
    connect(firmware, &ZMROBOConnection::firmwareChecked, &dialog, [&](const QJsonObject &update) {
        versions = update;
        const auto mount = QDir::toNativeSeparators(update["mountpoint"].toString());
        const bool available = update["updateAvailable"].toBool();
        finish();
        if (!available) {
            showStatus(Localization::text("Обновление не требуется."));
        } else if (mount.isEmpty()) {
            showStatus(update["installError"].toString());
        } else {
#ifdef Q_OS_WIN
            showStatus(Localization::text("UPDATE.DAT будет записан в корень диска %1. После записи перезапусти контроллер вручную.")
                           .arg(mount));
            install->setEnabled(true);
#else
            showStatus(Localization::text("Файл будет записан на USB-диск %1. Оставь кабель подключённым до окончания записи.")
                           .arg(mount));
            install->setEnabled(usbConnected());
#endif
        }
    });
    connect(install, &QPushButton::clicked, &dialog, [&] {
        dialog.installing = true;
        close->setEnabled(false);
        install->setEnabled(false);
#ifdef Q_OS_WIN
        diskPicker->setEnabled(false);
        retry->setEnabled(false);
        showStatus(Localization::text("Проверяем выбранный USB-диск перед скачиванием прошивки…"));
#else
        showStatus(Localization::text("Скачиваем и записываем прошивку. Оставь кабель подключённым."));
#endif
        showProgress();
#ifdef Q_OS_WIN
        firmware->installDiskFirmware();
#else
        firmware->installFirmware();
#endif
    });
    connect(firmware, &ZMROBOConnection::firmwareInstalled, &dialog, [&](const QJsonObject &update) {
        finish();
        setStatusText(studio::Localization::text("Прошивка %1 для %2-RCU записана на %3. Извлеки USB-диск средствами "
                                       "системы, затем выключи и снова включи контроллер. Дождись завершения обновления.")
                            .arg(update["version"].toString(), update["controller"].toString(),
                                 QDir::toNativeSeparators(update["mountpoint"].toString())));
    });
#ifdef Q_OS_WIN
    QTimer::singleShot(0, &dialog, refreshDisks);
#else
    QTimer::singleShot(0, &dialog, startCheck);
#endif
    dialog.exec();
}

void MainWindow::runOnZMROBO() {
    if (activePlatform() != "zmrobo" || (activeE6Visual() && editing3DProgram())) return;
    const auto language = activeLanguage();
    if (language == "c" || language == "cpp") {
        const auto report = [this](const QString &text) {
            log(text);
            statusBar()->showMessage(text, 10000);
        };
        if (editorRobotProfile(editor()).value("controller").toString() != "E6" ||
            activeDiagramEditor() || activeE6Visual()) {
            report(Localization::text("Загрузи файл .bin клавишей F6 и запусти его из меню контроллера."));
            return;
        }
        if (buildBusy() || m_zmConnectionDialogOpen || m_zmDevice->busy() || !m_zmPendingProgram.path.isEmpty()) {
            report(Localization::text("Дождись завершения текущей команды ZMROBO."));
            return;
        }
        if (m_zmDevice->running()) {
            report(Localization::text("Сначала останови текущую программу на E6."));
            return;
        }
        if (!saveSources()) return;
        const auto current = activeProgramPath();
        const auto path = current.isEmpty() ? m_programs.value(m_contextRobot, m_entry) : current;
        QString error;
        const auto source = E6CProgram::debugSource(path, language, &error);
        if (!source.startsWith(QStringLiteral("# RoboMost E6 Play\n"))) {
            if (!error.isEmpty()) log(error);
            report(Localization::text("Запуск через отладчик E6 недоступен. Проверь код. Для полной версии используй F6 и меню контроллера."));
            return;
        }
        if (buildBusy() || m_zmConnectionDialogOpen || m_zmDevice->busy() || m_zmDevice->running() ||
            !m_zmPendingProgram.path.isEmpty()) {
            report(Localization::text("Дождись завершения текущей команды ZMROBO."));
            return;
        }
        m_zmPendingProgram = {path, source, QStringLiteral("E6"), true, {}, QStringLiteral("E6Play.py")};
        connectZMROBO();
        return;
    }
    if (auto *diagram = activeZMVisualForHardware()) {
        processZMVisual(diagram, ZMVisualAction::Run);
        return;
    }
    if (m_zmConnectionDialogOpen || m_zmDevice->busy() || !m_zmPendingProgram.path.isEmpty()) {
        statusBar()->showMessage(studio::Localization::text("Дождись завершения текущей команды ZMROBO."), 4000);
        return;
    }
    if (activeDiagramEditor() && editing3DProgram()) return;
    if (!selectDiagramRobot()) return;
    if (!programCompatible(m_contextRobot)) { log(studio::Localization::text("Программа предназначена для другого контроллера. Назначь совместимую программу. Исходная программа сохранена.")); return; }
    if (VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot) && !m_dispatchingBlocks) { m_pendingBlocksAction = "zmplay"; m_blocks->requestCompile(); return; }
    if (!prepareActiveBoundBlocks()) return;
    if (!saveSources()) return;
    const auto current = activeProgramPath();
    const auto filename = current.endsWith(".py", Qt::CaseInsensitive) ? current : m_programs.value(m_contextRobot, m_entry);
    QFile input(filename);
    QString error;
    if (!input.open(QIODevice::ReadOnly)) { log(input.errorString()); return; }
    const auto source = QString::fromUtf8(input.readAll());
    if (!m_python->check(filename, source, &error)) { log(error); return; }
    m_zmPendingProgram = {filename, source, editorRobotProfile(editor()).value("controller").toString(), true, {}, {}};
    connectZMROBO();
}

void MainWindow::stopOnZMROBO() {
    if (!m_zmPendingProgram.path.isEmpty() && m_zmPendingProgram.play) {
        m_zmPendingProgram = {};
        m_zmDevice->cancelConnectionAttempt();
        statusBar()->showMessage(studio::Localization::text("Запуск программы отменён."), 4000);
        refreshHardwareControls();
        return;
    }
    m_zmDevice->stopProgram();
}

void MainWindow::configureProgramMemory() {
    const auto path = activeProgramPath();
    if (path.isEmpty()) return;
    QDialog dialog(this);
    dialog.setWindowTitle(studio::Localization::text("Ячейки памяти · ") + QFileInfo(path).fileName());
    dialog.resize(680, 620);
    auto *layout = new QVBoxLayout(&dialog);
    auto *pages = new QTabWidget(&dialog);
    auto *grid = new MemoryGrid([this, path](const QJsonObject &cells) {
        setProgramCells(path, cells);
    }, pages);
    grid->setValues(programCells(path));
    pages->addTab(grid, Localization::text("В программе"));
    auto *exchange = new ZMRobotMemoryExchange(*m_zmDevice, editorRobotProfile(editor()).value("controller").toString(),
        [this, path] { return programCells(path); },
        [this, path, grid](const QJsonObject &selected) {
            auto merged = programCells(path);
            for (auto it = selected.begin(); it != selected.end(); ++it) merged[it.key()] = it.value();
            setProgramCells(path, merged);
            grid->setValues(programCells(path));
        }, [this] { connectZMROBO(); }, pages);
    pages->addTab(exchange, Localization::text("Реальный робот"));
    connect(pages, &QTabWidget::currentChanged, exchange, [pages, exchange](int index) {
        if (pages->widget(index) == exchange) exchange->refresh();
    });
    layout->addWidget(pages, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    buttons->button(QDialogButtonBox::Close)->setText(studio::Localization::text("Готово"));
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    dialog.exec();
}

void MainWindow::refreshRobotMemory() {
    if (!m_robotMemory || !m_robotCombo) return;
    const int id = m_robotCombo->currentIndex() < 0 ? -1 : m_robotCombo->currentData().toInt();
    const auto robot = m_world->robotConfig(id);
    const bool hasMemory = ZMRobotData::isZM(robot);
    if (!hasMemory && m_robotPanel->currentWidget() == m_robotMemory)
        m_robotPanel->setCurrentWidget(m_robotConfiguration);
    m_robotPanel->setTabVisible(m_robotPanel->indexOf(m_robotMemory), hasMemory);
    m_robotMemory->setEnabled(hasMemory && !m_running && m_processes.isEmpty());
    const auto cells = robot.value("cells").toObject();
    m_robotMemory->setValues(hasMemory ? programCells(robotProgramFile(id), cells) : QJsonObject{});
}

void MainWindow::configureZMPorts(const QJsonObject &robot, BlocksEditor *diagram, CodeEditor *code,
                                  const ApplyPortDevices &applyRobot) {
    for (auto *existing : findChildren<QDialog *>(QStringLiteral("zmPortsDialog"))) {
        if (!existing->isVisible()) continue;
        existing->showNormal();
        existing->raise();
        existing->activateWindow();
        return;
    }
    const bool programAliases = diagram || code;
    const auto storedNames = code ? QJsonValue(ProgramPortNames::read(code, robot))
        : diagram ? diagram->project().value("portNames") : QJsonValue();
    const auto motorNameDefaults = (storedNames.isObject() ? storedNames.toObject() : robot).value("motorNames").toObject();
    const auto sensorNameDefaults = (storedNames.isObject() ? storedNames.toObject() : robot).value("sensorNames").toObject();
    const auto drive = robot.value("drive").toObject();
    const bool car = drive.value("type") == "car";
    const auto drivePorts = robot.value("driveMotorPorts").toArray();
    const auto driveReversals = robot.value("driveMotorReverse").toArray();
    const bool threeD = robot.value("simulation3D").toBool();
    const bool water = robot.value("aqua3D").toBool();
    auto *dialog = new QDialog(this);
    dialog->setObjectName("zmPortsDialog");
    dialog->setWindowTitle(studio::Localization::text("Устройства и порты · ") + robot.value("controller").toString());
    dialog->resize(programAliases ? 750 : 600, 620);
    auto *layout = new QVBoxLayout(dialog);
    auto *scroll = new QScrollArea(dialog);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *body = new QWidget(scroll);
    auto *content = new QVBoxLayout(body);
    scroll->setWidget(body);

    auto *motorGroup = new QGroupBox(studio::Localization::text("Порты моторов"), body);
    auto *motorLayout = new QFormLayout(motorGroup);
    QList<QComboBox *> motorRoles;
    QList<QCheckBox *> motorReversals;
    const int motorCount = ZMRobotData::motorCount(robot);
    const bool fourWheels = drivePorts.size() == 4;
    const QStringList driveNames = fourWheels ? QStringList{
        tr("Переднее левое колесо"), tr("Переднее правое колесо"),
        tr("Заднее левое колесо"), tr("Заднее правое колесо")}
        : car ? QStringList{tr("Руль"), tr("Тяга")} : QStringList{tr("Левое колесо"), tr("Правое колесо")};
    QMap<int, int> currentRoles;
    for (int i = 0; i < driveNames.size(); ++i) {
        const auto assigned = i < drivePorts.size() ? drivePorts.at(i)
            : car ? drive.value(i == 0 ? "steeringPort" : "tractionPort")
                  : robot.value(i == 0 ? "leftPort" : "rightPort");
        const auto index = ZMRobotData::motorIndex(assigned);
        if (index >= 0) currentRoles[index] = i;
    }
    QSet<QString> exclusiveRoles;
    for (int i = 0; i < driveNames.size(); ++i) exclusiveRoles.insert(QString::number(i));
    for (int i = 0; i < motorCount; ++i) {
        auto *row = new QWidget(motorGroup);
        auto *fields = new QHBoxLayout(row);
        fields->setContentsMargins(0, 0, 0, 0);
        auto *role = new QComboBox(row);
        role->addItem(Localization::text("Другой"), "aux");
        for (int j = 0; j < driveNames.size(); ++j) role->addItem(driveNames.at(j), QString::number(j));
        const int assigned = currentRoles.value(i, -1);
        role->setCurrentIndex(assigned + 1);
        auto *reverse = new QCheckBox(studio::Localization::text("Реверс"), row);
        const bool reversed = assigned < 0
            ? robot.value("motorReverse").toObject().value(ZMRobotData::portName(i)).toBool()
            : assigned < driveReversals.size() ? driveReversals.at(assigned).toBool()
            : robot.value(assigned == 0 ? "reverseLeft" : "reverseRight").toBool();
        reverse->setChecked(reversed);
        fields->addWidget(role, 1);
        fields->addWidget(reverse);
        motorLayout->addRow(QStringLiteral("M%1").arg(i + 1), row);
        motorRoles.append(role);
        motorReversals.append(reverse);
    }
    const auto refreshRoles = [motorRoles, exclusiveRoles] { MotorRoles::update(motorRoles, exclusiveRoles); };
    for (auto *role : motorRoles)
        connect(role, qOverload<int>(&QComboBox::currentIndexChanged), dialog, refreshRoles);
    refreshRoles();
    if (water) {
        auto *cargo = new QLabel(motorGroup);
        cargo->setWordWrap(true);
        const auto updateCargo = [cargo, motorRoles] {
            QStringList freePorts;
            for (int i = 0; i < motorRoles.size(); ++i)
                if (motorRoles.at(i)->currentData() == "aux") freePorts.append(QStringLiteral("M%1").arg(i + 1));
            cargo->setVisible(freePorts.size() == 2);
            if (freePorts.size() == 2)
                cargo->setText(Localization::text("В водной модели выдвижение манипулятора — %1, захват — %2. Свободные от гребных колёс порты назначаются автоматически.")
                    .arg(freePorts.at(0), freePorts.at(1)));
        };
        for (auto *role : motorRoles)
            connect(role, qOverload<int>(&QComboBox::currentIndexChanged), dialog, updateCargo);
        updateCargo();
        motorLayout->addRow(cargo);
    }
    content->addWidget(motorGroup);

    auto sensors = std::make_shared<QMap<int, QJsonObject>>();
    for (const auto &value : robot.value("sensors").toArray()) {
        const auto sensor = value.toObject();
        (*sensors)[sensor.value("port").toInt()] = sensor;
    }
    const auto definitions = SensorCatalog::forRobot(robot);
    const auto hasAngle = [](const QString &kind) { return kind == "light" || kind == "color"; };
    const int sensorCount = ZMRobotData::sensorCount(robot);
    struct SensorRow { QComboBox *type; QSpinBox *height; QComboBox *direction; QComboBox *mode; QLineEdit *name; QDoubleSpinBox *x, *y; };
    QList<SensorRow> rows;
    auto *sensorGroup = new QGroupBox(studio::Localization::text("Датчики"), body);
    auto *sensorLayout = new QGridLayout(sensorGroup);
    sensorLayout->setColumnStretch(1, 1);
    QStringList sensorHeaders{tr("Порт"), tr("Устройство"), tr("Высота, см"), tr("Направление")};
    if (programAliases) sensorHeaders.append(tr("Имя в программе"));
    sensorHeaders.append(tr("Режим"));
    for (int col = 0; col < sensorHeaders.size(); ++col)
        sensorLayout->addWidget(new QLabel(sensorHeaders.at(col)), 0, col);
    content->addWidget(sensorGroup);

    auto section = [content, body](const QString &title) {
        auto *toggle = new QToolButton(body);
        toggle->setText(title);
        toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        toggle->setArrowType(Qt::RightArrow);
        toggle->setCheckable(true);
        toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *panel = new QWidget(body);
        panel->hide();
        content->addWidget(toggle);
        content->addWidget(panel);
        QObject::connect(toggle, &QToolButton::toggled, panel, &QWidget::setVisible);
        QObject::connect(toggle, &QToolButton::toggled, toggle,
                         [toggle](bool open) { toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow); });
        return qMakePair(toggle, panel);
    };
    const auto lighting = section(tr("Подсветка датчика"));
    auto *lightingLayout = new QVBoxLayout(lighting.second);
    auto *lightingPort = new QComboBox(lighting.second);
    lightingLayout->addWidget(lightingPort);

    const auto details = section(tr("Подробности портов"));
    auto *detailsLayout = new QVBoxLayout(details.second);
    auto *selectedPort = new QComboBox(details.second);
    auto *placements = new QStackedWidget(details.second);
    detailsLayout->addWidget(selectedPort);
    detailsLayout->addWidget(placements);
    auto *motorNamesForm = new QFormLayout;
    QList<QLineEdit *> motorNames;
    for (int i = 0; i < motorCount; ++i) {
        auto *name = new QLineEdit(motorNameDefaults.value(ZMRobotData::portName(i)).toString());
        name->setObjectName("motorName" + ZMRobotData::portName(i));
        name->setPlaceholderText(tr("Необязательно"));
        motorNamesForm->addRow(studio::Localization::text("Имя M%1 в программе").arg(i + 1), name);
        motorNames.append(name);
    }
    if (programAliases)
        motorLayout->addRow(motorNamesForm);
    else
        detailsLayout->addLayout(motorNamesForm);
    connect(selectedPort, qOverload<int>(&QComboBox::currentIndexChanged), placements, &QStackedWidget::setCurrentIndex);

    for (int port = 1; port <= sensorCount; ++port) {
        const auto sensor = sensors->value(port);
        const auto label = QString("P%1").arg(port);
        auto *type = new QComboBox(sensorGroup);
        for (const auto &info : definitions) {
            if (water && !QStringList{"none", "sonar", "gyro", "color"}.contains(info.id)) continue;
            if (threeD && QStringList{"sound", "nfc", "rf", "iot"}.contains(info.id)) continue;
            const auto controller = robot.value("controller").toString();
            if (threeD && info.id == "ai_camera" && !(controller == "E7" ? port >= 7 : port == sensorCount)) continue;
            if (type->findData(info.id) < 0)
                type->addItem(Localization::displayText(info.title), info.id);
        }
        type->setCurrentIndex(qMax(0, type->findData(sensor.value("type").toString())));
        type->setAccessibleName(label + studio::Localization::text(" · устройство"));
        auto *height = new SensorHeightSpinBox(sensorGroup);
        height->setRange(1, 5);
        auto optical = sensor;
        optical["platform"] = "zmrobo";
        height->setValue(SensorGeometry::heightModules(optical));
        height->setAccessibleName(label + studio::Localization::text(" · высота"));
        auto *direction = new QComboBox(sensorGroup);
        direction->addItem(studio::Localization::text("Вниз"), "down");
        direction->addItem(studio::Localization::text("Вперёд"), "forward");
        direction->setCurrentIndex(sensor.value("direction") == "forward" ? 1 : 0);
        direction->setAccessibleName(label + studio::Localization::text(" · направление"));
        auto *mode = new QComboBox(sensorGroup);
        mode->setAccessibleName(label + tr(" · режим"));
        sensorLayout->addWidget(mode, port, programAliases ? 5 : 4);
        const auto refreshMode = [=] {
            const auto kind = type->currentData().toString();
            const auto info = SensorCatalog::find(kind, robot);
            mode->clear();
            for (const auto &option : info.modes)
                mode->addItem(Localization::displayText(option.title), option.id);
            if (sensor.value("type").toString() == kind) {
                const int initial = mode->findData(sensor.value("mode").toString());
                if (initial >= 0) mode->setCurrentIndex(initial);
            }
            mode->setVisible(mode->count() > 1);
        };
        connect(type, qOverload<int>(&QComboBox::currentIndexChanged), dialog, refreshMode);
        refreshMode();

        auto *page = new QWidget(placements);
        auto *form = new QFormLayout(page);
        auto *name = new QLineEdit(programAliases ? sensorNameDefaults.value(QString::number(port)).toString(
            storedNames.isObject() ? QString() : sensor.value("name").toString()) : sensor.value("name").toString());
        name->setObjectName("sensorName" + QString::number(port));
        name->setPlaceholderText(tr("Необязательно"));
        auto *x = new ScrollSafeSpinBox<QDoubleSpinBox>(page);
        auto *y = new ScrollSafeSpinBox<QDoubleSpinBox>(page);
        for (auto *coordinate : {x, y}) { coordinate->setRange(-1000, 1000); coordinate->setDecimals(1); }
        x->setValue(sensor.value("x").toDouble(100));
        y->setValue(sensor.value("y").toDouble(0));
        if (programAliases)
            sensorLayout->addWidget(name, port, 4);
        else
            form->addRow(studio::Localization::text("Имя в программе"), name);
        form->addRow(studio::Localization::text("Вперёд, мм"), x);
        form->addRow(studio::Localization::text("Вправо, мм"), y);
        selectedPort->addItem(label, port);
        placements->addWidget(page);
        rows.append({type, height, direction, mode, name, x, y});
        sensorLayout->addWidget(new QLabel(label, sensorGroup), port, 0);
        sensorLayout->addWidget(type, port, 1);
        sensorLayout->addWidget(height, port, 2);
        sensorLayout->addWidget(direction, port, 3);
        const auto refreshGeometry = [=] {
            const auto kind = type->currentData().toString();
            direction->setVisible(hasAngle(kind));
            height->setVisible(kind == "line" || (hasAngle(kind) && direction->currentData() == "down"));
        };
        connect(type, qOverload<int>(&QComboBox::currentIndexChanged), dialog, refreshGeometry);
        connect(direction, qOverload<int>(&QComboBox::currentIndexChanged), dialog, refreshGeometry);
        refreshGeometry();
    }

    const auto showLightingEditor = [=] {
        delete lighting.second->findChild<SensorPropertiesEditor *>();
        const int port = lightingPort->currentData().toInt();
        if (port < 1 || port > rows.size()) return;
        auto sensor = sensors->value(port);
        sensor["port"] = port;
        sensor["type"] = rows.at(port - 1).type->currentData().toString();
        sensor["platform"] = "zmrobo";
        auto *lightingEditor = new SensorPropertiesEditor(sensor, lighting.second, true, false);
        lightingLayout->addWidget(lightingEditor);
        connect(lightingEditor, &SensorPropertiesEditor::changed, dialog, [sensors, lightingEditor, port] {
            QJsonObject updated;
            if (lightingEditor->configuration(&updated)) (*sensors)[port]["settings"] = updated.value("settings");
        });
    };
    const auto refreshLighting = [=] {
        const int previous = lightingPort->currentData().toInt();
        const QSignalBlocker guard(lightingPort);
        lightingPort->clear();
        for (int i = 0; i < rows.size(); ++i) {
            auto *device = rows.at(i).type;
            const auto kind = device->currentData().toString();
            if (kind == "line" || kind == "eye")
                lightingPort->addItem(QStringLiteral("P%1 · %2").arg(i + 1).arg(device->currentText()), i + 1);
        }
        lightingPort->setCurrentIndex(qMax(0, lightingPort->findData(previous)));
        lighting.first->setVisible(lightingPort->count() > 0);
        lighting.second->setVisible(lightingPort->count() > 0 && lighting.first->isChecked());
        showLightingEditor();
    };
    connect(lightingPort, qOverload<int>(&QComboBox::currentIndexChanged), dialog, showLightingEditor);
    for (const auto &row : rows)
        connect(row.type, qOverload<int>(&QComboBox::currentIndexChanged), dialog, refreshLighting);
    refreshLighting();
    if (programAliases) {
        auto *hint = new QLabel(diagram ? tr("Имена портов сохраняются в блок-схеме.")
                                        : tr("Имена портов сохраняются в программе."), dialog);
        hint->setWordWrap(true);
        content->addWidget(hint);
    }
    content->addStretch();

    QList<PortMapWidget::Binding> bindings;
    auto connectedMotors = std::make_shared<QJsonObject>(robot.value("motorTypes").toObject());
    for (int i = 0; i < motorCount; ++i) {
        const auto label = QStringLiteral("M%1").arg(i + 1);
        auto *role = motorRoles.at(i);
        auto *reverse = motorReversals.at(i);
        auto *name = motorNames.at(i);
        const auto port = ZMRobotData::portName(i);
        bindings.append({{"motor:" + label, label, QStringLiteral("Выходы моторов")},
            [role, reverse, name, connectedMotors, port] {
                const auto existing = connectedMotors->value(port).toString();
                const bool assigned = role->currentData() != "aux" || (!existing.isEmpty() && existing != "none")
                                      || !name->text().trimmed().isEmpty();
                const auto title = !name->text().trimmed().isEmpty() ? name->text().trimmed()
                    : role->currentData() != "aux" ? role->currentText() : Localization::text("Мотор");
                return QJsonObject{{"group", "motor"}, {"title", assigned ? title : QString()},
                    {"role", role->currentData().toString()}, {"reverse", reverse->isChecked()}, {"name", name->text()},
                    {"type", assigned ? (existing.isEmpty() || existing == "none" ? QStringLiteral("large") : existing)
                                       : QStringLiteral("none")}};
            }, [role, reverse, name, connectedMotors, port](const QJsonObject &state) {
                (*connectedMotors)[port] = state.value("type");
                role->setCurrentIndex(qMax(0, role->findData(state.value("role").toString())));
                reverse->setChecked(state.value("reverse").toBool());
                name->setText(state.value("name").toString());
            }, [](const QJsonObject &state) { return state.value("group") == "motor"; }});
    }
    for (int i = 0; i < rows.size(); ++i) {
        const auto row = rows.at(i);
        const auto label = QStringLiteral("P%1").arg(i + 1);
        bindings.append({{"input:" + label, label, QStringLiteral("Входы датчиков")},
            [row, sensors, i] {
                const auto type = row.type->currentData().toString();
                auto name = row.name->text().trimmed();
                if (name.isEmpty()) {
                    name = row.type->currentText();
                    if (qAbs(row.y->value()) > 1) name += row.y->value() < 0
                        ? Localization::text(" · левый") : Localization::text(" · правый");
                }
                return QJsonObject{{"group", "sensor"}, {"title", type == "none" ? QString() : name},
                    {"type", type}, {"height", row.height->value()}, {"direction", row.direction->currentData().toString()},
                    {"mode", row.mode->currentData().toString()}, {"name", row.name->text()},
                    {"x", row.x->value()}, {"y", row.y->value()}, {"sensor", sensors->value(i + 1)}};
            }, [row, sensors, refreshLighting, i](const QJsonObject &state) {
                (*sensors)[i + 1] = state.value("sensor").toObject();
                row.type->setCurrentIndex(qMax(0, row.type->findData(state.value("type").toString())));
                row.height->setValue(state.value("height").toInt());
                row.direction->setCurrentIndex(qMax(0, row.direction->findData(state.value("direction").toString())));
                row.mode->setCurrentIndex(qMax(0, row.mode->findData(state.value("mode").toString())));
                row.name->setText(state.value("name").toString());
                row.x->setValue(state.value("x").toDouble());
                row.y->setValue(state.value("y").toDouble());
                refreshLighting();
            }, [row](const QJsonObject &state) {
                return state.value("group") == "sensor" && row.type->findData(state.value("type").toString()) >= 0;
            }});
    }
    PortMapWidget::addTab(*layout, scroll, bindings, robot.value("portMapSelection").toString());

    const auto readProgramNames = [motorNames, rows] {
        QJsonObject motors, sensorAliases;
        for (int i = 0; i < motorNames.size(); ++i)
            motors[ZMRobotData::portName(i)] = motorNames.at(i)->text().trimmed();
        for (int i = 0; i < rows.size(); ++i)
            sensorAliases[QString::number(i + 1)] = rows.at(i).name->text().trimmed();
        return QJsonObject{{"motorNames", motors}, {"sensorNames", sensorAliases}};
    };
    const auto initialNames = programAliases ? readProgramNames() : QJsonObject{};

    auto *status = new QLabel(dialog);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(studio::Localization::text("Применить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
    layout->addWidget(buttons);
    const QPointer<CodeEditor> targetCode(code);
    const QPointer<BlocksEditor> targetDiagram(diagram);
    const bool modeless = code != nullptr;
    const auto path = code ? code->property("path").toString() : QString();
    const auto staleSettings = Localization::text("Настройки изменились. Закрой окно и открой «Устройства и порты» снова.");
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog,
            [this, dialog, status, targetCode, targetDiagram, modeless, path, staleSettings, motorRoles, motorReversals, fourWheels,
             motorNames, robot, car, drive, rows, sensors, hasAngle, programAliases, readProgramNames, initialNames,
             connectedMotors, applyRobot] {
        if (modeless && (!targetCode || m_editors->indexOf(targetCode) < 0 || targetCode->property("path").toString() != path)) {
            status->setText(staleSettings);
            return;
        }
        if (modeless && (m_running || !m_processes.isEmpty())) {
            status->setText(tr("Останови программу перед изменением подключений."));
            return;
        }
        std::array<int, 4> selected{-1, -1, -1, -1};
        std::array<bool, 4> reversed{};
        QJsonObject extraReverse;
        for (int i = 0; i < motorRoles.size(); ++i) {
            bool driveRole = false;
            const auto seat = motorRoles.at(i)->currentData().toString().toInt(&driveRole);
            if (driveRole) {
                selected.at(seat) = i;
                reversed.at(seat) = motorReversals.at(i)->isChecked();
            } else if (motorReversals.at(i)->isChecked()) {
                extraReverse[ZMRobotData::portName(i)] = true;
            }
        }
        const auto left = selected[0] < 0 ? QString() : ZMRobotData::portName(selected[0]);
        const auto right = selected[1] < 0 ? QString() : ZMRobotData::portName(selected[1]);
        auto next = robot;
        next.remove("portMapSelection");
        next["leftPort"] = left;
        next["rightPort"] = right;
        next["reverseLeft"] = reversed[0];
        next["reverseRight"] = reversed[1];
        next["motorReverse"] = extraReverse;
        auto motorTypes = *connectedMotors;
        for (const int index : selected) {
            if (index < 0) continue;
            const auto port = ZMRobotData::portName(index);
            if (motorTypes.value(port) == "none") motorTypes[port] = "large";
        }
        if (!motorTypes.isEmpty()) next["motorTypes"] = motorTypes;
        if (fourWheels) {
            QJsonArray mappedPorts, mappedReversals;
            for (int i = 0; i < int(selected.size()); ++i) {
                mappedPorts.append(selected[i] + 1);
                mappedReversals.append(reversed[i]);
            }
            next["driveMotorPorts"] = mappedPorts;
            next["driveMotorReverse"] = mappedReversals;
        }
        if (car) {
            auto steering = drive;
            steering["steeringPort"] = left;
            steering["tractionPort"] = right;
            next["drive"] = steering;
        }
        QJsonObject names;
        for (int i = 0; i < motorNames.size(); ++i) {
            const auto name = motorNames.at(i)->text().trimmed();
            if (!name.isEmpty()) names[ZMRobotData::portName(i)] = name;
        }
        if (!programAliases) next["motorNames"] = names;
        QJsonArray connected;
        for (int i = 0; i < rows.size(); ++i) {
            const auto &row = rows.at(i);
            const auto type = row.type->currentData().toString();
            if (type == "none") continue;
            auto sensor = sensors->value(i + 1);
            sensor["port"] = i + 1;
            sensor["type"] = type;
            sensor["mode"] = row.mode->currentData().toString();
            sensor["platform"] = "zmrobo";
            if (!programAliases) sensor["name"] = row.name->text().trimmed();
            sensor["x"] = row.x->value();
            sensor["y"] = row.y->value();
            if (hasAngle(type) || type == "line") {
                sensor["heightModules"] = row.height->value();
                sensor["height"] = row.height->value() * 10;
                sensor["direction"] = hasAngle(type) ? row.direction->currentData().toString() : QStringLiteral("down");
            }
            connected.append(sensor);
        }
        next["sensors"] = connected;
        auto programNames = programAliases ? readProgramNames() : QJsonObject{};
        const bool changedNames = programNames != initialNames;
        if (targetCode) {
            const auto namesInEditor = ProgramPortNames::read(targetCode, robot);
            for (const auto *group : {"motorNames", "sensorNames"}) {
                auto aliases = programNames.value(group).toObject();
                const auto initialAliases = initialNames.value(group).toObject();
                const auto currentAliases = namesInEditor.value(group).toObject();
                for (auto entry = aliases.begin(); entry != aliases.end(); ++entry)
                    if (entry.value() == initialAliases.value(entry.key()))
                        entry.value() = currentAliases.value(entry.key()).toString();
                programNames[group] = aliases;
            }
        }
        auto aliasConfiguration = next;
        if (programAliases) {
            aliasConfiguration["motorNames"] = programNames.value("motorNames");
            aliasConfiguration["sensorNames"] = programNames.value("sensorNames");
        }
        auto error = PythonPortDeclarations::validatePortNames(aliasConfiguration);
        if (targetDiagram && changedNames && error.isEmpty()) {
            for (const auto &group : programNames)
                for (const auto &name : group.toObject())
                    if (name.toString().contains(','))
                        error = tr("Для блоков укажи одно имя на порт.");
        }
        if (!error.isEmpty()) {
            status->setText(Localization::displayText(error));
            return;
        }
        const auto codeUpdate = targetCode
            ? ProgramPortNames::prepareDevices(targetCode, next, programNames, changedNames)
            : PortDeclarationUpdate{};
        if (!codeUpdate.error.isEmpty()) {
            status->setText(Localization::displayText(codeUpdate.error));
            return;
        }
        const QPointer<QDialog> dialogGuard(dialog);
        const bool applied = applyRobot(next);
        if (!dialogGuard) return;
        if (!applied) {
            if (modeless) status->setText(staleSettings);
            return;
        }
        if (targetDiagram) {
            if (changedNames) targetDiagram->setProgramPortNames(programNames);
            targetDiagram->setDeviceConfiguration(next);
            targetDiagram->setRobotConfiguration(next);
        }
        if (targetCode) ProgramPortNames::apply(targetCode,
            ProgramPortNames::prepareDevices(targetCode, next, programNames, changedNames), programNames, next);
        synchronizePortDeclarations();
        dialog->accept();
    });
    if (modeless) {
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(code, &QObject::destroyed, dialog, &QDialog::reject);
        connect(m_stack, &QStackedWidget::currentChanged, dialog, [this, dialog] {
            if (m_stack->currentWidget() != m_workspace) dialog->reject();
        });
        dialog->show();
    } else {
        dialog->exec();
        delete dialog;
    }
}

QJsonArray MainWindow::ev3PythonCommands() const {
    static const QRegularExpression call(QStringLiteral(
        R"(^\s*(?:::)?(?:std::)?[A-Za-z_][A-Za-z_0-9]*\((.*)\);?\s*$)"));
    QJsonArray commands;
    for (const auto &entry : EV3PythonCompiler::commandCatalog()) {
        const auto row = entry.toObject();
        const auto name = row.value("name").toString();
        const auto id = row.value("catalog").toString();
        const auto variants = name == "SendMessage"
            ? QStringList{"SendMessage.number", "SendMessage.text", "SendMessage.bool"} : QStringList{id};
        for (const auto &variant : variants) {
            if (!CommandCatalog::isVisible(variant)) continue;
            const auto cpp = CommandCatalog::find(variant);
            const auto pythonName = QStringLiteral("ev3.") + name;
            const auto pythonSyntax = [](QString arguments) {
                arguments.replace(QRegularExpression("\\btrue\\b"), "True");
                arguments.replace(QRegularExpression("\\bfalse\\b"), "False");
                arguments.replace("::", ".");
                return arguments;
            };
            const auto opening = cpp.signature.indexOf('(');
            auto signature = pythonName + (opening < 0 ? QStringLiteral("()") : pythonSyntax(cpp.signature.mid(opening)));
            auto matched = call.match(cpp.snippet);
            auto snippet = matched.hasMatch() ? pythonName + '(' + pythonSyntax(matched.captured(1)) + ')' : signature;
            if (name == "task") snippet = "@ev3.task\ndef Monitor():\n    pass";
            if (name == "mt19937") snippet = "generator = ev3.mt19937(12345)";
            if (name == "SharedValue") snippet = "counter = ev3.SharedValue(0)";
            auto category = cpp.category;
            if (!cpp.sensorGroup.isEmpty()) category += " / " + cpp.sensorGroup;
            commands.append(QJsonObject{{"id", "ev3-python:" + variant}, {"name", pythonName},
                {"title", cpp.title}, {"signature", signature}, {"snippet", snippet}, {"category", category},
                {"description", cpp.description}, {"example", "import ev3\n\n" + snippet},
                {"basic", CommandBrowser::isBasicTextCommand("EV3", variant)}});
        }
    }
    return commands;
}

QJsonArray MainWindow::textCommandCatalog(const QJsonObject &robot, bool includeReference) const {
    const auto controller = robot.value("controller").toString();
    if (controller == "NXT") return NXCCompiler::catalog();
    if (VexIQ::matches(robot)) return VexIQ::catalogue(dataDirectory("blocks") + "/vex-catalog.js", robot, activeLanguage() == "python");
    const auto group = ControllerProfile::resourceGroup(robot);
    if (group.isEmpty()) return {};

    const QDir directory(dataDirectory(group));
    const auto filename = ControllerProfile::pybricks(robot) ? "commands-pybricks.json" : "commands.json";
    QFile file(directory.filePath(filename));
    if (!file.open(QIODevice::ReadOnly)) return {};

    QJsonArray commands;
    for (const auto &item : QJsonDocument::fromJson(file.readAll()).array()) {
        auto command = item.toObject();
        if (group == "zmrobo" && !command.value("controllers").toArray().contains(controller)) continue;
        const auto models = command.value("models").toArray();
        if (!models.isEmpty() && !models.contains(robot.value("spikeModel").toString("Prime"))) continue;
        const auto overrides = command.value("controllerOverrides").toObject().value(controller).toObject();
        for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it) command.insert(it.key(), it.value());
        commands.append(command);
    }
    if (includeReference && group == "zmrobo")
        return CommandBrowser::withReference(commands, directory.filePath("commands-info.html"));
    return commands;
}

static QJsonArray e6CMenuCatalog(const QJsonArray &python, const QString &controller) {
    QHash<QString, QJsonObject> byName;
    for (const auto &entry : python) {
        const auto row = entry.toObject();
        byName.insert(row.value("id").toString().section('.', -1), row);
    }
    QJsonArray result;
    QSet<QString> added;
    static const QRegularExpression parameterName(QStringLiteral("([a-zA-Z_][a-zA-Z_0-9]*)$"));
    for (const auto &entry : E6CProgram::commands(controller)) {
        const auto row = entry.toObject();
        if (row.value("unavailable").toBool()) continue;
        const auto name = row.value("name").toString();
        if (name.isEmpty() || added.contains(name)) continue;
        added.insert(name);
        const auto parameters = row.value("parameters").toString().trimmed();
        const auto base = byName.value(name);
        const auto sourceId = base.value("id").toString();
        QStringList arguments, names;
        if (!parameters.isEmpty() && parameters != "void") {
            for (const auto &parameter : parameters.split(',')) {
                const auto param = parameterName.match(parameter.trimmed()).captured(1);
                names << (param.isEmpty() ? QStringLiteral("arg%1").arg(names.size()+1) : param);
                if (parameter.contains('*')) arguments << (parameter.contains("char") || parameter.contains("int8_t")
                    ? QStringLiteral("(") + parameter.section('*', 0, 0).trimmed() + QStringLiteral(" *)\"hello\"") : QStringLiteral("NULL"));
                else if (parameter.contains("speed", Qt::CaseInsensitive)) arguments << "30";
                else arguments << "1";
            }
        }
        const auto signature = row.value("returnType").toString() + ' ' + name + '(' +
            (parameters.isEmpty() ? QStringLiteral("void") : parameters) + ')';
        // Drive commands have typed direction strings, distinct ports and per-board limits.
        // Never substitute a generic text sample for a motor direction.
        if (name == "SetMotorPower") for (auto &value : arguments) value = "100";
        if (name == "SetMotorConstSpeedValue") arguments = {"1", "360", "1.5", "1", "0.001"};
        const auto snippet = base.value("nativeSnippet").toString(name + '(' + arguments.join(", ") + ");");
        auto category = base.value("categories").toObject().value(controller).toString(base.value("category").toString());
        if (category.isEmpty()) category = QStringLiteral("Дополнительные команды");
        result.append(QJsonObject{{"id", "e6c." + name}, {"name", name}, {"title", name},
            {"signature", signature}, {"snippet", snippet}, {"category", category},
            {"treeId", sourceId}, {"displayCode", name + '(' + names.join(", ") + ')'},
            {"controllers", QJsonArray{controller}}, {"description", base.value("nativeDescription").toString(base.value("description").toString())},
            {"example", base.value("nativeExample").toString("#include \"zmrobo.h\"\n\nvoid task1(void) {\n    " + snippet + "\n}")},
            {"basic", base.value("basic").toBool(CommandBrowser::isBasicTextCommand("ZMROBO", sourceId))}});
    }
    return result;
}

void MainWindow::refreshPlatformCommands() {
    if (!m_commands) return;
    const auto robot = editorRobotProfile(m_workspace->currentIndex() == 0 ? editor() : nullptr);
    const bool zm = ZMRobotData::isZM(robot);
    const auto controller = robot["controller"].toString("EV3");
    const bool uno = ControllerProfile::arduino(robot);
    const bool vex = VexIQ::matches(robot);
    const bool basic = controller == "EV3" && activeLanguage() == "basic";
    const bool e6C = ControllerProfile::zmNative(controller, activeLanguage());
    // The SDK catalogue is fixed for the lifetime of the window. Reuse it across
    // editor and toolbar refreshes, also when toggling C/C++ and the colour theme.
    if (e6C && !m_zmNativeMenus.contains(controller))
        m_zmNativeMenus.insert(controller, e6CMenuCatalog(textCommandCatalog(robot), controller));
    const auto cCatalog = e6C ? m_zmNativeMenus.value(controller) : QJsonArray();
    if (e6C && editor()) editor()->setCppCommands(cCatalog);
    const bool ev3Python = ControllerProfile::ev3Python(robot, activeProgramPath());
    const auto context = (uno ? "arduino/" : zm ? "zmrobo/" : vex ? "vex/" : "lego/") + controller +
        (controller == "SPIKE" ? "/" + ControllerProfile::spikeProfile(robot)
         : vex ? "/" + activeLanguage() : e6C ? "/" + activeLanguage() : basic ? QStringLiteral("/basic") : ev3Python ? QStringLiteral("/python") : QString());
    const auto previousHelpContext = m_commands->property("commandControllerContext").toString();
    if (!previousHelpContext.isEmpty() && previousHelpContext != context)
        CommandBrowser::clearHelp(this);
    const auto targetContext = context + '/' + activeProgramPath();
    const auto targets = m_vexCommandTargets.value(targetContext);
    QJsonObject targetSignature;
    for (auto it = targets.cbegin(); it != targets.cend(); ++it) targetSignature[it.key()] = it.value();
    const auto key = context + (CommandBrowser::coloured() ? "/coloured" : "/monochrome") +
        (Theme::isLight() ? "/light" : "/dark") +
        (vex ? targetContext + (m_commandScope->isChecked() ? "/full" : "/basic") +
            QString::fromUtf8(QJsonDocument(ProgramDevices::extract(robot)).toJson(QJsonDocument::Compact)) +
            QString::fromUtf8(QJsonDocument(targetSignature).toJson(QJsonDocument::Compact)) : QString());
    if (m_commands->property("platformContext").toString() == key) {
        // The tree can restore header geometry independently of its controller
        // context. Always keep the favorites gutter available after that restore.
        if (m_favorites && (m_commands->columnCount() <= CommandFavorites::StarColumn ||
                           m_commands->isColumnHidden(CommandFavorites::StarColumn) ||
                           m_commands->columnWidth(CommandFavorites::StarColumn) < 20 ||
                           m_commands->columnWidth(CommandFavorites::StarColumn) > 48))
            m_favorites->refresh();
        return;
    }
    const bool preserve = m_commands->property("commandControllerContext").toString() == context;
    auto itemPath = [](QTreeWidgetItem *item) {
        QStringList parts;
        for (auto *part = item; part; part = part->parent()) parts.prepend(part->text(0));
        return parts.join(QStringLiteral(" / "));
    };
    QSet<QString> expanded;
    QString selectedId;
    bool selectedCopy = false;
    const int scroll = m_commands->verticalScrollBar()->value();
    if (preserve) {
        for (QTreeWidgetItemIterator it(m_commands); *it; ++it)
            if ((*it)->isExpanded()) expanded.insert(itemPath(*it));
        if (auto *selected = m_commands->currentItem()) {
            selectedId = selected->data(0, Qt::UserRole).toString();
            selectedCopy = selected->data(0, CommandFavorites::CopyRole).toBool();
        }
    }
    QSignalBlocker blocked(m_commands);
    m_commands->setProperty("commandControllerContext", context);
    m_commands->setProperty("platformContext", key); m_commands->clear();
    m_commandsDock->setWindowTitle(uno ? studio::Localization::text("Команды Arduino Uno")
        : vex ? studio::Localization::text("Команды VEX IQ")
        : zm ? studio::Localization::text("Команды ZMROBO · ") + controller + (e6C ? (activeLanguage() == "cpp" ? QStringLiteral(" · C++") : QStringLiteral(" · C")) : QString())
        : controller == "SPIKE" ? tr("Команды SPIKE · %1").arg(
              ControllerProfile::pybricks(robot) ? QStringLiteral("Pybricks") : QStringLiteral("LEGO SPIKE App 3"))
        : basic ? studio::Localization::text("Команды BASIC для EV3")
        : ev3Python ? Localization::text("Команды Python для EV3")
        : studio::Localization::text("Команды LEGO · ") + controller);
    const auto templates = basic ? QJsonArray{} : CommandBrowser::controlTemplates(activeLanguage());
    QSet<QString> templateIds;
    for (const auto &value : templates) templateIds.insert(value.toObject().value("id").toString());
    if (uno) {
        QHash<QString, QJsonObject> byName;
        for (const auto &entry : arduino::ArduinoReference::commands()) {
            const auto row = entry.toObject();
            const auto name = row.value("name").toString();
            if (!byName.contains(name) && !row.value("snippet").toString().isEmpty()) byName.insert(name, row);
        }
        for (const auto &group : arduino::ArduinoReference::basicGroups()) for (const auto &name : group.second) {
            const auto row = byName.value(name);
            if (row.isEmpty()) continue;
            const auto category = "Основные команды / " + group.first;
            auto *branch = CommandBrowser::category(m_commands, category);
            auto *item = new QTreeWidgetItem(branch, {CommandBrowser::title(row)});
            item->setData(0, Qt::UserRole, "ino:" + row.value("id").toString());
            item->setData(0, Qt::UserRole + 2, row);
            CommandBrowser::applyAppearance(item, category);
            item->setToolTip(0, studio::Localization::displayText(row.value("description").toString()));
        }
    } else if (basic || ev3Python || zm || vex || controller == "SPIKE" || controller == "NXT") {
        const auto entries = e6C ? cCatalog : basic ? EV3BasicCompiler::catalog() :
                             ev3Python ? ev3PythonCommands() : textCommandCatalog(robot, true);
        const auto vexCatalogue = vex
            ? VexIQ::browserCatalogue(entries, m_commandScope->isChecked(), targets) : VexIQ::BrowserCatalogue{};
        const auto &catalog = vex ? vexCatalogue.commands : entries;
        const auto addCommand = [this, zm, vex](const QJsonObject &cmd, const QString &path) {
            auto *group = CommandBrowser::category(m_commands, path, zm);
            auto label = cmd.value("displayCode").toString(CommandBrowser::title(cmd));
            auto *item = new QTreeWidgetItem(group, {label});
            item->setData(0, Qt::UserRole, "zm:" + cmd["id"].toString());
            item->setData(0, Qt::UserRole + 2, cmd);
            CommandBrowser::applyAppearance(item, zm ? path.section(QStringLiteral(" / "), 0, 0) : path);
            if (vex) {
                const auto color = CommandBrowser::coloured()
                    ? CommandCatalog::displayColor(CommandCatalog::categoryColor(path), Theme::isLight())
                    : palette().color(QPalette::Text);
                const auto icon = VexIQ::commandIcon(cmd, color);
                if (!icon.isNull()) item->setIcon(0, icon);
            }
            item->setToolTip(0, label + "\n" + studio::Localization::displayText(cmd["description"].toString()));
        };
        QList<QJsonObject> commands;
        QHash<QString, QJsonObject> byId;
        for (const auto &value : catalog) {
            const auto cmd = value.toObject();
            if (!cmd["visible"].toBool(true) || templateIds.contains(cmd["id"].toString()) ||
                (zm && !cmd["controllers"].toArray().contains(controller)) || cmd["snippet"].toString().isEmpty()) continue;
            commands.append(cmd);
            const auto treeId = e6C ? cmd.value("treeId").toString() : cmd["id"].toString();
            if (!treeId.isEmpty()) byId.insert(treeId, cmd);
        }
        QSet<QString> placed;
        QStringList sectionOrder;
        if (zm) {
            QFile order(dataDirectory(QStringLiteral("zmrobo")) + "/command-trees.json");
            if (order.open(QIODevice::ReadOnly)) {
                const auto trees = QJsonDocument::fromJson(order.readAll()).object();
                auto tree = trees[controller].toArray();
                if (tree.isEmpty()) tree = trees["E6"].toArray();
                for (const auto &section : tree)
                    sectionOrder.append(section.toObject()["label"].toString());
                const auto addSection = [&](const auto &visit, const QJsonArray &nodes, const QString &path) -> void {
                    for (const auto &node : nodes) {
                        const auto entry = node.toObject();
                        const auto children = entry["children"].toArray();
                        if (!children.isEmpty()) {
                            const auto label = entry["label"].toString();
                            visit(visit, children, path.isEmpty() ? label : path + " / " + label);
                            continue;
                        }
                        const auto id = entry["commandId"].toString();
                        const auto command = byId.constFind(id);
                        if (command == byId.cend()) continue;
                        const auto actualId = command->value("id").toString();
                        if (placed.contains(actualId)) continue;
                        addCommand(*command, path);
                        placed.insert(actualId);
                    }
                };
                addSection(addSection, tree, {});
            }
        }
        for (const auto &cmd : commands) {
            if (!placed.contains(cmd["id"].toString()))
                addCommand(cmd, vex ? cmd.value("category").toString() : CommandBrowser::categoryPath(cmd, controller));
        }
        for (auto it = vexCatalogue.selectors.cbegin(); it != vexCatalogue.selectors.cend(); ++it) {
            const auto section = it.key();
            const auto &selector = it.value();
            auto *branch = CommandBrowser::category(m_commands, section);
            auto *row = new QTreeWidgetItem;
            row->setFlags(Qt::ItemIsEnabled);
            row->setFirstColumnSpanned(true);
            branch->insertChild(0, row);
            auto *choice = new QComboBox(m_commands);
            choice->setObjectName("vexCommandTarget");
            choice->setProperty("vexTargetSection", section);
            choice->setAccessibleName(Localization::text("Устройство для команд") + QStringLiteral(" · ") +
                                      Localization::displayText(section.section(QStringLiteral(" / "), -1)));
            choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            for (const auto &option : selector.options) {
                const auto name = option.id == "inertial:0"
                    ? Localization::text("Встроенный инерциальный датчик") : option.name;
                choice->addItem(option.port > 0
                    ? Localization::text("%1 · порт %2").arg(name).arg(option.port) : name, option.id);
            }
            choice->setCurrentIndex(choice->findData(selector.selected));
            choice->setEnabled(choice->count() > 1);
            m_commands->setItemWidget(row, 0, choice);
            connect(choice, qOverload<int>(&QComboBox::currentIndexChanged), this,
                    [this, choice, targetContext, section] {
                m_vexCommandTargets[targetContext][section] = choice->currentData().toString();
                CommandBrowser::clearHelp(this);
                // Rebuild after the native popup finishes dispatching the selection.
                QTimer::singleShot(0, this, &MainWindow::refreshPlatformCommands);
            });
        }
        if (!sectionOrder.isEmpty()) {
            const auto rank = [&sectionOrder](const QTreeWidgetItem *item) {
                const auto name = item->data(0, CommandBrowser::CategoryPathRole).toString();
                const int index = sectionOrder.indexOf(name);
                if (name == "Циклы, условия и функции") return int(sectionOrder.size()) + 1;
                return index < 0 ? int(sectionOrder.size()) : index;
            };
            QList<QTreeWidgetItem *> sections;
            while (m_commands->topLevelItemCount()) sections.append(m_commands->takeTopLevelItem(0));
            std::stable_sort(sections.begin(), sections.end(), [&rank](auto *one, auto *two) {
                return rank(one) < rank(two);
            });
            m_commands->addTopLevelItems(sections);
        }
    } else {
        for (const auto &cmd : CommandCatalog::visible()) {
            auto path = cmd.category;
            if (cmd.category == "Датчики") path += QStringLiteral(" / ") + (cmd.sensorGroup.isEmpty() ? QStringLiteral("Общие") : cmd.sensorGroup);
            auto *group = CommandBrowser::category(m_commands, path);
            auto *item = new QTreeWidgetItem(group, {cmd.signature});
            item->setData(0, Qt::UserRole, cmd.id);
            CommandBrowser::applyAppearance(item, cmd.subtype.isEmpty() ? path : cmd.subtype, cmd.color);
            item->setToolTip(0, cmd.signature + "\n" + studio::Localization::displayText(cmd.description));
        }
    }
    // The ZMROBO Python catalogue supplies elif, while True and sgn alongside
    // the shared Python templates. Keep their original IDs for favourites.
    QTreeWidgetItem *zmControls = nullptr;
    for (const auto &value : templates) {
        auto cmd = value.toObject();
        if (zm && !e6C) cmd.insert("category", QStringLiteral("Циклы, условия и функции"));
        const auto path = cmd.value("category").toString();
        auto *group = CommandBrowser::category(m_commands, path);
        if (zm && !e6C) zmControls = group;
        auto *item = new QTreeWidgetItem(group, {CommandBrowser::title(cmd)});
        item->setData(0, Qt::UserRole, "zm:" + cmd.value("id").toString());
        item->setData(0, Qt::UserRole + 2, cmd);
        item->setToolTip(0, CommandBrowser::example(cmd));
        CommandBrowser::applyAppearance(item, path);
    }
    if (zmControls) {
        const QStringList order{"control.if", "control.ifelse", "control.ifelifelse",
                                "control.while", "control.whiletrue", "control.for", "control.sgn"};
        const auto rank = [&order](const QTreeWidgetItem *item) {
            const auto i = order.indexOf(item->data(0, Qt::UserRole + 2).toJsonObject().value("id").toString());
            return i < 0 ? order.size() : i;
        };
        auto children = zmControls->takeChildren();
        std::stable_sort(children.begin(), children.end(), [&rank](auto *a, auto *b) {
            return rank(a) < rank(b);
        });
        zmControls->addChildren(children);
    }
    if (m_favorites) {
        if (vex) {
            const auto favoritesKey = QStringLiteral("commands/favorites/") + controller;
            QSettings settings;
            const auto saved = settings.value(favoritesKey).toStringList();
            auto migrated = saved;
            for (auto &id : migrated)
                if (id.startsWith("zm:vex.")) id = "zm:" + VexIQ::browserActionId(id.mid(3));
            migrated.removeDuplicates();
            if (migrated != saved) settings.setValue(favoritesKey, migrated);
        }
        m_favorites->setContext(ev3Python ? QStringLiteral("EV3-Python")
            : basic ? QStringLiteral("EV3-BASIC")
            : ControllerProfile::pybricks(robot) ? QStringLiteral("SPIKE-Pybricks") : controller);
        m_favorites->refresh();
    }
    for (QTreeWidgetItemIterator it(m_commands); *it; ++it) {
        auto *item = *it;
        item->setExpanded(preserve && expanded.contains(itemPath(item)));
        if (preserve && !selectedId.isEmpty() && item->data(0, Qt::UserRole).toString() == selectedId &&
            item->data(0, CommandFavorites::CopyRole).toBool() == selectedCopy) m_commands->setCurrentItem(item);
    }
    filterPlatformCommands();
    if (preserve) m_commands->verticalScrollBar()->setValue(scroll);
}

void MainWindow::filterPlatformCommands() {
    const auto context = m_commands->property("commandControllerContext").toString();
    const auto platform = context.startsWith("arduino/") ? QStringLiteral("Arduino") :
        context.startsWith("zmrobo/") ? QStringLiteral("ZMROBO") :
        context.isEmpty() ? QStringLiteral("EV3") : context.section('/', 1, 1);
    const bool showAll = m_commandScope->isChecked();
    const auto filter = [&](const auto &visit, QTreeWidgetItem *item) -> bool {
        if (item->data(0, CommandFavorites::FolderRole).toBool()) return true;
        if (m_commands->itemWidget(item, 0)) return false;
        bool matches = showAll;
        if (item->childCount()) {
            for (int i = 0; i < item->childCount(); ++i)
                matches = visit(visit, item->child(i)) || matches;
        } else if (!showAll) {
            const auto command = item->data(0, Qt::UserRole + 2).toJsonObject();
            auto id = item->data(0, Qt::UserRole).toString();
            if (id.startsWith("ino:"))
                id = item->data(0, Qt::UserRole + 2).toJsonObject().value("name").toString();
            else if (id.startsWith("zm:"))
                id.remove(0, 3);
            matches = command.value("basic").toBool(CommandBrowser::isBasicTextCommand(platform, id));
        }
        item->setHidden(!matches);
        return matches;
    };
    for (int i = 0; i < m_commands->topLevelItemCount(); ++i)
        filter(filter, m_commands->topLevelItem(i));
    if (auto *selected = m_commands->currentItem(); selected && selected->isHidden())
        m_commands->setCurrentItem(nullptr);
}
} // namespace studio
