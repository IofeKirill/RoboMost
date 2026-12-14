// Exercise the normal file actions and 2D chooser. The 3D snapshot is supplied
// directly so the portable-file assertions also run without a GPU or browser.
#include <QtWidgets>
#include <QtNetwork>
#include <iostream>
#include <stdexcept>
#define private public
#include "app/MainWindow.h"
#include "app/Simulation3DPage.h"
#include "blocks/BlocksEditor.h"
#include "sim/Canvas.h"
#undef private
#include "app/ProjectBundle.h"
#include "app/UserPaths.h"
#include "device/ZMROBOConnection.h"
#include "editor/CodeEditor.h"
#include "sim/FieldLibrary.h"
#include "sim/UnoRobotGeometry.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include "ui/CommandBrowser.h"
#include "ui/Theme.h"

namespace {
void check(bool value, const QString &message) {
    if (!value) throw std::runtime_error(message.toStdString());
}

QByteArray contents(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), QString("Cannot read %1").arg(path));
    return file.readAll();
}

void write(const QString &path, const QByteArray &data) {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "Program fixture writes completely");
}

void click(studio::MainWindow &window, const char *name) {
    auto *button = window.findChild<QPushButton *>(name);
    check(button && button->isEnabled(), QString("Missing file action %1").arg(name));
    button->click();
}

void save(studio::MainWindow &window) {
    for (auto *action : window.findChildren<QAction *>()) {
        if (action->isEnabled() && action->shortcut() == QKeySequence::Save) {
            action->trigger();
            return;
        }
    }
    check(false, "Ctrl+S action is available");
}

