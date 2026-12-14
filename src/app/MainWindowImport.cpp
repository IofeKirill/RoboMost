#include "Localization.h"
#include "MainWindow.h"
#include "ControllerProfile.h"
#include "ProjectImport.h"
#include "UserPaths.h"
#include "../blocks/BlocksEditor.h"
#include "../sim/World.h"
#include "../sim/Canvas.h"
#include <QtWidgets>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <optional>

namespace studio {
namespace {
QByteArray diagramInputs(const QString &file, const QJsonObject &project, const QJsonObject &robot) {
    const QJsonObject inputs{{"file", QFileInfo(file).absoluteFilePath()}, {"project", project}, {"robot", robot}};
    return QCryptographicHash::hash(QJsonDocument(inputs).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256);
}

QByteArray diagramSourceDigest(const QString &path) {
    QFile source(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return source.open(QIODevice::ReadOnly) && hash.addData(&source) ? hash.result() : QByteArray{};
}

QByteArray ev3DiagramGeneratorDigest() {
    const auto assets = BlocksEditor::assetDirectory();
    if (assets.isEmpty())
        return {};
    const QDir directory(assets);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QCoreApplication::applicationVersion().toUtf8());
    for (const auto *name : {"diagram.html", "ev3-diagram.js", "ev3-diagram-generator.js",
                             "ev3-diagram-expressions.js", "ev3-catalog.js", "ev3-blocks.js"}) {
        const auto digest = diagramSourceDigest(directory.filePath(QString::fromLatin1(name)));
        if (digest.isEmpty())
            return {};
        hash.addData(digest);
    }
    return hash.result();
}

QByteArray ev3DiagramBuildKey(const QByteArray &inputs, const QByteArray &generator) {
    return generator.isEmpty() ? QByteArray{} :
           QCryptographicHash::hash(inputs + generator, QCryptographicHash::Sha256);
}

QByteArray preparedDiagramSourceDigest(const QString &path, const QByteArray &key) {
    QFile manifest(path + ".diagram-build.json");
    if (key.isEmpty() || !manifest.open(QIODevice::ReadOnly))
        return {};
    const auto proof = QJsonDocument::fromJson(manifest.readAll()).object();
    if (proof.value("version").toInt() != 1 || proof.value("key").toString().toLatin1() != key.toHex())
        return {};
    const auto digest = diagramSourceDigest(path);
    return digest.toHex() == proof.value("sourceSha256").toString().toLatin1() ? digest : QByteArray{};
}

void savePreparedDiagramProof(const QString &path, const QByteArray &key, const QByteArray &sourceDigest) {
    if (key.isEmpty())
        return;
    const QJsonObject proof{{"version", 1}, {"key", QString::fromLatin1(key.toHex())},
                            {"sourceSha256", QString::fromLatin1(sourceDigest.toHex())}};
    const auto bytes = QJsonDocument(proof).toJson(QJsonDocument::Compact);
    QSaveFile manifest(path + ".diagram-build.json");
    // The prepared source is already saved. An unwritable cache must not
    // prevent the current compilation.
    if (manifest.open(QIODevice::WriteOnly) && manifest.write(bytes) == bytes.size())
        manifest.commit();
}
}

void MainWindow::addProjectToScene(const QString &selectedPath) {
    if (waterWorkspaceActive()) return;
    if (m_running || buildBusy()) {
        statusBar()->showMessage(studio::Localization::text("Останови выполнение перед добавлением проекта."), 5000);
        return;
    }
    auto path = selectedPath;
    if (path.isEmpty())
        path = QFileDialog::getOpenFileName(this, studio::Localization::text("Добавить роботов из проекта"), UserPaths::programDirectory(),
            "Проекты и программы (*.robomost *.ev3project *.zmblocks *.rmdiagram *.cpp *.cc *.cxx *.py *.nxc *.bas *.sb *.bp);;Все файлы (*)");
    if (path.isEmpty()) return;
    if (VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot) && m_blocks->isReady()) {
        QString error;
        if (!m_blocks->flush(&error)) {
            QMessageBox::warning(this, studio::Localization::text("Добавление проекта"), error);
            return;
        }
        m_blockProjects[m_contextRobot] = m_blocks->project();
    }
    auto directory = m_projectDir;
    if (directory.isEmpty()) {
        directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
            "/workspaces/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!QDir().mkpath(directory)) {
            QMessageBox::warning(this, studio::Localization::text("Добавление проекта"), studio::Localization::text("Не удалось создать рабочую папку общего проекта."));
            return;
        }
    }
    ProjectImport::Prepared imported;
    QString error;
    if (!ProjectImport::prepare(path, directory, m_world->scene(), &imported, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Добавление проекта"), error);
        return;
    }
    {
        QScopedValueRollback<bool> loading(m_loading, true);
        if (!m_world->loadScene(imported.scene, &error)) {
            QDir(imported.directory).removeRecursively();
            QMessageBox::warning(this, studio::Localization::text("Добавление проекта"), error);
            return;
        }
        m_projectDir = directory;
        for (auto it=imported.programs.cbegin(); it!=imported.programs.cend(); ++it) m_programs[it.key()] = it.value();
        for (auto it=imported.kinds.cbegin(); it!=imported.kinds.cend(); ++it) m_programKinds[it.key()] = it.value();
        for (auto it=imported.sourceRoots.cbegin(); it!=imported.sourceRoots.cend(); ++it) {
            m_programScopes[it.key()] = it.value();
            if (!m_sourceScopes.contains(it.value())) m_sourceScopes.append(it.value());
        }
        for (auto it=imported.blocks.cbegin(); it!=imported.blocks.cend(); ++it) {
            m_blockProjects[it.key()] = it.value();
            m_pendingImportedBlocks.insert(it.key());
        }
        for (auto it=imported.blockFiles.cbegin(); it!=imported.blockFiles.cend(); ++it)
            m_blockProgramFiles[it.key()] = it.value();
        for (const auto &file : imported.sourceFiles) if (!m_sourceFiles.contains(file)) m_sourceFiles.append(file);
        for (const auto &asset : imported.assetFiles) if (!m_assetFiles.contains(asset)) m_assetFiles.append(asset);
        refreshRobots();
        if ((m_contextRobot < 0 || m_world->robotConfig(m_contextRobot).isEmpty()) && !imported.addedRobots.isEmpty()) {
            m_contextRobot = imported.addedRobots.first();
            m_kind = m_programKinds.value(m_contextRobot, "field");
            m_entry = m_programs.value(m_contextRobot);
            const auto configuration = m_world->robotConfig(m_contextRobot);
            m_blocks->setRobotConfiguration(configuration);
            m_blocks->setProject(VisualProgram::isVisual(m_kind) ? m_blockProjects.value(m_contextRobot) : BlocksEditor::emptyProject(configuration["controller"].toString("EV3")));
            if (!VisualProgram::isVisual(m_kind) && !m_entry.isEmpty()) openSource(m_entry);
        }
        m_stack->setCurrentIndex(1);
        m_workspace->setCurrentIndex(1);
        m_canvas->clearHistory();
    }
    rememberRobotBank();
    m_dirty = true;
    refreshFiles();
    refreshPortAliases();
    syncWorkspaceLanguage();
    updateMonitor();
    m_canvas->fitToView();
    statusBar()->showMessage(studio::Localization::text("Из проекта «%1» добавлено роботов: %2").arg(imported.title).arg(imported.addedRobots.size()), 6000);
}

