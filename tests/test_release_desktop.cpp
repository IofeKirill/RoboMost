#include <QtWidgets>
#include <QtNetwork>
#include <iostream>
#define private public
#include "app/MainWindow.h"
#include "app/Simulation3DPage.h"
#undef private
#include "app/Localization.h"
#include "arduino/CircuitWorkspace.h"
#include "ui/CommandBrowser.h"
#include "app/ProgramPortNames.h"
#include "app/ProgramDevices.h"
#include "ui/CommandFavorites.h"
#include "editor/CodeEditor.h"
#include "sim/World.h"
using namespace studio;
#define CHECK_ITEM(cond) do { if (!(cond)) { qFatal("Assertion failed at %d: %s",__LINE__,#cond); } } while (false)
static void tick(){QApplication::processEvents(QEventLoop::AllEvents, 25);}
int main(int argc, char **argv) {
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc,argv);
    app.setOrganizationName("RoboMostTests");
    app.setApplicationName("ReleaseDesktop");
    app.setApplicationVersion("1.0.0");
    QTemporaryDir tmp;
    CHECK_ITEM(tmp.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
    qputenv("XDG_DATA_HOME", tmp.path().toUtf8());
    const QString lang = argc > 1 ? argv[1] : "ru";
    QSettings().setValue("ui/language",lang);
    QSettings().setValue("onboarding/enabled",false);
    Localization::install(app);
    CHECK_ITEM(Localization::language()==lang);
    for (bool light : {false,true}) {
        QSettings().setValue("ui/theme", light ? "light":"dark");
        MainWindow w;
        w.show(); w.resize(1350,810);tick();
#if defined(Q_OS_WIN) || defined(ROBOMOST_BUILD_UPDATE_TESTS)
        auto *action=w.findChild<QAction*>("checkVersionAction");
        CHECK_ITEM(action && action->text()==Localization::text("Проверить версию"));
        auto *updates=w.findChild<QPushButton*>("homeCheckUpdates");
        CHECK_ITEM(updates && updates->text()==Localization::text("Проверить обновления"));
        CHECK_ITEM(w.findChildren<QAction*>("checkVersionAction").size()==1);
        bool inMenu=false;
        for (auto *menu:w.findChildren<QMenu*>()) inMenu |= menu->actions().contains(action);
        CHECK_ITEM(inMenu);
        // Observe the real signal path without contacting the live update server.
        QObject::disconnect(action, &QAction::triggered, &w, nullptr);
        int checks=0;
        QObject::connect(action, &QAction::triggered, &w, [&]{++checks;});
        for (int width : {560, 900, 1350}) {
            w.resize(width,810);tick();tick();
            const auto shots=qEnvironmentVariable("STUDIO_TEST_SCREENSHOTS");
            if(!shots.isEmpty() && lang=="ru") {
                QDir().mkpath(shots);
                w.grab().save(QDir(shots).filePath(QString("home-%1-%2.png").arg(width).arg(light?"light":"dark")));
            }
            QList<QRect> occupied;
            for (const auto *name : {"homeRoboMostOverview","homeChangelog","homeCheckUpdates","homeSettings","homeTheme"}) {
                auto *button=w.findChild<QPushButton*>(name);
                CHECK_ITEM(button && button->isVisible());
                const QRect area(button->mapTo(&w,QPoint()),button->size());
                CHECK_ITEM(w.rect().contains(area) && area.width()>=button->minimumSizeHint().width());
                for(const auto &prior:occupied) CHECK_ITEM(!prior.intersects(area));
                occupied.append(area);
            }
        }
        CHECK_ITEM(checks==0);
        updates->click();CHECK_ITEM(checks==1);
        action->setEnabled(false);CHECK_ITEM(!updates->isEnabled());
        updates->click();CHECK_ITEM(checks==1);
        action->setEnabled(true);CHECK_ITEM(updates->isEnabled());
#endif
        CHECK_ITEM(!w.m_timer.isActive());
        w.setPlanarRunning(true);
        CHECK_ITEM(w.m_timer.isActive() && w.m_running);
        w.setPlanarRunning(false);
        CHECK_ITEM(!w.m_timer.isActive() && !w.m_running);
        w.setPlanarRunning(true);
        w.stop();
        CHECK_ITEM(!w.m_timer.isActive() && !w.m_running);
        const auto capture = [&](QWidget *widget, const QString &label) {
            const auto directory=qEnvironmentVariable("STUDIO_TEST_SCREENSHOTS");
            if (directory.isEmpty()) return;
            QDir().mkpath(directory);
            CHECK_ITEM(widget->grab().save(QDir(directory).filePath(label+"-"+lang+(light?"-light.png":"-dark.png"))));
        };
        const auto checkShortcutHelp = [&](const char *id) {
            auto *open=w.findChild<QAction*>(id);
            CHECK_ITEM(open && open->isEnabled() && open->text()==Localization::text("Горячие клавиши"));
            open->trigger();tick();
            auto *d=w.findChild<QDialog*>("keyboardShortcutsDialog");
            CHECK_ITEM(d && d->isVisible() && !d->isModal());
            auto *t=d->findChild<QTableWidget*>("shortcutTable");
            auto *search=d->findChild<QLineEdit*>("shortcutSearch");
            CHECK_ITEM(t && search && t->rowCount()==59);
            const auto count=[&] {
                int n=0;
                for(int i=0;i<t->rowCount();++i) if(t->item(i,1) && !t->isRowHidden(i)) ++n;
                return n;
            };
            CHECK_ITEM(count()==52);
            capture(d,"keys");
            search->setText("f5");CHECK_ITEM(count()==4);
            search->setText("ctrl+f5");CHECK_ITEM(count()==1);
            search->setText("Ctrl + F5");CHECK_ITEM(count()==1);
            search->setText("missing?!");CHECK_ITEM(count()==0 && t->isHidden());
            search->setText(Localization::text("Встроенные презентации"));CHECK_ITEM(count()==4);
            search->clear();CHECK_ITEM(count()==52);
            open->trigger();tick();CHECK_ITEM(w.findChildren<QDialog*>("keyboardShortcutsDialog").size()==1);
            d->close();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);tick();
        };
        checkShortcutHelp("keyboardShortcutsAction");
        const auto pickBoard = [&](int index, bool accept) {
            const QStringList boards{"UNO","NANO","MEGA"};
            auto *card=w.findChild<QPushButton*>("homeArduinoCircuits");
            CHECK_ITEM(card && card->isVisible());
            QTimer::singleShot(0, [&] {
                auto *dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                CHECK_ITEM(dialog && dialog->windowTitle()==Localization::text("Создать проект")+" · Arduino");
                auto *list=dialog->findChild<QComboBox*>("projectController");
                CHECK_ITEM(list && list->isVisible() && list->count()==3);
                for (auto *other:dialog->findChildren<QComboBox*>())
                    CHECK_ITEM(other==list || !other->isVisible());
                for (int i=0;i<3;++i) CHECK_ITEM(list->itemData(i)==boards[i]);
                list->setCurrentIndex(index);
                if (!accept) capture(dialog, "arduino");
                auto *box=dialog->findChild<QDialogButtonBox*>();
                CHECK_ITEM(box && box->button(QDialogButtonBox::Ok)->isEnabled());
#ifdef Q_OS_WIN
                CHECK_ITEM(dialog->windowFlags().testFlag(Qt::WindowContextHelpButtonHint));
#else
                auto *help=dialog->findChild<QPushButton*>("projectPresentationButton");
                CHECK_ITEM(help && help->isVisible() && help->toolTip()==Localization::text("Презентация Arduino"));
                if (!accept) {
                    help->click();tick();
                    auto *viewer=dialog->findChild<QDialog*>("presentationViewer");
                    CHECK_ITEM(viewer && viewer->isVisible() && viewer->property("deck")=="arduino");
                    viewer->reject();tick();
                    CHECK_ITEM(list->currentIndex()==index);
                }
#endif
                box->button(accept ? QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
            });
            card->click();tick();
            if (accept) {
                CHECK_ITEM(w.m_arduino && w.m_stack->currentWidget()==w.m_arduino);
                CHECK_ITEM(w.m_arduino->document().boardId==boards[index].toLower());
                CHECK_ITEM(!w.m_arduino->isModified());
                if (index==1) checkShortcutHelp("arduinoKeyboardShortcutsAction");
                w.m_arduino->closeRequested();tick();
            }
            CHECK_ITEM(w.m_stack->currentIndex()==0);
        };
        pickBoard(1,false);
        for (int i=0;i<3;++i) pickBoard(i,true);
        const auto choose = [&](int selected, bool accept) {
            QTimer::singleShot(0, [&] {
                auto *d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                CHECK_ITEM(d && d->objectName()=="waterProjectDialog");
                auto *list=d->findChild<QComboBox*>("waterProjectRobot");
                CHECK_ITEM(list && list->count()==3);
                CHECK_ITEM(list->itemData(0)=="aqua-ev3" && list->itemData(1)=="aqua-zmrobo" && list->itemData(2)=="aqua-uno");
                CHECK_ITEM(list->itemText(1)==Localization::text("Лодка ZMROBO E6"));
                auto *box=d->findChild<QDialogButtonBox*>();
                CHECK_ITEM(box);
#ifndef Q_OS_WIN
                CHECK_ITEM(d->findChild<QPushButton*>("projectPresentationButton"));
#endif
                list->setCurrentIndex(selected);
                box->button(accept ? QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
            });
            w.chooseWaterRobot();
        };
        auto *sim=w.m_simulation3D;
        const auto old=sim->m_projectState;
        choose(1,false);
        CHECK_ITEM(!w.waterWorkspaceActive() && old==sim->m_projectState);
        for (int i=0;i<3;++i) {
            const QString profile=QStringList{"aqua-ev3","aqua-zmrobo","aqua-uno"}[i];
            const QString controller=QStringList{"EV3","E6","UNO"}[i];
            QJsonObject land{{"id","land-1"}};
            sim->m_projectState=QJsonObject{{"options",QJsonObject{{"participants",QJsonArray{land}}}}};
            choose(i,true);
            CHECK_ITEM(w.waterWorkspaceActive() && sim->waterProfile()==profile);
            const auto o=sim->m_projectState.value("options").toObject();
            CHECK_ITEM(o.value("participants").toArray().first().toObject()==land);
            const auto list=o.value("aqua").toObject().value("slots").toArray();
            CHECK_ITEM(list.size()==1 && list.first().toObject()["options"].toObject()["controller"]==controller);
            w.m_stack->setCurrentIndex(0);
            const auto snapshot=sim->m_projectState;
            choose(i,true);
            CHECK_ITEM(sim->m_projectState==snapshot);
            w.m_stack->setCurrentIndex(0);
        }
        sim->m_projectState={};
        for(const auto &board : QStringList{"E6","E7","M6"}) for(const auto &language : QStringList{"c","cpp"}) {
            w.createProjectDraft(board,language);tick();
            {
                auto *code=w.editor();
                const auto saved=code->source();
                const auto head="// <RoboMost:"+board+" ports>\n#define LEFT_MOTOR 1 // M1\n#define RIGHT_MOTOR 3 // M3\n// </RoboMost:"+board+" ports>\n";
                QString text=head+"// note\nvoid task1(void) { SetMotor(1,30); }\n";
                QJsonObject cfg{{"controller",board},{"leftPort","A"},{"rightPort","C"},{"reverseRight",false},{"sensors",QJsonArray{}}};
                auto record=QString("// RoboMost devices: ")+QString::fromUtf8(QJsonDocument(cfg).toJson(QJsonDocument::Compact))+"\n";
                const auto update=ProgramPortNames::prepareDevices(code,cfg,{},false);
                CHECK_ITEM(update.error.isEmpty()&&!update.text.contains("RoboMost devices:"));
                ProgramPortNames::apply(code,update,{},cfg);
                CHECK_ITEM(!code->toPlainText().contains("RoboMost devices:")&&ProgramDevices::readText(code->source())==cfg);
                code->setSource(text+record+record);
                CHECK_ITEM(code->toPlainText()==text&&code->source().count("// RoboMost devices:")==1);
                const auto file=tmp.filePath(board+"."+language);
                QFile f(file);
                CHECK_ITEM(f.open(QIODevice::WriteOnly));
                const auto payload=code->source().toUtf8();
                CHECK_ITEM(f.write(payload)==payload.size());f.close();
                CHECK_ITEM(f.open(QIODevice::ReadOnly)); code->setSource(QString::fromUtf8(f.readAll()));
                CHECK_ITEM(code->toPlainText()==text&&ProgramDevices::readText(code->source())==cfg);
                auto example=text+"/*\n"+record+"*/\n// RoboMost devices: example\n";
                if(language=="cpp")example+="auto msg = R\"test(\n"+record+")test\";\n";
                code->setSource(example+record);
                CHECK_ITEM(code->toPlainText()==example&&ProgramDevices::readText(code->source())==cfg);
                code->setSource(saved);code->document()->setModified(false);w.m_dirty=false;
            }
            CHECK_ITEM(w.activeLanguage()==language && w.activePlatform()=="zmrobo");
            auto *tree=w.m_commands;
            for (bool full:{false,true,false,true}) {
                w.m_commandScope->setChecked(full);
                w.refreshPlatformCommands();
                QStringList cats, motors;
                QSet<QString> ids;
                for (int t=0;t<tree->topLevelItemCount();t++) {
                    const auto *cat=tree->topLevelItem(t);
                    const auto path=cat->data(0,CommandBrowser::CategoryPathRole).toString();
                    if(!cat->isHidden() && !path.isEmpty()) cats.append(path);
                }
                bool motor=false, wait=false;
                for (QTreeWidgetItemIterator it(tree);*it;++it) {
                    const auto *row=*it;
                    const auto id=row->data(0,Qt::UserRole).toString();
                    if(!id.startsWith("zm:e6c.") || row->isHidden())continue;
                    CHECK_ITEM(!ids.contains(id));
                    ids.insert(id);
                    const auto cmd=row->data(0,Qt::UserRole+2).toJsonObject();
                    CHECK_ITEM(!row->text(0).contains(QRegularExpression("\\b(void|int|char|float|u?int[0-9]+_t)\\b")));
                    if(id=="zm:e6c.SetMotor"){
                        motor=true;
                        CHECK_ITEM(row->text(0)=="SetMotor(which, speed)");
                        CHECK_ITEM(cmd["signature"].toString().startsWith("void SetMotor("));
                        CHECK_ITEM(cmd["snippet"].toString().startsWith("SetMotor("));
                    }
                    if(id=="zm:e6c.SetWaitForTime") wait=true;
                    if(row->parent()->data(0,CommandBrowser::CategoryPathRole)=="Моторы") motors.append(id.mid(7));
                }
                qInfo()<<lang<<light<<board<<language<<full<<ids.size()<<cats<<motors.mid(0,4);
                if (board=="E6" && full) {
                    const QStringList expected{"Контроллер","Моторы","Датчики","Экран","Сервоприводы",
                        "Bluetooth","Звуки","Матричный экран","Исполнительные устройства",
                        "Радиосвязь","IoT","Колёсная база"};
                    CHECK_ITEM(cats.mid(0,expected.size())==expected);
                }
                CHECK_ITEM(motor && wait && cats.mid(0,3)==QStringList({"Контроллер","Моторы","Датчики"}));
                if(full)CHECK_ITEM(motors.mid(0,4)==QStringList({"SetMotor","SetMotorStop","SetMotorCode","GetMotorCode"}));
            }
            const QString motorId="zm:e6c.SetMotor";
            auto *favorites=w.m_favorites;
            favorites->setFavorite(motorId,true);
            favorites->refresh();
            QTreeWidgetItem *copy=nullptr;
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if ((*it)->data(0,CommandFavorites::CopyRole).toBool() &&
                    (*it)->data(0,Qt::UserRole).toString()==motorId) copy=*it;
            }
            CHECK_ITEM(copy && copy->text(0)=="SetMotor(which, speed)");
            auto *editor=w.editor();
            const auto before=editor->source();
            editor->moveCursor(QTextCursor::End);
            tree->itemClicked(copy,0);
            CHECK_ITEM(editor->source().mid(before.size()).contains("SetMotor("));
            editor->undo();
            CHECK_ITEM(editor->source()==before);
            editor->document()->setModified(false);
            w.m_dirty=false; // The sample text has been restored exactly.
            favorites->setFavorite(motorId,false);
            favorites->refresh();
        }
        w.m_workspace->setCurrentIndex(1);w.updateMonitor();tick();
        CHECK_ITEM(w.m_readings->rowCount()>0);
        auto *cell=w.m_readings->item(0,0);w.updateMonitor();CHECK_ITEM(cell==w.m_readings->item(0,0));
        w.clearField();CHECK_ITEM(!w.m_world->scene()["fieldLocked"].toBool());
    }
    qInfo()<<lang<<"desktop checks OK";
}
