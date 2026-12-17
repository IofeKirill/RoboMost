#include "arduino/CircuitWorkspace.h"
#include "arduino/ComponentCatalog.h"
#include "arduino/ComponentAppearance.h"
#include "arduino/ArduinoToolchain.h"
#include "arduino/CircuitConnectivity.h"
#include "app/UserPaths.h"
#include "editor/CodeEditor.h"
#include "ui/Theme.h"
#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QComboBox>
#include <QCompleter>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QElapsedTimer>
#include <QMessageBox>
#include <QPushButton>
#include <QLabel>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QMenu>
#include <QToolBar>
#include <QToolButton>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QJsonDocument>
#include <QJsonArray>
#include <QtMath>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QScrollBar>
#include <QSettings>
#include <QStyleOptionGraphicsItem>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QWheelEvent>
#include <QUndoStack>
#include <QDebug>
#include <cmath>

using namespace studio::arduino;
namespace {
int checks=0;
void check(bool condition,const char *message){++checks;if(!condition)qFatal("Circuit workspace: %s",message);}
void settle(){QApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QApplication::processEvents();}
QByteArray data(const CircuitWorkspace &w){return QJsonDocument(w.document().toJson()).toJson(QJsonDocument::Compact);}
bool completion(const studio::CodeEditor &e,const QString &word){const auto *model=e.findChild<QCompleter*>()->model();for(int i=0;i<model->rowCount();++i)if(model->index(i,0).data(Qt::UserRole).toString()==word)return true;return false;}
void key(QWidget *widget,int code,Qt::KeyboardModifiers modifiers=Qt::NoModifier){QKeyEvent event(QEvent::KeyPress,code,modifiers);QApplication::sendEvent(widget,&event);settle();}
void mouse(QGraphicsView *view,QEvent::Type type,QPointF scene,Qt::MouseButton button=Qt::NoButton,Qt::MouseButtons buttons=Qt::NoButton){const auto position=view->mapFromScene(scene);QMouseEvent event(type,QPointF(position),button,buttons,Qt::NoModifier);QApplication::sendEvent(view->viewport(),&event);settle();}
void click(QGraphicsView *view,QPointF scene,Qt::MouseButton button=Qt::LeftButton){mouse(view,QEvent::MouseButtonPress,scene,button,button);mouse(view,QEvent::MouseButtonRelease,scene,button);}
void wheelAt(QGraphicsView *view, int angle, const QPoint &point) {
    QWheelEvent event(QPointF(point), QPointF(view->viewport()->mapToGlobal(point)), QPoint(),
                      QPoint(0, angle), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(view->viewport(), &event);
    settle();
}
void wheel(QGraphicsView *view, int angle) { wheelAt(view, angle, view->viewport()->rect().center()); }
QGraphicsItem *item(QGraphicsView *view,const QString &kind,const QString &id={}){for(auto *p:view->scene()->items())if(p->data(0).toString()==kind&&(id.isEmpty()||p->data(1).toString()==id))return p;return nullptr;}
QImage renderPart(QGraphicsView *view, const QString &id) {
    auto *part = item(view, "circuitPart", id);
    if (!part) return {};
    const auto bounds = part->boundingRect().adjusted(-16, -16, 16, 16);
    QImage image((bounds.size() * 2).toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.scale(2, 2);
    painter.translate(-bounds.topLeft());
    QStyleOptionGraphicsItem style;
    part->paint(&painter, &style, nullptr);
    painter.end();
    return image;
}
PinDefinition pin(const QString &type,const QString &id){const auto *d=ComponentCatalog::find(type);if(d)for(const auto &p:d->pins)if(p.id==id)return p;return {};}
CircuitComponent component(const QString &id,const QString &type,QPointF position){CircuitComponent c;c.id=id;c.typeId=type;c.position=position;c.parameters=ComponentCatalog::find(type)->defaults;return c;}
void wire(CircuitDocument &d,const QString &a,const QString &ap,const QString &b,const QString &bp){CircuitWire w;w.id=QString::number(d.wires.size());w.from={a,ap};w.to={b,bp};d.wires.append(w);}

void clipboardChecks() {
    CircuitWorkspace workspace;
    workspace.resize(980, 720);
    auto *tabs = workspace.findChild<QTabWidget *>("arduinoSectionTabs");
    auto *view = workspace.findChild<QGraphicsView *>("circuitView");
    check(tabs && view, "Arduino clipboard fixture has a schematic canvas");
    tabs->setCurrentIndex(1);
    workspace.show();
    CircuitDocument original;
    original.components = {component("led", "led", {-200, -50}), component("res", "resistor", {100, -50}),
        component("junction", wireJunctionType, {-30, -50}), component("branch", wireJunctionType, {-30, 50}),
        component("other", "resistor", {100, 50})};
    wire(original, "led", "n", "junction", "j");
    wire(original, "junction", "j", "res", "a");
    wire(original, "junction", "j", "branch", "j");
    wire(original, "branch", "j", "other", "a");
    original.wires.first().route = {{-100, -50}};
    check(workspace.setDocument(original), "load a clipboard circuit with an intermediate junction and an external branch");
    settle();
    item(view, "circuitPart", "led")->setSelected(true);
    item(view, "circuitPart", "res")->setSelected(true);
    const auto beforeCopy = data(workspace);
    key(view->viewport(), Qt::Key_C, Qt::ControlModifier);
    check(data(workspace) == beforeCopy && !workspace.isModified() && !workspace.undoStack()->canUndo(),
          "Ctrl+C copies without changing the saved circuit or undo history");
    constexpr auto mimeType = "application/x-robomost-circuit-selection";
    const auto clipboard = QApplication::clipboard()->mimeData()->data(mimeType);
    check(!clipboard.isEmpty(), "Ctrl+C writes a circuit fragment to the clipboard");
    key(view->viewport(), Qt::Key_V, Qt::ControlModifier);
    const auto pasted = workspace.document();
    check(pasted.components.size() == 8 && pasted.wires.size() == 6,
          "Ctrl+V preserves selected nodes and internal wiring through the junction, excluding the external branch");
    const auto &pastedWire = pasted.wires[4];
    const auto offset = pasted.components[5].position - original.components[0].position;
    check(pastedWire.from.componentId == pasted.components[5].id && pastedWire.to.componentId == pasted.components[7].id &&
              pasted.wires[5].from.componentId == pasted.components[7].id && pasted.wires[5].to.componentId == pasted.components[6].id &&
              pastedWire.route == QList<QPointF>{original.wires[0].route.first() + offset},
          "pasted wires refer to new component IDs and translate their route with the selection");
    workspace.undoStack()->undo();
    check(data(workspace) == beforeCopy, "one undo removes the pasted circuit fragment");

    CircuitDocument newProject;
    newProject.boardId = "nano";
    newProject.sources["sketch.ino"] = "void setup() {}\nvoid loop() {}\n";
    check(workspace.setDocument(newProject), "switch to a different project before pasting");
    key(view->viewport(), Qt::Key_V, Qt::ControlModifier);
    check(workspace.document().components.size() == 3 && workspace.document().wires.size() == 2 &&
              workspace.document().boardId == newProject.boardId && workspace.document().sources == newProject.sources,
          "pasting into another project preserves that project's board and sources");
    key(view->viewport(), Qt::Key_D, Qt::ControlModifier);
    check(workspace.document().components.size() == 6 && workspace.document().wires.size() == 4 &&
              QApplication::clipboard()->mimeData()->data(mimeType) == clipboard,
          "Ctrl+D duplicates immediately without replacing the clipboard");
    auto *invalid = new QMimeData;
    invalid->setData(mimeType, "not valid JSON");
    QApplication::clipboard()->setMimeData(invalid);
    const auto beforeInvalidPaste = data(workspace);
    key(view->viewport(), Qt::Key_V, Qt::ControlModifier);
    check(data(workspace) == beforeInvalidPaste, "invalid clipboard data does not alter the circuit");
}

bool writeFixtureFile(const QString &path,const QByteArray &bytes){QFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size();}
QList<QJsonObject> peerCalls(const QString &path){
    QFile file(path);QList<QJsonObject> calls;if(!file.open(QIODevice::ReadOnly))return calls;
    for(const auto &line:file.readAll().split('\n')){const auto record=QJsonDocument::fromJson(line).object();if(!record.isEmpty())calls.append(record);}return calls;
}
bool awaitCondition(const std::function<bool()> &ready,int timeout=4000){
    if(ready())return true;QEventLoop loop;QTimer poll,deadline;deadline.setSingleShot(true);
    QObject::connect(&poll,&QTimer::timeout,&loop,[&]{if(ready())loop.quit();});QObject::connect(&deadline,&QTimer::timeout,&loop,&QEventLoop::quit);
    poll.start(5);deadline.start(timeout);loop.exec();return ready();
}
void drainQueuedActions(){QEventLoop loop;QTimer::singleShot(60,&loop,&QEventLoop::quit);loop.exec();settle();}
enum class FileChoice {Accept,Cancel,DeclineOverwrite};
struct FileDialogObservation {bool seen=false,overwrite=false,allFiles=false;QString defaultSuffix,initialDirectory;};
FileDialogObservation chooseFile(QAction *action,const QString &target,FileChoice choice=FileChoice::Accept,bool allFiles=false){
    FileDialogObservation observation;QTimer driver,deadline;deadline.setSingleShot(true);bool prepared=false,declined=false;QElapsedTimer selectionAge;
    QObject::connect(&driver,&QTimer::timeout,[&]{
        if(auto *question=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){
            observation.overwrite=true;if(choice==FileChoice::DeclineOverwrite){if(auto *no=question->button(QMessageBox::No)){declined=true;no->click();}else question->reject();}
            else qFatal("Unexpected file question for %s: %s",qPrintable(target),qPrintable(question->text()));return;
        }
        if(auto *dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())){
            if(!observation.seen)observation.initialDirectory=dialog->directory().absolutePath();
            observation.seen=true;observation.defaultSuffix=dialog->defaultSuffix();
            if(choice==FileChoice::Cancel||declined){dialog->reject();return;}
            const auto info=QFileInfo(target);const auto directory=info.absolutePath();
            if(!prepared){
                if(allFiles){for(const auto &filter:dialog->nameFilters())if(filter.contains("(*)")){dialog->selectNameFilter(filter);observation.allFiles=true;break;}}
                dialog->setDirectory(directory);dialog->selectFile(info.fileName());prepared=true;selectionAge.start();return;
            }
            // QFileSystemModel loads the chosen directory asynchronously. Let
            // that selection settle, then verify the exact target before the
            // real accept/overwrite path rather than accepting a stale file.
            if(selectionAge.elapsed()<100)return;
            QString expected=info.absoluteFilePath();if(info.suffix().isEmpty()&&dialog->acceptMode()==QFileDialog::AcceptSave&&!dialog->defaultSuffix().isEmpty())expected+='.'+dialog->defaultSuffix();
            const auto selected=dialog->selectedFiles();
            if(dialog->directory().absolutePath()!=directory||selected.size()!=1||QFileInfo(selected.first()).absoluteFilePath()!=expected){
                if(dialog->directory().absolutePath()!=directory)dialog->setDirectory(directory);
                dialog->selectFile(info.fileName());if(auto *name=dialog->findChild<QLineEdit*>("fileNameEdit"))name->setText(info.fileName());selectionAge.restart();return;
            }
            qInfo()<<"File dialog target verified"<<target<<selected;
            selectionAge.restart();QTimer::singleShot(0,dialog,[dialog,expected]{const auto current=dialog->selectedFiles();if(current.size()==1&&QFileInfo(current.first()).absoluteFilePath()==expected)QMetaObject::invokeMethod(dialog,"accept",Qt::DirectConnection);});
        }
    });
    QObject::connect(&deadline,&QTimer::timeout,[&]{const auto *modal=QApplication::activeModalWidget();auto *dialog=qobject_cast<const QFileDialog*>(modal);auto *question=qobject_cast<const QMessageBox*>(modal);qFatal("File dialog automation timed out: target=%s modal=%s selected=%s question=%s",qPrintable(target),modal?modal->metaObject()->className():"none",qPrintable(dialog?dialog->selectedFiles().join('|'):QString()),qPrintable(question?question->text():QString()));});driver.start(10);deadline.start(5000);action->trigger();driver.stop();deadline.stop();settle();return observation;
}

// A copied test executable acts as a CLI transport peer. It never opens COM6:
// monitor blocks until killed, compile creates isolated mock artifacts, and
// upload records its validated arguments. The real ArduinoToolchain process,
// manifest, cancellation and UI queue paths remain in use.
int monitorUploadPeer(QCoreApplication &app){
    const auto arguments=app.arguments().mid(1);auto option=[&](const QString &name){const auto index=arguments.indexOf(name);return index>=0&&index+1<arguments.size()?arguments[index+1]:QString();};
    QFile configuration(option("--config-file"));if(!configuration.open(QIODevice::ReadOnly))return 80;
    const auto settings=QJsonDocument::fromJson(configuration.readAll()).object();if(!settings.value("robomostUiTransportPeer").toBool())return 81;
    const QString operation=arguments.contains("compile")?"compile":arguments.contains("upload")?"upload":arguments.contains("monitor")?"monitor":arguments.contains("board")&&arguments.contains("list")?"boards":QString();
    QJsonArray recordedArguments;for(const auto &argument:arguments)recordedArguments.append(argument);
    QFile log(settings.value("log").toString());if(!log.open(QIODevice::WriteOnly|QIODevice::Append))return 82;
    log.write(QJsonDocument(QJsonObject{{"operation",operation},{"arguments",recordedArguments}}).toJson(QJsonDocument::Compact)+'\n');log.close();
    QTextStream out(stdout);
    if(operation=="monitor"){
        out<<"Mock board message on COM6\n";out.flush();QTimer::singleShot(5000,&app,&QCoreApplication::quit);return app.exec();
    }
    if(operation=="compile"){
        const auto build=option("--build-path"),exported=option("--output-dir");
        if(!exported.isEmpty()&&QDir(build).absolutePath()==QDir(exported).absolutePath()){out<<"{\"error\":\"EEP self-copy rejected\"}\n";return 83;}
        const auto name=QFileInfo(arguments.last()).fileName();
        if(!QDir().mkpath(build)||!writeFixtureFile(QDir(build).filePath(name+".ino.elf"),"mock ELF for transport test\n")||
           !writeFixtureFile(QDir(build).filePath(name+".ino.hex"),":00000001FF\n")||!writeFixtureFile(QDir(build).filePath(name+".ino.eep"),":00000001FF\n"))return 84;
    }else if(operation=="upload"){
        if(!QFileInfo(option("--input-file")).isFile()||option("--port")!="COM6"||!arguments.contains("--verify"))return 85;
    }else if(operation=="boards"){
        out<<"{\"detected_ports\":[{\"port\":{\"address\":\"COM6\",\"protocol\":\"serial\"},\"matching_boards\":[{\"name\":\"Test Uno\"}]}]}\n";return 0;
    }else return 86;
    out<<"{\"transportPeer\":true}\n";return 0;
}

void monitorUploadHandoffChecks(const QString &temporary){
    const auto sdk=QDir(temporary).filePath(QString::fromUtf8("SDK для проверки загрузки"));check(QDir().mkpath(QDir(sdk).filePath("bin")),"monitor/upload fixture SDK directory is available");
    const auto peer=QDir(sdk).filePath("bin/arduino-cli"
#ifdef Q_OS_WIN
        ".exe"
#endif
    );
    check(QFile::copy(QCoreApplication::applicationFilePath(),peer),"stage native CLI peer without using a serial device");QFile::setPermissions(peer,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);
    const auto configuration=QDir(sdk).filePath("arduino-cli.yaml");
    const auto previousSdk=qgetenv("ROBOMOST_ARDUINO_SDK"),previousPath=qgetenv("PATH");const bool sdkWasSet=qEnvironmentVariableIsSet("ROBOMOST_ARDUINO_SDK");
    const auto previousSetting=QSettings().value("Arduino/sdkRoot");const bool settingWasSet=QSettings().contains("Arduino/sdkRoot");
    qputenv("ROBOMOST_ARDUINO_SDK",sdk.toUtf8());qputenv("PATH",QDir::toNativeSeparators(QCoreApplication::applicationDirPath()).toLocal8Bit()+QDir::listSeparator().toLatin1()+previousPath);
    enum class Cancel {None,Stop,Source,Port};
    int scenario=0;
    for(const auto phase:QStringList{"success","monitor","compile"})for(const auto cancel:{Cancel::None,Cancel::Stop,Cancel::Source,Cancel::Port}){
        if((phase=="success")!=(cancel==Cancel::None))continue;
        const auto log=QDir(temporary).filePath(QStringLiteral("monitor-upload-%1.jsonl").arg(++scenario));
        check(writeFixtureFile(configuration,QJsonDocument(QJsonObject{{"robomostUiTransportPeer",true},{"log",log}}).toJson()),"configure isolated UI transport peer");
        CircuitWorkspace workspace;workspace.resize(1100,780);workspace.show();settle();auto *tool=workspace.toolchain();check(tool->available()&&!tool->initializing(),"UI uses the isolated CLI service fixture");
        check(workspace.setSourceFile("sketch.ino","void setup(){pinMode(13,OUTPUT);}\nvoid loop(){digitalWrite(13,HIGH);}\n"),"transport scenario has current source code");
        auto *ports=workspace.findChild<QComboBox*>("arduinoPort");auto *connect=workspace.findChild<QAction*>("arduinoConnect");auto *messages=workspace.findChild<QAction*>("arduinoOpenMessages");auto *upload=workspace.findChild<QAction*>("arduinoUpload");auto *stop=workspace.findChild<QAction*>("circuitStop");
        bool discovered=false,uploaded=false,cancelledAtGap=false,monitorWasCancelled=false;QList<QString> completed;
        const auto observation=QObject::connect(tool,&ArduinoToolchain::completed,&workspace,[&](const QString &operation,bool success,const QJsonObject &result){
            completed.append(operation);if(operation=="boards")discovered=success;if(operation=="upload")uploaded=success;
            if(operation=="monitor")monitorWasCancelled=result.value("cancelled").toBool();
            if(operation!=phase||cancel==Cancel::None||cancelledAtGap)return;
            cancelledAtGap=true;
            // The production slot has queued the next action. Inject a user
            // edit before that queued action can run, at the real signal edge.
            if(cancel==Cancel::Stop)stop->trigger();
            else if(cancel==Cancel::Source)workspace.setSourceFile("sketch.ino","void setup(){}\nvoid loop(){delay(7);}\n");
            else ports->setCurrentText("COM7");
        });
        connect->trigger();check(awaitCondition([&]{return discovered&&!tool->busy();}),"child-facing Connect discovers a port through the real service");check(ports->currentText()=="COM6","discovery selects the discovered COM6 address");
        messages->trigger();check(awaitCondition([&]{return tool->monitoring()&&workspace.findChild<QPlainTextEdit*>("arduinoMonitor")->toPlainText().contains("Mock board message");}),"opening messages starts a live blocking monitor process");
        upload->trigger();
        if(cancel==Cancel::None){
            check(awaitCondition([&]{return uploaded&&!tool->busy();}),"Upload from an open monitor closes it, compiles, and reaches the uploader");
            const auto calls=peerCalls(log);QStringList operations;for(const auto &call:calls)operations.append(call.value("operation").toString());
            check(operations==QStringList{"boards","monitor","compile","upload"}&&monitorWasCancelled,"monitor shutdown precedes exactly one compile and one upload");
            const auto arguments=calls.last().value("arguments").toArray();check(arguments.contains("COM6")&&arguments.contains("arduino:avr:uno")&&arguments.contains("--verify"),"UI handoff retains selected board, port and verification");
            check(workspace.findChild<QLabel*>("circuitStatus")->text().contains(QString::fromUtf8("загружена")),"successful upload has a clear child-facing confirmation");
        }else{
            check(awaitCondition([&]{return cancelledAtGap&&!tool->busy();}),"fault injection occurs at the actual monitor/compile completion boundary");drainQueuedActions();
            check(!tool->busy(),"cancelled queued handoff cannot leave a new CLI process running");
            const auto calls=peerCalls(log);QStringList operations;for(const auto &call:calls)operations.append(call.value("operation").toString());
            check(!uploaded&&!operations.contains("upload"),"Stop, source edit and port edit each prevent queued physical upload");
            check(operations==(phase=="monitor"?QStringList{"boards","monitor"}:QStringList{"boards","monitor","compile"}),"cancelled monitor-resume never compiles, and cancelled compile-resume never invokes uploader");
        }
        QObject::disconnect(observation);tool->stop();check(awaitCondition([&]{return !tool->busy();}),"transport scenario releases its process and port");
    }
    if(sdkWasSet)qputenv("ROBOMOST_ARDUINO_SDK",previousSdk);else qunsetenv("ROBOMOST_ARDUINO_SDK");qputenv("PATH",previousPath);
    if(settingWasSet)QSettings().setValue("Arduino/sdkRoot",previousSetting);else QSettings().remove("Arduino/sdkRoot");
}
}
int main(int argc,char **argv){
    if(QFileInfo(QString::fromLocal8Bit(argv[0])).completeBaseName()=="arduino-cli"){QCoreApplication peer(argc,argv);return monitorUploadPeer(peer);}
    QApplication app(argc,argv);QTemporaryDir temporary;check(temporary.isValid(),"temporary files available");
    app.setOrganizationName("RoboMostCircuitTests");app.setApplicationName("CircuitWorkspace");QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temporary.path());QSettings::setDefaultFormat(QSettings::IniFormat);
    studio::Theme::apply(false);
    clipboardChecks();
    CircuitWorkspace w;w.resize(1450,980);w.show();settle();
    {
        auto *save = w.findChild<QAction *>("circuitSave");
        auto *copy = w.findChild<QAction *>("circuitSaveAs");
        check(save && copy, "Arduino provides both save commands");
        const auto fresh = chooseFile(save, {}, FileChoice::Cancel);
        check(fresh.seen && fresh.initialDirectory == studio::UserPaths::rootDirectory(),
              "First Arduino save opens the RoboMost folder in Documents");
        QSettings().setValue("paths/programs", temporary.path());
        const auto configured = chooseFile(copy, {}, FileChoice::Cancel);
        check(configured.seen && configured.initialDirectory == temporary.path() && w.projectPath().isEmpty(),
              "Save As for an unsaved circuit follows the configured program folder");
        QSettings().remove("paths/programs");
    }
    auto *category=w.findChild<QComboBox*>("componentCategory");check(category&&category->itemData(1).toString()=="Платы","boards are first category after all components");
    check(!w.isModified(),"new blank document is clean");
    auto *sections=w.findChild<QTabWidget*>("arduinoSectionTabs");auto *sources=w.findChild<QTabWidget*>("arduinoSources");
    check(sections&&sections->count()==2&&sections->currentIndex()==0,"two separate workspace pages start with Code");
    check(sections->tabText(0)==QString::fromUtf8("Код")&&sections->tabText(1)==QString::fromUtf8("Сборка схемы"),"workspace tabs describe code and circuit assembly");
    auto *editor=w.findChild<studio::CodeEditor*>("arduinoEditor_sketch.ino");check(editor&&editor->isVisible(),"full Arduino code editor is initially visible");
    auto *navigation = w.findChild<QPushButton *>("arduinoCodeMinimap");
    check(navigation && navigation->isVisible() && !editor->minimapVisible(),
          "Arduino keeps an on-demand minimap above the code");
    navigation->click();
    check(editor->minimapVisible(), "The Arduino navigation button opens the minimap");
    navigation->click();
    check(completion(*editor,"digitalWrite")&&completion(*editor,"pinMode"),"Arduino API completion is available");
    check(!completion(*editor,"SetMotorSpeed")&&!completion(*editor,"ScreenText")&&!completion(*editor,"def"),"robot and Python API do not leak into Arduino C++");
    auto *view=w.findChild<QGraphicsView*>("circuitView");check(view&&!view->isVisible(),"assembly canvas is on its own hidden page");
    auto *cards=w.findChild<QListWidget*>("componentCards");check(cards&&cards->count()>15,"implemented components have a thumbnail catalogue");
    for(int i=0;i<cards->count();++i){const auto *d=ComponentCatalog::find(cards->item(i)->data(Qt::UserRole).toString());check(d&&d->implemented&&d->catalogVisible&&!cards->item(i)->icon().isNull(),"catalogue cards have supplied available models and images");}
    check(w.addComponent("not-a-component",{}).isEmpty(),"unknown placeholders cannot be added from UI API");
    check(cards->dragEnabled()&&cards->dragDropMode()==QAbstractItemView::DragOnly,"catalogue offers direct dragging of components onto the canvas");
    for(const auto &entry:QList<QPair<QString,QString>>{{"arduinoCompile",QString::fromUtf8("Проверить код")},{"circuitSimulate",QString::fromUtf8("Загрузить на виртуальную модель")},{"arduinoUpload",QString::fromUtf8("Загрузить на плату")},{"circuitStop",QString::fromUtf8("Остановить модель")},{"arduinoConnect",QString::fromUtf8("Подключить плату")}}){const auto *action=w.findChild<QAction*>(entry.first);check(action&&action->text()==entry.second,"primary actions use clear full child-facing names");}
    check(w.findChild<QLabel*>("arduinoBoardLabel")&&w.findChild<QLabel*>("arduinoPortLabel"),"board and COM-port selectors are explicitly labelled");
    bool sdkVisible=false;for(const auto *bar:w.findChildren<QToolBar*>())for(const auto *action:bar->actions())sdkVisible|=action->text()=="SDK";check(!sdkVisible,"technical SDK controls are absent from the child-facing toolbars");
    sections->setCurrentIndex(1);settle();check(view->isVisible()&&!editor->isVisible(),"assembly gets full canvas while sources remain alive");
    {
        auto *cols=w.findChild<QToolButton*>("componentColumns");
        check(cols&&cols->menu()&&cols->menu()->actions().size()==4,"2 to 5 components per row");
        int prev=10000;
        for(auto *choice:cols->menu()->actions()){
            choice->trigger();settle();
            const int n=choice->data().toInt();
            check(cards->iconSize().width()<prev&&cards->gridSize().width()==cards->viewport()->width()/n,"responsive palette column width");
            check(cards->visualItemRect(cards->item(n-1)).top()==cards->visualItemRect(cards->item(0)).top()&&
                  cards->visualItemRect(cards->item(n)).top()>cards->visualItemRect(cards->item(0)).top(),"expected number of cards actually rendered per row");
            prev=cards->iconSize().width();
        }
        cols->menu()->actions().first()->trigger();settle();
        auto *log=w.findChild<QPlainTextEdit*>("arduinoLog");
        auto *monitor=w.findChild<QPlainTextEdit*>("arduinoMonitor");
        auto *clear=w.findChild<QToolButton*>("clearArduinoLog");
        check(log&&monitor&&clear,"clear build log control");
        log->appendPlainText("build");monitor->appendPlainText("serial");
        clear->click();check(log->toPlainText().isEmpty()&&monitor->toPlainText().endsWith("serial"),"clear only build messages");
        log->appendPlainText("next");check(log->toPlainText()=="next","log accepts new output");log->clear();monitor->clear();
    }
    const auto resistor=w.addComponent("resistor",{-360,-30});const auto source=w.addComponent("voltage-source",{-300,-190});const auto breadboard=w.addComponent("breadboard-mini",{40,10});settle();
    check(!resistor.isEmpty()&&!source.isEmpty()&&!breadboard.isEmpty(),"working components place from catalogue");
    view->fitInView(view->scene()->itemsBoundingRect().adjusted(-90,-140,90,80),Qt::KeepAspectRatio);settle();
    key(view,Qt::Key_Escape);
    auto *resistorItem=item(view,"circuitPart",resistor);check(resistorItem,"resistor has a selectable physical graphic");
    check(resistorItem->boundingRect().width()<80,"resistor size is proportionate to breadboard pitch");
    const auto corner=resistorItem->boundingRect().topLeft()+QPointF(.2,.2);
    check(!resistorItem->shape().contains(corner),"empty rectangle around a part does not capture the mouse");
    const auto start=w.document().pinPosition({resistor,"a"});
    click(view,start);auto *preview=dynamic_cast<QGraphicsPathItem*>(item(view,"wirePreview"));check(preview,"clicking a contact begins a live wire preview");
    const QPointF cursor(-80,-135);mouse(view,QEvent::MouseMove,cursor);preview=dynamic_cast<QGraphicsPathItem*>(item(view,"wirePreview"));
    check(preview&&QLineF(preview->path().currentPosition(),QPointF(-80,-140)).length()<11,"wire end follows the moving cursor");
    const auto e=w.document().pinPosition({breadboard,"E4"}),f=w.document().pinPosition({breadboard,"F4"});const auto bend=(e+f)/2;
    click(view,bend);check(w.document().wires.isEmpty()&&item(view,"wirePreview"),"click in the breadboard channel adds a bend without finishing");
    const QPointF nextBend(-160, 100);
    mouse(view, QEvent::MouseMove, nextBend);
    const auto zoomPoint = view->mapFromScene(nextBend);
    const auto sceneAnchor = view->mapToScene(zoomPoint);
    const auto pendingPath = preview->path();
    const auto initialZoom = view->transform().m11();
    wheelAt(view, 120, zoomPoint);
    check(view->transform().m11() > initialZoom &&
              (view->mapFromScene(sceneAnchor) - zoomPoint).manhattanLength() <= 2,
          "zooming in while routing keeps the circuit under the pointer");
    wheelAt(view, -120, zoomPoint);
    check(std::abs(view->transform().m11() - initialZoom) < .001 &&
              (view->mapFromScene(sceneAnchor) - zoomPoint).manhattanLength() <= 2,
          "zooming out while routing keeps the circuit under the pointer");
    check(item(view, "wirePreview") == preview && preview->path() == pendingPath && w.document().wires.isEmpty(),
          "zooming leaves the active wire and its routed bends intact");
    click(view, nextBend);
    const auto end = w.document().pinPosition({source, "p"});
    click(view, end);
    check(w.document().wires.size()==1&&!item(view,"wirePreview"),"final contact completes the wire and clears the preview");
    {
        const auto wireId=w.document().wires.first().id;auto *wireGraphic=item(view,"circuitWire",wireId);resistorItem=item(view,"circuitPart",resistor);
        check(wireGraphic&&wireGraphic->zValue()>resistorItem->zValue(),"wire graphics are layered above component bodies");
        view->scene()->clearSelection();wireGraphic->setSelected(true);settle();
        auto *blue=w.findChild<QToolButton*>("wireColor_2687dc");check(blue&&blue->isVisible(),"wire colour is selected from inline ready-made colour swatches");blue->click();settle();
        check(w.document().wires.first().color==QColor("#2687dc"),"clicking a wire swatch immediately changes the saved wire colour");
        wireGraphic=item(view,"circuitWire",wireId);const auto box=wireGraphic->boundingRect();QImage painted(qMax(1,qCeil(box.width())),qMax(1,qCeil(box.height())),QImage::Format_ARGB32);painted.fill(Qt::transparent);{QPainter p(&painted);p.translate(-box.topLeft());wireGraphic->paint(&p,nullptr,nullptr);}bool visibleBlue=false;for(int y=0;y<painted.height();++y)for(int x=0;x<painted.width();++x)visibleBlue|=painted.pixelColor(x,y)==QColor("#2687dc");check(visibleBlue,"the actual painted wire reflects the selected colour without scene reload");
        w.undoStack()->undo();settle();check(w.document().wires.first().color!=QColor("#2687dc"),"wire colour edits participate in undo");w.undoStack()->redo();settle();check(w.document().wires.first().color==QColor("#2687dc"),"wire colour redo restores the chosen colour");w.undoStack()->undo();settle();
    }
    const auto drawn=w.document().wires.first();check(drawn.from==PinRef{resistor,"a"}&&drawn.to==PinRef{source,"p"}&&drawn.route.size()==2,"mouse-drawn wire retains exact endpoints and both bends");
    check(item(view,"circuitPin",resistor+":a")->data(3).toBool(),"connected contact is visually marked");
    w.undoStack()->undo();check(w.document().wires.isEmpty(),"wire undo alters the same electrical network");w.undoStack()->redo();check(w.document().wires.size()==1,"wire redo restores the complete routed connection");
    click(view,w.document().pinPosition({resistor,"b"}));click(view,{-100,100});key(view,Qt::Key_Escape);check(!item(view,"wirePreview")&&w.document().wires.size()==1,"Escape cancels an unfinished routed wire");
    click(view,w.document().pinPosition({resistor,"b"}));click(view,{-90,90},Qt::RightButton);check(!item(view,"wirePreview")&&w.document().wires.size()==1,"right click cancels without creating a wire");
    // Hover uses the same actual conductive graph as the solver, including all five sockets.
    mouse(view,QEvent::MouseMove,w.document().pinPosition({breadboard,"A1"}));
    for(const auto &name:QStringList{"A1","B1","C1","D1","E1"})check(item(view,"circuitPin",breadboard+":"+name)->data(2).toBool(),"hover highlights the complete contact group");
    check(!item(view,"circuitPin",breadboard+":F1")->data(2).toBool(),"hover does not cross the breadboard centre gap");
    check(item(view,"circuitPin",breadboard+":A1")->toolTip().isEmpty(),"breadboard holes have no intrusive pin labels");
    check(!item(view,"circuitPin",resistor+":a")->toolTip().isEmpty(),"component leads carry hover descriptions");
    // Part dragging stays in the same input controller after wire gestures.
    resistorItem=item(view,"circuitPart",resistor);const auto bodyStart=resistorItem->mapToScene(resistorItem->shape().boundingRect().center());const auto originalPosition=w.document().component(resistor)->position;
    mouse(view,QEvent::MouseButtonPress,bodyStart,Qt::LeftButton,Qt::LeftButton);mouse(view,QEvent::MouseMove,bodyStart+QPointF(30,20),Qt::NoButton,Qt::LeftButton);mouse(view,QEvent::MouseButtonRelease,bodyStart+QPointF(30,20),Qt::LeftButton);
    check(w.document().component(resistor)->position==originalPosition+QPointF(30,20),"body drag moves the real component after wiring and hover gestures");w.undoStack()->undo();settle();check(w.document().component(resistor)->position==originalPosition,"one undo restores the body drag");
    // Selecting a component exposes a small anchored editor rather than a sidebar.
    view->scene()->clearSelection();resistorItem=item(view,"circuitPart",resistor);click(view,resistorItem->mapToScene(resistorItem->shape().boundingRect().center()));
    auto *popup=w.findChild<QWidget*>("componentPopover");auto *resistance=w.findChild<QDoubleSpinBox*>("parameter_resistance");
    check(popup&&popup->isVisible()&&popup->parentWidget()==view->viewport()&&resistance,"component click shows its compact editor over the canvas");
    check(!w.findChild<QWidget*>("circuitProperties"),"permanent side properties panel is absent");
    auto *units=w.findChild<QComboBox*>("unit_resistance");check(units,"nominal supports explicit resistance units");
    resistance->setValue(2.2);QMetaObject::invokeMethod(resistance,"editingFinished",Qt::DirectConnection);settle();
    check(qAbs(w.document().component(resistor)->parameters.value("resistance").toDouble()-2.2*units->currentData().toDouble())<1e-6,"anchored nominal editor changes physical resistance");
    auto *nominalLine=resistance->findChild<QLineEdit*>();nominalLine->setFocus();nominalLine->setText("2.");nominalLine->setCursorPosition(2);
    w.setSourceFile("module.h","int ReadValue();\n");w.setSourceFile("module.cpp","#include \"module.h\"\nint ReadValue() { return 3; }\n");
    editor=w.findChild<studio::CodeEditor*>("arduinoEditor_sketch.ino");editor->setPlainText("#include \"module.h\"\nvoid setup() { pinMode(13, OUTPUT); }\nvoid loop() { digitalWrite(13, ReadValue()); }\n");
    auto cursorSelection=editor->textCursor();cursorSelection.setPosition(5);cursorSelection.setPosition(25,QTextCursor::KeepAnchor);editor->setTextCursor(cursorSelection);
    const auto beforeTheme=data(w),incomplete=nominalLine->text().toUtf8();const auto transform=view->transform();const auto textSelection=editor->textCursor().selectedText();
    studio::Theme::apply(true);w.setLightTheme(true);settle();studio::Theme::apply(false);w.setLightTheme(false);settle();
    check(data(w)==beforeTheme&&editor->textCursor().selectedText()==textSelection&&view->transform()==transform,"themes preserve buffers, selection and circuit view");
    check(w.findChild<QDoubleSpinBox*>("parameter_resistance")==resistance&&nominalLine->text().toUtf8()==incomplete,"theme keeps the same incomplete nominal input and editor widget");
    nominalLine->clearFocus();QMetaObject::invokeMethod(resistance,"editingFinished",Qt::DirectConnection);settle();
    const auto beforeTabs=data(w);sections->setCurrentIndex(0);settle();check(editor->isVisible()&&!view->isVisible(),"Code tab returns to the same full editor");sections->setCurrentIndex(1);settle();check(data(w)==beforeTabs,"switching sections retains the same project");
    // Real physical placement lights occupied holes and can be explicitly disabled for old diagrams.
    CircuitDocument inserted;inserted.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";inserted.components.append(component("bb","breadboard-mini",{}));
    auto mounted=component("r","resistor",{});inserted.components.append(mounted);inserted.components.last().position=inserted.pinPosition({"bb","A1"})-pin("resistor","a").position;
    QString error;check(w.setDocument(inserted,&error),"a physically inserted part loads");settle();
    check(item(view,"circuitPin","bb:A1")->data(3).toBool()&&item(view,"circuitPin","r:a")->data(3).toBool(),"matching lead and socket are visibly electrically connected");
    const auto unusedHole=w.document().pinPosition({"bb","B3"});resistorItem=item(view,"circuitPart","r");check(!resistorItem->shape().contains(resistorItem->mapFromScene(unusedHole)),"resistor hit shape leaves adjacent breadboard sockets clickable");
    auto *mount=w.findChild<QAction*>("physicalBreadboardContacts");mount->setChecked(false);settle();check(!w.document().physicalContactsEnabled&&!item(view,"circuitPin","bb:A1")->data(3).toBool(),"legacy contact toggle disables implicit electrical insertion");mount->setChecked(true);
    check(w.saveProject(temporary.path()+"/roundtrip.rmcircuit",&error),"project save succeeds");check(!w.isModified(),"save clears dirty state");const auto saved=data(w);CircuitWorkspace restored;check(restored.loadProject(temporary.path()+"/roundtrip.rmcircuit",&error)&&data(restored)==saved,"roundtrip retains wiring, sources and physical insertion mode");
    check(!restored.setSourceFile("../escape.cpp",""),"source path traversal rejected");
    CircuitDocument passive;passive.physicalContactsEnabled=false;passive.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";passive.components={component("s","voltage-source",{-220,-100}),component("r","resistor",{40,0}),component("g","ground",{-100,100})};wire(passive,"s","p","r","a");wire(passive,"r","b","s","n");wire(passive,"s","n","g","gnd");check(w.setDocument(passive,&error),"passive verification network loads");
    sections->setCurrentIndex(0);
    auto *runPassive = w.findChild<QAction *>("circuitSimulate");
    check(awaitCondition([&] { return runPassive->isEnabled(); }, 15000), "the workspace is ready to run the passive circuit");
    runPassive->trigger();
    settle();auto *readingTable=w.findChild<QTableWidget*>("circuitReadings");check(readingTable->rowCount()==0,"hidden readings table is not rebuilt while the model runs");w.findChild<QAction*>("circuitOutputReadings")->trigger();settle();check(readingTable->rowCount()>0,"opening readings presents the latest solved network without restarting the model");w.findChild<QAction*>("circuitStop")->trigger();
    {
        CircuitDocument lights;
        lights.physicalContactsEnabled = false;
        lights.sources = passive.sources;
        auto supply = component("s", "voltage-source", {-200, -80});
        supply.parameters["voltage"] = 5.;
        auto limit = component("r1", "resistor", {-80, -80});
        limit.parameters["resistance"] = 220.;
        auto limitRgb = limit;
        limitRgb.id = "r2";
        limitRgb.position = {-80, -20};
        lights.components = {supply, limit, limitRgb, component("led", "led", {30, -80}),
                             component("rgb", "led-rgb", {30, -20})};
        wire(lights, "s", "p", "r1", "a");
        wire(lights, "r1", "b", "led", "p");
        wire(lights, "led", "n", "s", "n");
        wire(lights, "s", "p", "r2", "a");
        wire(lights, "r2", "b", "rgb", "R");
        wire(lights, "rgb", "COM", "s", "n");
        check(w.setDocument(lights, &error), "passive LED stop fixture loads");
        sections->setCurrentIndex(1);
        settle();
        const auto plainOff = renderPart(view, "led");
        const auto rgbOff = renderPart(view, "rgb");
        check(!plainOff.isNull() && !rgbOff.isNull(), "LED graphics render before the model runs");
        auto *start = w.findChild<QAction *>("circuitSimulate");
        auto *stop = w.findChild<QAction *>("circuitStop");
        for (int run = 0; run < 2; ++run) {
            start->trigger();
            check(awaitCondition([&] {
                return stop->isEnabled() && renderPart(view, "led") != plainOff && renderPart(view, "rgb") != rgbOff;
            }), "both LED graphics glow during the model run");
            stop->trigger();
            settle();
            check(renderPart(view, "led") == plainOff && renderPart(view, "rgb") == rgbOff,
                  "stopping the model resets LED graphics without restarting the workspace");
        }
        check(w.document().toJson() == lights.toJson(), "stopping LED emission preserves the electrical document");
    }
    {
        CircuitDocument dropDocument;dropDocument.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";check(w.setDocument(dropDocument,&error),"drop verification document loads");sections->setCurrentIndex(1);settle();view->resetTransform();view->centerOn(0,0);settle();
        const QPointF target(130,80);const auto at=view->mapFromScene(target);QMimeData mime;mime.setData("application/x-robomost-circuit-component","led");QDragEnterEvent enter(at,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(view->viewport(),&enter);check(enter.isAccepted(),"canvas accepts dragged catalogue components");QDropEvent drop(QPointF(at),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(view->viewport(),&drop);settle();
        check(drop.isAccepted()&&w.document().components.size()==1&&w.document().components.first().typeId=="led","dropping a component adds that exact model");
        const auto led=w.document().components.first();const auto centre=led.position+ComponentAppearance::bounds("led").center();check(QLineF(centre,target).length()<9,"dropped part is positioned at the user's canvas target");
        auto *green=w.findChild<QToolButton*>("ledColor_31b968");check(green&&green->isVisible()&&!w.findChild<QLineEdit*>("parameter_color"),"LED colour uses ready swatches instead of a HEX text field");green->click();settle();check(w.document().components.first().parameters.value("color").toString()=="#31b968","LED swatch changes the actual saved LED colour");
        auto *outputTabs=w.findChild<QTabWidget*>("circuitOutput");auto *table=w.findChild<QTableWidget*>("circuitReadings");outputTabs->setCurrentWidget(w.findChild<QPlainTextEdit*>("arduinoLog"));
        CircuitResult reading;reading.success=true;reading.voltages[led.id+":p"]=2.1;reading.voltages[led.id+":n"]=0;reading.currents[led.id]=.012;reading.states[led.id]=.6;w.applySimulationResult(reading);settle();check(table->rowCount()==0,"incoming solved values do not populate a hidden readings table");
        check(w.findChild<QLabel*>("componentCurrentReading")->text().contains(QString::fromUtf8("12 мА"))&&w.findChild<QLabel*>("componentVoltageReading")->text().contains("2.1"),"LED popup displays measured current and voltage from the solved network");
        outputTabs->setCurrentWidget(table);settle();auto *reused=table->item(0,1);check(reused&&reused->text().contains(QString::fromUtf8("12 мА")),"opening readings presents the cached latest current immediately");reading.currents[led.id]=.013;w.applySimulationResult(reading);check(table->item(0,1)==reused&&reused->text().contains(QString::fromUtf8("13 мА")),"visible readings reuse their existing cells instead of reallocating every frame");outputTabs->setCurrentWidget(w.findChild<QPlainTextEdit*>("arduinoLog"));
        auto *lightGraphic = item(view, "circuitPart", led.id);
        const auto bounds = ComponentAppearance::bounds("led");
        const QPointF lens(bounds.center().x(), bounds.top() + bounds.height() * .34);
        const auto lensColor = [&] {
            QImage image(64, 64, QImage::Format_ARGB32_Premultiplied);
            image.fill(QColor("#121922"));
            QPainter painter(&image);
            painter.translate(32., 32.);
            painter.scale(4., 4.);
            painter.translate(-lens);
            QStyleOptionGraphicsItem option;
            lightGraphic->paint(&painter, &option, view->viewport());
            painter.end();
            return image.pixelColor(32, 32);
        };
        auto weakDrive = reading;
        weakDrive.currents[led.id] = 0.;
        weakDrive.states[led.id] = 0.;
        w.applySimulationResult(weakDrive);
        const auto off = lensColor();
        weakDrive.currents[led.id] = .003;
        weakDrive.states[led.id] = .15;
        w.applySimulationResult(weakDrive);
        check(lensColor().red() >= off.red() + 25,
              "A few milliamperes visibly illuminate the lens in the actual circuit item");
        weakDrive.currents[led.id] = 0.;
        weakDrive.states[led.id] = 0.;
        w.applySimulationResult(weakDrive);
        check(lensColor() == off, "A low output restores the unlit lens");
        w.applySimulationResult(reading);
        for(const auto size:{QSize(1450,980),QSize(1120,820)}){
            w.resize(size);settle();view->resetTransform();auto *graphic=item(view,"circuitPart",led.id);const auto centre=graphic->mapToScene(graphic->shape().boundingRect().center());
            view->centerOn(centre+QPointF(-view->viewport()->width()/2.0+35,view->viewport()->height()/2.0-35));settle();
            const auto body=view->viewportTransform().map(graphic->mapToScene(graphic->shape()));auto *palette=w.findChild<QWidget*>("componentPopover");
            check(palette->isVisible()&&!body.intersects(QRectF(palette->geometry())),"a tall LED palette keeps the selected part visible when there is no space above, including compact windows");
            check(view->viewport()->rect().contains(palette->geometry()),"fallback popup placement keeps every control inside the visible canvas");
        }
        w.resize(1450,980);settle();auto *ledGraphic=item(view,"circuitPart",led.id);const auto ledCentre=ledGraphic->mapToScene(ledGraphic->shape().boundingRect().center());view->centerOn(ledCentre-QPointF(0,view->viewport()->height()/3.0));settle();
        check(w.findChild<QWidget*>("componentPopover")->geometry().bottom()<view->viewportTransform().map(ledGraphic->mapToScene(ledGraphic->shape())).boundingRect().top(),"popup still prefers the space above a part whenever the full controls fit");
        auto *output=w.findChild<QPlainTextEdit*>("arduinoLog");const auto before=output->toPlainText();w.toolchain()->output("{\n\"detected_ports\":[{\"port\":{\"address\":\"COM6\",\"protocol\":\"serial\"}}]}\n");w.toolchain()->completed("boards",true,QJsonObject{{"detected_ports",QJsonArray{QJsonObject{{"port",QJsonObject{{"address","COM6"},{"protocol","serial"}}}}}}});settle();
        check(!output->toPlainText().mid(before.size()).contains("detected_ports")&&!output->toPlainText().mid(before.size()).contains("protocol"),"port discovery never exposes transport JSON in the child-facing log");check(w.findChild<QComboBox*>("arduinoPort")->currentText()=="COM6","friendly discovery still selects the actual COM-port address");
    }
    {
        CircuitDocument manual;manual.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";auto tiny=component("manual-tiny","attiny-unspecified",{});tiny.parameters["internalFutureMode"]="driver-state";manual.components.append(tiny);check(w.setDocument(manual,&error),"manual controller document retains unknown future metadata");
        item(view,"circuitPart","manual-tiny")->setSelected(true);settle();bool powerLabel=false,groundLabel=false;for(const auto *label:w.findChild<QWidget*>("componentPopover")->findChildren<QLabel*>()){powerLabel|=label->text()==QString::fromUtf8("Вывод питания");groundLabel|=label->text()==QString::fromUtf8("Вывод земли");}
        auto *power=w.findChild<QDoubleSpinBox*>("parameter_powerPin");auto *ground=w.findChild<QDoubleSpinBox*>("parameter_groundPin");check(powerLabel&&groundLabel&&power&&ground&&power->minimum()==1&&power->maximum()==8,"manual power and ground pins have child-facing Russian labels and valid pin ranges");
        check(!w.findChild<QLineEdit*>("parameter_internalFutureMode")&&w.document().component("manual-tiny")->parameters.value("internalFutureMode").toString()=="driver-state","unknown technical metadata remains saved without raw English controls in the child-facing form");
    }
    {
        CircuitDocument mounting;mounting.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";mounting.components.append(component("drop-board","breadboard-mini",{}));check(w.setDocument(mounting,&error),"immediate breadboard drop document loads");sections->setCurrentIndex(1);view->resetTransform();view->centerOn(80,-50);settle();
        const auto target=mounting.pinPosition({"drop-board","A5"})-pin("regulator-5v","IN").position+ComponentAppearance::bounds("regulator-5v").center();const auto at=view->mapFromScene(target);
        QMimeData mime;mime.setData("application/x-robomost-circuit-component","regulator-5v");QDragEnterEvent enter(at,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(view->viewport(),&enter);QDropEvent drop(QPointF(at),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(view->viewport(),&drop);settle();
        check(drop.isAccepted()&&w.document().components.size()==2,"dropping a TO220 part adds its model directly onto the breadboard");const auto mounted=w.document().components.last();const auto contacts=CircuitConnectivity::physicalContacts(w.document());bool allInserted=true;const QStringList leads{"IN","GND","OUT"};
        for(int i=0;i<leads.size();++i){const PinRef lead{mounted.id,leads[i]},socket{"drop-board",QStringLiteral("A%1").arg(5+i)};bool inserted=false;for(const auto &contact:contacts)inserted|=(contact.first==lead&&contact.second==socket)||(contact.second==lead&&contact.first==socket);allInserted&=inserted;}
        check(allInserted,"all three TO220 leads snap into physical sockets immediately on drop despite their non-global-grid phase");w.undoStack()->undo();settle();check(w.document().components.size()==1,"one undo removes the complete snapped drop without altering the breadboard");
    }
    const auto unchanged=data(w);CircuitDocument invalid=w.document();invalid.boardId="unknown";check(!w.setDocument(invalid,&error)&&data(w)==unchanged,"failed load leaves current work intact");
    {
        // Save As exercises the real dialog and both extension policies while
        // keeping the current editor object and every unsaved source buffer.
        auto *saveAs=w.findChild<QAction*>("circuitSaveAs");check(saveAs,"Arduino exposes a visible Save As action");
        auto *sourceEditor=w.findChild<studio::CodeEditor*>("arduinoEditor_sketch.ino");QString buffer="void setup(){}\nvoid loop(){}\n";for(int i=0;i<130;++i)buffer+="// independently edited source line "+QString::number(i)+"\n";w.setSourceFile("sketch.ino",buffer);w.setSourceFile("user.h","#pragma once\nint userValue();\n");const auto sourceBuffers=w.document().sources;
        const auto bare=temporary.path()+"/saved circuit";const auto saved=chooseFile(saveAs,bare);check(saved.seen&&saved.defaultSuffix=="rmcircuit"&&QFileInfo::exists(bare+".rmcircuit")&&w.projectPath()==bare+".rmcircuit","extensionless Save As uses the real .rmcircuit default suffix");check(w.document().sources==sourceBuffers&&w.findChild<studio::CodeEditor*>("arduinoEditor_sketch.ino")==sourceEditor&&!w.isModified(),"Save As preserves all buffers and the live editor while marking the chosen copy saved");
        const auto beforePath=w.projectPath();w.setSourceFile("user.h","#pragma once\nint userChanged();\n");const auto dirtyBuffers=w.document().sources;const auto cancelled=chooseFile(saveAs,temporary.path()+"/cancelled copy",FileChoice::Cancel);check(cancelled.seen&&w.projectPath()==beforePath&&w.document().sources==dirtyBuffers&&w.isModified(),"cancelling Save As preserves path, unsaved buffers and dirty state");
        QFile original(beforePath);check(original.open(QIODevice::ReadOnly),"saved copy is readable before overwrite test");const auto bytes=original.readAll();original.close();const auto declined=chooseFile(saveAs,bare,FileChoice::DeclineOverwrite);QFile unchanged(beforePath);check(unchanged.open(QIODevice::ReadOnly)&&declined.overwrite&&unchanged.readAll()==bytes&&w.projectPath()==beforePath&&w.isModified(),"default suffix is applied before overwrite confirmation, and declining cannot replace the saved copy");unchanged.close();
        const auto dot=temporary.path()+"/named.v2";chooseFile(saveAs,dot);check(w.projectPath()==dot&&QFileInfo::exists(dot)&&!QFileInfo::exists(dot+".rmcircuit"),"explicit filename suffix remains intentional and receives no hidden extra suffix");
        const auto extensionless=temporary.path()+"/older extensionless project";check(QFile::copy(dot,extensionless),"stage an existing extensionless circuit project");const auto opened=chooseFile(w.findChild<QAction*>("circuitOpen"),extensionless,FileChoice::Accept,true);check(opened.allFiles&&w.projectPath()==extensionless&&w.document().sources==dirtyBuffers,"All files recovers an existing extensionless circuit with its complete code");
    }
    {
        // A selected bent wire is an open path, never a filled polygon.
        CircuitDocument triangle;triangle.physicalContactsEnabled=false;triangle.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";triangle.components={component("triangle-source","battery-9v",-pin("battery-9v","p").position),component("triangle-load","resistor",QPointF(100,100)-pin("resistor","a").position)};wire(triangle,"triangle-source","p","triangle-load","a");triangle.wires.first().route={QPointF(100,0)};check(w.setDocument(triangle,&error),"bent-wire paint fixture loads");auto *graphic=item(view,"circuitWire",triangle.wires.first().id);graphic->setSelected(true);settle();const auto bounds=graphic->boundingRect();QImage image(qCeil(bounds.width()),qCeil(bounds.height()),QImage::Format_ARGB32);image.fill(Qt::transparent);{QPainter p(&image);p.translate(-bounds.topLeft());graphic->paint(&p,nullptr,nullptr);}const auto centre=QPointF(65,25)-bounds.topLeft();check(image.pixelColor(qRound(centre.x()),qRound(centre.y())).alpha()==0,"selected wire with a waypoint leaves its triangle interior transparent");
    }
    {
        sections->setCurrentIndex(0);settle();auto *controls=w.findChild<QWidget*>("arduinoRunControls");auto *run=w.findChild<QToolButton*>("arduinoRunButton"),*stop=w.findChild<QToolButton*>("arduinoStopButton"),*upload=w.findChild<QToolButton*>("arduinoUploadButton");check(controls&&run&&stop&&upload&&run->toolButtonStyle()==Qt::ToolButtonIconOnly&&!run->icon().isNull()&&!upload->icon().isNull(),"main virtual-start, stop and hardware-upload controls use visible pictograms");auto *footerEditor=w.findChild<studio::CodeEditor*>("arduinoEditor_sketch.ino");const auto codeBottom=footerEditor->mapTo(w.findChild<QWidget*>("arduinoCodePage"),QPoint(0,footerEditor->height()));check(controls->parentWidget()==w.findChild<QWidget*>("arduinoCodePage")&&controls->y()>=codeBottom.y(),"Code footer reserves space so primary controls cannot cover editor lines");sections->setCurrentIndex(1);settle();check(controls->parentWidget()==view->viewport()&&view->viewport()->rect().contains(controls->geometry()),"Assembly places the same primary controls inside the canvas bottom-right corner");
    }
    {
        CircuitDocument damaged;damaged.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";damaged.components.append(component("damaged-board","arduino-uno",{}));check(w.setDocument(damaged,&error),"board-failure UI fixture loads");int stopped=0;const auto stoppedSignal=QObject::connect(&w,&CircuitWorkspace::stopSimulationRequested,&w,[&]{++stopped;});w.setSimulationRunning(true);
        CircuitResult failure;failure.success=true;failure.states["damaged-board:failed"]=1;failure.texts["damaged-board:failure"]=QString::fromUtf8("Перегрузка питания");w.applySimulationResult(failure);settle();
        check(stopped==1&&item(view,"circuitPart","damaged-board")->data(4).toBool()&&item(view,"circuitPart","damaged-board")->toolTip().contains(QString::fromUtf8("Перегрузка")),"board failure halts execution while retaining the visible damage and its reason");check(w.findChild<QLabel*>("circuitStatus")->text().contains(QString::fromUtf8("Плата повреждена"))&&!w.findChild<QAction*>("circuitStop")->isEnabled(),"damaged-board status explains the next action and the stop pictogram reflects the halted model");QObject::disconnect(stoppedSignal);
    }
    {
        // Loading starts on Code, where the canvas has not received its usable
        // viewport yet. Fit must use the eventual Assembly layout, not that
        // hidden widget's initial few pixels.
        CircuitDocument zoomDocument;zoomDocument.physicalContactsEnabled=false;
        zoomDocument.sources["sketch.ino"]="void setup(){}\nvoid loop(){}\n";
        zoomDocument.components={component("zoom-board","arduino-uno",{1700,1100}),component("zoom-led","led",{2050,1140})};
        const auto zoomPath=temporary.path()+"/zoom-recovery.rmcircuit";
        check(zoomDocument.save(zoomPath,&error),"zoom regression project writes");
        CircuitWorkspace reopened;auto *tabs=reopened.findChild<QTabWidget*>("arduinoSectionTabs");
        auto *canvas=reopened.findChild<QGraphicsView*>("circuitView");
        check(tabs&&canvas&&tabs->currentIndex()==0&&!canvas->isVisible(),"project initially loads while the assembly canvas is hidden");
        check(reopened.loadProject(zoomPath,&error),"project opens before its workspace is shown or sized");
        reopened.resize(1400,900);reopened.show();settle();tabs->setCurrentIndex(1);settle();settle();
        auto *board=item(canvas,"circuitPart","zoom-board");
        const auto boardPixels=board?canvas->mapFromScene(board->mapToScene(board->shape()).boundingRect()).boundingRect():QRect();
        check(board&&canvas->isVisible()&&std::isfinite(canvas->transform().m11())&&canvas->transform().m11()>=.149999&&canvas->transform().m11()<=6.000001,
              "opening Assembly after a hidden load establishes a bounded usable scale");
        check(boardPixels.width()>=80&&canvas->viewport()->rect().contains(boardPixels.center()),
              "hidden-load fitting shows the actual board at a readable size inside the viewport");
        const auto recoveredDocument=data(reopened);
        canvas->setTransform(QTransform::fromScale(.001,.001));wheel(canvas,120);
        check(canvas->transform().m11()>=.149999&&canvas->transform().m11()<=6.000001,
              "one zoom-in wheel gesture recovers a previously collapsed transform");
        canvas->setTransform(QTransform::fromScale(12,12));wheel(canvas,-120);
        check(canvas->transform().m11()>=.149999&&canvas->transform().m11()<=6.000001,
              "one zoom-out wheel gesture recovers a transform above the normal limit");
        canvas->setTransform(QTransform::fromScale(1,1));wheel(canvas,120);
        check(canvas->transform().m11()>1,"ordinary wheel input can still enlarge the circuit");
        canvas->setTransform(QTransform::fromScale(.15,.15));wheel(canvas,-120);
        check(canvas->transform().m11()>=.149999,"wheel zoom cannot undershoot the usable lower limit");
        canvas->setTransform(QTransform::fromScale(6,6));wheel(canvas,120);
        check(canvas->transform().m11()<=6.000001,"wheel zoom cannot overshoot the usable upper limit");
        QAction *fit=nullptr;for(auto *action:reopened.findChildren<QAction*>())if(action->text()==QString::fromUtf8("Вписать")){fit=action;break;}
        check(fit,"the existing Fit action remains available for recovery");
        canvas->setTransform(QTransform::fromScale(.001,.001));fit->trigger();settle();
        const auto fitPixels=canvas->mapFromScene(board->mapToScene(board->shape()).boundingRect()).boundingRect();
        check(canvas->transform().m11()>=.149999&&canvas->transform().m11()<=6.000001&&fitPixels.width()>=80,
              "Fit restores readable content after a bad transform instead of leaving the zoom trapped");
        check(data(reopened)==recoveredDocument&&!reopened.isModified(),"zoom recovery never changes source, circuit geometry or saved state");
    }
    monitorUploadHandoffChecks(temporary.path());
    qInfo()<<checks<<"Arduino workspace checks passed";return 0;
}
