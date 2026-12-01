#include "InstallationCleanup.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSet>

namespace studio::InstallationCleanup {
namespace {
struct ReleasedFile { const char *path; const char *sha256; };
const ReleasedFile releasedFiles[] = {
#include "ObsoleteInstallationFiles.inc"
};

bool samePath(const QString &a, const QString &b) {
#ifdef Q_OS_WIN
    return a.compare(b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

bool regularOwnedPath(const QString &root, const QString &relative, QString *full) {
    // The paths below are compiled constants; retain checks here so a future
    // maintenance mistake cannot turn cleanup into an arbitrary file remover.
    if (relative.isEmpty() || QDir::isAbsolutePath(relative) || relative.contains('\\') ||
        relative.contains(':') || relative.split('/').contains("..") ||
        relative.split('/').contains(".") || QDir::cleanPath(relative) != relative)
        return false;
    QString path = root;
    const auto parts = relative.split('/');
    for (int i = 0; i < parts.size(); ++i) {
        path = QDir(path).filePath(parts[i]);
        const QFileInfo info(path);
        // In particular, a symlink in a parent directory must not lead outside
        // the installation, even when its destination has a recognized hash.
        if (info.isSymLink() || !info.exists()) return false;
        if (i + 1 < parts.size() && !info.isDir()) return false;
        if (i + 1 == parts.size() && !info.isFile()) return false;
    }
    const auto canonical = QFileInfo(path).canonicalFilePath();
    const auto expected = QDir(root).filePath(relative);
    if (canonical.isEmpty() || !samePath(canonical, expected)) return false;
    *full = canonical;
    return true;
}
}

Result removeObsoleteFiles(const QString &applicationDirectory, const QString &runningExecutable) {
    Result result;
    const QFileInfo directory(applicationDirectory);
    const auto root = directory.canonicalFilePath();
    const auto executable = QFileInfo(runningExecutable.isEmpty()
                                         ? QCoreApplication::applicationFilePath()
                                         : runningExecutable).canonicalFilePath();
    if (root.isEmpty() || !directory.isDir() || directory.isSymLink() || executable.isEmpty() ||
        !samePath(QFileInfo(executable).absolutePath(), root) ||
        (!samePath(QFileInfo(executable).fileName(), "RoboMost.exe") &&
         !samePath(QFileInfo(executable).fileName(), "RoboMost"))) {
        result.refused = true;
        return result;
    }

    QMap<QString, QSet<QByteArray>> known;
    for (const auto &entry : releasedFiles)
        known[QString::fromUtf8(entry.path)].insert(QByteArray(entry.sha256));
    for (auto it = known.cbegin(); it != known.cend(); ++it) {
        const auto relative = it.key();
        const QFileInfo candidate(QDir(root).filePath(relative));
        if (!candidate.exists() && !candidate.isSymLink()) continue;
        QString full;
        if (!regularOwnedPath(root, relative, &full) || samePath(full, executable)) {
            result.preserved.append(relative);
            continue;
        }
        QFile file(full);
        const auto originalSize = QFileInfo(full).size();
        const auto originalModified = QFileInfo(full).lastModified();
        if (!file.open(QIODevice::ReadOnly)) {
            result.failed.append(relative);
            continue;
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&file)) {
            result.failed.append(relative);
            continue;
        }
        const auto digest = hash.result().toHex();
        file.close();
        if (!it.value().contains(digest)) {
            result.preserved.append(relative);
            continue;
        }
        // Recheck path metadata after reading. Never follow a replacement link.
        QString checked;
        const QFileInfo afterRead(full);
        if (!regularOwnedPath(root, relative, &checked) || !samePath(checked, full) ||
            afterRead.size() != originalSize || afterRead.lastModified() != originalModified) {
            result.preserved.append(relative);
            continue;
        }
        if (QFile::remove(full)) result.removed.append(relative);
        else result.failed.append(relative); // locked legacy executable: retry next launch
    }
    return result;
}
}
