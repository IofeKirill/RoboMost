#pragma once
#include <QJsonObject>
#include <QStringList>

namespace studio {
// Portable, self-contained .robomost project. It stores the manifest, program sources
// and binary assets; no sidecar directory or external archive tool is needed.
class ProjectBundle {
  public:
    static bool save(const QString &bundlePath, const QJsonObject &manifest, const QString &projectDir,
                     const QStringList &relativeFiles, QString *error = nullptr);
    static bool open(const QString &bundlePath, const QString &destinationDir, QJsonObject *manifest,
                     QString *error = nullptr);
    static bool isBundle(const QString &path);
    static QByteArray inflateRawProject(const QByteArray &deflate, int expandedSize);
};
} // namespace studio
