// Exercise the real explorer and MainWindow state, including unsaved buffers.
#include <QtWidgets>
#include <QtNetwork>
#include <memory>
#define private public
#include "app/MainWindow.h"
#undef private
#include "app/ProjectBundle.h"
#include "app/Simulation3DPage.h"
#include "blocks/BlocksEditor.h"
#include "editor/CodeEditor.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
void write(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "Fixture writes completely");
}
QByteArray read(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Fixture can be read");
    return file.readAll();
}
template<class F> bool until(F condition, int milliseconds = 10000) {
    QElapsedTimer time; time.start();
    while (!condition() && time.elapsed() < milliseconds) {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
    return condition();
}
QTreeWidgetItem *findPath(QTreeWidget *tree, const QString &path) {
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == path) return *it;
    return nullptr;
}
void click(QTreeWidget *tree, QTreeWidgetItem *item) {
    check(item != nullptr, "Explorer node exists for activation");
    tree->scrollToItem(item);
    QApplication::processEvents();
    const auto point = tree->visualItemRect(item).center();
    QMouseEvent down(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent up(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(tree->viewport(), &down);
    QApplication::sendEvent(tree->viewport(), &up);
}
QString fixture(const QString &folder, const QString &name, bool python) {
    const auto directory = QDir(folder).filePath(name + "-source");
    const auto file = python ? QString("robot.py") : QString("robot.cpp");
    write(QDir(directory).filePath(file), python ? QByteArray("import rcu\n\nvalue = 12\n") : QByteArray("#include \"ev3.h\"\n\nint main(){ return 0; }\n"));
    auto scene = studio::World::defaultScene("empty");
    if (python) scene["robots"] = QJsonArray{studio::ZMRobotData::defaults("E6")};
    const QJsonObject manifest{{"format", "ev3-studio-project"}, {"version", 2}, {"activeRobot", 0},
        {"language", python ? "python" : "cpp"}, {"entry", file}, {"files", QJsonArray{file}},
        {"programs", QJsonArray{QJsonObject{{"robot", 0}, {"kind", python ? "python" : "cpp"}, {"file", file}}}}, {"scene", scene}};
    const auto path = QDir(folder).filePath(name + ".robomost");
    QString error;
    check(studio::ProjectBundle::save(path, manifest, directory, {file}, &error), qPrintable(error));
    return path;
}
}

int main(int argc, char **argv) {
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    const auto config = temporary.filePath("config"), documents = temporary.filePath("Documents");
    QDir().mkpath(config); QDir().mkpath(documents);
    qputenv("XDG_CONFIG_HOME", config.toUtf8());
    qputenv("XDG_CACHE_HOME", temporary.filePath("cache").toUtf8());
    qputenv("XDG_DATA_HOME", temporary.filePath("data").toUtf8());
    write(QDir(config).filePath("user-dirs.dirs"), "XDG_DOCUMENTS_DIR=\"" + documents.toUtf8() + "\"\n");
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("Workspace");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config);
    const auto folder = temporary.filePath("projects"), nested = QDir(folder).filePath("Nested");
    QDir().mkpath(nested);
    const auto projectA = fixture(folder, "EV3 Project", false);
    const auto projectB = fixture(nested, "ZMROBO Project", true);
    write(QDir(folder).filePath(".git/hidden.cpp"), "// ignored\n");
    write(QDir(folder).filePath("build-output/ignored.py"), "# ignored\n");
    QFile::link(nested, QDir(folder).filePath("directory-link"));
    const auto aBytes = read(projectA), bBytes = read(projectB);
    QMessageBox::StandardButton answer = QMessageBox::NoButton;
    bool expectedWarning = false, sawWarning = false;
    QString expectedSavePath;
    bool cancelFileDialog = false;
    int unexpected = 0;
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, &app, [&] {
        if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
            if (cancelFileDialog) {
                cancelFileDialog = false; dialog->reject();
            } else if (!expectedSavePath.isEmpty()) {
                dialog->setOption(QFileDialog::DontUseNativeDialog, true);
                dialog->setDirectory(QFileInfo(expectedSavePath).absolutePath());
                dialog->selectFile(QFileInfo(expectedSavePath).fileName());
                expectedSavePath.clear();
                QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
            }
        }
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (expectedWarning && QStringList{"Открытие проекта", "Открытие", "Открыть проект"}.contains(box->windowTitle())) {
                sawWarning = true; expectedWarning = false; box->accept();
            } else if (answer != QMessageBox::NoButton && (box->windowTitle() == "Несохранённые проекты" || box->windowTitle() == "Несохранённая работа")) {
                const auto chosen = answer; answer = QMessageBox::NoButton; box->done(chosen);
            } else {
                ++unexpected; std::cerr << "Unexpected dialog: " << box->windowTitle().toStdString() << ": " << box->text().toStdString() << '\n';
                box->done(QMessageBox::Cancel);
            }
        }
    });
    dialogs.start(10);
    try {
        studio::MainWindow window;
        window.resize(1400, 900); window.show(); QApplication::processEvents();
        check(window.setWorkspaceFolder(folder), "A valid folder is accepted");
        check(QSettings().value("workspace/folder").toString() == QFileInfo(folder).canonicalFilePath(), "Folder selection is persisted");
        auto *showFiles = window.findChild<QAction *>("showProjectFiles");
        check(showFiles && !window.m_files->isVisible(), "The explorer waits for its Project menu command");
        showFiles->trigger();
        check(window.m_files->isVisible(), "The Project menu opens the folder explorer");
        auto *folderNode = findPath(window.m_files, folder);
        auto *nestedNode = findPath(window.m_files, nested);
        check(folderNode && nestedNode && nestedNode->childCount() == 0, "Subdirectories are listed without eager recursive scans");
        check(!findPath(window.m_files, QDir(folder).filePath(".git")) && !findPath(window.m_files, QDir(folder).filePath("build-output")) &&
              !findPath(window.m_files, QDir(folder).filePath("directory-link")), "Ignored and symlink folders are not traversed");
        nestedNode->setExpanded(true); QApplication::processEvents();
        check(findPath(window.m_files, projectB) != nullptr, "Expanding a directory lazily discovers its project");
        click(window.m_files, findPath(window.m_files, projectA));
        check(until([&] { return window.m_projectPath == projectA && window.editor(); }), "Single click opens the EV3 project");
        check(!window.m_files->isVisible(), "Opening the selected project closes the explorer");
        check(window.activeLanguage() == "cpp", "EV3 project restores its own language");
        QPointer<studio::CodeEditor> editorA = window.editor();
        const auto dirA = window.m_projectDir;
        auto cursor = editorA->textCursor(); cursor.movePosition(QTextCursor::End);
        cursor.insertText("\n// unsaved EV3 change\n"); editorA->setTextCursor(cursor);
        cursor.setPosition(3); cursor.setPosition(11, QTextCursor::KeepAnchor); editorA->setTextCursor(cursor);
        const auto textA = editorA->source();
        check(editorA->isModified() && window.m_dirty, "Current EV3 buffer is unsaved before switching");
        window.m_programScopes[0] = dirA;
        window.m_pendingImportedBlocks.insert(7);
        auto sceneA = window.m_world->scene(); auto robots = sceneA["robots"].toArray(); auto robot = robots[0].toObject();
        robot["bodyWidth"] = 213.; robots[0] = robot; sceneA["robots"] = robots; window.m_world->loadScene(sceneA);
        check(window.switchWorkspaceProject(projectB), "A second controller project opens without asking to save the first");
        check(window.activeLanguage() == "python" && window.m_world->robotConfig(window.m_contextRobot)["controller"] == "E6", "ZMROBO editor selects its own participant on the shared field");
        QPointer<studio::CodeEditor> editorB = window.editor();
        check(editorA && editorA != editorB && !editorA->isVisible(), "Inactive project retains its real hidden editor widget");
        auto bCursor = editorB->textCursor(); bCursor.movePosition(QTextCursor::End); bCursor.insertText("\n# unsaved ZM change\n"); editorB->setTextCursor(bCursor);
        const auto textB = editorB->source();
        check(window.switchWorkspaceProject(projectA), "Returning to a cached project succeeds");
        check(window.editor() == editorA && window.m_projectDir == dirA, "Returning reuses the same editor and extracted workspace");
        check(editorA->source() == textA && editorA->isModified(), "Unsaved source text and modified state survive switching");
        check(window.programCompatible(0) && !window.statusBar()->currentMessage().startsWith("Для выбранного контроллера"), "A compatible restored program does not retain a stale incompatibility warning");
        check(editorA->textCursor().anchor() == 3 && editorA->textCursor().position() == 11, "Editor selection/cursor survives switching");
        check(window.m_world->robotConfig(0)["bodyWidth"].toDouble() == 213., "Robot/scene changes survive switching");
        check(window.m_programScopes.value(0) == dirA && window.m_pendingImportedBlocks.contains(7), "Per-actor source scopes and deferred block state survive switching");
        if (const auto screenshotDirectory = QString::fromLocal8Bit(qgetenv("ROBOMOST_UI_SCREENSHOT_DIR")); !screenshotDirectory.isEmpty()) {
            check(QDir().mkpath(screenshotDirectory), "Workspace screenshot directory exists");
            showFiles->trigger();
            QApplication::processEvents();
            check(window.m_projectFilesDialog->grab().save(QDir(screenshotDirectory).filePath("v08-workspace.png")), "Real workspace explorer screenshot saves");
            window.m_projectFilesDialog->hide();
        }
        window.m_pendingImportedBlocks.clear();
        check(read(projectA) == aBytes && read(projectB) == bBytes, "Switching never silently overwrites either project");
        check(window.switchWorkspaceProject(projectB) && window.editor() == editorB && editorB->source() == textB, "Second project also retains its own unsaved buffer");
        answer = QMessageBox::Cancel;
        check(!window.maybeSaveWorkspace() && answer == QMessageBox::NoButton, "Closing the workspace offers cancellation for inactive unsaved projects");
        check(window.editor() == editorB && editorB->source() == textB, "Cancelling exit leaves the active project untouched");
        answer = QMessageBox::Discard;
        check(window.maybeSaveWorkspace() && answer == QMessageBox::NoButton, "Discard-all is an explicit exit choice");
        const auto corrupt = QDir(folder).filePath("Broken.robomost"); write(corrupt, "broken archive");
        expectedWarning = true;
        check(!window.switchWorkspaceProject(corrupt) && sawWarning, "Invalid project load is reported");
        check(window.editor() == editorB && editorB->source() == textB && window.m_projectPath == projectB, "Invalid load rolls back to the exact previous unsaved project");
        QFile::remove(corrupt);
        answer = QMessageBox::Save;
        check(window.maybeSaveWorkspace() && answer == QMessageBox::NoButton, "Save-all persists every dirty cached project");
        check(window.editor() == editorB && !editorB->isModified() && !window.m_dirty, "Save-all restores the original active project in saved state");
        QTemporaryDir reopenedA, reopenedB; QJsonObject loaded; QString error;
        check(studio::ProjectBundle::open(projectA, reopenedA.path(), &loaded, &error), "Saved EV3 archive reopens");
        check(read(QDir(reopenedA.path()).filePath(loaded["entry"].toString())).contains("unsaved EV3 change"), "Save-all wrote the inactive EV3 buffer");
        check(studio::ProjectBundle::open(projectB, reopenedB.path(), &loaded, &error), "Saved ZMROBO archive reopens");
        check(read(QDir(reopenedB.path()).filePath(loaded["entry"].toString())).contains("unsaved ZM change"), "Save-all wrote the active Python buffer");
        window.closeProjectToHome();
        check(window.m_stack->currentIndex() == 0 && !window.m_programScopes.isEmpty() && window.m_programs.size() == 2 && window.m_contextRobot == -1, "Closing the editor returns home while retaining shared actor bindings");
        check(window.setWorkspaceFolder(folder) && window.switchWorkspaceProject(projectA) && window.editor() == editorA, "Other open projects survive closing the active project");
        check(!window.setWorkspaceFolder(temporary.filePath("missing")), "Invalid workspace folder is rejected without replacing the current one");
        {
            studio::MainWindow remembered;
            remembered.show(); QApplication::processEvents();
            check(remembered.m_files->property("workspaceFolderOpen").toBool() && findPath(remembered.m_files, folder) &&
                  remembered.m_stack->currentIndex() == 1 && !remembered.m_files->isVisible(),
                  "A new window remembers the selected folder without opening the explorer");
        }
        const auto rawBlocks = QDir(folder).filePath("original.zmblocks");
        auto blocks = studio::BlocksEditor::emptyProject("E6");
        const auto originalBlockBytes = QJsonDocument(blocks).toJson();
        write(rawBlocks, originalBlockBytes);
        check(window.switchWorkspaceProject(rawBlocks) && window.m_standaloneProgram == rawBlocks && window.m_projectPath.isEmpty(),
              "Original .zmblocks opens as a standalone program in its own workspace");
        QPointer<studio::BlocksEditor> blockEditor = qobject_cast<studio::BlocksEditor *>(window.m_editors->currentWidget());
        check(blockEditor && blockEditor->project().value("controller") == "E6", "The standalone tab uses the E6 block editor");
        auto workspace = blocks.value("workspace").toObject();
        auto xml = workspace["xml"].toString();
        xml.replace(QRegularExpression("x=\"[0-9.]+\""), "x=\"155\"");
        workspace["xml"] = xml; blocks["workspace"] = workspace;
        blockEditor->setProject(blocks);
        blockEditor->setProperty("modified3D", true);
        check(window.switchWorkspaceProject(projectA) && window.switchWorkspaceProject(rawBlocks), "The standalone blocks can be switched away from and back by filename");
        check(blockEditor && window.m_editors->currentWidget() == blockEditor && blockEditor->project() == blocks &&
                  blockEditor->property("modified3D").toBool(), "Switching preserves the block editor and its unsaved workspace");
        const auto savedBlocks = QDir(folder).filePath("saved blocks.zmblocks");
        expectedSavePath = savedBlocks;
        window.findChild<QAction *>("mainSaveAsAction")->trigger();
        check(expectedSavePath.isEmpty() && QJsonDocument::fromJson(read(savedBlocks)).object() == blocks && read(rawBlocks) == originalBlockBytes,
              "Save a copy writes the edited blocks as a separate standalone program");
        blockEditor->setProject(QJsonDocument::fromJson(originalBlockBytes).object());
        blockEditor->setProperty("modified3D", false);
        check(window.switchWorkspaceProject(projectA) && window.switchWorkspaceProject(savedBlocks) && window.m_standaloneProgram == savedBlocks,
              "The saved copy opens under its own filename");
        const auto standalone = QDir(folder).filePath("standalone.py"); write(standalone, "from hub import port\nimport motor\n\nvalue = 5\n");
        check(window.switchWorkspaceProject(standalone) && window.activeLanguage() == "python" &&
                  window.programController(standalone) == "SPIKE" && window.m_world->scene()["robots"].toArray().isEmpty(),
              "A standalone SPIKE source stores its controller without adding a robot to the scene");
        check(window.m_projectPath.isEmpty() && window.m_projectDir == QFileInfo(standalone).absolutePath(), "Standalone source keeps its original folder and receives no temporary manifest identity");
        check(!QSettings().value("projects/recent").toStringList().join('\n').contains("workspace.ev3project"), "Temporary synthesized manifests never leak into recent projects");
        QPointer<studio::CodeEditor> standaloneEditor = window.editor();
        auto standaloneCursor = standaloneEditor->textCursor(); standaloneCursor.movePosition(QTextCursor::End);
        standaloneCursor.insertText("\n# pending standalone source\n"); standaloneEditor->setTextCursor(standaloneCursor);
        const auto standaloneText = standaloneEditor->source();
        check(window.switchWorkspaceProject(projectA), "An unsaved standalone project can remain inactive");
        const auto commonRobots = window.m_world->scene()["robots"];
        answer = QMessageBox::Discard;
        window.closeProjectToHome();
        check(answer == QMessageBox::NoButton && window.m_stack->currentIndex() == 0 && window.m_world->scene()["robots"] == commonRobots,
              "Closing confirms the changed common field and keeps its actors while another editor remains cached");
        answer = QMessageBox::Save; cancelFileDialog = true;
        check(!window.maybeSaveWorkspace() && answer == QMessageBox::NoButton && !cancelFileDialog,
              "Cancelling a Save As during Save-all cancels application exit");
        check(window.m_stack->currentIndex() == 0 && window.windowTitle() == "RoboMost", "Cancelled exit restores the original home view");
        check(window.setWorkspaceFolder(folder) && window.switchWorkspaceProject(standalone) && window.editor() == standaloneEditor && standaloneEditor->source() == standaloneText,
              "The unsaved standalone buffer remains available after cancelled exit from home");
        window.m_dirty = false; if (window.editor()) window.editor()->markSaved();
        {
            studio::MainWindow model;
            model.show();
            const auto python = temporary.filePath("WaterE6.py");
            const auto cpp = temporary.filePath("WaterEV3.cpp");
            write(python, "import rcu\n\n");
            write(cpp, "int main() { return 0; }\n");
            model.m_stack->setCurrentIndex(1);
            const auto scene = model.m_world->scene();
            model.m_simulation3D->openEditorRequested(python, "E6", "robot-1", true);
            auto *source = model.editor();
            auto *dock = model.findChild<QDockWidget *>("commandsDock");
            check(source && source->language() == "python" && dock && dock->windowTitle().contains("ZMROBO · E6"),
                  "A program opened from 3D uses the E6 Python editor and command catalog");
            QStringList e6Sections;
            for (int index = 0; index < model.m_commands->topLevelItemCount(); ++index)
                e6Sections.append(model.m_commands->topLevelItem(index)->text(0));
            check(e6Sections.mid(0, 6) == QStringList{"Избранное", "Контроллер", "Моторы", "Датчики", "Экран", "Сервоприводы"},
                  "The native E6 command groups follow the released ZMROBO extension order");
            auto *ports = model.findChild<QToolButton *>("codeDevicesPortsButton");
            auto *portsMenu = model.findChild<QAction *>("devicesPortsAction");
            check(ports && portsMenu && ports->defaultAction() == portsMenu,
                  "The editor toolbar reuses the menu's devices and ports action");
            check(until([&] { return ports->isVisible() && ports->isEnabled(); }, 1000),
                  "3D Python code exposes the shared ports action in the editor toolbar");
            check(source->property("robot3D").toString() == "robot-1" && source->property("water3D").toBool(),
                  "The editor remembers the actual robot and the water scene for port settings");
            model.open3DProgram(cpp, "EV3");
            check(model.editor()->language() == "cpp" && dock->windowTitle().contains("LEGO · EV3"),
                  "An adjacent EV3 editor uses its own catalog");
            check(until([&] { return ports->isVisible() && ports->isEnabled(); }, 1000), "3D C++ code also displays the ports action");
            model.m_editors->setCurrentWidget(source);
            check(dock->windowTitle().contains("ZMROBO · E6"), "Selecting the E6 tab switches the catalog back");
            QTreeWidgetItem *motor = nullptr;
            for (QTreeWidgetItemIterator it(model.m_commands); *it; ++it)
                if ((*it)->data(0, Qt::UserRole).toString() == "zm:motor.SetMotor") { motor = *it; break; }
            check(motor, "The E6 catalog has a motor command");
            source->moveCursor(QTextCursor::End);
            model.m_commands->itemDoubleClicked(motor, 0);
            check(source->source().contains("import motor\n") && source->source().contains("motor.SetMotor(") &&
                !source->source().contains("SetMotorSpeed"),
                "Inserting an E6 command writes Python and imports the required module");
            source->undo();
            check(source->source() == "import rcu\n\n", "Undo removes the snippet and its automatically added import together");
            source->redo();
            model.findChild<QAction *>("mainSaveAction")->trigger();
            check(read(python).contains("motor.SetMotor(") && !source->isModified(),
                  "Save writes the bound program file directly");
            QTreeWidgetItem *loop = nullptr, *branch = nullptr;
            for (QTreeWidgetItemIterator it(model.m_commands); *it; ++it) {
                const auto id = (*it)->data(0, Qt::UserRole).toString();
                if (id == "zm:control.for") loop = *it;
                if (id == "zm:control.ifelse") branch = *it;
            }
            check(loop && branch, "The E6 catalog has Python control templates");
            if (loop && branch) {
                const auto insert = [&](const QString &initial, QTreeWidgetItem *item) {
                    source->setSource(initial);
                    source->moveCursor(QTextCursor::End);
                    model.m_commands->itemDoubleClicked(item, 0);
                    return source->source();
                };
                check(insert("", loop) == "for count in range(10):\n    pass",
                      "The top-level for template indents its body with four spaces");
                check(insert("if True:\n    while True:\n        ", loop) ==
                          "if True:\n    while True:\n        for count in range(10):\n            pass",
                      "The for template preserves the current indentation at two nesting levels");
                check(insert("if True:\n    ", branch) == "if True:\n    if condition:\n        pass\n    else:\n        pass",
                      "The if/else template aligns both branches at the current indentation");
                check(insert("while True:\n\t", loop) == "while True:\n\tfor count in range(10):\n\t\tpass",
                      "The for template uses tabs inside an existing tab-indented suite");
                source->setSource(read(python));
                source->markSaved();
            }
            const auto cameraProgram = temporary.filePath("CameraE7.py");
            write(cameraProgram, "import rcu\n");
            model.open3DProgram(cameraProgram, "E7");
            QTreeWidgetItem *camera1743 = nullptr, *camera1756 = nullptr;
            for (int index = 0; index < model.m_commands->topLevelItemCount(); ++index) {
                auto *item = model.m_commands->topLevelItem(index);
                if (item->text(0) == "Камера BE-1743") camera1743 = item;
                if (item->text(0) == "Камера BE-1756") camera1756 = item;
            }
            check(camera1743 && camera1743->childCount() == 5 && camera1756 && camera1756->childCount() == 6,
                  "The E7 tree shows both complete camera command sets at its top level");
            check(model.m_commands->indexOfTopLevelItem(camera1743) + 1 == model.m_commands->indexOfTopLevelItem(camera1756),
                  "The two camera groups are adjacent");
            check(camera1743->child(0)->data(0, Qt::UserRole).toString() == "zm:ai.SetAICamData" &&
                      camera1756->child(0)->data(0, Qt::UserRole).toString() == "zm:aicam.SetAICamCmd",
                  "Each camera presents its corresponding Python API");
            model.m_workspace->setCurrentWidget(model.m_simulation3D);
            check(model.m_workspace->currentWidget() == model.m_simulation3D && model.m_world->scene() == scene,
                  "Returning from the editor keeps the live 3D page and leaves the 2D project alone");
            check(until([&] { return !ports->isVisible(); }, 1000), "The programming toolbar button does not occupy space in the 3D scene");
        }
        check(unexpected == 0, "Switching projects never displays unwanted save/load dialogs");
        std::cout << checks << " workspace checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Workspace failure after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
