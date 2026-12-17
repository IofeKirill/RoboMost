#pragma once
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSet>
#include <QtEndian>

namespace studio::RoboFormaStore {
constexpr int Limit = 32 * 1024 * 1024;
inline QString library() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/RoboForma";
}
inline bool validId(const QString &key) {
    static const QRegularExpression id("^[a-f0-9]{64}$");
    return key.size()==64 && id.match(key).hasMatch();
}
inline QString hash(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
inline QString relative(const QString &key) { return "assets/roboforma/"+key+".rforma"; }
// Reserved project entries are editable sources, never EV3 runtime assets.
inline bool isAssemblyAsset(const QString &path) {
    if (!path.startsWith("assets/roboforma/") || !path.endsWith(".rforma")) return false;
    const auto key=QFileInfo(path).completeBaseName();
    return (validId(key) && path==relative(key)) ||
           (path==relative(key) && QRegularExpression("^robot-[1-8]$").match(key).hasMatch());
}
inline QString revision(const QString &key) {
    return validId(key) ? library()+"/revisions/"+key+".rforma" : QString();
}
inline QByteArray read(const QString &path) {
    QFile f(path);
    if (path.isEmpty() || !f.open(QIODevice::ReadOnly) || f.size()>Limit) return {};
    auto bytes=f.read(Limit+1);
    if (bytes.startsWith("\xef\xbb\xbf")) bytes.remove(0,3);
    return bytes.size()<=Limit ? bytes : QByteArray();
}
inline bool valid(const QByteArray &bytes) {
    if (bytes.isEmpty() || bytes.size()>Limit) return false;
    const auto doc=QJsonDocument::fromJson(bytes).object();
    return doc["format"]=="RoboForma" && doc["version"].toInt()==1 &&
           doc["items"].isArray() && doc["items"].toArray().size()<=2000;
}
inline bool write(const QString &name,const QByteArray &bytes) {
    QSaveFile out(name);
    return !name.isEmpty() && !QFileInfo(name).isSymLink() &&
           QDir().mkpath(QFileInfo(name).absolutePath()) &&
           out.open(QIODevice::WriteOnly) && out.write(bytes)==bytes.size() && out.commit();
}
inline bool remember(const QString &key,const QByteArray &bytes) {
    if (!validId(key) || hash(bytes)!=key || !valid(bytes)) return false;
    const auto target=revision(key);
    return read(target)==bytes || write(target,bytes);
}
inline bool safe(const QDir &root,const QString &path) {
    if(path.isEmpty() || !path.startsWith("assets/roboforma/") || path.contains("..") || path.contains('\\')) return false;
    for(const auto &part:{QString("assets"),QString("assets/roboforma"),path})
        if(QFileInfo(root.filePath(part)).isSymLink()) return false;
    return true;
}
inline void collect(const QJsonValue &node,QSet<QString> &keys) {
    if(node.isArray()) { for(const auto &v:node.toArray()) collect(v,keys); return; }
    if(!node.isObject()) return;
    const auto object=node.toObject();
    const auto id=object.value("studio").toObject().value("formaId").toString();
    if(validId(id)) keys.insert(id);
    for(auto it=object.begin();it!=object.end();++it)
        if(it.key()!="fieldData" && it.key()!="robotAssets" && it.key()!="studio") collect(it.value(),keys);
}
// IDs follow the assembly across field banks and slot renumbering. The scene
// only sees the digest. The project keeps the editable source even offline.
inline bool attach(QJsonObject &manifest,const QDir &root,QMap<QString,QString> &copies) {
    QSet<QString> keys; collect(manifest.value("scene3D"),keys);
    QJsonArray assets;
    for(const auto &v:manifest.value("assets").toArray()) {
        const auto p=v.toString();
        if(p.startsWith("assets/roboforma/") && p.endsWith(".rforma") && validId(QFileInfo(p).baseName())) continue;
        assets.append(v);
    }
    QJsonObject embedded;
    qint64 size=0;
    for(const auto &key:keys) {
        const auto name=relative(key);
        if (!safe(root,name)) return false;
        auto bytes=read(root.filePath(name));
        if(hash(bytes)!=key) bytes=read(revision(key));
        if (!remember(key,bytes) || (size+=bytes.size())>128*1024*1024LL) return false;
        if(!assets.contains(name)) assets.append(name);
        embedded[key]=QString::fromUtf8(bytes);
        copies[name]=revision(key);
    }
    if(!embedded.isEmpty()) manifest["roboFormaSources"]=embedded;
    manifest["assets"]=assets;
    return true;
}
inline bool restore(const QJsonObject &manifest,const QDir &root) {
    QSet<QString> keys; collect(manifest.value("scene3D"),keys);
    const auto sources=manifest.value("roboFormaSources").toObject();
    qint64 size=0;
    for(const auto &key:keys) {
        auto bytes=sources.value(key).toString().toUtf8();
        if (bytes.isEmpty() && safe(root,relative(key))) bytes=read(root.filePath(relative(key)));
        if ((size+=bytes.size())>128*1024*1024LL || !remember(key,bytes)) return false;
    }
    return true;
}
inline bool checkModel(const QJsonObject &result) {
    const auto source=result["source"].toString().toUtf8();
    if (!valid(source)) return false;
    const auto obj=QJsonDocument::fromJson(source).object(),opt=result["options"].toObject();
    const auto desc=opt["studio"].toObject()["descriptor"].toObject();
    const auto encoded=result["glb"].toString().toLatin1();
    if (encoded.size()>20000000 || obj["items"].toArray().isEmpty() || opt["profile"]!="studio" ||
        desc["kind"]!="differential" || desc["version"].toInt()!=1 ||
        opt["controller"]!=obj["robot"].toObject()["controller"] || desc["controller"]!=opt["controller"] ||
        desc["source"].toObject()["partCount"].toInt()!=obj["items"].toArray().size()) return false;
    const auto raw=QByteArray::fromBase64(encoded,QByteArray::AbortOnBase64DecodingErrors);
    const auto word=[&](int i){return qFromLittleEndian<quint32>(raw.constData()+i);};
    if(raw.size()<28 || raw.size()>15000000 || !raw.startsWith("glTF") || word(4)!=2 ||
       word(8)!=raw.size() || word(16)!=0x4e4f534a || word(12)>quint32(raw.size()-28)) return false;
    const int pos=int(word(12))+20;
    if(word(pos+4)!=0x004e4942 || word(pos)!=raw.size()-pos-8) return false;
    const auto meta=QJsonDocument::fromJson(raw.mid(20,pos-20)).object();
    for(const auto &item:meta["buffers"].toArray()) if(item.toObject().contains("uri"))return false;
    for(const auto &item:meta["images"].toArray()) if(item.toObject().contains("uri"))return false;
    return meta["asset"].toObject()["version"]=="2.0";
}
}