void checkModelessZMPorts(studio::MainWindow &window) {
    auto *devices = window.findChild<QAction *>("devicesPortsAction");
    auto *code = window.editor();
    check(devices && devices->isEnabled() && code, "The active E6 code tab exposes device settings");
    const auto openPorts = [&] {
        // A modal regression must fail the assertion instead of hanging the test.
        QTimer::singleShot(0, &window, [] {
            if (auto *modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                modal && modal->objectName() == "zmPortsDialog") modal->reject();
        });
        devices->trigger();
        const QPointer<QDialog> dialog(window.findChild<QDialog *>("zmPortsDialog"));
        check(dialog && dialog->isVisible() && dialog->windowModality() == Qt::NonModal &&
                  QApplication::activeModalWidget() != dialog,
              "Opening E6 ports returns immediately with a non-modal window");
        return dialog;
    };
    auto dialog = openPorts();
    auto *alias = dialog->findChild<QLineEdit *>("motorNameA");
    check(alias, "The first motor exposes a program alias input");
    auto *pages = dialog->findChild<QTabWidget *>();
    check(pages && pages->count()==2 && pages->widget(1)->isAncestorOf(alias), "Aliases are available in port details");
    pages->setCurrentIndex(1);
    QApplication::processEvents();
    window.activateWindow();
    code->setFocus();
    QApplication::processEvents();
    check(code->hasFocus() && dialog->isVisible(), "The code editor takes focus while ports remain open");
    code->appendPlainText("# edit made while ports were open\nprint('COPIED_MOTOR')\n");
    auto selection = code->textCursor();
    const QString identifier = "COPIED_MOTOR";
    const int start = code->toPlainText().indexOf(identifier);
    check(start >= 0, "The editor contains the alias to copy");
    selection.setPosition(start);
    selection.setPosition(start + identifier.size(), QTextCursor::KeepAnchor);
    code->setTextCursor(selection);
    QKeyEvent copy(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
    QApplication::sendEvent(code, &copy);
    check(QApplication::clipboard()->text() == identifier, "Ctrl+C copies from the still-active code buffer");
    dialog->activateWindow();
    alias->setFocus();
    QApplication::processEvents();
    alias->selectAll();
    QKeyEvent paste(QEvent::KeyPress, Qt::Key_V, Qt::ControlModifier);
    QApplication::sendEvent(alias, &paste);
    check(alias->hasFocus() && alias->text() == identifier && dialog->isVisible(),
          "Ctrl+V pastes into the program alias without closing the ports window");
    devices->trigger();
    check(window.findChildren<QDialog *>("zmPortsDialog").size() == 1 && alias->text() == identifier,
          "Opening device settings again raises the existing draft");

    QComboBox *sensor = nullptr;
    QSpinBox *height = nullptr;
    for (auto *combo : dialog->findChildren<QComboBox *>())
        if (combo->accessibleName() == "P1 · устройство") sensor = combo;
    for (auto *spin : dialog->findChildren<QSpinBox *>())
        if (spin->accessibleName() == "P1 · высота") height = spin;
    auto *buttons = dialog->findChild<QDialogButtonBox *>();
    check(sensor && sensor->findData("light") >= 0 && height && buttons, "The E6 sensor controls are available");
    const auto absent = sensor->itemText(sensor->findData("none"));
    int emptyEntries = 0;
    for (int i = 0; i < sensor->count(); ++i)
        if (sensor->itemText(i) == absent) ++emptyEntries;
    check(!absent.isEmpty() && emptyEntries == 1, "A sensor picker has exactly one disconnected option");
    sensor->setCurrentIndex(sensor->findData("light"));
    height->setValue(3);
    const bool originalLight = studio::Theme::isLight();
    const auto originalAccent = studio::Theme::isBlue() ? studio::Theme::Accent::Blue : studio::Theme::Accent::Green;
    QRect up, down;
    for (const bool light : {true, false}) {
        studio::Theme::apply(light, studio::Theme::Accent::Green);
        QApplication::processEvents();
        QStyleOptionSpinBox options;
        options.initFrom(height);
        options.frame = height->hasFrame();
        options.buttonSymbols = height->buttonSymbols();
        const auto buttonRect = [&](QStyle::SubControl subControl) {
            return height->style()->subControlRect(QStyle::CC_SpinBox, &options, subControl, height);
        };
        up = buttonRect(QStyle::SC_SpinBoxUp);
        down = buttonRect(QStyle::SC_SpinBoxDown);
        const auto rendered = height->grab().toImage();
        const auto foreground = height->palette().color(QPalette::ButtonText);
        const auto arrowVisible = [&](const QRect &button) {
            int foregroundPixels = 0;
            const auto scale = rendered.devicePixelRatio();
            const QRectF sample(QPointF(button.topLeft()) * scale, QSizeF(button.size()) * scale);
            const auto area = sample.toAlignedRect().intersected(rendered.rect());
            for (int y = area.top(); y <= area.bottom(); ++y) {
                for (int x = area.left(); x <= area.right(); ++x) {
                    const auto pixel = rendered.pixelColor(x, y);
                    if (std::abs(pixel.red() - foreground.red()) + std::abs(pixel.green() - foreground.green()) +
                        std::abs(pixel.blue() - foreground.blue()) < 120) ++foregroundPixels;
                }
            }
            return foregroundPixels >= 3;
        };
        check(arrowVisible(up) && arrowVisible(down), "Both sensor height arrows are visible in light and dark themes");
    }
    const auto clickHeight = [height](const QPoint &point) {
        for (const auto kind : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent mouse(kind, point, height->mapToGlobal(point), Qt::LeftButton,
                              kind == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(height, &mouse);
        }
    };
    clickHeight(up.center());
    check(height->value() == 4, "Clicking the upper sensor height arrow increments the value");
    clickHeight(down.center());
    check(height->value() == 3, "Clicking the lower sensor height arrow decrements the value");
    studio::Theme::apply(originalLight, originalAccent);
    buttons->button(QDialogButtonBox::Ok)->click();
    check((!dialog || !dialog->isVisible()) && code->source().contains("COPIED_MOTOR = 1") &&
              code->source().contains("# edit made while ports were open") &&
              code->source().contains("RoboMost devices:") && window.m_world->scene().value("robots").toArray().isEmpty(),
          "Apply adds the alias and sensor configuration to the live code without rewriting unrelated edits");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    const auto applied = code->source();
    dialog = openPorts();
    auto *cancelledAlias = dialog->findChild<QLineEdit *>("motorNameA");
    buttons = dialog->findChild<QDialogButtonBox *>();
    check(cancelledAlias && buttons, "Reopened port settings provide a cancellable draft");
    cancelledAlias->setText("DISCARDED_MOTOR");
    buttons->button(QDialogButtonBox::Cancel)->click();
    check((!dialog || !dialog->isVisible()) && code->source() == applied, "Cancel discards the device draft");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void checkModelessPortTarget(studio::MainWindow &window, const QString &path, const QString &other) {
    auto *devices = window.findChild<QAction *>("devicesPortsAction");
    auto *target = window.editor();
    devices->trigger();
    auto *dialog = window.findChild<QDialog *>("zmPortsDialog");
    check(dialog, "The target program opens its own device settings");
    write(other, "import rcu\n# another code tab\n");
    window.openSource(other);
    auto *otherEditor = window.editor();
    check(otherEditor && otherEditor != target && dialog->isVisible(), "Switching code tabs leaves the port draft open");
    const auto source = otherEditor->source();
    dialog->findChild<QLineEdit *>("motorNameB")->setText("TARGET_MOTOR");
    dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    check(target->source().contains("TARGET_MOTOR = 2") && otherEditor->source() == source,
          "Apply edits the original program when a different code tab is selected");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    window.openSource(path);
    check(window.editor() == target && window.saveSources(), "Return to the saved device configuration");
    const int robot = window.addBareRobot2D("E6", {});
    check(robot >= 0 && window.setRobotProgram2D(robot, path), "Assign the program to a 2D robot");
    window.showCodePage();
    devices->trigger();
    dialog = window.findChild<QDialog *>("zmPortsDialog");
    check(dialog, "A bound E6 program opens its device settings");
    dialog->findChild<QLineEdit *>("motorNameB")->setText("STALE_MOTOR");
    window.m_canvas->installSensor(robot, 2, "light");
    const auto robotWithNewSensor = window.m_world->robotConfig(robot);
    const auto sourceBeforeApply = target->source();
    dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    check(dialog->isVisible() && target->source() == sourceBeforeApply &&
              window.m_world->robotConfig(robot) == robotWithNewSensor,
          "A stale dialog cannot overwrite concurrent changes to the attached robot");

    check(window.saveSources(), "Save before closing the original tab");
    window.m_editors->tabCloseRequested(window.m_editors->indexOf(target));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    const auto *remaining = window.findChild<QDialog *>("zmPortsDialog");
    check(!remaining || !remaining->isVisible(), "Closing the original code tab dismisses its port window");
}

QJsonArray robots3D(const studio::MainWindow &window) {
    return window.m_simulation3D->projectState().value("options").toObject().value("participants").toArray();
}

bool hasOnlyBasic2DRobot(const studio::MainWindow &window, const QString &controller) {
    const auto robots = window.m_world->scene().value("robots").toArray();
    if (robots.size() != 1) return false;
    const auto robot = robots.first().toObject();
    return robot.value("controller") == controller && robot.value("sensors").toArray().isEmpty();
}

#ifndef Q_OS_WIN
void checkZMDiagramHardware(const QString &folder) {
    check(QDir().mkpath(folder), "Diagram project fixture directory exists");
    const QDir project(folder);
    const auto one = project.filePath("Course.one.rmdiagram");
    const auto two = project.filePath("Course.two.rmdiagram");
    const auto manifest = project.filePath("Lessons.robomost");
    write(one, QJsonDocument(studio::BlocksEditor::emptyDiagram("E6")).toJson());
    write(two, QJsonDocument(studio::BlocksEditor::emptyDiagram("M6")).toJson());
    write(project.filePath("field-2d.ev3field"), QJsonDocument(studio::World::defaultScene("empty")).toJson());
    write(manifest, QJsonDocument(QJsonObject{
        {"format", "robomost-folder-project"}, {"version", 1}, {"controller", "E6"},
        {"field2D", "field-2d.ev3field"}, {"files", QJsonArray{"Course.one.rmdiagram", "Course.two.rmdiagram"}},
        {"activeProgram", "Course.one.rmdiagram"}
    }).toJson());

    QTemporaryDir controllerDisk;
    check(controllerDisk.isValid(), "Fake controller disk is available");
    QString unexpectedDialog;
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, &dialogs, [&] {
        if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            const auto *message = qobject_cast<QMessageBox *>(dialog);
            unexpectedDialog = message ? message->text() : dialog->windowTitle();
            dialog->reject();
        }
    });
    dialogs.start(10);

    const auto readyEditor = [](studio::MainWindow &window) {
        auto *diagram = window.activeDiagramEditor();
        check(diagram, "Diagram opens in its native editor");
        diagram->m_started = true;
        diagram->m_ready = true;
        diagram->m_loadingProject = false;
        diagram->m_startTimer->stop();
        window.syncWorkspaceLanguage();
        return diagram;
    };
    const auto snapshot = [](studio::BlocksEditor *diagram, const QString &type, const QString &code) {
        diagram->receive({{"type", type}, {"code", code}, {"project", diagram->project()},
                          {"revision", QString::number(diagram->m_revision)},
                          {"documentSession", diagram->m_documentSession},
                          {"requestId", QString::number(diagram->m_syncCounter)}});
    };
    const auto connectDisk = [&](studio::MainWindow &window) {
        window.m_zmDevice->connectDevice(studio::ZMROBOConnection::USBStorage, controllerDisk.path());
        check(window.m_zmDevice->isConnected(), "Temporary folder acts as a USB controller");
    };

    studio::MainWindow window;
    window.openProject(manifest);
    auto *first = readyEditor(window);
    check(window.activeProgramPath() == one && window.robotBoundToProgram2D(one) < 0,
          "The E6 diagram is open with no simulated robot binding");
    const auto scene = window.m_world->scene();
    const auto programs = window.m_programs;
    const auto codeOne = QStringLiteral("print('first diagram')\n");
    const auto codeTwo = QStringLiteral("print('second diagram')\n");
    connectDisk(window);
    check(window.m_compileAction->isEnabled() && window.m_uploadAction->isEnabled() &&
          window.m_uploadAction->text().contains("Course.one.py"), "Check and Upload reflect the unbound E6 tab");
    check(window.zmroboDiagramProgramName({}) == "Lessons.py", "Embedded diagrams fall back to the project name");
    QTimer::singleShot(0, first, [&] { snapshot(first, "state", codeOne); });
    window.m_compileAction->trigger();
    check(unexpectedDialog.isEmpty() && window.statusBar()->currentMessage() == "Блок-схема проверена.",
          "F7 checks an unbound ZMROBO diagram without prompting for 2D");
    QTimer::singleShot(0, first, [&] { snapshot(first, "state", codeOne); });
    window.m_uploadAction->trigger();
    check(unexpectedDialog.isEmpty(), "F6 reaches the connected controller without a 2D dialog");
    check(contents(controllerDisk.filePath("Course.one.py")) == codeOne.toUtf8(),
          "F6 writes the current generated code under the diagram basename");

    snapshot(first, "upload", "print('stale tab')\n");
    window.m_editors->setCurrentIndex(1);
    auto *second = readyEditor(window);
    check(window.activeProgramPath() == two && window.robotBoundToProgram2D(two) < 0,
          "The second tab has its own unbound M6 diagram");
    snapshot(second, "upload", codeTwo);
    QApplication::processEvents();
    check(unexpectedDialog.isEmpty() && contents(controllerDisk.filePath("Course.two.py")) == codeTwo.toUtf8(),
          "The diagram toolbar sends the M6 tab with its own filename");
    check(contents(controllerDisk.filePath("Course.one.py")) == codeOne.toUtf8(),
          "An upload reply from a tab that was deselected is ignored");
    check(window.m_world->scene() == scene && window.m_programs == programs &&
          !QFileInfo::exists(project.filePath(".build/blocks/robot-0.py")) &&
          !QFileInfo::exists(controllerDisk.filePath("robot-0.py")),
          "Physical upload leaves the simulated robot and generated simulation files alone");

    const auto standalonePath = project.filePath("Standalone.rmdiagram");
    write(standalonePath, QJsonDocument(studio::BlocksEditor::emptyDiagram("E7")).toJson());
    studio::MainWindow standalone;
    check(standalone.openStandaloneProgram(standalonePath), "A standalone E7 diagram opens");
    auto *standaloneDiagram = readyEditor(standalone);
    connectDisk(standalone);
    snapshot(standaloneDiagram, "upload", codeOne);
    QApplication::processEvents();
    check(unexpectedDialog.isEmpty() && contents(controllerDisk.filePath("Standalone.py")) == codeOne.toUtf8(),
          "The standalone diagram keeps its own basename on the controller");
}
#endif

void checkProgramTabs(const QString &folder) {
    check(QDir().mkpath(folder), "Project tabs fixture directory exists");
    const QDir project(folder);
    const auto manifestPath = project.filePath("Tabs.robomost");
    const auto one = project.filePath("Record.py");
    const auto two = project.filePath("Replay.py");
    const auto diagram = project.filePath("Test.rmdiagram");
    write(one, "import rcu\n");
    write(two, "print('active tab')\n");
    write(diagram, QJsonDocument(studio::BlocksEditor::emptyDiagram("E6")).toJson());
    write(project.filePath("field-2d.ev3field"), QJsonDocument(studio::World::defaultScene("empty")).toJson());
    write(manifestPath, QJsonDocument(QJsonObject{
        {"format", "robomost-folder-project"}, {"version", 1}, {"controller", "E6"},
        {"field2D", "field-2d.ev3field"}, {"files", QJsonArray{"Record.py", "Replay.py", "Test.rmdiagram"}},
        {"activeProgram", "Replay.py"}
    }).toJson());

    studio::MainWindow window;
    window.openProject(manifestPath);
    check(window.m_editors->count() == 3 && window.activeProgramPath() == two &&
              qobject_cast<studio::BlocksEditor *>(window.m_editors->widget(2)),
          "Opening a folder project restores each text and block program and the saved active tab");
    window.m_editors->setCurrentIndex(0);
    check(window.activeProgramPath() == one && window.writeFolderProject(manifestPath),
          "Saving records the newly selected source tab");
    window.openProject(manifestPath);
    check(window.m_editors->count() == 3 && window.activeProgramPath() == one,
          "Reopening after saving restores the new active tab without duplicate editors");

    const auto blocks = project.filePath("Blocks.zmblocks");
    const auto blockCode = QJsonDocument(studio::BlocksEditor::emptyProject("E6")).toJson();
    write(blocks, blockCode);
    window.openBlockProgramFile(blocks, "E6");
    window.openBlockProgramFile(diagram, "E6");
    check(window.activeProgramPath() == diagram && window.writeProject(manifestPath),
          "Save text, blocks and the selected diagram into the project manifest");

    const QDir detached(project.filePath("Detached"));
    check(QDir().mkpath(detached.absolutePath()), "Create a folder for the detached manifest");
    const auto loneManifest = detached.filePath("Tabs.robomost");
    const auto savedManifest = contents(manifestPath);
    const auto originalText = contents(one);
    const auto originalDiagram = contents(diagram);
    write(loneManifest, savedManifest);
    write(one, "print('sidecar takes precedence')\n");
    window.openProject(manifestPath);
    window.openSource(one);
    check(window.m_projectPath == manifestPath && window.editor() &&
              window.editor()->source().contains("sidecar takes precedence"),
          "An intact project uses its live source files before the embedded snapshot");

    QString warning;
    QTimer modalGuard;
    QObject::connect(&modalGuard, &QTimer::timeout, &window, [&] {
        if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            warning = message->text();
            message->reject();
        }
    });
    modalGuard.start(20);
    window.openProject(loneManifest);
    const auto draft = window.m_projectPath;
    const QDir recovered(QFileInfo(draft).absolutePath());
    check(warning.isEmpty() && studio::UserPaths::isDraftProject(draft) &&
              window.m_editors->count() == 4 && window.activeProgramPath() == recovered.filePath("Test.rmdiagram") &&
              window.activeDiagramEditor() && window.programController(window.activeProgramPath()) == "E6",
          "A manifest alone opens its active diagram and all program tabs in a new draft");
    check(contents(recovered.filePath("Record.py")) == originalText, "Record.py is preserved byte for byte");
    check(contents(recovered.filePath("Test.rmdiagram")) == originalDiagram, "Test.rmdiagram is preserved byte for byte");
    check(contents(recovered.filePath("Blocks.zmblocks")) == blockCode, "Blocks.zmblocks is preserved byte for byte");
    check(hasOnlyBasic2DRobot(window, "E6"), "A recovered manifest starts with one E6 and no sensors");
    check(robots3D(window).isEmpty(), "A recovered manifest has no 3D robots");
    check(window.m_blockProgramFiles.isEmpty(), "A recovered manifest has no program bindings");
    check(contents(loneManifest) == savedManifest && detached.entryList(QDir::Files) == QStringList{"Tabs.robomost"},
          "Opening the detached project leaves its manifest and directory intact");

    auto legacy = QJsonDocument::fromJson(savedManifest).object();
    legacy.remove("embeddedPrograms");
    const auto oldManifest = detached.filePath("Legacy.robomost");
    write(oldManifest, QJsonDocument(legacy).toJson());
    window.openProject(oldManifest);
    check(warning.contains("В этом файле .robomost нет сохранённой копии программ") && window.m_projectPath == draft,
          "A detached legacy manifest explains that the full folder is needed and leaves the active draft intact");
}

