#include "../app/ApplicationPaths.h"
#include "ArduinoToolchain.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QLockFile>
#include <QDateTime>
#include <QPointer>

namespace studio::arduino {
namespace {
QString cliName() {
#ifdef Q_OS_WIN
    return QStringLiteral("arduino-cli.exe");
#else
    return QStringLiteral("arduino-cli");
#endif
}
QJsonObject sourceHashes(const QString &directory) {
    QJsonObject result;
    QDir root(directory);
    QDirIterator files(directory, {"*.ino", "*.cpp", "*.h", "*.c", "*.hpp", "*.S"}, QDir::Files,
                       QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString path = files.next();
        const QString relative = root.relativeFilePath(path);
        // Arduino compiles the top-level source files and the sketch's src tree.
        if (relative.contains('/') && !relative.startsWith("src/")) continue;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        result.insert(relative, QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex()));
    }
    return result;
}
QMap<QString, QString> libraryProperties(const QString &directory) {
    QFile file(QDir(directory).filePath("library.properties"));
    QMap<QString, QString> properties;
    if (!file.open(QIODevice::ReadOnly)) return properties;
    for (const auto &line : QString::fromUtf8(file.readAll()).split('\n')) {
        const int separator = line.indexOf('=');
        if (separator > 0) properties.insert(line.left(separator).trimmed(), line.mid(separator + 1).trimmed());
    }
    return properties;
}
QString libraryFingerprint(const QString &directory) {
    QStringList paths;
    QDirIterator files(directory, {"*.ino", "*.cpp", "*.h", "*.c", "*.hpp", "*.S", "library.properties"},
                       QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) paths.append(files.next());
    paths.sort();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const QDir root(directory);
    for (const auto &path : paths) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return {};
        hash.addData(root.relativeFilePath(path).toUtf8()); hash.addData("\0", 1);
        hash.addData(file.readAll()); hash.addData("\0", 1);
    }
    return paths.isEmpty() ? QString() : QString::fromLatin1(hash.result().toHex());
}
bool sameLibraries(const QJsonArray &libraries) {
    for (const auto &entry : libraries) {
        const auto library = entry.toObject();
        const QString path = library.value("path").toString();
        if (libraryProperties(path).value("version") != library.value("version").toString()
            || libraryFingerprint(path) != library.value("fingerprint").toString()) return false;
    }
    return true;
}

