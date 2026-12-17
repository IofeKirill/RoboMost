#include "arduino/ArduinoToolchain.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QSettings>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QPointer>
#include <functional>
#include <memory>

using studio::arduino::ArduinoToolchain;

static bool writeFile(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

// Run a copy of this test executable as a deterministic CLI transport peer.
// It models Windows' refusal to export an output file onto itself, records
// argument boundaries, and never accesses a physical serial device.
static int cliContractPeer(const QStringList &arguments) {
    const auto option = [&](const QString &name) {
        const int index = arguments.indexOf(name);
        return index >= 0 && index + 1 < arguments.size() ? arguments.at(index + 1) : QString();
    };
    QFile configuration(option("--config-file"));
    if (!configuration.open(QIODevice::ReadOnly)) return 80;
    const auto settings = QJsonDocument::fromJson(configuration.readAll()).object();
    if (!settings.value("robomostCliContractPeer").toBool()) return 81;
    const QString operation = arguments.contains("compile") ? "compile" : arguments.contains("upload") ? "upload"
        : arguments.contains("monitor") ? "monitor" : QString();
    QJsonArray recorded;
    for (const auto &argument : arguments) recorded.append(argument);
    QFile log(settings.value("log").toString());
    if (!log.open(QIODevice::WriteOnly | QIODevice::Append)) return 82;
    log.write(QJsonDocument(QJsonObject{{"operation", operation}, {"arguments", recorded}}).toJson(QJsonDocument::Compact) + '\n');
    log.close();
    QTextStream out(stdout);
    if (operation == "compile") {
        const QString build = option("--build-path"), exported = option("--output-dir");
        if (!exported.isEmpty() && QDir(build).absolutePath() == QDir(exported).absolutePath()) {
            out << "{\"error\":\"sketch.ino.eep and sketch.ino.eep are the same file\"}\n";
            return 83;
        }
        if (!settings.value("suppressArtifacts").toBool()) {
            const QString name = QFileInfo(arguments.last()).fileName();
            if (!QDir().mkpath(build) || !writeFile(QDir(build).filePath(name + ".ino.elf"), "test ELF\n")
                || !writeFile(QDir(build).filePath(name + ".ino.hex"), ":00000001FF\n")
                || !writeFile(QDir(build).filePath(name + ".ino.eep"), ":00000001FF\n")) return 84;
        }
    } else if (operation == "upload") {
        if (!QFileInfo(option("--input-file")).isFile() || option("--port").isEmpty()) return 85;
    } else if (operation == "monitor") {
        out << "Test serial message\n";
        return 0;
    } else return 86;
    out << "{\"contractPeer\":true}\n";
    return 0;
}

static QList<QJsonObject> recordedCliCalls(const QString &path) {
    QFile input(path);
    QList<QJsonObject> calls;
    if (!input.open(QIODevice::ReadOnly)) return calls;
    for (const auto &line : input.readAll().split('\n')) {
        const auto call = QJsonDocument::fromJson(line).object();
        if (!call.isEmpty()) calls.append(call);
    }
    return calls;
}
static bool copyTree(const QString &source, const QString &destination) {
    if (!QDir().mkpath(destination)) return false;
    QDirIterator files(source, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    const QDir root(source);
    while (files.hasNext()) {
        const QString sourcePath = files.next();
        const QString target = QDir(destination).filePath(root.relativeFilePath(sourcePath));
        if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !QFile::copy(sourcePath, target)) return false;
    }
    return true;
}

static void writableTree(const QString &directory, bool writable) {
    const auto update = [writable](const QString &path) {
        auto permissions = QFileInfo(path).permissions();
        if (writable) permissions |= QFile::WriteOwner | QFile::ReadOwner;
        else permissions &= ~(QFile::WriteOwner | QFile::WriteGroup | QFile::WriteOther);
        QFile::setPermissions(path, permissions);
    };
    if (writable) update(directory);
    QDirIterator entries(directory, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    QStringList paths;
    while (entries.hasNext()) paths.append(entries.next());
    for (const auto &path : paths) update(path);
    if (!writable) update(directory);
}

struct Result { bool received = false, success = false; QString operation; QJsonObject value; };
static Result awaitOperation(ArduinoToolchain &tool, const std::function<bool()> &start, int timeout = 180000) {
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    Result result;
    const auto connection = QObject::connect(&tool, &ArduinoToolchain::completed, &loop,
        [&](const QString &operation, bool success, const QJsonObject &value) {
            result = {true, success, operation, value}; loop.quit();
        });
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&] { tool.stop(); loop.quit(); });
    deadline.start(timeout);
    start();
    if (!result.received) loop.exec();
    QObject::disconnect(connection);
    return result;
}

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    if (QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName() == "arduino-cli")
        return cliContractPeer(application.arguments().mid(1));
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("ArduinoToolchainTests");
    const auto temporaryBase = qEnvironmentVariable("ROBOMOST_TEST_TMP_ROOT", QCoreApplication::applicationDirPath());
    QTemporaryDir temporary(QDir(temporaryBase).filePath("arduino-toolchain-XXXXXX"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.filePath("settings"));
    QStandardPaths::setTestModeEnabled(true);
    QTextStream out(stdout), err(stderr);
    int failures = 0;
    auto expect = [&](bool condition, const QString &description) {
        if (!condition) { ++failures; err << "FAIL: " << description << '\n'; }
    };
    QString sdk = qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");
    if (argc > 1) sdk = QString::fromLocal8Bit(argv[1]);
    if (sdk.isEmpty()) { out << "SKIP: set ROBOMOST_ARDUINO_SDK to run real AVR compilation checks.\n"; return 77; }
    ArduinoToolchain tool;
    if (!tool.configureSdk(sdk)) { err << tool.errorString() << '\n'; return 1; }
    expect(ArduinoToolchain::fqbn("nano-old") == "arduino:avr:nano:cpu=atmega328old", "classic Nano old loader profile");
    expect(ArduinoToolchain::fqbn("nano33").isEmpty(), "unsupported Nano cannot masquerade as classic Nano");
    expect(temporary.isValid(), "temporary source workspace");
    const QString sketch = temporary.filePath("multi_file_sketch");
    QDir().mkpath(sketch);
    expect(writeFile(QDir(sketch).filePath("helper.h"), "#pragma once\nint userValue();\n"), "write helper header");
    expect(writeFile(QDir(sketch).filePath("helper.cpp"), "#include \"helper.h\"\nint userValue() { return 17; }\n"), "write helper translation unit");
    const QByteArray source = "#include <Servo.h>\n#include <Wire.h>\n#include \"helper.h\"\nServo actuator;\nvoid setup(){actuator.attach(9); pinMode(13, OUTPUT);}\nvoid loop(){actuator.write(userValue()); digitalWrite(13,HIGH); delay(2);digitalWrite(13,LOW);delay(2);}\n";
    expect(writeFile(QDir(sketch).filePath("multi_file_sketch.ino"), source), "write test sketch");
    for (const QString &board : QStringList{"uno", "nano", "nano-old", "mega"}) {
        const QString build = temporary.filePath("build-" + board);
        const auto result = awaitOperation(tool, [&] { return tool.compile(sketch, board, build, {"Servo@1.3.0"}); });
        expect(result.received && result.success, "real AVR compile " + board + ": " + result.value.value("error").toString());
        expect(QFileInfo(result.value.value("elf").toString()).size() > 0, "real ELF " + board);
        expect(QFileInfo(result.value.value("hex").toString()).size() > 0, "real HEX " + board);
        expect(QFileInfo(QDir(build).filePath("multi_file_sketch.ino.eep")).isFile(), "EEP generated directly in build path without self-export " + board);
        expect(result.value.value("fqbn").toString() == ArduinoToolchain::fqbn(board), "same selected board " + board);
        expect(QFileInfo(QDir(build).filePath("robomost-build.json")).isFile(), "build identity " + board);
        out << "Compiled " << board << ": " << result.success << '\n'; out.flush();
    }

    // Exercise the same service path on every host, including the Windows-only
    // self-copy failure, then capture a verified upload without opening a port.
    const QString contractSdk = temporary.filePath(QString::fromUtf8("Проверочный SDK с пробелами"));
    const QString contractLog = temporary.filePath("cli-contract.jsonl");
    const QString contractConfig = QDir(contractSdk).filePath("arduino-cli.yaml");
    QDir().mkpath(QDir(contractSdk).filePath("bin"));
    const QString peerPath = QDir(contractSdk).filePath("bin/arduino-cli"
#ifdef Q_OS_WIN
        ".exe"
#endif
    );
    expect(QFile::copy(QCoreApplication::applicationFilePath(), peerPath), "stage independent CLI contract peer");
    QFile::setPermissions(peerPath, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const QJsonObject peerSettings{{"robomostCliContractPeer", true}, {"log", contractLog}};
    expect(writeFile(contractConfig, QJsonDocument(peerSettings).toJson()), "write contract peer config");
    // A copied Windows test executable still needs the parent test's Qt DLLs.
    const QByteArray originalPath = qgetenv("PATH");
    qputenv("PATH", QDir::toNativeSeparators(QCoreApplication::applicationDirPath()).toLocal8Bit()
             + QDir::listSeparator().toLatin1() + originalPath);
    expect(tool.configureSdk(contractSdk), "select isolated CLI contract SDK");
    const QString contractBuild = temporary.filePath(QString::fromUtf8("Сборка с пробелами"));
    const auto contractCompile = awaitOperation(tool, [&] { return tool.compile(sketch, "uno", contractBuild); });
    expect(contractCompile.received && contractCompile.success, "compile succeeds when Windows rejects identical build/export directories");
    auto contractCalls = recordedCliCalls(contractLog);
    expect(contractCalls.size() == 1, "one CLI compile invocation");
    if (!contractCalls.isEmpty()) {
        const auto arguments = contractCalls.first().value("arguments").toArray();
        expect(!arguments.contains("--output-dir"), "compile never exports artifacts onto their own build path");
        expect(arguments.contains(QDir(contractBuild).absolutePath()) && arguments.contains(QDir(sketch).absolutePath()), "Unicode and space-containing paths retain single argument boundaries");
    }
    const auto contractUpload = awaitOperation(tool, [&] { return tool.upload(sketch, "uno", "COM6", contractBuild); });
    expect(contractUpload.received && contractUpload.success, "verified current HEX reaches upload transport");
    contractCalls = recordedCliCalls(contractLog);
    expect(contractCalls.size() == 2, "upload starts exactly one CLI transport request");
    if (contractCalls.size() == 2) {
        const auto arguments = contractCalls.last().value("arguments").toArray();
        expect(contractCalls.last().value("operation") == "upload" && arguments.contains("COM6")
            && arguments.contains("arduino:avr:uno") && arguments.contains("--verify")
            && arguments.contains(contractCompile.value.value("hex")), "physical upload uses selected board, port, verification and exact compiled HEX");
    }
    const auto wrongBoardUpload = awaitOperation(tool, [&] { return tool.upload(sketch, "nano-old", "COM6", contractBuild); });
    expect(!wrongBoardUpload.success && recordedCliCalls(contractLog).size() == 2, "changed board is rejected before the uploader starts");
    expect(writeFile(contractCompile.value.value("hex").toString(), "changed firmware\n"), "change compiled transport artifact");
    const auto tamperedUpload = awaitOperation(tool, [&] { return tool.upload(sketch, "uno", "COM6", contractBuild); });
    expect(!tamperedUpload.success && recordedCliCalls(contractLog).size() == 2, "tampered HEX is rejected before the uploader starts");
    auto noArtifacts = peerSettings; noArtifacts.insert("suppressArtifacts", true);
    expect(writeFile(contractConfig, QJsonDocument(noArtifacts).toJson()), "make peer finish without new artifacts");
    const auto staleArtifacts = awaitOperation(tool, [&] { return tool.compile(sketch, "uno", contractBuild); });
    expect(staleArtifacts.received && !staleArtifacts.success
        && !QFileInfo(QDir(contractBuild).filePath("robomost-build.json")).exists(), "successful process without fresh ELF/HEX never reuses an earlier firmware");
    expect(writeFile(contractConfig, QJsonDocument(peerSettings).toJson()), "restore normal contract peer");
    QByteArray monitorMessage;
    const auto monitorConnection = QObject::connect(&tool, &ArduinoToolchain::monitorData, &application,
        [&](const QByteArray &message) { monitorMessage += message; });
    const auto contractMonitor = awaitOperation(tool, [&] {
        const bool started = tool.startMonitor("COM6", 9600);
        expect(started && tool.monitoring(), "monitoring state is observable before async monitor completion");
        return started;
    });
    QObject::disconnect(monitorConnection);
    expect(contractMonitor.received && contractMonitor.success && monitorMessage.contains("Test serial message") && !tool.monitoring(), "serial transport forwards received data and releases monitor state");
    contractCalls = recordedCliCalls(contractLog);
    if (!contractCalls.isEmpty()) {
        const auto arguments = contractCalls.last().value("arguments").toArray();
        expect(arguments.contains("COM6") && arguments.contains("baudrate=9600"), "monitor uses selected port and baud rate");
    }
    qputenv("PATH", originalPath);
    expect(tool.configureSdk(sdk), "restore real SDK after transport contract checks");

    const auto libraries = awaitOperation(tool, [&] { return tool.listLibraries(); });
    expect(libraries.success && libraries.value.value("installed_libraries").toArray().size() >= 22, "official library JSON preserves installed package metadata");
    const auto boards = awaitOperation(tool, [&] { return tool.discoverBoards(); }, 20000);
    expect(boards.received && boards.success && boards.value.value("detected_ports").isArray(), "official board discovery JSON (no physical board required)");
    const auto wrongVersion = awaitOperation(tool, [&] { return tool.compile(sketch, "uno", temporary.filePath("wrong-version"), {"Servo@999.0.0"}); });
    expect(wrongVersion.received && !wrongVersion.success && !tool.busy(), "uninstalled locked library version refuses compilation");
    expect(writeFile(QDir(sketch).filePath("helper.cpp"), "#include \"helper.h\"\nint userValue() { return 18; }\n"), "change auxiliary source");
    const auto stale = awaitOperation(tool, [&] { return tool.upload(sketch, "uno", "/dev/robomost-nonexistent-test-port", temporary.filePath("build-uno")); });
    expect(stale.received && !stale.success && !tool.busy(), "changed auxiliary file rejects stale upload before physical transport");
    const QString localServo = temporary.filePath("local-servo");
    expect(copyTree(QDir(sdk).filePath("user/libraries/Servo"), localServo), "isolate selected library without changing SDK");
    const auto localLibrary = awaitOperation(tool, [&] { return tool.compile(sketch, "uno", temporary.filePath("local-library-build"), {localServo}); });
    expect(localLibrary.received && localLibrary.success, "compile exact locally selected library directory");
    QFile servoHeader(QDir(localServo).filePath("src/Servo.h"));
    expect(servoHeader.open(QIODevice::Append) && servoHeader.write("\n// local revision\n") > 0, "change only selected library source");
    servoHeader.close();
    const auto staleLibrary = awaitOperation(tool, [&] { return tool.upload(sketch, "uno", "/dev/robomost-nonexistent-test-port", temporary.filePath("local-library-build")); });
    expect(staleLibrary.received && !staleLibrary.success && !tool.busy(), "changed library source rejects stale upload before transport");
    expect(writeFile(QDir(sketch).filePath("multi_file_sketch.ino"), "void setup(){ missing_symbol; }\nvoid loop(){}\n"), "write invalid C++");
    const auto invalid = awaitOperation(tool, [&] { return tool.compile(sketch, "uno", temporary.filePath("invalid-build")); });
    expect(invalid.received && !invalid.success, "real compiler rejects invalid C++");
    expect(QJsonDocument(invalid.value).toJson().contains("missing_symbol"), "compiler diagnostics preserve source error");
    expect(!QFileInfo(temporary.filePath("invalid-build/robomost-build.json")).exists(), "failed compile has no upload identity");

    // Bundled distributions initialize in a worker and isolate all CLI writes
    // from the application folder, including a read-only Program Files layout.
    const QString bundleSource = qEnvironmentVariable("ROBOMOST_TEST_BUNDLED_SDK");
    if (!bundleSource.isEmpty()) {
        const QByteArray oldSdk = qgetenv("ROBOMOST_ARDUINO_SDK"), oldBundle = qgetenv("ROBOMOST_ARDUINO_BUNDLE"), oldState = qgetenv("ROBOMOST_ARDUINO_STATE_HOME");
        const QByteArray oldArduinoData = qgetenv("ARDUINO_DIRECTORIES_DATA"), oldArduinoUser = qgetenv("ARDUINO_DIRECTORIES_USER");
        QString mountedBundle = temporary.filePath(QString::fromUtf8("Приложение Arduino с пробелами"));
        expect(copyTree(bundleSource, mountedBundle), "stage exact bundled SDK under a Unicode path");
        writableTree(mountedBundle, false);
        const QString state = temporary.filePath(QString::fromUtf8("Личные данные Arduino"));
        qunsetenv("ROBOMOST_ARDUINO_SDK"); qputenv("ROBOMOST_ARDUINO_BUNDLE", mountedBundle.toUtf8()); qputenv("ROBOMOST_ARDUINO_STATE_HOME", state.toUtf8());
        qputenv("ARDUINO_DIRECTORIES_DATA", temporary.filePath("external-ide-data").toUtf8()); qputenv("ARDUINO_DIRECTORIES_USER", temporary.filePath("external-ide-user").toUtf8());
        QSettings().setValue("Arduino/sdkRoot", temporary.filePath("stale-deleted-sdk"));
        QElapsedTimer elapsed; elapsed.start();
        auto bundled = std::make_unique<ArduinoToolchain>();
        expect(elapsed.elapsed() < 1000, "first-start preparation does not block the GUI constructor");
        expect(bundled->usingBundledSdk() && (bundled->initializing() || bundled->available()), "stale external settings fall back to bundled SDK automatically");
        const auto firstLibraries = awaitOperation(*bundled, [&] { return bundled->listLibraries(); });
        out << "Bundled cold preparation and CLI list: " << elapsed.elapsed() << " ms\n"; out.flush();
        expect(firstLibraries.received && firstLibraries.success, "first library request waits for automatic SDK preparation: " + QString::fromUtf8(QJsonDocument(firstLibraries.value).toJson(QJsonDocument::Compact)));
        if (firstLibraries.received && firstLibraries.success) {
        expect(firstLibraries.value.value("installed_libraries").toArray().size() == 26, "all 26 bundled libraries are visible without installation or SDK selection");
        expect(!QFileInfo(temporary.filePath("external-ide-user")).exists() && !QFileInfo(temporary.filePath("external-ide-data")).exists(), "inherited Arduino IDE environment never redirects bundle writes");
        expect(bundled->userDirectory().startsWith(state) && bundled->configurationFile().startsWith(state), "user libraries and generated config stay in writable owned storage");
        QFile configFile(bundled->configurationFile());
        expect(configFile.open(QIODevice::ReadOnly), "generated relocatable config exists");
        const auto directories = QJsonDocument::fromJson(configFile.readAll()).object().value("directories").toObject();
        const QString cachedData = directories.value("data").toString();
        expect(cachedData.startsWith(state) && QFileInfo(QDir(cachedData).filePath("package_index.json")).isFile(), "core/tools and indexes have a writable owned cache");
        const QString testSketch = temporary.filePath("bundle_sketch"); QDir().mkpath(testSketch);
        const auto bundleSourceFile = QDir(testSketch).filePath("bundle_sketch.ino");
        const QByteArray servoSketch = "#include <Servo.h>\nServo arm;\nvoid setup(){arm.attach(9);}\nvoid loop(){arm.write(90);}\n";
        const auto bundleBuildPath = temporary.filePath("bundle-build");
        expect(writeFile(bundleSourceFile, servoSketch), "write bundled dependency sketch");
        const auto compileBundledSketch = [&] { return awaitOperation(*bundled, [&] { return bundled->compile(testSketch, "uno", bundleBuildPath); }); };
        const auto bundleCompile = compileBundledSketch();
        expect(bundleCompile.received && bundleCompile.success, "bundled SDK compiles real Uno + Servo after automatic setup: " + bundleCompile.value.value("error").toString());
        const auto reused = compileBundledSketch();
        expect(reused.success && reused.value.value("cached").toBool(), "unchanged Arduino sketch and implicitly resolved Servo reuse the verified firmware");
        auto editedSketch = servoSketch;
        editedSketch.replace("write(90)", "write(91)");
        expect(writeFile(bundleSourceFile, editedSketch), "edit only the sketch value");
        const auto editedBuild = compileBundledSketch();
        expect(editedBuild.success && !editedBuild.value.value("cached").toBool(), "changed sketch requires a fresh build");
        const QString ownedServo = QDir(bundled->userDirectory()).filePath("libraries/Servo/src/Servo.h");
        QFile modifiedLibrary(ownedServo);expect(modifiedLibrary.open(QIODevice::Append) && modifiedLibrary.write("\n// kept user revision\n") > 0, "modify user-owned library"); modifiedLibrary.close();
        const auto changedDependency = compileBundledSketch();
        expect(changedDependency.success && !changedDependency.value.value("cached").toBool(), "changed implicit library requires a fresh build");
        const QString customLibrary = QDir(bundled->userDirectory()).filePath("libraries/UserLocalLibrary"); QDir().mkpath(customLibrary);
        expect(writeFile(QDir(customLibrary).filePath("library.properties"), "name=User Local Library\nversion=1.0.0\narchitectures=*\n") && writeFile(QDir(customLibrary).filePath("UserLocalLibrary.h"), "#pragma once\n"), "add user library outside bundled sources");
        const QString userDirectory = bundled->userDirectory(), cache = cachedData;
        const auto sourceMarkerTime = QFileInfo(QDir(cachedData).filePath("../ready.json")).lastModified();
        bundled.reset();
        const QString cachedCompiler = QDir(cache).filePath("packages/arduino/tools/avr-gcc/7.3.0-atmel3.6.1-arduino7/bin/avr-g++"
#ifdef Q_OS_WIN
            ".exe"
#endif
        );
        expect(QFile::remove(cachedCompiler), "simulate a quarantined bundled compiler");
        const QString extraPlatform = QDir(cache).filePath("user-installed-platform.marker");
        expect(writeFile(extraPlatform, "keep user-installed platforms\n"), "stage later board-manager state");
        const QString relocated = temporary.filePath(QString::fromUtf8("Другая папка приложения"));
        expect(QDir().rename(mountedBundle, relocated), "move the complete read-only app SDK folder"); mountedBundle = relocated;
        qputenv("ROBOMOST_ARDUINO_BUNDLE", mountedBundle.toUtf8());
        elapsed.restart(); bundled = std::make_unique<ArduinoToolchain>();
        const auto movedLibraries = awaitOperation(*bundled, [&] { return bundled->listLibraries(); });
        expect(movedLibraries.success && movedLibraries.value.value("installed_libraries").toArray().size() ==
            firstLibraries.value.value("installed_libraries").toArray().size() + 1,
            "relocated app keeps bundled and user-installed libraries");
        expect(QFileInfo(cachedCompiler).isExecutable() && QFileInfo(extraPlatform).isFile(), "repair missing bundled tools without discarding later installed board-manager data");
        expect(bundled->userDirectory() == userDirectory, "moving the app never changes the user library root");
        QFile keptLibrary(ownedServo);expect(keptLibrary.open(QIODevice::ReadOnly) && keptLibrary.readAll().contains("kept user revision"), "bundle initialization never overwrites user-modified library sources");
        expect(QFileInfo(QDir(cache).filePath("../ready.json")).lastModified() == sourceMarkerTime, "moving the app reuses the verified SDK cache instead of copying it again");
        const auto relocatedCompile = awaitOperation(*bundled, [&] { return bundled->compile(testSketch, "nano-old", temporary.filePath("relocated-build"), {"Servo@1.3.0"}); });
        expect(relocatedCompile.success, "real compile works after relocating the application and regenerating paths");
        const QString localZip = temporary.filePath("test-library.zip");
        const auto zipBytes = QByteArray::fromBase64("UEsDBBQAAAAIAIdpcl2KsoP1jQAAAMAAAAAmAAAAUm9ib01vc3RUZXN0TGlicmFyeS9saWJyYXJ5LnByb3BlcnRpZXNljLEOwjAMRHd/RWaGqHxAJqZKRSDExOZGVhMptSvHrZS/J7AwMNwt9+4xrhQeMstVqrkn9ZryrKgNDtKahcPZD34A3C2J/lDraIUVM1sP/S2V2Igjhcs0utd4d5mrYSlo3emUFqX60XvYUHFR3FIY+0UZy1fhhEvzENFoEW3hZokUUGPKRtH2/g8neANQSwMEFAAAAAgAh2lyXb/aUI02AAAANAAAAC0AAABSb2JvTW9zdFRlc3RMaWJyYXJ5L3NyYy9Sb2JvTW9zdFRlc3RMaWJyYXJ5LmhTLihKTM9NVMjPS07lyszLycxLVcjMK1EIyk/K980vLglLzClN1dCsLkotKS3KUzAxsq7lAgBQSwECFAMUAAAACACHaXJdirKD9Y0AAADAAAAAJgAAAAAAAAAAAAAAgAEAAAAAUm9ib01vc3RUZXN0TGlicmFyeS9saWJyYXJ5LnByb3BlcnRpZXNQSwECFAMUAAAACACHaXJdv9pQjTYAAAA0AAAALQAAAAAAAAAAAAAAgAHRAAAAUm9ib01vc3RUZXN0TGlicmFyeS9zcmMvUm9ib01vc3RUZXN0TGlicmFyeS5oUEsFBgAAAAACAAIArwAAAFIBAAAAAA==");
        expect(writeFile(localZip, zipBytes), "stage internal test library ZIP");
        const auto zipInstalled = awaitOperation(*bundled, [&] { return bundled->installLibraryZip(localZip); });
        expect(zipInstalled.success, "official CLI installs a local ZIP into writable owned libraries: " + zipInstalled.value.value("error").toString());
        QDirIterator installedZipHeader(userDirectory, {"RoboMostTestLibrary.h"}, QDir::Files, QDirIterator::Subdirectories);
        expect(installedZipHeader.hasNext() && installedZipHeader.next().startsWith(userDirectory), "ZIP package installs into writable owned storage instead of the application SDK");
        expect(writeFile(QDir(testSketch).filePath("bundle_sketch.ino"), "#include <RoboMostTestLibrary.h>\nvoid setup(){pinMode(13,OUTPUT);digitalWrite(13,RoboMostValue()>0); }\nvoid loop(){}\n"), "use actual locally installed ZIP library");
        const auto zipCompiled = awaitOperation(*bundled, [&] { return bundled->compile(testSketch, "mega", temporary.filePath("zip-build"), {"RoboMost Test Library@1.0.0"}); });
        expect(zipCompiled.success, "real Mega build resolves the installed ZIP library and its exact version");

        }
        bundled.reset();
        {
            QEventLoop deletionLoop; QTimer deadline; deadline.setSingleShot(true);
            auto *doomed = new ArduinoToolchain; QPointer<ArduinoToolchain> tracked(doomed);
            QObject::connect(doomed, &ArduinoToolchain::sdkReady, &deletionLoop, [&,doomed](bool) { delete doomed; deletionLoop.quit(); });
            QObject::connect(&deadline, &QTimer::timeout, &deletionLoop, &QEventLoop::quit);
            doomed->listLibraries(); deadline.start(15000); deletionLoop.exec();
            expect(tracked.isNull(), "sdkReady listener can delete tool even with a deferred CLI request");
            if (tracked) delete tracked;
        }
        const QString damagedBundle = temporary.filePath("damaged-bundle");
        QDir().mkpath(QDir(damagedBundle).filePath("bin")); QDir().mkpath(QDir(damagedBundle).filePath("data"));
#ifdef Q_OS_WIN
        const QString hostCli = "bin/arduino-cli.exe";
#else
        const QString hostCli = "bin/arduino-cli";
#endif
        expect(QFile::copy(QDir(mountedBundle).filePath(hostCli), QDir(damagedBundle).filePath(hostCli)), "stage actual CLI for failed preparation regression");
        QFile originalManifest(QDir(mountedBundle).filePath("ROBOMOST_BUNDLED_SDK.json")); originalManifest.open(QIODevice::ReadOnly);
        auto damaged = QJsonDocument::fromJson(originalManifest.readAll()).object(); QJsonArray damagedFiles;
        for (const auto &entry : damaged.value("files").toArray()) if (entry.toObject().value("path").toString() == hostCli) damagedFiles.append(entry);
        damagedFiles.append(QJsonObject{{"path","data/corrupt.txt"},{"size",3},{"sha256",QString(64,'0')},{"executable",false}});
        damaged["files"] = damagedFiles; damaged["bundleId"] = QString(64,'d');
        expect(writeFile(QDir(damagedBundle).filePath("data/corrupt.txt"), "bad") && writeFile(QDir(damagedBundle).filePath("ROBOMOST_BUNDLED_SDK.json"), QJsonDocument(damaged).toJson()), "prepare wrong checksum without altering real bundle");
        ArduinoToolchain broken; // It initially selects the good auto bundle.
        if (broken.initializing()) awaitOperation(broken, [&] { return broken.listLibraries(); });
        expect(broken.configureSdk(damagedBundle), "begin verification of damaged bundle");
        const auto rejected = awaitOperation(broken, [&] { return broken.listLibraries(); });
        expect(rejected.received && !rejected.success && !broken.available(), "corrupt cache payload is never reported ready");
        expect(!QFileInfo(QDir(state).filePath("sdk-"+QString(24,'d')+"/ready.json")).exists(), "failed preparation never commits its ready marker");
        writableTree(mountedBundle, true);
        if (oldSdk.isNull()) qunsetenv("ROBOMOST_ARDUINO_SDK"); else qputenv("ROBOMOST_ARDUINO_SDK", oldSdk);
        if (oldBundle.isNull()) qunsetenv("ROBOMOST_ARDUINO_BUNDLE"); else qputenv("ROBOMOST_ARDUINO_BUNDLE", oldBundle);
        if (oldState.isNull()) qunsetenv("ROBOMOST_ARDUINO_STATE_HOME"); else qputenv("ROBOMOST_ARDUINO_STATE_HOME", oldState);
        if (oldArduinoData.isNull()) qunsetenv("ARDUINO_DIRECTORIES_DATA"); else qputenv("ARDUINO_DIRECTORIES_DATA", oldArduinoData);
        if (oldArduinoUser.isNull()) qunsetenv("ARDUINO_DIRECTORIES_USER"); else qputenv("ARDUINO_DIRECTORIES_USER", oldArduinoUser);
    } else out << "Bundled SDK relocation checks skipped: set ROBOMOST_TEST_BUNDLED_SDK to the prepared host bundle.\n";
#ifndef Q_OS_WIN
    const QString fakeRoot = temporary.filePath("slow-sdk");
    QDir().mkpath(QDir(fakeRoot).filePath("bin"));
    const QString fakeCli = QDir(fakeRoot).filePath("bin/arduino-cli");
    expect(writeFile(fakeCli, R"sh(#!/bin/sh
echo "$@" >> "$0.calls"
case " $* " in
 *" --clean "*) echo "retry with clean flag" >&2; exit 1;;
esac
echo "crtatmega328p.o:(.init9+0x0): undefined reference to \`main'" >&2
exit 1
)sh"), "core failure CLI stub");
    QFile::setPermissions(fakeCli, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    expect(writeFile(QDir(fakeRoot).filePath("arduino-cli.yaml"), "{}\n"), "retry stub config");
    expect(tool.configureSdk(fakeRoot), "configure core error CLI");
    const auto retry = awaitOperation(tool, [&] {return tool.compile(sketch,"uno",temporary.filePath("retry-build"));},5000);
    QFile attempts(fakeCli+".calls");
    expect(attempts.open(QIODevice::ReadOnly),"read retry log");
    const auto calls=attempts.readAll();
    expect(retry.received&&!retry.success&&calls.count('\n')==2&&calls.count("--clean")==1,
           "undefined main retries core once and surfaces the final failure");
    expect(writeFile(fakeCli, "#!/bin/sh\nexec sleep 20\n"), "slow CLI stub");
    QFile::setPermissions(fakeCli, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    expect(writeFile(QDir(fakeRoot).filePath("arduino-cli.yaml"), "{}\n"), "stub config");
    expect(tool.configureSdk(fakeRoot), "configure independent slow CLI");
    tool.setTimeoutMs(25);
    const auto timed = awaitOperation(tool, [&] { return tool.listLibraries(); }, 5000);
    expect(timed.received && !timed.success && timed.value.value("timedOut").toBool(), "nonblocking CLI timeout");
    tool.setTimeoutMs(10000);
    const auto cancelled = awaitOperation(tool, [&] { QTimer::singleShot(25, &tool, &ArduinoToolchain::stop); return tool.listLibraries(); }, 5000);
    expect(cancelled.received && !cancelled.success && cancelled.value.value("cancelled").toBool(), "explicit process cancellation");
    tool.configureSdk(sdk);
#endif
    out << (failures ? "FAILED: " : "PASS: ") << failures << " failures\n";
    return failures ? 1 : 0;
}
