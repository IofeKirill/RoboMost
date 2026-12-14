#include "app/BuildManager.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QtEndian>
#include <QDebug>
#include <cstdio>

namespace {
int checks = 0;

void check(bool ok, const char *message) {
    ++checks;
    if (!ok)
        qFatal("Build cache check failed: %s", message);
}

bool writeFile(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QJsonArray calls(const QString &directory) {
    return QJsonDocument::fromJson(readFile(QDir(directory).filePath("fake-cmake-calls.json"))).array();
}

int callCount(const QString &directory, const QString &kind) {
    int count = 0;
    for (const auto &value : calls(directory))
        if (value.toObject().value("kind").toString() == kind)
            ++count;
    return count;
}

QString option(const QStringList &args, const QString &name) {
    const int index = args.indexOf(name);
    return index >= 0 && index + 1 < args.size() ? args[index + 1] : QString{};
}

QString definition(const QStringList &args, const QString &name) {
    const auto prefix = "-D" + name + '=';
    for (const auto &arg : args)
        if (arg.startsWith(prefix))
            return arg.mid(prefix.size());
    return {};
}

// The test executable is also its own portable, deterministic CMake process.
// No shell, real compiler, WSL, Visual Studio or network is needed by the child.
int fakeCmake(const QStringList &args) {
    const bool configure = args.contains("-S");
    const auto directory = option(args, configure ? "-B" : "--build");
    if (directory.isEmpty())
        return 91;
    const QDir build(directory);
    QDir().mkpath(directory);
    auto history = calls(directory);
    const auto binary = build.filePath("program.elf");
    const auto oldBinary = readFile(binary);
    QJsonArray arguments;
    for (const auto &arg : args)
        arguments.append(arg);
    history.append(QJsonObject{
        {"kind", configure ? "configure" : "build"},
        {"args", arguments},
        {"hadBinary", QFileInfo::exists(binary)},
        {"binarySha256",
         QString::fromLatin1(QCryptographicHash::hash(oldBinary, QCryptographicHash::Sha256).toHex())}});
    if (!writeFile(build.filePath("fake-cmake-calls.json"), QJsonDocument(history).toJson()))
        return 92;
    if (configure) {
        // Failed CMake runs can leave both files behind. The success stamp must still reject them.
        const auto cache = "CMAKE_HOME_DIRECTORY:INTERNAL=" + option(args, "-S") +
                           "\nCMAKE_CXX_COMPILER:FILEPATH=" + definition(args, "CMAKE_CXX_COMPILER") + '\n';
        if (!writeFile(build.filePath("CMakeCache.txt"), cache.toUtf8()) ||
            !writeFile(build.filePath("build.ninja"), "# deterministic fake Ninja project\n"))
            return 93;
        if (QFileInfo::exists(build.filePath("fail-configure")))
            return 17;
        const QJsonObject project{{"source", definition(args, "STUDENT_SOURCE")},
                                  {"runtime", QFileInfo(option(args, "-S")).absolutePath()},
                                  {"wrapper", definition(args, "STUDENT_WRAPPER")},
                                  {"extra", definition(args, "STUDENT_EXTRA_SOURCES")},
                                  {"flags", definition(args, "CMAKE_CXX_FLAGS")}};
        return writeFile(build.filePath("fake-project.json"), QJsonDocument(project).toJson()) ? 0 : 94;
    }
    if (QFileInfo::exists(build.filePath("fail-build"))) {
        std::fputs("lesson.bp:7:5: fatal er", stdout);
        std::fflush(stdout);
        QThread::msleep(25);
        std::fputs("ror: missing header\ncompilation terminated.\n"
                   "[35/48] Building C object bridge.c.o\nninja: build stopped: subcommand failed.\n", stdout);
        return 23;
    }
    const auto project = QJsonDocument::fromJson(readFile(build.filePath("fake-project.json"))).object();
    if (project.isEmpty())
        return 95;
    // Model the failure mode of a genuine timestamp-based Ninja object: an updated archive
    // source with an older mtime does NOT rebuild it unless BuildManager retires CMakeFiles.
    const auto runtime = project.value("runtime").toString();
    const auto bridgeSource = runtime + "/brick/bridge.c";
    const auto bridgeObject = build.filePath("CMakeFiles/EV3Program.dir/bridge.c.o");
    const auto pch = build.filePath("CMakeFiles/EV3Program.dir/cmake_pch.hxx.gch");
    if (QFileInfo::exists(bridgeSource) &&
        (!QFileInfo::exists(bridgeObject) ||
         QFileInfo(bridgeSource).lastModified() > QFileInfo(bridgeObject).lastModified()))
        if (!writeFile(bridgeObject, QCryptographicHash::hash(readFile(bridgeSource),
                                                           QCryptographicHash::Sha256).toHex()))
            return 97;
    if (!QFileInfo::exists(pch) && !writeFile(pch, "prepared common API header\n"))
        return 98;
    QByteArray input =
        readFile(project.value("wrapper").toString()) + project.value("flags").toString().toUtf8() +
        readFile(bridgeObject);
    for (const auto &file : project.value("extra").toString().split(';', Qt::SkipEmptyParts))
        input += readFile(file);
    const auto fingerprint = QCryptographicHash::hash(input, QCryptographicHash::Sha256).toHex();
    const auto digestPath = build.filePath("fake-build-input.sha256");
    if (QFileInfo::exists(binary) && readFile(digestPath) == fingerprint)
        return 0; // Ninja no-op.
    QByteArray elf(52, 0);
    elf.replace(0, 4,
                QByteArray("\x7f"
                           "ELF",
                           4));
    elf[4] = 1;
    elf[5] = 1;
    elf[6] = 1;
    qToLittleEndian<quint16>(2, reinterpret_cast<uchar *>(elf.data() + 16));
    qToLittleEndian<quint16>(40, reinterpret_cast<uchar *>(elf.data() + 18));
    qToLittleEndian<quint32>(0x05000200, reinterpret_cast<uchar *>(elf.data() + 36));
    qToLittleEndian<quint16>(32, reinterpret_cast<uchar *>(elf.data() + 42));
    elf += fingerprint;
    return writeFile(binary, elf) && writeFile(digestPath, fingerprint) ? 0 : 96;
}

QDateTime setOldTime(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadWrite), "generated file opens for mtime sentinel");
    check(file.setFileTime(QDateTime::fromSecsSinceEpoch(1600000000), QFileDevice::FileModificationTime),
          "mtime sentinel set");
    file.close();
    return QFileInfo(path).lastModified();
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.contains("-S") || args.contains("--build"))
        return fakeCmake(args);

    QTemporaryDir temporary(QDir::tempPath() + "/ev3 build cache 'XXXXXX");
    check(temporary.isValid(), "temporary project created");
    const QDir project(temporary.path());
    QCoreApplication::setOrganizationName("EV3StudioVerification");
    QCoreApplication::setApplicationName("BuildCacheTest");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, project.filePath("settings"));
    // The fake tool must find the same Qt DLLs as the original test on Windows.
    qputenv("PATH",
            (QCoreApplication::applicationDirPath() + QDir::listSeparator() + qEnvironmentVariable("PATH"))
                .toLocal8Bit());
    qputenv("INCLUDE", "EV3_BUILD_CACHE_TEST_NO_VISUAL_STUDIO_INIT");
    const auto tool = project.filePath(
#ifdef Q_OS_WIN
        "fake cmake.exe"
#else
        "fake cmake"
#endif
    );
    check(QFile::copy(QCoreApplication::applicationFilePath(), tool), "self-hosted CMake copied");
    {
        QFile overlay(tool);
        check(overlay.open(QIODevice::Append) && overlay.write("\nSTUDIO_CACHE_TOOL_VERSION=1\n") > 0,
              "test compiler gets an inert executable overlay marker");
    }
    check(QFile::setPermissions(tool, QFileInfo(tool).permissions() | QFile::ExeOwner | QFile::ExeGroup |
                                          QFile::ExeOther),
          "self-hosted CMake executable");
    const auto runtime = project.filePath("runtime"), source = project.filePath("main.cpp"),
               directory = project.filePath(".build");
    check(writeFile(runtime + "/ev3.h", "#pragma once\n"), "runtime header fixture written");
    check(writeFile(runtime + "/brick/CMakeLists.txt", "# cache test fixture\n"),
          "runtime CMake fixture written");
    check(writeFile(runtime + "/brick/bridge.c", "int es_emergency_brake_v1;\n"),
          "C bridge source fixture written");
    check(writeFile(runtime + "/vendor/c4ev3/include/sensor.h", "#define SENSOR_MODE 1\n"),
          "vendor header fixture written");
    check(writeFile(runtime + "/vendor/c4ev3/API/font.xbm", "static unsigned char glyph[] = {1};\n"),
          "compiled bitmap include fixture written");
    check(writeFile(source, "int main() { int answer=42; (void)answer; }\n"), "student source written");
    QSettings settings;
    settings.setValue("compiler/advancedCustom", true);
    settings.setValue("compiler/armUseWsl", false);
    settings.setValue("compiler/arm", tool);
    settings.setValue("compiler/armC", tool);
    settings.setValue("compiler/cmake", tool);
    settings.setValue("compiler/ninja", tool);
    settings.setValue("runtime/path", runtime);
    settings.sync();
    studio::BuildManager manager;
    manager.setDeveloperCompilerOverride(true);
    int completions = 0, setupRequests = 0;
    bool success = false;
    QString executable, output;
    QObject::connect(&manager, &studio::BuildManager::output, &manager,
                     [&](const QString &text) { output += text; });
    QObject::connect(&manager, &studio::BuildManager::brickToolchainSetupRequired, &manager,
                     [&](const QString &, const QString &) { ++setupRequests; });
    QObject::connect(&manager, &studio::BuildManager::installationIncomplete, &manager,
                     [&](const QString &) { ++setupRequests; });
    QObject::connect(&manager, &studio::BuildManager::finished, &manager,
                     [&](bool ok, const QString &path, studio::BuildManager::Target target) {
                         ++completions;
                         success = ok;
                         executable = path;
                         check(target == studio::BuildManager::Brick, "completion retains ARM target");
                     });
    auto run = [&](bool expected) {
        const int before = completions;
        output.clear();
        manager.build(source, directory, studio::BuildManager::Brick);
        QElapsedTimer timer;
        timer.start();
        while (completions == before && timer.elapsed() < 15000) {
            app.processEvents();
            QThread::msleep(2);
        }
        if (completions != before + 1 || success != expected)
            qCritical().noquote() << output;
        check(completions == before + 1, "exactly one completion per request");
        check(success == expected, "process result is reported accurately");
        check(!manager.busy(), "build manager returns idle");
        check(setupRequests == 0, "native fake configuration never requests WSL or installation");
    };
    const QDir build(directory);
    const auto wrapper = build.filePath("student_wrapper.cpp"), binary = build.filePath("program.elf"),
               stamp = build.filePath("studio-configure.sha256");
    run(true);
    check(callCount(directory, "configure") == 1 && callCount(directory, "build") == 1,
          "first request configures and builds");
    check(executable == binary && readFile(binary).startsWith(QByteArray("\x7f"
                                                                         "ELF",
                                                                         4)),
          "ARM result uses expected path");
    check(readFile(stamp).size() == 64, "successful configure records digest");
    const auto bridgeObject = build.filePath("CMakeFiles/EV3Program.dir/bridge.c.o"),
               pch = build.filePath("CMakeFiles/EV3Program.dir/cmake_pch.hxx.gch"),
               inputsStamp = build.filePath("studio-build-inputs.json");
    check(QFileInfo::exists(bridgeObject) && QFileInfo::exists(pch),
          "first build creates bridge object and PCH");
    const auto inputs = QJsonDocument::fromJson(readFile(inputsStamp)).object();
    check(inputs.value("schemaVersion").toInt() == 1 &&
              inputs.value("sources").toObject().contains("brick/bridge.c") &&
              inputs.value("sources").toObject().contains("vendor/c4ev3/include/sensor.h") &&
              inputs.value("sources").toObject().contains("vendor/c4ev3/API/font.xbm"),
          "input manifest records bridge and recursive vendor source/bitmap hashes");
    const auto bridgeObjectTime = QFileInfo(bridgeObject).lastModified(),
               pchTime = QFileInfo(pch).lastModified();
    const auto wrapperBytes = readFile(wrapper), originalBinary = readFile(binary);
    const auto wrapperTime = setOldTime(wrapper), binaryTime = setOldTime(binary);
    run(true);
    check(callCount(directory, "configure") == 1 && callCount(directory, "build") == 2,
          "unchanged request skips configure");
    check(readFile(wrapper) == wrapperBytes && QFileInfo(wrapper).lastModified() == wrapperTime,
          "unchanged wrapper retains bytes and mtime");
    check(readFile(binary) == originalBinary && QFileInfo(binary).lastModified() == binaryTime,
          "Ninja no-op keeps binary and mtime");
    check(calls(directory).last().toObject().value("hadBinary").toBool(),
          "binary exists before repeated build starts");

    check(writeFile(source, "int main() { int answer=43; (void)answer; }\n"), "student source changed");
    run(true);
    check(callCount(directory, "configure") == 1 && callCount(directory, "build") == 3,
          "source edit rebuilds without configure");
    check(readFile(wrapper) != wrapperBytes && readFile(binary) != originalBinary,
          "source edit reaches wrapper and binary");
    check(QFileInfo(bridgeObject).lastModified() == bridgeObjectTime &&
              QFileInfo(pch).lastModified() == pchTime,
          "ordinary student edit retains prepared runtime object and PCH");
    settings.setValue("compiler/armFlags", "-fno-omit-frame-pointer");
    settings.sync();
    run(true);
    check(callCount(directory, "configure") == 2, "changed compiler flags invalidate configure cache");
    const auto helper = project.filePath("helper file.cpp");
    check(writeFile(helper, "int helper() { return 1; }\n"), "extra source written");
    manager.setAdditionalSources({helper});
    run(true);
    check(callCount(directory, "configure") == 3, "changed source list invalidates configure cache");
    check(writeFile(helper, "int helper() { return 2; }\n"), "extra source content changed");
    const auto beforeExtra = readFile(binary);
    run(true);
    check(callCount(directory, "configure") == 3 && readFile(binary) != beforeExtra,
          "extra source content rebuilds without configure");

    const auto oldStamp = readFile(stamp), binaryBeforeConfigureFailure = readFile(binary);
    settings.setValue("compiler/armFlags", "-fno-omit-frame-pointer -DFLAG_CHANGE=1");
    settings.sync();
    check(writeFile(build.filePath("fail-configure"), "fail\n"), "configure failure enabled");
    const int buildsBefore = callCount(directory, "build");
    run(false);
    check(callCount(directory, "configure") == 4 && callCount(directory, "build") == buildsBefore,
          "configure failure prevents build");
    check(!QFileInfo::exists(stamp), "failed configure leaves no reusable success digest");
    check(readFile(binary) == binaryBeforeConfigureFailure,
          "failed configure preserves previous ARM artifact");
    check(QFile::remove(build.filePath("fail-configure")), "configure failure cleared");
    settings.setValue("compiler/armFlags", "-fno-omit-frame-pointer");
    settings.sync();
    run(true);
    check(callCount(directory, "configure") == 5,
          "restoring successful flags still reconfigures after failed configure");
    check(readFile(stamp) == oldStamp, "restored flags are cached only after successful reconfiguration");
    settings.setValue("compiler/armFlags", "-fno-omit-frame-pointer -DFLAG_CHANGE=1");
    settings.sync();
    run(true);
    check(callCount(directory, "configure") == 6, "failed new configuration was never cached");
    check(readFile(stamp) != oldStamp, "retry caches only the successful new configuration");

    const auto lastGood = readFile(binary);
    check(writeFile(build.filePath("fail-build"), "fail\n"), "build failure enabled");
    run(false);
    check(output.trimmed().endsWith("lesson.bp:7:5: fatal error: missing header"),
          "the first diagnostic stays visible below trailing Ninja jobs");
    check(callCount(directory, "configure") == 6, "build failure does not require reconfigure");
    check(QFileInfo::exists(binary) && readFile(binary) == lastGood,
          "failed build preserves previous artifact but reports failure");
    check(QFile::remove(build.filePath("fail-build")), "build failure cleared");
    run(true);
    check(!output.contains("missing header"), "a successful retry clears previous diagnostics");
    check(callCount(directory, "configure") == 6, "retry after build failure reuses configuration");
    check(QFile::remove(build.filePath("build.ninja")), "generated Ninja project removed");
    run(true);
    check(callCount(directory, "configure") == 7, "missing Ninja project forces configure");
    check(writeFile(runtime + "/brick/CMakeLists.txt", "# changed runtime CMake configuration\n"),
          "runtime build rules changed");
    run(true);
    check(callCount(directory, "configure") == 8, "runtime CMake change invalidates configure digest");

    // Simulate extracting a runtime update over a project built later than the archive timestamp.
    const auto beforeBridgeUpdate = readFile(binary), oldBridgeObject = readFile(bridgeObject);
    const auto bridgePath = runtime + "/brick/bridge.c";
    const auto beforeBridgeSize = QFileInfo(bridgePath).size();
    check(writeFile(bridgePath, "int es_emergency_brake_v2;\n"), "C bridge source updated in place");
    check(QFileInfo(bridgePath).size() == beforeBridgeSize, "bridge update preserves file length");
    setOldTime(bridgePath);
    check(QFileInfo(bridgePath).lastModified() < QFileInfo(bridgeObject).lastModified(),
          "updated archive source is older than cached bridge object");
    check(writeFile(build.filePath("student-note.txt"), "preserve student data\n"),
          "unrelated file in build directory written");
    run(true);
    check(callCount(directory, "configure") == 9,
          "older same-size C bridge content invalidates generated build metadata");
    check(readFile(bridgeObject) != oldBridgeObject && readFile(binary) != beforeBridgeUpdate,
          "new C bridge is actually rebuilt and reaches binary despite older mtime");
    check(output.contains("Обновляем кэш ARM-сборки"), "runtime refresh is explained once");
    check(readFile(build.filePath("student-note.txt")) == "preserve student data\n" &&
              QFileInfo::exists(wrapper) && QFileInfo::exists(build.filePath("studio_ports.h")),
          "runtime invalidation preserves unrelated files and generated student inputs");
    const auto afterBridgeUpdate = readFile(binary), bridgeStamp = readFile(inputsStamp);
    const auto stableObjectTime = setOldTime(bridgeObject), stablePchTime = setOldTime(pch),
               stableBinaryTime = setOldTime(binary);
    // Timestamp-only changes never invalidate content; keep bridge source older than the object.
    setOldTime(bridgePath);
    run(true);
    check(callCount(directory, "configure") == 9 && readFile(inputsStamp) == bridgeStamp,
          "updated runtime subsequently reuses its content manifest");
    check(readFile(binary) == afterBridgeUpdate && QFileInfo(binary).lastModified() == stableBinaryTime &&
              QFileInfo(bridgeObject).lastModified() == stableObjectTime &&
              QFileInfo(pch).lastModified() == stablePchTime,
          "stable runtime remains a complete no-op including object and PCH timestamps");

    const auto vendorPath = runtime + "/vendor/c4ev3/include/sensor.h";
    check(writeFile(vendorPath, "#define SENSOR_MODE 2\n"), "recursive vendor header updated in place");
    setOldTime(vendorPath);
    run(true);
    check(callCount(directory, "configure") == 10, "older vendor header invalidates runtime objects");
    check(writeFile(runtime + "/vendor/c4ev3/API/added.c", "int newly_added_api;\n"),
          "new vendor compilation source added");
    run(true);
    check(callCount(directory, "configure") == 11, "new runtime source invalidates configuration");
    check(QFile::remove(runtime + "/vendor/c4ev3/API/added.c"), "runtime source removed");
    run(true);
    check(callCount(directory, "configure") == 12, "removed runtime source invalidates configuration");

    auto toolBytes = readFile(tool);
    check(toolBytes.endsWith("\nSTUDIO_CACHE_TOOL_VERSION=1\n"), "compiler overlay marker intact");
    toolBytes[toolBytes.size() - 2] = '2';
    const auto toolTime = setOldTime(tool);
    check(writeFile(tool, toolBytes), "same-path compiler entry point updated");
    setOldTime(tool);
    check(QFileInfo(tool).lastModified() == toolTime, "compiler update preserves mtime and size");
    run(true);
    check(callCount(directory, "configure") == 13,
          "same-path same-size old-dated tool update invalidates objects and configuration");
    run(true);
    check(callCount(directory, "configure") == 13, "updated compiler subsequently reuses its cache");

    // Migration from a pre-content-manifest cache must discard its stale objects once.
    check(QFile::remove(inputsStamp), "previous-version build lacks a content manifest");
    run(true);
    check(callCount(directory, "configure") == 14, "old project cache migrates through one clean configure");
    run(true);
    check(callCount(directory, "configure") == 14, "migrated project remains incremental");
    check(writeFile(runtime + "/vendor/c4ev3/API/font.xbm", "static unsigned char glyph[] = {2};\n"),
          "compiled XBM font data updated with equal length");
    setOldTime(runtime + "/vendor/c4ev3/API/font.xbm");
    run(true);
    check(callCount(directory, "configure") == 15, "old-dated compiled font data invalidates runtime");
    run(true);
    check(callCount(directory, "configure") == 15, "unchanged compiled font data reuses cache");
    qInfo() << checks << "build cache checks passed";
}
