#include "app/InstallationCleanup.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <iostream>

namespace {
int checks = 0, failures = 0;
void check(bool passed, const char *message) {
    ++checks;
    if (!passed) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
bool writeFile(const QString &path, const QByteArray &contents) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}
QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    using studio::InstallationCleanup::removeObsoleteFiles;
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    const auto root = temporary.filePath("installation");
    const auto executable = QDir(root).filePath("RoboMost.exe");
    const auto relative = QStringLiteral("docs/WINDOWS_FIX1.md");
    const auto oldFile = QDir(root).filePath(relative);
    const auto releasedContents = readFile(QDir(STUDIO_SOURCE_DIR).filePath(relative));
    check(!releasedContents.isEmpty(), "Known released fixture exists in the source archive");
    check(writeFile(executable, "new executable"), "Create isolated running executable");
    check(writeFile(oldFile, releasedContents), "Create byte-identical obsolete guide");
    const auto untouched = QDir(root).filePath("projects/lesson.cpp");
    const auto field = QDir(root).filePath("resources/fields/my-field.json");
    const auto settings = QDir(root).filePath("settings.ini");
    const auto compiler = QDir(root).filePath("toolchains/compiler.exe");
    for (const auto &path : {untouched, field, settings, compiler})
        check(writeFile(path, releasedContents), "Create protected content with a recognized digest");
    auto result = removeObsoleteFiles(root, executable);
    check(!result.refused && result.removed.contains(relative) && !QFile::exists(oldFile),
          "An exact released path and digest are removed");
    check(result.failed.isEmpty(), "Recognized ordinary files remove successfully");
    for (const auto &path : {untouched, field, settings, compiler, executable})
        check(QFile::exists(path), "Projects, fields, settings, compilers and running executable survive");
    check(QDir(QFileInfo(oldFile).absolutePath()).exists(), "Cleanup never removes directories recursively");
    result = removeObsoleteFiles(root, executable);
    check(result.removed.isEmpty() && !result.refused, "Cleanup is repeatable when obsolete files are absent");

    check(writeFile(oldFile, releasedContents + "\nMy local note\n"), "Modify a known obsolete path");
    const auto alias = QDir(root).filePath("EV3Studio.exe");
    check(writeFile(alias, releasedContents), "Put recognized guide bytes under the obsolete executable name");
    const auto unknown = QDir(root).filePath("docs/my-guide.md");
    check(writeFile(unknown, releasedContents), "Put released bytes under an unknown path");
    result = removeObsoleteFiles(root, executable);
    check(result.preserved.contains(relative) && QFile::exists(oldFile), "User-modified obsolete content survives");
    check(result.preserved.contains("EV3Studio.exe") && QFile::exists(alias),
          "A digest valid for a different path cannot authorize alias removal");
    check(QFile::exists(unknown), "Unknown paths are not considered for deletion");
    const auto outside = temporary.filePath("outside/WINDOWS_FIX1.md");
    check(writeFile(outside, releasedContents), "Create outside fixture");
    check(removeObsoleteFiles(root, outside).refused, "A running executable outside the install refuses all cleanup");
    check(removeObsoleteFiles(root, alias).refused, "The legacy executable cannot delete installation files");
    check(removeObsoleteFiles(root, temporary.filePath("missing.exe")).refused,
          "A nonexistent running executable refuses cleanup");
    check(removeObsoleteFiles(temporary.filePath("missing-directory"), executable).refused,
          "A nonexistent installation refuses cleanup");
    check(readFile(outside) == releasedContents, "Outside files remain byte-identical");

#ifdef Q_OS_UNIX
    QFile::remove(oldFile);
    check(QFile::link(outside, oldFile), "Create file symlink fixture");
    result = removeObsoleteFiles(root, executable);
    check(result.preserved.contains(relative) && QFileInfo(oldFile).isSymLink() &&
              readFile(outside) == releasedContents,
          "A file symlink does not authorize deletion of its recognized outside target");
    QFile::remove(oldFile);
    const auto docs = QDir(root).filePath("docs");
    QDir(docs).removeRecursively(); // Only this test-created directory is discarded.
    check(QFile::link(QFileInfo(outside).absolutePath(), docs), "Create parent-directory symlink fixture");
    result = removeObsoleteFiles(root, executable);
    check(result.preserved.contains(relative) && readFile(outside) == releasedContents,
          "A symlink parent cannot lead cleanup outside the installation");
    const auto linkedRoot = temporary.filePath("linked-installation");
    check(QFile::link(root, linkedRoot), "Create installation symlink fixture");
    check(removeObsoleteFiles(linkedRoot, executable).refused, "A symlink installation root refuses cleanup");
    QFile::remove(docs);
    QDir().mkpath(docs);
    check(QFile::link(temporary.filePath("missing-target"), oldFile), "Create dangling symlink fixture");
    result = removeObsoleteFiles(root, executable);
    check(result.preserved.contains(relative) && QFileInfo(oldFile).isSymLink(),
          "A dangling symlink is preserved");
    QFile::remove(oldFile);
#endif

    const auto arguments = app.arguments();
    const int aliasOption = arguments.indexOf("--alias-file");
    if (aliasOption >= 0) {
        check(aliasOption + 1 < arguments.size(), "Real released alias fixture argument exists");
        if (aliasOption + 1 < arguments.size()) {
            QFile::remove(alias);
            check(QFile::copy(arguments[aliasOption + 1], alias), "Copy a real previously released alias");
            check(removeObsoleteFiles(root, alias).refused && QFile::exists(alias),
                  "Running a recognized old alias cannot remove itself");
            QFile::remove(executable);
            check(QFile::copy(arguments[aliasOption + 1], executable),
                  "Give the current executable the same recognized bytes as the old alias");
            result = removeObsoleteFiles(root, executable);
            check(result.removed.contains("EV3Studio.exe") && !QFile::exists(alias),
                  "A real unchanged released EV3Studio.exe alias is removed");
            check(readFile(executable) == readFile(arguments[aliasOption + 1]),
                  "The running RoboMost executable survives even with a recognized obsolete digest");
        }
    }
    std::cout << checks << " installation cleanup checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
