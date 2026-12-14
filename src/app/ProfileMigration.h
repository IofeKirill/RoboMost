#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QSettings>
#include <QStandardPaths>
#include <QVariant>
#include <algorithm>

namespace studio::ProfileMigration {
struct Move { QString from, to; };
inline bool linked(const QFileInfo &f) {
    return f.isSymLink()
#ifdef Q_OS_WIN
        || f.isJunction()
#endif
        ;
}
inline bool occupied(const QString &path) {
    const QFileInfo f(path);
    return f.exists() || linked(f);
}
// Only rename within one parent filesystem. Keep complete colliding projects
// together so their filenames and relative paths stay intact.
inline bool transfer(const QString &from, const QString &to, QSettings &state,
                     QList<Move> &moves, QStringList &issues) {
    const QFileInfo src(from), dst(to);
    if (!occupied(from)) return true;
    if (linked(src) || linked(dst) || !src.isDir() || (dst.exists() && !dst.isDir())) {
        issues << from;
        return false;
    }
    auto rename = [&](const QString &source, const QString &target) {
        if (occupied(target) || linked(QFileInfo(source))) { issues << source; return false; }
        // Persist the mapping first. A failed/interrupted move is never used
        // for settings while the old item still exists.
        const auto key = "migration/v1/paths/" + QString::fromLatin1(source.toUtf8().toHex());
        state.setValue(key, target);
        state.sync();
        if (state.status() != QSettings::NoError || !QDir().rename(source,target)) {
            issues << source;
            return false;
        }
        moves.append({source,target});
        return true;
    };
    if (!dst.exists()) return rename(from,to);
    const QDir folder(from);
    bool ok = true;
    for (const auto &f : folder.entryInfoList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden|QDir::System)) {
        const auto name=f.fileName();
        auto target=QDir(to).filePath(name);
        if (occupied(target) && f.isDir() && !linked(f) &&
            (name == QString::fromUtf8("Полигоны") || name == "drafts" || name == "subprograms" || name == "fields")) {
            if (!transfer(f.absoluteFilePath(),target,state,moves,issues)) ok=false;
            continue;
        }
        if (occupied(target)) {
            if (f.isDir()) {
                // In a RoboMost project, folder and project base names must match.
                for (int n=1; ;++n) {
                    const auto container=QDir(to).filePath(QStringLiteral("Import-%1").arg(n));
                    if (occupied(container)) continue;
                    if (!QDir().mkdir(container)) { issues << target; ok=false; target.clear(); }
                    else target=QDir(container).filePath(name);
                    break;
                }
            } else {
                const auto suffix=f.suffix().isEmpty()?QString():QStringLiteral(".")+f.suffix();
                for (int n=1; occupied(target);++n)
                    target=QDir(to).filePath(f.completeBaseName()+QStringLiteral(" (%1)").arg(n)+suffix);
            }
        }
        if (target.isEmpty() || !rename(f.absoluteFilePath(),target)) ok=false;
    }
    if (ok && !QDir().rmdir(from)) { issues << from; return false; }
    if (ok) moves.append({from,to});
    return ok;
}
inline QString remap(const QString &original,const QList<Move> &moves) {
    const auto path=QDir::fromNativeSeparators(original);
    for (const auto &move:moves) {
#ifdef Q_OS_WIN
        const auto cs=Qt::CaseInsensitive;
#else
        const auto cs=Qt::CaseSensitive;
#endif
        if (path.compare(move.from,cs)==0 || path.startsWith(move.from+'/',cs))
            return move.to+path.mid(move.from.size());
    }
    return original;
}
inline QStringList run() {
    QSettings current;
    current.setFallbacksEnabled(false);
    const auto key=QStringLiteral("migration/v1/complete");
    if (current.value(key).toBool()) return {};
    QStringList issues;
    const auto local=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (local.isEmpty()) return {"AppLocalDataLocation"};
    const auto parent=QFileInfo(local).absolutePath();
    if (!QDir().mkpath(parent)) return {parent};
    QLockFile lock(parent+"/RoboMost-migration.lock");
    if (!lock.tryLock(5000)) return {parent};
    current.sync();
    if (current.value(key).toBool()) return {};
    auto docs=QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.isEmpty()) docs=QDir::homePath()+"/Documents";
    QList<Move> moves;
    current.beginGroup("migration/v1/paths");
    for (const auto &id:current.childKeys()) {
        const auto source=QString::fromUtf8(QByteArray::fromHex(id.toLatin1()));
        const auto target=current.value(id).toString();
        if (!occupied(source) && occupied(target)) moves.append({source,target});
    }
    current.endGroup();
    QStringList targets{local,QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)};
#ifdef Q_OS_LINUX
    targets.append(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
#endif
    targets.removeDuplicates();
    for (const auto &legacy:QStringList{"RoboMost Alpha","RoboMost Beta","RoboMostAlpha","RoboMostBeta"}) {
        const auto source=QDir(docs).filePath(legacy);
        const auto dest=QDir(docs).filePath("RoboMost");
        if (transfer(source,dest,current,moves,issues)) moves.append({source,dest});
        for (const auto &target:targets) {
            if (target.isEmpty() || QFileInfo(target).fileName()!="RoboMost") continue;
            const auto old=QFileInfo(target).absoluteDir().filePath(legacy);
            if (transfer(old,target,current,moves,issues)) moves.append({old,target});
        }
    }
    std::stable_sort(moves.begin(),moves.end(),[](const auto &a,const auto &b){return a.from.size()>b.from.size();});
    for (const auto &profile:QStringList{"RoboMost","RoboMostAlpha","RoboMostBeta","RoboMost Alpha","RoboMost Beta"}) {
        QSettings previous(QCoreApplication::organizationName(),profile);
        previous.setFallbacksEnabled(false);
        for (const auto &name:previous.allKeys()) {
            if (name.startsWith("migration/")) continue;
            if (profile!="RoboMost" && current.contains(name) && name!="projects/recent") continue;
            auto value=previous.value(name);
            if (value.userType()==QMetaType::QStringList || name=="projects/recent") {
                auto list=value.toStringList();
                for (auto &item:list) item=remap(item,moves);
                if (name=="projects/recent" && profile!="RoboMost") {
                    list=current.value(name).toStringList()+list;
                    list.removeDuplicates();
                }
                value=list;
            } else if (value.userType()==QMetaType::QString) value=remap(value.toString(),moves);
            current.setValue(name,value);
        }
        if (previous.status()!=QSettings::NoError) issues << previous.fileName();
    }
    current.sync();
    if (issues.isEmpty() && current.status()==QSettings::NoError) {
        current.setValue(key,true);
        current.sync();
    }
    if (current.status()!=QSettings::NoError) issues << current.fileName();
    return issues;
}
}
