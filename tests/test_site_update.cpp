#include <QSettings>
#include "../src/update/Update.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QProcess>
#include <QDebug>
#include <sodium.h>
#include <cstdlib>
using namespace studio::updates;
namespace {
int checks=0;
#define CHECK(x) do { if(!(x))qFatal("Failed at line %d: %s",__LINE__,#x); ++checks; } while(false)
template<class F> void reject(F fn) { bool bad=false;try{fn();}catch(const Error &){bad=true;}CHECK(bad); }
QByteArray json(const QJsonObject &o){return QJsonDocument(o).toJson(QJsonDocument::Compact);}
QJsonObject row(const QString &name,const QByteArray &v,const QString &mod="core"){
    return {{"path",name},{"size",v.size()},{"sha256",digest(v)},{"module",mod}};
}
QJsonObject ref(const QByteArray &v){
    return {{"path","/updates/v1/objects/"+digest(v)},{"size",v.size()},{"sha256",digest(v)}};
}
QJsonObject manifest(const QString &version,const QJsonArray &rows){
    return {{"schema",1},{"platform","windows-x86_64"},{"version",version},{"selectionMask",24},
        {"modules",QJsonObject{{"ev3",16},{"scene",16},{"sim",8}}},{"requires",QJsonObject{{"scene",8}}},{"files",rows}};
}
struct Signer {
    unsigned char pk[32]{},sk[64]{};
    Signer(){CHECK(sodium_init()>=0);CHECK(crypto_sign_keypair(pk,sk)==0);}
    ~Signer(){sodium_memzero(sk,sizeof(sk));}
    QByteArray key(){return QByteArray(reinterpret_cast<char*>(pk),32);}
    QByteArray sign(const QJsonObject &p){
        QByteArray payload=QJsonDocument(p).toJson(QJsonDocument::Indented);
        unsigned char sig[64];
        CHECK(!crypto_sign_detached(sig,nullptr,reinterpret_cast<unsigned char*>(payload.data()),payload.size(),sk));
        return json({{"alg","Ed25519"},{"payload",QString(payload.toBase64())},
                     {"signature",QString(QByteArray(reinterpret_cast<char*>(sig),64).toBase64())}});
    }
};
QJsonObject payload(const QString &v,const QByteArray &manifest){
    return {{"schema",1},{"channel","stable"},{"platform","windows-x86_64"},{"version",v},
        {"product","RoboMost"},{"notes","<b>Тест</b>"},{"publishedAt","2027-01-08T10:00:00Z"},
        {"manifest",ref(manifest)},{"installer",ref("installer")}};
}
void verifyBundle(const QString &bundle,const QString &keyfile){
    auto pk=QByteArray::fromBase64(readBounded(keyfile,100).trimmed());
    auto raw=readBounded(bundle+stablePath,maxFeed);
    auto r=verified(raw,pk);
    CHECK(pk!=pinnedKey());
    CHECK(pinnedKey().size()==32);reject([&]{verified(raw,pinnedKey());});
    auto data=readObject(bundle+r.manifest.path(),r.manifest);
    auto doc=QJsonDocument::fromJson(data).object();
    CHECK(doc["version"]==r.version&&doc["schema"]==1);
    auto rows=doc["files"].toArray();
    for(auto it:rows){
        auto row=it.toObject();
        auto path=row["path"].toString();
        if(!validPath(path))qFatal("Invalid path: %s",qPrintable(path));
    }
    CHECK(fileHash(bundle+r.installer.path())==r.installer.hash);
    auto dir=QTemporaryDir();CHECK(dir.isValid());
    QJsonObject old=doc;
    old["version"]="1.0.0";old["selectedMask"]=doc.value("selectionMask");
    atomicWrite(dir.filePath(ownership),json(old));
    doc["version"]="1.0.1";data=json(doc);
    r.version="1.0.1";r.manifest={digest(data),data.size()};
    const auto changes=plan(dir.path(),"1.0.0",r,data);
    CHECK(changes.changes.size()==rows.size());
    qInfo()<<"PHP release verified, all paths and module masks accepted"<<rows.size()<<changes.fetch.size();
}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    auto args=app.arguments();
    if(argc==4&&args[1]=="--bundle"){verifyBundle(args[2],args[3]);return 0;}
    if(argc==5&&args[1]=="--crash"){
        install(args[2],"1.0.0",args[3],QByteArray::fromHex(args[4].toLatin1()),[](int i){if(i==1)std::_Exit(39);});
        return 2;
    }
    for(auto s:{"0.8.1","1.1","1.0.0 Beta","1.0.0\n","1.001.1","1000000.1.1","1.2.3.4","0.1.0-alpha"})CHECK(!stable(s));
    for(int mask:{8,2048,16,32760}){
        QTemporaryDir d;CHECK(d.isValid());
        const auto exe=row("RoboMost.exe","orig");
        const auto part="resources/roboforma/index.html";
        auto legacy=manifest("1.1.0",{exe});
        legacy["selectedMask"]=mask;legacy["selectionMask"]=32760;
        auto modules=legacy["modules"].toObject();modules["spatial"]=2056;
        legacy["modules"]=modules;
        if(mask&2056) legacy["files"]=QJsonArray{exe,row(part,"old","spatial")};
        atomicWrite(d.filePath(ownership),json(legacy));
        auto next=manifest("1.1.1",{exe,row(part,"new","roboforma")});
        next["selectionMask"]=65528;
        modules["roboforma"]=32768;next["modules"]=modules;
        auto inspect=[&](){
            const auto body=json(next);
            Release r;r.version="1.1.1";r.manifest={digest(body),body.size()};
            return plan(d.path(),"1.1.0",r,body);
        };
        auto migrated=inspect();
        const auto installed=QJsonDocument::fromJson(migrated.inventory).object();
        CHECK(installed["selectedMask"].toInt()==(mask|((mask&2056)?32768:0)));
        CHECK(migrated.fetch.contains(digest("new"))==bool(mask&2056));
        modules["ev3"]=8;next["modules"]=modules;
        reject([&]{inspect();});
    }
    CHECK(newer("1.10.0","1.9.9"));CHECK(!newer("1.0.0","1.0.0"));CHECK(!newer("1.0.0","2.1.2"));
    for(auto s:{"../x","NUL","lpt1.txt","NUL .txt","conin$","a/COM¹.b","foo/./x","a//x","a\\..\\b","/f",
            "D:/a","a::$DATA","A.","m/../x","m/ ","m. /a","profiles/x","PROGRA~1/x",".robomost-repair/a","distribution-manifest.json"})CHECK(!validPath(s));
    CHECK(validPath("runtime/Пример программы.cpp"));
    QTemporaryDir preferences;
    CHECK(preferences.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,preferences.path());
    app.setOrganizationName("RoboMostTests");
    app.setApplicationName("ReleaseCache");
    Signer signer;
    for(const QString v:{"1.0.1","1.10.0"}){
        QTemporaryDir d,t;CHECK(d.isValid()&&t.isValid());
        const auto root=d.path(),stage=t.path();
        auto save=[&](QString p,QByteArray bytes){atomicWrite(d.filePath(p),bytes);};
        auto read=[&](QString p){return readBounded(d.filePath(p),5000);};
        auto old=manifest("1.0.0",{row("RoboMost.exe","orig"),row("steady","X","ev3"),row("untouched","custom"),
            row("removeMe","outdated")});
        old["selectedMask"]=16;
        save(ownership,json(old));save("RoboMost.exe","orig");save("steady","X");save("untouched","user modified");
        save("removeMe","outdated");save("lesson.cpp","student project");
        QJsonArray list{row("RoboMost.exe","new"),row("steady","X","ev3"),row("sub/duplicate","new"),
            row("missing","added"),row("ignored","no","sim"),row("needs3D","no","scene")};
        auto doc=manifest(v,list);
        auto data=json(doc);
        auto p=payload(v,data);
        const auto raw=signer.sign(p),key=signer.key();
        const auto release=verified(raw,key);
        QSettings().remove("updates/signedNotes");
        auto localNotes=p;
        localNotes["version"]="1.0.0";
        localNotes["notes"]="- Первая строка\n• Вторая";
        cacheReleaseNotes(signer.sign(localNotes),key);
        CHECK(cachedReleaseNotes("1.0.0","ru",key)==(QStringList{"Первая строка","Вторая"}));
        CHECK(cachedReleaseNotes("1.0.0","en",key).isEmpty());
        localNotes["notesLanguage"]="en";
        localNotes["notes"]="In English";
        cacheReleaseNotes(signer.sign(localNotes),key);
        CHECK(cachedReleaseNotes("1.0.0","en",key).first()=="In English");
        cacheReleaseNotes(raw,key);
        CHECK(cachedReleaseNotes(v,"ru",key).first()==release.notes);
        reject([&]{cacheReleaseNotes("{}",key);});
        CHECK(cachedReleaseNotes("1.0.0","ru",key).size()==2);
        QSettings().setValue("updates/signedNotes/1.0.0/ru",raw);
        CHECK(cachedReleaseNotes("1.0.0","ru",key).isEmpty());
        CHECK(release.notes=="<b>Тест</b>"&&release.version==v);
        auto envelope=QJsonDocument::fromJson(raw).object();
        envelope["payload"]=QString(json(p).toBase64());
        reject([&]{verified(json(envelope),key);});
        reject([&]{verified(raw,QByteArray(32,'x'));});reject([&]{verified(raw+QByteArray(65536,' '),key);});
        reject([&]{verified("{}",key);});
        for(auto field:{"schema","version","channel","platform","product","notes","publishedAt","installer","manifest"}){
            auto altered=p;altered[field]=false;reject([&]{verified(signer.sign(altered),key);});
        }
        auto bad=p;auto blob=ref(data);blob["path"]="https://example.invalid/x";bad["manifest"]=blob;
        reject([&]{verified(signer.sign(bad),key);});
        reject([&]{plan(root,"1.0.0",release,data+" ");});
        reject([&]{plan(root,v,release,data);});
        reject([&]{plan(root,"1.0.0",release,data,[]{return true;});});
        const auto checkDoc=[&](QJsonObject m){auto s=json(m);auto r=release;r.manifest={digest(s),s.size()};plan(root,"1.0.0",r,s);};
        for(auto a:{"STEADY","../RoboMost.exe","sub","missing/child","a:bad","a/NUL.txt"}) {
            auto rows=list;rows.append(row(a,"unused","sim"));
            reject([&]{checkDoc(manifest(v,rows));});
        }
        auto changed=doc;changed["selectionMask"]=56;reject([&]{checkDoc(changed);});
        save("missing","foreign");reject([&]{checkDoc(doc);});CHECK(read("missing")=="foreign");
        QFile::remove(d.filePath("missing"));
        save("RoboMost.exe","edits");reject([&]{checkDoc(doc);});save("RoboMost.exe","orig");
#ifndef Q_OS_WIN
        CHECK(QFile::link(stage,d.filePath("sub")));reject([&]{checkDoc(doc);});CHECK(QFile::remove(d.filePath("sub")));
#endif
        int checked=-1,count=0;
        auto plan1=plan(root,"1.0.0",release,data,{},[&](Phase phase,int n,int total){
            CHECK(phase==Phase::Check && n==checked+1 && n<=total);
            checked=n;count=total;
        });
        CHECK(checked>0 && checked==count);
        for(auto mode:{Inspection::Download,Inspection::Apply}){
            const auto planned=plan(root,"1.0.0",release,data,{},{},mode);
            CHECK(planned.inventory==plan1.inventory && planned.fetch.keys()==plan1.fetch.keys());
            save("RoboMost.exe","edit");
            reject([&]{plan(root,"1.0.0",release,data,{},{},mode);});
            save("RoboMost.exe","orig");
            CHECK(QFile::remove(d.filePath("steady")));
            CHECK(plan(root,"1.0.0",release,data,{},{},mode).fetch.contains(digest("X")));
            save("steady","X");
        }
        CHECK(plan1.fetch.size()==2 && plan1.bytes==8 && plan1.changes.size()==4);
        atomicWrite(t.filePath("release.json"),raw);
        atomicWrite(t.filePath(digest(data)),data);
        atomicWrite(t.filePath(digest("new")),"bad");
        atomicWrite(t.filePath(digest("added")),"added");
        reject([&]{install(root,"1.0.0",stage,key);});
        CHECK(read("RoboMost.exe")=="orig"&&read(ownership)==json(old));
        atomicWrite(t.filePath(digest("new")),"new");
        for(int pos=0;pos<=4;pos++){
            reject([&]{install(root,"1.0.0",stage,key,[&](int i){if(i==pos)throw Error("locked");});});
            CHECK(read("RoboMost.exe")=="orig" && read(ownership)==json(old) && read("removeMe")=="outdated" &&
               !QFileInfo::exists(d.filePath("missing"))&&!QFileInfo::exists(d.filePath("sub/duplicate")));
        }
        CHECK(QProcess::execute(app.applicationFilePath(),{"--crash",root,stage,QString(key.toHex())})==39);
        CHECK(QFileInfo::exists(d.filePath(journalDir+"/pending.json")));
        recover(root);recover(root);CHECK(read(ownership)==json(old)&&read("RoboMost.exe")=="orig");
        int last[3]={-1,-1,-1};
        install(root,"1.0.0",stage,key,{},[&](Phase phase,int n,int total){
            CHECK(n==last[int(phase)]+1 && n<=total);
            last[int(phase)]=n;
        });
        CHECK(last[0]==count && last[1]==5 && last[2]==5);
        CHECK(read("RoboMost.exe")=="new" && read("sub/duplicate")=="new" && read("missing")=="added");
        CHECK(read("steady")=="X" && read("untouched")=="user modified" && read("lesson.cpp")=="student project");
        CHECK(!QFileInfo::exists(d.filePath("removeMe")) && !QFileInfo::exists(d.filePath("ignored")) &&
                !QFileInfo::exists(d.filePath("needs3D")));
        CHECK(QJsonDocument::fromJson(read(ownership)).object()["version"]==v);
        reject([&]{install(root,v,stage,key);});
        qInfo()<<"PASS 1.0.0 ->"<<v;
    }
    qInfo()<<checks<<"checks passed";
}
