#include "Localization.h"
#include "MainWindow.h"
#include "ProgramDevices.h"
#include "ControllerProfile.h"
#include "InstalledComponents.h"
#include "NXCCompiler.h"
#include "ProjectResources.h"
#include "Simulation3DPage.h"
#include "UserPaths.h"
#include "../blocks/BlocksEditor.h"
#include "../editor/CodeEditor.h"
#include "../sim/Canvas.h"
#include "../sim/FieldLibrary.h"
#include "../sim/World.h"
#include "../sim/ZMRobotData.h"
#include "../ui/CommandBrowser.h"
#include <QtWidgets>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSettings>
#include <QSaveFile>

namespace studio {
namespace {
const QString folderProjectFormat = QStringLiteral("robomost-folder-project");
const QString field2DFile = QStringLiteral("field-2d.ev3field");
const QString field3DFile = QStringLiteral("field-3d.json");

QJsonObject controllerProfile(const QString &controller) {
    const QString platform = QStringList{"E6", "M6", "E7"}.contains(controller) ? "zmrobo"
                           : controller == "UNO" ? "arduino" : "ev3";
    return {{"controller", controller}, {"platform", platform}};
}

QStringList controllersForFile(const QString &path) {
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (const auto kind = VisualProgram::fileKind(path); !kind.isEmpty()) {
        QFile source(path);
        if (source.open(QIODevice::ReadOnly) && source.size() <= 2 * 1024 * 1024) {
            const auto project = QJsonDocument::fromJson(source.readAll()).object();
            if (kind != VisualProgram::kind(project) || !BlocksEditor::validateProject(project)) return {};
            const auto id = project.value("controller").toString();
            if (QStringList{"EV3", "NXT", "SPIKE", "E6", "M6", "E7"}.contains(id)) return {id};
        }
        return {};
    }
    if (suffix == "py") return {"E6", "M6", "E7", "SPIKE"};
    if (suffix == "ino") return {"UNO"};
    if (suffix == "nxc") return {"NXT"};
    if (QStringList{"c", "cpp", "cc", "cxx"}.contains(suffix)) return {"EV3"};
    return {};
}

QString controllerLabel(const QString &controller) {
    if (controller == "UNO") return "Arduino Uno";
    if (QStringList{"E6", "M6", "E7"}.contains(controller)) return "ZMROBO " + controller;
    return "LEGO " + controller;
}

bool writeFile(const QString &path, const QByteArray &bytes, QString *error) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        *error = "Не удалось создать папку «" + QFileInfo(path).absolutePath() + "».";
        return false;
    }
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit()) return true;
    *error = file.errorString();
    return false;
}

bool readObject(const QString &path, QJsonObject *object, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = file.errorString();
        return false;
    }
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) {
        *error = "Не удалось прочитать «" + QFileInfo(path).fileName() + "». " + parse.errorString();
        return false;
    }
    *object = document.object();
    return true;
}

QString projectPathKey(const QString &path) {
    const QFileInfo file(path);
    const auto canonical = file.canonicalFilePath();
    const auto absolute = canonical.isEmpty() ? QDir::cleanPath(file.absoluteFilePath()) : canonical;
#ifdef Q_OS_WIN
    return absolute.toCaseFolded();
#else
    return absolute;
#endif
}

QByteArray projectFingerprint(const QString &path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return {};
    return hash.result();
}

QJsonValue renameProgramReference(const QJsonValue &value, const QString &from, const QString &to) {
    if (value.isArray()) {
        QJsonArray rows;
        for (const auto row : value.toArray()) rows.append(renameProgramReference(row, from, to));
        return rows;
    }
    if (!value.isObject()) return value;
    auto object = value.toObject();
    bool renamed = false;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.key() == "robotAssets") continue;
        if (it.key() == "reference" || it.key() == "programReference") {
            auto reference = it.value().toObject();
            if (reference.value("path").toString() == from) {
                reference["path"] = to;
                it.value() = reference;
                renamed = true;
            }
        } else {
            it.value() = renameProgramReference(it.value(), from, to);
        }
    }
    if (renamed && object.value("name").toString() == QFileInfo(from).fileName())
        object["name"] = QFileInfo(to).fileName();
    return object;
}

QString selectNewProjectPath(QWidget *parent, const QString &suggested, const QString &sourceDirectory = {}) {
    auto path = QFileDialog::getSaveFileName(parent, studio::Localization::text("Сохранить проект RoboMost"), suggested,
                                            "Проект RoboMost (*.robomost)");
    if (path.isEmpty()) return {};
    if (!path.endsWith(".robomost", Qt::CaseInsensitive)) path += ".robomost";
    const QFileInfo file(path);
    QDir directory = file.absoluteDir();
    if (directory.dirName().compare(file.completeBaseName(), Qt::CaseInsensitive) != 0 ||
        (!sourceDirectory.isEmpty() && projectPathKey(directory.absolutePath()) == projectPathKey(sourceDirectory)))
        directory.setPath(directory.filePath(file.completeBaseName()));
    const auto manifest = directory.absoluteFilePath(file.fileName());
    if (QFileInfo::exists(manifest)) {
        QMessageBox::information(parent, studio::Localization::text("Проект RoboMost"), studio::Localization::text("Проект с таким именем уже существует. Укажи другое имя или открой существующий проект."));
        return {};
    }
    if (!directory.entryList({"*.robomost"}, QDir::Files | QDir::Hidden).isEmpty()) {
        QMessageBox::warning(parent, studio::Localization::text("Проект RoboMost"), studio::Localization::text("В этой папке уже есть другой проект. Укажи другую папку или имя."));
        return {};
    }
    return manifest;
}

QString programMemoryKey(const QString &path) {
    const QFileInfo file(path);
    auto key = file.canonicalFilePath();
    if (key.isEmpty()) key = file.absoluteFilePath();
#ifdef Q_OS_WIN
    key = key.toCaseFolded();
#endif
    return QStringLiteral("programMemory/") + QString::fromLatin1(
        QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex());
}

QJsonObject validMemoryCells(const QJsonObject &cells) {
    QJsonObject result;
    for (auto it = cells.constBegin(); it != cells.constEnd(); ++it) {
        bool ok = false;
        const int index = it.key().toInt(&ok);
        const auto value = it.value();
        if (ok && index >= 1 && index <= ZMRobotData::MemoryCellCount && value.isDouble()
            && std::isfinite(value.toDouble()) && std::abs(value.toDouble()) <= 1e9 && value.toDouble() != 0)
            result[QString::number(index)] = value;
    }
    return result;
}

QByteArray starterProgram(const QString &controller, const QString &spikeProfile = {}) {
    if (controller == "UNO") return "void setup() {\n}\n\nvoid loop() {\n}\n";
    if (controller == "NXT") return NXCCompiler::starter().toUtf8();
    if (controller == "SPIKE" && spikeProfile.startsWith("pybricks-")) {
        const QByteArray hub = spikeProfile == "pybricks-essential" ? "EssentialHub" : "PrimeHub";
        return "from pybricks.hubs import " + hub + "\n\nhub = " + hub + "()\n";
    }
    if (controller == "SPIKE") return "import runloop\n\nasync def main():\n    pass\n\nrunloop.run(main())\n";
    if (controller == "EV3") return "int main()\n{\n    return 0;\n}\n";
    return ZMRobotData::pythonStarter();
}
} // namespace

