#include "Localization.h"
#include "MainWindow.h"
#include "ProgramDevices.h"
#include "ControllerProfile.h"
#include "E6CProgram.h"
#include "InstalledComponents.h"
#include "NXCCompiler.h"
#include "EV3BasicCompiler.h"
#include "ProjectResources.h"
#include "RoboCodeImport.h"
#include "Simulation3DPage.h"
#include "RoboFormaStore.h"
#include "UserPaths.h"
#include "arduino/ComponentCatalog.h"
#include "arduino/CircuitWorkspace.h"
#include "../blocks/BlocksEditor.h"
#include "../editor/CodeEditor.h"
#include "../sim/Canvas.h"
#include "../sim/FieldLibrary.h"
#include "../sim/World.h"
#include "../sim/ZMRobotData.h"
#include "../ui/CommandBrowser.h"
#include <QtWidgets>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QJsonDocument>
#include <QSettings>
#include <QSaveFile>
#include <QTemporaryDir>
#include <algorithm>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace studio {
namespace {
const QString folderProjectFormat = QStringLiteral("robomost-folder-project");
const QString field2DFile = QStringLiteral("field-2d.ev3field");
const QString field3DFile = QStringLiteral("field-3d.json");
constexpr qint64 maxEmbeddedProgramBytes = 128ll * 1024 * 1024;
const QStringList sourceSuffixes{
    "c", "cc", "cpp", "cxx", "h", "hh", "hpp", "hxx", "ino", "nxc", "nqh", "py", "bas", "sb", "bp"
};

#ifdef Q_OS_WIN
class NewProjectDialog final : public QDialog {
public:
    using QDialog::QDialog;