struct SdkPreparation {
    bool success = false;
    QString error, config, userDirectory;
};
QString contentHash(const QString &path) {
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&input)) return {};
    return QString::fromLatin1(hash.result().toHex());
}
bool safeBundlePath(const QString &path) {
    return !path.isEmpty() && !QDir::isAbsolutePath(path) && !path.contains('\\') && !path.contains(':')
        && path.split('/').indexOf("..") < 0 && path.split('/').indexOf(".") < 0;
}
bool saveJson(const QString &path, const QJsonObject &object) {
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly)) return false;
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Indented);
    return output.write(bytes) == bytes.size() && output.commit();
}
bool copyVerified(const QString &root, const QJsonObject &record, const QString &destination, QString *error) {
    const QString relative = record.value("path").toString();
    const QString source = QDir(root).filePath(relative);
    QFile input(source);
    if (!safeBundlePath(relative) || QFileInfo(source).isSymLink() || !input.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("Не удалось прочитать файл Arduino SDK: ") + relative; return false;
    }
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())) {
        *error = QStringLiteral("Не удалось подготовить папку Arduino."); return false;
    }
    QSaveFile output(destination);
    if (!output.open(QIODevice::WriteOnly)) { *error = relative + ": " + output.errorString(); return false; }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 copied = 0;
    while (!input.atEnd()) {
        if (QThread::currentThread()->isInterruptionRequested()) { *error = QStringLiteral("Подготовка Arduino остановлена."); return false; }
        const auto bytes = input.read(1024 * 1024);
        if (bytes.isEmpty() && input.error() != QFile::NoError) { *error = relative + ": " + input.errorString(); return false; }
        hash.addData(bytes); copied += bytes.size();
        if (output.write(bytes) != bytes.size()) { *error = relative + ": " + output.errorString(); return false; }
    }
    if (copied != qint64(record.value("size").toDouble(-1)) || QString::fromLatin1(hash.result().toHex()) != record.value("sha256").toString()) {
        *error = QStringLiteral("Повреждён файл комплекта Arduino: ") + relative; return false;
    }
    if (!output.commit()) { *error = relative + ": " + output.errorString(); return false; }
    QFile::Permissions permissions = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther;
    if (record.value("executable").toBool()) permissions |= QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther;
    QFile::setPermissions(destination, permissions);
    return true;
}
SdkPreparation prepareOwnedSdk(const QString &root, const QJsonObject &manifest, const QString &stateRoot) {
    SdkPreparation result;
    const QString bundleId = manifest.value("bundleId").toString();
    if (!QRegularExpression("^[a-f0-9]{64}$").match(bundleId).hasMatch()) { result.error = QStringLiteral("Повреждены сведения Arduino SDK."); return result; }
    if (!QDir().mkpath(stateRoot)) { result.error = QStringLiteral("Не удалось создать рабочую папку Arduino."); return result; }
    QLockFile lock(QDir(stateRoot).filePath("prepare.lock"));
    lock.setStaleLockTime(120000);
    bool locked = false;
    for (int retry = 0; retry < 600 && !QThread::currentThread()->isInterruptionRequested(); ++retry) {
        if (lock.tryLock(0)) { locked = true; break; }
        QThread::msleep(50);
    }
    if (!locked) { result.error = QStringLiteral("Подготовка Arduino уже выполняется в другом окне."); return result; }
    const auto records = manifest.value("files").toArray();
    if (records.isEmpty() || records.size() > 20000) { result.error = QStringLiteral("Повреждён перечень Arduino SDK."); return result; }
    bool cliVerified = false;
    QMap<QString, QJsonArray> libraryFiles;
    for (const auto &value : records) {
        const auto record = value.toObject();
        const QString path = record.value("path").toString();
        if (!safeBundlePath(path)) { result.error = QStringLiteral("Некорректный путь в Arduino SDK."); return result; }
        if (path == "bin/" + cliName()) cliVerified = contentHash(QDir(root).filePath(path)) == record.value("sha256").toString();
        if (path.startsWith("user/libraries/")) libraryFiles[path.section('/', 2, 2)].append(record);
    }
    if (!cliVerified) { result.error = QStringLiteral("Повреждён Arduino CLI в комплекте приложения."); return result; }
    const QString dataRoot = QDir(stateRoot).filePath("sdk-" + bundleId.left(24));
    QFile marker(QDir(dataRoot).filePath("ready.json"));
    const bool cached = marker.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(marker.readAll()).object().value("bundleId").toString() == bundleId;
    if (cached) {
        // Antivirus or a partial external cleanup can remove an executable after
        // preparation. Repair only missing/truncated bundled data; keep extra
        // platforms and tools installed later through the board manager.
        for (const auto &value : records) {
            const auto record = value.toObject(); const QString path = record.value("path").toString();
            if (!path.startsWith("data/")) continue;
            const QString destination = QDir(dataRoot).filePath(path); const QFileInfo existing(destination);
            if ((!existing.isFile() || existing.isSymLink() || existing.size() != qint64(record.value("size").toDouble(-1)))
                && !copyVerified(root, record, destination, &result.error)) return result;
        }
    }
    if (!cached) {
        QTemporaryDir temporary(QDir(stateRoot).filePath(".prepare-data-XXXXXX"));
        if (!temporary.isValid()) { result.error = QStringLiteral("Не удалось подготовить Arduino SDK."); return result; }
        for (const auto &value : records) {
            const auto record = value.toObject(); const QString path = record.value("path").toString();
            if (path.startsWith("data/") && !copyVerified(root, record, QDir(temporary.path()).filePath(path), &result.error)) return result;
        }
        if (!saveJson(QDir(temporary.path()).filePath("ready.json"), {{"format", "robomost-owned-arduino-cache"}, {"bundleId", bundleId}})) {
            result.error = QStringLiteral("Не удалось завершить подготовку Arduino SDK."); return result;
        }
        // The final cache directory only appears after a complete verified copy.
        if (QFileInfo(dataRoot).exists()) {
            const QString retired = dataRoot + ".incomplete-" + QString::number(QDateTime::currentMSecsSinceEpoch());
            if (!QDir().rename(dataRoot, retired)) { result.error = QStringLiteral("Не удалось восстановить рабочую папку Arduino."); return result; }
            QDir(retired).removeRecursively();
        }
        if (!QDir().rename(temporary.path(), dataRoot)) { result.error = QStringLiteral("Не удалось сохранить Arduino SDK."); return result; }
        temporary.setAutoRemove(false);
    }
    const QString userRoot = QDir(stateRoot).filePath("user");
    const QString librariesRoot = QDir(userRoot).filePath("libraries");
    if (!QDir().mkpath(librariesRoot)) { result.error = QStringLiteral("Не удалось создать папку Arduino-библиотек."); return result; }
    for (auto it = libraryFiles.constBegin(); it != libraryFiles.constEnd(); ++it) {
        // Existing directories belong to the user: a bundle update never overwrites
        // an installed version, ZIP library, or locally modified library source.
        const QString destination = QDir(librariesRoot).filePath(it.key());
        if (QFileInfo(destination).exists()) continue;
        QTemporaryDir temporary(QDir(librariesRoot).filePath(".prepare-library-XXXXXX"));
        if (!temporary.isValid()) { result.error = QStringLiteral("Не удалось подготовить Arduino-библиотеку."); return result; }
        const QString prefix = "user/libraries/" + it.key() + '/';
        for (const auto &value : it.value()) {
            const auto record = value.toObject(); const QString path = record.value("path").toString();
            if (!copyVerified(root, record, QDir(temporary.path()).filePath(path.mid(prefix.size())), &result.error)) return result;
        }
        if (!QDir().rename(temporary.path(), destination)) { result.error = QStringLiteral("Не удалось сохранить Arduino-библиотеку."); return result; }
        temporary.setAutoRemove(false);
    }
    const QString downloads = QDir(stateRoot).filePath("staging");
    if (!QDir().mkpath(downloads)) { result.error = QStringLiteral("Не удалось подготовить загрузки Arduino."); return result; }
    result.config = QDir(stateRoot).filePath("arduino-cli-" + bundleId.left(24) + ".yaml");
    result.userDirectory = userRoot;
    if (!saveJson(result.config, {{"directories", QJsonObject{{"data", QDir(dataRoot).filePath("data")}, {"downloads", downloads}, {"user", userRoot}}},
                                 {"updater", QJsonObject{{"enable_notification", false}}}})) {
        result.error = QStringLiteral("Не удалось записать настройки Arduino."); return result;
    }
    result.success = true; return result;
}
class SdkPrepareThread final : public QThread {
public:
    QString root, state;
    QJsonObject manifest;
    SdkPreparation result;
    void run() override { result = prepareOwnedSdk(root, manifest, state); }
};

}

