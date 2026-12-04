#include "app/MainWindow.h"
#include "app/ProjectBundle.h"
#include "blocks/BlocksEditor.h"
#include "blocks/BlocksWebView.h"
#include "sim/World.h"
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QMenuBar>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QProcess>
#include <QMessageBox>
#include <QPointer>
#include <QJsonArray>
#include <QKeyEvent>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QTabWidget>
#include <QWebEngineView>
#include <QDebug>
#include <functional>

namespace {
bool illustrated(QPushButton *button) {
 if (!button) return false;
 for (auto *label : button->findChildren<QLabel*>()) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  if (!label->pixmap().isNull()) return true;
#else
  if (label->pixmap() && !label->pixmap()->isNull()) return true;
#endif
 }
 return false;
}
void inspectProjectChoice(studio::MainWindow &window, const QString &cardName, const QString &platform) {
 auto *card=window.findChild<QPushButton*>(cardName);if(!card)qFatal("Home card absent");
 bool inspected=false;
 QTimer::singleShot(0,&window,[&]{
  auto *dialog=window.findChild<QDialog*>("projectLanguageDialog");
  if(!dialog||!dialog->isVisible())qFatal("Home card did not open project choice");
  auto *family=dialog->findChild<QComboBox*>("projectPlatform");
  auto *controller=dialog->findChild<QComboBox*>("projectController");
  auto *chassis=dialog->findChild<QComboBox*>("projectChassis");
  auto *code=dialog->findChild<QPushButton*>("createCppProject");
  auto *blocks=dialog->findChild<QPushButton*>("createBlocksProject");
  if(!family||family->currentData()!=platform||family->count()!=1||family->isVisible()||family->isEnabled()||!controller||!controller->isVisible()||!chassis||chassis->isVisible()||!code||!blocks)
   qFatal("Project family controls are incomplete");
  for(auto *label:dialog->findChildren<QLabel*>())if(label->isVisible()&&QStringList{"Конструктор","Тележка"}.contains(label->text()))
   qFatal("Project creation repeats a hidden family or chassis choice");
  if(platform=="ev3") {
   if(controller->findData("EV3")<0||controller->findData("NXT")<0||controller->findData("SPIKE")<0||code->text()!="C++")
    qFatal("LEGO card did not preserve its controller/language choices");
  } else {
   if(controller->findData("E6")<0||controller->findData("M6")<0||controller->findData("E7")<0||controller->findData("H")>=0||
      chassis->findData("e6-standard")<0||chassis->findData("e6-sport")<0||chassis->findData("car")<0||code->text()!="Python")
    qFatal("ZMROBO card did not preserve its controller/Python choices and derived defaults");
   controller->setCurrentIndex(controller->findData("M6"));
   if(chassis->currentData()!="m6")qFatal("M6 controller did not choose its chassis");
  }
  inspected=true;dialog->reject();
 });
 card->click();
 if(!inspected||window.menuBar()->isVisible()||window.statusBar()->isVisible())qFatal("Cancelling project choice did not preserve clean home");
}
}

