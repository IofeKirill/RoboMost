#include "Localization.h"
#include "MainWindow.h"
#include "ControllerProfile.h"
#include "InstalledComponents.h"
#include "ProjectImport.h"
#include "ProjectResources.h"
#include "Simulation3DPage.h"
#include "../blocks/BlocksEditor.h"
#include "../editor/CodeEditor.h"
#include "../sim/Canvas.h"
#include "../sim/World.h"
#include "../ui/CommandBrowser.h"
#include <QDirIterator>
#include <QtWidgets>
#include <algorithm>
#include <memory>

namespace studio {
namespace {
constexpr int ItemKindRole = Qt::UserRole + 71;
constexpr int FolderLoadedRole = Qt::UserRole + 72;
constexpr int FolderLimit = 2000;
#ifdef Q_OS_WIN
constexpr auto PathCaseSensitivity = Qt::CaseInsensitive;
#else
constexpr auto PathCaseSensitivity = Qt::CaseSensitive;
#endif

QString canonical(const QString &path) {
    const QFileInfo file(path);
    const auto resolved = file.canonicalFilePath();
    return QDir::cleanPath(resolved.isEmpty() ? file.absoluteFilePath() : resolved);
}
bool projectFile(const QString &path) {
    const auto suffix = QFileInfo(path).suffix().toLower();
    return QStringList{"robomost", "ev3project", "zmproject"}.contains(suffix);
}
QString dedicatedProjectFolder(const QString &path) {
    const QFileInfo manifest(path);
    if (!manifest.isFile() || manifest.isSymLink()) return {};
    const auto directory = manifest.absoluteDir();
    const auto folder = directory.absolutePath();
    if (directory.isRoot() || directory.dirName().compare(manifest.completeBaseName(), PathCaseSensitivity) != 0 ||
        directory.canonicalPath().compare(folder, PathCaseSensitivity) != 0 ||
        folder.compare(canonical(QDir::homePath()), PathCaseSensitivity) == 0) return {};

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto project = QJsonDocument::fromJson(file.readAll()).object();
    if (project["format"] != "robomost-folder-project" || project["version"].toInt() != 1 ||
        project["field2D"] != "field-2d.ev3field" || !QFileInfo(directory.filePath("field-2d.ev3field")).isFile()) return {};

    QDirIterator entries(folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto candidate = entries.next();
        if (projectFile(candidate) && candidate.compare(path, PathCaseSensitivity) != 0) return {};
    }
    return folder;
}
bool programFile(const QString &path) {
    return !VisualProgram::fileKind(path).isEmpty() ||
           (ControllerProfile::basicSource(path) || QStringList{"cpp", "cc", "cxx", "c", "nxc", "py", "ino"}.contains(QFileInfo(path).suffix().toLower()));
}
bool sourceFile(const QString &path) {
    return programFile(path) || QStringList{"h", "hpp", "hh", "hxx", "nqh"}.contains(QFileInfo(path).suffix().toLower());
}
bool ignoredFolder(const QString &name) {
    return name.startsWith('.') || QStringList{"node_modules", "__pycache__", "build", "build_tools", "dist", "toolchains", "tools"}.contains(name) || name.startsWith("build-") || name.startsWith("build_");
}
QString currentKey(const QString &project, const QString &entry, const QString &directory, const QString &standalone) {
    if (!project.isEmpty()) return canonical(project);
    if (!standalone.isEmpty()) return canonical(standalone);
    if (!entry.isEmpty()) return canonical(entry);
    return directory.isEmpty() ? QString() : QStringLiteral(":field:") + directory;
}
bool editorModified(QWidget *tab) {
    if (const auto *code = qobject_cast<CodeEditor *>(tab)) return code->isModified();
    return tab && tab->property("modified3D").toBool();
}
struct CachedProject {
    QJsonObject scene, scene3D;
    QString projectPath, projectDir, entry, kind, fieldPath, title, activeBank, defaultController, standalone;
    QStringList sourceFiles, sourceScopes, assetFiles;
    QMap<int, QString> programs, programKinds, programScopes, blockFiles;
    QMap<QString, QString> controllers;
    QMap<int, QJsonObject> blocks;
    QSet<int> pendingImportedBlocks;
    QMap<QString, QJsonArray> robotBanks;
    QMap<QString, QMap<int, QString>> programBanks;
    QList<QPointer<QWidget>> editors;
    QStringList tabTitles;
    int currentEditor = -1, activeRobot = -1, workspacePage = 0;
    bool dirty = false, regionsVisible = false, folderProject = false, robotBlocks = false;
    bool independent() const { return folderProject || !standalone.isEmpty(); }
    bool modified() const {
        if (dirty) return true;
        for (const auto &editor : editors) if (editorModified(editor)) return true;
        return false;
    }
};

struct SharedScene {
    bool initialized = false, dirty = false, regionsVisible = false;
    QString id, fieldPath;
    QJsonObject scene;
    QStringList sourceFiles, sourceScopes, assetFiles;
    QMap<int, QString> programs, kinds, roots, blockFiles;
    QMap<int, QJsonObject> blocks;
    QSet<int> pendingBlocks;
    QMap<QString, QJsonArray> robotBanks;
    QMap<QString, QMap<int, QString>> programBanks;
    QString activeBank = "normal";
    QMap<QString, QMap<int, int>> owners;
};
}

struct FolderWorkspaceState {
    QString directory, activePath, activeRoot, activeEntry;
    QMap<QString, std::shared_ptr<CachedProject>> projects;
    SharedScene shared;
    QMap<int, int> incomingIds;
    QString incomingIdentity, incomingSceneId;
    bool incomingPrepared = false;
    bool switching = false;
};

namespace {
QString workspaceKey(const std::shared_ptr<FolderWorkspaceState> &folder, const QString &project,
                     const QString &entry, const QString &directory, const QString &standalone) {
    // Imported blocks/.zmproject have no save target yet and use extracted
    // temporary sources. Their explorer identity remains the original file.
    if (project.isEmpty() && standalone.isEmpty() && folder && !folder->activePath.isEmpty() &&
        folder->activeRoot == directory && folder->activeEntry == entry)
        return folder->activePath;
    return currentKey(project, entry, directory, standalone);
}
void activateIdentity(const std::shared_ptr<FolderWorkspaceState> &folder, const QString &key,
                      const QString &directory, const QString &entry) {
    folder->activePath = key; folder->activeRoot = directory; folder->activeEntry = entry;
}
}

bool MainWindow::workspaceSwitching() const {
    return m_folderWorkspace && m_folderWorkspace->switching;
}

QString MainWindow::sharedSceneId() const {
    return m_folderWorkspace && !m_folderProject && m_standaloneProgram.isEmpty() ? m_folderWorkspace->shared.id : QString();
}

bool MainWindow::sharedSceneDirty() const {
    return m_folderWorkspace && !m_folderProject && m_standaloneProgram.isEmpty() && m_folderWorkspace->shared.dirty;
}

void MainWindow::captureSharedScene() {
    if (!m_folderWorkspace) m_folderWorkspace = std::make_shared<FolderWorkspaceState>();
    if (m_folderProject || !m_standaloneProgram.isEmpty()) return;
    auto &shared = m_folderWorkspace->shared;
    // The untouched welcome screen has no scene participant. In particular,
    // never turn the old startup preview EV3 into a real shared participant.
    if (!shared.initialized && (m_stack->currentIndex() == 0 ||
        (!m_dirty && m_entry.isEmpty() && m_projectPath.isEmpty() && m_programs.isEmpty() &&
         m_world->scene()["robots"].toArray().isEmpty() && m_world->scene()["items"].toArray().isEmpty()))) return;
    shared.initialized = true;
    if (shared.id.isEmpty()) shared.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    shared.scene = m_world->scene(); shared.fieldPath = m_fieldPath;
    shared.dirty = m_dirty; shared.regionsVisible = m_regions->isChecked();
    shared.sourceFiles = m_sourceFiles; shared.assetFiles.clear();
    for (const auto &asset : m_assetFiles) {
        const auto full = QDir(m_projectDir).absoluteFilePath(asset);
        if (!shared.assetFiles.contains(full)) shared.assetFiles.append(full);
    }
    shared.programs = m_programs; shared.kinds = m_programKinds;
    shared.roots = m_programScopes; shared.blocks = m_blockProjects;
    shared.blockFiles = m_blockProgramFiles;
    shared.pendingBlocks = m_pendingImportedBlocks;
    shared.robotBanks = m_robotBanks; shared.programBanks = m_robotProgramBanks;
    shared.activeBank = m_activeRobotBank;
    shared.robotBanks[shared.activeBank] = shared.scene["robots"].toArray();
    shared.programBanks[shared.activeBank] = shared.programs;
    QSet<int> valid;
    for (const auto &entry : shared.scene["robots"].toArray()) valid.insert(entry.toObject()["id"].toInt());
    for (auto it = shared.kinds.begin(); it != shared.kinds.end();) {
        const int id = it.key();
        if (!valid.contains(id)) {
            shared.programs.remove(id); shared.roots.remove(id); shared.blocks.remove(id);
            shared.blockFiles.remove(id); shared.pendingBlocks.remove(id);
            it = shared.kinds.erase(it);
        } else {
            if (shared.roots.value(id).isEmpty()) {
                const auto file = shared.programs.value(id);
                const auto relative = QDir(m_projectDir).relativeFilePath(file);
                shared.roots[id] = file.isEmpty() || ProjectResources::safeRelativePath(relative)
                                       ? m_projectDir : QFileInfo(file).absolutePath();
            }
            ++it;
        }
    }
    for (const auto &scope : shared.roots)
        if (!scope.isEmpty() && !m_sourceScopes.contains(canonical(scope))) m_sourceScopes.append(canonical(scope));
    shared.sourceScopes = m_sourceScopes;
    for (auto owner = shared.owners.begin(); owner != shared.owners.end(); ++owner)
        for (auto id = owner.value().begin(); id != owner.value().end();)
            if (!valid.contains(id.value())) id = owner.value().erase(id); else ++id;
}

bool MainWindow::prepareSharedProgramScene(const QJsonObject &incoming, const QString &identity,
                                          const QString &sceneId, QJsonObject *merged, QString *error) {
    captureSharedScene();
    auto &folder = *m_folderWorkspace;
    const auto key = identity.isEmpty() ? QString() : canonical(identity);
    QMap<int, int> ids = folder.shared.owners.value(key);
    if (!sceneId.isEmpty() && sceneId == folder.shared.id)
        for (const auto &entry : incoming["robots"].toArray()) {
            const int id = entry.toObject()["id"].toInt();
            if (!m_world->robotConfig(id).isEmpty()) ids[id] = id;
        }
    if (!folder.shared.initialized) {
        *merged = incoming;
        for (const auto &entry : incoming["robots"].toArray()) {
            const int id = entry.toObject()["id"].toInt(); ids[id] = id;
        }
    } else {
        ProjectImport::SceneMerge result;
        if (!ProjectImport::mergeRobots(folder.shared.scene, incoming, ids, &result, error)) return false;
        *merged = result.scene; ids = result.robotIds;
    }
    folder.incomingIds = ids; folder.incomingIdentity = key;
    folder.incomingSceneId = sceneId; folder.incomingPrepared = true;
    return true;
}

void MainWindow::finishSharedProgramChange() {
    if (!m_folderWorkspace || !m_folderWorkspace->incomingPrepared) return;
    auto &folder = *m_folderWorkspace; auto previous = folder.shared;
    const auto ids = folder.incomingIds;
    const int incomingActive = m_contextRobot;
    const int selected = ids.value(incomingActive, incomingActive);
    const auto incomingPrograms = m_programs, incomingKinds = m_programKinds, incomingRoots = m_programScopes;
    const auto incomingBlocks = m_blockProjects; const auto incomingPending = m_pendingImportedBlocks;
    const auto incomingBlockFiles = m_blockProgramFiles;
    const auto incomingFiles = m_sourceFiles, incomingScopes = m_sourceScopes, incomingAssets = m_assetFiles;
    if (previous.initialized) {
        m_programs = previous.programs; m_programKinds = previous.kinds;
        m_programScopes = previous.roots; m_blockProjects = previous.blocks;
        m_blockProgramFiles = previous.blockFiles;
        m_pendingImportedBlocks = previous.pendingBlocks;
        m_sourceFiles = previous.sourceFiles; m_assetFiles = previous.assetFiles;
        m_sourceScopes = previous.sourceScopes;
        m_robotBanks = previous.robotBanks; m_robotProgramBanks = previous.programBanks;
        m_activeRobotBank = previous.activeBank;
        m_fieldPath = previous.fieldPath;
        { QSignalBlocker blocked(m_regions); m_regions->setChecked(previous.regionsVisible); }
        m_canvas->setShowRegions(previous.regionsVisible);
    } else { m_assetFiles.clear(); m_sourceScopes.clear(); }
    auto addScope = [&](const QString &scope) {
        if (!scope.isEmpty() && !m_sourceScopes.contains(canonical(scope))) m_sourceScopes.append(canonical(scope));
    };
    for (const auto &scope : incomingScopes) addScope(scope);
    addScope(m_projectDir);
    for (const auto &scope : incomingRoots) addScope(scope);
    for (auto it = incomingKinds.cbegin(); it != incomingKinds.cend(); ++it) {
        const int id = ids.value(it.key(), it.key());
        // Reopening a saved mixed project must not replace another project's
        // live assignments or disconnect its retained unsaved editor buffer.
        if (m_programKinds.contains(id) && id != selected) continue;
        m_programKinds[id] = it.value();
        if (incomingPrograms.contains(it.key())) m_programs[id] = incomingPrograms.value(it.key());
        else m_programs.remove(id);
        auto directory = incomingRoots.value(it.key());
        if (directory.isEmpty()) directory = m_projectDir;
        m_programScopes[id] = directory;
        if (incomingBlocks.contains(it.key())) m_blockProjects[id] = incomingBlocks.value(it.key());
        else m_blockProjects.remove(id);
        if (incomingBlockFiles.contains(it.key())) m_blockProgramFiles[id] = incomingBlockFiles.value(it.key());
        else m_blockProgramFiles.remove(id);
        if (incomingPending.contains(it.key())) m_pendingImportedBlocks.insert(id);
        else m_pendingImportedBlocks.remove(id);
    }
    for (const auto &file : incomingFiles) if (!m_sourceFiles.contains(file)) m_sourceFiles.append(file);
    for (const auto &asset : incomingAssets) {
        const auto full = QDir(m_projectDir).absoluteFilePath(asset);
        if (!m_assetFiles.contains(full)) m_assetFiles.append(full);
    }
    m_contextRobot = selected;
    m_entry = m_programs.value(selected);
    m_kind = m_programKinds.value(selected, "field");
    // The active construction is the common robot set. Keep the other legacy
    // bank as passive saved data; opening another editor must not delete it.
    m_robotBanks[m_activeRobotBank] = m_world->scene()["robots"].toArray();
    m_robotProgramBanks[m_activeRobotBank] = m_programs;
    m_dirty = previous.dirty || (previous.initialized && previous.scene != m_world->scene());
    if (folder.shared.id.isEmpty()) folder.shared.id = folder.incomingSceneId.isEmpty()
        ? QUuid::createUuid().toString(QUuid::WithoutBraces) : folder.incomingSceneId;
    folder.shared.owners[folder.incomingIdentity] = ids;
    if (!folder.incomingIdentity.isEmpty()) {
        QStringList controllers;
        for (int id : ids) {
            const auto controller = m_world->robotConfig(id)["controller"].toString("EV3");
            if (!controllers.contains(controller)) controllers.append(controller);
        }
        auto recent = QSettings().value("projects/recentControllers").toMap();
        recent[folder.incomingIdentity] = controllers.join(" / ");
        QSettings().setValue("projects/recentControllers", recent);
    }
    folder.incomingPrepared = false;
    m_blocks->setRobotConfiguration(m_world->robotConfig(selected));
    m_blocks->setProject(m_blockProjects.value(selected, BlocksEditor::emptyProject(m_world->robotConfig(selected)["controller"].toString("EV3"))));
    {
        QScopedValueRollback<bool> loading(m_loading, true);
        refreshRobots(selected);
        m_canvas->setSelectedRobot(selected);
    }
    // A freshly created project is finalized before the welcome stack changes.
    // Temporarily establish the state explicitly instead of depending on it.
    folder.shared.initialized = true;
    captureSharedScene();
}

void MainWindow::restoreSharedScene() {
    if (m_folderProject || !m_standaloneProgram.isEmpty() || !m_folderWorkspace || !m_folderWorkspace->shared.initialized) return;
    const auto &shared = m_folderWorkspace->shared;
    QScopedValueRollback<bool> loading(m_loading, true);
    m_world->loadScene(shared.scene);
    m_programs = shared.programs; m_programKinds = shared.kinds; m_programScopes = shared.roots;
    m_blockProjects = shared.blocks; m_pendingImportedBlocks = shared.pendingBlocks;
    m_blockProgramFiles = shared.blockFiles;
    m_sourceFiles = shared.sourceFiles; m_assetFiles = shared.assetFiles;
    m_sourceScopes = shared.sourceScopes;
    m_robotBanks = shared.robotBanks; m_robotProgramBanks = shared.programBanks;
    m_activeRobotBank = shared.activeBank;
    m_fieldPath = shared.fieldPath;
}

void MainWindow::replaceSharedScene() {
    if (m_folderProject || !m_standaloneProgram.isEmpty()) return;
    if (!m_folderWorkspace) m_folderWorkspace = std::make_shared<FolderWorkspaceState>();
    const auto previous = m_folderWorkspace->shared;
    m_folderWorkspace->shared = SharedScene{};
    m_folderWorkspace->shared.initialized = true;
    m_folderWorkspace->incomingPrepared = false;
    captureSharedScene();
    auto &shared = m_folderWorkspace->shared;
    for (auto owner = previous.owners.cbegin(); owner != previous.owners.cend(); ++owner) {
        for (auto binding = owner.value().cbegin(); binding != owner.value().cend(); ++binding) {
            const int id = binding.value();
            QString previousController;
            for (const auto &entry : previous.scene["robots"].toArray())
                if (entry.toObject()["id"].toInt() == id) previousController = entry.toObject()["controller"].toString("EV3");
            if (shared.kinds.contains(id) && shared.kinds.value(id) == previous.kinds.value(id) &&
                m_world->robotConfig(id)["controller"].toString("EV3") == previousController &&
                shared.programs.value(id) == previous.programs.value(id) && shared.blocks.value(id) == previous.blocks.value(id) &&
                shared.blockFiles.value(id) == previous.blockFiles.value(id))
                shared.owners[owner.key()][binding.key()] = id;
        }
    }
}

void MainWindow::rememberSharedProject(const QString &path) {
    captureSharedScene();
    if (m_folderWorkspace && !m_folderProject && m_standaloneProgram.isEmpty()) {
        auto &ids = m_folderWorkspace->shared.owners[canonical(path)];
        for (const auto &entry : m_world->scene()["robots"].toArray()) {
            const int id = entry.toObject()["id"].toInt(); ids[id] = id;
        }
    }
    QStringList controllers;
    if (!m_defaultProgramController.isEmpty()) controllers.append(m_defaultProgramController);
    for (const auto &entry : m_world->scene()["robots"].toArray()) {
        const auto controller = entry.toObject()["controller"].toString("EV3");
        if (!controllers.contains(controller)) controllers.append(controller);
    }
    auto recent = QSettings().value("projects/recentControllers").toMap();
    recent[QFileInfo(path).absoluteFilePath()] = controllers.join(" / ");
    QSettings().setValue("projects/recentControllers", recent);
}

void MainWindow::configureWorkspaceTree() {
    m_files->setObjectName("projectFiles");
    m_files->setContextMenuPolicy(Qt::CustomContextMenu);
    m_files->setUniformRowHeights(true);
    auto activate = [this](const QString &kind, const QString &path) {
        if (kind == "folder" || kind.isEmpty()) return;
        // Queue activation: opening a project rebuilds this tree, so no item
        // may be destroyed while QTreeWidget is handling its mouse event.
        QTimer::singleShot(0, this, [this, kind, path] {
            m_projectFilesDialog->hide();
            if (kind == "view2d") { if (!waterWorkspaceActive()) m_workspace->setCurrentIndex(1); return; }
            if (kind == "view3d") { open3D(); return; }
            if (kind == "source3d") {
                for (int index = 0; index < m_editors->count(); ++index) {
                    auto *tab = m_editors->widget(index);
                    if (tab->property("path").toString() != path || !tab->property("controller3D").isValid()) continue;
                    m_editors->setCurrentWidget(tab);
                    showCodePage();
                    break;
                }
                return;
            }
            const bool localFile = m_folderProject && !m_projectDir.isEmpty() &&
                ProjectResources::safeRelativePath(QDir(canonical(m_projectDir)).relativeFilePath(canonical(path)));
            if (kind == "source" || (kind == "workspace-program" &&
                (localFile || m_sourceFiles.contains(QFileInfo(path).absoluteFilePath())))) {
                if (!QFileInfo(path).isFile()) return;
                if (!VisualProgram::fileKind(path).isEmpty()) openBlockProgramFile(path, programController(path));
                else openSource(path);
            } else if (kind == "project" || kind == "workspace-program") {
                switchWorkspaceProject(path);
            }
        });
    };
    auto activateItem = [activate](QTreeWidgetItem *item, int column) {
        if (item && column == 0)
            activate(item->data(0, ItemKindRole).toString(), item->data(0, Qt::UserRole).toString());
    };
    connect(m_files, &QTreeWidget::itemClicked, this, activateItem);
    connect(m_files, &QTreeWidget::itemActivated, this, activateItem);
    connect(m_files, &QTreeWidget::itemExpanded, this, &MainWindow::populateWorkspaceFolder);
    connect(m_files, &QTreeWidget::customContextMenuRequested, this, [this, activate](const QPoint &point) {
        auto *item = m_files->itemAt(point);
        const auto kind = item ? item->data(0, ItemKindRole).toString() : QString();
        const auto path = item ? item->data(0, Qt::UserRole).toString() : QString();
        QMenu menu(this);
        QAction *open = nullptr;
        if (kind == "project" || kind == "workspace-program") {
            open = menu.addAction(kind == "project" ? studio::Localization::text("Открыть проект") : studio::Localization::text("Открыть программу"));
            menu.addSeparator();
        }
        auto *folder = menu.addAction(studio::Localization::text("Открыть папку…"));
        auto *refresh = menu.addAction(studio::Localization::text("Обновить список"));
        const auto selected = menu.exec(m_files->viewport()->mapToGlobal(point));
        if (open && selected == open) activate(kind, path);
        else if (selected == folder) openWorkspaceFolder();
        else if (selected == refresh) refreshFiles();
    });
    m_folderWorkspace = std::make_shared<FolderWorkspaceState>();
    const auto previous = QSettings().value("workspace/folder").toString();
    if (!previous.isEmpty() && QFileInfo(previous).isDir()) m_folderWorkspace->directory = canonical(previous);
    m_files->setProperty("workspaceFolderOpen", !m_folderWorkspace->directory.isEmpty());
    QTimer::singleShot(0, this, [this] {
        if (m_stack->currentIndex() == 0 && !m_folderWorkspace->directory.isEmpty()) setWorkspaceFolder(m_folderWorkspace->directory);
        else refreshFiles();
    });
}

void MainWindow::showWorkspaceFiles() {
    refreshFiles();
    m_projectFilesDialog->show();
    m_projectFilesDialog->raise();
    m_projectFilesDialog->activateWindow();
    m_files->setFocus();
}

void MainWindow::openWorkspaceFolder() {
    const auto initial = m_folderWorkspace ? m_folderWorkspace->directory : QString();
    auto *parent = m_projectFilesDialog->isVisible() ? static_cast<QWidget *>(m_projectFilesDialog) : this;
    const auto path = QFileDialog::getExistingDirectory(parent, studio::Localization::text("Открыть папку с проектами"), initial);
    if (!path.isEmpty() && setWorkspaceFolder(path)) showWorkspaceFiles();
}

bool MainWindow::setWorkspaceFolder(const QString &path) {
    if (!QFileInfo(path).isDir()) return false;
    if (!m_folderWorkspace) m_folderWorkspace = std::make_shared<FolderWorkspaceState>();
    m_folderWorkspace->directory = canonical(path);
    m_files->setProperty("workspaceFolderOpen", true);
    QSettings().setValue("workspace/folder", m_folderWorkspace->directory);
    refreshFiles();
    // Opening a folder keeps the current scene or program.
    if (m_stack->currentIndex() != 1) {
        m_stack->setCurrentIndex(1);
        if (m_kind == "field" && !m_folderProject && m_standaloneProgram.isEmpty()) m_workspace->setCurrentIndex(1);
        else showCodePage(VisualProgram::isVisual(m_kind) && !m_folderProject && m_standaloneProgram.isEmpty());
    }
    return true;
}

void MainWindow::populateWorkspaceFolder(QTreeWidgetItem *item) {
    if (!item || item->data(0, ItemKindRole) != "folder" || item->data(0, FolderLoadedRole).toBool()) return;
    const auto path = item->data(0, Qt::UserRole).toString();
    const QFileInfo folder(path);
    if (!folder.isDir() || folder.isSymLink()) return;
    item->setData(0, FolderLoadedRole, true);
    qDeleteAll(item->takeChildren());
    const QDir directory(path);
    int count = 0;
    for (const auto &entry : directory.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                                                   QDir::DirsFirst | QDir::Name | QDir::IgnoreCase)) {
        if (entry.isDir() && ignoredFolder(entry.fileName())) continue;
        if (entry.isFile() && !projectFile(entry.fileName()) && !sourceFile(entry.fileName())) continue;
        if (++count > FolderLimit) {
            auto *more = new QTreeWidgetItem(item, {studio::Localization::text("Слишком много файлов — открой вложенную папку")});
            more->setFlags(Qt::NoItemFlags);
            break;
        }
        auto *child = new QTreeWidgetItem(item, {entry.fileName()});
        child->setData(0, Qt::UserRole, entry.absoluteFilePath());
        child->setToolTip(0, entry.absoluteFilePath());
        if (entry.isDir()) {
            child->setData(0, ItemKindRole, "folder");
            child->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
            child->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        } else {
            const bool known = projectFile(entry.fileName()) || programFile(entry.fileName());
            child->setData(0, ItemKindRole, known ? (projectFile(entry.fileName()) ? "project" : "workspace-program") : "source");
            child->setIcon(0, style()->standardIcon(projectFile(entry.fileName()) ? QStyle::SP_FileDialogDetailedView : QStyle::SP_FileIcon));
        }
    }
}