ArduinoToolchain::ArduinoToolchain(QObject *parent) : QObject(parent) {
    timeout_.setSingleShot(true);
    connect(&process_, &QProcess::readyReadStandardOutput, this, &ArduinoToolchain::readOutput);
    connect(&process_, &QProcess::readyReadStandardError, this, &ArduinoToolchain::readOutput);
    connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &ArduinoToolchain::finish);
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || finished_) return;
        error_ = process_.errorString();
        finish(-1, QProcess::CrashExit);
    });
    connect(&timeout_, &QTimer::timeout, this, [this] {
        timedOut_ = true;
        process_.kill();
    });
    const QString explicitRoot = qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");
    const QString selectedRoot = QSettings().value("Arduino/sdkRoot").toString();
    QStringList candidates;
    if (!explicitRoot.isEmpty()) candidates.append(explicitRoot);
    if (!selectedRoot.isEmpty()) candidates.append(selectedRoot);
    const QString bundleOverride = qEnvironmentVariable("ROBOMOST_ARDUINO_BUNDLE");
    if (!bundleOverride.isEmpty()) candidates.append(bundleOverride);
    candidates.append(QDir(ApplicationPaths::dataDirectory()).filePath("arduino-sdk"));
    for (const auto &root : candidates) if (selectSdk(root, false)) return;
    error_ = tr("В поставке не найден Arduino SDK. Переустанови обновление целиком или выбери свой SDK.");
}

