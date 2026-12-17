#pragma once
// Only instantiated by MainWindow on native Unix releases. No startup network access.
#include "Client.h"
#include "../app/Localization.h"
#include "../app/ApplicationPaths.h"
#include <QAction>
#include <QApplication>
#include <QEventLoop>
#include <QJsonDocument>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QLocale>

namespace studio::updates {
namespace unixui {
using Localization::text;
inline QString local(const char *ru,const char *en,const char *be,const char *kk,const char *zh) {
    const auto code=Localization::language();
    return QString::fromUtf8(code=="en"?en:code=="be"?be:code=="kk"?kk:code=="zh-Hans"?zh:ru);
}
inline bool confirm(QWidget *w,const QString &label,const QString &yes={},const QString &no={}) {
    QMessageBox m(QMessageBox::Information,"RoboMost",{},QMessageBox::NoButton,w);
    m.setTextFormat(Qt::PlainText);m.setText(label);
    if(yes.isEmpty()){m.setStandardButtons(QMessageBox::Ok);m.exec();return false;}
    auto *go=m.addButton(yes,QMessageBox::AcceptRole);
    auto *stop=m.addButton(no,QMessageBox::RejectRole);
    m.setEscapeButton(stop);m.setDefaultButton(stop);m.exec();
    return m.clickedButton()==go;
}
inline void check(QWidget *parent) {
    QPointer<QWidget> w(parent);
    QTemporaryDir stage(QDir::tempPath()+"/RoboMostUpdate-XXXXXXXXXXXX");
    const auto dir=QCoreApplication::applicationDirPath();
    const auto current=QCoreApplication::applicationVersion();
#ifdef Q_OS_MACOS
    const auto node=QDir::cleanPath(dir+"/../Helpers/node");
#else
    const auto node=dir+"/bin/node";
#endif
    const auto script=ApplicationPaths::dataDirectory()+"/resources/desktop-update.cjs";
    auto fail=[&](){if(w)confirm(w,text("Не удалось проверить обновления")+"\nhttps://iofe-school.ru/robomost/download");};
    if(!stage.isValid()||!QFileInfo(node).isExecutable()||!QFileInfo(script).isFile()){fail();return;}
    const QStringList args{script,current,stage.path(),QString::number(QCoreApplication::applicationPid()),Localization::language()};
    auto setup=[&](QProcess &child,const QString &op){
        auto env=QProcessEnvironment::systemEnvironment();
        for(const auto *name:{"NODE_OPTIONS","NODE_PATH","NODE_TLS_REJECT_UNAUTHORIZED","NODE_EXTRA_CA_CERTS","NODE_USE_ENV_PROXY","NODE_USE_SYSTEM_CA"})
            env.remove(QString::fromLatin1(name));
        child.setProcessEnvironment(env);
        child.setWorkingDirectory(stage.path());child.setProgram(node);
        child.setArguments(args+QStringList{op});
    };
    bool cancelled=false;
    auto run=[&](const QString &op)->QJsonObject{
        QProcess child;
        setup(child,op);
        QProgressDialog ui(op=="check"?text("Проверяем версию…"):text("Загружаем файлы (%1 из %2)…").arg(1).arg(1),text("Отмена"),0,0,w);
        ui.setWindowTitle("RoboMost");ui.setWindowModality(Qt::ApplicationModal);
        ui.setMinimumDuration(0);ui.setAutoClose(false);ui.setAutoReset(false);
        QEventLoop loop;
        QJsonObject result;
        auto consume=[&](){
            while(child.canReadLine()){
                const auto msg=QJsonDocument::fromJson(child.readLine()).object();
                if(msg.contains("percent")){
                    const auto mb=[&](const char *k){return QLocale().toString(msg.value(k).toDouble()/1048576.0,'f',2);};
                    const int pct=msg.value("percent").toInt();
                    if(msg.contains("total"))
                        ui.setLabelText(text("Загружено %1 из %2 МБ").arg(mb("bytes"),mb("total"))+QStringLiteral("  ·  %1%").arg(pct));
                    ui.setRange(0,100);ui.setValue(pct);
                }else result=msg;
            }
        };
        QObject::connect(&child,&QProcess::readyReadStandardOutput,&loop,consume);
        QObject::connect(&child,&QProcess::finished,&loop,&QEventLoop::quit);
        QObject::connect(&child,&QProcess::errorOccurred,&loop,[&](QProcess::ProcessError e){if(e==QProcess::FailedToStart)loop.quit();});
        QObject::connect(&ui,&QProgressDialog::canceled,&loop,[&](){cancelled=true;child.kill();});
        ui.show();child.start();
        if(child.state()!=QProcess::NotRunning)loop.exec();
        consume();ui.hide();
        if(cancelled || child.exitStatus()!=QProcess::NormalExit || child.exitCode()!=0)return {};
        return result;
    };
    auto info=run("check");
    if(cancelled||!w)return;
    if(info.value("status")=="current"){confirm(w,text("Установлена актуальная версия RoboMost %1.").arg(current));return;}
    if(info.value("status")!="new"){fail();return;}
    const auto question=text("Доступна версия RoboMost %1.").arg(info.value("version").toString())
        +"\n\n"+info.value("notes").toString()+"\n\n"+QString::number(info.value("size").toDouble()/1048576.,'f',1)+" MiB";
    if(!confirm(w,question,text("Обновить"),text("Позже")))return;
    const auto ready=run("download");
    if(cancelled||!w)return;
    if(ready.value("status")!="ready"){
        confirm(w,local("Не удалось подготовить обновление. Проверьте подключение, свободное место и права на папку программы.",
          "Cannot prepare the update. Check your connection, storage and write access to the application folder.",
          "Праверце злучэнне, вольнае месца і правы запісу ў папку праграмы.",
          "Желіні, бос орынды және бағдарлама қалтасына жазу құқығын тексеріңіз.",
          "无法准备更新。请检查网络连接、可用空间和应用目录的写入权限。")+"\nhttps://iofe-school.ru/robomost/download");return;
    }
    if(!confirm(w,text("Сохраните открытые проекты. RoboMost закроется и запустится после обновления."),text("Закрыть и обновить"),text("Отмена")))return;
    QProcess worker;setup(worker,"install");
    for(auto fd:{QProcess::StandardOutput,QProcess::StandardError}){
        if(fd==QProcess::StandardOutput)worker.setStandardOutputFile(QProcess::nullDevice());
        else worker.setStandardErrorFile(QProcess::nullDevice());
    }
    worker.setStandardInputFile(QProcess::nullDevice());
    if(!w||!w->close())return;
    if(!worker.startDetached()){
        if(w)w->show();
        confirm(w,text("Не удалось запустить помощник обновления."));return;
    }
    stage.setAutoRemove(false);QCoreApplication::quit();
}
}
inline QAction *versionAction(QWidget *w){
    if(!QRegularExpression("^[1-9][0-9]*[.][0-9]+[.][0-9]+$").match(QCoreApplication::applicationVersion()).hasMatch())return nullptr;
    if(auto *a=w->findChild<QAction *>("checkVersionAction",Qt::FindDirectChildrenOnly))return a;
    auto *action=new QAction(Localization::text("Проверить версию"),w);
    action->setObjectName("checkVersionAction");
    QObject::connect(action,&QAction::triggered,w,[action,w](){
        QPointer<QAction> safe(action);action->setEnabled(false);unixui::check(w);
        if(safe)safe->setEnabled(true);
    });
    if(qEnvironmentVariableIsSet("ROBOMOST_UNIX_UPDATE_FAILED")){
        qunsetenv("ROBOMOST_UNIX_UPDATE_FAILED");
        QTimer::singleShot(0,w,[w](){unixui::confirm(w,unixui::local("Не удалось установить обновление.","The update could not be installed.","Не ўдалося ўсталяваць абнаўленне.","Жаңарту орнатылмады.","无法安装更新。")+"\nhttps://iofe-school.ru/robomost/download");});
    }
    return action;
}
inline void addVersionAction(QMenu *menu,QWidget *w){if(auto *a=versionAction(w))menu->addAction(a);}
}
