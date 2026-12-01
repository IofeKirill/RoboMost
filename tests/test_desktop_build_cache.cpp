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
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QDebug>

namespace studio {
struct BuildManagerCacheTestAccess {
    static void checkCompiler(BuildManager &manager, const QString &compiler,
                              const QString &source, const QString &directory) {
        manager.m_cancelled = false;
        manager.startDesktopCompilerCheck({{"compiler", compiler}, {"manifestSha256", QString(64, 'c')}},
                                           source, directory);
    }
    static bool verified(const BuildManager &manager) {
        return manager.m_verifiedDesktopDigest == QString(64, 'c');
    }
    static void buildPortable(BuildManager &manager, const QString &compiler, const QString &source,
                              const QStringList &runtimeSources, const QString &runtime, const QString &directory) {
        manager.m_cancelled = false;
        manager.m_bundleDigest = QString(64, 'a');
        manager.m_binary = QDir(directory).filePath("program.exe");
        manager.startDesktopBuild(compiler, QStringList{source} + runtimeSources, runtime, source,
                                  QDir(directory).filePath("studio_ports.h"), QFileInfo(source).absolutePath(),
                                  directory, QProcessEnvironment::systemEnvironment(), {}, true);
    }
};
}

namespace {
int checks = 0;
void check(bool ok, const char *message) {
    ++checks;
    if (!ok) qFatal("Desktop cache check failed: %s", message);
}
QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
bool write(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}
QString argument(const QStringList &args, const QString &key) {
    const auto index = args.indexOf(key);
    return index >= 0 && index + 1 < args.size() ? args[index + 1] : QString{};
}
QString prefixed(const QStringList &args, const QString &key) {
    for (const auto &arg : args) if (arg.startsWith(key)) return arg.mid(key.size());
    return {};
}
QByteArray escaped(QString path) {
    path.replace('$', "$$");
    path.replace(' ', "\\ ");
    path.replace('#', "\\#");
    return path.toUtf8();
}
int fakeCompiler(const QStringList &args) {
    for (const auto &arg : args)
        if (arg.startsWith("-print-")) {
            if (arg == "-print-prog-name=cc1plus")
                QTextStream(stdout) << qEnvironmentVariable("ROBOMOST_CACHE_TEST_BACKEND") << '\n';
            return 0;
        }
    const bool msvc = args.contains("/nologo");
    const bool compile = args.contains("-c") || args.contains("/c");
    QString source;
    for (const auto &arg : args)
        if (arg.endsWith(".cpp") && QFileInfo(arg).isFile()) source = arg;
    const auto output = msvc ? prefixed(args, compile ? "/Fo" : "/Fe:") : argument(args, "-o");
    if (output.isEmpty()) return 90;
    auto calls = QJsonDocument::fromJson(read("calls.json")).array();
    calls.append(QJsonObject{{"kind", compile ? "compile" : "link"}, {"source", source}});
    if (!write("calls.json", QJsonDocument(calls).toJson())) return 91;
    if (QFileInfo::exists("slow-compile") && compile) QThread::msleep(3000);
    if (QFileInfo::exists(compile ? "fail-compile" : "fail-link")) {
        write(output, "incomplete output must never be cached");
        return 23;
    }
    QByteArray input;
    QStringList dependencies;
    if (compile) {
        dependencies << source;
        const auto fixture = qEnvironmentVariable("ROBOMOST_CACHE_TEST_HEADER");
        if (!fixture.isEmpty() && QFileInfo::exists(fixture)) dependencies << fixture;
        const auto forced = msvc ? prefixed(args, "/FI") : argument(args, "-include");
        if (!forced.isEmpty()) dependencies << forced;
        for (const auto &file : dependencies) input += read(file);
        if (msvc) {
            QTextStream out(stdout);
            for (const auto &file : dependencies.mid(1)) out << "Note: including file: " << file << '\n';
            out.flush();
        } else {
            QByteArray dep("studio_object:");
            for (const auto &file : dependencies) dep += " \\\n " + escaped(file);
            dep += '\n';
            if (!write(argument(args, "-MF"), dep)) return 92;
        }
    } else {
        for (const auto &arg : args)
            if (arg.endsWith(".o") || arg.endsWith(".obj") || arg.endsWith("/desktop-prebuilt/runtime.a"))
                input += read(arg);
        if (output.contains("compiler-check.exe")) {
            QFile::remove(output);
            return QFile::copy(QCoreApplication::applicationFilePath(), output) ? 0 : 94;
        }
    }
    for (const auto &arg : args) if (arg.startsWith("-D")) input += arg.toUtf8();
    return write(output, QCryptographicHash::hash(input, QCryptographicHash::Sha256).toHex()) ? 0 : 93;
}
int count(const QString &directory, const QString &kind) {
    int total = 0;
    for (const auto &value : QJsonDocument::fromJson(read(directory + "/calls.json")).array())
        if (value.toObject().value("kind") == kind) ++total;
    return total;
}
void oldTime(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadWrite), "mtime sentinel opens");
    check(file.setFileTime(QDateTime::fromSecsSinceEpoch(1600000000), QFileDevice::FileModificationTime),
          "mtime sentinel applies");
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (QFileInfo(QCoreApplication::applicationFilePath()).fileName() == "compiler-check.exe") {
        QTextStream(stdout) << "EV3STUDIO_DESKTOP_CPP17_OK\n";
        return 0;
    }
    const auto args = app.arguments();
    if (args.contains("-c") || args.contains("/c") || args.contains("-o") ||
        args.filter("-print-").size() || !prefixed(args, "/Fe:").isEmpty()) return fakeCompiler(args);
    QTemporaryDir temporary;
    check(temporary.isValid(), "private project directory available");
    const QDir project(temporary.path());
    QCoreApplication::setOrganizationName("RoboMostVerification");
    QCoreApplication::setApplicationName("DesktopCacheTest-" + QFileInfo(temporary.path()).fileName());
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, project.filePath("settings"));
    qputenv("PATH", (QCoreApplication::applicationDirPath() + QDir::listSeparator() +
                     qEnvironmentVariable("PATH")).toLocal8Bit());
    qputenv("INCLUDE", "DESKTOP_CACHE_TEST_NO_VISUAL_STUDIO_INIT");
    const bool real = args.contains("--real");
    const auto source = project.filePath("ученик #$ 1/main.cpp"), runtime = project.filePath("runtime"),
               directory = project.filePath("build one"), helper = project.filePath("library/helper.cpp"),
               header = project.filePath("external includes/датчик #$ 1.hpp");
    check(write(source, "#include \"ev3.h\"\nint main() { Print(\"ready\"); return 0; }\n"), "source written");
    check(write(header, "#define EXTERNAL_VALUE 1\n"), "external header written");
    if (!real) {
        check(write(runtime + "/ev3.h", "#pragma once\n"), "runtime header written");
        for (const auto &name : {"runtime", "launcher", "screen", "screen_api", "extra_api", "device_config", "sensor_api"})
            check(write(runtime + '/' + name + ".cpp", "int fixture_" + QByteArray(name) + " = 1;\n"), "runtime unit written");
        qputenv("ROBOMOST_CACHE_TEST_HEADER", header.toUtf8());
        const auto backend = project.filePath("compiler sdk/backend.bin");
        check(write(backend, "compiler backend version 1\n"), "independent compiler backend written");
        oldTime(backend);
        qputenv("ROBOMOST_CACHE_TEST_BACKEND", backend.toUtf8());
    }
    QSettings settings;
    settings.setValue("compiler/advancedCustom", true);
    settings.setValue("runtime/path", real ? QString::fromUtf8(STUDIO_SOURCE_DIR) + "/runtime" : runtime);
    QString compiler = real ? QStringLiteral("/usr/bin/g++") : project.filePath(
#ifdef Q_OS_WIN
        "fake g++.exe"
#else
        "fake g++"
#endif
    );
    if (!real) {
        check(QFile::copy(QCoreApplication::applicationFilePath(), compiler), "fake compiler copied");
        check(QFile::setPermissions(compiler, QFileInfo(compiler).permissions() | QFile::ExeOwner |
            QFile::ExeGroup | QFile::ExeOther), "fake compiler executable");
    }
    settings.setValue("compiler/desktop", compiler);
    settings.sync();
    studio::BuildManager manager;
    manager.setDeveloperCompilerOverride(true);
    QString log, executable;
    int completions = 0;
    bool success = false;
    QObject::connect(&manager, &studio::BuildManager::output, &manager, [&](const QString &text) { log += text; });
    QObject::connect(&manager, &studio::BuildManager::finished, &manager,
        [&](bool ok, const QString &path, studio::BuildManager::Target target) {
            check(target == studio::BuildManager::Desktop, "completion preserves Desktop target");
            ++completions; success = ok; executable = path;
        });
    QStringList runtimeSources;
    for (const auto &name : {"runtime", "launcher", "screen", "screen_api", "extra_api", "device_config", "sensor_api"})
        runtimeSources << runtime + '/' + name + ".cpp";
    auto run = [&](const QString &buildDirectory, bool expected, bool cancel = false, bool selfCheck = false,
                   bool portable = false) {
        log.clear();
        const int before = completions;
        QElapsedTimer timer;
        timer.start();
        if (selfCheck)
            studio::BuildManagerCacheTestAccess::checkCompiler(manager, compiler, source, buildDirectory);
        else if (portable)
            studio::BuildManagerCacheTestAccess::buildPortable(manager, compiler, source, runtimeSources, runtime,
                                                              buildDirectory);
        else
            manager.build(source, buildDirectory, studio::BuildManager::Desktop);
        if (cancel) QTimer::singleShot(50, &manager, &studio::BuildManager::cancel);
        while (completions == before && timer.elapsed() < 120000) {
            app.processEvents();
            QThread::msleep(1);
        }
        if (success != expected || completions != before + 1) qCritical().noquote() << log;
        check(completions == before + 1, "exactly one completion");
        check(success == expected, "completion reports actual success");
        check(!manager.busy(), "manager returns idle");
        return timer.elapsed();
    };
    const auto cold = run(directory, true, false, real);
    if (real)
        check(log.count("Компиляция:") == 9,
              "actual initial smoke check and user build compile runtime seven times, not fourteen");
    const auto binary = executable;
    qputenv("force_s3tc_enable", "true");
    const auto warm = run(directory, true);
    check(log.contains("готовая программа"), "unchanged program uses certified ready binary");
    if (real) {
        check(studio::BuildManagerCacheTestAccess::verified(manager), "actual C++17 task self-check executed successfully");
        check(log.contains("готовая программа"), "repeat still reuses ready program after initial self-check");
        qInfo().noquote() << "Real GCC cold/warm milliseconds:" << cold << warm;
        check(write(source, "#include \"ev3.h\"\nint main() { Print(\"changed\"); return 0; }\n"), "student edited");
        const auto edit = run(directory, true);
        check(log.count("Компиляция:") == 1, "student edit recompiles one user unit, not seven runtime units");
        qInfo().noquote() << "Real GCC student edit milliseconds:" << edit;
        QProcess program;
        program.setWorkingDirectory(directory);
        program.start(executable, QStringList{});
        check(program.waitForFinished(10000) && program.exitStatus() == QProcess::NormalExit && !program.exitCode(),
              "real cached binary executes successfully");
        check(program.readAllStandardOutput().contains("changed"), "real cached binary has edited program");
        const auto sdk = project.filePath("external SDK"), library = project.filePath("static library");
        const auto librarySource = project.filePath("archive.cpp"), libraryObject = project.filePath("archive.o");
        check(write(librarySource, "int ArchiveValue() { return 42; }\n"), "real static library source written");
        QDir().mkpath(library);
        QProcess tools;
        tools.start(compiler, {"-c", librarySource, "-o", libraryObject});
        check(tools.waitForFinished(10000) && !tools.exitCode(), "real static library object compiled");
        tools.start("/usr/bin/ar", {"rcs", library + "/libstudent.a", libraryObject});
        check(tools.waitForFinished(10000) && !tools.exitCode(), "real static library archived");
        check(write(QFileInfo(source).absolutePath() + "/collision.hpp", "#define USER_INCLUDE_VALUE 42\n") &&
              write(sdk + "/collision.hpp", "#define USER_INCLUDE_VALUE 99\n"), "competing project/SDK headers written");
        check(write(source, "#include \"ev3.h\"\n#include \"collision.hpp\"\n"
                    "#if USER_INCLUDE_VALUE != 42\n#error wrong include precedence\n#endif\n"
                    "int ArchiveValue();\nint main() { std::cout << \"archive=\" << ArchiveValue() << std::endl; "
                    "return ArchiveValue() >= 42 ? 0 : 3; }\n"), "project uses a static library and its own preferred header");
        settings.setValue("compiler/desktopFlags", "-I \"../external SDK\" -L \"../static library\" -lstudent");
        settings.sync();
        run(directory, true);
        program.start(executable, QStringList{});
        check(program.waitForFinished(10000) && !program.exitCode() &&
              program.readAllStandardOutput().contains("archive=42"),
              "real linker resolves trailing static archive and project include precedes extra SDK include");
        check(write(librarySource, "int ArchiveValue() { return 43; }\n"), "static archive implementation changes without editing student");
        tools.start(compiler, {"-c", librarySource, "-o", libraryObject});
        check(tools.waitForFinished(10000) && !tools.exitCode(), "updated archive object compiled");
        tools.start("/usr/bin/ar", {"rcs", library + "/libstudent.a", libraryObject});
        check(tools.waitForFinished(10000) && !tools.exitCode(), "updated static archive written");
        oldTime(library + "/libstudent.a");
        run(directory, true);
        program.start(executable, QStringList{});
        check(program.waitForFinished(10000) && !program.exitCode() &&
              program.readAllStandardOutput().contains("archive=43"),
              "backdated archive resolved through relative-L invalidates previously ready binary");
        check(write(QFileInfo(source).absolutePath() + "/shared.hpp",
                    "#pragma once\nextern SharedValue<int> taskCounter;\nvoid Worker();\nint HelperStep();\n") &&
              write(QFileInfo(helper).absolutePath() + "/collision.hpp", "#define HELPER_STEP 2\n"),
              "named task helper has its own local header and shared declarations");
        check(write(helper, "#include \"shared.hpp\"\n#include \"collision.hpp\"\n"
                    "task Worker(){while(true)taskCounter=taskCounter.Get()+HELPER_STEP;}\n"
                    "int HelperStep(){return HELPER_STEP;}\n") &&
              write(source, "#include \"shared.hpp\"\n#include <thread>\nSharedValue<int> taskCounter{0};\n"
                    "int main(){startTask(Worker);while(taskCounter.Get()<100)std::this_thread::yield();"
                    "stopTask(Worker);int stopped=taskCounter.Get();startTask(Worker);"
                    "while(taskCounter.Get()==stopped)std::this_thread::yield();stopTask(Worker);"
                    "Print(HelperStep());}\n"), "real source uses handle-free tasks across translation units");
        manager.setAdditionalSources({helper});
        run(directory, true);
        program.start(executable, QStringList{});
        check(program.waitForFinished(10000) && !program.exitCode() &&
              program.readAllStandardOutput().trimmed() == "2",
              "BuildManager transforms helper tasks, preserves local includes, cancels CPU loops and supports implicit main return");
        run(directory, true);
        check(log.contains("готовая программа"), "transformed task program reuses a certified ready binary");
        check(write(QFileInfo(helper).absolutePath() + "/collision.hpp", "#define HELPER_STEP 3\n"),
              "prepared helper dependency changes");
        oldTime(QFileInfo(helper).absolutePath() + "/collision.hpp");
        run(directory, true);
        check(log.count("Компиляция:") == 1, "backdated helper header recompiles its transformed task unit only");
        program.start(executable, QStringList{});
        check(program.waitForFinished(10000) && !program.exitCode() &&
              program.readAllStandardOutput().trimmed() == "3", "cached transformed helper uses current header bytes");
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).removeRecursively();
        qInfo() << "PASS real Desktop cache checks:" << checks;
        return 0;
    }
    check(count(directory, "compile") == 8 && count(directory, "link") == 1, "cold builds eight units and warm invokes no compiler");
    const auto first = read(binary);
    check(write(source, "int main() { return 2; }\n"), "source changed");
    oldTime(source);
    run(directory, true);
    check(count(directory, "compile") == 9 && count(directory, "link") == 2, "older source mtime still recompiles only user unit");
    check(read(binary) != first, "changed program produces different binary");
    const auto secondDirectory = project.filePath("build two");
    run(secondDirectory, true);
    check(count(secondDirectory, "compile") == 1 && count(secondDirectory, "link") == 1,
          "second robot/project reuses seven shared runtime objects");
    check(write(header, "#define EXTERNAL_VALUE 2\n"), "external dependency changed");
    oldTime(header);
    run(directory, true);
    check(count(directory, "compile") == 17, "content change in external header invalidates all dependent objects");
    const auto beforeFailure = read(binary);
    check(write(source, "int main() { return 3; }\n") && write(directory + "/fail-compile", "1"), "compile failure prepared");
    run(directory, false);
    check(read(binary) == beforeFailure, "compile failure preserves previous binary without reporting it as current");
    QFile::remove(directory + "/fail-compile");
    run(directory, true);
    check(read(binary) != beforeFailure, "retry after compiler failure builds current source");
    check(write(source, "int main() { return 4; }\n") && write(directory + "/fail-link", "1"), "link failure prepared");
    run(directory, false);
    check(!QFileInfo::exists(directory + "/studio-desktop-program.json"), "failed link leaves no success proof");
    QFile::remove(directory + "/fail-link");
    run(directory, true);
    const int beforeTampering = count(directory, "link");
    check(write(binary, "corrupted ready binary"), "binary tampered");
    run(directory, true);
    check(count(directory, "link") == beforeTampering + 1, "binary integrity failure relinks cached objects");
    check(write(helper, "int helper() { return 7; }\n"), "helper source written");
    manager.setAdditionalSources({helper});
    run(directory, true);
    check(log.count("Компиляция:") == 1, "new helper compiles without rebuilding other units");
    const int beforeFlags = count(directory, "compile");
    settings.setValue("compiler/desktopFlags", "-DFLAG_VERSION=2");
    settings.sync();
    run(directory, true);
    check(count(directory, "compile") == beforeFlags + 9, "compiler flags invalidate all relevant units");
    const int beforeLocalHeader = count(directory, "compile");
    check(write(QFileInfo(source).absolutePath() + "/shadow.h", "#define SHADOWED 1\n"), "new possible shadow header added");
    run(directory, true);
    check(count(directory, "compile") == beforeLocalHeader + 2, "new local header invalidates user and helper without runtime rebuild");
    check(write(source, "int main() { return 5; }\n") && write(directory + "/slow-compile", "1"), "cancel fixture prepared");
    run(directory, false, true);
    QFile::remove(directory + "/slow-compile");
    run(directory, true);
    check(log.contains("Компиляция:"), "cancelled object was never certified");
    check(write(source, "int main() { return 6; }\n") && write(directory + "/slow-compile", "1"),
          "edit during compilation prepared");
    QTimer::singleShot(50, &manager, [&] { check(write(source, "int main() { return 7; }\n"),
                                               "original student source changes during wrapper build"); });
    run(directory, false);
    check(log.contains("изменились во время сборки"), "concurrent source edit rejects outdated wrapper");
    QFile::remove(directory + "/slow-compile");
    run(directory, true);
    check(write(helper, "int helper() { return 8; }\n") && write(directory + "/slow-compile", "1"),
          "helper edit during transformed compilation prepared");
    QTimer::singleShot(50, &manager, [&] { check(write(helper, "int helper() { return 9; }\n"),
                                               "original helper changes during its transformed build"); });
    run(directory, false);
    check(log.contains("изменились во время сборки"), "concurrent helper edit rejects outdated generated task unit");
    QFile::remove(directory + "/slow-compile");
    run(directory, true);
    const int beforeBackend = count(directory, "compile");
    const auto backend = qEnvironmentVariable("ROBOMOST_CACHE_TEST_BACKEND");
    check(write(backend, "compiler backend version 2\n"), "compiler backend changed with equal byte length");
    oldTime(backend);
    run(directory, true);
    check(count(directory, "compile") == beforeBackend + 9,
          "backdated backend content change invalidates objects independently of compiler driver");
    // Exercise native MSVC argument/dependency parsing as a separate driver fixture.
    const auto msvc = project.filePath("cl.exe");
    check(QFile::copy(compiler, msvc), "fake MSVC copied");
    check(QFile::setPermissions(msvc, QFileInfo(msvc).permissions() | QFile::ExeOwner), "fake MSVC executable");
    settings.setValue("compiler/desktop", msvc);
    settings.setValue("compiler/desktopFlags", "");
    settings.sync();
    const auto msvcDirectory = project.filePath("msvc build");
    run(msvcDirectory, true);
    run(msvcDirectory, true);
    check(count(msvcDirectory, "compile") == 9 && count(msvcDirectory, "link") == 1,
          "MSVC /showIncludes supports ready binary reuse");
    check(write(header, "#define EXTERNAL_VALUE 3\n"), "MSVC external header changed");
    oldTime(header);
    run(msvcDirectory, true);
    check(count(msvcDirectory, "compile") == 18, "MSVC external header content invalidates objects");
    settings.setValue("compiler/desktop", compiler);
    settings.sync();
    qputenv("ROBOMOST_CACHE_TEST_SELF_CHECK", "new-toolchain-check");
    const auto selfCheckDirectory = project.filePath("self-check user program");
    run(selfCheckDirectory, true, false, true);
    check(studio::BuildManagerCacheTestAccess::verified(manager), "compiler self-check executes before continuing user build");
    check(count(selfCheckDirectory, "compile") == 2,
          "user and helper compile after self-check while all seven runtime objects are reused");
    run(selfCheckDirectory, true);
    check(log.contains("готовая программа"), "post-check user program reuses ready executable");
    const auto checkDirectory = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
        .filePath("toolchain-checks/" + QString(64, 'c'));
    check(write(checkDirectory + "/slow-compile", "1"), "slow first-start compiler check prepared");
    qputenv("ROBOMOST_CACHE_TEST_SELF_CHECK", "cancel-new-toolchain-check");
    run(selfCheckDirectory, false, true, true);
    QFile::remove(checkDirectory + "/slow-compile");
    run(selfCheckDirectory, true, false, true);
    check(studio::BuildManagerCacheTestAccess::verified(manager), "compiler check can restart after cancellation");

    const auto portableDirectory = project.filePath("prebuilt runtime build");
    const auto archive = runtime + "/desktop-prebuilt/runtime.a";
    auto digest = [](const QByteArray &bytes) {
        return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    };
    QJsonObject inputs;
    inputs["ev3.h"] = digest(read(runtime + "/ev3.h"));
    for (const auto &file : runtimeSources)
        inputs[QFileInfo(file).fileName()] = digest(read(file));
    const QByteArray archiveBytes = "fixture runtime archive";
    const QJsonObject archiveProof{{"format", "robomost-desktop-runtime"}, {"schemaVersion", 1},
        {"toolchainSha256", QString(64, 'a')}, {"windowsSmoke", true},
        {"compileFlags", QJsonArray{"-std=c++17", "-O0", "-g0", "-pthread"}},
        {"archiveSha256", digest(archiveBytes)}, {"inputs", inputs}};
    check(write(archive, archiveBytes) &&
          write(runtime + "/desktop-prebuilt/proof.json", QJsonDocument(archiveProof).toJson()) &&
          write(portableDirectory + "/studio_ports.h", "#pragma once\n"), "prebuilt runtime fixture written");
    run(portableDirectory, true, false, false, true);
    check(log.count("Компиляция:") == 1, "verified bundled runtime compiles only the student unit");
    const auto archivedProgram = read(executable);
    run(portableDirectory, true, false, false, true);
    check(log.contains("готовая программа"), "bundled runtime reuses the linked program");
    check(write(archive, "changed runtime archive"), "archive modified without updating its proof");
    oldTime(archive);
    run(portableDirectory, true, false, false, true);
    check(log.count("Компиляция:") == 8 && read(executable) != archivedProgram,
          "changed archive cannot be linked or reuse the previously linked program");
    check(write(archive, archiveBytes) && write(runtime + "/ev3.h", "#pragma once\n#define CHANGED 1\n"),
          "archive restored and its source header changed");
    run(portableDirectory, true, false, false, true);
    check(log.count("Компиляция:") == 8, "changed runtime input falls back to compiling the runtime sources");
    QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).removeRecursively();
    qInfo() << "PASS Desktop cache checks:" << checks << "cold/warm fixture ms:" << cold << warm;
    return 0;
}