bool MainWindow::prepareImportedBlocks(QString *error, int onlyRobot) {
    if (error) error->clear();
    if (m_preparingImportedBlocks) {
        if (error) *error = "Подготовка программы уже выполняется.";
        return false;
    }
    QScopedValueRollback<bool> preparing(m_preparingImportedBlocks, true);
    std::optional<QByteArray> generator;
    // The simulator prepares runtime code from the same file shown in the code tab.
    for (auto it = m_blockProgramFiles.cbegin(); it != m_blockProgramFiles.cend(); ++it) {
        const int id = it.key();
        if (onlyRobot >= 0 && id != onlyRobot) continue;
        const auto robot = m_world->robotConfig(id);
        if (!VisualProgram::isVisual(m_programKinds.value(id)) || robot.isEmpty()) continue;
        QString readError;
        const auto project = readBlockProgramFile(it.value(), &readError);
        if (project.isEmpty()) {
            if (error) *error = readError;
            return false;
        }
        if (VisualProgram::kind(project) != m_programKinds.value(id) ||
            project.value("controller") != robot.value("controller")) {
            if (error) *error = QString("Программа «%1» предназначена для другого контроллера.")
                .arg(QFileInfo(it.value()).fileName());
            return false;
        }
        if (VisualProgram::kind(project) == "diagram") {
            auto inputs = diagramInputs(it.value(), project, robot);
            if (robot.value("controller") == "EV3" && !m_projectDir.isEmpty()) {
                if (!generator)
                    generator = ev3DiagramGeneratorDigest();
                inputs = ev3DiagramBuildKey(inputs, *generator);
                const auto generated = generatedBlockSourcePath(id);
                const auto digest = preparedDiagramSourceDigest(generated, inputs);
                if (!digest.isEmpty()) {
                    m_programs[id] = generated;
                    if (id == m_contextRobot)
                        m_entry = generated;
                    m_diagramBuilds[id] = {inputs, digest};
                    m_blockProjects[id] = project;
                    m_pendingImportedBlocks.remove(id);
                    continue;
                }
            }
            const auto build = m_diagramBuilds.value(id);
            if (build.inputs == inputs &&
                !build.source.isEmpty() && build.source == diagramSourceDigest(m_programs.value(id))) {
                m_blockProjects[id] = project;
                m_pendingImportedBlocks.remove(id);
                continue;
            }
            // The current editor can remain ready when the 2D field has focus.
            // Reuse it only for its current 2D robot binding.
            const QFileInfo file(it.value());
            auto *editor = qobject_cast<BlocksEditor *>(m_editors->currentWidget());
            if (editor && editor->isReady() && editor->isActive() && !editor->property("controller3D").isValid() &&
                QFileInfo(editor->property("path").toString()) == file && editor->project() == project &&
                robotBoundToProgram2D(it.value()) == id) {
                if (!writePreparedDiagram(id, *editor, robot, error)) return false;
                continue;
            }
            m_blockProjects[id] = project;
            m_pendingImportedBlocks.insert(id);
        } else {
            if (project == m_blockProjects.value(id) && QFileInfo(m_programs.value(id)).isFile() &&
                !m_pendingImportedBlocks.contains(id))
                continue;
            auto *editor = qobject_cast<BlocksEditor *>(m_editors->currentWidget());
            const QFileInfo programFile(it.value());
            if (robot.value("controller") == "EV3" && editor && editor->isReady() && editor->isActive() &&
                QFileInfo(editor->property("path").toString()) == programFile && editor->project() == project &&
                robotBoundToProgram2D(it.value()) == id) {
                editor->setRobotConfiguration(robot);
                QString syncError;
                if (editor->flush(&syncError) && editor->project() == project &&
                    editor->errors().isEmpty() && !editor->cppSource().trimmed().isEmpty()) {
                    if (!writeBlocksSource(id, editor->cppSource())) {
                        if (error) *error = "Не удалось подготовить программу из блоков.";
                        return false;
                    }
                    m_blockProjects[id] = project;
                    m_pendingImportedBlocks.remove(id);
                    continue;
                }
            }
            m_blockProjects[id] = project;
            m_pendingImportedBlocks.insert(id);
        }
    }
    if (m_pendingImportedBlocks.isEmpty() || (onlyRobot >= 0 && !m_pendingImportedBlocks.contains(onlyRobot))) return true;
    // Generate with the same WebView bridge as the editor, without moving the
    // user off the field or rebinding the visible editor to a different robot.
    BlocksEditor compiler(this);
    compiler.setObjectName("blocksBackgroundCompiler");
    compiler.hide();
    compiler.setActive(false);
    for (int id : m_pendingImportedBlocks.values()) {
        if (onlyRobot >= 0 && id != onlyRobot) continue;
        const auto robot = m_world->robotConfig(id);
        const auto kind = m_programKinds.value(id);
        if (!VisualProgram::isVisual(kind) || robot.isEmpty()) {
            m_pendingImportedBlocks.remove(id);
            continue;
        }
        const auto project = m_blockProjects.value(id);
        QString failure;
        if (!BlocksEditor::validateProject(project, &failure) ||
            VisualProgram::kind(project) != kind || project["controller"] != robot["controller"]) {
            if (failure.isEmpty()) failure = "Программа предназначена для другого контроллера.";
        } else {
            compiler.setActive(false);
            compiler.setRobotConfiguration(robot);
            compiler.setProject(project);
            QEventLoop loop;
            QTimer timeout;
            timeout.setSingleShot(true);
            const auto ready = connect(&compiler, &BlocksEditor::readyChanged, &loop, [&](bool value) { if (value) loop.quit(); });
            const auto failed = connect(&compiler, &BlocksEditor::errorOccurred, &loop, [&](const QString &message) {
                failure = message;
                loop.quit();
            });
            connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            compiler.setActive(true);
            compiler.reload();
            timeout.start(30000);
            if (!compiler.isReady() && failure.isEmpty()) loop.exec(QEventLoop::ExcludeUserInputEvents);
            disconnect(ready);
            disconnect(failed);
            if (failure.isEmpty()) {
                if (!compiler.isReady()) {
                    failure = "Не удалось открыть блоки добавленного робота.";
                } else if (kind == "diagram" && m_blockProgramFiles.contains(id)) {
                    writePreparedDiagram(id, compiler, robot, &failure);
                } else if (compiler.flush(&failure)) {
                    if (!compiler.errors().isEmpty()) failure = compiler.errors().join('\n');
                    else if (compiler.cppSource().trimmed().isEmpty())
                        failure = "В программе добавленного робота нет исполняемых блоков.";
                    else if (!writeBlocksSource(id, compiler.cppSource()))
                        failure = "Не удалось подготовить программу добавленного робота.";
                    else if (!m_blockProgramFiles.contains(id)) m_blockProjects[id] = compiler.project();
                }
            }
        }
        if (!failure.isEmpty()) {
            m_programs.remove(id);
            if (id == m_contextRobot) m_entry.clear();
            if (error) *error = failure;
            return false;
        }
        m_pendingImportedBlocks.remove(id);
    }
    return true;
}

