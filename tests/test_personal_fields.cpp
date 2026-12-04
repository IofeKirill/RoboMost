#include "app/PersonalFields.h"
#include "app/UserPaths.h"
#include "sim/FieldLibrary.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <iostream>

namespace {
int checks = 0, failures = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}
bool writeFile(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
}

int main(int argc, char **argv) {
    // QStandardPaths test mode does not redirect Documents. Configure the XDG
    // user directory before Qt first resolves it; never change the real HOME.
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    const auto config = temporary.filePath("config");
    const auto documents = temporary.filePath("Documents");
    QDir().mkpath(config); QDir().mkpath(documents);
    qputenv("XDG_CONFIG_HOME", config.toUtf8());
    qputenv("XDG_DATA_HOME", temporary.filePath("data").toUtf8());
    qputenv("XDG_CACHE_HOME", temporary.filePath("cache").toUtf8());
    if (!writeFile(QDir(config).filePath("user-dirs.dirs"),
                   "XDG_DOCUMENTS_DIR=\"" + documents.toUtf8() + "\"\n")) return 1;
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("PersonalFields");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config);
    QSettings().clear();
    using namespace studio;

    const auto actualDocuments = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    check(UserPaths::rootDirectory() == QDir(actualDocuments).filePath("RoboMost"),
          "Default program root is Documents/RoboMost");
    check(UserPaths::fieldDirectory() == QDir(UserPaths::rootDirectory()).filePath(QString::fromUtf8("Полигоны")),
          "Own fields use the Poligony child of the same default root");
    check(UserPaths::programDirectory() == UserPaths::rootDirectory(),
          "A clean user configuration defaults program saves to RoboMost");
    const auto programs = temporary.filePath("chosen-programs");
    UserPaths::rememberProgramFile(QDir(programs).filePath("lesson.cpp"));
    check(UserPaths::programDirectory() == QDir::cleanPath(programs),
          "A selected program directory is remembered independently from field storage");
    const auto suggestion = UserPaths::programSuggestion("next.py");
    check(suggestion == QDir(programs).filePath("next.py") && QDir(programs).exists(),
          "Program suggestions create and use the remembered directory");
    UserPaths::rememberProgramFile({});
    check(UserPaths::programDirectory() == programs, "An empty canceled program path keeps the remembered directory");
    QSettings().setValue("paths/programs", "");
    check(UserPaths::programDirectory() == UserPaths::rootDirectory(), "An empty saved directory falls back to the default root");

    const auto cloudRoot = temporary.filePath("OneDrive/Documents/RoboMost");
    const auto cloudProject = QDir(cloudRoot).filePath("Lesson");
    const auto manifest = QDir(cloudProject).filePath("Lesson.robomost");
    check(QDir().mkpath(cloudProject) && writeFile(manifest, "{}") &&
              writeFile(QDir(cloudProject).filePath("field-2d.ev3field"), "{}"), "A legacy project folder exists");
    QSettings().setValue("projects/recent", QStringList{manifest});
    UserPaths::rememberProjectFile(manifest);
    UserPaths::rememberProgramFile(manifest);
    check(UserPaths::projectSuggestion("New.robomost") == QDir(cloudRoot).filePath("New.robomost"),
          "The project folder in the old program path stays a sibling of the next project");
    UserPaths::setProgramDirectory(programs);
    UserPaths::rememberProgramFile(manifest);
    check(UserPaths::projectSuggestion("New.robomost") == QDir(programs).filePath("New.robomost") &&
              UserPaths::programSuggestion("New.rmcircuit") == QDir(programs).filePath("New.rmcircuit"),
          "The chosen folder overrides remembered OneDrive paths for new projects and programs");

    check(UserPaths::safeFileName("  lesson  ") == "lesson", "File titles trim surrounding whitespace");
    check(UserPaths::safeFileName("") == QString::fromUtf8("Новый полигон") &&
              UserPaths::safeFileName("..") == QString::fromUtf8("Новый полигон"),
          "Empty and dot-only titles produce a usable filename");
    for (const auto &name : {"CON", "prn.txt", "AUX.wav", "nul", "COM1.py", "com9", "LPT1", "lpt9.log"})
        check(UserPaths::safeFileName(name).startsWith('_'), "Windows device filenames are escaped on every platform");
    check(UserPaths::safeFileName("COM0") == "COM0" && UserPaths::safeFileName("COM10") == "COM10",
          "Normal names resembling device names remain readable");
    const auto safe = UserPaths::safeFileName(QString::fromUtf8("Мой<>:\"/\\|?*\nполигон.  "));
    check(!QRegularExpression("[\\x00-\\x1f<>:\"/\\\\|?*]").match(safe).hasMatch() && !safe.endsWith('.'),
          "Invalid Windows filename characters and trailing dots are removed without losing Unicode text");
    check(UserPaths::safeFileName(QString(200, 'a')).size() == 100,
          "Long user titles are limited before becoming filenames");
    check(UserPaths::safeFileName(QString(99, 'a') + ".tail") == QString(99, 'a') &&
              UserPaths::safeFileName(QString(99, 'a') + " tail") == QString(99, 'a'),
          "Filename truncation cannot leave a trailing dot or space on Windows");

    const bool isolated = QDir(actualDocuments).canonicalPath() == QDir(documents).canonicalPath();
    if (!isolated) {
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
        check(false, "XDG Documents redirection must isolate Linux filesystem tests");
#else
        std::cout << "SKIP: native Documents cannot be redirected; filesystem integration is guarded.\n";
#endif
        std::cout << checks - failures << " / " << checks << " personal field checks passed\n";
        return failures ? 1 : 0;
    }

    QString error;
    check(PersonalFields::all().isEmpty(), "Own fields start empty instead of being populated from the built-in catalog");
    check(UserPaths::ensureFieldDirectory(&error) && QDir(UserPaths::fieldDirectory()).exists(),
          "Own field storage is created inside the temporary Documents root");
    const auto invalid = QDir(UserPaths::fieldDirectory()).filePath("invalid.xml");
    check(writeFile(invalid, "not a scene") && PersonalFields::all().isEmpty(),
          "Unreadable field files do not become own-field entries");

    const auto builtinPath = QDir(FieldLibrary::resourceDirectory()).filePath("mazeBeginner.json");
    const auto builtinBytes = readFile(builtinPath);
    check(!builtinBytes.isEmpty(), "The built-in source fixture is readable");
    auto builtin = FieldLibrary::load("mazeBeginner", 1, "tasks", &error);
    check(!builtin.isEmpty(), "A built-in task scene can be used as the source of a personal field");
    const auto original = builtin;
    const auto sourceProfile = builtin["fieldProfile"].toObject();
    const auto builtinTitle = sourceProfile["title"].toString(QString::fromUtf8("Лабиринт для начинающих"));
    builtin["fieldLocked"] = true;
    builtin["training"] = false;
    QString firstPath;
    QJsonObject firstScene;
    check(PersonalFields::save(builtin, builtinPath, builtinTitle, &firstPath, &firstScene, &error),
          "A built-in field can be saved under its existing display name as a new personal file");
    const auto firstProfile = firstScene["fieldProfile"].toObject();
    check(UserPaths::ownsField(firstPath) && firstPath != builtinPath && QFileInfo(firstPath).suffix() == "xml",
          "Saving a built-in source creates an owned XML file rather than overwriting the catalog");
    check(firstProfile["id"] == "user:" + QFileInfo(firstPath).fileName() &&
              firstProfile["title"] == QFileInfo(firstPath).completeBaseName() &&
              firstProfile["myFile"] == QFileInfo(firstPath).fileName() && firstProfile["mode"] == "polygons" &&
              firstProfile["sourceProfile"].toObject() == sourceProfile,
          "Personal profile records its real title, filename and original built-in provenance");
    check(firstScene["training"].toBool() && !firstScene["fieldLocked"].toBool() &&
              firstScene["items"] == builtin["items"] && firstScene["robots"].toArray().isEmpty(),
          "Personal fields open editable in training mode with their geometry and without a robot roster");
    const auto originalStart = builtin["robots"].toArray().first().toObject();
    const auto start = firstScene["robotStarts"].toArray().first().toObject();
    check(start["x"] == originalStart["x"] && start["y"] == originalStart["y"] &&
              start["angle"] == originalStart["angle"] && !start.contains("controller"),
          "The independent field retains starting positions without robot configurations");
    check(readFile(builtinPath) == builtinBytes && original["fieldProfile"].toObject() == sourceProfile,
          "Saving a personal copy leaves the built-in file and original profile unchanged");
    check(FieldLibrary::loadFile(firstPath, &error) == firstScene, "Saved personal field reopens exactly through XML");
    auto entries = PersonalFields::all();
    check(entries.size() == 1 && entries[0].path == firstPath && entries[0].title == firstProfile["title"].toString(),
          "Own fields list only successfully saved user files and their saved titles");

    QString secondPath;
    QJsonObject secondScene;
    check(PersonalFields::save(builtin, {}, builtinTitle, &secondPath, &secondScene, &error) && firstPath != secondPath &&
              QFileInfo(secondPath).completeBaseName() == QFileInfo(firstPath).completeBaseName() + QString::fromUtf8(" — 2"),
          "A repeated title creates a unique second filename without replacing the first copy");
    auto edited = firstScene;
    edited["customUserMetadata"] = "keep me";
    auto items = edited["items"].toArray();
    items.append(QJsonObject{{"type", "curvedWall"}, {"x", 100}, {"y", 200}, {"cx1", 200}, {"cy1", 100},
                             {"cx2", 400}, {"cy2", 300}, {"x2", 500}, {"y2", 200}, {"strokeWidth", 25}});
    edited["items"] = items;
    QString overwrittenPath;
    QJsonObject overwritten;
    check(PersonalFields::save(edited, firstPath, "ignored new title", &overwrittenPath, &overwritten, &error) &&
              overwrittenPath == firstPath && QApplication::activeModalWidget() == nullptr,
          "Saving an existing own XML field overwrites its current path without a dialog or rename");
    check(overwritten["fieldProfile"].toObject()["sourceProfile"].toObject() == sourceProfile &&
              overwritten["fieldProfile"].toObject()["title"] == firstProfile["title"] &&
              FieldLibrary::loadFile(firstPath, &error) == overwritten && PersonalFields::all().size() == 2,
          "Repeated saves retain provenance, title, custom metadata and solid cubic geometry without adding entries");

    const auto outside = temporary.filePath("outside.xml");
    const QByteArray sentinel("external file stays unchanged");
    check(writeFile(outside, sentinel) && !UserPaths::ownsField(outside), "A file outside own-field storage is not owned");
    QString copiedPath;
    check(PersonalFields::save(edited, outside, "Outside copy", &copiedPath, nullptr, &error) &&
              UserPaths::ownsField(copiedPath) && copiedPath != outside && readFile(outside) == sentinel,
          "Passing an external existing path saves a personal copy and leaves the external file unchanged");
    check(!UserPaths::ownsField(QDir(UserPaths::fieldDirectory()).filePath("../outside.xml")),
          "Parent-directory traversal is not treated as an owned field path");

    const auto validOutside = temporary.filePath("outside-valid.xml");
    check(FieldLibrary::saveXml(validOutside, overwritten, &error), "A valid XML field outside personal storage is prepared");
    const auto outsideXmlBytes = readFile(validOutside);
    const auto link = QDir(UserPaths::fieldDirectory()).filePath("linked.xml");
    if (QFile::link(validOutside, link) && QFileInfo(link).isSymLink()) {
        const auto listed = PersonalFields::all();
        const int before = listed.size();
        bool listedLink = false;
        for (const auto &entry : listed) listedLink |= entry.path == link;
        check(!listedLink, "Own fields exclude symlinks even when their targets contain valid field XML");
        check(!UserPaths::ownsField(link), "A symlink in the own folder is not an overwriteable owned field");
        QString linkCopy;
        check(PersonalFields::save(edited, link, "linked", &linkCopy, nullptr, &error) && linkCopy != link &&
                  QFileInfo(link).isSymLink() && readFile(validOutside) == outsideXmlBytes && UserPaths::ownsField(linkCopy),
              "Saving through an existing symlink creates a unique copy and preserves the outside target");
        check(PersonalFields::all().size() == before + 1,
              "The own-field list excludes symlinks while including their newly saved safe copies");
    } else std::cout << "SKIP: filesystem cannot create symbolic links.\n";
    const auto missingTarget = temporary.filePath("missing-outside.xml");
    const auto brokenLink = QDir(UserPaths::fieldDirectory()).filePath("broken.xml");
    if (QFile::link(missingTarget, brokenLink) && QFileInfo(brokenLink).isSymLink()) {
        QString safeCopy;
        check(!UserPaths::ownsField(brokenLink) &&
                  PersonalFields::save(edited, brokenLink, "broken", &safeCopy, nullptr, &error) &&
                  safeCopy != brokenLink && QFileInfo(brokenLink).isSymLink() && !QFileInfo::exists(missingTarget),
              "A dangling symbolic link reserves its filename and cannot redirect or receive a personal save");
    }

    check(readFile(builtinPath) == builtinBytes, "All personal-field operations leave the built-in source bytes unchanged");
    std::cout << checks - failures << " / " << checks << " personal field checks passed\n";
    return failures ? 1 : 0;
}
