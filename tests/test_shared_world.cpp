// One field survives editor/project changes; its participants remain portable.
#include <QtWidgets>
#include <QtNetwork>
#define private public
#include "app/MainWindow.h"
#undef private
#include "app/ProjectBundle.h"
#include "app/PythonRunner.h"
#include "app/ControllerProfile.h"
#include "app/Simulation3DPage.h"
#include "blocks/BlocksEditor.h"
#include "editor/CodeEditor.h"
#include "sim/World.h"
#include "sim/Canvas.h"
#include "sim/ZMRobotData.h"
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool value, const char *message) { ++checks; if (!value) throw std::runtime_error(message); }
void write(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath()); QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "Fixture writes completely");
}
QByteArray read(const QString &path) { QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray(); }
template<class F> bool until(F condition, int milliseconds = 15000) {
    QElapsedTimer clock; clock.start();
    while (!condition() && clock.elapsed() < milliseconds) { QApplication::processEvents(QEventLoop::AllEvents, 20); QThread::msleep(2); }
    return condition();
}
int actor(studio::MainWindow &window, const QString &controller) {
    for (const auto &value : window.m_world->scene()["robots"].toArray())
        if (value.toObject()["controller"].toString("EV3") == controller) return value.toObject()["id"].toInt();
    return -1;
}
QString fixture(const QString &root, const QString &controller) {
    const auto folder = QDir(root).filePath(controller + "-source");
    const bool python = controller == "E6" || controller == "SPIKE";
    const auto name = python ? "main.py" : controller == "NXT" ? "main.nxc" : "main.cpp";
    QByteArray source;
    QStringList files{name}, assets;
    if (controller == "EV3") {
        source = "#include \"common.h\"\nint main(){Print(\"EV3-shared:\"+std::to_string(SharedFixtureValue())+\":\"+ReadTextFile(\"data.txt\"));Wait(20);return 0;}\n";
        write(QDir(folder).filePath("common.h"), "int SharedFixtureValue();\n");
        write(QDir(folder).filePath("common.cpp"), "#include \"common.h\"\nint SharedFixtureValue(){return 111;}\n");
        files.append("common.cpp"); write(QDir(folder).filePath("data.txt"), "111"); assets.append("data.txt");
    } else if (controller == "E6") {
        source = "import rcu\nimport settings\nprint('ZM-shared:'+settings.STAMP+':'+open('data.txt').read())\nrcu.SetWaitForTime(.03)\n";
        write(QDir(folder).filePath("settings.py"), "STAMP='local-helper'\n");
        write(QDir(folder).filePath("data.txt"), "222"); assets.append("data.txt");
    } else if (controller == "NXT") {
        source = "task main(){TextOut(0,LCD_LINE1,\"shared-NXT\");Wait(20);Off(OUT_BC);}\n";
    } else {
        source = "import runloop\nasync def main():\n    print('SPIKE-shared')\n    await runloop.sleep_ms(30)\nrunloop.run(main())\n";
    }
    write(QDir(folder).filePath(name), source);
    auto scene = studio::World::defaultScene("empty"); scene["width"] = 6000; scene["height"] = 3000;
    scene["description"] = controller + " seed field";
    scene["items"] = QJsonArray{QJsonObject{{"type", "line"}, {"x", 100}, {"y", 100}, {"x2", 1000}, {"y2", 100}, {"width", 18}, {"color", "#111111"}}};
    auto robot = scene["robots"].toArray().first().toObject();
    if (controller == "E6") robot = studio::ZMRobotData::defaults("E6");
    else { robot["controller"] = controller; robot["sensors"] = QJsonArray{};
        if (controller == "NXT" || controller == "SPIKE") { robot.remove("motorDevices"); robot.remove("motorTypes"); } }
    robot["id"] = 0; robot["name"] = controller + " participant"; robot["x"] = 500; robot["y"] = 500;
    scene["robots"] = QJsonArray{robot};
    const auto kind = python ? "python" : controller == "NXT" ? "nxc" : "cpp";
    QJsonObject manifest{{"format", "ev3-studio-project"}, {"version", 2}, {"activeRobot", 0},
        {"entry", name}, {"language", kind}, {"files", QJsonArray::fromStringList(files)}, {"assets", QJsonArray::fromStringList(assets)},
        {"scene", scene}, {"programs", QJsonArray{QJsonObject{{"robot", 0}, {"file", name}, {"kind", kind}}}}};
    const auto bundle = QDir(root).filePath(controller + ".robomost"); QString error;
    check(studio::ProjectBundle::save(bundle, manifest, folder, files + assets + (controller == "EV3" ? QStringList{"common.h"} : controller == "E6" ? QStringList{"settings.py"} : QStringList{}), &error), qPrintable(error));
    return bundle;
}
}