void checkZmroboFolderImport(const QDir &sandbox) {
    const QDir source(sandbox.filePath("Исходный проект ZMROBO"));
    check(QDir().mkpath(source.filePath("modules")) && QDir().mkpath(source.filePath("data")) &&
              QDir().mkpath(source.filePath(".zmrobo-build")), "Create VS Code workspace fixture");
    const QByteArray main = "import rcu\nimport motor\nfrom modules.helper import power\n\n"
        "# ---------- Настройки моторов и датчиков ----------\n"
        "LEFT_MOTOR = 3  # устройство подключено на порт Motor 3\n"
        "# --------------------------------------------------\n\n"
        "def task1():\n    motor.setMotor(LEFT_MOTOR, power)\n";
    const QByteArray helper = "power = 30\n";
    const QByteArray blockCode = QJsonDocument(studio::BlocksEditor::emptyProject("M6")).toJson();
    write(source.filePath("route.py"), main);
    write(source.filePath("modules/helper.py"), helper);
    write(source.filePath("practice.zmblocks"), blockCode);
    write(source.filePath("data/ports.csv"), "motor,3\n");
    write(source.filePath("driver.c"), "int main(void) { return 0; }\n");
    write(source.filePath(".zmrobo-build/app.bin"), "generated\n");

    studio::MainWindow window;
    check(window.findChild<QAction *>("importZmroboFolder") && window.importZmroboFolder(source.absolutePath(), "route.py", "E6"),
          "A VS Code workspace opens as a RoboMost draft with the selected entry and controller");
    const QDir draft(window.m_projectDir);
    check(studio::UserPaths::isDraftProject(window.m_projectPath) &&
              window.m_programs.values().contains(draft.filePath("source/route.py")) &&
              window.activeProgramPath() == draft.filePath("source/route.py") &&
              window.programController(draft.filePath("source/practice.zmblocks")) == "M6",
          "The selected Python program is attached to its robot and other block controllers are preserved");
    check(contents(draft.filePath("source/route.py")) == main &&
              contents(draft.filePath("source/modules/helper.py")) == helper &&
              contents(draft.filePath("source/practice.zmblocks")) == blockCode &&
              !QFileInfo::exists(draft.filePath("source/.zmrobo-build/app.bin")),
          "Imports preserve port declarations, nested sources and editable block bytes");

    const QDir saved(sandbox.filePath("Независимый проект"));
    const auto manifest = saved.filePath("Маршрут.robomost");
    check(window.writeFolderProject(manifest) && contents(saved.filePath("source/route.py")) == main &&
              contents(saved.filePath("source/data/ports.csv")) == "motor,3\n" &&
              contents(saved.filePath("source/driver.c")) == "int main(void) { return 0; }\n",
          "Save As preserves imported filenames, data and C sources alongside the native project");
    check(contents(source.filePath("route.py")) == main && source.entryList({"*.robomost"}, QDir::Files).isEmpty(),
          "The imported workspace remains intact");
    const auto moved = sandbox.filePath("Перенос проекта");
    check(QDir().rename(saved.absolutePath(), moved), "Move the standalone native RoboMost project");
    const auto movedProject = QDir(moved).filePath("Маршрут.robomost");
    studio::MainWindow reopened;
    reopened.openProject(movedProject);
    check(reopened.m_projectPath == movedProject && reopened.activeProgramPath() == QDir(moved).filePath("source/route.py") &&
              reopened.programController(QDir(moved).filePath("source/practice.zmblocks")) == "M6" &&
              reopened.m_programs.values().contains(reopened.activeProgramPath()),
          "Reopening the saved copy restores the program assignment without the source workspace");

    const auto fixture = QFileInfo(QString::fromUtf8(__FILE__)).absoluteDir()
        .filePath("fixtures/zmrobo-5.2.7/project.zmproject");
    studio::MainWindow original2D;
    original2D.openProject(fixture);
    const auto robots = original2D.m_world->scene().value("robots").toArray();
    const auto field = studio::FieldLibrary::fieldOnly(original2D.m_world->scene());
    const auto native2D = sandbox.filePath("Перенос полигона/Полигон.robomost");
    check(robots.size() == 4 && original2D.m_blockProjects.size() == 1 && original2D.writeFolderProject(native2D),
          "A real .zmproject imports the scene and editable blocks and saves as RoboMost");
    const int blockRobot = original2D.m_blockProjects.firstKey();
    studio::MainWindow reopened2D;
    reopened2D.openProject(native2D);
    check(reopened2D.m_projectPath == native2D && reopened2D.m_world->scene().value("robots").toArray() == robots &&
              studio::FieldLibrary::fieldOnly(reopened2D.m_world->scene()) == field &&
              reopened2D.m_blockProjects.value(blockRobot) == original2D.m_blockProjects.value(blockRobot),
          "The new project reopens the 2D field, scene robot configurations and editable blocks");

    const auto sourceBlocks = QFileInfo(QString::fromUtf8(__FILE__)).absoluteDir()
        .filePath("fixtures/robocode/e6_motor.sb3");
    studio::MainWindow originalBlocks;
    originalBlocks.openProject(sourceBlocks);
    const auto converted = originalBlocks.m_blockProgramFiles.values().value(0);
    const auto savedBlocks = sandbox.filePath("RoboCode/Программа.robomost");
    check(studio::UserPaths::isDraftProject(originalBlocks.m_projectPath) &&
              converted.endsWith(".zmblocks") && QFileInfo(converted).isFile() &&
              QJsonDocument::fromJson(contents(converted)).object().value("controller") == "E6" &&
              originalBlocks.writeFolderProject(savedBlocks),
          "Open Project converts a real RoboCode archive into editable blocks and saves the draft");
    studio::MainWindow reopenedBlocks;
    reopenedBlocks.openProject(savedBlocks);
    const auto restoredBlocks = reopenedBlocks.m_blockProgramFiles.values().value(0);
    check(reopenedBlocks.m_projectPath == savedBlocks && contents(restoredBlocks) == contents(converted),
          "The converted workspace keeps its exact editable blocks after saving and reopening");
}

void checkImported3DProject(const QDir &sandbox) {
    const QByteArray code = "import rcu\nprint('imported robot')\n";
    const QJsonObject field{{"title", "Импортированный 3D-полигон"}, {"version", 1},
                            {"bounds", QJsonArray{-4, -3.5, 8, 7}}, {"shapes", QJsonArray{}}, {"objects", QJsonArray{}}};
    const QJsonObject assets{{"robot-model", "dGVzdCBtb2RlbA=="}};
    const auto relative = QStringLiteral("programs/3d/scene-test/robot-1/route.py");
    const QDir output(sandbox.filePath("Созданный 3D-проект"));
    const auto manifest = output.filePath("Маршрут 3D.robomost");
    QString staged;
    {
        studio::MainWindow window;
        auto *page = window.m_simulation3D;
        const QDir working(page->m_importedPrograms.path());
        staged = working.filePath("scene-test/robot-1/route.py");
        check(QDir().mkpath(QFileInfo(staged).absolutePath()), "Set up a staged 3D import");
        write(staged, code);
        window.rememberProgramController(staged, "E6");
        const QJsonObject model{{"profile", "studio"}, {"controller", "E6"},
                               {"studio", QJsonObject{{"glbRef", "robot-model"}}}};
        const QJsonObject participant{{"id", "robot-1"}, {"name", "Импортированный E6"}, {"options", model},
            {"program", QJsonObject{{"assigned", true}, {"reference", QJsonObject{{"path", staged}}}}}};
        page->setProjectState({{"options", QJsonObject{{"controller", "E6"}, {"fieldData", field},
            {"activeRobotId", "robot-1"}, {"participants", QJsonArray{participant}}}}, {"robotAssets", assets}});
        check(window.writeFolderProject(manifest), "Save As imports the 3D program into the native workspace");
        const auto files = QJsonDocument::fromJson(contents(manifest)).object().value("files").toArray();
        check(files.contains(relative) && contents(output.filePath(relative)) == code && contents(staged) == code &&
                  !contents(manifest).contains(staged.toUtf8()),
              "The native project includes the editable source and uses a relative reference");
    }
    check(!QFileInfo::exists(staged), "The original 3D staging area is unavailable");
    const auto moved = sandbox.filePath("Перенос 3D-проекта");
    check(QDir().rename(output.absolutePath(), moved), "Move the full 3D project");
    studio::MainWindow reopened;
    reopened.openProject(QDir(moved).filePath("Маршрут 3D.robomost"));
    const auto persisted = reopened.m_simulation3D->projectState();
    const auto program = QDir(moved).filePath(relative);
    check(contents(program) == code && reopened.programController(program) == "E6" &&
              reopened.m_simulation3D->boundRobotName(program) == "Импортированный E6" &&
              persisted.value("robotAssets").toObject() == assets &&
              persisted.value("options").toObject().value("fieldData").toObject() == field,
          "A relocated project restores the hull model, field and bound editable program without the importer");
}