bool MainWindow::captureWorkspaceProject() {
    if (!m_folderWorkspace) m_folderWorkspace = std::make_shared<FolderWorkspaceState>();
    if (m_stack->currentIndex() == 0) return true;
    const auto key = workspaceKey(m_folderWorkspace, m_projectPath, m_entry, m_projectDir, m_standaloneProgram);
    if (key.isEmpty()) return true;
    stop();
    if (VisualProgram::isVisual(m_kind) && !m_blockProgramFiles.contains(m_contextRobot) && m_blocks) {
        QString error;
        if (m_blocks->isReady() && !m_blocks->flush(&error)) {
            QMessageBox::warning(this, studio::Localization::text("Переключение проекта"), error);
            return false;
        }
        m_blockProjects[m_contextRobot] = m_blocks->project();
    }
    for (int index = 0; index < m_editors->count(); ++index) {
        auto *blocks = qobject_cast<BlocksEditor *>(m_editors->widget(index));
        QString error;
        if (blocks && blocks->isReady() && !blocks->flush(&error)) {
            QMessageBox::warning(this, studio::Localization::text("Переключение проекта"), error);
            return false;
        }
    }
    captureSharedScene();
    auto state = std::make_shared<CachedProject>();
    state->scene = m_world->scene();
    state->scene3D = m_simulation3D->projectState(m_folderProject ? m_projectDir : QString());
    state->folderProject = m_folderProject; state->standalone = m_standaloneProgram;
    state->defaultController = m_defaultProgramController; state->controllers = m_programControllers;
    state->blockFiles = m_blockProgramFiles; state->robotBlocks = robotBlocksPageActive();
    state->projectPath = m_projectPath; state->projectDir = m_projectDir; state->entry = m_entry;
    state->kind = m_kind; state->fieldPath = m_fieldPath; state->title = windowTitle(); state->activeBank = m_activeRobotBank;
    state->sourceFiles = m_sourceFiles; state->sourceScopes = m_sourceScopes; state->assetFiles = m_assetFiles; state->programs = m_programs;
    state->programKinds = m_programKinds; state->programScopes = m_programScopes; state->pendingImportedBlocks = m_pendingImportedBlocks; state->blocks = m_blockProjects;
    state->robotBanks = m_robotBanks; state->programBanks = m_robotProgramBanks;
    state->activeRobot = m_contextRobot; state->workspacePage = m_workspace->currentIndex();
    state->dirty = m_dirty; state->regionsVisible = m_regions->isChecked(); state->currentEditor = 0;
    auto *selectedEditor = m_editors->currentWidget();
    QSignalBlocker tabSignals(m_editors);
    while (m_editors->count()) {
        auto *edit = m_editors->widget(0);
        if (edit == selectedEditor) state->currentEditor = state->editors.size();
        state->editors.append(edit);
        state->tabTitles.append(m_editors->tabText(0));
        m_editors->removeTab(0);
        edit->setParent(this);
        edit->hide();
    }
    activateIdentity(m_folderWorkspace, key, m_projectDir, m_entry);
    m_folderWorkspace->projects[key] = state;
    return true;
}