int main(int argc, char **argv) {
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv); QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostTests"); QCoreApplication::setApplicationName("SharedWorld");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    int dialogs = 0; bool expectConflict = false, sawConflict = false;
    QTimer guard; guard.setInterval(20);
    QObject::connect(&guard, &QTimer::timeout, &app, [&] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (expectConflict && box->text().contains("несовпадающие изменения")) { sawConflict = true; expectConflict = false; }
            else { ++dialogs; std::cerr << box->text().toStdString() << '\n'; }
            box->done(QMessageBox::Cancel);
        }
    }); guard.start();
    try {
        const auto root = temporary.filePath("projects"); QDir().mkpath(root);
        const auto ev3 = fixture(root, "EV3"), zm = fixture(root, "E6"), nxt = fixture(root, "NXT"), spike = fixture(root, "SPIKE");
        auto spikeController = studio::World::defaultScene("empty")["robots"].toArray().first().toObject(); spikeController["controller"] = "SPIKE";
        check(!studio::ControllerProfile::pythonCompatible(spikeController, "import rcu\n"), "SPIKE refuses explicit ZMROBO Python imports");
        check(!studio::ControllerProfile::pythonCompatible(studio::ZMRobotData::defaults("E6"), "from hub import port\n"), "ZMROBO refuses explicit SPIKE Python imports");
        check(studio::ControllerProfile::pythonCompatible(spikeController, "# import rcu\ntext='import rcu'\nvalue=1\n"), "Comments, strings and plain Python do not cause a foreign-controller warning");
        studio::MainWindow window; window.show(); QApplication::processEvents();
        check(window.m_world->scene()["robots"].toArray().isEmpty(), "Welcome has no phantom EV3 participant");
        auto *memory = window.findChild<QWidget *>("robotMemoryGrid");
        check(memory && window.m_robotPanel->indexOf(memory) >= 0, "The 2D inspector contains the memory page");
        const auto cellsVisible = [&] {
            return window.m_robotPanel->isTabVisible(window.m_robotPanel->indexOf(memory));
        };
        check(!cellsVisible(), "Memory is hidden when no robot is selected");
        check(window.setWorkspaceFolder(root) && window.switchWorkspaceProject(ev3), "First editor project opens");
        check(!cellsVisible(), "The EV3 inspector omits the cells tab");
        const auto seed = window.m_world->scene(); const int ev3Id = actor(window, "EV3");
        check(ev3Id >= 0 && seed["robots"].toArray().size() == 1, "First project seeds one shared robot");
        QPointer<studio::CodeEditor> editorA = window.editor();
        editorA->appendPlainText("// unsaved EV3 shared edit");
        auto cursor = editorA->textCursor(); cursor.setPosition(5); editorA->setTextCursor(cursor);
        auto changed = seed; auto items = changed["items"].toArray();
        items.append(QJsonObject{{"type", "ball"}, {"x", 3000}, {"y", 1500}, {"radius", 20}}); changed["items"] = items;
        check(window.m_world->loadScene(changed), "Shared field can be edited"); window.m_dirty = true;
        check(window.switchWorkspaceProject(zm), "Different controller editor opens");
        const int zmId = actor(window, "E6");
        check(zmId >= 0 && zmId != ev3Id && window.m_contextRobot == zmId, "Incoming actor receives its own global identity");
        check(cellsVisible() && window.m_robotPanel->tabText(window.m_robotPanel->indexOf(memory)) == "Ячейки",
              "The imported ZMROBO selection shows the cells tab");
        check(window.m_world->scene().value("items").toArray() == items && window.m_world->scene()["description"] == seed["description"], "Opening another project retains current field geometry");
        QPointer<studio::CodeEditor> editorB = window.editor(); editorB->appendPlainText("print('ZM-unsaved-shared')");
        check(window.switchWorkspaceProject(ev3) && window.editor() == editorA, "Returning restores the exact editor widget");
        check(!cellsVisible(), "Returning to the EV3 hides the cells tab");
        check(editorA->source().contains("unsaved EV3 shared edit") && editorA->textCursor().position() == 5, "Unsaved buffer and cursor survive shared switching");
        check(window.m_world->scene()["robots"].toArray().size() == 2 && window.m_programs.size() == 2, "Switching back does not remove or duplicate participants");
        check(window.switchWorkspaceProject(zm) && window.editor() == editorB, "Python buffer also survives switching");
        const auto visibleA = window.m_programs.value(ev3Id);
        const auto replacement = temporary.filePath("replacement.cpp"); write(replacement, "int main(){Print(\"WRONG-hidden-program\");return 0;}\n");
        window.m_programs[ev3Id] = replacement; window.m_programScopes[ev3Id] = QFileInfo(replacement).absolutePath();
        window.captureSharedScene();
        check(window.switchWorkspaceProject(ev3) && window.editor() == editorA && window.m_entry == visibleA && window.m_programs.value(ev3Id) == visibleA,
              "Restoring cached editor A explicitly rebinds its actor instead of executing hidden reassignment B");
        check(window.switchWorkspaceProject(nxt) && window.switchWorkspaceProject(spike), "NXT and SPIKE join the same field");
        check(window.m_world->scene()["robots"].toArray().size() == 4 && window.m_programs.size() == 4, "All four families share one scene and program registry");
        check(window.m_world->scene().value("items").toArray() == items, "Every editor retains the edited common field");
        check(window.switchWorkspaceProject(ev3), "EV3 editor remains addressable");
        bool namedSource = false; QTimer nameFile; nameFile.setInterval(10);
        QObject::connect(&nameFile, &QTimer::timeout, &window, [&] {
            if (auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                dialog->setTextValue("extra.cpp"); namedSource = true; dialog->accept();
            }
        });
        nameFile.start(); window.addSource(); nameFile.stop();
        const auto extra = QDir(window.m_programScopes.value(ev3Id)).filePath("extra.cpp");
        check(namedSource && QFileInfo::exists(extra) && window.helperSources(ev3Id).contains(extra), "Add C++ file creates a helper inside the selected actor root");
        window.editor()->setSource("int ExtraShared(){return 0;}\n"); window.editor()->document()->setModified(true);
        auto withHelper = editorA->source(); withHelper.prepend("int ExtraShared();\n");
        withHelper.replace("std::to_string(SharedFixtureValue())", "std::to_string(SharedFixtureValue()+ExtraShared())");
        editorA->setSource(withHelper); editorA->document()->setModified(true); window.openSource(window.m_programs.value(ev3Id));
        window.open2D();
        check(window.m_world->scene()["robots"].toArray().size() == 4, "Opening 2D preserves all participants");
        const auto resource = temporary.filePath("extra-shared.txt"); write(resource, "actor-specific-resource");
        bool selectedResource = false; QTimer choose; choose.setInterval(10);
        QObject::connect(&choose, &QTimer::timeout, &window, [&] {
            if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                dialog->selectFile(resource); selectedResource = true; QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
            }
        });
        {
            QSignalBlocker blocked(window.m_robotCombo); const int previous = window.m_robotCombo->currentIndex();
            window.m_robotCombo->setCurrentIndex(window.m_robotCombo->findData(zmId));
            window.updateMonitor();
            check(cellsVisible(), "The 2D monitor shows cells for a selection changed without a widget signal");
            choose.start(); window.addAssets(); choose.stop();
            const auto scopedResource = QDir(window.m_programScopes.value(zmId)).filePath("assets/extra-shared.txt");
            check(selectedResource && read(scopedResource) == "actor-specific-resource", "Resource button writes to the selected actor scope despite another active project directory");
            window.configureBuild(zmId);
            check(window.m_builder->m_assets.contains("assets/extra-shared.txt"), "Selected actor receives its scoped resource under the original relative filename");
            window.m_robotCombo->setCurrentIndex(previous);
            window.updateMonitor();
            check(!cellsVisible(), "The 2D monitor hides cells again after leaving ZMROBO");
        }
        check(window.saveSources(), "Shared save flushes assigned live editor buffers");
        check(read(window.m_programs[zmId]).contains("ZM-unsaved-shared"), "Shared save includes inactive Python editor edits");
        const auto portable = temporary.filePath("whole-field.robomost");
        check(window.writeProject(portable), "One project saves the common field and all program roots");
        QTemporaryDir unpacked; QJsonObject manifest; QString error;
        check(studio::ProjectBundle::open(portable, unpacked.path(), &manifest, &error), qPrintable(error));
        check(manifest["scene"].toObject()["robots"].toArray().size() == 4 && manifest["programs"].toArray().size() == 4, "Portable project contains the whole field");
        for (const auto &entry : manifest["programs"].toArray()) {
            const auto row = entry.toObject();
            const auto controller = window.m_world->robotConfig(row["robot"].toInt())["controller"].toString();
            const QDir scoped(QDir(unpacked.path()).filePath(row["sourceRoot"].toString()));
            if (controller == "EV3") check(read(scoped.filePath("data.txt")) == "111" && QFileInfo::exists(scoped.filePath("common.h")), "EV3 helper and same-named data keep their own root");
            if (controller == "E6") check(read(scoped.filePath("data.txt")) == "222" && read(scoped.filePath("settings.py")).contains("local-helper"), "Python module and same-named data keep their own root");
        }
        studio::MainWindow reopened; reopened.show(); reopened.openProject(portable);
        check(reopened.m_programs.size() == 4 && reopened.m_world->scene().value("items").toArray() == items, "Fresh window restores every participant and common geometry");
        QObject::connect(reopened.m_builder, &studio::BuildManager::output, &reopened,
            [](const QString &text) { std::cerr << text.toStdString() << std::flush; });
        reopened.m_builder->setDeveloperCompilerOverride(true);
        reopened.runSimulation();
        const bool mixedRan = until([&] { return reopened.m_output->toPlainText().contains("EV3-shared:111:111") &&
            reopened.m_output->toPlainText().contains("ZM-shared:local-helper:222") &&
            reopened.m_output->toPlainText().contains("SPIKE-shared") && reopened.m_processes.isEmpty() && !reopened.m_python->running(); }, 180000);
        if (!mixedRan) std::cerr << "Shared runtime output:\n" << reopened.m_output->toPlainText().toStdString() << '\n';
        check(mixedRan, "One Start runs all controller families with their scoped helper files and assets");
        const int nxtId = actor(reopened, "NXT");
        check(QJsonDocument(reopened.m_world->snapshot(nxtId)["screen"].toArray()).toJson().contains("shared-NXT"), "NXC reaches its own screen on the common field");
        check(!reopened.m_output->toPlainText().contains("Traceback"), "All Python participants finish without import/data collisions");
        const auto beforeConflict = read(window.m_programs.value(ev3Id));
        editorA->appendPlainText("// retained A edit");
        auto *duplicate = new studio::CodeEditor(&window);
        duplicate->setProperty("path", window.m_programs.value(ev3Id)); duplicate->setSource(editorA->source());
        duplicate->appendPlainText("// conflicting second buffer");
        expectConflict = true;
        check(!window.saveSources() && sawConflict && read(window.m_programs.value(ev3Id)) == beforeConflict, "Divergent dirty buffers are reported before any file is overwritten");
        delete duplicate;
        check(window.saveSources(), "Resolving a conflicting duplicate allows the shared save");
        reopened.m_dirty = false; reopened.closeProjectToHome(); QApplication::processEvents();
        check(reopened.m_stack->currentIndex() == 0 && reopened.m_programs.size() == 4 && reopened.m_world->scene()["robots"].toArray().size() == 4, "Closing an editor keeps the common field and program bindings");
        reopened.open2D();
        check(reopened.m_world->scene()["robots"].toArray().size() == 4, "2D remains available from home after editor close");
        {
            studio::MainWindow unassigned; unassigned.show(); unassigned.open2D();
            check(unassigned.m_world->addRobot() == 0, "A user-created first actor can remain unassigned");
            unassigned.m_dirty = false; unassigned.openProject(ev3);
            const int assigned = unassigned.m_contextRobot;
            check(assigned != 0 && !unassigned.m_programs.contains(0) && unassigned.m_programs.contains(assigned), "A later project binds only its own actor");
            unassigned.m_builder->setDeveloperCompilerOverride(true); unassigned.runSimulation();
            check(until([&] { return unassigned.m_output->toPlainText().contains("EV3-shared:111:111") && unassigned.m_processes.isEmpty() && !unassigned.m_python->running(); }, 180000), "Assigned second actor executes while unassigned first actor stays idle");
            check(unassigned.m_output->toPlainText().count("EV3-shared:111:111") == 1, "Active editor code is never implicitly launched on unassigned actor zero");
            unassigned.m_dirty = false;
        }
        {
            const auto plain = QDir(window.m_projectDir).filePath("shared-external-roots.ev3project");
            check(window.writeProject(plain), "Legacy JSON project can record the common external program roots");
            studio::MainWindow jsonWindow; jsonWindow.show(); jsonWindow.openProject(plain);
            check(jsonWindow.m_programScopes.value(zmId) == window.m_programScopes.value(zmId) &&
                  jsonWindow.m_sourceScopes.contains(window.m_programScopes.value(zmId)) &&
                  jsonWindow.helperSources(ev3Id).size() == 2,
                  "Legacy JSON reopens external actor roots and helper boundaries without changing portable archive rules");
            jsonWindow.m_dirty = false;
        }
        {
            studio::MainWindow project;
            const auto directory = temporary.filePath("LinePD2");
            const auto originalManifest = QDir(directory).filePath("LinePD2.robomost");
            const auto original = QDir(directory).filePath("LineRele1.py");
            const auto helper = QDir(directory).filePath("helper.py");
            write(original, "import rcu\nrcu.SetWaitForTime(.03)\nraise ValueError('test runtime failure')\n");
            write(helper, "VALUE = 1\n");
            project.resetFileWorkspace(directory, originalManifest);
            const int robot = project.addBareRobot2D("E6", {});
            project.openSource(original);
            project.openSource(helper);
            check(project.setRobotProgram2D(robot, original), "Folder project has a bound Python program");
            project.setProgramCells(original, QJsonObject{{"3", 40}});
            const QJsonObject program3D{{"reference", QJsonObject{{"path", original}}}, {"assigned", true}, {"name", "LineRele1.py"}};
            const QJsonArray participants{QJsonObject{{"id", "r1"}, {"name", "E6"}, {"program", program3D}}};
            project.m_simulation3D->setProjectState(QJsonObject{{"options", QJsonObject{{"participants", participants}}}});
            const auto copy = temporary.filePath("Recorded/Recorded.robomost");
            check(project.writeFolderProject(copy), "Save As writes a new folder project");
            const QDir output(QFileInfo(copy).absolutePath());
            const auto saved = QJsonDocument::fromJson(read(copy)).object();
            check(read(output.filePath("Recorded.py")) == read(original) &&
                  !QFileInfo::exists(output.filePath("LineRele1.py")) &&
                  read(output.filePath("helper.py")) == read(helper),
                  "Save As renames the main source and preserves auxiliary sources");
            check(saved["programs"].toArray().first().toObject()["file"] == "Recorded.py" &&
                  saved["programMemory"].toObject()["Recorded.py"].toObject()["3"] == 40,
                  "The 2D binding and program cells follow the new filename");
            const auto saved3D = saved["scene3D"].toObject()["options"].toObject()["participants"].toArray().first().toObject()["program"].toObject();
            check(saved3D["reference"].toObject()["path"] == "Recorded.py" && saved3D["name"] == "Recorded.py",
                  "The 3D binding follows the new filename");
            check(project.loadFolderProject(copy, saved), "The renamed project opens");
            project.open2D();
            project.runSimulation();
            check(until([&] { return project.m_simulationErrorLabel->text().contains("test runtime failure") &&
                                     !project.m_python->running(); }) &&
                  project.m_stateLabel->text() == "Ошибка выполнения",
                  "A Python runtime failure remains visible in 2D without opening Output");
            const auto stoppedAt = project.m_simulationTimeLabel->text();
            check(stoppedAt.startsWith("Время модели") && !stoppedAt.contains("0,00") &&
                  project.m_output->toPlainText().contains("Traceback"),
                  "2D keeps elapsed model time and full runtime diagnostics after a failure");
            project.m_dirty = false;
        }
        {
            studio::MainWindow project;
            const auto directory = temporary.filePath("Diagram");
            const auto manifest = QDir(directory).filePath("Diagram.robomost");
            const auto original = QDir(directory).filePath("Diagram.rmdiagram");
            const auto diagram = QJsonDocument(studio::BlocksEditor::emptyDiagram("E6")).toJson();
            write(original, diagram);
            project.resetFileWorkspace(directory, manifest);
            const int robot = project.addBareRobot2D("E6", {});
            check(project.setRobotProgram2D(robot, original), "Folder project has a bound block diagram");
            const auto copy = temporary.filePath("CopiedDiagram/CopiedDiagram.robomost");
            check(project.writeFolderProject(copy), "Save As supports a block diagram as the main program");
            const auto saved = QJsonDocument::fromJson(read(copy)).object();
            check(saved["programs"].toArray().first().toObject()["blockFile"] == "CopiedDiagram.rmdiagram" &&
                  read(QFileInfo(copy).absoluteDir().filePath("CopiedDiagram.rmdiagram")) == diagram,
                  "Save As renames the block diagram and updates its robot binding");
            project.m_dirty = false;
        }
        check(dialogs == 0, "Valid shared field workflows show no warnings or unwanted save prompts");
        window.m_dirty = false; reopened.m_dirty = false;
        std::cout << checks << " shared world checks passed\n";
        return 0;
    } catch (const std::exception &error) { std::cerr << "FAIL after " << checks << " checks: " << error.what() << '\n'; return 1; }
}
