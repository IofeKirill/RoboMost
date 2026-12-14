#include "UserPaths.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

namespace studio { namespace UserPaths {
QString rootDirectory() {
    auto documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (documents.isEmpty()) documents = QDir::homePath() + "/Documents";
    return QDir(documents).filePath("RoboMost");
}
QString draftDirectory() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).absoluteFilePath("drafts");
}
bool isDraftProject(const QString &path) {
    const QFileInfo file(path);
    if (file.fileName() != "Untitled.robomost") return false;
    const auto relative = QDir(draftDirectory()).relativeFilePath(file.absoluteFilePath()).split('/');
    return relative.size() == 3 && relative[0].startsWith("draft-") && relative[1] == "Untitled";
}
QString programDirectory() {
    const QSettings settings;
    const auto selected = settings.value("paths/newFiles", settings.value("paths/programs")).toString();
    return selected.isEmpty() ? rootDirectory() : QDir::cleanPath(selected);
}
void setProgramDirectory(const QString &path) {
    if (!path.isEmpty()) QSettings().setValue("paths/newFiles", QDir::cleanPath(path));
}
QString fieldDirectory() { return QDir(rootDirectory()).filePath(QString::fromUtf8("Полигоны")); }
QString safeFileName(const QString &title) {
    auto result = title.trimmed();
    result.replace(QRegularExpression("[\\x00-\\x1f<>:\"/\\\\|?*]"), "_");
    result = result.left(100);
    // Truncation can expose a dot or space that was inside a longer title.
    while (result.endsWith('.') || result.endsWith(' ')) result.chop(1);
    const auto stem = result.section('.', 0, 0).toUpper();
    if (QRegularExpression("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$").match(stem).hasMatch()) result.prepend('_');
    return result.isEmpty() ? QString::fromUtf8("Новый полигон") : result;
}
QString programSuggestion(const QString &name) {
    const QDir directory(programDirectory());
    QDir().mkpath(directory.absolutePath());
    return directory.absoluteFilePath(name);
}
void rememberProgramFile(const QString &path) {
    if (!path.isEmpty()) QSettings().setValue("paths/programs", QFileInfo(path).absolutePath());
}
QString projectSuggestion(const QString &name) {
    const QSettings settings;
    if (!settings.value("paths/newFiles").toString().isEmpty()) return programSuggestion(name);
    const auto lastProjectParent = settings.value("paths/projectParent").toString();
    const auto lastProgramParent = settings.value("paths/programs").toString();
    QDir directory(programDirectory());
    bool insideProject = false;
    if (QFileInfo(directory.filePath("field-2d.ev3field")).isFile()) {
        // Earlier versions saved a new project's directory as the next save location.
        const auto recent = settings.value("projects/recent").toStringList();
        insideProject = std::any_of(recent.cbegin(), recent.cend(), [&directory](const QString &path) {
                const QFileInfo file(path);
                return file.suffix().compare("robomost", Qt::CaseInsensitive) == 0 &&
                       file.isFile() && file.absoluteDir() == directory;
            });
    }
    if (lastProjectParent.isEmpty()) {
        if (insideProject) directory.cdUp();
    } else if (lastProgramParent.isEmpty() || !directory.exists() || insideProject) {
        directory.setPath(lastProjectParent);
    }
    QDir().mkpath(directory.absolutePath());
    return directory.absoluteFilePath(name);
}
void rememberProjectFile(const QString &path) {
    if (path.isEmpty()) return;
    auto directory = QFileInfo(path).absoluteDir();
    if (directory.cdUp()) QSettings().setValue("paths/projectParent", directory.absolutePath());
}
bool ensureFieldDirectory(QString *error) {
    if (QDir().mkpath(fieldDirectory())) return true;
    if (error) *error = QString::fromUtf8("Не удалось создать папку полигонов: ") + fieldDirectory();
    return false;
}
bool ownsField(const QString &path) {
    const QFileInfo file(path);
    const auto parent = QDir(file.absolutePath()).canonicalPath();
    const auto directory = QDir(fieldDirectory()).canonicalPath();
#ifdef Q_OS_WIN
    return !directory.isEmpty() && parent.compare(directory, Qt::CaseInsensitive) == 0 && !file.isSymLink();
#else
    return !directory.isEmpty() && parent == directory && !file.isSymLink();
#endif
}
}}