ArduinoToolchain::~ArduinoToolchain() {
    if (initializer_) {
        disconnect(initializer_, nullptr, this, nullptr);
        initializer_->requestInterruption(); initializer_->wait(); delete initializer_;
    }
    disconnect(&process_, nullptr, this, nullptr);
    if (process_.state() != QProcess::NotRunning) { process_.kill(); process_.waitForFinished(1500); }
}

bool ArduinoToolchain::configureSdk(const QString &root) {
    if (busy()) { error_ = tr("Дождись завершения текущей операции Arduino."); return false; }
    return selectSdk(root, true);
}

bool ArduinoToolchain::selectSdk(const QString &root, bool remember) {
    const QString selected = QDir(root).absolutePath();
    const QString executable = QDir(selected).filePath("bin/" + cliName());
    if (!QFileInfo(executable).isExecutable()) { error_ = tr("В папке SDK нет bin/%1.").arg(cliName()); return false; }
    const QString bundleManifest = QDir(selected).filePath("ROBOMOST_BUNDLED_SDK.json");
    if (QFileInfo(bundleManifest).isFile()) {
        QFile file(bundleManifest);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) { error_ = tr("Не удалось прочитать сведения Arduino SDK."); return false; }
        const auto manifest = QJsonDocument::fromJson(file.readAll()).object();
#ifdef Q_OS_WIN
        const QString host = QStringLiteral("windows-x64");
#elif defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
        const QString host = QStringLiteral("macos-arm64");
#elif defined(Q_OS_MACOS) && defined(Q_PROCESSOR_X86_64)
        const QString host = QStringLiteral("macos-x64");
#else
        const QString host = QStringLiteral("linux-x64");
#endif
        if (manifest.value("format").toString() != "robomost-bundled-arduino-sdk" || manifest.value("schemaVersion").toInt() != 1
            || manifest.value("platform").toString() != host) { error_ = tr("Arduino SDK не подходит для этой системы."); return false; }
        sdkRoot_ = selected; cli_ = executable; config_.clear(); userDirectory_.clear(); error_.clear(); bundled_ = true; initializing_ = true;
        QString state = qEnvironmentVariable("ROBOMOST_ARDUINO_STATE_HOME");
        if (state.isEmpty()) state = QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath("arduino");
        auto *worker = new SdkPrepareThread;
        worker->root = selected; worker->state = QDir(state).absolutePath(); worker->manifest = manifest;
        initializer_ = worker;
        connect(worker, &QThread::finished, this, [this, worker] {
            const auto prepared = worker->result; initializer_ = nullptr; initializing_ = false;
            config_ = prepared.config; userDirectory_ = prepared.userDirectory; error_ = prepared.error;
            worker->deleteLater();
            // Keep a reserved deferred operation visible to busy() while ready
            // listeners refresh controls, so their list refresh cannot overtake it.
            QPointer<ArduinoToolchain> guard(this);
            emit sdkReady(prepared.success);
            if (!guard) return;
            auto callback = std::move(deferred_); deferred_ = {}; const auto operation = deferredOperation_; deferredOperation_.clear();
            if (prepared.success) { if (callback) callback(); }
            else if (callback) reject(operation, error_);
        });
        if (remember) QSettings().setValue("Arduino/sdkRoot", sdkRoot_);
        worker->start(); return true;
    }
    const QString config = QDir(selected).filePath("arduino-cli.yaml");
    if (!QFileInfo(config).isFile()) { error_ = tr("В папке SDK нужен arduino-cli.yaml."); return false; }
    sdkRoot_ = selected; cli_ = executable; config_ = config; userDirectory_ = QDir(selected).filePath("user"); bundled_ = false;
    if (remember) QSettings().setValue("Arduino/sdkRoot", sdkRoot_);
    error_.clear(); return true;
}

