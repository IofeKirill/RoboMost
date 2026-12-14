#include "blocks/BlocksEditor.h"
#include "blocks/BlocksWebView.h"
#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QWebEngineView>
#include <QDebug>
int main(int argc,char **argv){
 QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);QApplication app(argc,argv);
 const auto controller=argc>1?QString::fromLocal8Bit(argv[1]):QStringLiteral("SPIKE");
 const bool vex = studio::VexIQ::isController(controller);
 const bool diagram = argc > 2 && QString::fromLocal8Bit(argv[2]) == "diagram";
 studio::BlocksEditor editor;
 editor.setRobotConfiguration({{"platform",vex ? "vex" : "ev3"},{"controller",controller}});
 editor.setProject(diagram ? studio::BlocksEditor::emptyDiagram(controller) : studio::BlocksEditor::emptyProject(controller));editor.resize(1280,820);editor.show();bool started=false;
 auto *transport=editor.findChild<studio::BlocksWebView*>();
 QObject::connect(&editor,&studio::BlocksEditor::errorOccurred,[](const QString&e){qWarning()<<"Controller blocks:"<<e;});
 QObject::connect(transport,&studio::BlocksWebView::messageReceived,[&](const QJsonObject&m){
  if(m.value("type").toString()!="qa")return;
  if(!m.value("failures").toArray().isEmpty()){const auto shots=qEnvironmentVariable("STUDIO_TEST_SCREENSHOTS");if(!shots.isEmpty())editor.grab().save(shots+"/blocks-controller-failure.png");qCritical()<<QJsonDocument(m).toJson();app.exit(1);return;}
  QTimer::singleShot(0,[&,checks=m.value("checks").toInt()]{
   const auto code=editor.cppSource();
   if(code.isEmpty()||editor.project().value("controller").toString()!=controller||!editor.errors().isEmpty())qFatal("Native controller snapshot missing");
   qInfo()<<controller<<"native controller block checks:"<<checks+3;app.exit(0);
  });
 });
 QObject::connect(&editor,&studio::BlocksEditor::readyChanged,[&](bool ready){if(!ready||started)return;started=true;QTimer::singleShot(0,[&]{QFile file(QString::fromUtf8(STUDIO_SOURCE_DIR)+(vex ? "/tests/vex_iq_ui.browser.js" : diagram && controller=="SPIKE" ? "/tests/spike_diagram_ui.browser.js" : "/tests/controller_blocks_ui.browser.js"));if(!file.open(QIODevice::ReadOnly))qFatal("Missing controller browser checks");editor.findChild<QWebEngineView*>()->page()->runJavaScript(QString::fromUtf8(file.readAll()));});});
 QTimer::singleShot(120000,&app,[&]{qCritical()<<"Controller block renderer timed out"<<controller;app.exit(2);});return app.exec();
}
