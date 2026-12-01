#pragma once
#include <QString>
#include <QStringList>

namespace studio::InstallationCleanup {
struct Result {
    QStringList removed;
    QStringList preserved;
    QStringList failed;
    bool refused = false;
};

// Remove only byte-identical files from the released obsolete-file allowlist.
// No external manifest, wildcard, recursive directory removal or user setting
// is used. A modified file or a symbolic-link path is always left intact.
Result removeObsoleteFiles(const QString &applicationDirectory,
                           const QString &runningExecutable = {});
}