bool ArduinoToolchain::defer(const QString &operation, std::function<void()> callback) {
    if (deferred_) return reject(operation, tr("Дождись подготовки Arduino и завершения текущего запроса."));
    deferredOperation_ = operation; deferred_ = std::move(callback);
    emit output(tr("Подготовка Arduino и библиотек…") + '\n');
    return true;
}

bool ArduinoToolchain::available() const {
    return !initializing_ && QFileInfo(cli_).isExecutable() && QFileInfo(config_).isFile();
}

QString ArduinoToolchain::fqbn(const QString &boardId) {
    QString id = boardId.trimmed().toLower();
    if (id.startsWith("arduino.")) id.remove(0, 8);
    if (id.startsWith("arduino-")) id.remove(0, 8);
    if (id == "uno" || id == "uno-r3" || id == "arduino:avr:uno") return "arduino:avr:uno";
    if (id == "nano" || id == "nano-classic" || id == "arduino:avr:nano" || id == "arduino:avr:nano:cpu=atmega328") return "arduino:avr:nano:cpu=atmega328";
    if (id == "nano-old" || id == "nano-old-bootloader" || id == "arduino:avr:nano:cpu=atmega328old") return "arduino:avr:nano:cpu=atmega328old";
    if (id == "mega" || id == "mega2560" || id == "mega-2560" || id == "arduino:avr:mega" || id == "arduino:avr:mega:cpu=atmega2560") return "arduino:avr:mega:cpu=atmega2560";
    return {};
}

bool ArduinoToolchain::reject(const QString &operation, const QString &message) {
    error_ = message;
    emit output(message + '\n');
    emit completed(operation, false, {{"error", message}});
    return false;
}

bool ArduinoToolchain::run(const QString &operation, const QStringList &arguments, int timeoutMs) {
    if (initializing_) return defer(operation, [this, operation, arguments, timeoutMs] { run(operation, arguments, timeoutMs); });
    if (busy()) return reject(operation, tr("Уже выполняется операция Arduino. Останови монитор перед сборкой или загрузкой."));
    if (!available()) return reject(operation, error_.isEmpty() ? tr("Arduino SDK недоступен. Переустанови обновление целиком или выбери свой SDK.") : error_);
    operation_ = operation;
    stdout_.clear(); stderr_.clear(); error_.clear();
    cancelled_ = timedOut_ = false; finished_ = false;
    process_.setProgram(cli_);
    process_.setArguments(QStringList{"--config-file", config_, "--no-color"} + arguments);
    auto environment = QProcessEnvironment::systemEnvironment();
    if (bundled_) {
        // Arduino environment variables normally override its config file. A
        // user's IDE environment must not redirect this isolated bundle into a
        // global Arduino installation or another user's libraries.
        QFile generated(config_);
        if (generated.open(QIODevice::ReadOnly)) {
            const auto directories = QJsonDocument::fromJson(generated.readAll()).object().value("directories").toObject();
            for (const auto &name : QStringList{"data", "downloads", "user"})
                environment.insert("ARDUINO_DIRECTORIES_" + name.toUpper(), directories.value(name).toString());
        }
    }
    // ZIP installation is explicit and local. Do not permanently weaken SDK settings.
    if (operation == "install-library-zip") environment.insert("ARDUINO_LIBRARY_ENABLE_UNSAFE_INSTALL", "true");
    process_.setProcessEnvironment(environment);
    process_.start();
    const int duration = timeoutMs < 0 ? timeoutMs_ : timeoutMs;
    if (duration > 0) timeout_.start(duration);
    return true;
}

