#include "Update.h"
#include "PinnedUpdateKey.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSet>
#include <QStorageInfo>
#include <QDateTime>
#include <QScopeGuard>
#include <sodium.h>
#include <cmath>
#include "Retry.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <sys/stat.h>
#endif

namespace studio::updates {
namespace {
void require(bool ok, const char *why="Invalid update data") { if(!ok) throw Error(why); }
QJsonObject object(const QByteArray &raw) {
    require(QString::fromUtf8(raw).toUtf8()==raw);
    auto doc=QJsonDocument::fromJson(raw);
    require(doc.isObject());
    return doc.object();
}
qint64 number(const QJsonValue &v,qint64 high,qint64 low=0) {
    const auto n=v.toDouble(-1);
    require(v.isDouble() && n>=low && n<=high && std::floor(n)==n);
    return qint64(n);
}
QByteArray decode(const QByteArray &value) {
    auto result=QByteArray::fromBase64(value,QByteArray::AbortOnBase64DecodingErrors);
    require(!result.isEmpty() && result.toBase64()==value);
    return result;
}
Blob blob(const QJsonObject &o,qint64 cap=maxObject,bool reference=false) {
    static const QRegularExpression hex(R"(\A[a-f0-9]{64}\z)");
    Blob b{o["sha256"].toString(),number(o["size"],cap,reference ? 1:0)};
    require(hex.match(b.hash).hasMatch());
    if(reference) require(o["path"].toString()==b.path());
    return b;
}
bool exists(const QString &p) {return QFileInfo::exists(p);}
void noLinks(const QString &p) {
#ifdef Q_OS_WIN
    const auto native=QDir::toNativeSeparators(p).toStdWString();
    const DWORD attr=GetFileAttributesW(native.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES) {
        const auto err=GetLastError();
        require(err==ERROR_FILE_NOT_FOUND || err==ERROR_PATH_NOT_FOUND,"Path inaccessible");
        return;
    }
    require(!(attr&FILE_ATTRIBUTE_REPARSE_POINT),"Reparse point");
    if(!(attr&FILE_ATTRIBUTE_DIRECTORY)) {
        HANDLE h=INVALID_HANDLE_VALUE;
        for(int attempt=0;;++attempt) {
            h=CreateFileW(native.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                          nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
            if(h!=INVALID_HANDLE_VALUE)break;
            const DWORD code=GetLastError();
            const int delay=retry::lockDelay(attempt,code);
            if(!delay)throw Error(QString("File attributes (Windows %1): %2").arg(code).arg(p).toStdString());
            Sleep(delay);
        }
        BY_HANDLE_FILE_INFORMATION info{};
        bool ok=GetFileInformationByHandle(h,&info);
        CloseHandle(h);
        require(ok && !(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && info.nNumberOfLinks==1,"Linked file");
    }
#else
    struct stat s{};
    if(lstat(QFile::encodeName(p).constData(),&s)==0)
        require(S_ISDIR(s.st_mode)||(S_ISREG(s.st_mode)&&s.st_nlink==1),"Linked file");
    else require(errno==ENOENT,"Path inaccessible");
#endif
}
void checkRoot(const QString &p) {
    require(QDir::isAbsolutePath(p) && QDir::cleanPath(p)==p && QDir(p).exists() && !QDir(p).isRoot());
    QString dir=p;
    while (!QDir(dir).isRoot()) {
        noLinks(dir);
        auto parent=QFileInfo(dir).absolutePath();
        require(parent!=dir);
        dir=parent;
    }
}
QString below(const QString &base,const QString &relative) {
    QString p=base;
    for(const auto &part:relative.split('/')) {
        p+="/"+part;
        noLinks(p);
    }
    return p;
}
void room(const QString &root,qint64 needed) {
    QStorageInfo d(root);
    require(d.isValid() && d.isReady() && d.bytesAvailable()>needed+(16LL<<20),"Insufficient space");
}
struct File {QString path; Blob data; QJsonObject entry;};
using Index=QMap<QString,File>;
struct Manifest {int mask; QJsonObject modules,requiresBits;Index index;};
Manifest parse(const QJsonObject &o,const QString &version,int selected,bool installed) {
    require(number(o["schema"],1)==1 && o["platform"]=="windows-x86_64" && o["version"]==version);
    require(o["modules"].isObject() && o["requires"].isObject() && o["files"].isArray());
    Manifest m{int(number(o["selectionMask"],0x7fffffff,1)),o["modules"].toObject(),o["requires"].toObject(),{}};
    require(selected>0 && (m.mask&selected)==selected && m.modules.size()<=256);
    static const QRegularExpression ident(R"(\A[a-zA-Z0-9_-]+\z)");
    for(auto it=m.modules.begin();it!=m.modules.end();++it) {
        require(ident.match(it.key()).hasMatch() && (number(it.value(),m.mask,1)&~m.mask)==0);
    }
    for(auto it=m.requiresBits.begin();it!=m.requiresBits.end();++it)
        require(m.modules.contains(it.key()) && (number(it.value(),m.mask)&~m.mask)==0);
    auto rows=o["files"].toArray();
    require(!rows.isEmpty() && rows.size()<=150000);
    QSet<QString> seen,parents;
    qint64 total=0;
    for(const auto &v:rows) {
        auto row=v.toObject();
        auto path=row["path"].toString(), mod=row["module"].toString();
        require(validPath(path) && (mod=="core" || m.modules.contains(mod)));
        const auto folded=path.normalized(QString::NormalizationForm_C).toCaseFolded();
        require(!seen.contains(folded) && !parents.contains(folded),"Path collision");
        for(int pos=folded.indexOf('/');pos>=0;pos=folded.indexOf('/',pos+1)) {
            const auto part=folded.left(pos);
            require(!seen.contains(part));
            parents.insert(part);
        }
        seen.insert(folded);
        auto data=blob(row);
        total+=data.size;
        require(total<=(64LL<<30));
        int all=m.requiresBits.value(mod).toInt();
        const bool include=mod=="core" || ((m.modules.value(mod).toInt()&selected)!=0 && (all&selected)==all);
        require(!installed || include);
        if(include) m.index.insert(folded,{path,data,row});
    }
    const auto main=m.index.value("robomost.exe");
    require(main.path=="RoboMost.exe" && main.entry["module"]=="core" && main.data.size>0);
    return m;
}
}
QByteArray pinnedKey() {
    const auto k=QByteArray::fromBase64(ROBOMOST_PUBLIC_KEY,QByteArray::AbortOnBase64DecodingErrors);
    if(k.size()!=32 || k.toBase64()!=ROBOMOST_PUBLIC_KEY || sodium_init()<0 ||
       crypto_core_ed25519_is_valid_point(reinterpret_cast<const unsigned char*>(k.constData()))!=1) return {};
    return k;
}
bool stable(const QString &version) {
    static const QRegularExpression semver(R"(\A[1-9][0-9]{0,5}(?:\.(?:0|[1-9][0-9]{0,5})){2}\z)");
    return semver.match(version).hasMatch();
}
bool newer(const QString &candidate,const QString &current) {
    if(!stable(candidate)||!stable(current)) return false;
    const auto a=candidate.split('.'),b=current.split('.');
    for(int i=0;i<3;i++) if(a[i]!=b[i])return a[i].toInt()>b[i].toInt();
    return false;
}
QString digest(const QByteArray &data) { return QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex()); }
Release verified(const QByteArray &raw,const QByteArray &key) {
    require(key.size()==crypto_sign_PUBLICKEYBYTES && raw.size()<=maxFeed && sodium_init()>=0);
    const auto envelope=object(raw);
    require(envelope["alg"]=="Ed25519");
    const auto payload=decode(envelope["payload"].toString().toLatin1());
    const auto signature=decode(envelope["signature"].toString().toLatin1());
    const auto *pk=reinterpret_cast<const unsigned char*>(key.constData());
    require(signature.size()==crypto_sign_BYTES && crypto_core_ed25519_is_valid_point(pk)==1 &&
        crypto_sign_verify_detached(reinterpret_cast<const unsigned char*>(signature.constData()),
            reinterpret_cast<const unsigned char*>(payload.constData()),payload.size(),pk)==0,"Invalid signature");
    const auto p=object(payload);
    require(number(p["schema"],1)==1 && p["channel"]=="stable" && p["product"]=="RoboMost" &&
            p["platform"]=="windows-x86_64" && stable(p["version"].toString()));
    require(p["notes"].isString() && p["notes"].toString().toUtf8().size()<=8192 &&
        QDateTime::fromString(p["publishedAt"].toString(),Qt::ISODate).isValid());
    return {p["version"].toString(),p["notes"].toString(),blob(p["manifest"].toObject(),maxManifest,true),
            blob(p["installer"].toObject(),maxObject,true),p.value("notesLanguage").toString("ru")};
}
static QString notesKey(const QString &version,const QString &lang) {
    if (!stable(version) || !QStringList{"ru","be","kk","en","zh-Hans"}.contains(lang)) return {};
    return "updates/signedNotes/"+version+"/"+lang;
}
void cacheReleaseNotes(const QByteArray &raw,const QByteArray &key) {
    const auto release=verified(raw,key);
    const auto path=notesKey(release.version,release.notesLanguage);
    if (!path.isEmpty() && !release.notes.trimmed().isEmpty()) QSettings().setValue(path,raw);
}
QStringList cachedReleaseNotes(const QString &version,const QString &language,const QByteArray &key) {
    const auto path=notesKey(version,language);
    if (path.isEmpty() || key.isEmpty()) return {};
    const auto raw=QSettings().value(path).toByteArray();
    if (raw.isEmpty() || raw.size()>maxFeed) return {};
    try {
        const auto release=verified(raw,key);
        if (release.version!=version || release.notesLanguage!=language) return {};
        QStringList lines;
        for (auto line : release.notes.split('\n')) {
            line=line.trimmed();
            if (line.startsWith("- ") || line.startsWith("• ")) line=line.mid(2).trimmed();
            if (!line.isEmpty()) lines.append(line);
        }
        return lines;
    } catch (const Error &) { return {}; }
}

bool validPath(const QString &s) {
    if(s.isEmpty() || s.size()>1024 || s!=s.normalized(QString::NormalizationForm_C))return false;
    static const QRegularExpression bad(R"rx([\x00-\x1F<>:"\\|?*]|~[0-9]|[. ]\z)rx");
    static const QRegularExpression device(R"(\A(?:aux|clock\$|con|conin\$|conout\$|prn|nul|com[0-9¹²³]|lpt[0-9¹²³]) *(?:\.|\z))",
        QRegularExpression::CaseInsensitiveOption);
    const auto parts=s.split('/');
    const auto head=parts.front().toLower();
    if(head.startsWith(".robomost-") || head==ownership || head.endsWith(".install.ini") ||
       head=="uninstall.exe" || head=="projects" || head=="profiles" || head=="settings" ||
       head=="documents" || head=="drafts" || head=="robomost.ini")return false;
    for(const auto &part:parts)
        if(part.isEmpty() || part.size()>255 || bad.match(part).hasMatch() || device.match(part).hasMatch()) return false;
    return true;
}
QString checkedPath(const QString &root,const QString &path) {
    require(validPath(path));checkRoot(root);return below(root,path);
}
QByteArray readBounded(const QString &path,qint64 limit) {
    noLinks(path);
    QFile f(path);
    require(f.open(QIODevice::ReadOnly) && f.size()<=limit,"Cannot read file");
    auto data=f.read(limit+1);
    require(f.atEnd() && data.size()<=limit && f.error()==QFileDevice::NoError);
    return data;
}
QByteArray readObject(const QString &path,const Blob &b) {
    auto bytes=readBounded(path,b.size);
    require(bytes.size()==b.size && digest(bytes)==b.hash);
    return bytes;
}
QString fileHash(const QString &path,const std::function<bool()> &cancel) {
    noLinks(path);
    QFile f(path);
#ifdef Q_OS_WIN
    for(int attempt=0;!f.open(QIODevice::ReadOnly);++attempt) {
        const auto why=f.errorString();
        if(attempt>=4)throw Error((path+": "+why).toStdString());
        Sleep(100u<<attempt);
        checkRoot(QFileInfo(path).absolutePath());
        noLinks(path);
    }
#else
    require(f.open(QIODevice::ReadOnly),"File unavailable");
#endif
    QCryptographicHash h(QCryptographicHash::Sha256);
    while(!f.atEnd()){
        require(!cancel || !cancel(),"Cancelled");
        auto data=f.read(1024*1024);require(!data.isEmpty());
        h.addData(data);
    }
    require(f.error()==QFileDevice::NoError);
    return QString::fromLatin1(h.result().toHex());
}
void atomicWrite(const QString &path,const QByteArray &data) {
    noLinks(path);
    QSaveFile f(path);
    require(f.open(QIODevice::WriteOnly) && f.write(data)==data.size() && f.commit(),"Cannot save");
}
Plan plan(const QString &root,const QString &version,const Release &release,const QByteArray &raw,const std::function<bool()> &cancel,const ProgressSink &report,Inspection inspection) {
    require(newer(release.version,version) && raw.size()==release.manifest.size && digest(raw)==release.manifest.hash);
    checkRoot(root);
    const auto inventoryPath=below(root,ownership);
    const auto inventoryTime=QFileInfo(inventoryPath).lastModified();
    auto old=object(readBounded(inventoryPath,maxManifest));
    int selected=int(number(old["selectedMask"],0x7fffffff,1));
    auto previous=parse(old,version,selected,true);
    auto doc=object(raw);
    // A 1.0.x → 1.1.0 update had to ship RoboForma as part of spatial.
    // On the next update accept exactly this one additive schema transition.
    if(version=="1.1.0" && previous.mask==32760 && doc["selectionMask"].toInt()==65528 &&
       previous.modules.value("spatial").toInt()==2056 && !previous.modules.contains("roboforma")) {
        previous.mask |= 32768;
        previous.modules.insert("roboforma",32768);
        if(selected & 2056)selected |= 32768;
    }
    auto next=parse(doc,release.version,selected,false);
    require(previous.mask==next.mask && previous.modules==next.modules && previous.requiresBits==next.requiresBits,"Component schema changed");
    Plan result;
    QJsonArray rows;
    int checked=0,total=int(next.index.size());
    for(auto it=previous.index.begin();it!=previous.index.end();++it)
        if(!next.index.contains(it.key()))++total;
    auto tick=[&]{
        if(cancel && cancel())throw Error("Cancelled");
        if(report)report(Phase::Check,++checked,total);
    };
    if(report)report(Phase::Check,0,total);
    for(auto it=next.index.begin();it!=next.index.end();++it) {
        const auto &file=it.value();
        const auto prior=previous.index.value(it.key());
        require(prior.path.isEmpty() || prior.path==file.path);
        const auto local=below(root,file.path);
        rows.append(file.entry);
        Blob before;
        if(exists(local)) {
            require(!prior.path.isEmpty(),"File not owned by RoboMost");
            // The download plan cannot authorize writes. Recheck paths and all
            // replacements in the worker. Never overwrite an unowned/local edit.
            const QFileInfo info(local);
            const bool unchanged=prior.data.hash==file.data.hash &&
                prior.data.size==file.data.size && info.isFile() && info.size()==file.data.size;
            if(unchanged && inspection!=Inspection::Full) {
                // In the worker, only exempt static resources and compiler inputs.
                // Binaries, scripts, libraries and configuration still get a full hash.
                static const QSet<QString> passive={"h","hpp","hxx","inl","inc","tcc","md","txt",
                    "png","jpg","jpeg","webp","bmp","ico","glb","stl","obj","wav","ttf","woff","woff2"};
                if(inspection==Inspection::Download ||
                   (passive.contains(info.suffix().toLower()) && inventoryTime.isValid() &&
                    info.lastModified().isValid() && info.lastModified()<=inventoryTime)){
                    tick();continue;
                }
            }
            const auto h=fileHash(local,cancel);
            if(h==file.data.hash && QFileInfo(local).size()==file.data.size){tick();continue;}
            if(h!=prior.data.hash)throw Error(("Local modifications: "+file.path).toStdString());
            before=prior.data;
        }
        result.changes.append({file.path,before,file.data});
        if(!result.fetch.contains(file.data.hash)) {
            result.bytes+=file.data.size;
            result.fetch.insert(file.data.hash,file.data);
        } else require(result.fetch[file.data.hash].size==file.data.size);
        result.staging+=file.data.size;
        tick();
    }
    for(auto it=previous.index.begin();it!=previous.index.end();++it) {
        if(next.index.contains(it.key()))continue;
        auto local=below(root,it->path);
        if(exists(local) && fileHash(local,cancel)==it->data.hash)
            result.changes.append({it->path,it->data,{}});
        tick();
    }
    doc["files"]=rows;doc["selectedMask"]=selected;
    result.inventory=QJsonDocument(doc).toJson(QJsonDocument::Compact);
    require(result.inventory.size()<=maxManifest);
    room(root,result.staging+result.inventory.size());
    return result;
}
namespace {
const auto pending=QStringLiteral("pending.json");
void moveSafe(const QString &source,const QString &dest) {
    noLinks(source);noLinks(dest);
    require(!exists(dest));
#ifdef Q_OS_WIN
    const auto src=QDir::toNativeSeparators(source).toStdWString();
    const auto dst=QDir::toNativeSeparators(dest).toStdWString();
    for(int attempt=0;;++attempt) {
        if(MoveFileExW(src.c_str(),dst.c_str(),MOVEFILE_WRITE_THROUGH))break;
        const DWORD code=GetLastError();
        const int delay=retry::lockDelay(attempt,code);
        if(!delay)throw Error(QString("Move failed (Windows %1): %2 -> %3")
            .arg(code).arg(source,dest).toStdString());
        Sleep(delay);
        checkRoot(QFileInfo(source).absolutePath());
        checkRoot(QFileInfo(dest).absolutePath());
        noLinks(source);noLinks(dest);require(!exists(dest));
    }
#else
    require(QFile::rename(source,dest),"File in use");
#endif
}
void copyChecked(const QString &src,const QString &out,const Blob &b) {
    noLinks(src); noLinks(out);
    QFile from(src);
    QSaveFile to(out);
    require(from.open(QIODevice::ReadOnly) && from.size()==b.size && to.open(QIODevice::WriteOnly));
    QCryptographicHash sha(QCryptographicHash::Sha256);
    qint64 done=0;
    while(done<b.size) {
        const auto block=from.read(qMin<qint64>(b.size-done,1024*1024));
        require(block.size()>0 && block.size()<=b.size-done && to.write(block)==block.size());
        sha.addData(block);
        done+=block.size();
    }
    require(from.atEnd() && from.error()==QFileDevice::NoError && sha.result().toHex()==b.hash.toLatin1() && to.commit(),"Staged file verification failed");
}
QString target(const QString &root,const QString &relative) {
    require(relative==ownership || validPath(relative));
    return below(root,relative);
}
void cleanup(const QString &folder) {
    // Delete only our own numbered files, never traverse unknown directories.
    static const QRegularExpression name(R"(\A[nb][0-9]+\z)");
    QDir dir(folder);
    for(const auto &item:dir.entryList(QDir::Files|QDir::Hidden)) {
        if(!name.match(item).hasMatch()) continue;
        require(QFile::remove(below(folder,item)));
    }
    require(QFile::remove(below(folder,"owner")) && QDir().rmdir(folder));
}
void rollback(const QString &root,const QString &txn) {
    const auto list=below(txn,pending);
    if(!exists(list))return;
    const auto log=object(readBounded(list,96LL<<20));
    require(log["schema"]==1 && log["changes"].isArray());
    const auto records=log["changes"].toArray();
    for(int i=records.size()-1;i>=0;--i) {
        const auto row=records.at(i).toObject();
        auto path=target(root,row["path"].toString());
        auto backup=below(txn,"b"+QString::number(i));
        const auto old=row["old"].toString(),replacement=row["new"].toString();
        if(!old.isEmpty() && !exists(backup)) {
            require(exists(path) && fileHash(path)==old,"Original file needs recovery");
            continue;
        }
        if(!old.isEmpty()) require(fileHash(backup)==old,"Backup verification failed");
        if(exists(path)) {
            require(!replacement.isEmpty() && fileHash(path)==replacement,"Keep modified file");
            require(QFile::remove(path));
        }
        if(!old.isEmpty())moveSafe(backup,path);
    }
    require(QFile::remove(list));
}
}
void recover(const QString &root) {
    checkRoot(root);
    const auto txn=below(root,journalDir);
    if(!exists(txn))return;
    require(readBounded(below(txn,"owner"),64)=="RoboMost update 1","Unknown transaction");
    rollback(root,txn);
    cleanup(txn);
}
void install(const QString &root,const QString &version,const QString &stage,
             const QByteArray &key,const std::function<void(int)> &afterMove,const ProgressSink &report) {
    checkRoot(root);checkRoot(stage);
    const auto release=verified(readBounded(below(stage,"release.json"),maxFeed),key);
    require(newer(release.version,version));
    const auto manifest=readObject(below(stage,release.manifest.hash),release.manifest);
    recover(root);
    auto p=plan(root,version,release,manifest,{},report,Inspection::Apply);
    for(const auto &c:p.changes) {
        if(c.path.compare("RoboMostMaintenance.exe",Qt::CaseInsensitive)==0 && !c.before.hash.isEmpty())
            throw Error("Updating the active maintenance launcher requires the full installer.");
    }
    const auto current=below(root,ownership);
    p.changes.append({ownership,{fileHash(current),QFileInfo(current).size()},
        {digest(p.inventory),p.inventory.size()}});
    const auto txn=below(root,journalDir);
    require(QDir().mkdir(txn));
    atomicWrite(txn+"/owner","RoboMost update 1");
    try {
        QJsonArray rows;
        const int total=int(p.changes.size());
        if(report)report(Phase::Prepare,0,total);
        for(int i=0;i<p.changes.size();++i) {
            const auto &c=p.changes.at(i);
            const auto newFile=below(txn,"n"+QString::number(i));
            if(c.path==ownership) atomicWrite(newFile,p.inventory);
            else if(!c.after.hash.isEmpty()) copyChecked(below(stage,c.after.hash),newFile,c.after);
            rows.append(QJsonObject{{"path",c.path},{"old",c.before.hash},{"new",c.after.hash}});
            if(report)report(Phase::Prepare,i+1,total);
        }
        const auto log=QJsonDocument(QJsonObject{{"schema",1},{"changes",rows}}).toJson(QJsonDocument::Compact);
        require(log.size()<=96LL<<20);
        atomicWrite(txn+"/"+pending,log);
        if(report)report(Phase::Replace,0,total);
        for(int i=0;i<p.changes.size();++i) {
            const auto &c=p.changes.at(i);
            const auto path=target(root,c.path);
            if(!c.before.hash.isEmpty()) {
                require(fileHash(path)==c.before.hash,"Changed during update");
                moveSafe(path,below(txn,"b"+QString::number(i)));
            } else require(!exists(path));
            if(!c.after.hash.isEmpty()) {
                require(QDir().mkpath(QFileInfo(path).absolutePath()));
                const auto n=below(txn,"n"+QString::number(i));
                require(fileHash(n)==c.after.hash);
                moveSafe(n,target(root,c.path));
            }
            if(afterMove)afterMove(i);
            if(report)report(Phase::Replace,i+1,total);
        }
        require(QFile::remove(txn+"/"+pending));
    } catch(...) {
        rollback(root,txn);
        cleanup(txn);
        throw;
    }
    // A committed update must not be rolled back if a backup is still in use.
    try { cleanup(txn); } catch(const Error &) {}
}
}