void MainWindow::showCodePage(bool blocks) {
    if (!m_codeWorkspace) return;
    m_workspace->setTabVisible(m_workspace->indexOf(m_codeWorkspace), true);
    m_codeWorkspace->setCurrentWidget(blocks ? static_cast<QWidget *>(m_blocks) : m_textCodePage);
    m_workspace->setCurrentWidget(m_codeWorkspace);
    if (!m_loading) {
        syncWorkspaceLanguage();
        refreshPlatformCommands();
        updateWorkspaceVisibility();
    }
}

bool MainWindow::robotBlocksPageActive() const {
    return m_workspace && m_workspace->currentWidget() == m_codeWorkspace &&
           m_codeWorkspace->currentWidget() == m_blocks;
}

QString MainWindow::activeProgramPath() const {
    if (!m_workspace || m_workspace->currentWidget() != m_codeWorkspace) return {};
    if (robotBlocksPageActive()) return m_blockProgramFiles.value(m_contextRobot);
    const auto *tab = m_editors->currentWidget();
    return tab ? tab->property("path").toString() : QString();
}

QString MainWindow::programController(const QString &path) const {
    if (path.isEmpty()) return {};
    const auto full = QFileInfo(path).absoluteFilePath();
    const auto known = m_programControllers.value(full);
    if (!known.isEmpty()) return known;
    const auto possible = controllersForFile(full);
    if (possible.size() == 1) return possible.first();
    for (int index = 0; index < m_editors->count(); ++index) {
        const auto *tab = m_editors->widget(index);
        const auto controller = tab->property("controller3D").toString();
        if (possible.contains(controller) && QFileInfo(tab->property("path").toString()) == QFileInfo(full))
            return controller;
    }
    for (auto row = m_programs.cbegin(); row != m_programs.cend(); ++row)
        if (row.value() == full) return m_world->robotConfig(row.key()).value("controller").toString();
    return {};
}

void MainWindow::rememberProgramController(const QString &path, const QString &controller) {
    if (path.isEmpty() || controller.isEmpty()) return;
    const auto full = QFileInfo(path).absoluteFilePath();
    if (m_programControllers.value(full) != controller) {
        m_programControllers[full] = controller;
        if (m_folderProject && !m_loading) m_dirty = true;
    }
}

QJsonObject MainWindow::programCells(const QString &path, const QJsonObject &fallback) const {
    if (path.isEmpty()) return fallback;
    const auto saved = QSettings().value(programMemoryKey(path));
    if (saved.isValid()) return validMemoryCells(QJsonDocument::fromJson(saved.toByteArray()).object());
    for (int i = 0; i < m_robotCombo->count(); ++i) {
        const int id = m_robotCombo->itemData(i).toInt();
        const auto file = robotProgramFile(id);
        if (file.isEmpty() || QFileInfo(file) != QFileInfo(path)) continue;
        const auto cells = m_world->robotConfig(id).value("cells").toObject();
        if (!cells.isEmpty()) return validMemoryCells(cells);
    }
    const auto remote = m_simulation3D->linkedProgramCells();
    for (auto it = remote.cbegin(); it != remote.cend(); ++it)
        if (QFileInfo(it.key()) == QFileInfo(path) && !it.value().isEmpty()) return validMemoryCells(it.value());
    return validMemoryCells(fallback);
}

void MainWindow::setProgramCells(const QString &path, const QJsonObject &values, bool store) {
    if (path.isEmpty()) return;
    const auto cells = validMemoryCells(values);
    if (store) {
        QSettings().setValue(programMemoryKey(path), QJsonDocument(cells).toJson(QJsonDocument::Compact));
        if (!m_loading && !m_projectPath.isEmpty()) m_dirty = true;
    }
    for (int i = 0; i < m_robotCombo->count(); ++i) {
        const int id = m_robotCombo->itemData(i).toInt();
        const auto file = robotProgramFile(id);
        if (!file.isEmpty() && QFileInfo(file) == QFileInfo(path))
            m_world->setInitialCells(id, cells, !m_running && m_processes.isEmpty());
    }
    m_simulation3D->setProgramCells(path, cells);
    refreshRobotMemory();
}

void MainWindow::reconcileProgramCells() {
    QSet<QString> paths;
    for (int i = 0; i < m_robotCombo->count(); ++i) {
        const int id = m_robotCombo->itemData(i).toInt();
        if (ZMRobotData::isZM(m_world->robotConfig(id))) paths.insert(robotProgramFile(id));
    }
    const auto linked = m_simulation3D->linkedProgramCells();
    for (auto it = linked.cbegin(); it != linked.cend(); ++it) paths.insert(it.key());
    paths.remove(QString());
    for (const auto &path : paths)
        setProgramCells(path, programCells(path), false);
}

void MainWindow::updateFileWorkspaceControls() {
    if (!m_sendTo2D || !m_simulation3D) return;
    if (m_projectName) {
        const auto projectName = m_projectPath.isEmpty() ? QString() : QFileInfo(m_projectPath).completeBaseName();
        m_projectName->setText(m_projectName->fontMetrics().elidedText(projectName, Qt::ElideMiddle, m_projectName->maximumWidth()));
        m_projectName->setToolTip(projectName);
    }
    const auto path = activeProgramPath();
    const auto *code = editor();
    const QSignalBlocker minimapButtonSignals(m_codeMinimapButton);
    m_codeMinimapButton->setVisible(code != nullptr);
    m_codeMinimapButton->setChecked(code && code->minimapVisible());
    const bool work = m_stack->currentWidget() == m_workspace;
    const bool codePage = work && m_workspace->currentWidget() == m_codeWorkspace;
    const bool hasFile = !path.isEmpty() && !controllersForFile(path).isEmpty();
    const bool blocksPage = robotBlocksPageActive();
    const bool inlineVisual = blocksPage && VisualProgram::isVisual(m_kind) && m_contextRobot >= 0;
    const auto controller = inlineVisual ? m_blocks->project().value("controller").toString() : programController(path);
    const auto bound2D = hasFile ? bound2DRobotName(path) : inlineVisual
        ? m_world->robotConfig(m_contextRobot).value("name").toString() : QString();
    const auto bound3D = hasFile ? m_simulation3D->boundRobotName(path) : QString();
    const int codeIndex = m_workspace->indexOf(m_codeWorkspace);
    const int scene3D = m_workspace->indexOf(m_simulation3D);
    auto *codeMode = findChild<QPushButton *>("workspaceCode");
    const bool water = waterWorkspaceActive();
    findChild<QAction *>("workspaceModesTool")->setVisible(work);
    codeMode->setVisible(work && m_workspace->isTabVisible(codeIndex));
    codeMode->setChecked(codePage);
    m_sendTo2D->setVisible(work && !water);
    m_sendTo2D->setChecked(work && m_workspace->currentIndex() == 1);
    m_sendTo3D->setVisible(work);
    m_sendTo3D->setChecked(work && m_workspace->currentIndex() == scene3D);
    m_sendTo3D->setText(m_workspace->tabText(scene3D));
    const auto simulation3D = InstalledComponents::for3DSection(water);
    const bool has3D = InstalledComponents::available(simulation3D);
    m_sendTo2D->setToolTip(!bound2D.isEmpty() ? studio::Localization::text("Обновить программу робота «") + bound2D + studio::Localization::text("» и открыть 2D") :
        hasFile ? studio::Localization::text("Назначить текущую программу роботу и открыть 2D") : studio::Localization::text("Открыть 2D"));
    const bool compatible3D = controller.isEmpty() ||
        (controller != "SPIKE" && InstalledComponents::availableIn3D(controller, water));
    m_sendTo3D->setEnabled(has3D && (!codePage || compatible3D));
    m_sendTo3D->setToolTip(!has3D ? InstalledComponents::unavailableReason(simulation3D) :
        controller == "SPIKE" ? studio::Localization::text("Программы SPIKE запускаются в 2D-модели.") :
        water && !compatible3D ? studio::Localization::text("На водных полигонах доступны EV3, E6 и Arduino Uno.") :
        !compatible3D ? InstalledComponents::unavailableReason(InstalledComponents::forController(controller)) :
        !bound3D.isEmpty() ? studio::Localization::text("Обновить программу робота «") + bound3D + studio::Localization::text("» и открыть 3D") :
        hasFile || inlineVisual ? studio::Localization::text("Назначить текущую программу роботу и открыть 3D") : studio::Localization::text("Открыть 3D"));
    const bool zm = ZMRobotData::supportedController(controller) ||
                    (path.endsWith(".py", Qt::CaseInsensitive) && activePlatform() == "zmrobo");
    m_programMemoryButton->setVisible(hasFile && zm);
    QStringList assignments;
    if (!bound2D.isEmpty()) assignments << "2D — " + bound2D;
    if (!bound3D.isEmpty()) assignments << "3D — " + bound3D;
    m_modelProgramStatus->setText(assignments.isEmpty() ? QString() : studio::Localization::text("Привязка программы: ") + assignments.join("  ·  "));
    m_modelProgramStatus->setToolTip(m_modelProgramStatus->text());
}

