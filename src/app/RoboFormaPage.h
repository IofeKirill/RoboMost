#pragma once
// Place in src/app/ and add this header to target_sources(EV3Studio ...)
// for AUTOMOC. This is a reviewable host-side adapter, not an installer.
#include <QDir>
#include "ApplicationPaths.h"
#include "../blocks/BlocksWebView.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUrlQuery>
#include <QUuid>
#include <QVBoxLayout>

namespace studio {
class RoboFormaPage final : public QWidget {
    Q_OBJECT
public:
    explicit RoboFormaPage(QWidget *parent=nullptr)
        : QWidget(parent), view_(new BlocksWebView(this, Limit)) {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0,0,0,0);
        layout->addWidget(view_);
        timer_.setSingleShot(true);
        connect(&timer_, &QTimer::timeout, this, [this]{
            // A late reply cannot be committed after the host has timed out.
            fault(QStringLiteral("TIMEOUT"));
        });
        connect(view_, &BlocksWebView::failed, this, &RoboFormaPage::fault);
        connect(view_, &BlocksWebView::messageReceived, this, &RoboFormaPage::receive);
    }
    static QString entry() {
        return QDir(ApplicationPaths::dataDirectory()).filePath(QStringLiteral("resources/roboforma/index.html"));
    }
    // Call once, after connecting all signals, only when opening this workspace.
    void start() {
        if (stopped_ || !session_.isEmpty()) return;
        if (!QFileInfo(entry()).isFile()) { fault(QStringLiteral("NOT_INSTALLED")); return; }
        session_=QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto url=QUrl::fromLocalFile(entry());
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("robomostSession"),session_);
        url.setQuery(query);
        timer_.start(45000);
        view_->load(url);
    }
    void fileReply(bool ok) { view_->send({{"type","rf.fileReply"},{"documentSession",session_},{"ok",ok}}); }
    bool idle() const { return ready_ && pending_==0; }
    // One outstanding request. Keep the workspace key alongside the returned ID.
    // 0 means no request was sent. Never interpret it as a save confirmation.
    int request(const QString &op,QJsonObject payload={}) {
        if (!idle() || serial_>=2147483646) return 0;
        const int id=++serial_;
        payload["type"]=QStringLiteral("rf.request"); payload["v"]=1;
        payload["op"]=op; payload["id"]=id; payload["documentSession"]=session_;
        if (QJsonDocument(payload).toJson(QJsonDocument::Compact).size()>Limit) return 0;
        pending_=id; timer_.start(90000); view_->send(payload);
        return id;
    }
signals:
    void ready(const QJsonObject &status);
    void eventReceived(const QString &name,const QJsonObject &status);
    void reply(int id,const QJsonObject &envelope);
    void failed(const QString &code);
private:
    static constexpr int Limit=64*1024*1024;
    BlocksWebView *view_;
    QTimer timer_;
    QString session_;
    int serial_=0,pending_=0;
    bool ready_=false,stopped_=false;
    void fault(const QString &reason) {
        if(stopped_)return;
        timer_.stop(); stopped_=true; ready_=false; pending_=0;
        emit failed(reason);
    }
    void receive(const QJsonObject &m) {
        if(stopped_||session_.isEmpty()||m.value("documentSession").toString()!=session_)return;
        const auto t=m.value("type").toString();
        if(t=="error" && m.value("fatal").toBool()){fault(m.value("message").toString());return;}
        if(m.value("v").toInt()!=1)return;
        if(t=="rf.error"){fault(m.value("code").toString());return;}
        if(t=="rf.ready"){
            if(ready_) {fault(QStringLiteral("RELOADED"));return;}
            timer_.stop();ready_=true;emit ready(m);return;
        }
        if(!ready_)return;
        if(t=="rf.reply"){
            const int id=m.value("id").toInt();
            if(pending_==0||pending_!=id)return;
            timer_.stop();pending_=0;emit reply(id,m);return;
        }
        if(t=="rf.changed"||t=="rf.saveRequested"||t=="rf.lastRequested"||t.startsWith("rf.file")||t=="rf.replaced")emit eventReceived(t,m);
    }
};
} // namespace studio
