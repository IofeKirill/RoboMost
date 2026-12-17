#include "RoboFormaWorkspace.h"
#include "RoboFormaPage.h"
#include "RoboFormaStore.h"
#include "MainWindow.h"
#include "InstalledComponents.h"
#include "Localization.h"
#include "Simulation3DPage.h"
#include "UserPaths.h"
#include "../ui/Theme.h"
#include <QtWidgets>

namespace studio {
namespace RF = RoboFormaStore;
using Localization::text;
namespace {
QString libraryPath() { return RF::library()+"/Robots"; }
QString title() { return text("Конструктор роботов"); }
QString fileFilter() { return text("Сборка робота") + " (*.rforma)"; }
QString safeName(const QString &source) {
    auto name=UserPaths::safeFileName(source).left(90);
    if(name.isEmpty() || name=="." || name=="..") name="RoboForma";
    return name;
}
}
RoboFormaWorkspace::RoboFormaWorkspace(QWidget *parent) : QWidget(parent) {
    setObjectName("robotDesigner");
    auto *layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(0);
    bar=new QWidget(this);
    layout->addWidget(bar);
    auto *row=new QHBoxLayout(bar);
    row->setContentsMargins(8,5,8,5);
    auto button=[&](const char *name,const auto &fn) {
        auto *b=new QPushButton(text(name),bar);
        b->setCursor(Qt::PointingHandCursor);
        connect(b,&QPushButton::clicked,this,fn);
        row->addWidget(b);
        return b;
    };
    button("Назад",[this]{
        if(waiting || inCall || (started && !failed && !confirmReplace()))return;
        emit leave();
    })->setObjectName("formaBack");
    button("Мои роботы",[this]{pick(true);});
    button("Открыть…",[this]{pick(false);});
    button("Сохранить",[this]{save();});
    button("Сохранить как…",[this]{save(true);});
    label=new QLabel(title());
    label->setTextFormat(Qt::PlainText);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    row->addWidget(label,1);
    use=button("На полигон 3D",[this]{submit();});
    use->setObjectName("formaApply");
    page=new RoboFormaPage(this);
    layout->addWidget(page,1);
    connect(page,&RoboFormaPage::ready,this,[this]{
        started=true;
        if(isVisible())selectDocument();
    },Qt::QueuedConnection);
    connect(page,&RoboFormaPage::failed,this,[this](const QString &code){
        failed=true;
        if(isVisible())QTimer::singleShot(0,this,[this,code]{problem(code);});
    });
    connect(page,&RoboFormaPage::eventReceived,this,[this](const QString &name,const QJsonObject &m){
        if(name=="rf.replaced"){current.clear();return;}
        QTimer::singleShot(0,this,[this,name,m]{eventFromPage(name,m);});
    });
}
void RoboFormaWorkspace::problem(const QString &reason) {
    auto msg=reason;
    if(msg=="EMPTY")msg=text("Добавь детали в сборку.");
    else if(msg=="STALE"||msg=="EDITING"||msg=="DIALOG_OPEN")msg=text("Заверши текущую операцию и повтори попытку.");
    else if(msg.endsWith("_LIMIT"))msg=text("Слишком большая модель.");
    else if(msg=="TIMEOUT")msg=text("Конструктор не ответил вовремя.");
    QMessageBox box(QMessageBox::Warning,title(),msg,QMessageBox::Ok,this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
}
bool RoboFormaWorkspace::call(const QString &op,QJsonObject payload,QJsonObject *result) {
    if(inCall || failed || !started || !page->idle())return false;
    QScopedValueRollback<bool> busy(inCall,true);
    QEventLoop loop;
    QJsonObject reply;
    int id=0;
    connect(page,&RoboFormaPage::reply,&loop,[&](int request,const QJsonObject &m){
        if(request==id){reply=m;loop.quit();}
    });
    connect(page,&RoboFormaPage::failed,&loop,&QEventLoop::quit);
    id=page->request(op,payload);
    if(!id){problem("MESSAGE_LIMIT");return false;}
    if(reply.isEmpty()&&!failed)loop.exec(QEventLoop::ExcludeUserInputEvents);
    if(failed)return false;
    if(!reply["ok"].toBool()){
        problem(reply["detail"].toString().isEmpty()?reply["code"].toString():reply["detail"].toString());
        return false;
    }
    if(result)*result=reply["result"].toObject();
    return true;
}
void RoboFormaWorkspace::open(const QJsonObject &intent,const QString &path,const QString &project) {
    context=intent;
    context["file"]=path;
    projectDir=project;
    label->setText(title());
    using namespace InstalledComponents;
    const bool enabled=available(Component::Simulation3D);
    use->setEnabled(enabled);
    use->setToolTip(enabled?QString():unavailableReason(Component::Simulation3D));
    use->setText(text(intent.contains("target")?"Обновить робота в 3D":"На полигон 3D"));
    if(started)selectDocument();
    else page->start();
}
bool RoboFormaWorkspace::selectDocument() {
    if(!call("settings",{{"language",Localization::language()},{"light",Theme::isLight()},{"blue",Theme::isBlue()}}))return false;
    auto path=context.take("file").toString();
    const auto key=context.value("sourceKey").toString(), target=context.value("target").toString();
    if(RF::validId(key))path=RF::revision(key);
    else if(!target.isEmpty() && !projectDir.isEmpty() && QRegularExpression("^robot-[1-8]$").match(target).hasMatch()) {
        const auto relative="assets/roboforma/"+target+".rforma";
        if (RF::safe(QDir(projectDir),relative) && QFileInfo::exists(QDir(projectDir).filePath(relative)))
            path=QDir(projectDir).filePath(relative);
    }
    if(!target.isEmpty() && !QFileInfo(path).isFile()){
        if(!pick(false))emit leave();
        return false;
    }
    if(context.value("library").toBool()){
        if(!pick(true))emit leave();
        return true;
    }
    if(!load(path,true)){ emit leave();return false; }
    return true;
}
bool RoboFormaWorkspace::load(const QString &path,bool reset) {
    QJsonObject args{{"discard",true},{"controller",context.value("controller").toString()}};
    if(path.isEmpty()) args["source"]=QJsonValue::Null;
    else {
        const auto bytes=RF::read(path);
        if(!RF::valid(bytes)){problem(text("Не удалось открыть сборку."));return false;}
        args["source"]=QString::fromUtf8(bytes);
    }
    QJsonObject status;
    if(!call("load",args,&status))return false;
    current.clear();
    if(!path.isEmpty() && QFileInfo(path).absolutePath()==libraryPath()) current=path;
    if(!reset && !context.contains("target"))context.remove("sourceKey");
    label->setText(status.value("title").toString());
    return true;
}
bool RoboFormaWorkspace::pick(bool local) {
    if(!started||inCall||waiting)return false;
    QString path;
    if(local){
        const QDir dir(libraryPath());
        auto names=dir.entryList({"*.rforma"},QDir::Files|QDir::NoSymLinks,QDir::Time);
        if(names.isEmpty()){QMessageBox::information(this,title(),text("В библиотеке пока нет роботов."));return false;}
        QStringList labels;
        for(const auto &file:names)labels.append(QFileInfo(file).completeBaseName());
        bool ok=false;
        const auto chosen=QInputDialog::getItem(this,text("Мои роботы"),text("Сборка робота"),labels,0,false,&ok);
        if(!ok||!labels.contains(chosen))return false;
        path=dir.filePath(names.at(labels.indexOf(chosen)));
    }else{
        path=QFileDialog::getOpenFileName(this,title(),UserPaths::openDirectory(),fileFilter());
        if(path.isEmpty())return false;
        UserPaths::rememberOpenedFile(path);
    }
    return confirmReplace() && load(path);
}
bool RoboFormaWorkspace::remember(const QString &source) {
    const auto bytes=source.toUtf8();
    if(!RF::valid(bytes))return false;
    const auto object=QJsonDocument::fromJson(bytes).object();
    const auto stem=safeName(object.value("title").toString());
    QString path=current;
    if(path.isEmpty()){
        const QDir dir(libraryPath());
        path=dir.filePath(stem+".rforma");
        for(int i=2;QFileInfo::exists(path)&&RF::read(path)!=bytes;++i)
            path=dir.filePath(stem+QString(" (%1).rforma").arg(i));
    }
    if(!RF::write(path,bytes)){problem(text("Не удалось сохранить сборку."));return false;}
    current=path;
    label->setText(text("Сохранено")+" · "+QFileInfo(path).completeBaseName());
    return true;
}
bool RoboFormaWorkspace::save(bool separate) {
    if(waiting)return false;
    QJsonObject snapshot;
    if(!call("snapshot",{},&snapshot))return false;
    const auto source=snapshot.value("source").toString();
    if(separate){
        const auto name=safeName(QJsonDocument::fromJson(source.toUtf8()).object()["title"].toString());
        auto path=QFileDialog::getSaveFileName(this,title(),QDir(UserPaths::openDirectory()).filePath(name+".rforma"),fileFilter());
        if(path.isEmpty())return false;
        if(!path.endsWith(".rforma",Qt::CaseInsensitive))path+=".rforma";
        if(!RF::write(path,source.toUtf8())){problem(text("Не удалось сохранить сборку."));return false;}
        UserPaths::rememberOpenedFile(path);
        current.clear();
    }
    if(!remember(source))return false;
    return call("ack",{{"revision",snapshot.value("revision")}});
}
bool RoboFormaWorkspace::confirmReplace(){
    if(inCall || waiting || download)return false;
    QJsonObject status;
    if(!call("status",{},&status))return false;
    if(!status.value("dirty").toBool())return true;
    auto choice=QMessageBox::question(this,title(),text("Сохранить изменения сборки?"),
        QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
    return choice==QMessageBox::Discard || (choice==QMessageBox::Save && save());
}
bool RoboFormaWorkspace::confirmClose(){
    if(!started||failed)return true;
    if(inCall||waiting||download)return false;
    QJsonObject s;
    if(!call("status",{},&s))return false;
    if((s["rendering"].toBool()||s["unsavedImages"].toBool()) &&
       QMessageBox::question(this,title(),text("Есть незавершённый рендер или несохранённые изображения. Закрыть программу?"),
           QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
    return !isVisible()||confirmReplace();
}
void RoboFormaWorkspace::submit(){
    if(waiting)return;
    QJsonObject result;
    if(!call("build",{},&result))return;
    if(!RF::checkModel(result)){problem(text("Проверь сборку робота."));return;}
    auto options=result["options"].toObject();
    const auto controller=options["controller"].toString();
    const auto expected=context.value("controller").toString();
    if(!expected.isEmpty() && controller!=expected){problem(text("Для этой программы нужен контроллер %1.").arg(expected));return;}
    if(!InstalledComponents::availableIn3D(controller,false)){
        problem(InstalledComponents::unavailableReason(InstalledComponents::forController(controller)));return;
    }
    QStringList warnings;
    for(const auto &v:result["warnings"].toArray()) warnings<<v.toString();
    const auto old=context.value("previous").toObject();
    if(!old.isEmpty()&&(old["ports"]!=options["ports"]||old["reversed"]!=options["reversed"]||old["devices"]!=options["devices"]))
        warnings<<text("Изменились порты или устройства. Проверь их в программе.");
    if(!warnings.isEmpty()){
        QMessageBox box(QMessageBox::Warning,title(),warnings.join('\n')+"\n\n"+text("Применить сборку?"),
                        QMessageBox::Yes|QMessageBox::Cancel,this);
        box.setTextFormat(Qt::PlainText);box.setDefaultButton(QMessageBox::Cancel);
        if(box.exec()!=QMessageBox::Yes)return;
    }
    const auto source=result["source"].toString();
    const auto key=RF::hash(source.toUtf8());
    if(!RF::remember(key,source.toUtf8())){problem(text("Не удалось сохранить сборку."));return;}
    if(!remember(source)||!call("ack",{{"revision",result.value("revision")}}))return;
    auto studio=options["studio"].toObject();
    studio.remove("glbRef");studio["glb"]=result["glb"];studio["formaId"]=key;
    options["studio"]=studio;
    QJsonObject model{{"options",options}};
    for(const auto &k:{"program","target","sourceKey","bank"})if(context.contains(k))model[k]=context.value(k);
    waiting=true;
    emit apply(model);
}
void RoboFormaWorkspace::applied(bool ok,const QString &error){
    if(!waiting)return;
    waiting=false;
    if(!ok)problem(error.isEmpty()?text("Не удалось поставить робота на поле."):error);
}
void RoboFormaWorkspace::eventFromPage(const QString &name,const QJsonObject &m) {
    if(name.startsWith("rf.file")){
        bool ok=false;
        if(name=="rf.fileStart"&&!download){
            const auto leaf=QFileInfo(m["name"].toString()).fileName();
            const auto ext=QFileInfo(leaf).suffix().toLower();
            const QStringList supported={"zip","png","webp","jpg","jpeg","glb","step","txt","csv","zm3d","robomost","rforma","pdf","json","svg","ldr","io","mpd","stl","obj"};
            remaining=m["size"].toInteger(-1);
            if(supported.contains(ext)&&remaining>=0&&remaining<=1024*1024*1024LL) {
                const auto suggested=QDir(UserPaths::openDirectory()).filePath(safeName(QFileInfo(leaf).completeBaseName())+"."+ext);
                const auto path=QFileDialog::getSaveFileName(this,title(),suggested,"*."+ext);
                if(!path.isEmpty() && path.endsWith("."+ext,Qt::CaseInsensitive)){
                    download=std::make_unique<QSaveFile>(path);
                    chunkIndex=0;
                    ok=download->open(QIODevice::WriteOnly);
                    if(!ok)problem(download->errorString());
                }
            }
        } else if(name=="rf.fileChunk"&&download&&m["index"].toInt(-1)==chunkIndex++){
            const auto bytes=QByteArray::fromBase64(m["data"].toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
            ok=!bytes.isEmpty() && bytes.size()<=524288 && bytes.size()<=remaining && download->write(bytes)==bytes.size();
            if(ok) remaining-=bytes.size();
            else problem(text("Не удалось сохранить файл."));
        } else if(name=="rf.fileEnd"&&download&&!remaining) {
            ok=download->commit();
            if(!ok)problem(download->errorString());
            download.reset();
        }
        if(!ok)download.reset();
        page->fileReply(ok);
        return;
    }
    if(!isVisible()||waiting||inCall)return;
    if(name=="rf.saveRequested")save();
    else if(name=="rf.lastRequested")pick(true);
    else if(name=="rf.changed")label->setText(m["title"].toString()+(m["dirty"].toBool()?" *":""));
}

void MainWindow::openForma(const QJsonObject &intent, const QString &path) {
    using namespace InstalledComponents;
    if(!available(Component::RoboForma)){
        QMessageBox::information(this,title(),unavailableReason(Component::RoboForma));return;
    }
    if(m_forma&&m_forma->isVisible())return;
    if(!m_forma){
        m_forma=new RoboFormaWorkspace(m_stack);
        m_stack->addWidget(m_forma);
        connect(m_forma,&RoboFormaWorkspace::leave,this,[this]{
            const int prior=m_forma->property("previous").toInt();
            m_stack->setCurrentIndex(prior);
        });
        connect(m_forma,&RoboFormaWorkspace::apply,this,[this](const QJsonObject &model){
            m_simulation3D->setWaterOnly(false);
            m_stack->setCurrentIndex(1);
            m_workspace->setCurrentWidget(m_simulation3D);
            m_simulation3D->applyForma(model);
        });
        connect(m_simulation3D,&Simulation3DPage::formaFinished,this,[this](bool ok,const QString &error){
            if(!ok)m_stack->setCurrentWidget(m_forma);
            else {m_dirty=true;updateFileWorkspaceControls();}
            m_forma->applied(ok,error);
        },Qt::QueuedConnection);
    }
    m_forma->setProperty("previous",m_stack->currentIndex());
    m_stack->setCurrentWidget(m_forma);
    m_forma->open(intent,path,m_projectDir);
}
}