void MainWindow::transferCurrentProgram(bool threeDimensional) {
    const bool water = waterWorkspaceActive();
    if (!threeDimensional && water) return;
    if (threeDimensional && !InstalledComponents::available(InstalledComponents::for3DSection(water))) return;
    const auto installed = [threeDimensional, water](const QString &controller) {
        return threeDimensional ? controller != "SPIKE" && InstalledComponents::availableIn3D(controller, water)
                                : InstalledComponents::available(InstalledComponents::forController(controller));
    };
    auto current = activeProgramPath();
    const bool inlineVisual = current.isEmpty() && robotBlocksPageActive() &&
        VisualProgram::isVisual(m_kind) && m_contextRobot >= 0;
    auto controller = inlineVisual ? m_blocks->project().value("controller").toString() : programController(current);
    if (!controller.isEmpty() && !installed(controller)) return;
    if (current.isEmpty() && !inlineVisual) {
        if (threeDimensional) open3D();
        else open2D();
        return;
    }
    if (!saveSources()) return;
    if (inlineVisual && !threeDimensional) {
        open2D();
        return;
    }
    if (inlineVisual) {
        const auto robotId = m_contextRobot;
        const auto kind = m_kind;
        const auto project = m_blocks->project();
        if (m_projectDir.isEmpty()) m_projectDir = projectWorkspace();
        const auto extension = VisualProgram::extension(kind);
        const auto base = QString("Программа робота %1").arg(robotId + 1);
        const QDir directory(m_projectDir);
        current = directory.filePath(base + extension);
        for (int number = 2; QFileInfo::exists(current); ++number)
            current = directory.filePath(base + "-" + QString::number(number) + extension);
        QString error;
        if (!writeFile(current, QJsonDocument(project).toJson(), &error)) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение программы"), error);
            return;
        }
        if (!setRobotProgram2D(robotId, current)) return;
        openBlockProgramFile(current, controller);
    }
    if (!threeDimensional && robotBoundToProgram2D(current) >= 0) {
        transferProgramTo2D(current, controller);
        return;
    }
    if (threeDimensional && !m_simulation3D->boundRobotName(current).isEmpty()) {
        open3D();
        m_simulation3D->focusProgram(current, controller);
        return;
    }
    if (controller.isEmpty()) {
        const auto possible = controllersForFile(current);
        if (possible.isEmpty()) return;
        QStringList choices;
        for (const auto &candidate : possible)
            if (installed(candidate)) choices.append(candidate);
        if (choices.isEmpty()) {
            QMessageBox::information(this, studio::Localization::text("Передать программу"), studio::Localization::text("Установи контроллер программы через установщик RoboMost."));
            return;
        }
        if (ControllerProfile::sourceKind(current) == "python") {
            QFile input(current);
            if (input.open(QIODevice::ReadOnly)) {
                const auto code = QString::fromUtf8(input.readAll());
                for (const auto &candidate : possible)
                    if (!ControllerProfile::pythonCompatible(controllerProfile(candidate), code)) choices.removeAll(candidate);
            }
        }
        if (choices.isEmpty()) {
            QMessageBox::warning(this, studio::Localization::text("Передать программу"), studio::Localization::text("Проверь команды контроллера в программе."));
            return;
        }
        if (choices.contains(m_defaultProgramController)) controller = m_defaultProgramController;
        else if (choices.size() == 1) controller = choices.first();
        else {
            QStringList labels;
            for (const auto &candidate : choices) labels << controllerLabel(candidate);
            bool accepted = false;
            const auto label = QInputDialog::getItem(this, studio::Localization::text("Контроллер программы"), studio::Localization::text("Для какого контроллера написана программа?"),
                                                     labels, 0, false, &accepted);
            if (!accepted) return;
            controller = choices.value(labels.indexOf(label));
        }
        rememberProgramController(current, controller);
    }
    if (threeDimensional) {
        if (controller == "SPIKE") {
            updateFileWorkspaceControls();
            QMessageBox::information(this, "SPIKE", studio::Localization::text("Программы SPIKE запускаются в 2D-модели."));
            return;
        }
        open3D();
        m_simulation3D->assignProgramFromEditor(current, controller);
    } else transferProgramTo2D(current, controller);
}

void MainWindow::resetFileWorkspace(const QString &directory, const QString &path) {
    m_arduinoModelReturn = false;
    stop();
    QScopedValueRollback<bool> loading(m_loading, true);
    m_blocks->setActive(false);
    CommandBrowser::clearHelp(this);
    clearEditors(true);
    m_projectPath = path;
    m_projectDir = directory;
    m_fieldPath.clear();
    m_defaultProgramController.clear();
    m_standaloneProgram.clear();
    m_folderProject = !path.isEmpty();
    m_programControllers.clear();
    m_sourceFiles.clear();
    m_sourceScopes.clear();
    m_assetFiles.clear();
    m_entry.clear();
    m_kind = "field";
    m_contextRobot = -1;
    m_programs.clear();
    m_programKinds.clear();
    m_programScopes.clear();
    m_blockProjects.clear();
    m_blockProgramFiles.clear();
    m_pendingImportedBlocks.clear();
    m_robotBanks.clear();
    m_robotProgramBanks.clear();
    m_activeRobotBank = "normal";
    m_blocks->setProject(BlocksEditor::emptyProject());
    auto blank = World::defaultScene("empty");
    blank["robots"] = QJsonArray{};
    m_world->loadScene(blank);
    m_canvas->clearHistory();
    m_simulation3D->setProjectState({}, directory);
    { const QSignalBlocker mode(m_mode); m_mode->setCurrentIndex(m_mode->findData("tasks")); }
    refreshFieldCatalogue();
    syncFieldControls();
    refreshRobots();
    m_dirty = false;
}