void checkRenamedProject(const QDir &sandbox) {
    const QDir original(sandbox.filePath("Учебная папка"));
    check(QDir().mkpath(original.absolutePath()), "Create a project folder with a different name from its manifest");
    const auto manifest = original.filePath("Мой проект.robomost");
    const auto program = original.filePath("Мой проект.py");
    const auto second = original.filePath("Дополнение.py");
    write(program, "import rcu\n");
    write(second, "print('helper')\n");
    write(original.filePath("field-2d.ev3field"), QJsonDocument(studio::World::defaultScene("empty")).toJson());
    write(manifest, QJsonDocument(QJsonObject{
        {"format", "robomost-folder-project"}, {"version", 1}, {"controller", "E6"},
        {"field2D", "field-2d.ev3field"}, {"files", QJsonArray{"Мой проект.py", "Дополнение.py"}},
        {"activeProgram", "Мой проект.py"}
    }).toJson());

    studio::MainWindow window;
    window.openProject(manifest);
    const int robot = window.addBareRobot2D("E6");
    check(robot >= 0 && window.setRobotProgram2D(robot, program) && window.currentSource() == program,
          "A program in a differently named folder can be opened and assigned to a robot");
    window.setProgramCells(program, QJsonObject{{"3", 14}});
    const QJsonObject reference{{"path", program}};
    const QJsonObject binding{{"assigned", true}, {"reference", reference}};
    const QJsonObject robot3D{{"id", "robot1"}, {"name", "E6 test"}, {"program", binding}};
    window.m_simulation3D->setProjectState({{"options", QJsonObject{{"participants", QJsonArray{robot3D}}}}});
    window.editor()->appendPlainText("# Saved before moving the folder");
    save(window);
    check(contents(program).contains("# Saved before moving the folder") && window.m_projectPath == manifest,
          "Ctrl+S saves to the actual folder without requiring its name to match");

    auto *activeEditor = window.editor();
    activeEditor->appendPlainText("# Unsaved when moved");
    auto *helper = qobject_cast<studio::CodeEditor *>(window.m_editors->widget(1));
    check(helper && helper->property("path").toString() == second, "The second source tab is available");
    helper->appendPlainText("# Second unsaved editor");
    const QDir moved(sandbox.filePath("Перемещённая папка"));
    const auto movedManifest = moved.filePath("Новое имя.robomost");
    const auto movedProgram = moved.filePath("Мой проект.py");
    check(QDir().rename(original.absolutePath(), moved.absolutePath()) &&
              QFile::rename(moved.filePath(QFileInfo(manifest).fileName()), movedManifest),
          "The folder and project file can both be renamed with editors open");
    save(window);
    check(!QFileInfo::exists(original.absolutePath()) && window.m_projectPath == movedManifest &&
              window.m_editors->count() == 2 && window.editor() == activeEditor && window.activeProgramPath() == movedProgram &&
              contents(movedProgram).contains("# Unsaved when moved") &&
              contents(moved.filePath("Дополнение.py")).contains("# Second unsaved editor"),
          "Ctrl+S writes the original editor buffers to the moved folder, preserving the selected tab");
    check(window.m_programs.value(robot) == movedProgram &&
              window.programCells(movedProgram).value("3").toInt() == 14 &&
              window.m_simulation3D->boundRobotName(movedProgram) == "E6 test",
          "Relocation preserves 2D and 3D program bindings and memory cells");

    // Choosing the containing folder's name must not create another project manifest alongside the first one.
    const auto renamedManifest = moved.filePath("Ещё одно имя.robomost");
    check(QFile::rename(movedManifest, renamedManifest), "Rename the manifest again before Save As");
    const auto chosen = moved.filePath(moved.dirName() + ".robomost");
    const QDir copy(moved.filePath(moved.dirName()));
    QTimer dialog;
    QString warning;
    QObject::connect(&dialog, &QTimer::timeout, &window, [&] {
        if (auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
            const QFileInfo selected(chosen);
            picker->setDirectory(selected.absolutePath());
            picker->selectFile(selected.fileName());
            if (auto *name = picker->findChild<QLineEdit *>("fileNameEdit")) name->setText(selected.fileName());
            QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
        } else if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            warning = message->text();
            message->reject();
        }
    });
    dialog.start(20);
    auto *saveAs = window.findChild<QAction *>("mainSaveAsAction");
    check(saveAs && saveAs->isEnabled(), "Ctrl+Shift+S is available while an editor is open");
    saveAs->trigger();
    check(warning.isEmpty(), warning);
    check(window.m_projectPath == copy.filePath(moved.dirName() + ".robomost") &&
              window.activeProgramPath() == copy.filePath(moved.dirName() + ".py") &&
              !QFileInfo::exists(chosen) && QFileInfo::exists(renamedManifest) &&
              contents(window.activeProgramPath()).contains("# Unsaved when moved"),
          "Save As creates a separate project and renames its main source without overwriting the original");
    const auto copyManifest = window.m_projectPath;
    saveAs->trigger();
    check(warning.contains("В этой папке уже есть другой проект") && window.m_projectPath == copyManifest &&
              !QFileInfo::exists(chosen) && QFileInfo::exists(renamedManifest),
          "Save As protects a differently named project already occupying the chosen directory");
}

void checkProjectCopy(const QDir &sandbox) {
    const QDir original(sandbox.filePath("P")), copy(sandbox.filePath("PD"));
    check(QDir().mkpath(original.absolutePath()), "Create the original project directory");
    const auto project = original.filePath("P.robomost");
    const auto program = original.filePath("P.py");
    const auto originalCode = studio::ZMRobotData::pythonStarter();
    write(program, originalCode);
    write(original.filePath("calibration.csv"), "motor,1\n");
    studio::MainWindow window;
    window.show();
    window.openProjectDraft(project, program, "E6", {}, {}, {"calibration.csv"}, true);
    const auto originalManifest = contents(project);
    check(window.editor() && window.activeProgramPath() == program, "Open the P regulator project");

    auto *commands = window.m_commands;
    QTreeWidgetItem *motorCommand = nullptr;
    for (QTreeWidgetItemIterator it(commands); *it; ++it) {
        if ((*it)->data(0, Qt::UserRole).toString() == "zm:motor.SetMotor") {
            motorCommand = *it;
            break;
        }
    }
    check(motorCommand, "Find SetMotor in the E6 command list");
    studio::CommandBrowser::showHelp(&window, "Command", QString("<h1>Help</h1>"));
    window.editor()->moveCursor(QTextCursor::End);
    window.editor()->insertPlainText("\n# PD regulator\n");
    commands->setCurrentItem(motorCommand);
    commands->itemClicked(motorCommand, 0);
    const auto editedCode = window.editor()->source().toUtf8();
    check(editedCode.contains("motor.SetMotor(") && studio::CommandBrowser::isHelpVisible(&window),
          "A click inserts the command with its help still open");

    auto chosen = sandbox.filePath("PD.robomost");
    const auto copyProject = copy.filePath("PD.robomost");
    const auto copyProgram = copy.filePath("PD.py");
    bool cancel = true;
    QString warning;
    QTimer dialogs;
    QObject::connect(&dialogs, &QTimer::timeout, &window, [&] {
        if (auto *picker = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
            if (cancel) { picker->reject(); return; }
            picker->setDirectory(sandbox.absolutePath());
            picker->selectFile(QFileInfo(chosen).fileName());
            QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
        } else if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            warning = message->text();
            message->reject();
        }
    });
    dialogs.start(20);
    auto *projectCopy = window.findChild<QAction *>("mainSaveProjectAsAction");
    check(projectCopy && projectCopy->isEnabled(), "The Project menu has an explicit Save Project As action");
    projectCopy->trigger();
    check(window.m_projectPath == project && contents(program) == originalCode && window.editor()->isModified(),
          "Cancelling Save Project As preserves the original and the pending edits");
    cancel = false;
    projectCopy->trigger();
    check(warning.isEmpty(), warning);
    check(window.m_projectPath == copyProject && window.activeProgramPath() == copyProgram &&
              contents(copyProgram) == editedCode && contents(copy.filePath("calibration.csv")) == "motor,1\n" &&
              window.m_programs.values().contains(copyProgram),
          "Save Project As opens the new project with the current edits, assets and rebased bindings");
    check(contents(project) == originalManifest && contents(program) == originalCode,
          "Save Project As leaves the old files byte-for-byte unchanged");
    window.openProject(project);
    check(window.m_projectPath == project && window.editor()->source().toUtf8() == originalCode,
          "Reopening the old project still shows the P regulator");

    const auto diagramPath = original.filePath("Regulator.rmdiagram");
    auto diagram = studio::BlocksEditor::emptyDiagram("E6", {});
    const auto originalDiagram = QJsonDocument(diagram).toJson();
    write(diagramPath, originalDiagram);
    window.openVisualProgram(diagramPath, "E6", false);
    auto *diagramEditor = window.activeDiagramEditor();
    check(diagramEditor && window.activeProgramPath() == diagramPath, "Open a diagram in the named project");
    diagram["codeLanguage"] = "c";
    diagramEditor->setProject(diagram);
    diagramEditor->setProperty("modified3D", true);
    chosen = sandbox.filePath("DiagramCopy.robomost");
    projectCopy->trigger();
    check(warning.isEmpty(), warning);
    check(window.m_projectPath == sandbox.filePath("DiagramCopy/DiagramCopy.robomost") &&
              QJsonDocument::fromJson(contents(sandbox.filePath("DiagramCopy/Regulator.rmdiagram")))
                      .object().value("codeLanguage") == "c" && contents(diagramPath) == originalDiagram,
          "Save Project As copies the entire project with the current diagram and preserves the original diagram");
}
}

