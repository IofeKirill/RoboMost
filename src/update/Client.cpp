#include "Client.h"
#include "Update.h"
#include "Retry.h"
#include "../app/Localization.h"
#include <QMenu>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QStorageInfo>
#include <QProcess>
#include <QTimer>
#include <QEventLoop>
#include <QThread>
#include <QPointer>
#include <atomic>
#include <QProgressBar>
#include <QLocale>

namespace studio::updates {
namespace {
using Localization::text;
void ensure(bool ok){ if (!ok) throw Error("Update unavailable"); }
bool ask(QWidget *parent, const QString &message,const QString &ok={}, const QString &cancel={}) {
    QMessageBox box(QMessageBox::Information,"RoboMost",{},QMessageBox::NoButton,parent);
    box.setTextFormat(Qt::PlainText);
    box.setText(message);
    if(ok.isEmpty()){box.setStandardButtons(QMessageBox::Ok);box.exec();return false;}
    auto *button=box.addButton(ok,QMessageBox::AcceptRole);
    auto *later=box.addButton(cancel,QMessageBox::RejectRole);
    box.setDefaultButton(later);
    box.setEscapeButton(later);
    box.exec();
    return box.clickedButton()==button;
}
class Progress : public QProgressDialog {
public:
    explicit Progress(QWidget *w):QProgressDialog(text("Проверяем версию…"),text("Отмена"),0,0,w) {
        setWindowTitle("RoboMost");setWindowModality(Qt::ApplicationModal);
        setMinimumWidth(390);
        auto *bar=new QProgressBar(this);
        bar->setRange(0,0);
        setBar(bar);
        setMinimumDuration(0);setAutoClose(false);setAutoReset(false);show();
    }
    void report(const QString &label,qint64 done,qint64 total) {
        if(wasCanceled() || total<=0)return;
        int percent=int(done*100/total);
        setLabelText(label+QStringLiteral("  ·  %1%").arg(percent));
        if(maximum()!=100)setRange(0,100);
        if(value()!=percent)setValue(percent);
    }
    void download(qint64 done,qint64 total) {
        const auto mb=[](qint64 n){return QLocale().toString(n/1048576.0,'f',2);};
        report(text("Загружено %1 из %2 МБ").arg(mb(done),mb(total)),done,total);
    }
};
// No shared cookies, cache or credentials. All object URLs are reconstructed locally.
struct Transient:Error { using Error::Error; };
QByteArray attemptDownload(QNetworkAccessManager &net,Progress &ui,const QString &dir,const Blob &blob,qint64 offset,qint64 total) {
    const bool feed=dir.isEmpty();
    const qint64 limit=feed?maxFeed:blob.size;
    QSaveFile file(dir+"/"+blob.hash);
    ensure(!ui.wasCanceled() && (feed||file.open(QIODevice::WriteOnly)));
    QNetworkRequest req(QUrl(site+(feed?stablePath:blob.path())));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    req.setRawHeader("Accept",feed?"application/json":"application/octet-stream");
    req.setRawHeader("Accept-Encoding","identity");
    req.setTransferTimeout(15000);
    QScopedPointer<QNetworkReply> reply(net.get(req));
    reply->setReadBufferSize(65537);
    QByteArray bytes;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 count=0;
    QEventLoop loop;
    QTimer clock;
    clock.setSingleShot(true);
    bool failed=false,expired=false;
    const auto stop=[&](){failed=true;reply->abort();loop.quit();};
    const auto drain=[&](){
        while(!failed && reply->bytesAvailable()>0){
            auto part=reply->read(65536);
            if(part.isEmpty() || (count+=part.size())>limit){stop();return;}
            if(feed)bytes.append(part);
            else if(file.write(part)!=part.size()){stop();return;}
            else hash.addData(part);
        }
    };
    QObject::connect(&ui,&QProgressDialog::canceled,&loop,stop);
    QObject::connect(&clock,&QTimer::timeout,&loop,[&](){expired=true;stop();});
    QObject::connect(reply.data(),&QNetworkReply::readyRead,&loop,drain);
    QObject::connect(reply.data(),&QNetworkReply::finished,&loop,&QEventLoop::quit);
    // Publish cumulative bytes from the GUI event loop, never inside drain().
    QTimer meter;
    if(total>0){
        QObject::connect(&meter,&QTimer::timeout,&loop,[&]{ui.download(offset+count,total);});
        meter.start(80);
    }
    clock.start(feed?15000:int(qMin<qint64>(3600000,60000+limit/128)));
    if(!reply->isFinished())loop.exec();
    meter.stop();clock.stop();
    drain();
    const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    ensure(!ui.wasCanceled());
    const auto error=reply->error();
    if(expired || retry::transientHttp(status) || (!failed && (status==0 || status==200) &&
        (error==QNetworkReply::TimeoutError || error==QNetworkReply::OperationCanceledError || error==QNetworkReply::TemporaryNetworkFailureError ||
         error==QNetworkReply::RemoteHostClosedError || error==QNetworkReply::ConnectionRefusedError ||
         error==QNetworkReply::HostNotFoundError || (!feed && status==200 &&
             error==QNetworkReply::NoError && count<limit)))) {
        throw Transient(QString("HTTP %1, network %2: %3").arg(status).arg(int(error))
            .arg(feed?stablePath:blob.path()).toStdString());
    }
    if(failed || error!=QNetworkReply::NoError)
        throw Error(QString("HTTP %1, network %2: %3").arg(status).arg(int(error))
            .arg(feed?stablePath:blob.path()).toStdString());
    if(feed && status==204 && bytes.isEmpty())return {};
    ensure(status==200);
    if(feed)ensure(!bytes.isEmpty());
    else {
        if(count!=limit || hash.result().toHex()!=blob.hash.toLatin1())
            throw Error(("SHA-256: "+blob.hash).toStdString());
        if(!file.commit())throw Error(file.errorString().toStdString());
    }
    if(total>0)ui.download(offset+count,total);
    return bytes;
}
QByteArray receive(QNetworkAccessManager &net,Progress &ui,const QString &dir={},const Blob &blob={},qint64 offset=0,qint64 total=0) {
    for(int attempt=0;;++attempt) {
        try { return attemptDownload(net,ui,dir,blob,offset,total); }
        catch(const Transient &){
            const int delay=retry::downloadDelay(attempt);
            if(!delay || ui.wasCanceled())throw;
            QEventLoop wait;
            QTimer::singleShot(delay,&wait,&QEventLoop::quit);
            QObject::connect(&ui,&QProgressDialog::canceled,&wait,&QEventLoop::quit);
            wait.exec();
            ensure(!ui.wasCanceled());
        }
    }
}
Plan inspect(Progress &ui,const QString &root,const QString &current,const Release &release,const QByteArray &manifest) {
    std::atomic<bool> cancel{false};
    std::atomic<int> done{0},total{0};
    QTimer meter;
    auto display=[&]{
        int n=done.load(),limit=total.load();
        if(limit>0)ui.report(text("Проверено файлов %1 из %2").arg(n).arg(limit),n,limit);
    };
    Plan result;
    std::exception_ptr failure;
    QEventLoop loop;
    QScopedPointer<QThread> thread(QThread::create([&]{
        try{result=plan(root,current,release,manifest,[&]{return cancel.load();},
            [&](Phase,int n,int limit){total=limit;done=n;},Inspection::Download);}
        catch(...){failure=std::current_exception();}
    }));
    QObject::connect(&ui,&QProgressDialog::canceled,&loop,[&](){cancel=true;});
    QObject::connect(thread.data(),&QThread::finished,&loop,&QEventLoop::quit);
    QObject::connect(&meter,&QTimer::timeout,&loop,display);
    meter.start(80);
    thread->start();loop.exec();meter.stop();thread->wait();
    display();
    if(failure)std::rethrow_exception(failure);
    ensure(!ui.wasCanceled());
    return result;
}
void check(QWidget *parent) {
    const auto current=QCoreApplication::applicationVersion();
    if(!stable(current))return;
    const auto root=QCoreApplication::applicationDirPath();
    const auto key=pinnedKey();
    bool offerManual=false;
    Progress ui(parent);
    try {
        ensure(!key.isEmpty());
        QNetworkAccessManager net;
        const auto raw=receive(net,ui);
        ui.hide();
        if(raw.isEmpty()){ask(parent,text("Стабильная версия ещё не опубликована."));return;}
        const auto release=verified(raw,key);
        cacheReleaseNotes(raw,key);
        if(!newer(release.version,current)){
            ask(parent,text("Установлена актуальная версия RoboMost %1.").arg(current));return;
        }
        if(!ask(parent,text("Доступна версия RoboMost %1.").arg(release.version)+"\n\n"+release.notes,
                text("Обновить"),text("Позже")))return;
        offerManual=true;
        QTemporaryDir stage(QDir::tempPath()+"/RoboMost-XXXXXXXXXXXX");
        ensure(stage.isValid());
        atomicWrite(stage.filePath("release.json"),raw);
        ui.setLabelText(text("Проверяем установленные файлы…"));ui.show();
        receive(net,ui,stage.path(),release.manifest);
        const auto manifest=readObject(stage.filePath(release.manifest.hash),release.manifest);
        const auto changes=inspect(ui,root,current,release,manifest);
        const auto helper=checkedPath(root,"RoboMostMaintenance.exe");
        ensure(QFileInfo(helper).isFile());
        QStorageInfo disk(stage.path()),appDisk(root);
        ensure(disk.isValid() && disk.isReady() && disk.bytesAvailable()>changes.bytes+
               (disk.device()==appDisk.device()?changes.staging:0)+(64LL<<20));
        qint64 offset=0;
        ui.download(0,changes.bytes);
        for(const auto &file:changes.fetch) {
            for(;;) {
                try {receive(net,ui,stage.path(),file,offset,changes.bytes);break;}
                catch(const Transient &e){
                    if(ui.wasCanceled())return;
                    ui.hide();
                    if(!ask(parent,QString::fromUtf8(e.what()),text("Повторить"),text("Отмена")))return;
                    ui.show();
                }
            }
            offset+=file.size;
        }
        ensure(!ui.wasCanceled());
        ui.hide();
        if(!ask(parent,text("Сохраните открытые проекты. RoboMost закроется и запустится после обновления."),
                text("Закрыть и обновить"),text("Отмена")))return;
        QPointer<QWidget> window(parent);
        if(!parent->close())return;
        if(!QProcess::startDetached(helper,{"--wait",QString::number(QCoreApplication::applicationPid()),
                                  QDir::toNativeSeparators(stage.path())},root)){
            ask(nullptr,text("Не удалось запустить помощник обновления."));
            return;
        }
        stage.setAutoRemove(false);
        QCoreApplication::quit();
    } catch(const std::exception &e) {
        ui.hide();
        if(!ui.wasCanceled())ask(parent,(offerManual?text("Автоматическое обновление недоступно. Страница загрузки")+
            "\n"+manual:text("Не удалось проверить обновления"))+"\n\n"+QString::fromUtf8(e.what()));
    }
}
}
QAction *versionAction(QWidget *window) {
    if (!stable(QCoreApplication::applicationVersion())) return nullptr;
    const auto name = QStringLiteral("checkVersionAction");
    if (auto *existing = window->findChild<QAction *>(name, Qt::FindDirectChildrenOnly))
        return existing;
    auto *action = new QAction(text("Проверить версию"), window);
    action->setObjectName(name);
    QObject::connect(action, &QAction::triggered, window, [window, action] {
        QPointer<QAction> guard(action);
        action->setEnabled(false);
        check(window);
        if (guard) guard->setEnabled(true);
    });
    return action;
}

void addVersionAction(QMenu *menu, QWidget *window) {
    if (auto *action = versionAction(window)) menu->addAction(action);
}
}