bool ArduinoToolchain::compile(const QString &sketchDir, const QString &boardId, const QString &buildDir,
                               const QStringList &libraries) {
    if (initializing_) return defer("compile", [this, sketchDir, boardId, buildDir, libraries] { compile(sketchDir, boardId, buildDir, libraries); });
    if (!available()) return reject("compile", error_.isEmpty() ? tr("Arduino SDK недоступен.") : error_);
    const QString board = fqbn(boardId);
    if (board.isEmpty()) return reject("compile", tr("Неизвестная Arduino-плата: %1.").arg(boardId));
    QDir sketch(sketchDir);
    const QString name = QFileInfo(sketch.absolutePath()).fileName();
    if (!QFileInfo(sketch.filePath(name + ".ino")).isFile())
        return reject("compile", tr("Основной скетч должен называться %1.ino и находиться в папке %1.").arg(name));
    if (!QDir().mkpath(buildDir)) return reject("compile", tr("Не удалось создать папку сборки."));
    // The build path already contains the ELF/HEX files used by the simulator
    // and uploader. Exporting back into that same directory with --output-dir
    // makes Arduino CLI copy its .eep file onto itself (an error on Windows).
    QStringList arguments{"compile", "--fqbn", board, "--build-path", QDir(buildDir).absolutePath(),
                          "--warnings", "all", "--jobs", "2", "--json"};
    QJsonArray selected;
    for (const QString &dependency : libraries) {
        QString path;
        if (QFileInfo(dependency).isDir()) path = QDir(dependency).absolutePath();
        else {
            const int at = dependency.lastIndexOf('@');
            const QString wantedName = at > 0 ? dependency.left(at) : dependency;
            const QString wantedVersion = at > 0 ? dependency.mid(at + 1) : QString();
            const QDir installed(QDir(userDirectory_).filePath("libraries"));
            for (const QString &directory : installed.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                const QString candidate = installed.filePath(directory);
                const auto properties = libraryProperties(candidate);
                if (properties.value("name") == wantedName && (wantedVersion.isEmpty() || properties.value("version") == wantedVersion)) {
                    if (!path.isEmpty()) return reject("compile", tr("Найдено несколько установок библиотеки %1. Выбери точную папку.").arg(dependency));
                    path = candidate;
                }
            }
        }
        if (path.isEmpty()) return reject("compile", tr("Не установлена требуемая библиотека %1. Установи указанную версию через менеджер библиотек.").arg(dependency));
        const auto properties = libraryProperties(path);
        if (properties.value("name").isEmpty()) return reject("compile", tr("Нет library.properties в библиотеке: %1.").arg(path));
        arguments << "--library" << path;
        selected.append(QJsonObject{{"name", properties.value("name")}, {"version", properties.value("version")},
                                    {"path", path}, {"fingerprint", libraryFingerprint(path)}});
    }
    arguments << sketch.absolutePath();
    if (busy()) return reject("compile", tr("Уже выполняется операция Arduino."));
    buildDir_ = QDir(buildDir).absolutePath();
    sketchName_ = name;
    // Upload never accepts a stale artifact from a previous board or source revision.
    pendingManifest_ = {{"fqbn", board}, {"sketchDir", sketch.absolutePath()}, {"sources", sourceHashes(sketch.absolutePath())}, {"libraries", selected}};
    const QDir outputDirectory(buildDir_);
    for (const QString &artifact : QStringList{"robomost-build.json", name + ".ino.elf", name + ".ino.hex",
                                              name + ".ino.eep", name + ".ino.with_bootloader.hex"}) {
        const QString path = outputDirectory.filePath(artifact);
        if (QFileInfo::exists(path) && !QFile::remove(path))
            return reject("compile", tr("Не удалось обновить файлы прошивки. Закрой использующую их программу и повтори сборку."));
    }
    return run("compile", arguments);
}

