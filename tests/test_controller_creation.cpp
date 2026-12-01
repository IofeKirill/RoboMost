// Exercise the actual home card, controller chooser, save dialog and embedded
// document. A chooser-only check misses callbacks from the previous editor.
#include <QtWidgets>
#include <QtNetwork>
#include <QWebEngineView>
#define private public
#include "app/MainWindow.h"
#include "blocks/BlocksEditor.h"
#undef private
#include "app/ProjectBundle.h"
#include "blocks/BlocksWebView.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include <stdexcept>

namespace {
int checks = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
template<class F> bool until(F condition, int timeout = 15000) {
    QElapsedTimer clock; clock.start();
    while (!condition() && clock.elapsed() < timeout) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
    return condition();
}
}

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("ControllerCreation");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    try {
        studio::MainWindow window;
        window.resize(1350, 850); window.show();
        auto *blocks = window.findChild<studio::BlocksEditor *>();
        auto *transport = blocks->findChild<studio::BlocksWebView *>();
        QStringList failures;
        QObject::connect(blocks, &studio::BlocksEditor::errorOccurred, [&](const QString &error) { failures.append(error); });
        QString previousSession;
        QJsonObject previousProject;
        // Reuse the real window/browser and the same shared field after each
        // project closes. Every new controller adds its own mapped actor.
        QSet<int> createdActors;
        QStringList createdControllers;
        // NXT is intentionally immediately after EV3, matching the regression.
        for (const auto &controller : QStringList{"EV3", "NXT", "SPIKE", "E6", "M6", "E7"}) {
            check(window.m_stack->currentIndex() == 0, "New project begins on home");
            QMap<int, QJsonObject> priorActors;
            for (const auto &value : window.m_world->scene()["robots"].toArray()) {
                const int id = value.toObject()["id"].toInt();
                priorActors[id] = window.m_world->robotConfig(id);
            }
            const auto priorKinds = window.m_programKinds;
            const auto priorBlocks = window.m_blockProjects;
            const auto retainedActors = [&] {
                for (auto it = priorActors.cbegin(); it != priorActors.cend(); ++it)
                    if (window.m_world->robotConfig(it.key()) != it.value()) return false;
                return true;
            };
            const auto path = temporary.filePath(controller + ".robomost");
            int stage = 0;
            QString automationError;
            QTimer dialogs;
            dialogs.setInterval(10);
            QObject::connect(&dialogs, &QTimer::timeout, &window, [&] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    automationError = box->text(); box->done(QMessageBox::Cancel); return;
                }
                if (stage == 0) {
                    auto *dialog = window.findChild<QDialog *>("projectLanguageDialog");
                    if (!dialog || !dialog->isVisible()) return;
                    auto *choice = dialog->findChild<QComboBox *>("projectController");
                    const int index = choice ? choice->findData(controller) : -1;
                    if (index < 0 || choice->findData("H") >= 0) {
                        automationError = "Incorrect controller choices"; dialog->reject(); return;
                    }
                    choice->setCurrentIndex(index);
                    ++stage;
                    dialog->findChild<QPushButton *>("createBlocksProject")->click();
                } else if (stage == 1) {
                    auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                    if (!dialog) return;
                    // QFileDialog's asynchronous directory model may restore
                    // its suggested RobotProject filename after selectFile()
                    // returns. Enter the basename in the actual filename
                    // field and accept in the same event, after checking the
                    // exact path that the dialog is about to return.
                    dialog->setDirectory(QFileInfo(path).absolutePath());
                    dialog->selectFile(QFileInfo(path).fileName());
                    auto *fileName = dialog->findChild<QLineEdit *>("fileNameEdit");
                    if (fileName) fileName->setText(QFileInfo(path).fileName());
                    const auto selected = dialog->selectedFiles();
                    if (!fileName || selected.size() != 1 || QFileInfo(selected.first()).absoluteFilePath() != path) {
                        automationError = "Save dialog did not select the requested path: " + selected.join(", ");
                        dialog->reject(); return;
                    }
                    ++stage;
                    QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
                }
            });
            dialogs.start();
            const bool zm = QStringList{"E6", "M6", "E7"}.contains(controller);
            window.findChild<QPushButton *>(zm ? "homeZMROBO" : "homeCreateProject")->click();
            dialogs.stop();
            check(automationError.isEmpty() && stage == 2, "Home choice and save dialog complete");
            if (window.m_projectPath != path || !QFileInfo::exists(path))
                qCritical() << "SAVE PATH" << controller << "expected" << path << "actual" << window.m_projectPath
                            << "expected exists" << QFileInfo::exists(path) << "actual exists" << QFileInfo::exists(window.m_projectPath);
            check(window.m_projectPath == path && QFileInfo::exists(path), "Project saved at chosen path");
            const int actorId = window.m_contextRobot;
            check(actorId >= 0 && !priorActors.contains(actorId) && !createdActors.contains(actorId), "New controller receives a fresh mapped actor in the common field");
            createdActors.insert(actorId); createdControllers.append(controller);
            check(window.m_world->scene()["robots"].toArray().size() == priorActors.size() + 1 && retainedActors(), "Creating a controller retains all previous actors and their configurations");
            check(window.m_robotCombo->currentData().toInt() == actorId && window.m_programKinds.value(actorId) == "blocks", "Controller chooser, active robot and block program use the same mapped identity");
            bool retainedAssignments = true;
            for (auto it = priorKinds.cbegin(); it != priorKinds.cend(); ++it)
                retainedAssignments &= window.m_programKinds.value(it.key()) == it.value() && window.m_blockProjects.value(it.key()) == priorBlocks.value(it.key());
            check(retainedAssignments, "Creating another controller retains earlier block program assignments");
            check(window.m_kind == "blocks" && window.m_world->robotConfig(actorId)["controller"] == controller, "Selected controller owns the new project");
            check(blocks->project()["controller"] == controller, "Native starter workspace uses selected controller");
            if (!previousSession.isEmpty()) {
                // Delayed ready, fatal error and snapshot from a closed page
                // cannot initialize or overwrite the newly selected program.
                transport->messageReceived({{"type", "ready"}, {"documentSession", previousSession}});
                transport->messageReceived({{"type", "error"}, {"fatal", true}, {"message", "Old document error"}, {"documentSession", previousSession}});
                transport->messageReceived({{"type", "change"}, {"documentSession", previousSession},
                    {"revision", QString::number(blocks->m_revision)}, {"project", previousProject}, {"code", "old document code"}});
            }
            check(until([&] { return blocks->isReady() && !blocks->cppSource().isEmpty(); }), "Matching embedded editor becomes ready");
            check(blocks->errors().isEmpty() && failures.isEmpty(), "Creation and controller selection produce no diagnostics");
            check(window.programCompatible(actorId) && window.m_workspace->currentIndex() == 2, "Matching blocks editor remains selected");
            auto *view = blocks->findChild<QWebEngineView *>();
            check(view && view->url().fileName() == (zm ? "zmrobo.html" : controller == "NXT" ? "nxt.html" : controller == "SPIKE" ? "spike.html" : "index.html"), "Correct controller document is loaded");
            check(!blocks->m_documentSession.isEmpty() && blocks->m_documentSession != previousSession, "New document has a fresh transport identity");
            const auto screenshots = qEnvironmentVariable("STUDIO_TEST_SCREENSHOTS");
            if (!screenshots.isEmpty() && controller == "NXT") {
                QDir().mkpath(screenshots);
                // The ready snapshot precedes Chromium's first composited
                // frame. Wait for the actual dark editor rather than recording
                // the white native-browser placeholder in release notes.
                check(until([&] {
                    const auto frame = view->grab().toImage();
                    if (frame.isNull()) return false;
                    int painted = 0, samples = 0;
                    for (int y = frame.height()/16; y < frame.height(); y += qMax(1, frame.height()/8))
                        for (int x = frame.width()/16; x < frame.width(); x += qMax(1, frame.width()/8)) {
                            const auto color = frame.pixelColor(x, y); ++samples;
                            if (color.red() < 225 || color.green() < 225 || color.blue() < 225) ++painted;
                        }
                    return painted > samples / 4;
                }, 3000), "NXT browser paints before screenshot");
                check(window.grab().save(QDir(screenshots).filePath("controller-nxt-creation-021.png")), "NXT creation screenshot saves");
            }
            const auto source = blocks->cppSource();
            const auto project = blocks->project();
            auto foreign = studio::BlocksEditor::emptyProject(controller == "EV3" ? "NXT" : "EV3");
            transport->messageReceived({{"type", "change"}, {"documentSession", blocks->m_documentSession},
                {"revision", QString::number(blocks->m_revision)}, {"project", foreign}, {"code", "foreign code"}});
            check(blocks->project() == project && blocks->cppSource() == source, "Foreign controller snapshot cannot replace active project");
            // A manual controller change leaves the original workspace intact
            // without repeatedly reporting an attempted import.
            const auto originalRobot = window.m_world->robotConfig(actorId);
            auto otherRobot = zm ? studio::ZMRobotData::defaults(controller == "E6" ? "M6" : "E6")
                                 : studio::World::defaultScene("empty")["robots"].toArray().first().toObject();
            if (!zm) otherRobot["controller"] = controller == "EV3" ? "NXT" : "EV3";
            QString robotError;
            check(window.m_world->replaceRobot(actorId, otherRobot, &robotError), "Existing robot accepts a different supported controller");
            window.refreshConfiguration(); window.syncWorkspaceLanguage();
            QApplication::processEvents();
            check(!window.programCompatible(actorId) && blocks->project() == project && failures.isEmpty(), "Manual controller choice preserves old program without warning");
            const auto checkAction = [&](auto action) {
                const auto beforeAction = window.m_output->toPlainText();
                action();
                const auto afterAction = window.m_output->toPlainText();
                check(afterAction.size() > beforeAction.size() && afterAction.mid(beforeAction.size()).count("другого контроллера") == 1, "Explicit foreign-controller action warns once");
            };
            checkAction([&] { window.upload(); });
            checkAction([&] { window.compileProgram(); });
            checkAction([&] { window.runSimulation(); });
            if (zm) {
                checkAction([&] { window.runOnZMROBO(); });
                window.m_programKinds[actorId] = "cpp"; window.m_kind = "cpp";
                checkAction([&] { window.runOnZMROBO(); });
                window.m_programKinds[actorId] = "blocks"; window.m_kind = "blocks";
            }
            const auto actionOutput = window.m_output->toPlainText();
            for (int i = 0; i < 4; ++i) { window.refreshConfiguration(); window.syncWorkspaceLanguage(); QApplication::processEvents(); }
            check(window.m_output->toPlainText() == actionOutput, "Configuration refresh does not repeat the explicit warning");
            check(window.m_world->replaceRobot(actorId, originalRobot, &robotError), "Original controller can be restored");
            window.refreshConfiguration(); window.syncWorkspaceLanguage();
            check(until([&] { return blocks->isReady(); }), "Original workspace resumes when its controller returns");
            window.saveProject();
            QJsonObject saved; QString error;
            check(studio::ProjectBundle::open(path, temporary.filePath(controller + "-unpack"), &saved, &error), "Created bundle reopens");
            check(saved["blockProject"].toObject()["controller"] == controller, "Saved workspace preserves controller");
            check(saved["activeRobot"].toInt(-1) == actorId && saved["scene"].toObject()["robots"].toArray().size() == createdActors.size(), "Saved common project retains the mapped active controller and every earlier robot");
            check(retainedActors(), "Controller mismatch and restoration leave all other actors unchanged");
            previousSession = blocks->m_documentSession;
            previousProject = project;
            window.closeProjectToHome();
            check(window.m_stack->currentIndex() == 0, "Project closes back to home");
            check(window.m_world->scene()["robots"].toArray().size() == createdActors.size() && retainedActors(), "Closing the editor preserves the common field and its actors");
            auto *startup = blocks->findChild<QTimer *>("blocksStartupTimer");
            check(!blocks->isActive() && !blocks->isReady() && startup && !startup->isActive(), "Closing a project retires its hidden block loader and startup timer");
            transport->messageReceived({{"type", "error"}, {"fatal", true}, {"message", "Closed document error"}, {"documentSession", previousSession}});
            QMetaObject::invokeMethod(startup, "timeout", Qt::DirectConnection);
            QApplication::processEvents();
            check(window.m_output->toPlainText().isEmpty(), "An old page and timeout cannot add a warning after closing the project");
            check(failures.isEmpty(), "Closing previous controller adds no warnings");
        }
        QSet<QString> fieldControllers;
        for (const auto &value : window.m_world->scene()["robots"].toArray()) fieldControllers.insert(value.toObject()["controller"].toString());
        check(createdActors.size() == 6 && fieldControllers == QSet<QString>(createdControllers.cbegin(), createdControllers.cend()), "All six controller families remain together in the common field after their editors close");
        qInfo() << "Actual home/controller/save/browser lifecycle checks:" << checks;
        return 0;
    } catch (const std::exception &error) {
        qCritical() << "Controller creation:" << error.what();
        return 1;
    }
}