void checkLegacyCopies(const QTemporaryDir &files) {
        studio::MainWindow legacyWindow;
        const auto fixtureDirectory = QDir(QString::fromUtf8(STUDIO_SOURCE_DIR) + "/tests/fixtures");
        const auto legacyBlocks = files.filePath("Legacy.zmblocks");
        check(QFile::copy(fixtureDirectory.filePath("zmrobo_v1_01_Forward.zmblocks"), legacyBlocks),
              "A legacy standalone block program is available");
        check(legacyWindow.openStandaloneProgram(legacyBlocks), "A legacy block program opens without a project");
        auto *blocks = qobject_cast<studio::BlocksEditor *>(legacyWindow.m_editors->currentWidget());
        check(blocks && blocks->project()["format"] == "zmrobo-blocks", "The original workspace uses the legacy format");
        const auto originalBytes = contents(legacyBlocks);
        save(legacyWindow);
        check(contents(legacyBlocks) == originalBytes, "Saving an unchanged legacy block program preserves its bytes");
        auto migrated = studio::BlocksEditor::emptyProject("E6");
        auto newWorkspace = migrated["workspace"].toObject();
        newWorkspace["xml"] = newWorkspace["xml"].toString().replace("y=\"55\"", "y=\"170\"");
        migrated["workspace"] = newWorkspace;
        blocks->setProject(migrated);
        check(!blocks->property("modified3D").toBool(), "A new snapshot has not emitted its delayed change notification");
        save(legacyWindow);
        check(legacyWindow.m_projectPath.isEmpty() &&
                  QJsonDocument::fromJson(contents(legacyBlocks)).object() == migrated,
              "Native Save updates the original legacy block file even before an edit notification");
        check(legacyWindow.openStandaloneProgram(legacyBlocks), "The updated block file reopens");
        blocks = qobject_cast<studio::BlocksEditor *>(legacyWindow.m_editors->currentWidget());
        check(blocks && blocks->project() == migrated, "Reopening preserves the saved workspace");

        const auto portableArchive = files.filePath("Embedded.robomost");
        check(QFile::copy(fixtureDirectory.filePath("block-project.robomost"), portableArchive),
              "An embedded block project is available");
        legacyWindow.openProject(portableArchive);
        check(legacyWindow.m_projectPath == portableArchive && legacyWindow.robotBlocksPageActive(),
              "Portable project opens its embedded block program");
        save(legacyWindow);
        QJsonObject portable;
        QString portableError;
        check(studio::ProjectBundle::open(portableArchive, files.filePath("LegacyUnpacked"), &portable, &portableError) &&
                  contents(portableArchive).startsWith("ROBOMST\n") && portable["blockProject"].isObject(),
              "Overwriting the portable project preserves its embedded blocks and original container format");
        const auto folderCopy = files.filePath("LegacyCopy/LegacyCopy.robomost");
        QTimer problems;
        QObject::connect(&problems,&QTimer::timeout,&legacyWindow,[&]{
            if(auto *error=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                qCritical()<<"Folder copy:"<<error->text();
                error->reject();
            }
        });
        problems.start(10);
        check(legacyWindow.writeFolderProject(folderCopy), "An embedded block project saves as a folder copy");
        legacyWindow.openProject(folderCopy);
        check(legacyWindow.m_projectPath == folderCopy && legacyWindow.robotBlocksPageActive() &&
                  legacyWindow.m_blocks->project() == portable["blockProject"].toObject(),
              "The folder copy reopens in the legacy block editor with the saved workspace");

        studio::MainWindow convertedWindow;
        convertedWindow.openProject(portableArchive);
        const auto fileBacked = QDir(convertedWindow.m_projectDir).filePath("assigned.zmblocks");
        const auto fileBackedProject = studio::BlocksEditor::emptyProject("EV3");
        write(fileBacked, QJsonDocument(fileBackedProject).toJson(QJsonDocument::Compact));
        const int assignedRobot = convertedWindow.m_contextRobot;
        check(convertedWindow.setRobotProgram2D(assignedRobot, fileBacked),
              "A legacy portable project can assign a file-backed program");
        save(convertedWindow);
        QJsonObject updatedManifest;
        const auto updatedFiles = files.filePath("LegacyUpdated");
        check(studio::ProjectBundle::open(portableArchive, updatedFiles, &updatedManifest, &portableError),
              "The overwritten legacy project still opens as a portable archive");
        auto programs = updatedManifest["programs"].toArray();
        auto assignment = programs.first().toObject();
        check(assignment["blockFile"] == "assigned.zmblocks" &&
                  !assignment.contains("file") &&
                  contents(QDir(updatedFiles).filePath("assigned.zmblocks")) == contents(fileBacked),
              "The portable archive records the file-backed program and exact file bytes");
        studio::MainWindow restoredWindow;
        restoredWindow.openProject(portableArchive);
        check(restoredWindow.robotProgramFile(restoredWindow.m_contextRobot).endsWith("/assigned.zmblocks") &&
                  restoredWindow.activeProgramPath() == restoredWindow.robotProgramFile(restoredWindow.m_contextRobot),
              "Reopening a legacy archive restores the same file to both the editor and the robot");
        assignment["blockFile"] = "../assigned.zmblocks";
        programs[0] = assignment;
        updatedManifest["programs"] = programs;
        check(!studio::ProjectBundle::save(files.filePath("Escaped.robomost"), updatedManifest, updatedFiles,
                  QDir(updatedFiles).entryList(QDir::Files), &portableError),
              "An archive cannot use a block program address outside its workspace");

}