bool ArduinoToolchain::upload(const QString &sketchDir, const QString &boardId, const QString &port, const QString &buildDir) {
    if (initializing_) return defer("upload", [this, sketchDir, boardId, port, buildDir] { upload(sketchDir, boardId, port, buildDir); });
    const QString board = fqbn(boardId);
    if (board.isEmpty()) return reject("upload", tr("Неизвестная Arduino-плата."));
    if (port.trimmed().isEmpty()) return reject("upload", tr("Выбери порт физической Arduino-платы."));
    QFile file(QDir(buildDir).filePath("robomost-build.json"));
    if (!file.open(QIODevice::ReadOnly)) return reject("upload", tr("Перед загрузкой собери текущий проект для выбранной платы."));
    const auto manifest = QJsonDocument::fromJson(file.readAll()).object();
    if (manifest.value("fqbn").toString() != board || manifest.value("sketchDir").toString() != QDir(sketchDir).absolutePath()
        || manifest.value("sources").toObject() != sourceHashes(QDir(sketchDir).absolutePath()))
        return reject("upload", tr("Плата или исходники изменились после сборки. Собери проект заново."));
    if (!sameLibraries(manifest.value("libraries").toArray()))
        return reject("upload", tr("Установленные библиотеки изменились после сборки. Собери проект заново."));
    const QString hex = manifest.value("hex").toString();
    QFile firmware(hex);
    if (!firmware.open(QIODevice::ReadOnly) || QString::fromLatin1(QCryptographicHash::hash(firmware.readAll(), QCryptographicHash::Sha256).toHex()) != manifest.value("hexSha256").toString())
        return reject("upload", tr("Файл прошивки изменён или отсутствует. Собери проект заново."));
    return run("upload", {"upload", "--fqbn", board, "--port", port, "--input-file", hex, "--verify", "--json", QDir(sketchDir).absolutePath()});
}

bool ArduinoToolchain::discoverBoards() { return run("boards", {"board", "list", "--json"}, 15000); }
bool ArduinoToolchain::listLibraries() { return run("libraries", {"lib", "list", "--json"}); }
bool ArduinoToolchain::searchLibraries(const QString &query) {
    if (query.trimmed().isEmpty()) return reject("search-libraries", tr("Введи название библиотеки."));
    return run("search-libraries", {"lib", "search", query, "--json"});
}
bool ArduinoToolchain::installLibrary(const QString &name, const QString &version) {
    if (name.trimmed().isEmpty() || name.startsWith('-') || name.contains('@') || version.startsWith('-'))
        return reject("install-library", tr("Укажи имя библиотеки и версию отдельно."));
    return run("install-library", {"lib", "install", name + (version.isEmpty() ? QString() : "@" + version), "--json"}, 300000);
}
bool ArduinoToolchain::installLibraryZip(const QString &path) {
    if (!QFileInfo(path).isFile() || !path.endsWith(".zip", Qt::CaseInsensitive)) return reject("install-library-zip", tr("Выбери ZIP-архив Arduino-библиотеки."));
    return run("install-library-zip", {"lib", "install", "--zip-path", QFileInfo(path).absoluteFilePath(), "--json"}, 300000);
}
bool ArduinoToolchain::listCores() { return run("cores", {"core", "list", "--json"}); }
bool ArduinoToolchain::installAvrCore(const QString &version) {
    if (version.contains('@') || version.startsWith('-')) return reject("install-core", tr("Некорректная версия платформы."));
    return run("install-core", {"core", "install", "arduino:avr" + (version.isEmpty() ? QString() : "@" + version), "--json"}, 600000);
}
bool ArduinoToolchain::startMonitor(const QString &port, int baud) {
    if (port.trimmed().isEmpty() || baud < 1 || baud > 4000000) return reject("monitor", tr("Выбери последовательный порт и допустимую скорость."));
    return run("monitor", {"monitor", "--port", port, "--config", "baudrate=" + QString::number(baud), "--quiet"}, 0);
}
bool ArduinoToolchain::writeMonitor(const QByteArray &bytes) {
    if (!busy() || operation_ != "monitor") return false;
    return process_.write(bytes) == bytes.size();
}
void ArduinoToolchain::stop() {
    if (initializing_) {
        if (deferred_) { const auto operation = deferredOperation_; deferred_ = {}; deferredOperation_.clear(); emit completed(operation, false, {{"cancelled", true}, {"error", tr("Операция Arduino остановлена.")}}); }
        return;
    }
    if (!busy()) return;
    cancelled_ = true;
    process_.kill();
}
void ArduinoToolchain::readOutput() {
    const QByteArray out = process_.readAllStandardOutput();
    const QByteArray err = process_.readAllStandardError();
    if (operation_ == "monitor") { if (!out.isEmpty()) emit monitorData(out); }
    else stdout_ += out;
    stderr_ += err;
    if (!out.isEmpty()) emit output(QString::fromUtf8(out));
    if (!err.isEmpty()) emit output(QString::fromUtf8(err));
}

