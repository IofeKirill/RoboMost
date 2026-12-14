#include "app/ProjectBundle.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <iostream>
#include <random>

namespace {
int checks = 0, failures = 0, destinationNumber = 0;

void check(bool condition, const char *description) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

bool write(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

QByteArray read(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

void append32(QByteArray &b, quint32 v) {
    for (int s = 24; s >= 0; s -= 8)
        b += char((v >> s) & 255);
}

void append64(QByteArray &b, quint64 v) {
    for (int s = 56; s >= 0; s -= 8)
        b += char((v >> s) & 255);
}

QJsonObject entry(const QString &path, const QByteArray &data) {
    return {
        {"path", path},
        {"size", double(data.size())},
        {"sha256", QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex())},
        {"data", QString::fromLatin1(data.toBase64())}};
}

QJsonObject manifest(const QString &main = "main.cpp") {
    return {{"format", "ev3-studio-project"},
            {"version", 1},
            {"language", "cpp"},
            {"entry", main},
            {"files", QJsonArray{main}},
            {"assets", QJsonArray{}},
            {"programs", QJsonArray{QJsonObject{{"robot", 0}, {"file", main}}}},
            {"scene", QJsonObject{{"title", "Полигон"}, {"width", 2400}}}};
}

QJsonObject payload(const QJsonArray &entries, const QJsonObject &project) {
    return {{"format", "robomost-project-bundle"}, {"version", 1}, {"project", project}, {"entries", entries}};
}

QByteArray archive(const QJsonObject &object, int level = 9) {
    const auto raw = QJsonDocument(object).toJson(QJsonDocument::Compact);
    QByteArray result("ROBOMST\n", 8);
    append32(result, 1);
    append64(result, quint64(raw.size()));
    result += QCryptographicHash::hash(raw, QCryptographicHash::Sha256);
    result += qCompress(raw, level);
    return result;
}

QString destination(const QTemporaryDir &dir) {
    return dir.path() + "/opened-" + QString::number(++destinationNumber);
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    check(temp.isValid(), "temporary project root");
    QString error;
    const auto source = temp.path() + "/Исходный проект", bundle = temp.path() + "/Первый проект.robomost";
    const QByteArray main = "// Привет\nint main(){return 42;}\n",
                     header = "#pragma once\nconstexpr int answer=42;\n";
    QByteArray binary;
    for (int i = 0; i < 256; ++i)
        binary += char(i);
    check(write(source + "/main.cpp", main) && write(source + "/include/helper.h", header) &&
              write(source + "/assets/данные.bin", binary) && write(source + "/empty.txt", {}),
          "source tree with UTF8, headers and arbitrary binary bytes");
    auto project = manifest();
    project["files"] = QJsonArray{"main.cpp", "include/helper.h"};
    project["assets"] = QJsonArray{"assets/данные.bin", "empty.txt"};
    const QStringList files{"main.cpp", "include/helper.h", "assets/данные.bin", "empty.txt"};
    check(studio::ProjectBundle::save(bundle, project, source, files, &error), "self-contained bundle saves");
    if (!error.isEmpty())
        std::cerr << qPrintable(error) << '\n';
    check(studio::ProjectBundle::isBundle(bundle), "bundle magic recognised independently of extension");
    check(!studio::ProjectBundle::isBundle(source + "/main.cpp"),
          "plain source is not misidentified as a project");
    const auto unsupported = temp.filePath("copy.unknown");
    check(QFile::copy(bundle, unsupported), "create a copy with an unsupported suffix");
    const auto originalCopy = read(unsupported);
    const auto untouched = destination(temp);
    QJsonObject ignored;
    check(!studio::ProjectBundle::isBundle(unsupported) &&
              !studio::ProjectBundle::open(unsupported, untouched, &ignored, &error) &&
              !QFileInfo::exists(untouched) &&
              !studio::ProjectBundle::save(unsupported, project, source, files, &error) &&
              read(unsupported) == originalCopy,
          "unsupported project extensions are never opened or overwritten");
    check(QDir(source).removeRecursively(), "original working tree can be removed");
    QJsonObject opened{{"sentinel", true}};
    auto out = destination(temp);
    check(studio::ProjectBundle::open(bundle, out, &opened, &error),
          "bundle opens without any original files");
    if (!error.isEmpty())
        std::cerr << qPrintable(error) << '\n';
    check(opened == project, "project configuration and scene preserved exactly");
    check(read(out + "/main.cpp") == main && read(out + "/include/helper.h") == header &&
              read(out + "/assets/данные.bin") == binary && QFileInfo(out + "/empty.txt").exists(),
          "source, nested headers, binary and empty files reconstructed exactly");
    const auto second = temp.path() + "/second.robomost";
    check(studio::ProjectBundle::save(second, opened, out, files, &error),
          "opened workspace can be saved again");
    check(read(bundle) == read(second), "unchanged project has deterministic portable bytes");
    const auto emptyDestination = destination(temp);
    QDir().mkpath(emptyDestination);
    check(studio::ProjectBundle::open(bundle, emptyDestination, nullptr, &error),
          "pre-created empty workspace is supported");
    const auto notEmpty = destination(temp);
    write(notEmpty + "/keep.txt", "do not replace");
    opened = {{"old", true}};
    check(!studio::ProjectBundle::open(bundle, notEmpty, &opened, &error) &&
              read(notEmpty + "/keep.txt") == "do not replace" &&
              !QFileInfo(notEmpty + "/main.cpp").exists() && opened.contains("old"),
          "nonempty workspace is never overwritten or partially changed");
    auto field = manifest("");
    field["files"] = QJsonArray{};
    field["programs"] = QJsonArray{};
    const auto fieldFile = temp.path() + "/field-only.robomost";
    check(studio::ProjectBundle::save(fieldFile, field, out, {}, &error) &&
              studio::ProjectBundle::open(fieldFile, destination(temp), &opened, &error) &&
              opened.value("entry").toString().isEmpty(),
          "field-only project needs no C++ source");
    // Exercise stored, fixed and dynamic DEFLATE streams with very different data.
    QByteArray text;
    for (int i = 0; i < 30000; ++i)
        text += char(32 + ((i * i + 31 * i) % 90));
    const auto validPayload = payload(QJsonArray{entry("main.cpp", text)}, manifest());
    for (int level = 0; level <= 9; ++level) {
        const auto path = temp.path() + QString("/level-%1.robomost").arg(level);
        write(path, archive(validPayload, level));
        const auto dest = destination(temp);
        check(studio::ProjectBundle::open(path, dest, &opened, &error) && read(dest + "/main.cpp") == text,
              "every Qt compression level has a bounded valid DEFLATE stream");
        if (!error.isEmpty())
            std::cerr << qPrintable(error) << '\n';
    }
    std::mt19937 random(0x10fe2026);
    for (int size : {0, 1, 11, 1024, 70000, 200000}) {
        QByteArray bytes;
        bytes.resize(size);
        for (int i = 0; i < size; ++i)
            bytes[i] = char(random() & 255);
        const auto mixed = payload(QJsonArray{entry("main.cpp", bytes)}, manifest());
        for (int level : {0, 1, 6, 9}) {
            const auto file = temp.path() + "/random.robomost";
            write(file, archive(mixed, level));
            const auto dest = destination(temp);
            check(studio::ProjectBundle::open(file, dest, &opened, &error) &&
                      read(dest + "/main.cpp") == bytes,
                  "stored multiblock and high-entropy Huffman streams round trip");
        }
    }
    // Mutated archives must fail before any extraction destination exists.
    auto reject = [&](const QByteArray &bytes, const char *why) {
        const auto path = temp.path() + "/bad.robomost";
        write(path, bytes);
        const auto dest = destination(temp);
        QJsonObject unchanged{{"keep", 123}};
        check(!studio::ProjectBundle::open(path, dest, &unchanged, &error) && !error.isEmpty() &&
                  !QFileInfo(dest).exists() && unchanged.value("keep").toInt() == 123,
              why);
    };
    reject("not a bundle", "wrong magic rejected without touching destination");
    auto damaged = archive(validPayload);
    damaged[0] = 'X';
    reject(damaged, "a valid payload with a foreign signature is not a RoboMost project");
    auto foreign = validPayload;
    foreign["format"] = "other-project";
    reject(archive(foreign), "a foreign project type with a valid header and hash is rejected");
    damaged = archive(validPayload);
    damaged[11] = 2;
    reject(damaged, "future bundle version rejected");
    damaged = archive(validPayload);
    damaged[20] = char(damaged[20] ^ 1);
    reject(damaged, "raw payload SHA256 mismatch rejected");
    damaged = archive(validPayload);
    damaged.chop(5);
    reject(damaged, "truncated compressed stream rejected");
    damaged = archive(validPayload);
    damaged[damaged.size() - 1] = char(damaged.back() ^ 1);
    reject(damaged, "zlib checksum corruption rejected");
    damaged = archive(validPayload);
    for (int i = 12; i < 20; ++i)
        damaged[i] = char(255);
    reject(damaged, "oversized expanded header rejected before allocation");
    // Both size headers lie about a larger DEFLATE output. A header-only bound is unsafe.
    damaged = archive(validPayload);
    for (int i = 12; i < 20; ++i)
        damaged[i] = 0;
    damaged[19] = 32;
    for (int i = 52; i < 56; ++i)
        damaged[i] = 0;
    damaged[55] = 32;
    reject(damaged, "DEFLATE expansion is counted rather than trusting Qt size hint");
    const QStringList badPaths{"../outside.cpp",
                               "/absolute.cpp",
                               "C:/outside.cpp",
                               "folder\\file.cpp",
                               "folder/../outside.cpp",
                               "./main.cpp",
                               "folder//file.cpp",
                               "folder/",
                               "CON",
                               "nul.txt",
                               "COM1.log",
                               "LPT9",
                               "CONOUT$",
                               "name. ",
                               "bad?.cpp",
                               QString("null") + QChar(0) + "name"};
    for (const auto &badPath : badPaths) {
        auto p = manifest(badPath);
        reject(archive(payload(QJsonArray{entry(badPath, "code")}, p)), "unsafe archive entry path rejected");
    }
    reject(archive(payload(QJsonArray{entry("main.cpp", "one"), entry("main.cpp", "two")}, manifest())),
           "duplicate file entries rejected");
    reject(archive(payload(QJsonArray{entry("main.cpp", "one"), entry("MAIN.cpp", "two")}, manifest())),
           "case-folding collisions rejected for portable Windows projects");
    reject(archive(payload(
               QJsonArray{entry("main.cpp", "one"), entry("dir", "file"), entry("dir/sub.cpp", "nested")},
               manifest())),
           "file-directory prefix collision rejected");
    auto alteredEntry = entry("main.cpp", "original");
    alteredEntry["data"] = QString::fromLatin1(QByteArray("changed!").toBase64());
    reject(archive(payload(QJsonArray{alteredEntry}, manifest())),
           "per-file content checksum mismatch rejected");
    alteredEntry = entry("main.cpp", "x");
    alteredEntry["data"] = "eA=!";
    reject(archive(payload(QJsonArray{alteredEntry}, manifest())),
           "invalid base64 rejected instead of silently ignoring bytes");
    alteredEntry = entry("main.cpp", "x");
    alteredEntry["size"] = double(128ll * 1024 * 1024 + 1);
    reject(archive(payload(QJsonArray{alteredEntry}, manifest())),
           "individual file size cap checked before data decode");
    auto escaping = manifest("../outside.cpp");
    reject(archive(payload(QJsonArray{entry("main.cpp", "code")}, escaping)),
           "manifest entry cannot escape despite safe file entries");
    escaping = manifest();
    escaping["programs"] = QJsonArray{QJsonObject{{"robot", 0}, {"file", "C:/outside.cpp"}}};
    reject(archive(payload(QJsonArray{entry("main.cpp", "code")}, escaping)),
           "robot program references are validated too");
    escaping = manifest();
    escaping["assets"] = QJsonArray{"missing.bin"};
    reject(archive(payload(QJsonArray{entry("main.cpp", "code")}, escaping)),
           "missing manifest asset is rejected");
    const auto validSource = out;
    check(!studio::ProjectBundle::save(temp.path() + "/unsafe.robomost", manifest(), validSource,
                                       {"../outside.cpp"}, &error),
          "save path validation rejects traversal before reading");
    check(!studio::ProjectBundle::save(temp.path() + "/duplicate.robomost", manifest(), validSource,
                                       {"main.cpp", "MAIN.cpp"}, &error),
          "save rejects portable duplicate aliases");
    const auto self = validSource + "/self.robomost";
    write(self, "keep existing file");
    auto selfProject = manifest("self.robomost");
    check(!studio::ProjectBundle::save(self, selfProject, validSource, {"self.robomost"}, &error) &&
              read(self) == "keep existing file",
          "save cannot consume and overwrite itself");
    QFile huge(validSource + "/huge.bin");
    check(huge.open(QIODevice::WriteOnly) && huge.resize(128ll * 1024 * 1024 + 1),
          "sparse oversized source fixture");
    huge.close();
    auto hugeProject = manifest();
    hugeProject["assets"] = QJsonArray{"huge.bin"};
    check(!studio::ProjectBundle::save(temp.path() + "/large.robomost", hugeProject, validSource,
                                       {"main.cpp", "huge.bin"}, &error),
          "oversized source rejected before reading bytes");
#ifdef Q_OS_UNIX
    const auto external = temp.path() + "/outside";
    write(external + "/secret.txt", "secret");
    const auto symlink = validSource + "/linked.txt";
    check(QFile::link(external + "/secret.txt", symlink), "source symlink fixture");
    auto linkProject = manifest();
    linkProject["assets"] = QJsonArray{"linked.txt"};
    check(!studio::ProjectBundle::save(temp.path() + "/linked.robomost", linkProject, validSource,
                                       {"main.cpp", "linked.txt"}, &error),
          "source symlink is never followed");
    const auto directoryLink = temp.path() + "/directory-link";
    check(QFile::link(external, directoryLink), "directory symlink fixture");
    check(!studio::ProjectBundle::open(bundle, directoryLink + "/project", nullptr, &error) &&
              !QFileInfo(external + "/project").exists() && read(external + "/secret.txt") == "secret",
          "destination ancestor symlink cannot escape extraction root");
#endif
    std::cout << checks - failures << " / " << checks << " project bundle checks passed\n";
    return failures ? 1 : 0;
}
