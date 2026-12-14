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
        QStringList failures;
        QString previousSession;
        QJsonObject previousProject;
        QMap<QString, QString> savedPrograms;
        // Folder projects own independent scenes. Exercise a fresh document for
        // every controller and keep all six saved projects for the final reopen.
        QSettings().setValue("onboarding/enabled",false);
        for (const auto &controller : QStringList{"EV3", "NXT", "SPIKE", "E6", "M6", "E7"}) {
            check(window.m_stack->currentIndex() == 0, "New project begins on home");
            const auto path = temporary.filePath(controller + ".robomost");
            const bool zm = QStringList{"E6", "M6", "E7"}.contains(controller);
            QString automationError;
            bool chosen=false;
            QTimer dialogs;
            dialogs.setInterval(10);
            QObject::connect(&dialogs, &QTimer::timeout, &window, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if(!dialog) return;
                if(auto *box=qobject_cast<QMessageBox *>(dialog)){
                    automationError=box->text();box->reject();return;
                }
                if(dialog->objectName()=="projectLanguageDialog") {
                    auto *choice=dialog->findChild<QComboBox *>("projectController");
                    auto *kind=dialog->findChild<QComboBox *>("projectProgramKind");
                    if (choice && kind && choice->findData(controller)>=0 && choice->findData("H")<0) {
                        choice->setCurrentIndex(choice->findData(controller));
                        kind->setCurrentIndex(kind->findData("blocks"));
                        if(kind->currentData()=="blocks") {chosen=true;dialog->accept();return;}
                    }
                } else if(auto *file=qobject_cast<QFileDialog *>(dialog)) {
                    file->setDirectory(temporary.path());
                    file->selectFile(QFileInfo(path).fileName());
                    if (auto *name=file->findChild<QLineEdit *>("fileNameEdit")) name->setText(QFileInfo(path).fileName());
                    QMetaObject::invokeMethod(file,"accept",Qt::DirectConnection);
                    return;
                }
                automationError=dialog->windowTitle();dialog->reject();
            });
            dialogs.start();
            auto *card=window.findChild<QPushButton *>(zm ? "homeZMROBO" : "homeCreateProject");
            check(card && card->isVisible(),"Family card is available");
            card->click();
            check(chosen && automationError.isEmpty(),"The real chooser creates a block project");
            auto *blocks=qobject_cast<studio::BlocksEditor *>(window.m_editors->currentWidget());
            check(blocks && blocks->isVisible(),"The file-backed blocks editor opens in Code");
            auto *transport=blocks->findChild<studio::BlocksWebView *>();
            check(transport,"A browser transport is attached");
            QObject::connect(blocks,&studio::BlocksEditor::errorOccurred,&dialogs,[&](const QString &error){failures.append(error);});
            const auto robots=window.m_world->scene()["robots"].toArray();
            check(robots.size()==1 && robots.first().toObject()["controller"]==controller,"Fresh draft has exactly the selected robot");
            const int actorId=robots.first().toObject()["id"].toInt(-1);
            const auto program=window.activeProgramPath();
            check(actorId>=0 && QFileInfo::exists(program) && window.programController(program)==controller,"The program has the correct controller identity");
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
            check(window.setRobotProgram2D(actorId,program) && window.m_blockProgramFiles.value(actorId)==program,"The assignment belongs to the selected robot");
            check(window.programCompatible(actorId) && window.m_workspace->currentIndex() == 0, "Matching blocks editor remains selected");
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
                check(window.grab().save(QDir(screenshots).filePath("controller-nxt-creation-100.png")), "NXT creation screenshot saves");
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
            // The incompatible assignment must stay unavailable to the model.
            check(window.m_blockProgramFiles.value(actorId)==program && !window.programCompatible(actorId),
                  "The original program stays bound while the selected controller is incompatible");
            const auto actionOutput = window.m_output->toPlainText();
            for (int i = 0; i < 4; ++i) { window.refreshConfiguration(); window.syncWorkspaceLanguage(); QApplication::processEvents(); }
            check(window.m_output->toPlainText() == actionOutput, "Configuration refresh does not repeat the explicit warning");
            check(window.m_world->replaceRobot(actorId, originalRobot, &robotError), "Original controller can be restored");
            window.refreshConfiguration(); window.syncWorkspaceLanguage();
            check(until([&] { return blocks->isReady(); }), "Original workspace resumes when its controller returns");
            check(window.programCompatible(actorId),"Compatible assignment resumes after restoring the robot");
            previousSession=blocks->m_documentSession;
            previousProject=project;
            window.saveProject();
            const auto saved=temporary.filePath(controller+"/"+controller+".robomost");
            check(automationError.isEmpty() && window.m_projectPath==saved && QFileInfo::exists(saved),"Save creates an independent named folder");
            auto *savedEditor=qobject_cast<studio::BlocksEditor *>(window.m_editors->currentWidget());
            check(savedEditor && savedEditor->project().value("controller")==controller,"The saved program retains its controller");
            check(window.m_blockProgramFiles.value(actorId)==window.activeProgramPath(),"Saving rebases the original block file assignment");
            savedPrograms.insert(controller,saved);
            QPointer<studio::BlocksEditor> retired=savedEditor;
            window.closeProjectToHome();
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            check(window.m_stack->currentIndex()==0 && automationError.isEmpty(),"Project closes back to home");
            check(!retired || !retired->isActive(),"Closing the project retires its embedded editor");
            check(failures.isEmpty(),"Closing previous controller adds no warnings");
        }
        check(savedPrograms.size()==6,"All six controller projects were saved separately");
        for (auto item=savedPrograms.cbegin();item!=savedPrograms.cend();++item) {
            window.openProject(item.value());
            auto *blocks=qobject_cast<studio::BlocksEditor *>(window.m_editors->currentWidget());
            check(blocks && until([&]{return blocks->isReady();}) && blocks->project()["controller"]==item.key() &&
                  !blocks->cppSource().isEmpty() && blocks->errors().isEmpty(),"Reopening resolves the matching generator and document");
            const auto robots=window.m_world->scene()["robots"].toArray();
            check(robots.size()==1 && robots.first().toObject()["controller"]==item.key(),"Reopening restores the isolated scene");
            window.closeProjectToHome();
        }
        qInfo() << "Actual home/controller/save/browser lifecycle checks:" << checks;
        return 0;
    } catch (const std::exception &error) {
        qCritical() << "Controller creation:" << error.what();
        return 1;
    }
}