void MainWindow::newProject() {
    newPlatformProject({});
}

void MainWindow::newPlatformProject(const QString &platform) {
    QDialog dialog(this);
    dialog.setObjectName("projectLanguageDialog");
    dialog.setWindowTitle(studio::Localization::text("Создать проект"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *controller = new QComboBox;
    controller->setObjectName("projectController");
    int selected = -1;
    for (const auto &id : {"EV3", "NXT", "SPIKE", "E6", "M6", "E7", "UNO"}) {
        if (!platform.isEmpty() && controllerProfile(id).value("platform").toString() != platform)
            continue;
        controller->addItem(controllerLabel(id), id);
        const int row = controller->count() - 1;
        const auto component = InstalledComponents::forController(QString::fromLatin1(id));
        if (InstalledComponents::configureItem(*controller, row, component) && selected < 0)
            selected = row;
    }
    controller->setCurrentIndex(selected);
    form->addRow(studio::Localization::text("Контроллер программы"), controller);
    auto *spikeProfile = new QComboBox;
    spikeProfile->setObjectName("projectSpikeProfile");
    spikeProfile->addItem("SPIKE Prime · LEGO SPIKE App 3", "lego-prime");
    spikeProfile->addItem("SPIKE Prime · Pybricks", "pybricks-prime");
    spikeProfile->addItem("SPIKE Essential · Pybricks", "pybricks-essential");
    form->addRow(studio::Localization::text("Хаб и прошивка"), spikeProfile);
    auto *kind = new QComboBox;
    kind->setObjectName("projectProgramKind");
    form->addRow(studio::Localization::text("Программа"), kind);
    layout->addLayout(form);
    auto *platformNotice = new QLabel(studio::Localization::text("Установи нужную платформу через установщик RoboMost."));
    platformNotice->setObjectName(QStringLiteral("projectPlatformNotice"));
    platformNotice->setWordWrap(true);
    layout->addWidget(platformNotice);
    const auto fillKinds = [controller, kind, spikeProfile, form, platformNotice] {
        const auto id = controller->currentData().toString();
        const bool spike = id == "SPIKE";
        spikeProfile->setVisible(spike);
        if (auto *label = form->labelForField(spikeProfile)) label->setVisible(spike);
        platformNotice->setVisible(id.isEmpty());
        const auto language = ControllerProfile::language(controllerProfile(id));
        kind->clear();
        if (id.isEmpty()) return;
        kind->addItem(language == "python" ? "Python" : language == "nxc" ? "NXC" :
                      language == "ino" ? studio::Localization::text("Скетч Arduino") : "C++", "text");
        if (id != "UNO" && (!spike || spikeProfile->currentData() == "lego-prime"))
            kind->addItem(studio::Localization::text("Блоки"), "blocks");
        if (VisualProgram::supportsDiagram(id)) kind->addItem(studio::Localization::text("Блок-схема"), "diagram");
    };
    connect(controller, &QComboBox::currentIndexChanged, &dialog, fillKinds);
    connect(spikeProfile, &QComboBox::currentIndexChanged, &dialog, fillKinds);
    fillKinds();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(studio::Localization::text("Продолжить…"));
    buttons->button(QDialogButtonBox::Ok)->setEnabled(selected >= 0);
    buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
    auto *presentation = buttons->addButton(QString(), QDialogButtonBox::ActionRole);
    presentation->setObjectName("projectPresentationButton");
    const auto selectedPresentation = [platform, controller] {
        if (!platform.isEmpty()) return presentationForPlatform(platform);
        const auto id = controller->currentData().toString();
        return id.isEmpty() ? PresentationDeck::None
                            : presentationForPlatform(controllerProfile(id).value("platform").toString());
    };
    const auto updatePresentation = [presentation, selectedPresentation] {
        const auto deck = selectedPresentation();
        presentation->setText(presentationTitle(deck));
        presentation->setVisible(deck != PresentationDeck::None);
    };
    connect(controller, &QComboBox::currentIndexChanged, &dialog, updatePresentation);
    connect(presentation, &QPushButton::clicked, &dialog, [this, &dialog, selectedPresentation] {
        showPresentation(selectedPresentation(), &dialog);
    });
    updatePresentation();
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    const auto id = controller->currentData().toString();
    if (id.isEmpty() || !InstalledComponents::available(InstalledComponents::forController(id))) return;
    const auto path = selectNewProjectPath(this, UserPaths::projectSuggestion("Новый проект.robomost"));
    if (path.isEmpty() || !maybeSave()) return;
    const QFileInfo file(path);
    const auto selectedSpike = id == "SPIKE" ? spikeProfile->currentData().toString() : QString();
    const auto programKind = kind->currentData().toString();
    const bool blocks = VisualProgram::isVisual(programKind);
    const auto extension = blocks ? VisualProgram::extension(programKind) : ControllerProfile::extension(controllerProfile(id));
    const auto program = file.absoluteDir().absoluteFilePath(file.completeBaseName() + extension);
    if (QFileInfo::exists(program)) {
        QMessageBox::warning(this, studio::Localization::text("Создание проекта"), studio::Localization::text("В этой папке уже есть файл «") + QFileInfo(program).fileName() + "».");
        return;
    }
    const auto contents = programKind == "diagram" ? QJsonDocument(BlocksEditor::emptyDiagram(id)).toJson() :
                          blocks ? QJsonDocument(BlocksEditor::emptyProject(id)).toJson() : starterProgram(id, selectedSpike);
    QString error;
    if (!writeFile(program, contents, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Создание проекта"), error);
        return;
    }

    workspaceProjectClosed();
    resetFileWorkspace(file.absolutePath(), path);
    m_defaultProgramController = id;
    int robotId;
    {
        QScopedValueRollback<bool> loading(m_loading, true);
        robotId = addBareRobot2D(id, {}, selectedSpike);
        m_canvas->setSelectedRobot(robotId);
    }
    m_stack->setCurrentWidget(m_workspace);
    rememberProgramController(program, id);
    if (programKind == "diagram" && robotId >= 0 && setRobotProgram2D(robotId, program))
        showRobotProgram2D(robotId);
    else if (blocks) openBlockProgramFile(program, id);
    else openSource(program);
    showCodePage();
    if (writeProject(path)) {
        UserPaths::rememberProjectFile(path);
        UserPaths::rememberProgramFile(path);
    } else m_dirty = true;
    setWindowTitle(file.completeBaseName() + " — RoboMost");
    refreshFiles();
    updateFileWorkspaceControls();
}

void MainWindow::openProjectDialog() {
    const auto path = QFileDialog::getOpenFileName(this, studio::Localization::text("Открыть проект"),
        m_folderProject ? m_projectDir : UserPaths::programDirectory(),
        "Проект RoboMost (*.robomost *.ev3project);;Все файлы (*)");
    if (!path.isEmpty()) openProject(path);
}

void MainWindow::openStandaloneProgramDialog() {
    const auto path = QFileDialog::getOpenFileName(this, studio::Localization::text("Открыть программу"),
        m_folderProject ? m_projectDir : UserPaths::programDirectory(),
        "Программы (*.cpp *.cc *.cxx *.c *.py *.ino *.nxc *.zmblocks *.rmdiagram);;C++ (*.cpp *.cc *.cxx *.c);;"
        "Python (*.py);;Скетч Arduino (*.ino);;NXC (*.nxc);;Блоки (*.zmblocks);;Блок-схема (*.rmdiagram)");
    if (!path.isEmpty()) openStandaloneProgram(path);
}

void MainWindow::openDiagramExample(const QString &filename) {
    const auto *editor = activeDiagramEditor();
    const auto controller = editor ? editor->project().value("controller").toString() : QStringLiteral("EV3");
    const bool zmrobo = ZMRobotData::supportedController(controller);
    const auto example = zmrobo ? "zmrobo-" + filename : filename;
    const auto source = QDir(dataDirectory(zmrobo ? "zmrobo" : "examples")).filePath("diagrams/" + filename);
    QString error;
    auto project = readBlockProgramFile(source, &error);
    if (project.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Пример блок-схемы"), error);
        return;
    }
    if (zmrobo) project["controller"] = controller;
    createDiagramFile(project, example, source);
}

void MainWindow::createDiagramFile(const QJsonObject &project, const QString &filename, const QString &example) {
    const auto suggestion = m_folderProject ? QDir(m_projectDir).filePath(filename)
                                            : UserPaths::programSuggestion(filename);
    const QString title = example.isEmpty() ? "Создать блок-схему" : "Сохранить копию примера";
    auto path = QFileDialog::getSaveFileName(this, title, suggestion, "Блок-схема (*.rmdiagram)");
    if (path.isEmpty()) return;
    if (VisualProgram::fileKind(path) != "diagram") path += ".rmdiagram";
    if ((!example.isEmpty() && QFileInfo(path) == QFileInfo(example)) ||
        QFileInfo(path) == QFileInfo(activeProgramPath())) {
        QMessageBox::warning(this, title, studio::Localization::text("Выбери новое имя файла."));
        return;
    }
    QString error;
    if (!writeFile(path, QJsonDocument(project).toJson(), &error)) {
        QMessageBox::warning(this, title, error);
        return;
    }
    openStandaloneProgram(path);
}

bool MainWindow::openStandaloneProgram(const QString &path) {
    const auto supported = controllersForFile(path);
    if (!QFileInfo(path).isFile() || supported.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Открыть программу"), studio::Localization::text("Выбери файл поддерживаемого формата."));
        return false;
    }
    if (supported.size() == 1) {
        const auto component = InstalledComponents::forController(supported.first());
        if (!InstalledComponents::available(component)) {
            QMessageBox::information(this, studio::Localization::text("Открыть программу"), InstalledComponents::unavailableReason(component));
            return false;
        }
    }
    QString program = QFileInfo(path).absoluteFilePath();
    if (m_folderProject && !workspaceSwitching()) {
        program = adoptProgramFile(program);
        if (program.isEmpty()) return false;
    } else {
        if (!workspaceSwitching() && !maybeSave()) return false;
        workspaceProjectClosed();
        resetFileWorkspace(QFileInfo(program).absolutePath());
        m_standaloneProgram = program;
        setWindowTitle(QFileInfo(program).fileName() + " — RoboMost");
    }
    const auto possible = controllersForFile(program);
    const auto recorded = ProgramDevices::readFile(program).value("controller").toString();
    if (possible.contains(recorded)) rememberProgramController(program, recorded);
    if (possible.size() > 1 && programController(program).isEmpty()) {
        QFile source(program);
        if (source.open(QIODevice::ReadOnly)) {
            const auto code = QString::fromUtf8(source.readAll());
            QStringList matching;
            for (const auto &controller : possible)
                if (ControllerProfile::pythonCompatible(controllerProfile(controller), code))
                    matching << controller;
            if (matching.size() == 1)
                rememberProgramController(program, matching.first());
        }
    }
    m_stack->setCurrentWidget(m_workspace);
    if (VisualProgram::fileKind(program) == "diagram" && !m_standaloneProgram.isEmpty()) {
        const auto controller = possible.value(0);
        const int id = addBareRobot2D(controller, {});
        if (id >= 0 && setRobotProgram2D(id, program)) showRobotProgram2D(id);
        else openBlockProgramFile(program, controller);
        m_dirty = false;
    } else if (!VisualProgram::fileKind(program).isEmpty()) openBlockProgramFile(program, programController(program));
    else openSource(program);
    showCodePage();
    refreshFiles();
    updateFileWorkspaceControls();
    return true;
}

QString MainWindow::adoptProgramFile(const QString &path) {
    const auto full = QFileInfo(path).absoluteFilePath();
    if (!m_folderProject || m_projectDir.isEmpty()) return full;
    if (ProjectResources::safeRelativePath(QDir(m_projectDir).relativeFilePath(full))) {
        if (!m_sourceFiles.contains(full)) { m_sourceFiles << full; m_dirty = true; refreshFiles(); }
        return full;
    }
    const QFileInfo source(full);
    if (!source.isFile()) return {};
    const QDir targetDirectory(QDir(m_projectDir).filePath("programs"));
    auto target = targetDirectory.filePath(source.fileName());
    for (int number = 2; QFileInfo::exists(target); ++number)
        target = targetDirectory.filePath(source.completeBaseName() + "-" + QString::number(number) + "." + source.suffix());
    QMessageBox dialog(QMessageBox::Question, "Добавить программу в проект",
        "Скопировать «" + source.fileName() + "» в папку проекта?\n\n" + QDir::toNativeSeparators(target),
        QMessageBox::NoButton, this);
    auto *copy = dialog.addButton(studio::Localization::text("Добавить в проект"), QMessageBox::AcceptRole);
    dialog.addButton(studio::Localization::text("Отмена"), QMessageBox::RejectRole);
    dialog.exec();
    if (dialog.clickedButton() != copy) return {};
    if (!QDir().mkpath(targetDirectory.absolutePath()) || !QFile::copy(full, target)) {
        QMessageBox::warning(this, studio::Localization::text("Добавить программу"), studio::Localization::text("Не удалось скопировать «") + source.fileName() + "».");
        return {};
    }
    if (!m_sourceFiles.contains(target)) m_sourceFiles << target;
    rememberProgramController(target, programController(full));
    m_dirty = true;
    refreshFiles();
    return target;
}

bool MainWindow::ensureFolderProjectLocation(bool ask) {
    if (!m_folderProject || m_projectPath.isEmpty()) return true;
    const auto previous = m_projectPath;
    const auto fingerprint = m_folderProjectFingerprints.value(previous);
    if (QFileInfo(previous).isFile() || (fingerprint.isEmpty() && QFileInfo(m_projectDir).isDir())) return true;

    // Moving the manifest or its directory leaves existing editor buffers valid.
    // Locate the same saved manifest before allowing any file writes.
    const QDir oldRoot(m_projectDir);
    const auto matches = [&fingerprint](const QString &path) {
        if (fingerprint.isEmpty() || projectFingerprint(path) != fingerprint) return false;
        QJsonObject manifest;
        QString error;
        if (!readObject(path, &manifest, &error)) return false;
        const auto field = manifest.value("field2D").toString();
        return ProjectResources::safeRelativePath(field) &&
               QFileInfo(QFileInfo(path).absoluteDir().filePath(field)).isFile();
    };
    const auto search = [&matches](const QDir &directory, QSet<QString> *found) {
        for (const auto &file : directory.entryInfoList({"*.robomost"}, QDir::Files | QDir::NoSymLinks))
            if (matches(file.absoluteFilePath())) found->insert(file.absoluteFilePath());
    };
    QSet<QString> candidates;
    const QDir parent(QFileInfo(oldRoot.absolutePath()).absolutePath());
    search(oldRoot, &candidates);
    search(parent, &candidates);
    for (const auto &directory : parent.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
        if (directory.absoluteFilePath() != oldRoot.absolutePath()) search(QDir(directory.absoluteFilePath()), &candidates);
    QString path;
    if (candidates.size() == 1) {
        path = *candidates.cbegin();
    } else {
        if (!ask) return false;
        path = QFileDialog::getOpenFileName(this, studio::Localization::text("Укажи новое расположение проекта"), parent.absolutePath(),
                                            "Проект RoboMost (*.robomost)");
        if (path.isEmpty()) return false;
        if (!matches(path)) {
            QMessageBox::warning(this, studio::Localization::text("Сохранение проекта"),
                studio::Localization::text("Выбранный файл отличается от последней сохранённой версии открытого проекта. Изменения остались в редакторе."));
            return false;
        }
    }

    const QDir newRoot(QFileInfo(path).absolutePath());
    const auto rebase = [&oldRoot, &newRoot](const QString &file) {
        if (!QDir::isAbsolutePath(file)) return file;
        const auto relative = oldRoot.relativeFilePath(file);
        if (relative == ".") return newRoot.absolutePath();
        return ProjectResources::safeRelativePath(relative) ? newRoot.absoluteFilePath(relative) : file;
    };
    QSettings settings;
    const auto rebaseProgram = [&settings, &rebase](const QString &oldPath) {
        const auto newPath = rebase(oldPath);
        if (oldPath != newPath) {
            const auto cells = settings.value(programMemoryKey(oldPath));
            if (cells.isValid()) settings.setValue(programMemoryKey(newPath), cells);
        }
        return newPath;
    };
    auto controllers = m_programControllers;
    m_programControllers.clear();
    for (auto it = controllers.cbegin(); it != controllers.cend(); ++it)
        m_programControllers[rebaseProgram(it.key())] = it.value();
    for (auto &file : m_sourceFiles) file = rebaseProgram(file);
    for (auto &file : m_programs) file = rebaseProgram(file);
    for (auto &file : m_blockProgramFiles) file = rebaseProgram(file);
    for (auto &programs : m_robotProgramBanks)
        for (auto &file : programs) file = rebaseProgram(file);
    for (auto &scope : m_sourceScopes) scope = rebase(scope);
    for (auto &scope : m_programScopes) scope = rebase(scope);
    for (auto &asset : m_assetFiles) asset = rebase(asset);
    m_fieldPath = rebase(m_fieldPath);
    m_entry = rebaseProgram(m_entry);
    for (int index = 0; index < m_editors->count(); ++index) {
        auto *tab = m_editors->widget(index);
        const auto file = tab->property("path").toString();
        if (!file.isEmpty()) tab->setProperty("path", rebaseProgram(file));
    }

    const auto scene = m_simulation3D->projectState(oldRoot.absolutePath());
    m_projectDir = newRoot.absolutePath();
    m_projectPath = QFileInfo(path).absoluteFilePath();
    m_simulation3D->setProjectState(scene, m_projectDir);
    m_folderProjectFingerprints.remove(previous);
    m_folderProjectFingerprints[m_projectPath] = fingerprint;
    auto recent = settings.value("projects/recent").toStringList();
    recent.removeAll(previous);
    recent.removeAll(m_projectPath);
    recent.prepend(m_projectPath);
    settings.setValue("projects/recent", recent.mid(0, 10));
    auto recentControllers = settings.value("projects/recentControllers").toMap();
    recentControllers.remove(previous);
    settings.setValue("projects/recentControllers", recentControllers);
    rememberSharedProject(m_projectPath);
    UserPaths::rememberProjectFile(m_projectPath);
    setWindowTitle(QFileInfo(m_projectPath).completeBaseName() + " — RoboMost");
    refreshFiles();
    updateFileWorkspaceControls();
    return true;
}

bool MainWindow::writeFolderProject(const QString &path) {
    const QDir source(m_projectDir), destination(QFileInfo(path).absolutePath());
    const bool copy = projectPathKey(source.absolutePath()) != projectPathKey(destination.absolutePath());
    if (m_folderProject && !copy && projectPathKey(path) != projectPathKey(m_projectPath)) {
        QMessageBox::warning(this, studio::Localization::text("Сохранение проекта"), studio::Localization::text("Для копии проекта нужна отдельная папка."));
        return false;
    }
    auto manifest = projectJson();
    manifest["format"] = folderProjectFormat;
    manifest["version"] = 1;
    manifest["controller"] = m_defaultProgramController;
    manifest["field2D"] = field2DFile;
    QJsonObject controllers;
    for (auto it = m_programControllers.cbegin(); it != m_programControllers.cend(); ++it) {
        const auto relative = source.relativeFilePath(it.key());
        if (ProjectResources::safeRelativePath(relative)) controllers[relative] = it.value();
    }
    manifest["programControllers"] = controllers;
    QJsonObject memories;
    for (const auto &program : m_sourceFiles) {
        const auto relative = source.relativeFilePath(program);
        const auto saved = QSettings().value(programMemoryKey(program));
        if (saved.isValid() && ProjectResources::safeRelativePath(relative))
            memories[relative] = validMemoryCells(QJsonDocument::fromJson(saved.toByteArray()).object());
    }
    if (!memories.isEmpty()) manifest["programMemory"] = memories;
    const auto scene = manifest["scene"].toObject();
    const auto field = FieldLibrary::fieldOnly(scene);
    const auto robots = scene.value("robots");
    manifest["scene"] = QJsonObject{{"robots", robots}};
    auto scene3D = m_simulation3D->projectState(m_projectDir);
    auto options = scene3D.value("options").toObject();
    const auto field3D = options.take("fieldData");
    if (field3D.isObject()) {
        scene3D.remove("fieldData");
        scene3D["options"] = options;
        manifest["field3D"] = field3DFile;
    }
    manifest["scene3D"] = scene3D;

    QString error;
    QStringList copied;
    const auto failCopy = [&](const QString &message) {
        for (const auto &file : copied) QFile::remove(file);
        QMessageBox::warning(this, studio::Localization::text("Сохранение проекта"), message);
        return false;
    };
    if (copy) {
        QStringList programList;
        for (const auto &path : m_sourceFiles) programList << source.relativeFilePath(path);
        for (const auto &value : manifest["programs"].toArray()) {
            const auto program = value.toObject();
            for (const auto &key : {"file", "blockFile"})
                if (!program.value(key).toString().isEmpty()) programList << program.value(key).toString();
        }
        for (const auto &bank : manifest["robotBanks"].toObject())
            for (const auto &row : bank.toObject()["programs"].toArray())
                if (!row.toObject()["file"].toString().isEmpty()) programList << row.toObject()["file"].toString();
        QStringList copyList = programList;
        for (const auto &value : manifest["assets"].toArray()) copyList << value.toString();
        copyList.removeDuplicates();
        const auto originalName = QFileInfo(m_projectPath.isEmpty() ? m_standaloneProgram : m_projectPath).completeBaseName();
        QString primary;
        for (const auto &relative : programList) {
            if (!ProjectResources::safeRelativePath(relative) || relative.startsWith(".build/") ||
                controllersForFile(source.filePath(relative)).isEmpty()) continue;
            if (primary.isEmpty()) primary = relative;
            if (QFileInfo(relative).completeBaseName().compare(originalName, Qt::CaseInsensitive) == 0) {
                primary = relative;
                break;
            }
        }
        auto renamed = primary;
        if (!primary.isEmpty()) {
            const QFileInfo program(primary);
            renamed = QDir::cleanPath(QDir(program.path()).filePath(QFileInfo(path).completeBaseName() +
                                                                   '.' + program.suffix()));
        }
        if (primary != renamed) {
            const auto replace = [&](const QJsonValue &value) { return value.toString() == primary ? QJsonValue(renamed) : value; };
            const auto replacePrograms = [&](const QJsonArray &rows) {
                QJsonArray changed;
                for (const auto row : rows) {
                    auto program = row.toObject();
                    for (const auto &key : {"file", "blockFile"})
                        if (program.contains(key)) program[key] = replace(program.value(key));
                    changed.append(program);
                }
                return changed;
            };
            for (const auto &key : {"entry", "activeProgram"}) manifest[key] = replace(manifest.value(key));
            for (const auto &key : {"files", "assets"}) {
                QJsonArray files;
                for (const auto file : manifest.value(key).toArray()) files.append(replace(file));
                manifest[key] = files;
            }
            manifest["programs"] = replacePrograms(manifest.value("programs").toArray());
            auto banks = manifest.value("robotBanks").toObject();
            for (auto it = banks.begin(); it != banks.end(); ++it) {
                auto bank = it.value().toObject();
                bank["programs"] = replacePrograms(bank.value("programs").toArray());
                it.value() = bank;
            }
            manifest["robotBanks"] = banks;
            for (const auto &key : {"programControllers", "programMemory"}) {
                auto keyed = manifest.value(key).toObject();
                if (!keyed.contains(primary)) continue;
                keyed[renamed] = keyed.take(primary);
                manifest[key] = keyed;
            }
            manifest["scene3D"] = renameProgramReference(manifest.value("scene3D"), primary, renamed);
        }
        QSet<QString> outputs;
        for (const auto &relative : copyList + QStringList{field2DFile, field3DFile, QFileInfo(path).fileName()}) {
            if (relative == field3DFile && !field3D.isObject() && !copyList.contains(relative)) continue;
            const auto target = relative == primary ? renamed : relative;
            const auto key = target.normalized(QString::NormalizationForm_C).toCaseFolded();
            if (!ProjectResources::safeRelativePath(relative) || !ProjectResources::safeRelativePath(target) ||
                outputs.contains(key) || QFileInfo::exists(destination.filePath(target)))
                return failCopy("В папке нового проекта нельзя создать файл «" + target + "».");
            outputs.insert(key);
        }
        for (const auto &relative : copyList) {
            const auto out = destination.filePath(relative == primary ? renamed : relative);
            if (!QDir().mkpath(QFileInfo(out).absolutePath()) || !QFile::copy(source.filePath(relative), out))
                return failCopy("Не удалось перенести файл «" + relative + "».");
            copied.append(out);
        }
    }
    const auto writeProjectPart = [&](const QString &file, const QJsonObject &object) {
        if (!writeFile(file, QJsonDocument(object).toJson(), &error)) return false;
        if (copy) copied.append(file);
        return true;
    };
    if (!writeProjectPart(destination.filePath(field2DFile), field) ||
        (field3D.isObject() && !writeProjectPart(destination.filePath(field3DFile), field3D.toObject())) ||
        !writeProjectPart(path, manifest))
        return failCopy(error);
    m_folderProjectFingerprints[QFileInfo(path).absoluteFilePath()] = projectFingerprint(path);
    return true;
}

bool MainWindow::saveFolderProjectAs() {
    const auto base = m_projectPath.isEmpty() ? m_standaloneProgram : m_projectPath;
    const auto name = base.isEmpty() ? QString("Новый проект") : QFileInfo(base).completeBaseName();
    const auto path = selectNewProjectPath(this, UserPaths::projectSuggestion(name + ".robomost"),
                                           m_folderProject ? m_projectDir : QString());
    if (path.isEmpty() || !writeFolderProject(path)) return false;
    QJsonObject manifest;
    QString error;
    if (!readObject(path, &manifest, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Сохранение проекта"), error);
        return false;
    }
    return loadFolderProject(path, manifest);
}

bool MainWindow::restoreProjectProgramTabs(QStringList files, const QString &activePath) {
    QScopedValueRollback<bool> loading(m_loading, true);
    files.append(activePath);
    files.removeDuplicates();

    static const QStringList sourceSuffixes{
        "c", "cc", "cpp", "cxx", "h", "hh", "hpp", "hxx", "ino", "nxc", "nqh", "py"
    };
    QWidget *first = nullptr;
    QWidget *selected = nullptr;
    for (const auto &path : files) {
        const QFileInfo file(path);
        if (!file.isFile()) continue;
        if (!VisualProgram::fileKind(path).isEmpty()) {
            openBlockProgramFile(path, {});
        } else if (sourceSuffixes.contains(file.suffix().toLower())) {
            openSource(path);
        } else {
            continue;
        }
        auto *tab = m_editors->currentWidget();
        if (!tab || QFileInfo(tab->property("path").toString()) != file) continue;
        if (!first) first = tab;
        if (!activePath.isEmpty() && file == QFileInfo(activePath)) selected = tab;
    }
    if (!first) return false;
    m_editors->setCurrentWidget(selected ? selected : first);
    refreshPortAliases();
    return true;
}

bool MainWindow::loadFolderProject(const QString &path, const QJsonObject &manifest) {
    const QDir root(QFileInfo(path).absolutePath());
    const auto resolve = [&root](const QString &relative) {
        return ProjectResources::safeRelativePath(relative) ? root.absoluteFilePath(relative) : QString();
    };
    QJsonObject scene;
    QString error;
    if (manifest.value("version").toInt() != 1 || !readObject(resolve(manifest["field2D"].toString()), &scene, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Открыть проект"), error.isEmpty() ? studio::Localization::text("Формат проекта не поддерживается.") : error);
        return false;
    }
    scene["robots"] = manifest["scene"].toObject()["robots"].toArray();
    auto scene3D = manifest.value("scene3D").toObject();
    if (!manifest["field3D"].toString().isEmpty()) {
        QJsonObject field;
        if (!readObject(resolve(manifest["field3D"].toString()), &field, &error)) {
            QMessageBox::warning(this, studio::Localization::text("Открыть проект"), error);
            return false;
        }
        auto options = scene3D["options"].toObject();
        options["fieldData"] = field;
        scene3D["fieldData"] = field;
        scene3D["options"] = options;
    }

    workspaceProjectClosed();
    resetFileWorkspace(root.absolutePath(), QFileInfo(path).absoluteFilePath());
    {
        QScopedValueRollback<bool> loading(m_loading, true);
        if (!m_world->loadScene(scene, &error)) {
            QMessageBox::warning(this, studio::Localization::text("Открыть проект"), error);
            return false;
        }
        m_defaultProgramController = manifest["controller"].toString();
        const auto controllers = manifest["programControllers"].toObject();
        for (auto it = controllers.begin(); it != controllers.end(); ++it)
            if (const auto program = resolve(it.key()); !program.isEmpty()) rememberProgramController(program, it.value().toString());
        for (const auto &entry : manifest["files"].toArray())
            if (const auto program = resolve(entry.toString()); QFileInfo(program).isFile() && !m_sourceFiles.contains(program))
                m_sourceFiles << program;
        for (const auto &entry : manifest["assets"].toArray())
            if (!resolve(entry.toString()).isEmpty()) m_assetFiles << entry.toString();
        for (const auto &entry : manifest["sourceScopes"].toArray()) {
            const auto scope = resolve(entry.toString());
            if (!scope.isEmpty()) m_sourceScopes << scope;
        }
        restoreRobotBanks(manifest["robotBanks"].toObject());
        for (const auto &entry : manifest["programs"].toArray()) {
            const auto row = entry.toObject();
            const auto id = row.value("robot").toInt(-1);
            if (m_world->robotConfig(id).isEmpty()) continue;
            const auto kind = row["kind"].toString();
            const auto code = resolve(row["file"].toString());
            if (QFileInfo(code).isFile()) m_programs[id] = code;
            const auto block = resolve(row["blockFile"].toString());
            const auto diagram = kind == "diagram";
            if (diagram) {
                const auto project = block.isEmpty() ? row["blockProject"].toObject() : readBlockProgramFile(block, &error);
                if (project.isEmpty() || VisualProgram::kind(project) != "diagram" || !BlocksEditor::validateProject(project, &error) ||
                    project.value("controller") != m_world->robotConfig(id).value("controller")) {
                    QMessageBox::warning(this, studio::Localization::text("Открыть проект"), error.isEmpty() ? studio::Localization::text("Некорректная блок-схема в проекте.") : error);
                    return false;
                }
                m_blockProjects[id] = project;
                m_pendingImportedBlocks.insert(id);
            }
            if (QFileInfo(block).isFile()) m_blockProgramFiles[id] = block;
            if (m_programs.contains(id) || m_blockProgramFiles.contains(id) || row["blockProject"].isObject()) {
                m_programKinds[id] = kind;
                if (!diagram && row["blockProject"].isObject()) m_blockProjects[id] = row["blockProject"].toObject();
                if (const auto scope = resolve(row["sourceRoot"].toString()); !scope.isEmpty()) m_programScopes[id] = scope;
            }
        }
        m_simulation3D->setProjectState(scene3D, m_projectDir);
        const auto memories = manifest.value("programMemory").toObject();
        for (auto it = memories.constBegin(); it != memories.constEnd(); ++it) {
            const auto path = resolve(it.key());
            if (QFileInfo(path).isFile())
                QSettings().setValue(programMemoryKey(path),
                    QJsonDocument(validMemoryCells(it.value().toObject())).toJson(QJsonDocument::Compact));
        }
        m_regions->setChecked(manifest["regionsVisible"].toBool());
        refreshRobots();
        reconcileProgramCells();
        m_contextRobot = -1;
    }
    if (const int selected = manifest["activeRobot"].toInt(-1); selected >= 0 && !m_world->robotConfig(selected).isEmpty()) {
        m_robotCombo->setCurrentIndex(m_robotCombo->findData(selected));
        switchProgramContext(selected);
    }

    m_stack->setCurrentWidget(m_workspace);
    const auto program = resolve(manifest["activeProgram"].toString());
    const bool embeddedBlocks = !QFileInfo(program).isFile() && VisualProgram::isVisual(m_kind) &&
                                m_blockProjects.contains(m_contextRobot) && !m_blockProgramFiles.contains(m_contextRobot);
    auto projectFiles = m_sourceFiles;
    for (const auto &file : m_blockProgramFiles) projectFiles.append(file);
    for (auto it = m_programs.cbegin(); it != m_programs.cend(); ++it)
        if (!VisualProgram::isVisual(m_programKinds.value(it.key()))) projectFiles.append(it.value());
    restoreProjectProgramTabs(projectFiles, program);
    showCodePage(embeddedBlocks);
    m_dirty = false;
    m_folderProjectFingerprints[m_projectPath] = projectFingerprint(m_projectPath);
    setWindowTitle(QFileInfo(path).completeBaseName() + " — RoboMost");
    auto recent = QSettings().value("projects/recent").toStringList();
    recent.removeAll(m_projectPath);
    recent.prepend(m_projectPath);
    QSettings().setValue("projects/recent", recent.mid(0, 10));
    UserPaths::rememberProjectFile(path);
    UserPaths::rememberProgramFile(path);
    syncFieldControls();
    refreshFiles();
    updateFileWorkspaceControls();
    return true;
}

void MainWindow::openExampleProject() {
    if (!maybeSave()) return;
    const auto directory = projectWorkspace();
    const auto program = QDir(directory).filePath("ev3-drive.cpp");
    QString error;
    const QByteArray example = R"cpp(#include "ev3.h"

int main()
{
    SetMotorSpeed(B, 32);
    SetMotorSpeed(C, 32);
    Wait(1800);
    StopAllMotors(true);
    return 0;
}
)cpp";
    if (!writeFile(program, example, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Пример RoboMost"), error);
        return;
    }
    workspaceProjectClosed();
    resetFileWorkspace(directory);
    m_defaultProgramController = "EV3";
    m_world->loadScene(World::defaultScene("line"));
    const auto robot = m_world->scene()["robots"].toArray().first().toObject();
    const int id = robot["id"].toInt();
    m_programs[id] = program;
    m_programKinds[id] = "cpp";
    rememberProgramController(program, "EV3");
    refreshRobots();
    switchProgramContext(id);
    m_stack->setCurrentWidget(m_workspace);
    openSource(program);
    open2D();
    m_dirty = false;
    setWindowTitle(studio::Localization::text("Пример — RoboMost"));
    refreshFiles();
}
} // namespace studio