int main(int argc,char **argv){
 QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);QApplication app(argc,argv);
 QTemporaryDir temp;QCoreApplication::setOrganizationName("RoboMostTests");QCoreApplication::setApplicationName("BlocksMainWindow");
 QStandardPaths::setTestModeEnabled(true);QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
 // Import an unchanged legacy EV3 example and save the current portable format.
 const auto source=QString::fromUtf8(STUDIO_SOURCE_DIR)+"/tests/fixtures/block-project.iofe",path=temp.filePath("Копия блочной программы.robomost");
 QJsonObject fixture;QString fixtureError;const auto staging=temp.filePath("fixture");
 if(!studio::ProjectBundle::open(source,staging,&fixture,&fixtureError))qFatal("Example: %s",qPrintable(fixtureError));
 auto scene=fixture.value("scene").toObject();auto robots=scene.value("robots").toArray();auto robot=robots.first().toObject();
 robot["motorNames"]=QJsonObject{{"B","LEFT_DRIVE"}};robots[0]=robot;scene["robots"]=robots;fixture["scene"]=scene;
 auto otherRobot=robot;otherRobot["id"]=1;otherRobot["name"]="Другой робот";otherRobot["x"]=robot["x"].toDouble()+450;
 robots.append(otherRobot);scene["robots"]=robots;fixture["scene"]=scene;
 auto files=fixture["files"].toArray();files.append("other.cpp");fixture["files"]=files;
 auto programs=fixture["programs"].toArray();bool hasFirst=false;
 for(const auto &value:programs)if(value.toObject()["robot"].toInt()==0)hasFirst=true;
 if(!hasFirst)programs.append(QJsonObject{{"robot",0},{"file","main.cpp"},{"kind","blocks"},{"blockProject",fixture["blockProject"]}});
 programs.append(QJsonObject{{"robot",1},{"file","other.cpp"},{"kind","cpp"}});fixture["programs"]=programs;
 QFile otherSource(QDir(staging).filePath("other.cpp"));
 if(!otherSource.open(QIODevice::WriteOnly)||otherSource.write("#include \"ev3.h\"\nint main(){StopAllMotors();return 0;}\n")<0)qFatal("Other actor source fixture");otherSource.close();
 if(!studio::ProjectBundle::save(path,fixture,staging,{"main.cpp","other.cpp"},&fixtureError))qFatal("Named fixture: %s",qPrintable(fixtureError));
 studio::MainWindow window;window.resize(1460,940);window.show();
 if(window.menuBar()->isVisible()||window.statusBar()->isVisible())qFatal("Home exposes project menu or simulator status");
 int cards=0;for(auto *button:window.findChildren<QPushButton*>())if(button->property("homeAction").toBool())++cards;
 if(cards!=3||!illustrated(window.findChild<QPushButton*>("homeCreateProject"))||
    !illustrated(window.findChild<QPushButton*>("homeZMROBO"))||!illustrated(window.findChild<QPushButton*>("homeCreateField")))
  qFatal("Home must contain three illustrated construction/field cards");
 inspectProjectChoice(window,"homeCreateProject","ev3");inspectProjectChoice(window,"homeZMROBO","zmrobo");
 window.openProject(path);
 if(!window.menuBar()->isVisible())qFatal("Project menu did not return after opening a project");
 auto *editor=window.findChild<studio::BlocksEditor*>();if(!editor)qFatal("Blocks editor absent");
 bool expectBlockDiagnostic=false,sawBlockDiagnostic=false;
 auto *modalProbe=new QTimer(&app);modalProbe->setInterval(100);QObject::connect(modalProbe,&QTimer::timeout,[&]{for(auto *widget:QApplication::topLevelWidgets())if(auto *dialog=qobject_cast<QMessageBox*>(widget)){
  if(expectBlockDiagnostic&&dialog->windowTitle()=="Блоки робота"&&dialog->text().contains("исправь ошибки")){sawBlockDiagnostic=true;expectBlockDiagnostic=false;dialog->accept();}
  else qFatal("Unexpected modal %s: %s",qPrintable(dialog->windowTitle()),qPrintable(dialog->text()));
 }});modalProbe->start(); QObject::connect(editor->findChild<studio::BlocksWebView*>(),&studio::BlocksWebView::messageReceived,[](const QJsonObject&m){qInfo()<<"WIRE"<<m.value("type")<<m.value("revision")<<m.value("requestId");});bool tested=false,saveCompleted=false; QObject::connect(editor,&studio::BlocksEditor::fileActionRequested,[&](const QString&a){if(a=="save")saveCompleted=true;qInfo()<<"FILE ACTION"<<a;});QObject::connect(editor,&studio::BlocksEditor::errorOccurred,[](const QString&a){qWarning()<<"BLOCK ERROR"<<a;});
 auto invalidInactiveBlocks=[&]{
  auto *page=editor->findChild<QWebEngineView*>()->page();
  page->runJavaScript(QStringLiteral("(()=>{const p=RoboMostEditor.project();p.workspace.xml='<xml><block type=\"rc_start\"><next><block type=\"rc_saved_statement\"><data>{\"type\":\"command\",\"id\":\"MissingSavedCommand\",\"args\":[]}</data></block></next></block></xml>';RoboMostEditor.load(p);RoboMostEditor.action('open2d');return RoboMostEditor.compile().errors.length;})()"),[&](const QVariant &value){
   if(value.toInt()==0)qFatal("Invalid block fixture unexpectedly compiled");
   auto *wait=new QTimer(&app);wait->setInterval(40);QObject::connect(wait,&QTimer::timeout,[&,wait]{
    if(editor->errors().isEmpty())return;wait->stop();
    if(!editor->cppSource().isEmpty())qFatal("Invalid block snapshot retained old generated code");
    auto *robotPicker=window.findChild<QComboBox*>("robotPicker");
    auto *world=window.findChild<studio::World*>();if(!robotPicker||!world)qFatal("Multi-robot controls missing");
    robotPicker->setCurrentIndex(robotPicker->findData(1));
    if(robotPicker->currentData().toInt()!=1)qFatal("Could not select the other program");
    QAction *run=nullptr;for(auto *a:window.findChildren<QAction*>())if(a->text()=="▶ Старт в 2D")run=a;
    if(!run)qFatal("Native model start action missing");
    const auto before=world->snapshot(0).value("time");expectBlockDiagnostic=true;run->trigger();
    if(!sawBlockDiagnostic)qFatal("Inactive invalid blocks were allowed to reuse their old successful source");
    for(auto *process:window.findChildren<QProcess*>())if(process->state()!=QProcess::NotRunning)qFatal("A process started despite invalid inactive blocks");
    for(auto *builder:window.findChildren<studio::BuildManager*>())if(builder->busy())qFatal("A compiler started despite invalid inactive blocks");
    if(world->snapshot(0)["time"]!=before)qFatal("Model advanced despite invalid inactive blocks");
    robotPicker->setCurrentIndex(robotPicker->findData(0));
    // The model remains open when its selected robot changes. Open the saved
    // program tab as a user would before waiting for its suspended document.
    // A hidden editor deliberately starts no browser or startup timer.
    bool selectedEditor = false;
    for (auto *tabs : window.findChildren<QTabWidget*>())
     if (tabs->indexOf(editor) >= 0) { tabs->setCurrentWidget(editor); selectedEditor = true; break; }
    if (!selectedEditor) qFatal("Block program tab missing after returning to its robot");
    auto *restored=new QTimer(&app);restored->setInterval(40);QObject::connect(restored,&QTimer::timeout,[&,restored]{
     if(!editor->isReady()||editor->errors().isEmpty())return;restored->stop();
     if(!editor->project()["workspace"].toObject()["xml"].toString().contains("MissingSavedCommand")||!editor->cppSource().isEmpty())qFatal("Invalid XML was lost when switching robot context");
     qInfo()<<"MainWindow home/families/EV3 named blocks/save/reopen/themes/no-fullscreen/export and inactive invalid-block protection: PASS";app.exit(0);
    });restored->start();
   });wait->start();
  });
 };
 QObject::connect(editor,&studio::BlocksEditor::readyChanged,[&](bool ready){if(!ready||tested)return;tested=true;
  QTimer::singleShot(350,[&]{
   auto *view=editor->findChild<QWebEngineView*>();if(!view)qFatal("Embedded view absent");
   const QString script=QStringLiteral("(()=>{const blocks=RoboMostEditor.workspace.getAllBlocks(),b=blocks.find(b=>b.type==='ev3_SetMotorSpeed'&&b.getFieldValue('PORT')==='B');if(!b)throw Error('Example motor not loaded');b.setFieldValue('LEFT_DRIVE','PORT');b.getInputTargetBlock('SPEED').setFieldValue('47','NUM');return RoboMostEditor.project().workspace.xml;})()");
   view->page()->runJavaScript(script,[&,view](const QVariant&value){
    if(!value.toString().contains(">47<")||!value.toString().contains("LEFT_DRIVE"))qFatal("Live named workspace edit did not apply");
    // Send Ctrl+S through the browser. Native bridge→MainWindow saveSources()
    // must flush before packaging, even before its 60ms change debounce fires.
    QTimer::singleShot(0,[view]{view->page()->runJavaScript("document.dispatchEvent(new KeyboardEvent('keydown',{key:'s',code:'KeyS',ctrlKey:true,bubbles:true,cancelable:true}));",[](const QVariant&v){qInfo()<<"KEYDISPATCH"<<v;});});
    auto *saveWait=new QTimer(&app);saveWait->setInterval(100);QObject::connect(saveWait,&QTimer::timeout,[&,saveWait]{if(!saveCompleted)return;saveWait->stop();
     QJsonObject saved;QString error;const auto unpack=temp.filePath("reopened");
     if(!studio::ProjectBundle::open(path,unpack,&saved,&error))qFatal("Saved bundle: %s",qPrintable(error));
     const auto xml=saved.value("blockProject").toObject().value("workspace").toObject().value("xml").toString();
     bool perRobot=false;for(const auto &value:saved.value("programs").toArray()){
      const auto row=value.toObject();if(row.value("robot").toInt()==0&&row.value("kind")=="blocks"&&
       row.value("blockProject").toObject().value("workspace").toObject().value("xml").toString().contains("LEFT_DRIVE"))perRobot=true;
     }
     if(!perRobot)qFatal("Saved blocks are not attached to their robot program");
     QFile cpp(QDir(unpack).filePath(saved.value("entry").toString()));
     if(saved.value("language").toString()!="blocks"||!xml.contains(">47<")||!xml.contains("LEFT_DRIVE")||!cpp.open(QIODevice::ReadOnly)){qCritical()<<"SAVED"<<saved<<"CPP"<<cpp.fileName()<<cpp.errorString()<<"CURRENT"<<editor->project();for(auto *output:window.findChildren<QPlainTextEdit*>())qWarning()<<"OUTPUT"<<output->toPlainText().right(1000);qFatal("Save did not include latest XML and generated C++");}
     const auto generated=cpp.readAll();
     if(!generated.contains("constexpr MotorPort LEFT_DRIVE = B;")||!generated.contains("SetMotorSpeed(::LEFT_DRIVE, 47.0)"))qFatal("Named port declaration/call missing from saved generated C++");
     window.grab().save("blocks-mainwindow-dark.png");window.openProject(path);
     auto *reopenWait=new QTimer(&app);reopenWait->setInterval(40);
     QObject::connect(reopenWait,&QTimer::timeout,[&,reopenWait]{
      if(!editor->isReady())return;
      if(!editor->project().value("workspace").toObject().value("xml").toString().contains(">47<")||!editor->cppSource().contains("47.0"))qFatal("Reopened workspace/source mismatch");
      reopenWait->stop();
      auto *page=editor->findChild<QWebEngineView*>()->page();
      page->runJavaScript("RoboMostEditor.layout.setCodeVisible(true);RoboMostEditor.workspace.getToolbox().setSelectedCategoryById('control');RoboMostEditor.navigation.setVisible(true);");
      QTimer::singleShot(250,[&,page]{
       window.grab().save("blocks-mainwindow-dark.png");auto *light=window.findChild<QAction*>("themeLight");if(!light)qFatal("Light theme action absent");light->trigger();
       QTimer::singleShot(250,[&,page]{
        window.grab().save("blocks-mainwindow-light.png");const auto nativeState=window.windowState();const auto nativeSize=window.size();
        page->runJavaScript("(()=>{const absent=!document.getElementById('fullscreen')&&!Array.from(document.querySelectorAll('header button')).some(b=>/На весь экран|Назад/.test(b.textContent));RoboMostEditor.action('fullscreen');return absent;})()",[&,page,nativeState,nativeSize](const QVariant &absent){
         if(!absent.toBool())qFatal("Standalone blocks toolbar still exposes fullscreen or back");
         QTimer::singleShot(160,[&,page,nativeState,nativeSize]{
          if(window.windowState()!=nativeState||window.size()!=nativeSize)qFatal("Legacy embedded fullscreen action changed the native application window");
          auto *picker=new QTimer(&app);picker->setInterval(80);
          QObject::connect(picker,&QTimer::timeout,[&,picker]{for(auto *widget:QApplication::topLevelWidgets())if(auto *dialog=qobject_cast<QFileDialog*>(widget)){if(!dialog->isVisible())continue;dialog->setDirectory(temp.path());dialog->selectFile("program.cpp");QPointer<QFileDialog> safe(dialog);QTimer::singleShot(200,[safe]{if(safe){qInfo()<<"EXPORT SELECT"<<safe->selectedFiles();QMetaObject::invokeMethod(safe,"accept",Qt::DirectConnection);}});picker->stop();break;}});
          picker->start();page->runJavaScript("RoboMostEditor.action('exportCpp');");
          auto *exportWait=new QTimer(&app);exportWait->setInterval(100);QObject::connect(exportWait,&QTimer::timeout,[&,exportWait]{QFile exported(temp.filePath("program.cpp"));if(!exported.exists())return;exportWait->stop();if(!exported.open(QIODevice::ReadOnly)||!exported.readAll().contains("SetMotorSpeed(::LEFT_DRIVE, 47.0)"))qFatal("Native C++ export failed");invalidInactiveBlocks();});exportWait->start();
         });
        });
       });
      });
     });reopenWait->start();
    });saveWait->start();
   });
  });
 });
 QTimer::singleShot(90000,&app,[&]{qCritical()<<"MainWindow WebEngine integration timed out";app.exit(2);});return app.exec();
}
