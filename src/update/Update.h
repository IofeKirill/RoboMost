#pragma once
#include <QByteArray>
#include <QString>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <functional>
#include <stdexcept>

namespace studio::updates {
constexpr qint64 maxFeed=65536, maxManifest=32LL*1024*1024, maxObject=8LL<<30;
inline const QString site=QStringLiteral("https://iofe-school.ru");
inline const QString stablePath=QStringLiteral("/updates/v1/windows-x86_64/stable.json");
inline const QString manual=site+QStringLiteral("/robomost/download");
inline const QString ownership=QStringLiteral("distribution-manifest.json");
inline const QString journalDir=QStringLiteral(".robomost-repair");
struct Error:std::runtime_error { using std::runtime_error::runtime_error; };
struct Blob {
    QString hash;
    qint64 size=0;
    QString path() const { return "/updates/v1/objects/"+hash; }
};
struct Release { QString version,notes; Blob manifest,installer; QString notesLanguage = "ru"; };
void cacheReleaseNotes(const QByteArray &raw,const QByteArray &key);
QStringList cachedReleaseNotes(const QString &version,const QString &language,const QByteArray &key);
struct Change { QString path; Blob before,after; };
struct Plan {
    QList<Change> changes;
    QMap<QString,Blob> fetch;
    QByteArray inventory;
    qint64 bytes=0, staging=0;
};
QByteArray pinnedKey();
bool stable(const QString &version);
bool newer(const QString &candidate,const QString &current);
QString digest(const QByteArray &bytes);
Release verified(const QByteArray &raw,const QByteArray &key);
bool validPath(const QString &relative);
QString checkedPath(const QString &root,const QString &relative);
QByteArray readBounded(const QString &path,qint64 limit);
QByteArray readObject(const QString &path,const Blob &b);
QString fileHash(const QString &path,const std::function<bool()> &cancel={});
void atomicWrite(const QString &path,const QByteArray &data);
enum class Inspection { Full, Download, Apply };
enum class Phase { Check, Prepare, Replace };
using ProgressSink = std::function<void(Phase, int, int)>;
Plan plan(const QString &root,const QString &version,const Release &release,
          const QByteArray &manifest,const std::function<bool()> &cancel={},const ProgressSink &report={},
          Inspection inspection=Inspection::Full);
void recover(const QString &root);
void install(const QString &root,const QString &version,const QString &stage,
             const QByteArray &key,const std::function<void(int)> &afterMove={},const ProgressSink &report={});
}