int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir files;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("FolderWorkspace");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, files.path());
    QStandardPaths::setTestModeEnabled(true);
    QSettings().setValue("onboarding/enabled", false);

    try {
        if (app.arguments().contains("--project-copy")) {
            checkProjectCopy(QDir(files.path()));
            std::cout << "PASS project copy and command insertion with Help open\n";
            return 0;
        }
        if (app.arguments().contains("--zmrobo-folder-import")) {
            checkZmroboFolderImport(QDir(files.path()));
            std::cout << "PASS VS Code ZMROBO folder import, native save and relocatable project\n";
            return 0;
        }
        if (app.arguments().contains("--zm3d-save-as")) {
            checkImported3DProject(QDir(files.path()));
            std::cout << "PASS imported 3D model, field, editable program and portable Save As\n";
            return 0;
        }
        if (app.arguments().contains("--zm-modeless-ports")) {
            studio::MainWindow window;
            window.show();
            const auto program = files.filePath("PortsCopy.py");
            write(program, "import rcu\n");
            check(window.openStandaloneProgram(program), "Open a standalone E6 program");
            checkModelessZMPorts(window);
            checkModelessPortTarget(window, program, files.filePath("PortsCopyOther.py"));
            std::cout << "PASS E6 modeless ports, code copy/paste, height arrows and Cancel/Apply\n";
            return 0;
        }
#ifndef Q_OS_WIN
        if (app.arguments().contains("--legacy-copy")) {checkLegacyCopies(files);return 0;}
        if (!app.arguments().contains("--project-location"))
            checkZMDiagramHardware(files.filePath("DiagramHardware"));
        if (app.arguments().contains("--zm-diagram-hardware")) {
            return 0;
        }
#endif
        if (app.arguments().contains("--project-location")) {
            checkProgramTabs(files.filePath("TabRestore"));
            checkRenamedProject(QDir(files.path()));
            return 0;
        }
        checkProgramTabs(files.filePath("TabRestore"));
        checkProjectCopy(QDir(files.path()));
        checkZmroboFolderImport(QDir(files.path()));
        checkImported3DProject(QDir(files.path()));
        checkRenamedProject(QDir(files.path()));
        studio::MainWindow window;
        window.show();
        QString nextPath;
        QString robotController, robotChassis;
        QString unexpectedDialog;
        QString uploadRecoveryMessage;
        bool inspectProjectFamily = false, discardScene = false;
        QStringList projectControllers, diagramControllers;
        int compatibleCount = -1;
        QTimer dialogs;
        dialogs.setInterval(20);
        QObject::connect(&dialogs, &QTimer::timeout, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            if (auto *question=qobject_cast<QMessageBox *>(dialog); discardScene && question && question->button(QMessageBox::Discard)) {
                discardScene=false;
                question->button(QMessageBox::Discard)->click();
                return;
            }
            if (auto *file = qobject_cast<QFileDialog *>(dialog); file && !nextPath.isEmpty()) {
                const QFileInfo selected(file->directory(), nextPath);
                nextPath.clear();
                file->setDirectory(selected.absolutePath());
                file->selectFile(selected.fileName());
                if (auto *name = file->findChild<QLineEdit *>("fileNameEdit")) name->setText(selected.fileName());
                QMetaObject::invokeMethod(file, "accept", Qt::DirectConnection);
            } else if (auto *message = qobject_cast<QMessageBox *>(dialog);
                       message && message->objectName() == "pythonUploadRecovery" && !nextPath.isEmpty()) {
                uploadRecoveryMessage = message->text();
                if (auto *copy = message->findChild<QPushButton *>("savePythonUploadCopy")) copy->click();
                else dialog->reject();
            } else if (dialog->objectName() == "projectLanguageDialog") {
                auto *controller = dialog->findChild<QComboBox *>("projectController");
                auto *kind = dialog->findChild<QComboBox *>("projectProgramKind");
                if (inspectProjectFamily && controller && kind) {
                    for (int index = 0; index < controller->count(); ++index) {
                        controller->setCurrentIndex(index);
                        projectControllers << controller->currentData().toString();
                        if (kind->findData("diagram") >= 0) diagramControllers << controller->currentData().toString();
                    }
                    dialog->reject();
                    return;
                }
                if (controller && controller->findData("E6") >= 0 && kind) {
                    controller->setCurrentIndex(controller->findData("E6"));
                    const auto kindIndex = kind->findData("text");
                    if (kindIndex >= 0) {
                        kind->setCurrentIndex(kindIndex);
                        dialog->accept();
                        return;
                    }
                }
                unexpectedDialog = "Controller chooser lacks E6 or the requested program format";
                dialog->reject();
            } else if (dialog->objectName() == "choose2DRobot") {
                const auto *robots = dialog->findChild<QComboBox *>("compatible2DRobots");
                compatibleCount = robots ? robots->count() : -1;
                dialog->accept();
            } else if (dialog->objectName() == "addRobotDialog" && !robotController.isEmpty()) {
                auto *family = dialog->findChild<QComboBox *>("addRobotPlatform");
                auto *controller = dialog->findChild<QComboBox *>("addRobotController");
                auto *chassis = dialog->findChild<QComboBox *>("addRobotChassis");
                family->setCurrentIndex(family->findData(robotController == "UNO" ? "arduino" : "ev3"));
                controller->setCurrentIndex(controller->findData(robotController));
                chassis->setCurrentIndex(chassis->findData(robotChassis));
                dialog->accept();
            } else {
                const auto *message = qobject_cast<QMessageBox *>(dialog);
                unexpectedDialog = message ? message->text() : dialog->windowTitle();
                dialog->reject();
            }
        });
        dialogs.start();

        inspectProjectFamily = true;
        click(window, "homeZMROBO");
        check(projectControllers == QStringList{"E6", "M6", "E7"} && diagramControllers == projectControllers,
              "The ZMROBO home card offers only E6, M6 and E7, all with a flowchart option");
        projectControllers.clear();
        diagramControllers.clear();
        click(window, "homeCreateProject");
        check(projectControllers == QStringList{"EV3", "NXT", "SPIKE"} && diagramControllers == QStringList{"EV3", "SPIKE"},
              "The LEGO home card offers only LEGO controllers");
        inspectProjectFamily = false;

        const auto external = files.filePath("Independent.py");
        write(external, "import rcu\n");
        nextPath = external;
        click(window, "homeOpenProgram");
        check(unexpectedDialog.isEmpty() && window.currentSource() == external && window.m_projectPath.isEmpty(),
              "Standalone program opens directly in its original file");
        check(window.m_workspace->count() == 3 && window.m_workspace->isTabVisible(0) &&
                  window.m_workspace->currentIndex() == 0 && window.m_workspace->tabText(0) == "Код" &&
                  window.m_workspace->tabText(1) == "2D" && window.m_workspace->tabText(2) == "3D",
              "Opening a standalone program reveals and selects Code alongside the two model tabs");
        check(window.m_world->scene()["robots"].toArray().isEmpty() && robots3D(window).isEmpty(),
              "Opening source code leaves both robot rosters empty");
        {
            studio::MainWindow uploadWindow;
            const auto first = files.filePath("WriteValues.py");
            const auto parent = files.filePath("Reader");
            const auto second = QDir(parent).filePath("ReadValues.py");
            check(QDir().mkpath(parent), "Create the source fixture directory");
            write(first, "import rcu\n");
            write(second, "import sensor\n");
            check(uploadWindow.openStandaloneProgram(first), "Open the first upload tab");
            uploadWindow.openSource(second);
            auto *reader = uploadWindow.editor();
            reader->appendPlainText("# pending edit in another tab");
            const auto removedParent = files.filePath("Moved Reader");
            check(QDir().rename(parent, removedParent), "Make the second program's source path unavailable");

            uploadWindow.openSource(first);
            uploadWindow.editor()->appendPlainText("# current upload");
            QString uploadPath = uploadWindow.activeProgramPath(), uploadSource;
            check(uploadWindow.m_uploadAction->text().contains("WriteValues.py") &&
                  uploadWindow.readPythonUploadSource(uploadPath, uploadSource) && uploadPath == first &&
                  uploadSource.contains("# current upload") && reader->isModified() && unexpectedDialog.isEmpty(),
                  "Uploading the active tab saves its edits independently of the inaccessible background tab");

            uploadWindow.m_editors->setCurrentWidget(reader);
            const auto recovered = files.filePath("RecoveredReader.py");
            nextPath = recovered;
            uploadPath = uploadWindow.activeProgramPath();
            const bool recoveredUpload = uploadWindow.readPythonUploadSource(uploadPath, uploadSource);
            check(uploadRecoveryMessage.contains(QDir::toNativeSeparators(second)),
                  "Recovery names the original missing source path: " + uploadRecoveryMessage + " / " + unexpectedDialog);
            check(recoveredUpload && uploadPath == recovered && nextPath.isEmpty(),
                  "Recovery uses the newly chosen upload path: " + uploadPath + " / " + unexpectedDialog);
            check(contents(recovered).contains("# pending edit in another tab"),
                  "The upload copy preserves the missing file's in-memory source");
            check(uploadWindow.activeProgramPath() == second && reader->isModified(),
                  "Saving an upload copy keeps the original tab and its unsaved edits");
        }
        auto *code = window.editor();
        auto *toolbar = window.findChild<QWidget *>("codeToolbar");
        check(toolbar && toolbar->isVisible() && toolbar->mapTo(&window, toolbar->rect().bottomLeft()).y() <
                  code->mapTo(&window, code->rect().topLeft()).y(),
              "The robot toolbar is above the active code editor");
        for (const auto *name : {"codeStartRobot", "codeStopRobot", "codeUploadRobot"}) {
            auto *action = toolbar->findChild<QToolButton *>(name);
            check(action && action->isVisible() && action->iconSize() == QSize(24, 24) &&
                      !action->toolTip().isEmpty(), "Robot actions use large, labelled icons in the toolbar");
        }
        for (const auto *name : {"workspace2D", "workspace3D"}) {
            auto *control = window.findChild<QPushButton *>(name);
            check(control && control->isVisible(), "The shared mode controls allow transfer from the code workspace");
        }
        auto *minimapButton = toolbar->findChild<QToolButton *>("codeMinimapButton");
        const auto codeArea = code->viewport()->geometry();
        auto *map = code->findChild<QWidget *>("codeMinimap");
        check(minimapButton && minimapButton->isVisible() && map && map->isHidden(),
              "Navigation starts closed on a standalone program");
        minimapButton->click();
        check(map->isVisible() && code->viewport()->geometry() == codeArea && codeArea.contains(map->geometry()),
              "The toolbar opens the minimap over the code without reserving a column");
        minimapButton->click();
        window.editor()->appendPlainText("# standalone save");
        save(window);
        check(contents(external).contains("# standalone save") && window.m_projectPath.isEmpty() &&
                  QDir(files.path()).entryList({"*.robomost", "*.ev3field"}, QDir::Files).isEmpty(),
              "Ctrl+S on standalone source updates only that program");

        checkModelessZMPorts(window);
        save(window);
        const int bindingRobot = window.addBareRobot2D("E6", {});
        check(bindingRobot >= 0 && window.setRobotProgram2D(bindingRobot, external),
              "A configured standalone program can be attached to a new 2D robot");
        const auto attachedSensors = window.m_world->robotConfig(bindingRobot).value("sensors").toArray();
        check(attachedSensors.size() == 1 && attachedSensors.first().toObject().value("type") == "light" &&
                  attachedSensors.first().toObject().value("heightModules").toInt() == 3,
              "Binding the program installs the configured light sensor and height on the new robot");

        const auto recentBeforeDraft = QSettings().value("projects/recent").toStringList();
        // The freshly assigned 2D robot is a real project change. Discard it explicitly.
        discardScene = true;
        click(window, "workspaceNewProject");
        const auto draft = window.m_projectPath;
        discardScene=false;
        const auto draftSource = window.currentSource();
        check(unexpectedDialog.isEmpty() && studio::UserPaths::isDraftProject(draft) && window.editor() &&
                  QFileInfo(draftSource).absolutePath() == QFileInfo(draft).absolutePath() &&
                  window.programController(draftSource) == "E6" &&
                  QSettings().value("projects/recent").toStringList() == recentBeforeDraft,
              "Creating a project opens the E6 source in a draft without asking for a name or changing recents");
        nextPath = files.filePath("Practice.robomost");
        save(window);
        const auto manifest = window.m_projectPath;
        const auto program = window.currentSource();
        const QDir project(QFileInfo(manifest).absolutePath());
        check(unexpectedDialog.isEmpty() && nextPath.isEmpty() && manifest == files.filePath("Practice/Practice.robomost") &&
                  QFileInfo(program).absolutePath() == project.absolutePath() && window.programController(program) == "E6",
              QString("First Save places the named manifest and controller program in one folder (%1, %2, %3, %4)")
                  .arg(manifest, program, window.programController(program), unexpectedDialog));
        check(hasOnlyBasic2DRobot(window, "E6") && robots3D(window).isEmpty() && window.m_programs.isEmpty(),
              "A new project puts a matching controller with no sensors on 2D and leaves 3D and assignments empty");

        auto scene = window.m_world->scene();
        auto robot = studio::ZMRobotData::defaults("E6");
        robot["id"] = 0;
        robot["name"] = "Учебный E6";
        robot["x"] = 500;
        robot["y"] = 500;
        scene["robots"] = QJsonArray{robot};
        scene["description"] = "Площадка для урока";
        check(window.m_world->loadScene(scene), "A single compatible 2D robot can be placed");
        click(window, "workspace2D");
        check(unexpectedDialog.isEmpty() && compatibleCount == 1 && window.m_programs.value(0) == program,
              "Transfer requests a choice even for one 2D robot and assigns the existing program file");

        window.showCodePage();
        auto *model2D = window.findChild<QPushButton *>("workspace2D");
        auto *model3D = window.findChild<QPushButton *>("workspace3D");
        check(model2D && model3D && model2D->isVisible() && model3D->isVisible() &&
                  model2D->text() == "2D" && model3D->text() == "3D" && window.m_workspace->tabBar()->isHidden(),
              "The code page shows a single 2D and a single 3D control");
        check(window.editor() && window.currentSource() == program, "The bound program remains in the Code tab");
        auto *saveAs = window.findChild<QAction *>("mainSaveAsAction");
        check(saveAs && saveAs->isEnabled(), "Save As is available for a project program");
        const auto originalCode = contents(program);
        window.editor()->appendPlainText("# Unsaved edits survive removal of the source");
        const auto recoveredCode = window.editor()->source().toUtf8();
        check(QFile::remove(program), "The original project source can be removed externally");
        nextPath = files.filePath("Recovered.py");
        saveAs->trigger();
        check(unexpectedDialog.isEmpty() && nextPath.isEmpty() && !QFileInfo::exists(program) &&
                  contents(files.filePath("Recovered.py")) == recoveredCode,
              "Save As writes the current buffer to a selected path without recreating the original source");
        write(program, originalCode);
        const auto relocated = files.filePath("Relocated practice folder");
        check(QDir().rename(project.absolutePath(), relocated), "The active project's folder can be moved externally");
        nextPath = files.filePath("Recovered after folder moved.py");
        check(window.save3DProgram(window.editor(), true), "Save an independent copy of the active editor");
        check(unexpectedDialog.isEmpty() && nextPath.isEmpty() && !QFileInfo::exists(project.absolutePath()) &&
                  contents(files.filePath("Recovered after folder moved.py")) == recoveredCode,
              "Save As recovers the buffer even when the original source's parent directory has disappeared");
        check(window.currentSource() == program && window.m_projectPath == manifest &&
                  window.m_programs.value(0) == program && window.editor()->isModified(),
              "Saving a copy preserves the original project, robot binding, and unsaved buffer");
        check(QDir().rename(relocated, project.absolutePath()), "Restore the original project fixture");
        window.editor()->undo();
        window.editor()->appendPlainText("# latest editor text reaches 2D");
        click(window, "workspace2D");
        check(unexpectedDialog.isEmpty() && window.m_workspace->currentIndex() == 1 &&
                  window.m_programs.value(0) == program && contents(program).contains("# latest editor text reaches 2D") &&
                  model2D->isVisible() && model2D->isChecked() && window.m_workspace->tabBar()->isHidden(),
              "The 2D button saves pending changes and returns to the same robot");
        window.showCodePage();
        window.editor()->undo();
        check(window.saveSources(), "Restore the unchanged Python starter for the package assertions");

        const QJsonObject field3D{{"title", "3D площадка"}, {"version", 1}, {"bounds", QJsonArray{-4, -3.5, 8, 7}},
                                  {"start", QJsonArray{0, 0, 0}}, {"shapes", QJsonArray{}}, {"objects", QJsonArray{}}};
        const QJsonObject participant{{"id", "robot-1"}, {"name", "Учебный 3D E6"},
            {"options", QJsonObject{{"profile", "robot1"}}},
            {"program", QJsonObject{{"assigned", true}, {"reference", QJsonObject{{"path", program}}}}}};
        window.m_simulation3D->setProjectState({{"options", QJsonObject{{"fieldData", field3D},
            {"participants", QJsonArray{participant}}}}});
        check(contents(program) == studio::ZMRobotData::pythonStarter(), "New ZMROBO programs start with task1");
        window.showCodePage();
        window.editor()->appendPlainText("# latest editor text reaches 3D");
        click(window, "workspace3D");
        check(window.m_workspace->currentWidget() == window.m_simulation3D &&
                  window.m_simulation3D->boundRobotName(program) == "Учебный 3D E6" &&
                  contents(program).contains("# latest editor text reaches 3D"),
              "The 3D button saves pending changes and opens the same 3D binding");
        window.showCodePage();
        window.editor()->undo();
        check(window.saveSources(), "Restore the unchanged Python starter after testing 3D synchronization");
        window.open2D();
        window.setProgramCells(program, QJsonObject{{"1", 25.5}});
        check(window.m_world->robotConfig(0).value("cells").toObject().value("1").toDouble() == 25.5 &&
                  robots3D(window).first().toObject().value("cells").toObject().value("1").toDouble() == 25.5,
              "Editor memory changes reach both robot models");
        auto *memory = window.findChild<QWidget *>("robotMemoryGrid");
        check(memory && memory->findChildren<QLineEdit *>().size() == 64, "The memory panel has 64 editable fields");
        for (auto *field : memory->findChildren<QLineEdit *>()) {
            if (field->accessibleName() != "Ячейка 1") continue;
            field->setText("-8.5");
            QMetaObject::invokeMethod(field, "editingFinished");
        }
        check(window.programCells(program).value("1").toDouble() == -8.5 &&
                  robots3D(window).first().toObject().value("cells").toObject().value("1").toDouble() == -8.5,
              "Memory edited in 2D updates the program and 3D");
        window.m_simulation3D->programCellsEdited(program, QJsonObject{{"128", 5000}, {"156", 42}, {"157", 99}});
        check(window.programCells(program).value("128").toInt() == 5000 &&
                  window.programCells(program).value("156").toInt() == 42 && !window.programCells(program).contains("157") &&
                  window.m_world->robotConfig(0).value("cells").toObject().value("156").toInt() == 42,
              "Memory edited in 3D updates the program and 2D up to the last ZMROBO cell");
        const auto landState = window.m_simulation3D->projectState();
        auto waterState = landState;
        auto waterOptions = waterState.value("options").toObject();
        waterOptions["landParticipants"] = waterOptions.take("participants");
        waterOptions["participants"] = QJsonArray{};
        waterOptions["aqua"] = QJsonObject{{"active", true}};
        waterState["options"] = waterOptions;
        window.m_simulation3D->setProjectState(waterState);
        check(window.m_simulation3D->linkedProgramCells().value(program).value("128").toInt() == 5000,
              "With water open, an inactive land robot retains its linked program memory");
        window.m_simulation3D->setProgramCells(program, QJsonObject{{"128", 5001}});
        check(window.m_simulation3D->linkedProgramCells().value(program).value("128").toInt() == 5001,
              "Program memory changes also reach an inactive land robot while water is open");
        window.m_simulation3D->setProjectState(landState);
        save(window);
        const auto manifestBytes = contents(manifest);
        const auto record = QJsonDocument::fromJson(manifestBytes).object();
        const auto persistedCells = record.value("programMemory").toObject().value(project.relativeFilePath(program)).toObject();
        check(persistedCells.value("128").toInt() == 5000 && persistedCells.value("156").toInt() == 42,
              "Program memory including cell 156 is portable with the project");

        check(record["format"] == "robomost-folder-project" && record["version"] == 1 && !manifestBytes.contains(program.toUtf8()),
              "Manifest uses the unified format and stores relative program addresses");
        const auto saved2D = QJsonDocument::fromJson(contents(project.filePath("field-2d.ev3field"))).object();
        const auto saved3D = QJsonDocument::fromJson(contents(project.filePath("field-3d.json"))).object();
        check(saved2D["description"] == scene["description"] && saved2D["robots"].toArray().isEmpty() && saved3D == field3D,
              "Both polygon files are saved separately from robot configuration");

        click(window, "workspaceNewProject");
        check(unexpectedDialog.isEmpty() && studio::UserPaths::isDraftProject(window.m_projectPath) &&
                  window.m_projectPath != draft && window.m_programs.isEmpty() &&
                  hasOnlyBasic2DRobot(window, "E6") && robots3D(window).isEmpty() &&
                  window.m_world->robotConfig(0).value("name") != robot["name"],
              "Each new draft starts in its own folder with a fresh scene and assignments");
        nextPath = "Clean.robomost";
        save(window);
        check(unexpectedDialog.isEmpty() && nextPath.isEmpty() &&
                  window.m_projectPath == files.filePath("Clean/Clean.robomost") &&
                  !QFileInfo::exists(project.filePath("Clean")),
              "First Save defaults to a sibling folder of the previous named project");
        nextPath = manifest;
        click(window, "workspaceOpenProject");
        check(unexpectedDialog.isEmpty() && window.m_projectPath == manifest && window.currentSource() == program,
              QString("Opening a project restores the same source file and folder (%1, %2, %3)")
                  .arg(window.m_projectPath, window.currentSource(), unexpectedDialog));
        check(window.m_world->scene()["description"] == scene["description"] && window.m_programs.value(0) == program &&
                  robots3D(window).size() == 1 && window.m_simulation3D->boundRobotName(program) == "Учебный 3D E6" &&
                  window.m_simulation3D->projectState()["options"].toObject()["fieldData"].toObject() == field3D,
              "Reopening restores both polygon files and both same-file robot bindings");

        QSettings().remove("paths/projectParent"); // Simulate settings left by the earlier version.
        click(window, "workspaceNewProject");
        check(unexpectedDialog.isEmpty() && studio::UserPaths::isDraftProject(window.m_projectPath) &&
                  window.editor() && window.m_workspace->isTabVisible(0) && hasOnlyBasic2DRobot(window, "E6"),
              "Old location settings still allow a draft with a Code tab and a basic 2D robot");
        nextPath = "OldSettings.robomost";
        save(window);
        check(unexpectedDialog.isEmpty() && nextPath.isEmpty() &&
                  window.m_projectPath == files.filePath("OldSettings/OldSettings.robomost"),
              "First Save recognizes a sibling folder from older project location settings");
        window.m_workspace->setCurrentIndex(1);
        check(window.m_workspace->currentIndex() == 1 && window.m_workspace->isTabVisible(0),
              "The Code tab stays available on the 2D page of an open project");
        robotController = "EV3";
        robotChassis = "ev3-rally";
        click(window, "addFieldRobot");
        const auto rally = window.m_world->robotConfig(1);
        check(rally.value("profile") == "ev3-rally" && rally.value("sensors").toArray().isEmpty() &&
                  !rally.value("sensorPortProfiles").toObject().isEmpty(),
              "Manually adding Rally omits sensors and preserves its chassis sensor mounting profiles");
        robotController = "UNO";
        robotChassis = "arduino-uno";
        click(window, "addFieldRobot");
        const auto uno = window.m_world->robotConfig(2);
        const auto pins = uno.value("arduinoPins").toObject();
        check(uno.value("controller") == "UNO" && pins.value("leftEnable") == "D5" &&
                  !studio::UnoRobotGeometry::hasSonar(pins) && studio::UnoRobotGeometry::linePin(pins, 0).isEmpty() &&
                  window.m_world->arduinoSensors(2).value("distance").toDouble(-1.) == 0.,
              "Manually adding Uno keeps motor wiring and starts with its optional sensors disconnected");
        studio::World authoredUno;
        const int authoredRobot = authoredUno.addRobot(studio::UnoRobotGeometry::configuration(0));
        check(authoredRobot >= 0 &&
                  studio::UnoRobotGeometry::hasSonar(authoredUno.robotConfig(authoredRobot).value("arduinoPins").toObject()),
              "An existing Uno construction loaded outside the Add Robot flow keeps its default wiring");
        window.m_preset->setCurrentIndex(window.m_preset->findData("mazeBeginner"));
        click(window, "newFieldVariant");
        const auto firstVariant = window.m_world->scene().value("fieldProfile").toObject();
        click(window, "newFieldVariant");
        const auto secondVariant = window.m_world->scene().value("fieldProfile").toObject();
        check(firstVariant.value("id") == "mazeBeginner" && secondVariant.value("id") == "mazeBeginner" &&
                  firstVariant.value("seed").toInt() > 1 && secondVariant.value("seed") != firstVariant.value("seed"),
              "New Variant keeps the selected task and changes its actual field variant");

        checkLegacyCopies(files);
        for (const auto *controller : {"E6", "M6", "E7"}) {
            studio::MainWindow zmDiagramWindow;
            zmDiagramWindow.show();
            auto diagram = studio::BlocksEditor::emptyDiagram(QString::fromLatin1(controller));
            auto graph = diagram["main"].toObject();
            auto nodes = graph["nodes"].toArray();
            nodes.insert(1, QJsonObject{{"id", "motor"}, {"kind", "command"}, {"x", 168}, {"y", 120},
                {"fields", QJsonObject{{"commandId", "motor.SetMotor"}, {"args", QJsonArray{"1", "36"}}}}});
            nodes.insert(2, QJsonObject{{"id", "proof"}, {"kind", "text"}, {"x", 336}, {"y", 120},
                {"fields", QJsonObject{{"text", "print(\"ZM-diagram-2D-ok\")"}}}});
            graph["nodes"] = nodes;
            graph["edges"] = QJsonArray{QJsonObject{{"id", "enter"}, {"from", "start"}, {"to", "motor"}, {"output", "next"}},
                QJsonObject{{"id", "afterMotor"}, {"from", "motor"}, {"to", "proof"}, {"output", "next"}},
                QJsonObject{{"id", "exit"}, {"from", "proof"}, {"to", "end"}, {"output", "next"}}};
            diagram["main"] = graph;
            const auto path = files.filePath(QString("zm-diagram-%1.rmdiagram").arg(QString::fromLatin1(controller)));
            write(path, QJsonDocument(diagram).toJson());
            check(zmDiagramWindow.openStandaloneProgram(path) && hasOnlyBasic2DRobot(zmDiagramWindow, controller) &&
                      zmDiagramWindow.activeProgramPath() == path,
                  "Opening a ZMROBO diagram adds a matching robot and binds the original file");
            QString failure;
            const bool generatedOk = zmDiagramWindow.prepareImportedBlocks(&failure);
            check(generatedOk, QString("Generate ZMROBO diagram: %1").arg(failure));
            const auto generated = zmDiagramWindow.m_programs.value(zmDiagramWindow.m_contextRobot);
            check(generated.endsWith(".py") && contents(generated).contains("motor.SetMotor(1, 36)"),
                  "The 2D flowchart background compiler generates Python for the active ZMROBO controller");
            check(zmDiagramWindow.findChild<QAction *>("diagramMenu_exportPython")->isVisible() &&
                      !zmDiagramWindow.findChild<QAction *>("diagramMenu_exportCpp")->isVisible(),
                  "A Python diagram exposes its own export command");
            if (QString::fromLatin1(controller) == "E6") {
                zmDiagramWindow.open2D();
                zmDiagramWindow.m_output->clear();
                click(zmDiagramWindow, "simulationStart");
                QElapsedTimer timer;
                timer.start();
                while ((zmDiagramWindow.m_running || !zmDiagramWindow.m_output->toPlainText().contains("ZM-diagram-2D-ok")) &&
                       timer.elapsed() < 15000)
                    QApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 25);
                const auto log = zmDiagramWindow.m_output->toPlainText();
                check(!zmDiagramWindow.m_running && log.contains("ZM-diagram-2D-ok") && !log.contains("Traceback"),
                      QString("Generated E6 Python runs on the 2D model: %1").arg(log));
            }
        }

        studio::MainWindow diagramWindow;
        diagramWindow.show();
        auto diagram = studio::BlocksEditor::emptyDiagram();
        const auto diagramPath = files.filePath("start-in-place.rmdiagram");
        write(diagramPath, QJsonDocument(diagram).toJson());
        check(diagramWindow.openStandaloneProgram(diagramPath), "An EV3 diagram opens with a linked 2D robot");
        auto *diagramEditor = qobject_cast<studio::BlocksEditor *>(diagramWindow.m_editors->currentWidget());
        check(diagramEditor, "The diagram has an editable workspace");
        auto main = diagram["main"].toObject();
        auto nodes = main["nodes"].toArray();
        nodes.insert(1, QJsonObject{{"id", "edit"}, {"kind", "text"}, {"x", 168}, {"y", 120},
                                   {"fields", QJsonObject{{"text", "Wait(357)"}}}});
        main["nodes"] = nodes;
        main["edges"] = QJsonArray{QJsonObject{{"id", "enter"}, {"from", "start"}, {"to", "edit"}, {"output", "next"}},
                                   QJsonObject{{"id", "exit"}, {"from", "edit"}, {"to", "end"}, {"output", "next"}}};
        diagram["main"] = main;
        diagramEditor->setProject(diagram);
        diagramWindow.open2D();
        QApplication::processEvents();
        diagramWindow.m_canvas->zoomIn();
        diagramWindow.m_canvas->m_offset += QPointF(73, -54);
        const auto scale = diagramWindow.m_canvas->zoom();
        const auto offset = diagramWindow.m_canvas->m_offset;
        bool leftField = false;
        QObject::connect(diagramWindow.m_workspace, &QTabWidget::currentChanged, &diagramWindow,
                         [&](int index) { if (index != 1) leftField = true; });
        diagramWindow.m_builder->setDeveloperCompilerOverride(true);
        click(diagramWindow, "simulationStart");
        const auto generated = diagramWindow.m_programs.value(diagramWindow.m_contextRobot);
        check(!generated.isEmpty() && contents(generated).contains("Wait(357)") && contents(diagramPath).contains("Wait(357)"),
              "Start generates and saves the latest linked diagram in the background");
        QElapsedTimer waitForBuild;
        waitForBuild.start();
        while (diagramWindow.buildBusy() && waitForBuild.elapsed() < 15000)
            QApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 25);
        check(!diagramWindow.buildBusy() && !leftField && diagramWindow.m_canvas->zoom() == scale &&
                  diagramWindow.m_canvas->m_offset == offset && diagramWindow.m_workspace->currentIndex() == 1,
              "The linked diagram starts directly in 2D with its existing pan and zoom");
        diagramWindow.stop();

        diagramWindow.openWaterPolygons();
        check(diagramWindow.m_workspace->currentWidget() == diagramWindow.m_simulation3D &&
                  !diagramWindow.m_workspace->isTabVisible(1) && !diagramWindow.m_runAction->isVisible(),
              "The Water section provides no native 2D tab or 2D start action");
        diagramWindow.open3DProgram(diagramPath, "EV3", "robot-1", true);
        QApplication::processEvents();
        check(diagramWindow.editing3DProgram() &&
                  !diagramWindow.findChild<QPushButton *>("workspace2D")->isVisible() &&
                  diagramWindow.findChild<QPushButton *>("workspace3D")->isVisible() &&
                  !diagramWindow.findChild<QToolButton *>("codeDevicesPortsButton")->isVisible() &&
                  diagramWindow.findChild<QAction *>("devicesPortsAction")->isVisible(),
              "A diagram linked to Water keeps the native ports command and only the 3D model button");
        diagramWindow.transferCurrentProgram(false);
        diagramWindow.open2D();
        diagramWindow.runSimulation();
        diagramWindow.buildOnly();
        check(diagramWindow.editing3DProgram() && !diagramWindow.buildBusy(),
              "Opening and running 2D cannot leave the linked Water program editor");
        diagramWindow.m_stack->setCurrentIndex(0);
        diagramWindow.open2D();
        check(diagramWindow.m_workspace->currentIndex() == 1 && diagramWindow.m_workspace->isTabVisible(1) &&
                  !diagramWindow.m_simulation3D->waterOnly(),
              "An explicit return to Home makes the ordinary 2D workspace available again");

        std::cout << "Unified folder-workspace regression checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
