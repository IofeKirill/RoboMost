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
   if(editor.project().value("platform").toString()!="zmrobo")qFatal("ZM platform lost");total+=2;editor.grab().save("blocks-zmrobo-dark.png");stage=0;loadNext();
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
