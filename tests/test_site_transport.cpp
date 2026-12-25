// Feed and object client with a synthetic QNetworkReply. No sockets or DNS.
#include "../src/update/Client.cpp"
#include <QApplication>
#include <QBuffer>
#include <QJsonDocument>
#include <QDebug>
#include <cstring>
using namespace studio::updates;
namespace {
int count=0;
#define EXPECT(expr) do{if(!(expr))qFatal("Check failed: %s (%d)",#expr,__LINE__);++count;}while(false)
struct MemoryReply:QNetworkReply{
    QByteArray bytes;
    qsizetype pos=0;
    MemoryReply(const QNetworkRequest &r,int status,QByteArray data,QObject *parent):
      QNetworkReply(parent),bytes(data){
        setUrl(r.url());setRequest(r);setOperation(QNetworkAccessManager::GetOperation);
        if(status>=0)setAttribute(QNetworkRequest::HttpStatusCodeAttribute,status);
        open(QIODevice::ReadOnly);
        if(status==302)setAttribute(QNetworkRequest::RedirectionTargetAttribute,QUrl("https://example.invalid"));
        if(status==-1)setError(QNetworkReply::HostNotFoundError,"offline");
        if(status==0) return;
        QTimer::singleShot(0,this,[this]{ emit readyRead();if(!isFinished()){setFinished(true);emit finished();} });
    }
    void abort() override{setError(QNetworkReply::OperationCanceledError,"cancelled");setFinished(true);emit finished();}
    qint64 bytesAvailable()const override{return bytes.size()-pos+QNetworkReply::bytesAvailable();}
    qint64 readData(char *dst,qint64 cap)override{
        const qint64 n=qMin(cap,qint64(bytes.size()-pos));if(n==0)return -1;
        memcpy(dst,bytes.constData()+pos,n);pos+=n;return n;
    }
};
class MockNet final:public QNetworkAccessManager{
public:
    int status=200,requests=0;
    bool recover=false;
    QByteArray bytes;
    QString path;
    QNetworkReply *createRequest(Operation op,const QNetworkRequest &req,QIODevice *body)override{
        ++requests;
        EXPECT(op==GetOperation && !body);
        EXPECT(req.url().toString()==site+path);
        EXPECT(!req.hasRawHeader("Cookie")&&!req.hasRawHeader("Authorization"));
        EXPECT(req.attribute(QNetworkRequest::RedirectPolicyAttribute)==QNetworkRequest::ManualRedirectPolicy);
        EXPECT(req.attribute(QNetworkRequest::CookieLoadControlAttribute)==QNetworkRequest::Manual);
        EXPECT(req.attribute(QNetworkRequest::CookieSaveControlAttribute)==QNetworkRequest::Manual);
        EXPECT(req.attribute(QNetworkRequest::AuthenticationReuseAttribute)==QNetworkRequest::Manual);
        EXPECT(req.rawHeader("Accept")== (path==stablePath?"application/json":"application/octet-stream"));
        if(recover && requests==1)return new MemoryReply(req,503,{},this);
        return new MemoryReply(req,status,bytes,this);
    }
};
}
int main(int argc,char **argv){
    QApplication app(argc,argv);
    for(const QString v:{"0.8.1 Beta","0.7.1","1.0.0-alpha","1.0.0","1.10.0"}){
        app.setApplicationVersion(v);
        QMenu m;addVersionAction(&m,&m);EXPECT(m.actions().size()==(stable(v)?1:0));
    }
    EXPECT(pinnedKey().size()==32);
    QTemporaryDir dir(QDir::tempPath()+"/RoboMost-XXXXXXXXXXXX");
    EXPECT(dir.isValid());EXPECT(QFileInfo(dir.path()).fileName().size()==21);
    for(int status:{-1,204,302,404,429,500,502,200,0}){
        MockNet net;net.status=status;net.path=stablePath;
        Progress ui(nullptr);if(status==0)QTimer::singleShot(0,&ui,[&]{ui.canceled();});
        bool ok=false;
        try{ok=receive(net,ui).isEmpty();}catch(const Error &){}
        EXPECT(ok==(status==204));const bool retryable=status==-1 || status==429 || status==500 || status==502;
        EXPECT(net.requests==(retryable?3:1));
    }
    {
        MockNet net;net.recover=true;net.path=stablePath;net.bytes="recovered";
        Progress ui(nullptr);
        EXPECT(receive(net,ui)==net.bytes);EXPECT(net.requests==2);
    }
    {
        MockNet net;net.path=stablePath;net.status=503;
        Progress ui(nullptr);QTimer::singleShot(100,&ui,[&]{ui.cancel();});
        bool canceled=false;
        try{receive(net,ui);}catch(const Error &){canceled=ui.wasCanceled();}
        EXPECT(canceled && net.requests==1);
    }
    for(int n:{1,65536,65537,200000}){
        MockNet net;net.path=stablePath;net.bytes=QByteArray(n,'x');
        Progress ui(nullptr);
        bool ok=false;try{ok=receive(net,ui)==net.bytes;}catch(const Error &){}
        EXPECT(ok==(n<=65536));
    }
    for(auto bytes:QList<QByteArray>{"xx","longer","fake","good"}){
        MockNet net;net.bytes=bytes;Blob b{digest("good"),4};net.path=b.path();
        Progress ui(nullptr);
        bool ok=false;try{receive(net,ui,dir.path(),b);ok=true;}catch(const Error &){}
        EXPECT(ok==(bytes=="good"));
        EXPECT(net.requests==(bytes=="xx"?3:1));
        EXPECT(ok==QFileInfo::exists(dir.filePath(b.hash)));
    }
    qInfo()<<count<<"transport and UI checks passed";
}
