// Real MainWindow regression for the independent Arduino workspace and its
// project lifecycle, including protection of the hidden robot workspace.
#include <QtWidgets>
#include <QtNetwork>
#include <QtTest/QTest>
#include <cmath>
#include <iostream>
#include <stdexcept>
#define private public
#include "app/MainWindow.h"
#undef private
#include "arduino/CircuitWorkspace.h"
#include "arduino/ComponentCatalog.h"
#include "arduino/ComponentAppearance.h"
#include "arduino/ArduinoToolchain.h"
#include "arduino/AvrSimulator.h"
#include "editor/CodeEditor.h"
#include "sim/World.h"
#include "ui/Theme.h"

namespace {
int checks=0;
void check(bool ok,const char *message){++checks;std::cerr<<checks<<" "<<message<<"\n";if(!ok)throw std::runtime_error(message);}
void settle(){for(int i=0;i<4;++i){QApplication::processEvents(QEventLoop::AllEvents,30);QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);}}
void key(QWidget *target,int key,Qt::KeyboardModifiers modifiers){QKeyEvent press(QEvent::KeyPress,key,modifiers);QApplication::sendEvent(target,&press);QKeyEvent release(QEvent::KeyRelease,key,modifiers);QApplication::sendEvent(target,&release);settle();}
bool usableCodeArea(studio::CodeEditor *editor,QWidget *page,QWidget *controls){
    if(!editor||!page||!controls||!editor->isVisible()||controls->parentWidget()!=page)return false;
    const QRect sourceRect(editor->mapTo(page,QPoint()),editor->size());
    const int sourceHeight=page->height()-controls->height()-24;
    return editor->width()>=page->width()*.85&&editor->height()>=sourceHeight*.70&&
        !sourceRect.intersects(controls->geometry())&&page->rect().contains(controls->geometry());
}
}
int main(int argc,char **argv){
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    QTemporaryDir temp;
    QCoreApplication::setOrganizationName("RoboMostArduinoTests");
    QCoreApplication::setApplicationName("ArduinoApplication");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    QStandardPaths::setTestModeEnabled(true);
    QSettings().setValue("ui/theme","dark");
    try{
        studio::MainWindow window;window.resize(1460,940);window.show();settle();
        auto *home=window.findChild<QPushButton *>("homeArduinoCircuits");
        check(home&&home->isVisible(),"Welcome exposes the Arduino circuits entry");
        auto robotScene=studio::World::defaultScene("empty");robotScene["description"]="Arduino integration keeps the robot world";
        QString error;check(window.m_world->loadScene(robotScene,&error),qPrintable(error));
        const auto originalRobotScene=window.m_world->scene();const auto originalRobotState=window.m_world->state();
        const auto chooseUno = [](std::function<void()> after = {}) {
            QTimer::singleShot(0, [after] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog || dialog->objectName() != "projectLanguageDialog") qFatal("Missing Arduino picker");
                auto *boards = dialog->findChild<QComboBox *>("projectController");
                if (!boards || boards->currentData() != "UNO") qFatal("Expected Uno by default");
                if (after) QTimer::singleShot(0, qApp, after);
                dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
            });
        };
        chooseUno();
        home->click();settle();
        auto *circuits=window.m_arduino;
        check(circuits&&window.m_stack->currentWidget()==circuits,"Home opens the independent circuits workspace");
        auto *sections=circuits->findChild<QTabWidget *>("arduinoSectionTabs");
        auto *codePage=circuits->findChild<QWidget *>("arduinoCodePage");
        auto *assemblyPage=circuits->findChild<QWidget *>("circuitAssemblyPage");
        auto *buildToolbar=circuits->findChild<QToolBar *>("arduinoBuildToolbar");
        auto *view=circuits->findChild<QGraphicsView *>("circuitView");
        check(sections&&sections->count()==2&&codePage&&assemblyPage,"Arduino has two persistent Code and Assembly pages");
        check(sections->widget(0)==codePage&&sections->widget(1)==assemblyPage&&sections->currentIndex()==0,
              "Arduino opens on the full Code tab, with Assembly as its second tab");
        check(buildToolbar&&!buildToolbar->isVisible()&&window.menuBar()->isVisible()&&codePage->isVisible()&&!view->isVisible(),
              "The Code tab uses the application menu without a duplicate build toolbar or hidden circuit canvas");
        auto *compileAction=circuits->findChild<QAction *>("arduinoCompile");
        auto *compileMenu=window.findChild<QAction *>("arduinoCompileMenu");
        check(compileAction&&compileMenu&&compileMenu->isVisible()&&compileMenu->text().contains(QString::fromUtf8("Проверить")),
              "Code exposes its readable code-check action in the normal Program menu");
        for(const auto &name:{"arduinoRunButton","arduinoStopButton","arduinoUploadButton"}){
            auto *control=circuits->findChild<QToolButton *>(name);
            check(control&&control->isVisible()&&control->defaultAction()&&!control->icon().isNull(),
                  "Code exposes the three visible run, stop and physical-board pictograms");
            check(control->width()>=44&&control->height()>=44&&control->iconSize().width()>=24,
                  "Run controls have large readable click targets and symbols");
        }
        sections->setCurrentIndex(1);settle();
        auto *cards=circuits->findChild<QListWidget *>("componentCards");
        check(cards&&cards->isVisible()&&cards->count()>15,"Assembly shows a thumbnail component catalog");
        for(const auto &id:{"arduino-uno","arduino-nano","arduino-mega","breadboard-mini","breadboard-half","breadboard-full","led","button"}){
            check(studio::arduino::ComponentAppearance::has(id)&&!studio::arduino::ComponentAppearance::image(id).isNull(),
                  "The integrated app loads supplied component artwork instead of silently using a fallback");
            const auto *definition=studio::arduino::ComponentCatalog::find(id);
            const auto visualPins=studio::arduino::ComponentAppearance::pins(id);
            check(definition&&!visualPins.isEmpty(),"Supplied component artwork has an explicit contact map");
            bool allAligned=true;
            for(const auto &pin:visualPins){
                bool matched=false;
                for(const auto &electrical:definition->pins)if(electrical.id==pin.id&&QLineF(electrical.position,pin.position).length()<.01)matched=true;
                allAligned&=matched;
            }
            check(allAligned,"Visual sockets and the electrical catalog share identical pin coordinates");
        }
        bool resistorCard=false;
        for(int i=0;i<cards->count();++i){
            auto *item=cards->item(i);
            const auto id=item->data(Qt::UserRole).toString();
            const auto *definition=studio::arduino::ComponentCatalog::find(id);
            check(definition&&definition->implemented&&!item->icon().isNull(),
                  "Every catalog card has artwork and a real implemented component model");
            resistorCard|=id=="resistor";
        }
        check(resistorCard,"The available thumbnail catalog includes the ordinary resistor");
        {
            studio::arduino::CircuitWorkspace steppers;
            steppers.resize(1120,760);steppers.show();
            auto *stepperTabs=steppers.findChild<QTabWidget *>("arduinoSectionTabs");
            auto *stepperView=steppers.findChild<QGraphicsView *>("circuitView");
            auto *stepperCards=steppers.findChild<QListWidget *>("componentCards");
            stepperTabs->setCurrentIndex(1);
            QMap<QString,QString> partIds;
            const QStringList types{"stepper-28byj48","stepper-nema17","stepper-driver-uln2003","stepper-driver-a4988","stepper-driver-drv8825","stepper-driver-s2210"};
            for(int index=0;index<types.size();++index){
                const auto type=types[index];bool cardPresent=false;
                for(int row=0;row<stepperCards->count();++row)if(stepperCards->item(row)->data(Qt::UserRole).toString()==type)cardPresent=true;
                check(cardPresent,"Each supplied stepper motor and driver has a selectable catalog card");
                const auto id=steppers.addComponent(type,{double(index%3)*220,double(index/3)*240});
                check(!id.isEmpty(),"Each stepper catalog card creates a real circuit component");partIds[type]=id;
            }
            const auto selectPart=[&](const QString &id){
                stepperView->scene()->clearSelection();
                for(auto *item:stepperView->scene()->items())if(item->data(0).toString()=="circuitPart"&&item->data(1).toString()==id)item->setSelected(true);
                settle();
            };
            const auto nema=partIds.value("stepper-nema17");selectPart(nema);
            auto *steps=steppers.findChild<QDoubleSpinBox *>("parameter_stepsPerRevolution");
            check(steps&&steps->value()==200&&steps->minimum()>=1,"NEMA motor exposes a positive full-step count per revolution");
            check(!steppers.findChild<QWidget *>("parameter_windingResistance")&&!steppers.findChild<QWidget *>("parameter_ratedCurrent")&&!steppers.findChild<QWidget *>("parameter_noLoadRpm"),
                  "Stepper properties hide winding internals and do not label position as motor RPM");
            const auto saved=steppers.document().toJson();
            for(bool light:{true,false}){
                steppers.setLightTheme(light);
                studio::arduino::CircuitResult position;position.success=true;position.states[nema]=451.8;position.states[nema+"/shaftAngleDegrees"]=91.8;position.states[nema+"/stepCount"]=251;
                position.texts[nema]=QString::fromUtf8("451,8° · 251 шаг");steppers.applySimulationResult(position);settle();
                auto *reading=steppers.findChild<QLabel *>("componentPositionReading");
                check(reading&&reading->text()==position.texts.value(nema),"Both themes display the simulated stepper angle and step count without altering their units");
                check(steppers.document().toJson()==saved,"Stepper motion and theme updates preserve the circuit and its motor parameters");
            }
            selectPart(partIds.value("stepper-28byj48"));
            check(!steppers.findChild<QWidget *>("parameter_stepsPerRevolution")&&!steppers.findChild<QWidget *>("parameter_nominalVoltage")&&steppers.findChild<QLabel *>("componentPositionReading"),
                  "The fixed geared motor shows its position without exposing physical model coefficients");
            selectPart(partIds.value("stepper-driver-a4988"));
            check(steppers.findChild<QDoubleSpinBox *>("parameter_currentLimit")&&!steppers.findChild<QWidget *>("parameter_stepsPerRevolution"),
                  "The stepper driver exposes its current setting separately from motor geometry");
            bool stepHint=false;
            for(auto *item:stepperView->scene()->items())if(item->data(1).toString()==partIds.value("stepper-driver-a4988")+":STEP")stepHint=item->toolTip().contains(QString::fromUtf8("импульсы шагов"));
            check(stepHint,"Driver STEP pin has a readable explanation of its electrical role");
            steppers.close();settle();
        }
        {
            // This supplied picture has two unnumbered columns before printed
            // column1. Stable saved IDs must not leak as misleading lab labels.
            studio::arduino::CircuitWorkspace labels;
            studio::arduino::CircuitDocument labelDocument;
            studio::arduino::CircuitComponent full;
            full.id="full";full.typeId="breadboard-full";
            full.parameters=studio::arduino::ComponentCatalog::find(full.typeId)->defaults;
            labelDocument.components.append(full);
            check(labels.setDocument(labelDocument,&error),"Full-board public label verification document loads");
            auto *labelView=labels.findChild<QGraphicsView *>("circuitView");
            QGraphicsItem *numbered=nullptr,*extra=nullptr;
            for(auto *graphic:labelView->scene()->items()){
                if(graphic->data(1).toString()=="full:A3")numbered=graphic;
                if(graphic->data(1).toString()=="full:A1")extra=graphic;
            }
            check(numbered&&extra&&numbered->toolTip().isEmpty()&&extra->toolTip().isEmpty(),
                  "Breadboard sockets have no pop-up pin labels in the child-facing interface");
            check(QLineF(numbered->scenePos(),extra->scenePos()+QPointF(20,0)).length()<.01,
                  "Printed A1 is anchored to the picture's third terminal hole at two physical pitches");
            studio::arduino::CircuitResult reading;reading.success=true;reading.voltages.insert("full:A3",2.5);
            labels.applySimulationResult(reading);
            check(numbered->toolTip().isEmpty()&&extra->toolTip().isEmpty(),
                  "Simulation readout does not add unwanted tooltips to breadboard sockets");
        }
        check(!circuits->findChild<QWidget *>("circuitProperties"),"There is no permanent side properties panel");
        QString code="// unsaved Arduino buffer\nvoid setup() {\n}\nvoid loop() {\n}\n";
        for(int i=0;i<60;++i)code+="// source line "+QString::number(i)+"\n";
        check(circuits->setSourceFile("sketch.ino",code),"User edits an unsaved Arduino source file");
        const auto resistor=circuits->addComponent("resistor",{260,130});
        const auto battery=circuits->addComponent("battery-9v",{50,120});
        check(!resistor.isEmpty()&&!battery.isEmpty()&&circuits->connectPins({battery,"p"},{resistor,"a"},QColor("#000000")),"User circuit has real components and a black wire");
        check(circuits->isModified(),"Unsaved circuit edits are tracked");
        auto *edit=circuits->findChild<studio::CodeEditor *>();
        check(view&&edit,"Circuits use a persistent graphics view and text editor");
        view->scale(1.3,1.3);view->centerOn(210,80);settle();
        auto cursor=edit->textCursor();cursor.setPosition(3);cursor.setPosition(18,QTextCursor::KeepAnchor);edit->setTextCursor(cursor);edit->verticalScrollBar()->setValue(8);
        const auto document=circuits->document().toJson();const auto selected=view->scene()->selectedItems();
        const auto transform=view->transform();const auto centre=view->mapToScene(view->viewport()->rect().center());const auto scroll=edit->verticalScrollBar()->value();
        const auto selection=edit->textCursor().selectedText();const auto anchor=edit->textCursor().anchor(),position=edit->textCursor().position();
        for(bool light:{true,false}){
            window.setTheme(light);settle();
            check(window.m_stack->currentWidget()==circuits&&circuits->isLightTheme()==light,"Global theme updates the active circuits workspace");
            check(circuits->document().toJson()==document&&circuits->isModified(),"Theme preserves unsaved code, circuit, parameters, board and wire colors");
            check(circuits->findChild<studio::CodeEditor *>()==edit&&edit->textCursor().anchor()==anchor&&edit->textCursor().position()==position&&edit->textCursor().selectedText()==selection,"Theme preserves the editor object and exact text selection");
            check(edit->verticalScrollBar()->value()==scroll&&view->transform()==transform&&QLineF(centre,view->mapToScene(view->viewport()->rect().center())).length()<2,"Theme preserves text scrolling and circuit zoom/pan");
            check(view->scene()->selectedItems()==selected,"Theme preserves the same selected graphics objects");
            check(window.m_world->scene()==originalRobotScene&&window.m_world->state()==originalRobotState,"Theme and circuits leave the hidden robot field unchanged");
            const auto shots=QString::fromLocal8Bit(qgetenv("STUDIO_TEST_SCREENSHOTS"));
            if(!shots.isEmpty()){QDir().mkpath(shots);check(window.grab().save(QDir(shots).filePath(light?"arduino-application-light.png":"arduino-application-dark.png")),"Actual integrated workspace screenshot saves");}
        }
        sections->setCurrentIndex(0);settle();
        check(codePage->isVisible()&&!view->isVisible()&&!cards->isVisible(),
              "Switching back to Code dedicates the working area to source editing");
        check(usableCodeArea(edit,codePage,circuits->findChild<QWidget *>("arduinoRunControls")),
              "The code editor fills the source area and leaves its intentional controls footer unobstructed");
        check(circuits->document().toJson()==document&&view->scene()->selectedItems()==selected,
              "Tab switching preserves unsaved source, graph and graphics selection");
        const auto shots=QString::fromLocal8Bit(qgetenv("STUDIO_TEST_SCREENSHOTS"));
        if(!shots.isEmpty())check(window.grab().save(QDir(shots).filePath("arduino-application-code.png")),
                                  "Actual full Code tab screenshot saves");
        const auto robotLog=window.m_output->toPlainText();
        edit->setFocus();window.activateWindow();settle();
        for(auto modifiers:{Qt::KeyboardModifiers(Qt::NoModifier),Qt::KeyboardModifiers(Qt::ControlModifier),Qt::KeyboardModifiers(Qt::ShiftModifier)}){
            key(edit,Qt::Key_F5,modifiers);
            check(window.m_stack->currentWidget()==circuits&&!window.m_running&&!window.buildBusy(),"F5 variants never open or run the hidden robot workspace");
            check(window.m_world->scene()==originalRobotScene&&window.m_world->state()==originalRobotState&&window.m_output->toPlainText()==robotLog,"Robot shortcuts do not mutate the hidden world or its log");
        }
        // Triggering the registered actions covers menu dispatch independently
        // of the platform shortcut routing used by the headless Qt plugin.
        for(auto *action:{window.findChild<QAction *>("open2DAction"),window.m_runAction,window.m_stopAction}){
            check(action,"Existing robot actions remain registered");action->trigger();settle();
            check(window.m_stack->currentWidget()==circuits&&!window.m_running&&!window.buildBusy(),"Registered robot actions cannot escape an active circuits editor");
        }
        // Compile uses the official SDK, but the deliberately invalid port can
        // never address a real board. Stop is delivered after compile completion
        // and before the queued upload callback, matching a real UI event race.
        if(circuits->toolchain()->available()){
            auto *port=circuits->findChild<QComboBox *>("arduinoPort");
            check(port,"Real upload has an explicit port selector");
            port->setCurrentText("ROBOMOST_TEST_NO_PHYSICAL_BOARD");
            QEventLoop uploadLoop;QTimer deadline;deadline.setSingleShot(true);
            bool compiled=false,uploadAttempted=false,timedOut=false;
            QObject::connect(&deadline,&QTimer::timeout,&uploadLoop,[&]{timedOut=true;uploadLoop.quit();});
            const auto completion=QObject::connect(circuits->toolchain(),&studio::arduino::ArduinoToolchain::completed,&uploadLoop,
                [&](const QString &operation,bool success,const QJsonObject &){
                    if(operation=="upload"){uploadAttempted=true;uploadLoop.quit();}
                    if(operation=="compile"){
                        compiled=success;
                        circuits->findChild<QAction *>("circuitStop")->trigger();
                        QTimer::singleShot(150,&uploadLoop,&QEventLoop::quit);
                    }
                });
            deadline.start(45000);
            circuits->findChild<QAction *>("arduinoUpload")->trigger();
            uploadLoop.exec();
            QObject::disconnect(completion);
            check(compiled&&!timedOut,"Actual Arduino compile completes before the scheduled-upload cancellation check");
            check(!uploadAttempted&&!circuits->toolchain()->busy(),
                  "Stop between compilation and queued upload prevents any firmware transfer");
        }
        circuits->closeRequested();settle();
        check(window.m_stack->currentIndex()==0&&window.m_arduino==circuits,"Returning home retains Arduino until another project is chosen");
        home=window.findChild<QPushButton *>("homeArduinoCircuits");
        check(home,"Arduino entry remains available on return home");
        chooseUno([] {
            if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                prompt->button(QMessageBox::Cancel)->click();
        });
        home->click();settle();
        check(window.m_stack->currentIndex()==0&&circuits->document().toJson()==document&&circuits->isModified(),
              "Cancel keeps unsaved Arduino code and circuit out of the new draft");
        check(circuits->findChild<studio::CodeEditor *>()==edit&&edit->textCursor().selectedText()==selection&&view->scene()->selectedItems()==selected&&view->transform()==transform,
              "Cancelling a replacement preserves editor selection and graphics view objects");

        const auto savedProject = temp.filePath("Blink.rmcircuit");
        bool offeredArduinoSave = false;
        const auto chooseFile = [](QFileDialog *dialog, const QString &path) {
            const QFileInfo file(path);
            dialog->setDirectory(file.absolutePath());
            dialog->selectFile(file.fileName());
            if (auto *name = dialog->findChild<QLineEdit *>("fileNameEdit")) name->setText(file.fileName());
            QMetaObject::invokeMethod(dialog, "accept");
        };
        const auto selectSavePath = [&](const QString &path) {
            if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                offeredArduinoSave = dialog->nameFilters().contains(QStringLiteral("Проект Arduino (*.rmcircuit)"));
                chooseFile(dialog, path);
            }
        };
        chooseUno([&] {
            if (auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                QTimer::singleShot(0, [&] { selectSavePath(savedProject); });
                prompt->button(QMessageBox::Save)->click();
            }
        });
        home->click();settle();
        check(offeredArduinoSave&&QFileInfo(savedProject).isFile(),"The replacement prompt offers to save a single Arduino project file");
        check(window.m_stack->currentWidget()==circuits&&circuits->projectPath().isEmpty()&&circuits->document().components.isEmpty()&&
              !circuits->isModified()&&sections->currentIndex()==0,"The Arduino home card opens a clean unbound draft");
        check(QSettings().value("projects/recent").toStringList()==QStringList{savedProject},"Saving an Arduino project updates persisted history only for the named project");

        circuits->closeRequested();settle();
        QPushButton *recentCard=nullptr;
        for (auto *button : window.findChildren<QPushButton *>())
            if (button->property("projectPath").toString() == savedProject) { recentCard=button; break; }
        check(recentCard&&recentCard->isVisible(),"Saved Arduino project appears among recent home cards immediately");
        recentCard->click();settle();
        check(circuits->projectPath()==savedProject&&circuits->document().toJson()==document&&!circuits->isModified(),
              "Recent home card restores the saved Arduino board, source and wiring");
        auto *recentMenu=window.findChild<QMenu *>("arduinoRecentProjectsMenu");
        check(recentMenu&&QMetaObject::invokeMethod(recentMenu,"aboutToShow")&&!recentMenu->actions().isEmpty()&&
              recentMenu->actions().first()->text()=="Blink",
              "Arduino's project menu shows the same saved recent project");

        const auto secondProject = temp.filePath("Blink-copy.rmcircuit");
        offeredArduinoSave = false;
        QTimer::singleShot(0, [&] { selectSavePath(secondProject); });
        check(circuits->saveProjectInteractive(true)&&offeredArduinoSave&&
              QSettings().value("projects/recent").toStringList()==QStringList{secondProject,savedProject},
              "Arduino Save As promotes the new file without removing the original");

        bool defaultProjectFilterIncludesArduino = false;
        QTimer::singleShot(0, [&] {
            if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                defaultProjectFilterIncludesArduino = dialog->selectedNameFilter().contains("*.rmcircuit");
                chooseFile(dialog, savedProject);
            }
        });
        window.openProjectDialog();settle();
        check(defaultProjectFilterIncludesArduino&&circuits->projectPath()==savedProject&&
              QSettings().value("projects/recent").toStringList()==QStringList{savedProject,secondProject},
              "General Open Project displays Arduino files in its default filter and promotes the opened project");

        const auto localData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        const auto robotSketches = QDir(localData).filePath("robot-sketch-links");
        check(QDir().mkpath(robotSketches),"Temporary robot sketch area is writable");
        QTemporaryDir link(QDir(robotSketches).filePath("test-XXXXXX"));
        const auto robotProject = link.filePath("robot-sketch.rmcircuit");
        check(link.isValid()&&circuits->document().save(robotProject,&error),"Robot-linked sketch fixture saves like a model-created draft");
        window.openArduinoRobotCode(robotProject,{},false,true,QStringLiteral("robot-1"));settle();
        check(window.arduinoSceneProgramActive()&&circuits->projectPath()==robotProject&&circuits->document().toJson()==document&&
              QSettings().value("projects/recent").toStringList()==QStringList{savedProject,secondProject},
              "Reopening a linked robot sketch preserves its graph and never adds its internal file to history");
        window.openArduinoRobotCode(robotProject,{},true,true,QStringLiteral("robot-2"));settle();
        check(window.arduinoSceneProgramActive()&&window.m_arduinoSceneWater&&circuits->document().toJson()==document,
              "Reentering a water-linked sketch resumes the same Arduino workspace");

        circuits->closeRequested();settle();
        bool pickedNano=false;
        QTimer::singleShot(0, [&] {
            if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                auto *controllers=dialog->findChild<QComboBox *>("projectController");
                const int nano = controllers ? controllers->findData(QStringLiteral("NANO")) : -1;
                pickedNano=nano>=0;
                if (pickedNano) controllers->setCurrentIndex(nano);
                dialog->accept();
            }
        });
        window.findChild<QPushButton *>("homeNewProject")->click();settle();
        check(pickedNano&&window.m_stack->currentWidget()==circuits&&circuits->projectPath().isEmpty()&&
              circuits->document().boardId=="nano"&&circuits->document().sources.contains("sketch.ino")&&
              sections->count()==2&&sections->widget(1)==assemblyPage,
              "Creating an Arduino Nano project through the common dialog opens its code and circuit pages");
        check(window.m_world->scene()==originalRobotScene,"Circuits home round trip preserves existing robots and field");
        QFile robotProgram(temp.filePath("Robot.cpp"));
        check(robotProgram.open(QIODevice::WriteOnly)&&robotProgram.write("int main() { return 0; }\n")>0,
              "Robot command-dock verification has a real source file");
        robotProgram.close();
        {
            const QScopedValueRollback<bool> loading(window.m_loading, true);
            window.openSource(robotProgram.fileName());
        }
        window.m_stack->setCurrentWidget(window.m_workspace);
        window.showCodePage();settle();
        auto *commands=window.findChild<QDockWidget *>("commandsDock");
        check(commands&&commands->isVisible()&&window.dockWidgetArea(commands)==Qt::RightDockWidgetArea&&
              !window.findChild<QDockWidget *>("projectDock"),"Robot editor restores its right-hand command list");
        window.setTheme(true);settle();window.setTheme(false);settle();
        check(commands->isVisible()&&window.dockWidgetArea(commands)==Qt::RightDockWidgetArea,
              "Both themes retain the right-hand command list");
        check(window.m_world->scene()==originalRobotScene,"Returning to the robot editor does not replace its field");
        if(!shots.isEmpty()){
            // Additional layout evidence only: use the real MainWindow and a
            // temporary test circuit, never expose this fixture as a lesson.
            circuits->closeRequested();settle();
            auto *captureHome=window.findChild<QPushButton *>("homeArduinoCircuits");
            check(captureHome,"Layout capture can reopen the existing circuits workspace");chooseUno();captureHome->click();settle();
            studio::arduino::CircuitDocument captureDocument;
            captureDocument.sources["sketch.ino"]="void setup() {\n    pinMode(13, OUTPUT);\n}\n\nvoid loop() {\n    digitalWrite(13, HIGH);\n    delay(1000);\n    digitalWrite(13, LOW);\n    delay(1000);\n}\n";
            check(circuits->setDocument(captureDocument,&error),"Temporary layout verification document loads");
            const auto board=circuits->addComponent("arduino-uno",{-240,-20});
            const auto mini=circuits->addComponent("breadboard-mini",{40,110});
            const auto resistance=circuits->addComponent("resistor",{100,70});
            const auto diode=circuits->addComponent("led",{100,40});
            check(!board.isEmpty()&&!mini.isEmpty()&&!resistance.isEmpty()&&!diode.isEmpty(),"Layout fixture uses actual supplied component models");
            check(circuits->connectPins({board,"D13"},{diode,"p"},QColor("#e44141"))&&
                  circuits->connectPins({diode,"n"},{resistance,"a"},QColor("#2687dc"))&&
                  circuits->connectPins({resistance,"b"},{board,"GND"},QColor("#202020")),"Layout fixture has genuine routed-circuit endpoints");
            settle();
            if(auto *port=circuits->findChild<QComboBox *>("arduinoPort"))port->setCurrentText(QString());
            QJsonArray layouts;
            for(const auto &requested:QList<QSize>{{1460,940},{940,820}})for(bool light:{true,false}){
                window.resize(requested);window.setTheme(light);sections->setCurrentIndex(0);settle();
                auto *captureEditor=circuits->findChild<studio::CodeEditor *>();
                check(usableCodeArea(captureEditor,codePage,circuits->findChild<QWidget *>("arduinoRunControls")),
                      "Full and compact Code pages retain the complete editor area in both themes");
                QJsonArray controls;
                for(const auto &name:{"arduinoCompile","arduinoRunButton","arduinoUploadButton","arduinoStopButton"}){
                    auto *action=circuits->findChild<QAction *>(name);
                    QWidget *control=action?buildToolbar->widgetForAction(action):circuits->findChild<QToolButton *>(name);
                    const bool visible=control&&control->isVisible()&&window.rect().contains(QRect(control->mapTo(&window,QPoint()),control->size()));
                    check(visible,"Main build actions remain visibly accessible at the requested window size");
                    controls.append(QJsonObject{{"action",name},{"visible",visible}});
                }
                const QString sizeName=requested.width()<1000?"compact-":"";
                const QString theme=light?"light":"dark";
                check(window.grab().save(QDir(shots).filePath("arduino-application-"+sizeName+"code-"+theme+".png")),"Additional actual Code layout screenshot saves");
                sections->setCurrentIndex(1);settle();
                view->fitInView(view->scene()->itemsBoundingRect().adjusted(-35,-55,35,55),Qt::KeepAspectRatio);settle();
                auto *popover=circuits->findChild<QWidget *>("componentPopover");
                auto *green=circuits->findChild<QToolButton *>("ledColor_31b968");
                check(cards->isVisible()&&cards->viewport()->width()>=240,"Compact component catalog retains room for two thumbnail columns");
                check(popover&&popover->isVisible()&&view->viewport()->rect().contains(popover->geometry()),"Component palette popover fits inside the full or compact canvas");
                check(green&&green->isVisible(),"Inline LED colour palette remains visible in both full and compact layouts");
                QGraphicsItem *ledItem=nullptr;
                for(auto *item:view->scene()->items())if(item->data(0).toString()=="circuitPart"&&item->data(1).toString()==diode)ledItem=item;
                const QRect ledRectangle=ledItem?view->mapFromScene(ledItem->mapToScene(ledItem->shape()).boundingRect()).boundingRect():QRect();
                check(ledItem&&!popover->geometry().intersects(ledRectangle),"Parameter popover keeps the selected component visible in full and compact layouts");
                layouts.append(QJsonObject{{"requestedWidth",requested.width()},{"requestedHeight",requested.height()},
                    {"actualWidth",window.width()},{"actualHeight",window.height()},{"theme",theme},
                    {"codePageWidth",codePage->width()},{"editorWidth",captureEditor->width()},
                    {"catalogWidth",cards->viewport()->width()},{"canvasWidth",view->viewport()->width()},
                    {"canvasHeight",view->viewport()->height()},{"popoverWidth",popover->width()},{"popoverHeight",popover->height()},
                    {"popoverOverlapsSelectedPart",popover->geometry().intersects(ledRectangle)},{"buildActions",controls}});
                check(window.grab().save(QDir(shots).filePath("arduino-application-"+sizeName+"palette-"+theme+".png")),"Additional actual Assembly/palette layout screenshot saves");
            }
            QSaveFile layoutProof(QDir(shots).filePath("arduino-layout-proof.json"));
            const auto bytes=QJsonDocument(QJsonObject{{"layouts",layouts},{"testOnlyCapture",true}}).toJson(QJsonDocument::Indented);
            check(layoutProof.open(QIODevice::WriteOnly)&&layoutProof.write(bytes)==bytes.size()&&layoutProof.commit(),"Actual requested/achieved window dimensions are saved atomically");
            check(window.m_world->scene()==originalRobotScene,"Additional circuit layout captures preserve the existing robot field");
        }
        // Recover historical saves selected from the general Open dialog, then
        // exercise the existing MainWindow Save As route with a real dialog.
        studio::arduino::CircuitDocument recover;
        recover.sources["sketch.ino"]="// recovery keeps the complete source buffer\nvoid setup() {}\nvoid loop() {}\n";
        const auto extensionless=temp.filePath("TestArduino1");
        check(recover.save(extensionless,&error),"Historical extensionless test project writes");
        studio::MainWindow recoveryWindow;recoveryWindow.show();settle();
        const auto recoveryRobot=recoveryWindow.m_world->scene();
        recoveryWindow.openProject(extensionless);settle();
        auto *recoveryCircuits=recoveryWindow.m_arduino;
        check(recoveryCircuits&&recoveryWindow.m_stack->currentWidget()==recoveryCircuits&&
              recoveryCircuits->document().toJson()==recover.toJson()&&
              QSettings().value("projects/recent").toStringList().value(0)==extensionless,
              "General Open restores historical extensionless Arduino projects and records them in history");
        check(recoveryWindow.m_world->scene()==recoveryRobot,
              "Extensionless recovery does not replace the robot workspace");
        const auto copyPath=temp.filePath("Arduino copy.rmcircuit");
        bool dialogAnswered=false;
        QTimer filePicker;filePicker.setInterval(20);
        QObject::connect(&filePicker,&QTimer::timeout,&recoveryWindow,[&]{
            auto *dialog=qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if(!dialog||!dialog->isVisible())return;
            dialogAnswered=true;filePicker.stop();dialog->setDirectory(temp.path());
            QPointer<QFileDialog> safe(dialog);
            QTimer::singleShot(100,dialog,[safe,copyPath]{
                if(!safe)return;
                auto *name=safe->findChild<QLineEdit *>("fileNameEdit");
                if(!name){safe->reject();return;}
                // Type into the real field after the asynchronous directory
                // model has settled; selectFile alone can restore the old name.
                name->setFocus();name->selectAll();QTest::keyClicks(name,QStringLiteral("Arduino copy"));
                const auto selected=safe->selectedFiles().value(0);
                if(selected!=copyPath&&selected!=copyPath.left(copyPath.size()-10)){safe->reject();return;}
                QMetaObject::invokeMethod(safe,"accept",Qt::DirectConnection);
            });
        });
        auto *recoveryEditor=recoveryCircuits->findChild<studio::CodeEditor *>();
        recoveryWindow.activateWindow();recoveryWindow.raise();QApplication::setActiveWindow(&recoveryWindow);
        check(recoveryEditor,"Recovered Arduino program retains its editor");recoveryEditor->setFocus();settle();
        auto *saveBinding=recoveryWindow.findChild<QAction *>("mainSaveAsAction");
        std::cerr<<"Save binding: "<<(saveBinding?qPrintable(saveBinding->shortcut().toString()):"missing")
                 <<" enabled="<<(saveBinding&&saveBinding->isEnabled())<<" visible="<<(saveBinding&&saveBinding->isVisible())
                 <<" active="<<(QApplication::activeWindow()==&recoveryWindow)<<" focused="<<(QApplication::focusWidget()==recoveryEditor)
                 <<" editorVisible="<<recoveryEditor->isVisible()<<'\n';
        filePicker.start();QTest::keyClick(recoveryEditor,Qt::Key_S,Qt::ControlModifier|Qt::ShiftModifier);settle();filePicker.stop();
        if(!dialogAnswered||recoveryCircuits->projectPath()!=copyPath)
            std::cerr<<"Save As observation: dialog="<<dialogAnswered<<" path="<<qPrintable(recoveryCircuits->projectPath())<<" expected="<<qPrintable(copyPath)<<'\n';
        check(dialogAnswered&&recoveryCircuits->projectPath()==copyPath&&QFileInfo::exists(copyPath),
              "Ctrl Shift S opens the Arduino Save As dialog and appends rmcircuit automatically");
        studio::arduino::CircuitDocument recoveredCopy;
        check(studio::arduino::CircuitDocument::load(copyPath,&recoveredCopy,&error)&&
              recoveredCopy.toJson()==recover.toJson()&&QFileInfo::exists(extensionless),
              "Save As preserves source and circuit while retaining the original extensionless file");
        if(recoveryCircuits->toolchain()->available()){
            studio::arduino::CircuitDocument blink;
            blink.physicalContactsEnabled=false;
            blink.sources["sketch.ino"]="void setup(){pinMode(13,OUTPUT);}\nvoid loop(){digitalWrite(13,HIGH);delay(200);digitalWrite(13,LOW);delay(200);}\n";
            check(recoveryCircuits->setDocument(blink,&error),"Actual GUI timing fixture loads its real Blink source");
            const auto uno=recoveryCircuits->addComponent("arduino-uno",{-300,80});
            const auto breadboard=recoveryCircuits->addComponent("breadboard-mini",{40,-160});
            const auto led=recoveryCircuits->addComponent("led",{110,-100});
            const auto limit=recoveryCircuits->addComponent("resistor",{110,-40});
            auto circuit=recoveryCircuits->document();circuit.component(limit)->parameters["resistance"]=220;
            check(recoveryCircuits->setDocument(circuit,&error),"GUI Blink uses a safe physical current limiter");
            check(recoveryCircuits->connectPins({uno,"D13"},{breadboard,"A1"})&&
                  recoveryCircuits->connectPins({breadboard,"E1"},{limit,"a"})&&
                  recoveryCircuits->connectPins({limit,"b"},{led,"p"})&&
                  recoveryCircuits->connectPins({led,"n"},{uno,"GND"}),
                  "GUI timing passes through the actual Uno, breadboard, resistor and LED network");
            auto *guiTabs=recoveryCircuits->findChild<QTabWidget *>("arduinoSectionTabs");
            auto *guiView=recoveryCircuits->findChild<QGraphicsView *>("circuitView");
            guiTabs->setCurrentIndex(1);guiView->scene()->clearSelection();
            QGraphicsItem *ledItem = nullptr;
            for (auto *item : guiView->scene()->items()) {
                if (item->data(0).toString() == "circuitPart" && item->data(1).toString() == led) {
                    ledItem = item;
                    item->setSelected(true);
                    break;
                }
            }
            check(ledItem, "Blink uses the external LED item in the circuit scene");
            guiView->fitInView(guiView->scene()->itemsBoundingRect().adjusted(-20,-30,20,30),Qt::KeepAspectRatio);settle();
            auto *current=recoveryCircuits->findChild<QLabel *>("componentCurrentReading");
            check(current&&current->isVisible(),"GUI timing samples the visible computed LED current readout");
            const auto ledBounds = studio::arduino::ComponentAppearance::bounds("led");
            const auto lens = ledItem->mapToScene(QPointF(ledBounds.center().x(),
                                                          ledBounds.top() + ledBounds.height() * .34));
            const auto lensBrightness = [&] {
                QImage image(32, 32, QImage::Format_ARGB32_Premultiplied);
                image.fill(guiView->palette().base().color());
                QPainter painter(&image);
                painter.setRenderHint(QPainter::Antialiasing);
                guiView->scene()->render(&painter, QRectF(0, 0, 32, 32),
                                         QRectF(lens - QPointF(4, 4), QSizeF(8, 8)));
                painter.end();
                return qGray(image.pixel(16, 16));
            };
            QEventLoop modelLoop;QTimer modelDeadline,sample,launch;QElapsedTimer realClock;
            modelDeadline.setSingleShot(true);sample.setInterval(5);launch.setInterval(10);
            bool timedOut=false,compileFailed=false,launched=false,sawFirst=false,lastOn=false;
            QVector<qint64> edges;
            QVector<int> litSamples, darkSamples;
            QObject::connect(&modelDeadline,&QTimer::timeout,&modelLoop,[&]{timedOut=true;modelLoop.quit();});
            QObject::connect(&launch,&QTimer::timeout,&modelLoop,[&]{
                if(recoveryCircuits->toolchain()->initializing()||recoveryCircuits->toolchain()->busy())return;
                launch.stop();launched=true;realClock.start();recoveryCircuits->findChild<QAction *>("circuitSimulate")->trigger();
            });
            const auto compiled=QObject::connect(recoveryCircuits->toolchain(),&studio::arduino::ArduinoToolchain::completed,&modelLoop,
                [&](const QString &operation,bool success,const QJsonObject &){if(operation=="compile"&&!success){compileFailed=true;modelLoop.quit();}});
            QObject::connect(&sample,&QTimer::timeout,&modelLoop,[&]{
                if(!launched)return;
                const QString text=current->text();
                const double numeric=text.section(' ',0,0).replace(',','.').toDouble();
                const bool on=text.contains(QStringLiteral("мА"))&&numeric>1;
                if (!sawFirst && !on) return;
                if (!sawFirst || on != lastOn) {
                    sawFirst = true;
                    lastOn = on;
                    edges.append(realClock.elapsed());
                    if (edges.size() >= 7) modelLoop.quit();
                } else if (litSamples.size() + darkSamples.size() < edges.size() &&
                           realClock.elapsed() - edges.last() >= 100) {
                    // The lens integrates current over 20 ms. Sample the middle
                    // of each 200 ms interval, after the visual response settles.
                    (on ? litSamples : darkSamples).append(lensBrightness());
                }
            });
            launch.start();sample.start();modelDeadline.start(45000);modelLoop.exec();
            launch.stop();sample.stop();modelDeadline.stop();QObject::disconnect(compiled);
            recoveryCircuits->findChild<QAction *>("circuitStop")->trigger();settle();
            check(!timedOut&&!compileFailed&&edges.size()==7,
                  "Real compiled firmware produces six alternating LED intervals through the full GUI");
            check(litSamples.size() == 3 && darkSamples.size() == 3 &&
                      *std::min_element(litSamples.cbegin(), litSamples.cend()) >=
                          *std::max_element(darkSamples.cbegin(), darkSamples.cend()) + 25,
                  "The rendered LED lens brightens when the compiled Blink sketch drives the pin");
            QJsonArray intervals;double largestError=0;
            for(int i=1;i<edges.size();++i){const auto interval=edges[i]-edges[i-1];intervals.append(interval);largestError=std::max(largestError,std::abs(double(interval)-200));}
            check(largestError<=50,"Full GUI LED cadence matches delay200 within 50ms including paint and readout sampling");
            const auto timingPath=qEnvironmentVariable("ROBOMOST_GUI_REALTIME_PROOF");
            if(!timingPath.isEmpty()){
                QSaveFile proof(timingPath);const auto bytes=QJsonDocument(QJsonObject{{"status","passed"},{"firmwareDelayMs",200},{"observedIntervalsMs",intervals},{"largestErrorMs",largestError},{"toleranceMs",50},{"measurement","Visible computed LED current in actual MainWindow while compiled AVR firmware runs"},{"nativeWindowsExecution",false}}).toJson(QJsonDocument::Indented);
                check(proof.open(QIODevice::WriteOnly)&&proof.write(bytes)==bytes.size()&&proof.commit(),"Full GUI walltime measurement is saved");
            }
            check(recoveryWindow.m_world->scene()==recoveryRobot,"Actual virtual Arduino execution preserves the hidden robot world");
        }
        std::cout<<checks<<" Arduino application integration checks passed\n";return 0;
    }catch(const std::exception &e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