void ArduinoToolchain::finish(int exitCode, QProcess::ExitStatus status) {
    if (finished_) return;
    const QString completedOperation = operation_;
    QString firmwareElf, firmwareHex;
    timeout_.stop();
    readOutput();
    QJsonParseError parseError;
    const auto json = QJsonDocument::fromJson(stdout_, &parseError);
    QJsonObject result = json.isObject() ? json.object() : QJsonObject();
    if (json.isArray()) result.insert("items", json.array());
    result.insert("exitCode", exitCode);
    result.insert("cancelled", cancelled_);
    result.insert("timedOut", timedOut_);
    if (!stderr_.isEmpty()) result.insert("stderr", QString::fromUtf8(stderr_));
    bool success = exitCode == 0 && status == QProcess::NormalExit && !cancelled_ && !timedOut_;
    if (success && operation_ == "compile") {
        const QString elf = QDir(buildDir_).filePath(sketchName_ + ".ino.elf");
        const QString hex = QDir(buildDir_).filePath(sketchName_ + ".ino.hex");
        QFile firmware(hex);
        if (pendingManifest_.value("sources").toObject() != sourceHashes(pendingManifest_.value("sketchDir").toString())
            || !sameLibraries(pendingManifest_.value("libraries").toArray())) {
            success = false;
            error_ = tr("Исходники или библиотеки изменились во время сборки. Собери проект заново.");
        } else if (!QFileInfo(elf).isFile() || !firmware.open(QIODevice::ReadOnly)) {
            success = false;
            error_ = tr("Arduino CLI завершился без ELF/HEX-файла прошивки.");
        } else {
            pendingManifest_.insert("elf", elf);
            pendingManifest_.insert("hex", hex);
            pendingManifest_.insert("hexSha256", QString::fromLatin1(QCryptographicHash::hash(firmware.readAll(), QCryptographicHash::Sha256).toHex()));
            QSaveFile manifest(QDir(buildDir_).filePath("robomost-build.json"));
            const QByteArray data = QJsonDocument(pendingManifest_).toJson();
            if (!manifest.open(QIODevice::WriteOnly) || manifest.write(data) != data.size() || !manifest.commit()) {
                success = false;
                error_ = tr("Не удалось сохранить сведения о сборке.");
            } else {
                result.insert("elf", elf); result.insert("hex", hex);
                result.insert("fqbn", pendingManifest_.value("fqbn"));
                firmwareElf = elf; firmwareHex = hex;
            }
        }
    }
    if (!success) {
        if (timedOut_) error_ = tr("Превышено время ожидания Arduino CLI.");
        else if (cancelled_) error_ = tr("Операция Arduino остановлена.");
        else if (error_.isEmpty()) error_ = result.value("error").toString();
        if (error_.isEmpty()) error_ = stderr_.isEmpty() ? tr("Ошибка Arduino CLI, код %1.").arg(exitCode) : QString::fromUtf8(stderr_).trimmed();
        result.insert("error", error_);
    }
    finished_ = true;
    if (!firmwareElf.isEmpty()) emit firmwareReady(firmwareElf, firmwareHex);
    emit completed(completedOperation, success, result);
}

} // namespace studio::arduino