bool MainWindow::writePreparedDiagram(int robotId, BlocksEditor &editor, const QJsonObject &robot, QString *error) {
    editor.setRobotConfiguration(robot);
    QString failure;
    if (editor.flush(&failure)) {
        const auto project = editor.project();
        const auto code = editor.cppSource();
        if (project.value("controller") != robot.value("controller"))
            failure = "Программа предназначена для другого контроллера.";
        else if (project.value("controller") == "SPIKE" &&
                 project.value("spikeProfile") != ControllerProfile::spikeProfile(robot))
            failure = "Блок-схема предназначена для другого профиля SPIKE.";
        else if (!editor.errors().isEmpty())
            failure = editor.errors().join('\n');
        else if (!writeBlocksSource(robotId, code))
            failure = "Не удалось подготовить блок-схему к сборке.";
        else {
            m_blockProjects[robotId] = project;
            auto inputs = diagramInputs(m_blockProgramFiles.value(robotId), project, robot);
            const auto sourceDigest = QCryptographicHash::hash(code.toUtf8(), QCryptographicHash::Sha256);
            if (robot.value("controller") == "EV3") {
                inputs = ev3DiagramBuildKey(inputs, ev3DiagramGeneratorDigest());
                savePreparedDiagramProof(m_programs.value(robotId), inputs, sourceDigest);
            }
            m_diagramBuilds[robotId] = {inputs, sourceDigest};
            m_pendingImportedBlocks.remove(robotId);
            return true;
        }
    }
    m_programs.remove(robotId);
    m_diagramBuilds.remove(robotId);
    if (robotId == m_contextRobot) m_entry.clear();
    if (error) *error = failure;
    return false;
}