    void setPresentationHandler(std::function<void()> handler) {
        m_openPresentation = std::move(handler);
        setWindowFlag(Qt::WindowContextHelpButtonHint, bool(m_openPresentation));
    }

protected:
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    using NativeEventResult = qintptr;
#else
    using NativeEventResult = long;
#endif
    bool nativeEvent(const QByteArray &eventType, void *message, NativeEventResult *result) override {
        if (eventType == "windows_generic_MSG") {
            const auto *event = static_cast<const MSG *>(message);
            if (event->message == WM_SYSCOMMAND && (event->wParam & 0xFFF0) == SC_CONTEXTHELP && m_openPresentation) {
                QMetaObject::invokeMethod(this, m_openPresentation, Qt::QueuedConnection);
                *result = 0;
                return true;
            }
        }
        return QDialog::nativeEvent(eventType, message, result);
    }

private:
    std::function<void()> m_openPresentation;
};
#else
using NewProjectDialog = QDialog;
#endif

QJsonObject controllerProfile(const QString &controller) {
    const QString platform = QStringList{"E6", "M6", "E7"}.contains(controller) ? "zmrobo"
                           : controller == "UNO" ? "arduino" : VexIQ::isController(controller) ? "vex" : "ev3";
    return {{"controller", controller}, {"platform", platform}};
}

// Distinguish real includes and calls from snippets in comments and strings.
QString nativeTokens(QString code) {
    static const QRegularExpression tokens(R"rx(//[^\n]*|/\*[\s\S]*?(?:\*/|\z)|R"([^\s()\\]{0,16})\([\s\S]*?\)\1"|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')rx");
    auto matches = tokens.globalMatch(code);
    QString result;
    qsizetype start = 0;
    while (matches.hasNext()) {
        const auto m = matches.next();
        result += QStringView(code).mid(start, m.capturedStart() - start);
        const auto text = m.capturedView();
        if (text == u"\"zmrobo.h\"" || text == u"\"vex.h\"") result += text;
        else result += text.contains('\n') ? '\n' : ' ';
        start = m.capturedEnd();
    }
    result += QStringView(code).mid(start);
    return result;
}

// Only infer a particular board when the installed SDK catalogs agree.
QString nativeBoard(const QString &source) {
    static const QHash<QString,QSet<QString>> boards = [] {
        QHash<QString,QSet<QString>> result;
        for (const auto &board : QStringList{"E6","M6","E7"}) {
            const auto commands = E6CProgram::commands(board);
            if (commands.isEmpty()) return QHash<QString,QSet<QString>>{};
            for (const auto &item : commands)
                result[item.toObject().value("name").toString()].insert(board);
        }
        return result;
    }();
    QSet<QString> candidates{"E6","M6","E7"};
    static const QRegularExpression call(R"(\b([A-Za-z_]\w*)\s*\()");
    auto matches = call.globalMatch(source);
    while (matches.hasNext()) {
        const auto found = boards.constFind(matches.next().captured(1));
        if (found != boards.cend()) candidates.intersect(found.value());
    }
    return candidates.size() == 1 ? *candidates.cbegin() : QString();
}

QStringList controllersForFile(const QString &path, QString *zmSource = nullptr) {
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (const auto kind = VisualProgram::fileKind(path); !kind.isEmpty()) {
        QFile source(path);
        if (source.open(QIODevice::ReadOnly) && source.size() <= 2 * 1024 * 1024) {
            const auto project = QJsonDocument::fromJson(source.readAll()).object();
            if (kind != VisualProgram::kind(project) || !BlocksEditor::validateProject(project)) return {};
            const auto id = project.value("controller").toString();
            if (QStringList{"EV3", "NXT", "SPIKE", "E6", "M6", "E7", "IQ1", "IQ2"}.contains(id)) return {id};
        }
        return {};
    }
    if (suffix == "py") {
        QFile source(path);
        if (source.open(QIODevice::ReadOnly) && source.size() <= 256 * 1024) {
            const auto modules = ControllerProfile::pythonImports(QString::fromUtf8(source.readAll()));
            if (modules.contains("vex")) return {"IQ2"};
            if (modules.contains("ev3")) return {"EV3"};
        }
        return {"E6", "M6", "E7", "SPIKE", "EV3"};
    }
    if (QStringList{"c", "cpp", "cc", "cxx"}.contains(suffix)) {
        QFile source(path);
        if (source.open(QIODevice::ReadOnly)) {
            const auto code = nativeTokens(QString::fromUtf8(source.read(256 * 1024)));
            static const QRegularExpression zm(R"rx((?:^|\n)\s*#\s*(?:include\s*[<"]zmrobo\.h[>"]|define\s+_TASK_[0-9]+_\b))rx");
            static const QRegularExpression vex(R"rx((?:^|\n)\s*#\s*include\s*[<"]vex\.h[>"])rx");
            static const QRegularExpression task(R"(\bvoid\s+task1\s*\(\s*(?:void\s*)?\)\s*\{)");
            if (vex.match(code).hasMatch()) return {"IQ1", "IQ2"};
            if (zm.match(code).hasMatch() || (task.match(code).hasMatch() && !nativeBoard(code).isEmpty())) {
                if (zmSource) *zmSource = code;
                return {"E6","M6","E7"};
            }
        }
        if (suffix == "c") return {"E6","M6","E7","EV3"};
    }
    if (suffix == "ino") return {"UNO"};
    if (suffix == "nxc") return {"NXT"};
    if (ControllerProfile::basicSource(path) || QStringList{"c", "cpp", "cc", "cxx"}.contains(suffix)) return {"EV3"};
    return {};
}

QString controllerLabel(const QString &controller) {
    if (controller == "UNO") return "Arduino Uno";
    if (VexIQ::isController(controller)) return VexIQ::title(controller);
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

QStringList folderProgramFiles(const QJsonObject &manifest) {
    QStringList files;
    for (const auto &value : manifest.value("files").toArray()) files.append(value.toString());
    const auto appendPrograms = [&files](const QJsonArray &programs) {
        for (const auto &value : programs) {
            const auto program = value.toObject();
            for (const auto &key : {"file", "blockFile"}) {
                const auto path = program.value(key).toString();
                if (!path.isEmpty()) files.append(path);
            }
        }
    };
    appendPrograms(manifest.value("programs").toArray());
    for (const auto &bank : manifest.value("robotBanks").toObject())
        appendPrograms(bank.toObject().value("programs").toArray());
    return files;
}

bool isEmbeddedProgramPath(const QString &path) {
    if (!ProjectResources::safeRelativePath(path) || path.startsWith(".build/", Qt::CaseInsensitive))
        return false;
    if (VisualProgram::fileKind(path).isEmpty() && !sourceSuffixes.contains(QFileInfo(path).suffix().toLower()))
        return false;
    static const QRegularExpression invalidCharacters(QStringLiteral(R"([<>"|?*\x00-\x1f])"));
    static const QRegularExpression reservedDevice(QStringLiteral(R"(^(?:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|CLOCK\$|(?:COM|LPT)[1-9¹²³])$)"),
                                                    QRegularExpression::CaseInsensitiveOption);
    for (const auto &part : path.split('/')) {
        if (part.endsWith('.') || part.endsWith(' ') || invalidCharacters.match(part).hasMatch() ||
            reservedDevice.match(part.section('.', 0, 0).trimmed()).hasMatch())
            return false;
    }
    return true;
}

QJsonObject embeddedProgramSnapshot(const QDir &root, const QJsonObject &manifest) {
    auto paths = folderProgramFiles(manifest);
    const auto activeProgram = manifest.value("activeProgram").toString();
    paths.prepend(activeProgram);
    paths.removeDuplicates();
    const auto controllers = manifest.value("programControllers").toObject();
    const auto defaultController = manifest.value("controller").toString();
    const auto rootPrefix = projectPathKey(root.absolutePath()) + '/';
    QJsonObject files;
    QString primary;
    qint64 totalBytes = 0;
    for (const auto &relative : paths) {
        if (!isEmbeddedProgramPath(relative)) continue;
        QFile input(root.absoluteFilePath(relative));
        if (!QFileInfo(input).isFile() || !projectPathKey(input.fileName()).startsWith(rootPrefix) ||
            !input.open(QIODevice::ReadOnly))
            continue;
        const auto bytes = input.read(maxEmbeddedProgramBytes - totalBytes + 1);
        if (input.error() != QFileDevice::NoError || !input.atEnd() || bytes.size() > maxEmbeddedProgramBytes - totalBytes)
            return {};
        totalBytes += bytes.size();
        const auto possible = controllersForFile(input.fileName());
        auto controller = controllers.value(relative).toString();
        if (!possible.contains(controller))
            controller = possible.contains(defaultController) ? defaultController : possible.value(0);
        if (primary.isEmpty() && !controller.isEmpty()) primary = relative;
        files[relative] = QJsonObject{{"data", QString::fromLatin1(bytes.toBase64())}, {"controller", controller}};
    }
    const int activeRobot = manifest.value("activeRobot").toInt(-1);
    for (const auto &value : manifest.value("programs").toArray()) {
        const auto program = value.toObject();
        const auto project = program.value("blockProject").toObject();
        const auto kind = program.value("kind").toString();
        const auto controller = project.value("controller").toString();
        if (!VisualProgram::isVisual(kind) || program.contains("blockFile") || kind != VisualProgram::kind(project) ||
            !BlocksEditor::validateProject(project))
            continue;
        const auto stem = QString("recovered-programs/Robot-%1").arg(program.value("robot").toInt());
        auto relative = stem + VisualProgram::extension(kind);
        for (int number = 2; files.contains(relative); ++number)
            relative = stem + '-' + QString::number(number) + VisualProgram::extension(kind);
        const auto bytes = QJsonDocument(project).toJson(QJsonDocument::Compact);
        if (bytes.size() > maxEmbeddedProgramBytes - totalBytes) return {};
        totalBytes += bytes.size();
        files[relative] = QJsonObject{{"data", QString::fromLatin1(bytes.toBase64())}, {"controller", controller}};
        if (primary.isEmpty() || (primary != activeProgram && program.value("robot").toInt() == activeRobot))
            primary = relative;
    }
    if (primary.isEmpty()) return {};
    if (files.value(primary).toObject().value("controller") == "SPIKE") {
        QString profile;
        for (const auto &value : manifest.value("scene").toObject().value("robots").toArray()) {
            const auto robot = value.toObject();
            if (robot.value("controller") != "SPIKE") continue;
            if (profile.isEmpty() || robot.value("id").toInt() == activeRobot)
                profile = ControllerProfile::spikeProfile(robot);
        }
        if (!profile.isEmpty())
            return {{"version", 1}, {"activeProgram", primary}, {"files", files}, {"spikeProfile", profile}};
    }
    return {{"version", 1}, {"activeProgram", primary}, {"files", files}};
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
    if (VexIQ::isController(controller)) return VexIQ::starter(false);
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
    const auto *visual = codePage ? activeE6Visual() : nullptr;
    if (auto *choice = findChild<QComboBox *>("zmVisualController")) {
        choice->setVisible(visual != nullptr);
        choice->setEnabled(visual && visual->isReady() && !buildBusy() && !m_running);
        if (visual) choice->setCurrentText(visual->project().value("controller").toString());
    }
    if (auto *choice = findChild<QComboBox *>("zmProgramController")) {
        const auto board = codePage && !blocksPage && !visual && code && !path.isEmpty() ?
            editorRobotProfile(code).value("controller").toString() : QString();
        const auto kind = ControllerProfile::sourceKind(path);
        const bool available = ControllerProfile::zmDevice(board) &&
            (kind == "python" || ControllerProfile::zmNative(board, kind));
        choice->setVisible(available);
        if (available) choice->setCurrentText(board);
        if (auto *action = findChild<QAction *>("changeZmController")) {
            action->setVisible(available || visual);
            action->setEnabled(!visual || (visual->isReady() && !buildBusy() && !m_running));
        }
    }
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
    auto blank = FieldLibrary::load("wide", 1, "tasks");
    if (blank.isEmpty()) blank = World::defaultScene("empty");
    blank["robotStarts"] = blank.value("robots").toArray();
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

void MainWindow::chooseWaterRobot() {
    if (!InstalledComponents::available(InstalledComponents::Component::Aquarobots)) return;
    NewProjectDialog dialog(this);
    dialog.setObjectName("waterProjectDialog");
    dialog.setWindowTitle(Localization::text("Создать проект") + QStringLiteral(" · ") +
                          Localization::text("Аквароботы"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *robot = new QComboBox;
    robot->setObjectName("waterProjectRobot");
    const auto add = [robot](const QString &name, const QString &profile, const QString &controller) {
        if (!InstalledComponents::availableIn3D(controller, true)) return;
        robot->addItem(Localization::text(name), profile);
        robot->setItemData(robot->count() - 1, controller, Qt::UserRole + 1);
    };
    add("Катамаран EV3", "aqua-ev3", "EV3");
    add("Лодка ZMROBO E6", "aqua-zmrobo", "E6");
    add("Катамаран Arduino Uno", "aqua-uno", "UNO");
    const auto previous = m_simulation3D->waterProfile();
    if (const int index = robot->findData(previous); index >= 0) robot->setCurrentIndex(index);
    robot->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    robot->setMinimumWidth(245);
    form->addRow(Localization::text("Робот"), robot);
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(Localization::text("Создать"));
    buttons->button(QDialogButtonBox::Ok)->setEnabled(robot->count() > 0);
    buttons->button(QDialogButtonBox::Cancel)->setText(Localization::text("Отмена"));
    const auto help = [this, &dialog] { showPresentation(PresentationDeck::Aquarobots, &dialog); };
#ifdef Q_OS_WIN
    dialog.setPresentationHandler(help);
#else
    auto *button = buttons->addButton(QStringLiteral("?"), QDialogButtonBox::ActionRole);
    button->setObjectName("projectPresentationButton");
    button->setFixedWidth(28);
    button->setAutoDefault(false);
    button->setToolTip(presentationTitle(PresentationDeck::Aquarobots));
    button->setAccessibleName(button->toolTip());
    connect(button, &QPushButton::clicked, &dialog, help);
#endif
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (!previous.isEmpty() && previous != robot->currentData().toString() &&
            QMessageBox::question(&dialog, Localization::text("Аквароботы"),
                Localization::text("Заменить робота в бассейне? Текущие настройки робота и привязка программы будут сброшены."),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted || robot->currentIndex() < 0) return;
    m_simulation3D->selectWaterRobot(robot->currentData().toString(), robot->currentData(Qt::UserRole + 1).toString());
    openWaterPolygons();
}

void MainWindow::newPlatformProject(const QString &platform) {
    NewProjectDialog dialog(this);
    dialog.setObjectName("projectLanguageDialog");
    const bool arduinoOnly = platform == QStringLiteral("arduino");
    dialog.setWindowTitle(Localization::text("Создать проект") +
                          (arduinoOnly ? QStringLiteral(" · Arduino") : QString()));
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *controller = new QComboBox;
    controller->setObjectName("projectController");
    constexpr int ArduinoBoardRole = Qt::UserRole + 1;
    int selected = -1;
    const auto addController = [&](const QString &label, const QString &id, InstalledComponents::Component component,
                                   const QString &board = {}) {
        controller->addItem(label, id);
        const int row = controller->count() - 1;
        if (!board.isEmpty()) controller->setItemData(row, board, ArduinoBoardRole);
        if (InstalledComponents::configureItem(*controller, row, component) && selected < 0)
            selected = row;
    };
    for (const auto &id : {"EV3", "NXT", "SPIKE", "E6", "M6", "E7", "IQ2", "IQ1"}) {
        if (!platform.isEmpty() && controllerProfile(id).value("platform").toString() != platform)
            continue;
        const auto controllerId = QString::fromLatin1(id);
        addController(controllerLabel(controllerId), controllerId, InstalledComponents::forController(controllerId));
    }
    if (platform.isEmpty() || platform == "arduino") {
        for (const auto &id : {"uno", "nano", "mega"}) {
            const auto board = QString::fromLatin1(id);
            const auto *definition = arduino::ComponentCatalog::find("arduino-" + board);
            if (definition) addController(definition->name, board.toUpper(), InstalledComponents::forArduinoBoard(board), board);
        }
    }
    controller->setCurrentIndex(selected);
    if (arduinoOnly) {
        controller->setMinimumWidth(245);
        controller->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    }
    form->addRow(arduinoOnly ? Localization::text("Плата") : Localization::text("Контроллер программы"), controller);
    auto *spikeProfile = new QComboBox;
    spikeProfile->setObjectName("projectSpikeProfile");
    spikeProfile->addItem("SPIKE Prime · LEGO SPIKE App 3", "lego-prime");
    spikeProfile->addItem("SPIKE Prime · Pybricks", "pybricks-prime");
    spikeProfile->addItem("SPIKE Essential · Pybricks", "pybricks-essential");
    form->addRow(studio::Localization::text("Хаб и прошивка"), spikeProfile);
    auto *kind = new QComboBox;
    kind->setObjectName("projectProgramKind");
    form->addRow(studio::Localization::text("Программа"), kind);
    if (arduinoOnly) {
        kind->hide();
        form->labelForField(kind)->hide();
    }
    auto *vexSetup = new QComboBox;
    vexSetup->setObjectName("projectVexSetup");
    vexSetup->addItem(Localization::text("Стандартный робот в симуляторе"), true);
    vexSetup->addItem(Localization::text("Своя сборка · пустые порты"), false);
    form->addRow(Localization::text("Робот"), vexSetup);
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
        if (!controller->currentData(ArduinoBoardRole).toString().isEmpty()) {
            kind->addItem(Localization::text("Код и схема Arduino"), "text");
            return;
        }
        kind->addItem(language == "python" ? "Python" : language == "nxc" ? "NXC" :
                      "C++", "text");
        if (id == "EV3") {
            kind->addItem("BASIC", "basic");
            kind->addItem("Python", "python");
        }
        if (ControllerProfile::zmDevice(id)) { kind->addItem("C", "c"); kind->addItem("C++", "cpp"); }
        if (id == "IQ2") kind->addItem("Python", "python");
        if (!spike || spikeProfile->currentData() == "lego-prime")
            kind->addItem(studio::Localization::text("Блоки"), "blocks");
        if (VisualProgram::supportsDiagram(id)) kind->addItem(studio::Localization::text("Блок-схема"), "diagram");
    };
    connect(controller, &QComboBox::currentIndexChanged, &dialog, fillKinds);
    connect(spikeProfile, &QComboBox::currentIndexChanged, &dialog, fillKinds);
    fillKinds();
    const auto showVexSetup = [controller, kind, vexSetup, form] {
        const bool visible = VexIQ::isController(controller->currentData().toString()) &&
                             !VisualProgram::isVisual(kind->currentData().toString());
        vexSetup->setVisible(visible);
        form->labelForField(vexSetup)->setVisible(visible);
    };
    connect(controller, &QComboBox::currentIndexChanged, &dialog, showVexSetup);
    connect(kind, &QComboBox::currentIndexChanged, &dialog, showVexSetup);
    showVexSetup();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(Localization::text("Создать"));
    buttons->button(QDialogButtonBox::Ok)->setEnabled(selected >= 0);
    buttons->button(QDialogButtonBox::Cancel)->setText(Localization::text("Отмена"));
    const auto selectedPresentation = [platform, controller] {
        if (!platform.isEmpty()) return presentationForPlatform(platform);
        if (!controller->currentData(ArduinoBoardRole).toString().isEmpty()) return PresentationDeck::Arduino;
        const auto id = controller->currentData().toString();
        return id.isEmpty() ? PresentationDeck::None
                            : presentationForPlatform(controllerProfile(id).value("platform").toString());
    };
    const auto openPresentation = [this, &dialog, selectedPresentation] {
        showPresentation(selectedPresentation(), &dialog);
    };
#ifdef Q_OS_WIN
    if (selectedPresentation() != PresentationDeck::None) dialog.setPresentationHandler(openPresentation);
#else
    auto *presentation = buttons->addButton(QStringLiteral("?"), QDialogButtonBox::ActionRole);
    presentation->setObjectName("projectPresentationButton");
    presentation->setFixedWidth(28);
    presentation->setAutoDefault(false);
    const auto updatePresentation = [presentation, selectedPresentation] {
        const auto deck = selectedPresentation();
        const auto title = presentationTitle(deck);
        presentation->setToolTip(title);
        presentation->setAccessibleName(title);
        presentation->setVisible(deck != PresentationDeck::None);
    };
    connect(controller, &QComboBox::currentIndexChanged, &dialog, updatePresentation);
    connect(presentation, &QPushButton::clicked, &dialog, openPresentation);
    updatePresentation();
#endif
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto id = controller->currentData().toString();
    if (const auto board = controller->currentData(ArduinoBoardRole).toString(); !board.isEmpty()) {
        if (InstalledComponents::available(InstalledComponents::forArduinoBoard(board))) newArduinoProject(board);
        return;
    }
    const auto selectedSpike = id == "SPIKE" ? spikeProfile->currentData().toString() : QString();
    const auto programKind = kind->currentData().toString();
    createProjectDraft(id, programKind, selectedSpike, VisualProgram::isVisual(programKind) || vexSetup->currentData().toBool());
}

void MainWindow::createProjectDraft(const QString &id, const QString &programKind, const QString &selectedSpike,
                                    bool addVexModel) {
    if (id.isEmpty() || programKind.isEmpty() || !InstalledComponents::available(InstalledComponents::forController(id)) ||
        !maybeSave()) return;
    const auto directory = UserPaths::draftDirectory();
    if (!QDir().mkpath(directory)) {
        QMessageBox::warning(this, Localization::text("Создание проекта"),
                             Localization::text("Не удалось создать папку черновика."));
        return;
    }
    QTemporaryDir draft(QDir(directory).filePath("draft-XXXXXX"));
    if (!draft.isValid()) {
        QMessageBox::warning(this, Localization::text("Создание проекта"),
                             Localization::text("Не удалось создать папку черновика."));
        return;
    }
    const auto path = QDir(draft.path()).filePath("Untitled/Untitled.robomost");
    const QFileInfo file(path);
    const bool blocks = VisualProgram::isVisual(programKind);
    const bool basic = id == "EV3" && programKind == "basic";
    const bool e6C = ControllerProfile::zmNative(id, programKind);
    const bool ev3Python = id == "EV3" && programKind == "python";
    const bool vexPython = id == "IQ2" && programKind == "python";
    const auto extension = blocks ? VisualProgram::extension(programKind) :
                           e6C ? QStringLiteral(".") + programKind : basic ? QStringLiteral(".bas") : (ev3Python || vexPython) ? QStringLiteral(".py")
                           : ControllerProfile::extension(controllerProfile(id));
    const auto program = file.absoluteDir().absoluteFilePath(file.completeBaseName() + extension);
    const auto contents = programKind == "diagram" ? QJsonDocument(BlocksEditor::emptyDiagram(id, selectedSpike)).toJson() :
                          blocks ? QJsonDocument(BlocksEditor::emptyProject(id)).toJson() :
                          e6C ? E6CProgram::starter().toUtf8() : basic ? EV3BasicCompiler::starter().toUtf8() :
                          ev3Python ? QByteArray("import ev3\n\nev3.PlayTone(440, 150)\nev3.Wait(150)\n")
                          : vexPython ? VexIQ::starter(true) : starterProgram(id, selectedSpike);
    QString error;
    if (!writeFile(program, contents, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Создание проекта"), error);
        return;
    }
    draft.setAutoRemove(false);
    openProjectDraft(path, program, id, selectedSpike, {}, {}, false, addVexModel);
    if (VexIQ::isController(id) && programKind == "text" && editor()) {
        editor()->goToLine(4);
        editor()->moveCursor(QTextCursor::EndOfLine);
    }
}

void MainWindow::openProjectDraft(const QString &path, const QString &program, const QString &id,
                                  const QString &spikeProfile, const QMap<QString, QString> &programs,
                                  const QStringList &assets, bool assignImportedProgram, bool addVexModel) {
    const QFileInfo file(path);
    workspaceProjectClosed();
    resetFileWorkspace(file.absolutePath(), path);
    m_defaultProgramController = id;
    m_assetFiles = assets;
    int robotId = -1;
    {
        QScopedValueRollback<bool> loading(m_loading, true);
        if (!VexIQ::isController(id) || addVexModel) {
            robotId = addBareRobot2D(id, {}, spikeProfile);
            m_canvas->setSelectedRobot(robotId);
        }
        for (auto it = programs.cbegin(); it != programs.cend(); ++it) rememberProgramController(it.key(), it.value());
    }
    m_stack->setCurrentWidget(m_workspace);
    rememberProgramController(program, id);
    const auto programKind = VisualProgram::fileKind(program);
    // A snapshot restores files into a clean draft, without assigning a program to the new robot.
    if ((assignImportedProgram || (programs.isEmpty() && (VexIQ::isController(id) ||
         (!VisualProgram::isVisual(programKind) && ControllerProfile::zmNative(id, ControllerProfile::sourceKind(program))) ||
         ControllerProfile::basicSource(program) ||
         ControllerProfile::ev3Python(controllerProfile(id), program) ||
         programKind == "diagram"))) &&
        robotId >= 0 && setRobotProgram2D(robotId, program))
        showRobotProgram2D(robotId);
    else if (VisualProgram::isVisual(programKind)) openBlockProgramFile(program, id);
    else openSource(program);
    if (programs.size() > 1) restoreProjectProgramTabs(programs.keys(), program);
    showCodePage();
    m_dirty = !writeProject(path);
    setWindowTitle(file.completeBaseName() + " — RoboMost");
    refreshFiles();
    updateFileWorkspaceControls();
}

bool MainWindow::importZmroboFolder(const QString &directory, const QString &selectedEntry,
                                  const QString &selectedController) {
    const auto title = Localization::text("Импорт папки ZMROBO");
    const auto sourcePath = directory.isEmpty() ? QFileDialog::getExistingDirectory(
        this, title, UserPaths::programDirectory()) : directory;
    if (sourcePath.isEmpty()) return false;
    const auto warn = [this, &title](const QString &message) {
        QMessageBox::warning(this, title, message);
        return false;
    };
    const QDir source(sourcePath);
    const QStringList zmroboControllers{"E6", "M6", "E7"};
    QMap<QString, QStringList> choices;
    QStringList files;
    QSet<QString> portableNames;
    const QSet<QString> generatedDirectories{".zmrobo-build", "__pycache__", "node_modules", "venv", "build", "dist"};
    QDirIterator entries(source.absolutePath(), QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto absolute = entries.next();
        const auto relative = source.relativeFilePath(absolute);
        const auto folders = relative.section('/', 0, -2).split('/', Qt::SkipEmptyParts);
        if (std::any_of(folders.cbegin(), folders.cend(), [&](const QString &folder) {
                return generatedDirectories.contains(folder);
            })) continue;
        const auto portableName = relative.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (!ProjectResources::safeRelativePath(relative) || portableNames.contains(portableName))
            return warn(Localization::text("Конфликт имён файлов в импортируемой папке.") + '\n' + relative);
        portableNames.insert(portableName);
        files.append(relative);

        const auto suffix = QFileInfo(absolute).suffix().toLower();
        if (suffix == "py") {
            QFile program(absolute);
            if (!program.open(QIODevice::ReadOnly)) return warn(program.errorString());
            const auto code = QString::fromUtf8(program.readAll());
            const auto configured = ProgramDevices::readText(code, true).value("controller").toString();
            QStringList candidates;
            for (const auto &controller : zmroboControllers) {
                if ((configured.isEmpty() || configured == controller) &&
                    ControllerProfile::pythonCompatible(controllerProfile(controller), code))
                    candidates << controller;
            }
            if (!candidates.isEmpty()) choices[relative] = candidates;
        } else if (suffix == "zmblocks" || suffix == "rmdiagram") {
            const auto controller = controllersForFile(absolute).value(0);
            if (zmroboControllers.contains(controller)) choices[relative] = {controller};
        }
    }
    if (choices.isEmpty())
        return warn(Localization::text("В папке нет поддерживаемых программ ZMROBO на Python или в блоках."));

    auto entry = selectedEntry;
    if (entry.isEmpty()) {
        if (choices.size() == 1) entry = choices.firstKey();
        else entry = QInputDialog::getItem(this, title, Localization::text("Основная программа"), choices.keys(), 0, false);
    }
    if (entry.isEmpty() || !choices.contains(entry)) return false;
    const auto candidates = choices.value(entry);
    auto controller = selectedController;
    if (controller.isEmpty()) {
        if (candidates.size() == 1) controller = candidates.first();
        else controller = QInputDialog::getItem(this, title, Localization::text("Контроллер программы"), candidates, 0, false);
    }
    if (controller.isEmpty() || !candidates.contains(controller) || !maybeSave()) return false;
    const auto component = InstalledComponents::forController(controller);
    if (!InstalledComponents::available(component)) return warn(InstalledComponents::unavailableReason(component));

    const auto drafts = UserPaths::draftDirectory();
    if (!QDir().mkpath(drafts)) return warn(Localization::text("Не удалось создать папку черновика."));
    QTemporaryDir draft(QDir(drafts).filePath("draft-XXXXXX"));
    if (!draft.isValid()) return warn(Localization::text("Не удалось создать папку черновика."));
    const QDir root(QDir(draft.path()).filePath("Untitled"));
    QStringList assets;
    QMap<QString, QString> programs;
    for (const auto &relative : files) {
        const auto projectFile = QStringLiteral("source/") + relative;
        const auto copy = root.filePath(projectFile);
        if (!QDir().mkpath(QFileInfo(copy).absolutePath()) || !QFile::copy(source.filePath(relative), copy))
            return warn(Localization::text("Не удалось скопировать файл проекта.") + '\n' + relative);
        const auto possible = choices.value(relative);
        if (possible.isEmpty()) assets.append(projectFile);
        else programs[copy] = possible.contains(controller) ? controller : possible.first();
    }
    const auto program = root.filePath(QStringLiteral("source/") + entry);
    draft.setAutoRemove(false);
    openProjectDraft(root.filePath("Untitled.robomost"), program, controller, {}, programs, assets, true);
    statusBar()->showMessage(Localization::text("Папка ZMROBO импортирована в новый черновик."), 5000);
    return true;
}

bool MainWindow::importRoboCodeProject(const QString &selectedPath) {
    const auto title = Localization::text("Импорт из RoboCode");
    const auto path = selectedPath.isEmpty() ? QFileDialog::getOpenFileName(
        this, title, UserPaths::programDirectory(),
        Localization::text("Проекты RoboCode (*.rc4 *.sb3 *.json)") + ";;" + Localization::text("Все файлы (*)")) : selectedPath;
    if (path.isEmpty()) return false;
    const auto warn = [this, &title](const QString &message) {
        QMessageBox::warning(this, title, message);
        return false;
    };
    QList<QJsonObject> projects;
    QStringList warnings;
    QString error;
    if (!RoboCodeImport::load(path, &projects, &warnings, &error)) return warn(error);

    QTemporaryDir converted;
    if (!converted.isValid()) return warn(Localization::text("Не удалось создать папку черновика."));
    const QDir folder(converted.path());
    const auto key = [](const QString &value) { return value.normalized(QString::NormalizationForm_C).toCaseFolded(); };
    QSet<QString> names;
    for (const auto &project : projects) {
        const auto programName = projects.size() == 1 ? QFileInfo(path).completeBaseName() : project.value("name").toString();
        const auto base = UserPaths::safeFileName(programName);
        auto name = base + ".zmblocks";
        for (int suffix = 2; names.contains(key(name)); ++suffix) name = base + '-' + QString::number(suffix) + ".zmblocks";
        names.insert(key(name));
        if (!writeFile(folder.filePath(name), QJsonDocument(project).toJson(), &error)) return warn(error);
    }
    if (!importZmroboFolder(folder.absolutePath())) return false;
    if (!warnings.isEmpty())
        QMessageBox::information(this, title, Localization::text("Команды, требующие проверки после импорта:") + '\n' + warnings.join('\n'));
    statusBar()->showMessage(Localization::text("Проект RoboCode импортирован в новый черновик."), 5000);
    return true;
}

namespace {
const auto projectPatterns = QStringLiteral("*.robomost *.rforma *.ev3project *.rmcircuit *.rmschematic *.zmproject *.rc4 *.sb3");
const auto programPatterns = QStringLiteral("*.cpp *.cc *.cxx *.c *.py *.ino *.nxc *.bas *.sb *.bp *.zmblocks *.rmdiagram");

QString openFilter(const QString &label, const QString &patterns) {
    return Localization::text(label) + " (" + patterns + ')';
}
}

void MainWindow::openProjectDialog() {
    const auto filters = QStringList{
        openFilter("Проекты и программы", projectPatterns + ' ' + programPatterns),
        openFilter("Поддерживаемые проекты", projectPatterns),
        openFilter("Программы", programPatterns),
        Localization::text("Все файлы (*)")
    };
    const auto path = QFileDialog::getOpenFileName(this, Localization::text("Открыть проект"),
        UserPaths::openDirectory(), filters.join(";;"));
    if (!path.isEmpty()) openProject(path);
}

void MainWindow::openStandaloneProgramDialog() {
    const auto path = QFileDialog::getOpenFileName(this, Localization::text("Открыть программу"),
        UserPaths::openDirectory(), openFilter("Программы", programPatterns) +
        ";;C (*.c);;C++ (*.cpp *.cc *.cxx);;Python (*.py);;BASIC (*.bas *.sb *.bp);;NXC (*.nxc);;" +
        Localization::text("Скетч Arduino (*.ino)") + ";;" + Localization::text("Блоки (*.zmblocks)") + ";;" +
        Localization::text("Блок-схема (*.rmdiagram)"));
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
    if (example.isEmpty() && !m_folderProject) {
        createProjectDraft(project.value("controller").toString(), "diagram");
        return;
    }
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

// This entry point is enabled only in the local preview. The web client
// sends an isolated snapshot. Hardware writes require a native confirmation.
void MainWindow::openWebRequest(const QString &action,const QString &controller,const QString &path) {
    auto warn=[this](const QString &text){
        QMessageBox::warning(this,QStringLiteral("RoboMost Web"),text);
    };
    if (action=="water") { openWaterPolygons(); return; }
    if (action=="circuits") {showArduinoCircuits();return;}
    if (!QStringList{"upload","editor","two","three"}.contains(action)) return;
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size()>2097152 ||
        !info.dir().dirName().startsWith("rmweb-")) {
        warn("Нет доступной копии программы из браузера.");return;
    }
    const auto full=info.absoluteFilePath();
    const bool arduino=info.suffix()=="ino";
    const auto kind=VisualProgram::fileKind(full);
    if (arduino) {
        const auto board=controller.toLower();
        if (!QStringList{"uno","nano","mega"}.contains(board)) return;
        QFile source(full);
        if (!source.open(QIODevice::ReadOnly)) {warn(source.errorString());return;}
        openArduinoWorkspace({},false,board);
        if (!m_arduino) return;
        if (m_arduino->document().boardId!=board ||
            !m_arduino->setSourceFile("sketch.ino",QString::fromUtf8(source.readAll()))) {
            warn("Не удалось открыть выбранную плату Arduino.");return;
        }
        m_arduino->showCode();
    } else {
        const auto supported=controllersForFile(full);
        if (!supported.contains(controller)) {
            warn("Проверь выбранный контроллер и формат программы. Автоматическая смена контроллера отключена.");return;
        }
        const auto component=InstalledComponents::forController(controller);
        if (!InstalledComponents::available(component)) {warn(InstalledComponents::unavailableReason(component));return;}
        resetFileWorkspace(info.absolutePath());
        m_standaloneProgram=full;
        rememberProgramController(full,controller);
        QString error,profile;
        if(controller=="SPIKE"&&!kind.isEmpty())
            profile=readBlockProgramFile(full,&error).value("spikeProfile").toString();
        m_stack->setCurrentWidget(m_workspace);
        const int id=addBareRobot2D(controller,{},profile);
        if(id<0) {warn("Не удалось подготовить контроллер "+controller);return;}
        if(!setRobotProgram2D(id,full))return;
        m_robotCombo->setCurrentIndex(m_robotCombo->findData(id));
        if(kind=="blocks"){
            // Use the robot's blocks page, as in a native project. A loose
            // visual tab may be reserved for simulation on some controllers.
            m_blockProgramFiles.remove(id);
            m_pendingImportedBlocks.remove(id);
            m_blocks->setActive(true);
            showCodePage(true);
        } else {
            showRobotProgram2D(id);
            showCodePage(false);
            if(QFileInfo(activeProgramPath()).absoluteFilePath()!=full){warn("Проверь открытую программу перед загрузкой.");return;}
        }
        m_dirty=false;
        refreshFiles();updateFileWorkspaceControls();
    }
    setWindowTitle(info.fileName()+" · "+controller+" — RoboMost Web");
    if (action=="editor") return;
    if (action=="two" || action=="three") {
        if (action=="three" && controller=="SPIKE") {
            warn("Для SPIKE выбери симулятор 2D.");return;
        }
        if (arduino) openCircuitRobotModel(action=="three");
        else transferCurrentProgram(action=="three");
        return;
    }
    auto ask=[this,controller,full,arduino,kind](){
        if (arduino) {
            m_arduino->configureConnection();
        } else if (kind=="blocks") {
            if (!robotBlocksPageActive() || m_world->robotConfig(m_contextRobot)["controller"].toString()!=controller) return;
        } else if (activeProgramPath()!=full) return;
        const bool exporting=controller=="IQ1";
        const QString label=exporting ? "Экспорт в VEXcode IQ" : "Загрузить на робота";
        QMessageBox confirm(QMessageBox::Question,label,
            QFileInfo(full).fileName()+"\n"+controller+"\n\n"+
            (exporting ? QString("Сохранить программу для VEXcode IQ?") :
             QString("Передать программу из браузера на выбранный контроллер? Проверь, что робот готов к загрузке.")),
             QMessageBox::Cancel,this);
        confirm.setTextFormat(Qt::PlainText);
        if(arduino) {
            auto *port=m_arduino->findChild<QComboBox*>("arduinoPort");
            if(!port||port->currentText().trimmed().isEmpty()) {m_arduino->appendLog("Выбери COM-порт и нажми «Загрузить на плату».");return;}
            confirm.setInformativeText(m_arduino->document().boardId+" · "+port->currentText().trimmed());
        }
        auto send=confirm.addButton(label,QMessageBox::AcceptRole);
        confirm.setDefaultButton(QMessageBox::Cancel);
        confirm.exec();
        if(confirm.clickedButton()!=send)return;
        if(arduino){
            if(auto *command=m_arduino->findChild<QAction*>("arduinoUpload"))command->trigger();
        }else upload();
    };
    BlocksEditor *visual=kind=="blocks"?m_blocks:(kind=="diagram"?activeDiagramEditor():nullptr);
    if(visual && !visual->isReady()){
        QPointer<BlocksEditor> watched(visual);
        auto *timer=new QTimer(this);timer->setInterval(160);
        connect(timer,&QTimer::timeout,this,[this,timer,watched,ask,ticks=0]() mutable{
            if(!watched||++ticks>150) {timer->stop();timer->deleteLater();statusBar()->showMessage("Проверь редактор и запусти загрузку клавишей F6.",10000);return;}
            if(watched->isReady()){timer->stop();timer->deleteLater();ask();}
        });timer->start();
    }else if(!kind.isEmpty()&&!visual){warn("Проверь программу и нажми F6 в редакторе.");}
    else ask();
}

bool MainWindow::openStandaloneProgram(const QString &path) {
    QString zmSource;
    const auto supported = controllersForFile(path, &zmSource);
    if (!QFileInfo(path).isFile() || supported.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Открыть программу"), studio::Localization::text("Выбери файл поддерживаемого формата."));
        return false;
    }
    QString selected;
    if (!zmSource.isEmpty()) {
        // Resolve before replacing the workspace so cancelling preserves the previous file.
        const auto recorded = ProgramDevices::readFile(path).value("controller").toString();
        const auto known = m_programControllers.value(QFileInfo(path).absoluteFilePath());
        if (supported.contains(known)) selected = known;
        else if (supported.contains(recorded)) selected = recorded;
        else selected = nativeBoard(zmSource);
        if (selected.isEmpty() && m_folderProject && supported.contains(m_defaultProgramController))
            selected = m_defaultProgramController;
        if (selected.isEmpty()) {
            QStringList choices, labels;
            for (const auto &id : supported) {
                if (!InstalledComponents::available(InstalledComponents::forController(id))) continue;
                choices << id;
                labels << controllerLabel(id);
            }
            if (choices.isEmpty()) {
                QMessageBox::information(this, Localization::text("Открыть программу"), Localization::text("Установи контроллер программы через установщик RoboMost."));
                return false;
            }
            if (choices.size() == 1) selected = choices.first();
            else {
                bool accepted = false;
                const auto label = QInputDialog::getItem(this, Localization::text("Контроллер программы"),
                    Localization::text("Для какого контроллера написана программа?"), labels, 0, false, &accepted);
                if (!accepted) return false;
                selected = choices.value(labels.indexOf(label));
            }
        }
    }
    if (supported.size() == 1 || !selected.isEmpty()) {
        const auto component = InstalledComponents::forController(selected.isEmpty() ? supported.first() : selected);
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
    if (!selected.isEmpty()) rememberProgramController(program, selected);
    else if (possible.contains(recorded)) rememberProgramController(program, recorded);
    if (ControllerProfile::sourceKind(program) == "python" && possible.size() > 1 && programController(program).isEmpty()) {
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
    const auto controller = programController(program);
    const bool nativeText = (ControllerProfile::zmNative(controller, ControllerProfile::sourceKind(program))) || ControllerProfile::basicSource(program) ||
        ControllerProfile::ev3Python(controllerProfile(controller), program);
    if ((VisualProgram::fileKind(program) == "diagram" || nativeText) && !m_standaloneProgram.isEmpty()) {
        QString error;
        const auto profile = controller == "SPIKE" ? readBlockProgramFile(program, &error).value("spikeProfile").toString() : QString();
        const int id = addBareRobot2D(controller, {}, profile);
        if (id >= 0 && setRobotProgram2D(id, program)) showRobotProgram2D(id);
        else if (nativeText) openSource(program);
        else openBlockProgramFile(program, controller);
        m_dirty = false;
    } else if (!VisualProgram::fileKind(program).isEmpty()) openBlockProgramFile(program, programController(program));
    else openSource(program);
    showCodePage();
    refreshFiles();
    updateFileWorkspaceControls();
    // Opening an external file in a folder project may copy it to programs/.
    // Remember the user's original selection, not the copy.
    if (!workspaceSwitching()) UserPaths::rememberOpenedFile(path);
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

bool MainWindow::writeFolderProject(const QString &path, const QMap<QString, QByteArray> *editedSources) {
    const QDir source(m_projectDir), destination(QFileInfo(path).absolutePath());
    const bool copy = projectPathKey(source.absolutePath()) != projectPathKey(destination.absolutePath());
    if (!copy && (editedSources || (m_folderProject && projectPathKey(path) != projectPathKey(m_projectPath)))) {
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
    QMap<QString, QString> imported3DPrograms;
    auto scene3D = m_simulation3D->projectStateForSave(m_projectDir, imported3DPrograms);
    if (!imported3DPrograms.isEmpty()) {
        auto sourceFiles = manifest.value("files").toArray();
        auto programControllers = manifest.value("programControllers").toObject();
        for (auto program = imported3DPrograms.cbegin(); program != imported3DPrograms.cend(); ++program) {
            if (!sourceFiles.contains(program.key())) sourceFiles.append(program.key());
            const auto controller = programController(program.value());
            if (!controller.isEmpty()) programControllers[program.key()] = controller;
        }
        manifest["files"] = sourceFiles;
        manifest["programControllers"] = programControllers;
    }
    if (editedSources) {
        auto sourceFiles = manifest.value("files").toArray();
        QSet<QString> tracked;
        for (const auto &relative : folderProgramFiles(manifest))
            tracked.insert(projectPathKey(source.filePath(relative)));
        // A diagram can be open in a project tab before the project has ever
        // listed it in its manifest. Carry it into the copy with its edits.
        for (int index = 0; index < m_editors->count(); ++index) {
            const auto openFile = m_editors->widget(index)->property("path").toString();
            if (openFile.isEmpty()) continue;
            const auto relative = source.relativeFilePath(openFile);
            const auto key = projectPathKey(openFile);
            if (!isEmbeddedProgramPath(relative) || tracked.contains(key)) continue;
            if (!QFileInfo(openFile).isFile() && !editedSources->contains(key)) continue;
            sourceFiles.append(relative);
            tracked.insert(key);
        }
        manifest["files"] = sourceFiles;
    }
    auto options = scene3D.value("options").toObject();
    const auto field3D = options.take("fieldData");
    if (field3D.isObject()) {
        scene3D.remove("fieldData");
        scene3D["options"] = options;
        manifest["field3D"] = field3DFile;
    }
    manifest["scene3D"] = scene3D;
    if (!RoboFormaStore::attach(manifest,source,imported3DPrograms)) {
        QMessageBox::warning(this,Localization::text("Сохранение проекта"),Localization::text("Не удалось сохранить сборку."));
        return false;
    }

    QString error;
    QStringList copied;
    const auto failCopy = [&](const QString &message) {
        for (const auto &file : copied) QFile::remove(file);
        QMessageBox::warning(this, studio::Localization::text("Сохранение проекта"), message);
        return false;
    };
    if (copy) {
        const auto programList = folderProgramFiles(manifest);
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
        if (!primary.isEmpty() && !primary.contains('/')) {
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
            const auto original = imported3DPrograms.value(relative, source.filePath(relative));
            const auto key = projectPathKey(original);
            if (editedSources && editedSources->contains(key)) {
                if (!writeFile(out, editedSources->value(key), &error)) return failCopy(error);
            } else if (!QDir().mkpath(QFileInfo(out).absolutePath()) || !QFile::copy(original, out))
                return failCopy("Не удалось перенести файл «" + relative + "».");
            copied.append(out);
        }
    } else {
        for (auto program = imported3DPrograms.cbegin(); program != imported3DPrograms.cend(); ++program) {
            QFile original(program.value());
            if (!original.open(QIODevice::ReadOnly))
                return failCopy("Не удалось прочитать файл «" + program.key() + "».");
            const auto out = destination.filePath(program.key());
            const bool existed = QFileInfo::exists(out);
            if (program.key().startsWith("assets/roboforma/")) {
                if (!RoboFormaStore::safe(destination,program.key()) ||
                    (existed && RoboFormaStore::hash(RoboFormaStore::read(out)) != QFileInfo(out).baseName()))
                    return failCopy(Localization::text("Не удалось сохранить сборку."));
                if (existed) continue;
                if (!QDir().mkpath(QFileInfo(out).absolutePath())) return failCopy(out);
            }
            if (!writeFile(out, original.readAll(), &error)) return failCopy(error);
            if (!existed) copied.append(out);
        }
    }
    if (manifest.contains("roboFormaSources")) {
        manifest["roboFormaField2D"]=field;
        if (field3D.isObject()) manifest["roboFormaField3D"]=field3D;
    }
    const auto snapshot = embeddedProgramSnapshot(destination, manifest);
    if (!snapshot.isEmpty()) manifest["embeddedPrograms"] = snapshot;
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

bool MainWindow::snapshotProjectSources(QMap<QString, QByteArray> &sources) {
    const auto fail = [this](const QString &message) {
        QMessageBox::warning(this, Localization::text("Сохранение проекта"), message);
        return false;
    };
    const auto remember = [&](const QString &path, const QByteArray &data) {
        auto entry = sources.constFind(projectPathKey(path));
        if (entry != sources.constEnd()) {
            if (entry.value() == data) return true;
            return fail(Localization::text("В разных открытых проектах есть несовпадающие изменения одного файла: ") + path);
        }
        sources.insert(projectPathKey(path), data);
        return true;
    };
    // A flush publishes the latest visual edits. Defer legacy generated-file
    // writes while collecting the bytes that will go into the new project.
    QScopedValueRollback<bool> loading(m_loading, true);
    QString error;
    if (VisualProgram::isVisual(m_kind) && m_blocks && m_blocks->isReady()) {
        if (!m_blocks->flush(&error)) return fail(error);
        const auto bound = m_blockProgramFiles.value(m_contextRobot);
        if (!bound.isEmpty()) {
            if (!remember(bound, QJsonDocument(m_blocks->project()).toJson())) return false;
        } else if (!m_entry.isEmpty() && m_blocks->errors().isEmpty() && !m_blocks->cppSource().trimmed().isEmpty()) {
            if (!remember(m_entry, m_blocks->cppSource().toUtf8())) return false;
        }
    }
    for (int index = 0; index < m_editors->count(); ++index) {
        auto *tab = m_editors->widget(index);
        auto *blocks = qobject_cast<BlocksEditor *>(tab);
        const auto path = tab->property("path").toString();
        if (!blocks || path.isEmpty()) continue;
        if (!blocks->flush(&error)) return fail(error);
        const auto project = blocks->project();
        if (tab->property("modified3D").toBool() || !QFileInfo(path).isFile() ||
            tab->property("savedBlockProject").toJsonObject() != project) {
            if (!remember(path, QJsonDocument(project).toJson())) return false;
        }
    }
    if (!synchronizePortDeclarations()) return false;
    QSet<QString> projectSources;
    for (const auto &path : m_sourceFiles) projectSources.insert(projectPathKey(path));
    for (const auto &path : m_programs) projectSources.insert(projectPathKey(path));
    for (auto *code : findChildren<CodeEditor *>()) {
        const auto path = code->property("path").toString();
        if (path.isEmpty() || (m_editors->indexOf(code) < 0 && !projectSources.contains(projectPathKey(path)))) continue;
        if ((code->isModified() || !QFileInfo(path).isFile()) && !remember(path, code->source().toUtf8())) return false;
    }
    return true;
}

bool MainWindow::saveFolderProjectAs() {
    const auto base = m_projectPath.isEmpty() ? m_standaloneProgram : m_projectPath;
    const bool draft = UserPaths::isDraftProject(base);
    const auto name = base.isEmpty() || draft
        ? Localization::text("Новый проект") : QFileInfo(base).completeBaseName();
    const auto path = selectNewProjectPath(this, UserPaths::projectSuggestion(name + ".robomost"),
                                           m_folderProject ? m_projectDir : QString());
    if (path.isEmpty()) return false;
    if (draft) {
        // Keep the draft unsaved if writing the named copy fails after flushing its editors.
        m_dirty = true;
        if (!saveSources()) return false;
    }
    QMap<QString, QByteArray> editedSources;
    if (!draft && !snapshotProjectSources(editedSources)) return false;
    if (!writeFolderProject(path, draft ? nullptr : &editedSources)) return false;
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

bool MainWindow::recoverFolderProjectPrograms(const QJsonObject &snapshot) {
    const auto warn = [this](const QString &message) {
        QMessageBox::warning(this, Localization::text("Открыть проект"), message);
        return false;
    };
    if (snapshot.isEmpty())
        return warn(Localization::text("Не найдены файлы проекта. В этом файле .robomost нет сохранённой копии программ. Открой проект из полной папки."));

    const auto files = snapshot.value("files").toObject();
    const auto primary = snapshot.value("activeProgram").toString();
    const auto invalid = Localization::text("Не удалось прочитать программы из файла проекта. Открой проект из полной папки.");
    if (snapshot.value("version").toInt() != 1 || !files.contains(primary)) return warn(invalid);

    const auto cache = UserPaths::draftDirectory();
    const auto cacheError = Localization::text("Не удалось создать папку черновика.");
    if (!QDir().mkpath(cache)) return warn(cacheError);
    QTemporaryDir draft(QDir(cache).filePath("draft-XXXXXX"));
    if (!draft.isValid()) return warn(cacheError);
    const QDir root(QDir(draft.path()).filePath("Untitled"));
    QMap<QString, QString> programs;
    QSet<QString> restored;
    qint64 totalBytes = 0;
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const auto relative = it.key();
        const auto key = relative.normalized(QString::NormalizationForm_C).toCaseFolded();
        const auto program = it.value().toObject();
        const auto content = program.value("data");
        if (!isEmbeddedProgramPath(relative) || restored.contains(key) || !content.isString()) return warn(invalid);
        const auto remaining = maxEmbeddedProgramBytes - totalBytes;
        const auto encoded = content.toString();
        if (encoded.size() > 4 * ((remaining + 2) / 3)) return warn(invalid);
        const auto bytes = QByteArray::fromBase64Encoding(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (!bytes || bytes.decoded.size() > remaining) return warn(invalid);
        totalBytes += bytes.decoded.size();
        const auto path = root.filePath(relative);
        if (QFileInfo::exists(path)) return warn(invalid);
        QString error;
        if (!writeFile(path, bytes.decoded, &error)) return warn(error);
        const auto possible = controllersForFile(path);
        if (!VisualProgram::fileKind(path).isEmpty() && possible.isEmpty()) return warn(invalid);
        const auto controller = program.value("controller").toString();
        programs[path] = possible.contains(controller) ? controller : possible.value(0);
        restored.insert(key);
    }
    const auto program = root.filePath(primary);
    const auto controller = programs.value(program);
    if (controller.isEmpty()) return warn(invalid);
    const auto component = InstalledComponents::forController(controller);
    if (!InstalledComponents::available(component)) return warn(InstalledComponents::unavailableReason(component));
    draft.setAutoRemove(false);
    openProjectDraft(root.filePath("Untitled.robomost"), program, controller, snapshot.value("spikeProfile").toString(), programs);
    statusBar()->showMessage(Localization::text("Программы открыты в новом черновике."), 5000);
    return true;
}

bool MainWindow::loadFolderProject(const QString &path, const QJsonObject &manifest) {
    const QDir root(QFileInfo(path).absolutePath());
    const auto resolve = [&root](const QString &relative) {
        return ProjectResources::safeRelativePath(relative) ? root.absoluteFilePath(relative) : QString();
    };
    const auto field2DPath = resolve(manifest.value("field2D").toString());
    const auto field3DReference = manifest.value("field3D").toString();
    const auto field3DPath = resolve(field3DReference);
    if (manifest.value("version").toInt() != 1 || field2DPath.isEmpty() ||
        (!field3DReference.isEmpty() && field3DPath.isEmpty())) {
        QMessageBox::warning(this, Localization::text("Открыть проект"), Localization::text("Формат проекта не поддерживается."));
        return false;
    }
    const auto snapshot = manifest.value("embeddedPrograms").toObject();
    const auto embedded = snapshot.value("files").toObject();
    const auto sourceFiles = folderProgramFiles(manifest);
    const bool missingProgram = std::any_of(sourceFiles.cbegin(), sourceFiles.cend(), [&](const QString &relative) {
        return isEmbeddedProgramPath(relative) && embedded.contains(relative) && !QFileInfo(root.absoluteFilePath(relative)).isFile();
    });
    const bool embeddedRobot=manifest["roboFormaSources"].isObject();
    const bool use2D=!QFileInfo(field2DPath).isFile() && embeddedRobot && manifest["roboFormaField2D"].isObject();
    const bool use3D=!QFileInfo(field3DPath).isFile() && embeddedRobot && manifest["roboFormaField3D"].isObject();
    if (missingProgram || (!use2D && !QFileInfo(field2DPath).isFile()) ||
        (!use3D && !field3DPath.isEmpty() && !QFileInfo(field3DPath).isFile())) {
        if (embeddedRobot && !RoboFormaStore::restore(manifest,root)) return false;
        if (!recoverFolderProjectPrograms(snapshot)) return false;
        if (embeddedRobot) {
            auto state=manifest["scene3D"].toObject();
            auto options=state["options"].toObject();
            if (manifest["roboFormaField3D"].isObject()) {
                options["fieldData"]=manifest["roboFormaField3D"];
                state["options"]=options;
                state["fieldData"]=manifest["roboFormaField3D"];
            }
            m_simulation3D->setProjectState(state,m_projectDir);
            m_dirty=true;
        }
        return true;
    }

    QJsonObject scene;
    QString error;
    if (use2D) scene=manifest["roboFormaField2D"].toObject();
    else if (!readObject(field2DPath, &scene, &error)) {
        QMessageBox::warning(this, Localization::text("Открыть проект"), error);
        return false;
    }
    scene["robots"] = manifest["scene"].toObject()["robots"].toArray();
    if (!RoboFormaStore::restore(manifest,root)) {
        QMessageBox::warning(this,Localization::text("Открыть проект"),Localization::text("Не удалось открыть сборку."));
        return false;
    }
    auto scene3D = manifest.value("scene3D").toObject();
    if (!field3DPath.isEmpty()) {
        QJsonObject field;
        if (use3D) field=manifest["roboFormaField3D"].toObject();
        else if (!readObject(field3DPath, &field, &error)) {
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
            if (!RoboFormaStore::isAssemblyAsset(entry.toString()) && !resolve(entry.toString()).isEmpty())
                m_assetFiles << entry.toString();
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
    if (projectFiles.isEmpty() && !scene3D.value("options").toObject().value("participants").toArray().isEmpty() &&
        InstalledComponents::available(InstalledComponents::Component::Simulation3D)) open3D();
    m_dirty = false;
    m_folderProjectFingerprints[m_projectPath] = projectFingerprint(m_projectPath);
    setWindowTitle(QFileInfo(path).completeBaseName() + " — RoboMost");
    if (!UserPaths::isDraftProject(path)) {
        auto recent = QSettings().value("projects/recent").toStringList();
        recent.removeAll(m_projectPath);
        recent.prepend(m_projectPath);
        QSettings().setValue("projects/recent", recent.mid(0, 10));
        UserPaths::rememberProjectFile(path);
        UserPaths::rememberProgramFile(path);
    }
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
