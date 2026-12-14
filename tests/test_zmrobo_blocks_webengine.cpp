#include "blocks/BlocksEditor.h"
#include "blocks/BlocksWebView.h"
#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QWebEngineView>
#include <QDebug>
#include <functional>

namespace {
void checkE6Preview(studio::BlocksEditor &editor, const QString &pythonCall, std::function<void()> done) {
 auto *page=editor.findChild<QWebEngineView*>()->page();
 page->runJavaScript(R"JS((()=>{
  const panel=document.getElementById('codePane')||document.getElementById('codePanel');
  if(panel.hidden) document.getElementById('toggleCode').click();
  const select=document.getElementById('e6CodeLanguage');
  if(select.hidden) return false;
  select.value='c';select.dispatchEvent(new Event('change'));return true;
 })())JS",[&editor,page,pythonCall,done](const QVariant &available){
  if(!available.toBool())qFatal("E6 code language choice is hidden");
  QTimer::singleShot(1000,&editor,[&editor,page,pythonCall,done]{
   page->runJavaScript("document.getElementById('code').textContent",[&editor,page,pythonCall,done](const QVariant &code){
    if(!code.toString().contains("#include \"zmrobo.h\"")||!code.toString().contains("SetMotor("))
     qFatal("Expected a C preview of the E6 program: %s",qPrintable(code.toString()));
    if(editor.project().value("codeLanguage")!="c")qFatal("E6 preview language was not saved to the project");
    page->runJavaScript(R"JS((()=>{
     const select=document.getElementById('e6CodeLanguage');
     select.value='python';select.dispatchEvent(new Event('change'));
     return document.getElementById('code').textContent;
    })())JS",[pythonCall,done](const QVariant &python){
     if(!python.toString().contains(pythonCall))qFatal("Switching back to Python lost the program");
     done();
    });
   });
  });
 });
}
}

int main(int argc,char **argv){
 QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);QApplication app(argc,argv);
 studio::BlocksEditor editor;editor.setProject(studio::BlocksEditor::emptyProject("E6"));
 editor.setRobotConfiguration({{"platform","zmrobo"},{"controller","E6"}});editor.resize(1240,780);editor.show();
 int stage=-1,total=0;bool started=false;const QStringList controllers{"EV3","SPIKE","NXT","M6"};
 auto *transport=editor.findChild<studio::BlocksWebView*>();
 std::function<void()> loadNext=[&]{if(stage>=controllers.size()){qInfo()<<"ZMROBO/controller browser checks:"<<total;app.exit(0);return;}
  const auto controller=controllers[stage];editor.setRobotConfiguration({{"platform",controller=="M6"?"zmrobo":"ev3"},{"controller",controller}});editor.setProject(studio::BlocksEditor::emptyProject(controller));};
 QObject::connect(&editor,&studio::BlocksEditor::errorOccurred,[](const QString &e){qWarning()<<"Editor:"<<e;});
 QObject::connect(transport,&studio::BlocksWebView::messageReceived,[&](const QJsonObject&m){
  if(m.value("type").toString()!="qa")return;
  if(!m.value("failures").toArray().isEmpty()){qCritical()<<QJsonDocument(m).toJson();app.exit(1);return;}
  total+=m.value("checks").toInt();QTimer::singleShot(0,[&]{QString error;
   if(!editor.flush(&error,10000)||!editor.cppSource().contains("motor.SetMotor(2, 47)"))qFatal("ZM native snapshot: %s",qPrintable(error));
   if(editor.project().value("platform").toString()!="zmrobo")qFatal("ZM platform lost");total+=2;editor.grab().save("blocks-zmrobo-dark.png");
   checkE6Preview(editor,"motor.SetMotor(2, 47)",[&]{
    total+=3;
    auto *diagram=new studio::BlocksEditor;
    diagram->setAttribute(Qt::WA_DeleteOnClose);
    QFile example(QString::fromUtf8(STUDIO_SOURCE_DIR)+"/resources/zmrobo/diagrams/move-and-limit.rmdiagram");
    if(!example.open(QIODevice::ReadOnly))qFatal("Missing E6 diagram fixture");
    diagram->setRobotConfiguration({{"platform","zmrobo"},{"controller","E6"}});
    QObject::connect(diagram,&studio::BlocksEditor::readyChanged,diagram,[&,diagram](bool ready){
     if(!ready)return;
     QTimer::singleShot(0,diagram,[&,diagram]{checkE6Preview(*diagram,"motor.SetMotor(1, speed)",[&,diagram]{
      total+=3;diagram->close();stage=0;loadNext();
     });});
    });
    diagram->setProject(QJsonDocument::fromJson(example.readAll()).object());
    diagram->resize(1240,780);diagram->show();
   });
  });
 });
 QObject::connect(&editor,&studio::BlocksEditor::readyChanged,[&](bool ready){if(!ready)return;
  if(stage<0){if(started)return;started=true;QTimer::singleShot(0,[&]{QFile file(QString::fromUtf8(STUDIO_SOURCE_DIR)+"/tests/zmrobo_blocks_ui.browser.js");if(!file.open(QIODevice::ReadOnly))qFatal("Missing browser script");editor.findChild<QWebEngineView*>()->page()->runJavaScript(QString::fromUtf8(file.readAll()));});return;}
  QTimer::singleShot(0,[&]{editor.findChild<QWebEngineView*>()->page()->runJavaScript("JSON.stringify({controller:RoboMostEditor.project().controller,language:RoboMostEditor.project().language,code:RoboMostEditor.compile().code,ev3:typeof RoboMostGenerator,zm:typeof ZmPython,spike:typeof SPIKEGenerator,nxt:typeof NXTGenerator})",[&](const QVariant&value){
   const auto p=QJsonDocument::fromJson(value.toString().toUtf8()).object();const auto controller=controllers[stage];
   const auto source=p.value("code").toString();const auto language=controller=="NXT"?"nxc":controller=="EV3"?"cpp":"python";
   const auto active=controller=="NXT"?"nxt":controller=="SPIKE"?"spike":controller=="EV3"?"ev3":"zm";
   if(p.value("controller").toString()!=controller||p.value("language").toString()!=language||source.isEmpty())qFatal("Controller source mismatch: %s",qPrintable(value.toString()));
   for(const auto &name:QStringList{"ev3","zm","spike","nxt"})if((name==active)!=(p.value(name).toString()!="undefined"))qFatal("Controller generator leaked across documents: %s",qPrintable(value.toString()));
   total+=6;++stage;QTimer::singleShot(0,[&]{loadNext();});
  });});
 });
 QTimer::singleShot(150000,&app,[&]{qCritical()<<"Controller switch test timed out at stage"<<stage;app.exit(2);});return app.exec();
}