bool MainWindow::prepareActiveBoundBlocks() {
    if (!m_blockProgramFiles.contains(m_contextRobot)) return true;
    QString error;
    auto *diagram = activeDiagramEditor();
    const auto path = m_blockProgramFiles.value(m_contextRobot);
    if (diagram && diagram->isReady() && !editing3DProgram() &&
        QFileInfo(diagram->property("path").toString()) == QFileInfo(path)) {
        if (writePreparedDiagram(m_contextRobot, *diagram, m_world->robotConfig(m_contextRobot), &error)) return true;
        QMessageBox::warning(this, studio::Localization::text("Блок-схема"), error);
        return false;
    }
    if (!prepareImportedBlocks(&error, m_contextRobot)) {
        QMessageBox::warning(this, studio::Localization::text("Программа из блоков"), error);
        return false;
    }
    m_entry = m_programs.value(m_contextRobot);
    return true;
}

bool MainWindow::selectDiagramRobot() {
    const auto path = activeProgramPath();
    if (VisualProgram::fileKind(path) != "diagram" || editing3DProgram()) return true;
    const int id = robotBoundToProgram2D(path);
    if (id < 0) {
        QMessageBox::information(this, studio::Localization::text("Блок-схема"), studio::Localization::text("Нажми «2D» и выбери совместимого робота для блок-схемы."));
        return false;
    }
    m_robotCombo->setCurrentIndex(m_robotCombo->findData(id));
    switchProgramContext(id);
    return true;
}
}
