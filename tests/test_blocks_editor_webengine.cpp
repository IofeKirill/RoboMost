// Optional integration test: links Qt WebEngine and drives the exact shipped UI.
#include "blocks/BlocksEditor.h"
#include "blocks/BlocksWebView.h"
#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QTimer>
#include <QWebEngineView>
#include <QDebug>

namespace {
void clickMouse(QWidget *target,QEvent::Type type,const QPointF &pos,Qt::MouseButton button,Qt::MouseButtons buttons){
 QMouseEvent event(type,pos,target->mapToGlobal(pos.toPoint()),button,buttons,Qt::NoModifier);QApplication::sendEvent(target,&event);
}
}
int main(int argc,char **argv){
 QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);QApplication app(argc,argv);
 studio::BlocksEditor editor;editor.resize(1280,820);editor.show();int checks=0;bool started=false;
 auto *transport=editor.findChild<studio::BlocksWebView*>();
 QObject::connect(&editor,&studio::BlocksEditor::errorOccurred,[&](const QString&s){qWarning()<<"Editor error:"<<s;});
 QObject::connect(transport,&studio::BlocksWebView::messageReceived,[&](const QJsonObject&m){
  if(m.value("type").toString()!="qa")return;checks+=m.value("checks").toInt();
  if(!m.value("failures").toArray().isEmpty()){const auto shots=qEnvironmentVariable("STUDIO_TEST_SCREENSHOTS");if(!shots.isEmpty())editor.grab().save(shots+"/blocks-ev3-failure.png");qCritical()<<QJsonDocument(m).toJson();app.exit(1);return;}
  auto *view=editor.findChild<QWebEngineView*>();auto *target=view?view->focusProxy():nullptr;
  if(!target){qCritical()<<"No render widget";app.exit(1);return;}
  const auto drag=m.value("drag").toObject(),a=drag.value("from").toObject(),b=drag.value("to").toObject();
  const QPointF from(a.value("x").toDouble(),a.value("y").toDouble()),to(b.value("x").toDouble(),b.value("y").toDouble());
  const int before=drag.value("before").toInt();target->setFocus();
  clickMouse(target,QEvent::MouseButtonPress,from,Qt::LeftButton,Qt::LeftButton);
  for(int n=1;n<=12;n++)QTimer::singleShot(n*25,[=]{clickMouse(target,QEvent::MouseMove,from+(to-from)*(n/12.0),Qt::NoButton,Qt::LeftButton);});
  QTimer::singleShot(350,[=]{clickMouse(target,QEvent::MouseButtonRelease,to,Qt::LeftButton,Qt::NoButton);});
  QTimer::singleShot(600,[&,view,before]{
   view->page()->runJavaScript("JSON.stringify({count:RoboMostEditor.workspace.getAllBlocks().length,code:RoboMostEditor.compile().code})",[&,before](const QVariant&value){
    const auto result=QJsonDocument::fromJson(value.toString().toUtf8()).object();
    if(result.value("count").toInt()<=before||!result.value("code").toString().contains("SetMotorSpeed")){qCritical()<<"Native mouse drag failed"<<result;app.exit(1);return;}
    checks++;QTimer::singleShot(0,[&]{QString error;if(!editor.flush(&error)||!editor.cppSource().contains("SetMotorSpeed")){qCritical()<<"Native flush failed"<<error;app.exit(1);return;}
     checks++;editor.grab().save("blocks-ui-dark.png");editor.setDarkTheme(false);
     QTimer::singleShot(250,[&]{editor.grab().save("blocks-ui-light.png");qInfo()<<"Blocks UI checks:"<<checks;app.exit(0);});
    });
   });
  });
 });
 QObject::connect(&editor,&studio::BlocksEditor::readyChanged,[&](bool ready){if(!ready||started)return;started=true;QTimer::singleShot(400,[&]{QFile script(QString::fromUtf8(STUDIO_SOURCE_DIR)+"/tests/blocks_ui.browser.js");if(!script.open(QIODevice::ReadOnly)){qCritical()<<script.errorString();app.exit(1);return;}editor.findChild<QWebEngineView*>()->page()->runJavaScript(QString::fromUtf8(script.readAll()));});});
 QTimer::singleShot(30000,&app,[&]{qCritical()<<"Blocks UI integration timed out";app.exit(2);});return app.exec();
}