bool MainWindow::restoreWorkspaceProject(const QString &key) {
    if (!m_folderWorkspace || !m_folderWorkspace->projects.contains(key)) return false;
    const auto state = m_folderWorkspace->projects.value(key);
    QString error;
    QScopedValueRollback<bool> loading(m_loading, true);
    auto &shared = m_folderWorkspace->shared;
    const bool useSharedScene = !state->independent() && shared.initialized;
    if (useSharedScene && state->kind != "field") {
        const int originalId = state->activeRobot;
        QJsonObject originalRobot;
        for (const auto &entry : state->scene["robots"].toArray())
            if (entry.toObject()["id"].toInt() == originalId) originalRobot = entry.toObject();
        int selected = originalId;
        QJsonObject currentRobot;
        for (const auto &entry : shared.scene["robots"].toArray())
            if (entry.toObject()["id"].toInt() == selected) currentRobot = entry.toObject();
        if (!originalRobot.isEmpty() && (currentRobot.isEmpty() ||
            currentRobot["controller"].toString("EV3") != originalRobot["controller"].toString("EV3"))) {
            selected = -1;
            for (auto it = shared.programs.cbegin(); it != shared.programs.cend(); ++it)
                if (!state->entry.isEmpty() && it.value() == state->entry) selected = it.key();
            if (selected < 0) {
                auto incoming = state->scene; incoming["robots"] = QJsonArray{originalRobot};
                ProjectImport::SceneMerge result;
                if (!ProjectImport::mergeRobots(shared.scene, incoming, {}, &result, &error)) {
                    QMessageBox::warning(this, studio::Localization::text("Переключение проекта"), error); return false;
                }
                shared.scene = result.scene; selected = result.robotIds.value(originalId);
            }
        }
        if (selected >= 0 && !originalRobot.isEmpty()) {
            // Activating an editor project explicitly selects its visible
            // program again. Never run a later assignment B behind editor A.
            shared.dirty |= shared.programs.value(selected) != state->entry || shared.kinds.value(selected) != state->kind;
            shared.kinds[selected] = state->kind;
            if (state->entry.isEmpty()) shared.programs.remove(selected); else shared.programs[selected] = state->entry;
            const auto root = state->programScopes.value(originalId, state->projectDir);
            shared.roots[selected] = root;
            auto boundaries = state->sourceScopes; boundaries.append(root);
            for (const auto &scope : boundaries) {
                const auto relative = QDir(root).relativeFilePath(scope);
                const auto full = canonical(scope);
                if ((relative == "." || ProjectResources::safeRelativePath(relative)) && !shared.sourceScopes.contains(full))
                    shared.sourceScopes.append(full);
            }
            if (state->blocks.contains(originalId)) shared.blocks[selected] = state->blocks.value(originalId);
            else shared.blocks.remove(selected);
            if (state->blockFiles.contains(originalId)) shared.blockFiles[selected] = state->blockFiles.value(originalId);
            else shared.blockFiles.remove(selected);
            if (state->pendingImportedBlocks.contains(originalId)) shared.pendingBlocks.insert(selected);
            else shared.pendingBlocks.remove(selected);
            for (const auto &file : state->sourceFiles)
                if (ProjectResources::safeRelativePath(QDir(root).relativeFilePath(file)) && !shared.sourceFiles.contains(file)) shared.sourceFiles.append(file);
            for (const auto &asset : state->assetFiles) {
                const auto full = QDir(state->projectDir).absoluteFilePath(asset);
                if (ProjectResources::safeRelativePath(QDir(root).relativeFilePath(full)) && !shared.assetFiles.contains(full)) shared.assetFiles.append(full);
            }
            state->activeRobot = selected;
        }
    }
    if (!m_world->loadScene(useSharedScene ? shared.scene : state->scene, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Переключение проекта"), error);
        return false;
    }
    clearEditors(true);
    m_projectPath = state->projectPath; m_projectDir = state->projectDir; m_entry = state->entry;
    m_folderProject = state->folderProject; m_standaloneProgram = state->standalone;
    m_defaultProgramController = state->defaultController; m_programControllers = state->controllers;
    m_blockProgramFiles = useSharedScene ? shared.blockFiles : state->blockFiles;
    m_kind = state->kind; m_fieldPath = useSharedScene ? shared.fieldPath : state->fieldPath;
    m_activeRobotBank = useSharedScene ? shared.activeBank : state->activeBank;
    m_sourceFiles = useSharedScene ? shared.sourceFiles : state->sourceFiles;
    m_sourceScopes = useSharedScene ? shared.sourceScopes : state->sourceScopes;
    m_assetFiles = useSharedScene ? shared.assetFiles : state->assetFiles;
    m_programs = useSharedScene ? shared.programs : state->programs;
    m_programKinds = useSharedScene ? shared.kinds : state->programKinds;
    m_programScopes = useSharedScene ? shared.roots : state->programScopes;
    m_pendingImportedBlocks = useSharedScene ? shared.pendingBlocks : state->pendingImportedBlocks;
    m_blockProjects = useSharedScene ? shared.blocks : state->blocks;
    m_robotBanks = useSharedScene ? shared.robotBanks : state->robotBanks;
    m_robotProgramBanks = useSharedScene ? shared.programBanks : state->programBanks;
    m_simulation3D->setProjectState(state->scene3D, m_folderProject ? m_projectDir : QString());
    m_robotBanks[m_activeRobotBank] = m_world->scene()["robots"].toArray();
    m_robotProgramBanks[m_activeRobotBank] = m_programs;
    m_contextRobot = state->activeRobot;
    if (m_world->robotConfig(m_contextRobot).isEmpty()) {
        m_contextRobot = -1;
        for (auto it = m_programs.cbegin(); it != m_programs.cend(); ++it)
            if (it.value() == state->entry) { m_contextRobot = it.key(); break; }
    }
    m_blocks->setActive(false);
    CommandBrowser::clearHelp(this);
    {
        QSignalBlocker tabSignals(m_editors);
        for (int i = 0; i < state->editors.size(); ++i)
            if (state->editors[i]) {
                auto *edit = state->editors[i].data();
                m_editors->addTab(edit, QFileInfo(edit->property("path").toString()).fileName() + (editorModified(edit) ? " *" : ""));
                if (i == state->currentEditor) m_editors->setCurrentWidget(edit);
            }
    }
    if (!VisualProgram::isVisual(m_kind) && !m_entry.isEmpty()) {
        bool present = false;
        for (int i = 0; i < m_editors->count(); ++i) present |= m_editors->widget(i)->property("path").toString() == m_entry;
        if (!present) { QPointer<QWidget> selected = m_editors->currentWidget(); openSource(m_entry); if (selected) m_editors->setCurrentWidget(selected); }
    }
    m_blocks->setRobotConfiguration(m_world->robotConfig(m_contextRobot));
    m_blocks->setProject(m_blockProjects.value(m_contextRobot, BlocksEditor::emptyProject(m_world->robotConfig(m_contextRobot)["controller"].toString("EV3"))));
    const bool showRegions = useSharedScene ? shared.regionsVisible : state->regionsVisible;
    { QSignalBlocker regions(m_regions); m_regions->setChecked(showRegions); }
    m_canvas->setShowRegions(showRegions);
    refreshRobots();
    m_robotCombo->setCurrentIndex(m_robotCombo->findData(m_contextRobot));
    m_canvas->setSelectedRobot(m_contextRobot);
    syncWorkspaceLanguage(); syncFieldControls(); refreshPortAliases(); refreshPlatformCommands();
    m_blocks->setActive(VisualProgram::isVisual(m_kind) && m_contextRobot >= 0);
    m_dirty = state->dirty || (useSharedScene && shared.dirty);
    m_folderWorkspace->projects.remove(key);
    activateIdentity(m_folderWorkspace, key, m_projectDir, m_entry);
    setWindowTitle(state->title);
    m_codeWorkspace->setCurrentWidget(state->robotBlocks ? static_cast<QWidget *>(m_blocks) : m_textCodePage);
    m_stack->setCurrentIndex(1); m_workspace->setCurrentIndex(state->workspacePage);
    refreshFiles(); updateWorkspaceVisibility();
    return true;
}

bool MainWindow::switchWorkspaceProject(const QString &path) {
    if (!m_folderWorkspace) m_folderWorkspace = std::make_shared<FolderWorkspaceState>();
    const auto full = path.startsWith(":field:") ? path : canonical(path);
    if (!m_folderWorkspace->projects.contains(full) &&
        (!QFileInfo(full).isFile() || (!projectFile(full) && !programFile(full)))) return false;
    const auto active = workspaceKey(m_folderWorkspace, m_projectPath, m_entry, m_projectDir, m_standaloneProgram);
    if (m_stack->currentIndex() != 0 && active == full) {
        showCodePage(VisualProgram::isVisual(m_kind) && !m_folderProject && m_standaloneProgram.isEmpty() &&
                     !m_blockProgramFiles.contains(m_contextRobot));
        return true;
    }
    if (m_folderWorkspace->switching) return false;
    QScopedValueRollback<bool> switching(m_folderWorkspace->switching, true);
    if (!captureWorkspaceProject()) return false;
    const auto previous = m_folderWorkspace->activePath;
    if (restoreWorkspaceProject(full)) return true;
    const auto previousRoot = m_projectDir;
    bool success = false;
    if (projectFile(full)) {
        openProject(full);
        success = m_projectPath == full || m_projectDir != previousRoot;
    } else {
        success = openStandaloneProgram(full);
    }
    if (!success) { restoreWorkspaceProject(previous); return false; }
    activateIdentity(m_folderWorkspace, full, m_projectDir, m_entry);
    refreshFiles();
    return true;
}

void MainWindow::workspaceProjectClosed() {
    if (m_folderWorkspace) { m_folderWorkspace->activePath.clear(); m_folderWorkspace->activeRoot.clear(); m_folderWorkspace->activeEntry.clear(); }
}

void MainWindow::deleteRecentProject(const QString &path) {
    const auto full = QFileInfo(path).absoluteFilePath();
    const auto target = canonical(full);
    const auto folder = dedicatedProjectFolder(full);
    const auto sameFile = [&target](const QString &candidate) {
        return !candidate.isEmpty() && canonical(candidate).compare(target, PathCaseSensitivity) == 0;
    };
    const auto affected = [&folder, &target](const QString &candidate) {
        if (candidate.isEmpty()) return false;
        const auto resolved = canonical(candidate);
        return resolved.compare(target, PathCaseSensitivity) == 0 ||
               (!folder.isEmpty() && resolved.startsWith(folder + '/', PathCaseSensitivity));
    };
    const auto canMoveToTrash = [&] {
        const QFileInfo file(full);
        if (!full.endsWith(".robomost", Qt::CaseInsensitive) || !file.isFile() || file.isSymLink() ||
            !sameFile(full) || dedicatedProjectFolder(full) != folder) {
            QMessageBox::information(this, studio::Localization::text("Удаление проекта"), studio::Localization::text("Выбранный файл проекта недоступен."));
            return false;
        }
        if (affected(m_projectPath) || affected(m_standaloneProgram) || affected(m_entry) ||
            (m_folderWorkspace && affected(m_folderWorkspace->activePath))) {
            QMessageBox::information(this, studio::Localization::text("Удаление проекта"), studio::Localization::text("Закрой проект перед удалением."));
            return false;
        }
        if (m_folderWorkspace && std::any_of(m_folderWorkspace->projects.keyBegin(), m_folderWorkspace->projects.keyEnd(), affected)) {
            QMessageBox::information(this, studio::Localization::text("Удаление проекта"),
                studio::Localization::text("Выбери проект в «Файлы проекта → Открытые проекты и программы» и закрой его."));
            return false;
        }
        for (int i = 0; i < m_editors->count(); ++i) {
            if (affected(m_editors->widget(i)->property("path").toString())) {
                QMessageBox::information(this, studio::Localization::text("Удаление проекта"), studio::Localization::text("Закрой открытые файлы проекта перед удалением."));
                return false;
            }
        }
        return true;
    };
    if (!canMoveToTrash()) return;

    QMessageBox confirm(QMessageBox::Question, "Удаление проекта", {}, QMessageBox::NoButton, this);
    confirm.setObjectName("deleteRecentProjectConfirm");
    confirm.setTextFormat(Qt::PlainText);
    const auto trashPath = folder.isEmpty() ? full : folder;
    const auto question = folder.isEmpty() ? QStringLiteral("Переместить файл проекта в корзину?\n\n%1") :
        QStringLiteral("Переместить папку проекта со всеми её файлами в корзину?\n\n%1");
    confirm.setText(question.arg(QDir::toNativeSeparators(trashPath)));
    auto *trash = confirm.addButton(studio::Localization::text("В корзину"), QMessageBox::DestructiveRole);
    auto *cancel = confirm.addButton(QMessageBox::Cancel);
    cancel->setText(studio::Localization::text("Отмена"));
    confirm.setDefaultButton(cancel);
    confirm.setEscapeButton(cancel);
    confirm.exec();
    if (confirm.clickedButton() != trash || !canMoveToTrash()) return;

    QSettings settings;
    auto recent = settings.value("projects/recent").toStringList();
    recent.erase(std::remove_if(recent.begin(), recent.end(), sameFile), recent.end());
    auto controllers = settings.value("projects/recentControllers").toMap();
    for (auto it = controllers.begin(); it != controllers.end();) {
        if (sameFile(it.key())) it = controllers.erase(it);
        else ++it;
    }
    QFile file(trashPath);
    if (!file.moveToTrash()) {
        QMessageBox::warning(this, studio::Localization::text("Удаление проекта"), studio::Localization::text("Не удалось переместить проект в корзину. %1").arg(file.errorString()));
        return;
    }
    settings.setValue("projects/recent", recent);
    settings.setValue("projects/recentControllers", controllers);
    refreshWelcome();
    refreshFiles();
}

bool MainWindow::restoreSharedEditorForRobot(int robotId) {
    if (m_folderProject || !m_standaloneProgram.isEmpty() || !m_folderWorkspace || m_folderWorkspace->switching) return false;
    for (auto it = m_folderWorkspace->projects.cbegin(); it != m_folderWorkspace->projects.cend(); ++it) {
        const auto &state = it.value();
        if (!state->independent() && state->activeRobot == robotId && state->kind == m_programKinds.value(robotId) &&
            (VisualProgram::isVisual(state->kind) || state->entry == m_programs.value(robotId)))
            return switchWorkspaceProject(it.key());
    }
    return false;
}

CodeEditor *MainWindow::takeSharedEditor(const QString &path) {
    if (m_folderProject || !m_standaloneProgram.isEmpty() || !m_folderWorkspace) return nullptr;
    const auto key = canonical(path);
    for (const auto &state : m_folderWorkspace->projects) {
        if (state->independent()) continue;
        for (int i = 0; i < state->editors.size(); ++i) {
            auto *editor = qobject_cast<CodeEditor *>(state->editors[i].data());
            if (!editor || editor->property("controller3D").isValid() || canonical(editor->property("path").toString()) != key) continue;
            state->editors.removeAt(i); state->tabTitles.removeAt(i);
            if (state->currentEditor >= i) state->currentEditor = std::max(0, state->currentEditor - 1);
            return editor;
        }
    }
    return nullptr;
}

bool MainWindow::maybeSaveWorkspace() {
    bool inactiveModified = false;
    if (m_folderWorkspace)
        for (const auto &state : m_folderWorkspace->projects) inactiveModified |= state->modified();
    if (!inactiveModified) return maybeSave();
    QMessageBox box(QMessageBox::Question, "Несохранённая работа",
                    "Сохранить изменения открытых проектов и программ перед выходом?",
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Save)->setText(studio::Localization::text("Сохранить все"));
    box.button(QMessageBox::Discard)->setText(studio::Localization::text("Не сохранять"));
    box.button(QMessageBox::Cancel)->setText(studio::Localization::text("Отмена"));
    box.setDefaultButton(QMessageBox::Save);
    const auto answer = static_cast<QMessageBox::StandardButton>(box.exec());
    if (answer == QMessageBox::Cancel) return false;
    if (answer == QMessageBox::Discard) return true;
    const bool wasHome = m_stack->currentIndex() == 0;
    const bool hadActive = !wasHome && !currentKey(m_projectPath, m_entry, m_projectDir, m_standaloneProgram).isEmpty();
    if (!captureWorkspaceProject()) return false;
    auto original = m_folderWorkspace->activePath;
    const auto keys = m_folderWorkspace->projects.keys();
    bool saved = true;
    QScopedValueRollback<bool> switching(m_folderWorkspace->switching, true);
    for (const auto &key : keys) {
        if (!restoreWorkspaceProject(key)) { saved = false; break; }
        auto modified = [this] {
            if (m_dirty) return true;
            for (int index = 0; index < m_editors->count(); ++index)
                if (editorModified(m_editors->widget(index))) return true;
            return false;
        };
        if (modified()) {
            if (m_dirty && m_projectPath.isEmpty() && !m_standaloneProgram.isEmpty()) saveProjectAs();
            else saveProject();
        }
        const bool stillModified = modified();
        const auto updated = workspaceKey(m_folderWorkspace, m_projectPath, m_entry, m_projectDir, m_standaloneProgram);
        if (key == original) original = updated;
        if (!captureWorkspaceProject()) { saved = false; break; }
        if (stillModified) { saved = false; break; }
    }
    if (hadActive) restoreWorkspaceProject(original);
    else {
        // Every live editor was captured above. Restore the original empty/home
        // view without prompting again; unsaved inactive projects stay cached.
        m_stack->setCurrentIndex(0);
        closeProjectToHome();
        if (!wasHome && !m_folderWorkspace->directory.isEmpty()) setWorkspaceFolder(m_folderWorkspace->directory);
    }
    return saved;
}

void MainWindow::refreshFiles() {
    if (!m_files) return;
    QSet<QString> expanded;
    for (QTreeWidgetItemIterator it(m_files); *it; ++it)
        if ((*it)->isExpanded() && (*it)->data(0, ItemKindRole) == "folder") expanded.insert((*it)->data(0, Qt::UserRole).toString());
    QSignalBlocker treeSignals(m_files);
    m_files->clear();
    const auto primary = m_projectPath.isEmpty() ? (m_standaloneProgram.isEmpty() ? m_entry : m_standaloneProgram) : m_projectPath;
    auto *root = new QTreeWidgetItem(m_files, {primary.isEmpty() ? studio::Localization::text("Полигон") : QFileInfo(primary).completeBaseName()});
    root->setToolTip(0, m_projectPath);
    for (const auto &path : m_sourceFiles) {
        auto *item = new QTreeWidgetItem(root, {QFileInfo(path).fileName()});
        item->setData(0, Qt::UserRole, path); item->setData(0, ItemKindRole, "source");
        item->setToolTip(0, path);
    }
    if (!m_assetFiles.isEmpty()) {
        auto *resources = new QTreeWidgetItem(root, {studio::Localization::text("Ресурсы")});
        for (const auto &asset : m_assetFiles) {
            const auto full = QDir(m_projectDir).absoluteFilePath(asset), relative = QDir(m_projectDir).relativeFilePath(full);
            auto *item = new QTreeWidgetItem(resources, {ProjectResources::safeRelativePath(relative) ? relative : QFileInfo(full).fileName()});
            item->setToolTip(0, full);
        }
        resources->setExpanded(true);
    }
    if (!waterWorkspaceActive()) {
        auto *view = new QTreeWidgetItem(root, {studio::Localization::text("2D-модель")});
        view->setData(0, ItemKindRole, "view2d");
    }
    if (m_folderProject || !m_standaloneProgram.isEmpty()) {
        auto *view3D = new QTreeWidgetItem(root, {studio::Localization::text("3D-модель")});
        view3D->setData(0, ItemKindRole, "view3d");
        const auto simulation3D = InstalledComponents::for3DSection(waterWorkspaceActive());
        if (!InstalledComponents::available(simulation3D)) {
            view3D->setDisabled(true);
            view3D->setToolTip(0, InstalledComponents::unavailableReason(simulation3D));
        }
    }
    root->setExpanded(true);
    if (!m_folderProject && m_standaloneProgram.isEmpty() && has3DPrograms()) {
        auto *programs = new QTreeWidgetItem(m_files, {studio::Localization::text("Программы 3D-модели")});
        for (int index = 0; index < m_editors->count(); ++index) {
            auto *tab = m_editors->widget(index);
            if (!tab->property("controller3D").isValid()) continue;
            const auto path = tab->property("path").toString();
            auto *item = new QTreeWidgetItem(programs, {QFileInfo(path).fileName()});
            item->setData(0, Qt::UserRole, path);
            item->setData(0, ItemKindRole, "source3d");
            item->setToolTip(0, path);
        }
        programs->setExpanded(true);
    }
    if (!m_folderWorkspace) return;
    const auto active = workspaceKey(m_folderWorkspace, m_projectPath, m_entry, m_projectDir, m_standaloneProgram);
    if (!active.isEmpty()) activateIdentity(m_folderWorkspace, active, m_projectDir, m_entry);
    if (!m_folderWorkspace->projects.isEmpty()) {
        auto *opened = new QTreeWidgetItem(m_files, {studio::Localization::text("Открытые проекты и программы")});
        for (auto it = m_folderWorkspace->projects.cbegin(); it != m_folderWorkspace->projects.cend(); ++it) {
            const auto state = it.value();
            auto *item = new QTreeWidgetItem(opened, {(it.key().startsWith(":field:") ? studio::Localization::text("Полигон без файла") : QFileInfo(it.key()).fileName()) + (state->modified() ? " *" : "")});
            item->setData(0, Qt::UserRole, it.key()); item->setData(0, ItemKindRole, "project"); item->setToolTip(0, it.key());
        }
        opened->setExpanded(true);
    }
    if (m_folderWorkspace->directory.isEmpty()) return;
    auto *folder = new QTreeWidgetItem(m_files, {studio::Localization::text("Рабочая папка · ") + QFileInfo(m_folderWorkspace->directory).fileName()});
    folder->setData(0, Qt::UserRole, m_folderWorkspace->directory); folder->setData(0, ItemKindRole, "folder");
    folder->setToolTip(0, m_folderWorkspace->directory); folder->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
    populateWorkspaceFolder(folder); folder->setExpanded(true);
    std::function<void(QTreeWidgetItem *)> restoreFolders = [&](QTreeWidgetItem *parent) {
        for (int i = 0; i < parent->childCount(); ++i) {
            auto *child = parent->child(i);
            if (child->data(0, ItemKindRole) == "folder" && expanded.contains(child->data(0, Qt::UserRole).toString())) {
                populateWorkspaceFolder(child); child->setExpanded(true); restoreFolders(child);
            }
        }
    };
    restoreFolders(folder);
}

} // namespace studio
