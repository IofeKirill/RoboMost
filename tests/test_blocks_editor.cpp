#include "app/OwnershipNotice.h"
#include "blocks/BlocksEditor.h"
#include "blocks/BlocksWebView.h"
#include <QApplication>
#include <QJsonArray>
#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QTimer>
#include <QLabel>
#include <QPushButton>

namespace {
int checks=0;
void check(bool value,const char *description){++checks;if(!value)qFatal("Blocks editor: %s",description);}
QJsonObject withXml(const QString &xml){auto p=studio::BlocksEditor::emptyProject();p["workspace"]=QJsonObject{{"xml",xml}};return p;}
}
int main(int argc,char **argv){
 QApplication app(argc,argv);
 QString error;
 check(studio::BlocksEditor::validateProject(studio::BlocksEditor::emptyProject(),&error)&&error.isEmpty(),"default workspace valid");
 for (const auto &controller : QStringList{"EV3", "E6", "M6", "E7"}) {
  auto diagram = studio::BlocksEditor::emptyDiagram(controller);
  check(studio::BlocksEditor::validateProject(diagram), "each available controller has a valid diagram");
  check(diagram.value("controller") == controller &&
        diagram.value("platform") == (controller == "EV3" ? "ev3" : "zmrobo") &&
        diagram.value("language") == (controller == "EV3" ? "cpp" : "python"), "diagram retains its execution language and exact controller");
  auto wrongLanguage = diagram;
  wrongLanguage["language"] = controller == "EV3" ? "python" : "cpp";
  check(!studio::BlocksEditor::validateProject(wrongLanguage), "diagram cannot claim another execution language");
 }
 auto unsupportedDiagram = studio::BlocksEditor::emptyDiagram("E6");
 unsupportedDiagram["controller"] = "H";
 check(!studio::BlocksEditor::validateProject(unsupportedDiagram), "legacy unsupported controller cannot become a ZMROBO diagram");
 for(const auto &xml:QStringList{"", "<block/>", "<xml><block></xml>", "<!DOCTYPE xml [<!ENTITY x 'x'>]><xml>&x;</xml>",QString("<xml>")+QString(257,'<')+"</xml>"})
  check(!studio::BlocksEditor::validateProject(withXml(xml),&error)&&!error.isEmpty(),"malformed workspace rejected");
 auto tooDeep=QString("<xml>");for(int n=0;n<2049;n++)tooDeep+="<block>";for(int n=0;n<2049;n++)tooDeep+="</block>";tooDeep+="</xml>";
 check(!studio::BlocksEditor::validateProject(withXml(tooDeep)),"bounded XML depth");
 auto tooLarge=withXml("<xml>"+QString(2*1024*1024,' ')+"</xml>");
 check(!studio::BlocksEditor::validateProject(tooLarge),"bounded project size");
 auto project=studio::BlocksEditor::emptyProject();project["format"]="other";check(!studio::BlocksEditor::validateProject(project),"format checked");
 project=studio::BlocksEditor::emptyProject();project["controller"]="E6";check(!studio::BlocksEditor::validateProject(project),"controller checked");
 for(const auto &controller:QStringList{"E6","M6","E7","M5","C6","NXT","SPIKE"}){
  auto p=studio::BlocksEditor::emptyProject(controller);
  check(studio::BlocksEditor::validateProject(p,&error),"platform/controller workspace valid");
  check(p.value("controller").toString()==controller,"selected controller preserved");
  check(p.value("platform").toString()==((controller=="NXT"||controller=="SPIKE")?"ev3":"zmrobo"),"platform explicitly stored per workspace");
 }
 auto unsupported=studio::BlocksEditor::emptyProject("H");
 check(unsupported["controller"]=="H"&&!studio::BlocksEditor::validateProject(unsupported,&error)&&error.contains("H-RCU"),"removed H controller cannot silently become EV3");
 unsupported["format"]="zmrobo-blocks";
 check(!studio::BlocksEditor::validateProject(unsupported,&error)&&error.contains("H-RCU"),"legacy H controller rejected explicitly");
 auto legacy=studio::BlocksEditor::emptyProject("E6");legacy["format"]="zmrobo-blocks";legacy.remove("platform");
 check(studio::BlocksEditor::validateProject(legacy),"extension ZMROBO workspace imports losslessly");
 legacy["controller"]="EV3";check(!studio::BlocksEditor::validateProject(legacy),"extension format cannot disguise LEGO workspace");
 for(const auto &name:QStringList{"01_Forward","02_Line","03_Variables"}){
  QFile f(QString::fromUtf8(STUDIO_SOURCE_DIR)+"/tests/fixtures/zmrobo_v1_"+name+".zmblocks");
  check(f.open(QIODevice::ReadOnly),"legacy extension fixture readable");
  check(studio::BlocksEditor::validateProject(QJsonDocument::fromJson(f.readAll()).object(),&error),"legacy serialized extension workspace accepted for migration");
 }
 studio::BlocksEditor editor;auto *view=editor.findChild<studio::BlocksWebView*>();check(view,"native transport exists");
 int dirty=0,generated=0,compiled=0,uploaded=0,opened=0,started=0,failures=0;
 QObject::connect(&editor,&studio::BlocksEditor::workspaceChanged,[&]{++dirty;});
 QObject::connect(&editor,&studio::BlocksEditor::generatedCodeChanged,[&]{++generated;});
 QObject::connect(&editor,&studio::BlocksEditor::compileRequested,[&](const QString&){++compiled;});
 QObject::connect(&editor,&studio::BlocksEditor::uploadRequested,[&](const QString&){++uploaded;});
 QObject::connect(&editor,&studio::BlocksEditor::open2DRequested,[&](const QString&){++opened;});
 QObject::connect(&editor,&studio::BlocksEditor::run2DRequested,[&](const QString&){++started;});
 QObject::connect(&editor,&studio::BlocksEditor::errorOccurred,[&](const QString&){++failures;});
 auto send=[&](QJsonObject message){view->messageReceived(message);QApplication::processEvents();};
 auto state=[&](const QString&type,const QString&rev,const QJsonObject&p,const QString&code){return QJsonObject{{"type",type},{"revision",rev},{"project",p},{"code",code},{"errors",QJsonArray{}}};};
 project=studio::BlocksEditor::emptyProject();project["name"]="Первая";
 editor.setProject(project);check(editor.project()==project,"set project before runtime startup");check(editor.flush(&error),"unopened project can save known snapshot");
 const auto beforeConfigurationFailures=failures;
 editor.setRobotConfiguration({{"controller","NXT"}});
 QApplication::processEvents();
 check(editor.project()==project&&failures==beforeConfigurationFailures,"controller selection preserves existing blocks without a warning");
 editor.requestUpload();QApplication::processEvents();
 check(failures==beforeConfigurationFailures+1&&uploaded==0&&editor.project()==project,"explicit foreign-controller upload reports once and preserves blocks");
 editor.setRobotConfiguration({{"controller","EV3"}});
 // Configuration changes invalidate earlier browser callbacks, including when
 // the editor is suspended while a different controller's program is selected.
 editor.setProject(project);
 send({{"type","ready"}});send({{"type","initialized"},{"revision","0"}});check(!editor.isReady(),"stale initialization ignored");
 send({{"type","initialized"},{"revision","3"}});check(editor.isReady(),"current initialization accepted");
 auto changed=project;changed["name"]="Изменённая";
 auto initial=state("change","3",changed,"int main() { return 0; }");initial["initial"]=true;send(initial);
 check(editor.project()==changed&&dirty==0&&generated==1,"initial normalization does not dirty project");
 changed["name"]="Новая";send(state("change","3",changed,"new code"));check(dirty==1&&editor.cppSource()=="new code","edits and generated code synchronize");
 send(state("change","3",studio::BlocksEditor::emptyProject("NXT"),"task main() {}"));
 check(editor.project()==changed&&editor.cppSource()=="new code","foreign controller snapshot cannot replace current program at the same revision");
 send(state("compile","3",changed,"compile code"));send(state("upload","3",changed,"upload code"));check(compiled==1&&uploaded==1,"compile and upload are separate requests");
 send(state("run2d","3",changed,"run code"));check(started==1&&editor.cppSource()=="run code","Ctrl+F5 snapshot has a separate run signal with current source");
 auto invalid=state("open2d","3",changed,"");invalid["errors"]=QJsonArray{"Invalid block"};send(invalid);check(opened==1,"open 2D remains available with block errors");
 invalid["type"]="compile";send(invalid);check(compiled==1&&failures>0,"invalid program cannot compile");
 editor.setProject(project);send(state("change","3",changed,"stale code"));check(editor.project()==project&&editor.cppSource().isEmpty(),"previous project cannot overwrite new project");
 send({{"type","initialized"},{"revision","4"}});
 auto huge=state("change","4",changed,QString(8*1024*1024+1,'x'));send(huge);check(editor.project()==project,"oversized generated state is atomic");
 const auto before=editor.project();editor.setProject(withXml("<invalid>"));check(editor.project()==before,"invalid set preserves current project");
 auto older=project;older["name"]="Older";auto newer=project;newer["name"]="Newer";
 view->messageReceived(state("change","4",older,"older code"));
 view->messageReceived(state("state","4",newer,"newer code"));QApplication::processEvents();
 check(editor.project()==newer&&editor.cppSource()=="newer code","pending changes cannot overwrite a newer flush snapshot");
 bool fileDispatched=false;QObject::connect(&editor,&studio::BlocksEditor::fileActionRequested,[&](const QString&a){if(a=="save"){fileDispatched=editor.flush()&&editor.project()==newer;}});
 auto fileState=state("file","4",older,"file code");fileState["action"]="save";
 view->messageReceived(fileState);view->messageReceived(state("change","4",newer,"latest code"));QApplication::processEvents();
 check(fileDispatched&&editor.cppSource()=="latest code","queued file actions retain the latest certified snapshot");
 studio::BlocksEditor diagramKeys;
 diagramKeys.setProject(studio::BlocksEditor::emptyDiagram());
 auto *diagramView = diagramKeys.findChild<studio::BlocksWebView*>();
 int saveRequests = 0;
 QObject::connect(&diagramKeys, &studio::BlocksEditor::errorOccurred, [&](const QString &) { ++saveRequests; });
 const auto physicalSave = [&](Qt::KeyboardModifiers modifiers, bool released = false, bool repeat = false) {
  studio::EmbeddedKeyEvent input(0x1f, modifiers, released, repeat);
  input.ignore();
  QApplication::sendEvent(diagramView, &input);
  return input.isAccepted();
 };
 check(physicalSave(Qt::ControlModifier),"embedded diagram captures physical Ctrl+S");
 check(physicalSave(Qt::ControlModifier, false, true),"embedded diagram suppresses repeated Ctrl+S");
 check(physicalSave(Qt::ControlModifier, true),"embedded diagram consumes the accelerator key release");
 check(!physicalSave(Qt::ControlModifier | Qt::AltModifier),"Ctrl+Alt+S stays available to the keyboard layout");
 check(saveRequests==0,"embedded save waits for the accelerator callback to return");
 QApplication::processEvents();
 check(saveRequests==1,"only the first key press requests saving in the diagram host");
 diagramKeys.setProject(studio::BlocksEditor::emptyProject());
 check(!physicalSave(Qt::ControlModifier),"other block editors keep their shortcut handling");
 studio::BlocksMessageBridge bridge;int messages=0;QObject::connect(&bridge,&studio::BlocksMessageBridge::messageReceived,[&](const QJsonObject&){++messages;});
 bridge.postMessage("not JSON");bridge.postMessage("[]");bridge.postMessage("{\"type\":\"ready\"}");check(messages==1,"bridge accepts only object messages");
 // Closing/changing a host project retires its pending browser work, even if
 // a native failure or a deferred action was already queued before the close.
 studio::BlocksEditor lifecycle;
 auto *lifecycleView=lifecycle.findChild<studio::BlocksWebView*>();
 auto *startup=lifecycle.findChild<QTimer*>("blocksStartupTimer");
 int lifecycleErrors=0,lifecycleCompiles=0,lifecycleStops=0,lifecycleRuns=0;
 QObject::connect(&lifecycle,&studio::BlocksEditor::errorOccurred,[&](const QString&){++lifecycleErrors;});
 QObject::connect(&lifecycle,&studio::BlocksEditor::compileRequested,[&](const QString&){++lifecycleCompiles;});
 QObject::connect(&lifecycle,&studio::BlocksEditor::stopRequested,[&]{++lifecycleStops;});
 QObject::connect(&lifecycle,&studio::BlocksEditor::run2DRequested,[&](const QString&){++lifecycleRuns;});
 lifecycleView->messageReceived(state("compile","0",lifecycle.project(),"int main(){return 0;}"));
 lifecycleView->messageReceived({{"type","stop"}});
 lifecycleView->messageReceived(state("run2d","0",lifecycle.project(),"int main(){return 0;}"));
 startup->start(30000);
 lifecycle.setActive(false);
 QApplication::processEvents();
 check(!lifecycle.isActive()&&!startup->isActive(),"host deactivation cancels the hidden startup timeout");
 check(lifecycleCompiles==0&&lifecycleStops==0&&lifecycleRuns==0,"closing a project discards deferred compile, run and stop actions");
 lifecycleView->messageReceived({{"type","error"},{"fatal",true},{"message","stale browser failure"}});
 lifecycleView->failed("stale native navigation failure");
 QMetaObject::invokeMethod(startup,"timeout",Qt::DirectConnection);
 auto nextProject=studio::BlocksEditor::emptyProject("NXT");
 lifecycle.setProject(nextProject);
 lifecycle.setRobotConfiguration({{"controller","NXT"}});
 lifecycle.reload();lifecycle.requestCompile();
 check(lifecycleErrors==0&&lifecycle.project()==nextProject&&!startup->isActive(),"text or closed projects cannot report hidden block startup failures");
 lifecycle.show();QApplication::processEvents();
 check(lifecycleErrors==0&&!startup->isActive(),"showing an inactive blocks page cannot initialize a hidden browser");
 lifecycle.hide();lifecycle.setActive(true);
 check(lifecycle.isActive()&&!startup->isActive(),"reactivation waits for a visible blocks page before starting a fresh load");
 check(lifecycle.findChild<QPushButton*>("blocksRetry")!=nullptr,"startup failure page contains its actual recovery button");
 qInfo()<<"Blocks editor checks:"<<checks;return 0;
}
