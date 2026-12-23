#include "ApplicationPaths.h"
#include "BuildManager.h"
#include "PortDeclarations.h"
#include "ProjectResources.h"
#include "TaskSyntax.h"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QSet>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDateTime>
#include <QSaveFile>
#include <QUuid>
#include <QElapsedTimer>
#include <QDebug>
#include <QThread>
#include <QtEndian>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif
#include <array>

namespace studio {
namespace {
QString brickToolPath(const QString &path) {
#ifdef Q_OS_WIN
    // Older ARM toolchains cannot consume every UTF-8 path passed by Ninja.
    if (!path.isEmpty() && path.toUtf8() != path.toLatin1()) {
        const auto native = QDir::toNativeSeparators(path).toStdWString();
        const auto count = GetShortPathNameW(native.c_str(), nullptr, 0);
        if (count && count <= 32768) {
            std::wstring alias(count, L'\0');
            const auto used = GetShortPathNameW(native.c_str(), alias.data(), count);
            if (used && used < count) {
                alias.resize(used);
                const auto shortName = QDir::fromNativeSeparators(QString::fromStdWString(alias));
                if (shortName.toUtf8() == shortName.toLatin1() && QFileInfo(shortName) == QFileInfo(path))
                    return shortName;
            }
        }
    }
#endif
    return path;
}

QString brickLogText(const QByteArray &data) {
    return data.isValidUtf8() ? QString::fromUtf8(data) : QString::fromLocal8Bit(data);
}

bool normalWindowsBundle() {
#ifdef Q_OS_WIN
    return !QSettings().value("compiler/advancedCustom", false).toBool();
#else
    return false;
#endif
}

QString bundleRelativePath(const QString &path) {
    const auto clean = QDir::fromNativeSeparators(path);
    if (clean.isEmpty() || clean.contains(QChar::Null) || QDir::isAbsolutePath(clean) ||
        clean.contains(':') || clean.startsWith("../") || clean == ".." || QDir::cleanPath(clean) != clean)
        return {};
    return clean;
}

quint16 windowsMachine(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    const auto dos = file.read(64);
    if (dos.size() != 64 || !dos.startsWith("MZ"))
        return 0;
    const auto offset = qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(dos.constData() + 60));
    if (offset > 1024 * 1024 || !file.seek(offset))
        return 0;
    const auto header = file.read(6);
    return header.size() == 6 && header.startsWith(QByteArray("PE\0\0", 4))
               ? qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(header.constData() + 4))
               : 0;
}

QString incompleteBundleMessage(const QString &detail) {
    return QObject::
        tr("Установка EV3 Studio неполная: %1\nУстанови полную версию с комплектом компиляторов или распакуй "
           "официальный комплект инструментов в папку приложения. Все его папки нужно сохранить вместе.")
            .arg(detail);
}

QProcessEnvironment bundleEnvironment(const QJsonObject &bundle) {
    auto env = QProcessEnvironment::systemEnvironment();
    QStringList bins;
    for (const auto &key : {"compiler", "cmake", "ninja"}) {
        const auto path = bundle.value(key).toString();
        const auto bin = QFileInfo(path).absolutePath();
        if (!path.isEmpty() && !bins.contains(bin))
            bins << bin;
    }
    env.insert("PATH", bins.join(QDir::listSeparator()) + QDir::listSeparator() + env.value("PATH"));
    // Ambient developer variables must not redirect an offline compiler to another SDK.
    for (const auto &name : {"GCC_EXEC_PREFIX", "COMPILER_PATH", "LIBRARY_PATH", "CPATH", "C_INCLUDE_PATH",
                             "CPLUS_INCLUDE_PATH"})
        env.remove(name);
    return env;
}

QString nativeProofPath(const QString &digest, const QString &target) {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
        .filePath("toolchain-checks/" + digest + '/' + target + ".json");
}

bool nativeProofExists(const QString &digest, const QString &target) {
    QFile file(nativeProofPath(digest, target));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const auto proof = QJsonDocument::fromJson(file.readAll()).object();
    return proof.value("status") == "passed" && proof.value("manifestSha256") == digest &&
           proof.value("runner") == "windows" &&
           proof.value("applicationVersion") == QCoreApplication::applicationVersion();
}

void saveNativeProof(const QString &digest, const QString &target, const QJsonObject &checks) {
    if (digest.isEmpty())
        return;
    const auto path = nativeProofPath(digest, target);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonObject proof = checks;
    proof["status"] = "passed";
    proof["runner"] =
#ifdef Q_OS_WIN
        "windows";
#else
        "linux-verification";
#endif
    proof["manifestSha256"] = digest;
    proof["applicationVersion"] = QCoreApplication::applicationVersion();
    proof["checkedAt"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(proof).toJson());
        file.commit();
    }
}

bool staticArmBinary(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const auto header = file.read(52);
    if (header.size() != 52 ||
        !header.startsWith(QByteArray("\x7f"
                                      "ELF",
                                      4)) ||
        header[4] != 1 || header[5] != 1)
        return false;
    const auto *bytes = reinterpret_cast<const uchar *>(header.constData());
    const quint32 flags = qFromLittleEndian<quint32>(bytes + 36),
                  offset = qFromLittleEndian<quint32>(bytes + 28);
    const quint16 machine = qFromLittleEndian<quint16>(bytes + 18),
                  count = qFromLittleEndian<quint16>(bytes + 44),
                  size = qFromLittleEndian<quint16>(bytes + 42);
    if (machine != 40 || (flags >> 24) != 5 || !(flags & 0x200) || (flags & 0x400) || size < 32 ||
        count > 128)
        return false;
    for (int i = 0; i < count; ++i) {
        if (!file.seek(qint64(offset) + qint64(i) * size))
            return false;
        const auto program = file.read(4);
        if (program.size() != 4 ||
            qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(program.constData())) == 3)
            return false;
    }
    return true;
}

bool nativeDesktopBinary(const QString &path) {
#ifdef Q_OS_WIN
    return windowsMachine(path) == 0x8664;
#else
    // The private verification harness exercises the exact self-check/cache flow
    // with the native Linux compiler. Normal packaged self-checks run on Windows.
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const auto header = file.read(20);
    return header.size() == 20 && header.startsWith(QByteArray("\x7f" "ELF", 4)) && header[4] == 2 &&
        header[5] == 1 && qFromLittleEndian<quint16>(
            reinterpret_cast<const uchar *>(header.constData() + 18)) == 62;
#endif
}

// Ninja normally uses source timestamps. Archives can legitimately replace a source with an
// older date, so its object/PCH files must also be invalidated by content at the app boundary.
bool buildInputFile(const QString &relative) {
    const QFileInfo info(relative);
    static const QSet<QString> extensions{"c", "cc", "cpp", "cxx", "h", "hh", "hpp", "hxx",
                                           "inc", "inl", "in", "cmake", "s", "asm", "xbm"};
    return info.fileName() == "CMakeLists.txt" || extensions.contains(info.suffix().toLower());
}

bool fileContentDigest(const QString &path, QByteArray *digest, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QObject::tr("Не удалось прочитать файл сборки %1: %2").arg(path, file.errorString());
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        *error = QObject::tr("Не удалось проверить содержимое файла сборки %1.").arg(path);
        return false;
    }
    *digest = hash.result().toHex();
    return true;
}

bool brickBuildInputs(const QString &runtime, const QStringList &tools, const QString &bundleDigest,
                      const QProcessEnvironment &environment, const QMap<QString, QByteArray> &verifiedDigests,
                      QJsonObject *inputs, QString *error) {
    const QDir root(runtime);
    QStringList sources;
    QDirIterator iterator(runtime, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        const auto path = iterator.next();
        const auto relative = root.relativeFilePath(path);
        if (buildInputFile(relative))
            sources << relative;
    }
    sources.sort();
    QJsonObject sourceHashes, toolHashes;
    for (const auto &relative : sources) {
        QByteArray digest;
        if (!fileContentDigest(root.filePath(relative), &digest, error))
            return false;
        sourceHashes[relative] = QString::fromLatin1(digest);
    }
    // Reuse hashes checked against the installation manifest during this request only.
    // Equal size or timestamps alone do not prove equality across requests.
    auto digests = verifiedDigests;
    for (const auto &tool : tools) {
        const auto path = QFileInfo(tool).isFile()
                              ? QFileInfo(tool).absoluteFilePath()
                              : QStandardPaths::findExecutable(tool, environment.value("PATH").split(
                                                                        QDir::listSeparator()));
        if (path.isEmpty()) {
            *error = QObject::tr("Не найден файл инструмента сборки: %1").arg(tool);
            return false;
        }
        if (!digests.contains(path)) {
            QByteArray digest;
            if (!fileContentDigest(path, &digest, error))
                return false;
            digests[path] = digest;
        }
        toolHashes[path] = QString::fromLatin1(digests.value(path));
    }
    *inputs = {{"format", "ev3-studio-build-inputs"}, {"schemaVersion", 1},
               {"runtime", QFileInfo(runtime).absoluteFilePath()}, {"sources", sourceHashes},
               {"tools", toolHashes}, {"bundleManifestSha256", bundleDigest}};
    return true;
}

bool removeGeneratedPath(const QString &path) {
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink())
        return true;
    // Never traverse a symlink pretending to be the generated CMakeFiles directory.
    return info.isSymLink() || !info.isDir() ? QFile::remove(path) : QDir(path).removeRecursively();
}

bool prepareBrickBuildCache(const QString &directory, const QJsonObject &inputs, bool *invalidated,
                            QString *error) {
    const QDir build(directory);
    const auto path = build.filePath("studio-build-inputs.json");
    const auto bytes = QJsonDocument(inputs).toJson(QJsonDocument::Compact);
    QFile previous(path);
    if (previous.open(QIODevice::ReadOnly) && previous.readAll() == bytes) {
        *invalidated = false;
        return true;
    }
    previous.close();
    *invalidated = QFileInfo::exists(build.filePath("CMakeCache.txt")) ||
                   QFileInfo::exists(build.filePath("build.ninja")) ||
                   QFileInfo::exists(build.filePath("CMakeFiles"));
    // These names are exclusively build-system outputs. Keep student sources, staged resources,
    // generated wrappers/configuration and the previous ELF even if the next configure fails.
    for (const auto &name : {"CMakeFiles", "CMakeCache.txt", "build.ninja", ".ninja_deps", ".ninja_log",
                             "cmake_install.cmake", "compile_commands.json", "studio-configure.sha256"}) {
        if (!removeGeneratedPath(build.filePath(name))) {
            *error = QObject::tr("Не удалось обновить служебный кэш ARM-сборки. Закрой другие сборки и "
                                 "повтори попытку.\n");
            return false;
        }
    }
    QSaveFile stamp(path);
    if (!stamp.open(QIODevice::WriteOnly) || stamp.write(bytes) != bytes.size() || !stamp.commit()) {
        *error = QObject::tr("Не удалось сохранить проверку содержимого ARM-библиотеки.\n");
        return false;
    }
    return true;
}

QStringList desktopRuntimeSources(const QString &runtime) {
    QStringList sources{runtime + "/runtime.cpp", runtime + "/launcher.cpp"};
    for (const auto &file :
         {"screen.cpp", "screen_api.cpp", "extra_api.cpp", "device_config.cpp", "sensor_api.cpp"})
        if (QFileInfo::exists(runtime + '/' + file))
            sources << runtime + '/' + file;
    return sources;
}

QByteArray jsonDigest(const QJsonObject &value) {
    return QCryptographicHash::hash(QJsonDocument(value).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256).toHex();
}

QJsonObject readProof(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
}

bool writeProof(const QString &path, const QJsonObject &proof, QString *error) {
    QSaveFile file(path);
    const auto bytes = QJsonDocument(proof).toJson(QJsonDocument::Compact);
    if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit())
        return true;
    *error = QObject::tr("Не удалось сохранить кэш 2D: %1").arg(file.errorString());
    return false;
}

QString absoluteBuildPath(const QString &path, const QString &directory) {
    return QDir::cleanPath(QDir(directory).absoluteFilePath(QDir::fromNativeSeparators(path)));
}

bool headerInput(const QString &path) {
    static const QSet<QString> suffixes{"h", "hh", "hpp", "hxx", "inc", "inl", "in", "xbm"};
    return suffixes.contains(QFileInfo(path).suffix().toLower());
}

QJsonObject toolSearchDirectories(const QStringList &directories) {
    QJsonObject state;
    for (const auto &path : directories) {
        if (path.isEmpty())
            continue;
        const auto absolute = QFileInfo(path).absoluteFilePath();
        QJsonArray names;
        const QDir directory(absolute);
        for (const auto &name : directory.entryList(QDir::Files | QDir::Dirs | QDir::System | QDir::Hidden |
                                                    QDir::NoDotAndDotDot, QDir::Name))
            names.append(name);
        state[absolute] = QJsonObject{{"exists", directory.exists()}, {"names", names}};
    }
    return state;
}

// New search-directory entries invalidate memoized tool path resolution.
QMap<QByteArray, QJsonObject> desktopToolResolutions;

bool probeDesktopCompiler(const QString &compiler, const QStringList &extraFlags, const QStringList &queries,
                          const QProcessEnvironment &environment, const QString &directory,
                          bool parallel, QStringList *answers, QString *failedQuery) {
    // The bundled compiler only answers independent path queries. Start a few
    // together, with one timeout per batch, then keep their original order.
    constexpr int maxJobs = 4;
    const int jobs = parallel ? qBound(1, QThread::idealThreadCount(), maxJobs) : 1;
    std::array<QProcess, maxJobs> processes;
    for (auto &process : processes) {
        process.setProcessEnvironment(environment);
        process.setWorkingDirectory(directory);
    }
    for (qsizetype offset = 0; offset < queries.size(); offset += jobs) {
        const auto count = qMin<qsizetype>(jobs, queries.size() - offset);
        QElapsedTimer timer;
        timer.start();
        for (qsizetype i = 0; i < count; ++i)
            processes[i].start(compiler, extraFlags + QStringList{queries.at(offset + i)});
        for (qsizetype i = 0; i < count; ++i) {
            auto &process = processes[i];
            const auto timeLeft = qMax<qint64>(0, 3000 - timer.elapsed());
            const bool finished = process.state() == QProcess::NotRunning || process.waitForFinished(int(timeLeft));
            if (!finished || process.error() == QProcess::FailedToStart ||
                process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
                for (qsizetype j = 0; j < count; ++j)
                    if (processes[j].state() != QProcess::NotRunning)
                        processes[j].kill();
                for (qsizetype j = 0; j < count; ++j)
                    if (processes[j].state() != QProcess::NotRunning)
                        processes[j].waitForFinished(1000);
                *failedQuery = queries.at(offset + i);
                return false;
            }
            *answers << QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        }
    }
    return true;
}

struct DesktopToolFingerprint {
    QString metadata;
    QByteArray content;
};
QMap<QString, DesktopToolFingerprint> desktopToolFingerprints;

bool desktopToolDigest(const QString &path, bool compilerDriver, QByteArray *digest, QString *error) {
    const QFileInfo info(path);
    const auto changed = info.metadataChangeTime();
    // Content hashes of large, stable compiler backends/SDK archives are reusable in
    // this process only while filesystem change metadata is unchanged. Backdating an
    // archive's mtime changes ctime; recently changed files are always re-read to cover
    // filesystems whose exposed change clock has only millisecond resolution.
    const bool stable = !compilerDriver && changed.isValid() &&
        changed.toMSecsSinceEpoch() < QDateTime::currentMSecsSinceEpoch() - 1000;
    const auto metadata = info.canonicalFilePath() + '|' + QString::number(info.size()) + '|' +
        QString::number(info.lastModified().toMSecsSinceEpoch()) + '|' +
        QString::number(changed.toMSecsSinceEpoch()) + '|' +
        QString::number(info.birthTime().toMSecsSinceEpoch());
    const auto previous = desktopToolFingerprints.value(path);
    if (stable && previous.metadata == metadata) {
        *digest = previous.content;
        return true;
    }
    if (!fileContentDigest(path, digest, error))
        return false;
    desktopToolFingerprints[path] = {metadata, *digest};
    return true;
}

QJsonObject desktopRuntimeArchiveProof(const QString &runtime, const QString &bundleDigest) {
    const QDir directory(runtime);
    auto proof = readProof(directory.filePath("desktop-prebuilt/proof.json"));
    const QJsonArray compileFlags{"-std=c++17", "-O0", "-g0", "-pthread"};
    if (proof.value("format") != "robomost-desktop-runtime" || proof.value("schemaVersion") != 1 ||
        proof.value("compileFlags") != compileFlags || bundleDigest.isEmpty() ||
        proof.value("toolchainSha256") != bundleDigest || !proof.value("windowsSmoke").toBool())
        return {};
    QString error;
    QByteArray digest;
    const auto archive = directory.absoluteFilePath("desktop-prebuilt/runtime.a");
    if (!desktopToolDigest(archive, false, &digest, &error) ||
        proof.value("archiveSha256") != QString::fromLatin1(digest))
        return {};
    proof["path"] = archive;
    return proof;
}

// A verified compiler can also build from source if the library is absent or
// the runtime inputs were changed independently of the installed toolchain.
QJsonObject desktopRuntimeArchive(const QString &runtime, const QString &bundleDigest,
                                 const QStringList &sources, const QJsonObject &headers) {
    const auto proof = desktopRuntimeArchiveProof(runtime, bundleDigest);
    if (proof.isEmpty())
        return {};
    const QDir directory(runtime);
    QJsonObject inputs;
    for (auto it = headers.begin(); it != headers.end(); ++it)
        inputs[directory.relativeFilePath(it.key())] = it.value();
    QString error;
    QByteArray digest;
    for (const auto &source : sources) {
        if (!fileContentDigest(source, &digest, &error))
            return {};
        inputs[directory.relativeFilePath(source)] = QString::fromLatin1(digest);
    }
    // Previous installers hashed unrelated embedded SDKs as well.
    auto recorded = proof.value("inputs").toObject();
    for (const auto &path : recorded.keys())
        if (path.startsWith("zmrobo/") || path.startsWith("zmrobo3d/") || path.startsWith("vex/sdk/"))
            recorded.remove(path);
    if (recorded != inputs)
        return {};
    return {{"path", proof.value("path")}, {"sha256", proof.value("archiveSha256")}};
}

// GCC emits Make escaping, including escaped spaces and #, and doubles literal $.
// A fixed -MT target makes the first colon unambiguous even on Windows drive paths.
QString decodeDependencyPath(const QByteArray &bytes, const QString &directory) {
    const auto utf8 = QString::fromUtf8(bytes);
    if (QFileInfo::exists(absoluteBuildPath(utf8, directory)))
        return utf8;
    const auto local = QString::fromLocal8Bit(bytes);
    if (QFileInfo::exists(absoluteBuildPath(local, directory)))
        return local;
    return utf8.contains(QChar::ReplacementCharacter) ? local : utf8;
}

QStringList makeDependencies(QByteArray bytes, const QString &directory) {
    bytes.replace("\\\r\n", " ");
    bytes.replace("\\\n", " ");
    const int colon = bytes.indexOf(':');
    if (colon < 0)
        return {};
    QStringList paths;
    QByteArray word;
    for (int i = colon + 1; i < bytes.size(); ++i) {
        const auto c = bytes[i];
        if (c == '\\' && i + 1 < bytes.size() &&
            (bytes[i + 1] == ' ' || bytes[i + 1] == '\t' || bytes[i + 1] == '#' ||
             bytes[i + 1] == '\\' || bytes[i + 1] == ':')) {
            word += bytes[++i];
        } else if (c == '$' && i + 1 < bytes.size() && bytes[i + 1] == '$') {
            word += '$';
            ++i;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!word.isEmpty()) {
                paths << decodeDependencyPath(word, directory);
                word.clear();
            }
        } else
            word += c;
    }
    if (!word.isEmpty())
        paths << decodeDependencyPath(word, directory);
    paths.removeDuplicates();
    return paths;
}
} // namespace

QJsonObject BuildManager::bundledToolchain(Target target, QString *error) {
    return verifyBundledToolchain(target, error, nullptr);
}

QJsonObject BuildManager::verifyBundledToolchain(Target target, QString *error,
                                                QMap<QString, QByteArray> *verifiedDigests) {
    auto fail = [&](const QString &text) {
        if (error)
            *error = incompleteBundleMessage(text);
        return QJsonObject{};
    };
    const QDir app(ApplicationPaths::dataDirectory());
    const auto manifestPath = app.filePath("toolchains/manifest.json");
    QFile manifestFile(manifestPath);
    if (!manifestFile.open(QIODevice::ReadOnly))
        return fail(tr("не найден toolchains/manifest.json"));
    QJsonParseError parse;
    const auto manifestBytes = manifestFile.readAll();
    const auto manifestDigest = QCryptographicHash::hash(manifestBytes, QCryptographicHash::Sha256).toHex();
    // The inventory is identical for both targets and may contain thousands of
    // files. Parse and index it again only when the manifest content changes.
    static QByteArray indexedManifestDigest;
    static QJsonObject manifest;
    static QMap<QString, QJsonObject> files;
    if (indexedManifestDigest != manifestDigest) {
        const auto candidateManifest = QJsonDocument::fromJson(manifestBytes, &parse).object();
        if (parse.error != QJsonParseError::NoError ||
            candidateManifest.value("format") != "ev3-studio-toolchains" ||
            candidateManifest.value("schemaVersion").toInt() != 1 ||
            candidateManifest.value("host") != "windows-x86_64")
            return fail(tr("неверный файл комплекта инструментов"));
        QMap<QString, QJsonObject> indexedFiles;
        for (const auto &entry : candidateManifest.value("files").toArray()) {
            const auto record = entry.toObject();
            const auto path = bundleRelativePath(record.value("path").toString());
            if (path.isEmpty() || indexedFiles.contains(path))
                return fail(tr("повреждён список файлов инструментов"));
            indexedFiles[path] = record;
        }
        indexedManifestDigest = manifestDigest;
        manifest = candidateManifest;
        files = indexedFiles;
    }
    const QString componentName = target == Desktop ? "desktop" : "ev3";
    auto component = manifest.value(componentName).toObject();
    const auto validation = manifest.value("validation").toObject().value(componentName).toObject();
    const auto toolsValidation = manifest.value("validation").toObject().value("tools").toObject();
    auto validated = [](const QJsonObject &record) {
        return record.value("status") == "passed" &&
               QStringList{"windows", "wine"}.contains(record.value("runner").toString());
    };
    const auto candidate = [](const QJsonObject &record) {
        return record.value("status") == "candidate" && record.value("runner") == "structural" &&
               record.value("peClosure").toBool();
    };
    if ((!candidate(validation) && (!validated(validation) || !validation.value("cpp17").toBool() ||
                                    (target == Desktop && !validation.value("runtimeSmoke").toBool()) ||
                                    (target == Brick && (!validation.value("sdkStaticLink").toBool() ||
                                                         !validation.value("elf32Arm").toBool() ||
                                                         !validation.value("softFloat").toBool())))) ||
        (target == Brick && !candidate(toolsValidation) &&
         (!validated(toolsValidation) || !toolsValidation.value("cmakeConfigure").toBool() ||
          !toolsValidation.value("ninjaBuild").toBool())))
        return fail(tr("комплект не прошёл проверку Windows и C++17"));
    QStringList required;
    for (const auto &entry : component.value("required").toArray())
        required << entry.toString();
    required << component.value("compiler").toString();
    if (target == Brick) {
        const auto tools = manifest.value("tools").toObject();
        component["cmake"] = tools.value("cmake");
        component["ninja"] = tools.value("ninja");
        for (const auto &entry : tools.value("required").toArray())
            required << entry.toString();
        required << component.value("cCompiler").toString()
                 << component.value("cmake").toString() << component.value("ninja").toString();
    }
    required.removeDuplicates();
    const quint16 machine = component.value("hostArchitecture") == "i686" ? 0x14c : 0x8664;
    static const QRegularExpression sha256Pattern("^[0-9a-fA-F]{64}$");
    for (const auto &relative : required) {
        const auto clean = bundleRelativePath(relative);
        if (clean.isEmpty() || !files.contains(clean))
            return fail(tr("отсутствует запись инструмента %1").arg(relative));
        const auto record = files.value(clean);
        const auto path = app.filePath(clean);
        const QFileInfo info(path);
        const auto digest = record.value("sha256").toString();
        if (!info.isFile() || info.size() != qint64(record.value("size").toDouble(-1)) ||
            !sha256Pattern.match(digest).hasMatch())
            return fail(tr("повреждён или отсутствует %1").arg(clean));
        const bool tool = clean.startsWith("tools/");
        if ((clean.endsWith(".exe", Qt::CaseInsensitive) || clean.endsWith(".dll", Qt::CaseInsensitive)) &&
            windowsMachine(path) != (tool ? quint16(0x8664) : machine))
            return fail(tr("неверная архитектура файла %1").arg(clean));
        // Large SDK frontends are checked by size here. The packager hashes every file.
        // Stable Desktop file hashes can be reused while filesystem change metadata
        // matches. The compiler driver and the physical robot tools retain direct checks.
        if (info.size() <= 16 * 1024 * 1024) {
            QByteArray actual;
            QString readError;
            const bool readable = target == Desktop
                ? desktopToolDigest(path, clean == component.value("compiler").toString(), &actual, &readError)
                : fileContentDigest(path, &actual, &readError);
            if (!readable)
                return fail(tr("не читается %1").arg(clean));
            if (QString::fromLatin1(actual).compare(digest, Qt::CaseInsensitive) != 0)
                return fail(tr("контрольная сумма %1 не совпадает").arg(clean));
            if (verifiedDigests)
                verifiedDigests->insert(info.absoluteFilePath(), actual);
        }
    }
    for (const auto &key : {"compiler", "cCompiler", "cmake", "ninja"})
        if (!component.value(key).toString().isEmpty())
            component[key] = app.filePath(component.value(key).toString());
    component["manifestSha256"] = QString::fromLatin1(manifestDigest);
    if (error)
        error->clear();
    return component;
}

void BuildManager::forwardCompilerOutput(const QByteArray &data, QByteArray &partial) {
    // Ninja can finish several more jobs after a fatal diagnostic. Remember
    // the first compiler error even if the process delivers it in pieces.
    if (m_stage == BrickBuild && m_brickFirstError.isEmpty()) {
        partial += data;
        qsizetype start = 0;
        while (true) {
            const auto end = partial.indexOf('\n', start);
            if (end < 0) break;
            const auto line = partial.mid(start, end - start).trimmed();
            start = end + 1;
            if (line.contains(": fatal error:") || line.contains(": error:") ||
                line.contains("undefined reference to ")) {
                m_brickFirstError = line.left(2048);
                break;
            }
        }
        partial.remove(0, start);
        if (partial.size() > 16384) partial = partial.right(16384);
    }
    emit output(m_stage == BrickBuild || m_stage == BrickConfigure ? brickLogText(data) : QString::fromLocal8Bit(data));
}

BuildManager::BuildManager(QObject *parent) : QObject(parent) {
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        const auto data = m_process.readAllStandardOutput();
        if (probingToolchain() || checkingDesktopToolchain())
            m_probeOutput += data;
        else
            forwardCompilerOutput(data, m_brickOutputLine);
    });
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        const auto data = m_process.readAllStandardError();
        if (probingToolchain() || checkingDesktopToolchain())
            m_probeError += data;
        else
            forwardCompilerOutput(data, m_brickErrorLine);
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
                if (m_stage == DesktopLink) {
                    finishDesktopStage(code, status);
                    return;
                }
                if (checkingDesktopToolchain()) {
                    m_probeTimer.stop();
                    m_probeOutput += m_process.readAllStandardOutput();
                    m_probeError += m_process.readAllStandardError();
                    finishDesktopCompilerCheck(code, status);
                    return;
                }
                if (probingToolchain()) {
                    m_probeTimer.stop();
                    m_probeOutput += m_process.readAllStandardOutput();
                    m_probeError += m_process.readAllStandardError();
                    finishWslProbe(code, status);
                    return;
                }
                bool success = code == 0 && status == QProcess::NormalExit && !m_cancelled;
                if (m_target == Brick && m_stage == BrickConfigure && success) {
                    QFile stamp(m_brickConfigureStamp);
                    if (stamp.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        stamp.write(m_brickConfigureDigest.toLatin1());
                    m_stage = BrickBuild;
                    emit output(tr("Настройка ARM-проекта завершена. Компиляция…\n"));
                    m_process.start(m_brickBuildProgram, m_brickBuildArguments);
                    return;
                }
                if (m_stage == Idle)
                    return;
                if (success && m_target == Brick && m_activeBundledBuild) {
                    success = staticArmBinary(m_binary);
                    if (success)
                        saveNativeProof(m_bundleDigest, "ev3",
                                        {{"cpp17", true},
                                         {"sdkStaticLink", true},
                                         {"elf32Arm", true},
                                         {"softFloat", true},
                                         {"physical", false}});
                    else
                        emit output(tr("Компилятор создал файл неподходящего формата. Для EV3 требуется "
                                       "статический ELF32 ARM EABI5 с программной плавающей точкой.\n"));
                }
                if (!success && !m_cancelled && m_stage == BrickBuild) {
                    if (m_brickFirstError.isEmpty()) {
                        forwardCompilerOutput(QByteArray("\n"), m_brickErrorLine);
                        forwardCompilerOutput(QByteArray("\n"), m_brickOutputLine);
                    }
                    emit output(tr("Код завершения сборки %1. Каталог %2").arg(code).arg(m_buildDirectory) + '\n');
                    if (!m_brickFirstError.isEmpty()) emit output(brickLogText(m_brickFirstError) + '\n');
                    else emit output(tr("Сохрани полный вывод компилятора, включая строки перед сообщением Ninja.") + '\n');
                }
                m_stage = Idle;
                emit finished(success && QFileInfo::exists(m_binary), m_binary, m_target);
            });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            if (checkingDesktopToolchain()) {
                m_probeTimer.stop();
                m_probeError += m_process.errorString().toUtf8();
                finishDesktopCompilerCheck(-1, QProcess::CrashExit);
                return;
            }
            if (probingToolchain()) {
                m_probeTimer.stop();
                failBrickToolchain(tr("Не удалось запустить WSL: %1.\nУстанови или включи WSL и Ubuntu, "
                                      "затем выполни настройку компилятора EV3.")
                                       .arg(m_process.errorString()));
                return;
            }
            emit output(tr("Не удалось запустить средство сборки: %1\n").arg(m_process.errorString()));
            if (m_stage == DesktopLink) {
                failDesktopBuild(QString());
                return;
            }
            m_stage = Idle;
            emit finished(false, m_binary, m_target);
        }
    });
    m_probeTimer.setSingleShot(true);
    connect(&m_probeTimer, &QTimer::timeout, this, [this] {
        m_probeTimedOut = true;
        if (m_stage == DesktopCompile)
            failDesktopBuild(QString());
        else
            m_process.kill();
    });
}

bool BuildManager::probingToolchain() const {
    return m_stage == BrickProbe || m_stage == BrickProbeList;
}

bool BuildManager::checkingDesktopToolchain() const {
    return m_stage == DesktopCheckBuild || m_stage == DesktopCheckRun;
}

void BuildManager::startDesktopCompilerCheck(const QJsonObject &bundle, const QString &source,
                                             const QString &directory) {
    m_pendingSource = source;
    m_pendingDirectory = directory;
    m_checkBundle = bundle;
    m_bundleDigest = bundle.value("manifestSha256").toString();
    const auto checkDirectory = QFileInfo(nativeProofPath(m_bundleDigest, "desktop")).absolutePath();
    QDir().mkpath(checkDirectory);
    const auto samplePath = QDir(checkDirectory).filePath("compiler-check.cpp");
    m_checkBinary = QDir(checkDirectory).filePath("compiler-check.exe");
    QFile sourceFile(samplePath);
    if (!sourceFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit installationIncomplete(tr("Не удалось создать проверку компилятора в папке временных файлов: %1")
                                        .arg(sourceFile.errorString()));
        emit finished(false, {}, Desktop);
        return;
    }
    sourceFile.write("#include \"ev3.h\"\nint ev3_user_main() { SharedValue<int> value{0}; auto "
                     "task=StartTask([&]{ value.Set(42); }); WaitTask(task); if(value.Get()!=42) return 1; "
                     "Print(\"EV3STUDIO_DESKTOP_CPP17_OK\"); return 0; }\n");
    sourceFile.close();
    const auto runtime = runtimeDirectory();
    const auto portHeader = QDir(checkDirectory).filePath("studio_ports.h");
    QString error;
    if (!ProjectResources::writePortHeader({}, portHeader, &error)) {
        emit installationIncomplete(error);
        emit finished(false, {}, Desktop);
        return;
    }
    m_probeOutput.clear();
    m_probeError.clear();
    m_probeTimedOut = false;
    m_binary = m_checkBinary;
    m_desktopChecking = true;
    emit output(tr("Первый запуск: проверяю встроенный компилятор…\n"));
    m_probeTimer.start(180000);
    // This compiles the same runtime units with the same flags/environment as the
    // student's build. The subsequent build reuses them instead of compiling all
    // seven units for a second time immediately after this smoke check.
    startDesktopBuild(bundle.value("compiler").toString(), QStringList{samplePath} + desktopRuntimeSources(runtime),
        runtime, samplePath, portHeader, checkDirectory, checkDirectory,
        m_activeBundledBuild ? bundleEnvironment(bundle) : compilerEnvironment(m_developerCompilerOverride),
        m_activeBundledBuild ? QStringList{} : QProcess::splitCommand(
            QSettings().value("compiler/desktopFlags").toString()), m_activeBundledBuild);
}

void BuildManager::finishDesktopCompilerCheck(int code, QProcess::ExitStatus status) {
    if (m_cancelled) {
        m_stage = Idle;
        emit finished(false, {}, Desktop);
        return;
    }
    const bool success = code == 0 && status == QProcess::NormalExit;
    if (m_stage == DesktopCheckBuild && success && nativeDesktopBinary(m_checkBinary)) {
        m_stage = DesktopCheckRun;
        m_probeOutput.clear();
        m_probeError.clear();
        auto env = bundleEnvironment(m_checkBundle);
        for (const auto &name : {"EV3STUDIO_PORT", "EV3STUDIO_TOKEN", "EV3STUDIO_ROBOT"})
            env.remove(name);
        m_process.setProcessEnvironment(env);
        m_process.start(m_checkBinary, QStringList{});
        m_probeTimer.start(15000);
        return;
    }
    if (m_stage == DesktopCheckRun && success && m_probeOutput.contains("EV3STUDIO_DESKTOP_CPP17_OK")) {
        m_verifiedDesktopDigest = m_bundleDigest;
        saveNativeProof(
            m_bundleDigest, "desktop",
            {{"cpp17", true}, {"runtimeSmoke", true}, {"staticLink", true}, {"parallelTasks", true}});
        m_stage = Idle;
        build(m_pendingSource, m_pendingDirectory, Desktop, m_pendingSourceBuffer);
        return;
    }
    m_stage = Idle;
    const auto detail = QString::fromLocal8Bit(m_probeError + '\n' + m_probeOutput).trimmed();
    if (!detail.isEmpty())
        emit output(detail.left(16000) + '\n');
    emit installationIncomplete(incompleteBundleMessage(
        m_probeTimedOut ? tr("проверка встроенного компилятора превысила время ожидания")
                        : tr("встроенный компилятор не прошёл автоматическую проверку запуска")));
    emit finished(false, {}, Desktop);
}

static QString powershellQuote(QString value) {
    value.replace('\'', "''");
    return '\'' + value + '\'';
}

QString BuildManager::brickToolchainSetupCommand() {
    const QStringList candidates{ApplicationPaths::dataDirectory() + "/scripts/setup-ev3-wsl.ps1",
                                 QString::fromUtf8(STUDIO_SOURCE_DIR) + "/scripts/setup-ev3-wsl.ps1"};
    QString script = candidates.last();
    for (const auto &candidate : candidates)
        if (QFileInfo::exists(candidate)) {
            script = QFileInfo(candidate).absoluteFilePath();
            break;
        }
    QString command = "powershell -NoProfile -ExecutionPolicy Bypass -File " +
                      powershellQuote(QDir::toNativeSeparators(script));
    const auto distro = QSettings().value("compiler/wslDistro").toString().trimmed();
    if (!distro.isEmpty())
        command += " -Distribution " + powershellQuote(distro);
    return command;
}

void BuildManager::failBrickToolchain(const QString &reason) {
    m_probeTimer.stop();
    m_stage = Idle;
    if (!m_cancelled)
        emit brickToolchainSetupRequired(reason, brickToolchainSetupCommand());
    emit finished(false, {}, Brick);
}

bool BuildManager::discoverBrickToolchain(const QString &source, const QString &directory) {
#ifdef Q_OS_WIN
    if (normalWindowsBundle() && !m_developerCompilerOverride)
        return false;
    QSettings settings;
    settings.sync(); // The setup script may have just updated QSettings while Studio is open.
    QString cpp = settings.value("compiler/arm").toString().trimmed();
    const bool linuxPath = cpp.startsWith('/') && !cpp.startsWith("//");
    const bool useWsl = settings.value("compiler/armUseWsl", false).toBool() || linuxPath;
    if (!useWsl && !cpp.isEmpty()) {
        const auto executable = QFileInfo(cpp).isFile() ? cpp : QStandardPaths::findExecutable(cpp);
        if (!executable.isEmpty())
            return false; // Respect an explicitly configured native alternative.
        failBrickToolchain(tr("Не найден выбранный компилятор EV3: %1.\nИсправь путь в настройках или "
                              "установи локальный комплект EV3 через WSL. MSVC собирает приложение и "
                              "2D-модель; для кирпича нужен отдельный ARM/Linux-компилятор.")
                               .arg(cpp));
        return true;
    }
    if (!useWsl && cpp.isEmpty()) {
        QStringList paths{ApplicationPaths::dataDirectory() + "/toolchains/ev3/bin",
                          QString::fromUtf8(STUDIO_SOURCE_DIR) + "/toolchains/ev3/bin"};
        paths += QProcessEnvironment::systemEnvironment().value("PATH").split(QDir::listSeparator());
        for (const auto &name :
             QStringList{"arm-c4ev3-linux-uclibceabi-g++", "arm-c4ev3-linux-gnueabi-g++"}) {
            const auto found = QStandardPaths::findExecutable(name, paths);
            if (!found.isEmpty()) {
                settings.setValue("compiler/arm", found);
                settings.remove("compiler/armC");
                return false;
            }
        }
    }
    m_wsl = QStandardPaths::findExecutable("wsl.exe");
    if (m_wsl.isEmpty())
        m_wsl = qEnvironmentVariable("WINDIR") + "/System32/wsl.exe";
    if (!QFileInfo::exists(m_wsl)) {
        failBrickToolchain(
            tr("Для загрузки C++ на EV3 нужен локальный ARM/Linux-компилятор.\nWSL пока не найден. В "
               "PowerShell администратора выполни: wsl --install -d Ubuntu. После перезагрузки открой "
               "Ubuntu, создай пользователя и запусти настройку EV3.\nПодключение EV3 по USB уже можно "
               "проверять загрузкой готового ELF из меню."));
        return true;
    }
    m_probeCustomCompiler =
        !cpp.isEmpty() && cpp != "/opt/ev3-studio-toolchain/bin/arm-c4ev3-linux-uclibceabi-g++";
    m_pendingSource = source;
    m_pendingDirectory = directory;
    m_binary.clear();
    m_probedDistros.clear();
    emit output(tr("Проверяю локальный ARM-компилятор EV3 в WSL…\n"));
    startWslProbe(settings.value("compiler/wslDistro").toString().trimmed());
    return true;
#else
    Q_UNUSED(source);
    Q_UNUSED(directory);
    return false;
#endif
}

void BuildManager::startWslProbe(const QString &distribution) {
    m_stage = BrickProbe;
    m_probeDistro = distribution;
    m_probedDistros << distribution;
    m_probeOutput.clear();
    m_probeError.clear();
    m_probeTimedOut = false;
    if (m_probedDistros.size() > 1)
        emit output(tr("Проверяю WSL: %1…\n").arg(distribution));
    QSettings settings;
    QStringList args;
    if (!distribution.isEmpty())
        args << "--distribution" << distribution;
    args << "--exec" << "/bin/sh" << "-s" << "--" << settings.value("compiler/arm").toString()
         << settings.value("compiler/armC").toString() << settings.value("compiler/wslCmake").toString()
         << settings.value("compiler/wslNinja").toString() << (m_probeCustomCompiler ? "custom" : "auto");
    m_wslHostPaths = QStringList{QFileInfo(m_pendingSource).absoluteFilePath(),
                                 QFileInfo(runtimeDirectory()).absoluteFilePath(),
                                 QFileInfo(m_pendingDirectory).absoluteFilePath(),
                                 QDir(m_pendingDirectory).absoluteFilePath("student_wrapper.cpp"),
                                 QDir(m_pendingDirectory).absoluteFilePath("studio_ports.h")};
    for (const auto &file : m_additionalSources)
        m_wslHostPaths << QFileInfo(file).absoluteFilePath();
    m_wslLinuxPaths.clear();
    for (const auto &path : m_wslHostPaths)
        args << QDir::toNativeSeparators(path);
    m_process.setWorkingDirectory(QDir::tempPath());
    m_process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    m_process.start(m_wsl, args);
    // All configurable values are positional arguments, never interpolated into shell code.
    m_process.write(QByteArrayLiteral(R"SH(printf 'EV3STUDIO_DISTRO\t%s\n' "${WSL_DISTRO_NAME-}"
wanted=${1-}
wanted_c=${2-}
wanted_cmake=${3-}
wanted_ninja=${4-}
choice=${5-auto}
tool() {
    if [ -n "$1" ] && [ -x "$1" ]; then printf '%s\n' "$1"; else command -v "$2" 2>/dev/null || true; fi
}
cmake=$(tool "$wanted_cmake" cmake)
ninja=$(tool "$wanted_ninja" ninja)
try_compiler() {
    cpp=$1
    [ -x "$cpp" ] || return 1
    case "$cpp" in *g++) cc=${cpp%g++}gcc ;; *) cc= ;; esac
    if [ "$cpp" = "$wanted" ] && [ -n "$wanted_c" ]; then cc=$wanted_c; fi
    [ -n "$cc" ] && [ -x "$cc" ] || return 1
    target=$("$cpp" -dumpmachine 2>/dev/null) || return 1
    ctarget=$("$cc" -dumpmachine 2>/dev/null) || return 1
    [ "$target" = "$ctarget" ] || return 1
    case "$target" in arm*linux*eabihf*) return 1 ;; arm*linux*eabi*) ;; *) return 1 ;; esac
    "$cpp" --version >/dev/null 2>&1 || return 1
    "$cc" --version >/dev/null 2>&1 || return 1
    if [ -z "$cmake" ] || [ -z "$ninja" ]; then
        printf 'EV3STUDIO_MISSING_TOOLS\t%s\n' "$cpp"
        return 2
    fi
    "$cmake" --version >/dev/null 2>&1 || return 1
    "$ninja" --version >/dev/null 2>&1 || return 1
    printf 'EV3STUDIO_TOOLCHAIN\t%s\t%s\t%s\t%s\t%s\n' "$cpp" "$cc" "$cmake" "$ninja" "${WSL_DISTRO_NAME-}"
    return 0
}
ready=0
if [ -n "$wanted" ]; then
    if try_compiler "$wanted"; then ready=1; elif [ "$choice" = custom ]; then exit 1; fi
fi
if [ "$ready" = 0 ] && try_compiler /opt/ev3-studio-toolchain/bin/arm-c4ev3-linux-uclibceabi-g++; then ready=1; fi
found=$(command -v arm-c4ev3-linux-uclibceabi-g++ 2>/dev/null || true)
if [ "$ready" = 0 ] && [ -n "$found" ] && try_compiler "$found"; then ready=1; fi
[ "$ready" = 1 ] || exit 1
shift 5
index=0
for windows_path in "$@"; do
    linux_path=$(wslpath -a -u "$windows_path") || exit 1
    [ -n "$linux_path" ] || exit 1
    printf 'EV3STUDIO_PATH\t%s\t%s\n' "$index" "$linux_path"
    index=$((index+1))
done
exit 0
)SH"));
    m_process.closeWriteChannel();
    m_probeTimer.start(25000);
}

static QString wslText(const QByteArray &bytes) {
    if (!bytes.contains('\0'))
        return QString::fromUtf8(bytes);
    QString text;
    for (int i = 0; i + 1 < bytes.size(); i += 2) {
        const ushort ch = ushort(uchar(bytes[i])) | (ushort(uchar(bytes[i + 1])) << 8);
        if (ch != 0xfeff)
            text += QChar(ch);
    }
    return text;
}

void BuildManager::finishWslProbe(int code, QProcess::ExitStatus status) {
    if (m_cancelled) {
        m_stage = Idle;
        emit finished(false, {}, Brick);
        return;
    }
    if (m_stage == BrickProbeList) {
        QString next;
        if (code == 0 && status == QProcess::NormalExit)
            for (auto distro : wslText(m_probeOutput).split('\n')) {
                distro = distro.trimmed();
                if (distro.startsWith("Ubuntu", Qt::CaseInsensitive) && !m_probedDistros.contains(distro)) {
                    next = distro;
                    if (distro == "Ubuntu")
                        break;
                }
            }
        if (!next.isEmpty() && m_probedDistros.size() < 2) {
            startWslProbe(next);
            return;
        }
    } else {
        const auto lines = QString::fromUtf8(m_probeOutput).split('\n');
        for (const auto &line : lines) {
            const auto fields = line.trimmed().split('\t');
            if (fields.size() == 2 && fields[0] == "EV3STUDIO_DISTRO" && !fields[1].isEmpty() &&
                !m_probedDistros.isEmpty())
                m_probedDistros.last() = fields[1];
        }
        m_wslLinuxPaths = QStringList();
        for (const auto &line : lines) {
            const auto fields = line.trimmed().split('\t');
            if (fields.size() == 3 && fields[0] == "EV3STUDIO_PATH" &&
                fields[1].toInt() == m_wslLinuxPaths.size())
                m_wslLinuxPaths << fields[2];
        }
        if (m_probeOutput.contains("EV3STUDIO_TOOLCHAIN\t") &&
            m_wslLinuxPaths.size() != m_wslHostPaths.size()) {
            failBrickToolchain(tr("ARM-компилятор найден, но WSL не смог преобразовать пути проекта.\nОткрой "
                                  "Ubuntu и проверь, что диск с проектом доступен в Linux, затем повтори "
                                  "загрузку. Путь проекта: %1\n%2")
                                   .arg(m_pendingSource, wslText(m_probeError).trimmed()));
            return;
        }
        if (code == 0 && status == QProcess::NormalExit)
            for (const auto &line : lines) {
                const auto fields = line.trimmed().split('\t');
                if (fields.size() != 6 || fields[0] != "EV3STUDIO_TOOLCHAIN" ||
                    m_wslLinuxPaths.size() != m_wslHostPaths.size())
                    continue;
                const auto distro = fields[5].isEmpty() ? m_probeDistro : fields[5];
                QSettings settings;
                settings.setValue("compiler/armUseWsl", true);
                settings.setValue("compiler/arm", fields[1]);
                settings.setValue("compiler/armC", fields[2]);
                settings.setValue("compiler/wslCmake", fields[3]);
                settings.setValue("compiler/wslNinja", fields[4]);
                if (!distro.isEmpty())
                    settings.setValue("compiler/wslDistro", distro);
                settings.sync();
                emit output(tr("Найден локальный комплект EV3: %1%2\n")
                                .arg(fields[1], distro.isEmpty() ? QString() : " · " + distro));
                m_stage = Idle;
                m_toolchainResolved = true;
                build(m_pendingSource, m_pendingDirectory, Brick, m_pendingSourceBuffer);
                m_toolchainResolved = false;
                return;
            }
        if (!m_probeCustomCompiler && m_probedDistros.size() < 2) {
            m_stage = BrickProbeList;
            m_probeOutput.clear();
            m_probeError.clear();
            m_probeTimedOut = false;
            m_process.start(m_wsl, {"--list", "--quiet"});
            m_probeTimer.start(10000);
            return;
        }
    }
    QString reason;
    if (m_probeCustomCompiler)
        reason = tr("Не удалось запустить выбранный ARM/Linux-компилятор в WSL.\nПроверь дистрибутив и "
                    "Linux-пути к g++ и gcc в настройках. Выбранный комплект не заменён автоматически.");
    else
        reason = tr("Локальный комплект сборки EV3 пока не найден или неполон.\nНужны WSL с Ubuntu, "
                    "ARM/Linux g++ и gcc для штатной прошивки, CMake и Ninja. Настройка установит их на этом "
                    "компьютере; GitHub для сборки не нужен.");
    if (m_probeTimedOut)
        reason += tr("\nПроверка WSL превысила время ожидания. Открой Ubuntu вручную и повтори попытку.");
    const auto detail = wslText(m_probeError).trimmed();
    if (!detail.isEmpty())
        emit output(detail.left(2000) + '\n');
    failBrickToolchain(reason);
}

bool BuildManager::busy() const {
    return m_stage != Idle || m_process.state() != QProcess::NotRunning;
}

void BuildManager::cancel() {
    m_cancelled = true;
    if (m_stage == DesktopCompile)
        failDesktopBuild(QString());
    else if (m_process.state() != QProcess::NotRunning)
        m_process.kill();
    else if (m_stage != Idle) {
        if (m_desktopChecking) {
            failDesktopBuild(QString());
            return;
        }
        m_stage = Idle;
        emit finished(false, m_binary, m_target);
    }
}

QString BuildManager::runtimeDirectory() {
    if (normalWindowsBundle())
        return ApplicationPaths::dataDirectory() + "/runtime";
    const auto custom = QSettings().value("runtime/path").toString();
    if (!custom.isEmpty())
        return custom;
    auto path = ApplicationPaths::dataDirectory() + "/runtime";
    if (QFileInfo::exists(path + "/ev3.h"))
        return path;
    return QString::fromUtf8(STUDIO_SOURCE_DIR) + "/runtime";
}

QProcessEnvironment BuildManager::compilerEnvironment(bool developerOverride) {
    auto env = QProcessEnvironment::systemEnvironment();
    if (normalWindowsBundle() && !developerOverride) {
        const auto bundled = bundledToolchain(Desktop);
        return bundled.isEmpty() ? env : bundleEnvironment(bundled);
    }
#ifdef Q_OS_WIN
    if (!env.contains("INCLUDE")) {
        QString vswhere =
            qEnvironmentVariable("ProgramFiles(x86)") + "/Microsoft Visual Studio/Installer/vswhere.exe";
        QProcess find;
        find.start(vswhere,
                   {"-latest", "-products", "*", "-requires",
                    "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"});
        if (find.waitForFinished(10000)) {
            auto install = QString::fromLocal8Bit(find.readAllStandardOutput()).trimmed();
            auto vcvars = QDir::toNativeSeparators(install + "/VC/Auxiliary/Build/vcvars64.bat");
            if (QFileInfo::exists(vcvars)) {
                QProcess init;
                init.setNativeArguments(QStringLiteral("/d /s /c \"\"%1\" >nul && set\"").arg(vcvars));
                init.start("cmd.exe", QStringList{});
                if (init.waitForFinished(15000))
                    for (const auto &line :
                         QString::fromLocal8Bit(init.readAllStandardOutput()).split('\n')) {
                        auto pos = line.indexOf('=');
                        if (pos > 0)
                            env.insert(line.left(pos), line.mid(pos + 1).trimmed());
                    }
            }
        }
    }
#endif
    return env;
}

QString BuildManager::desktopCompiler() {
    if (normalWindowsBundle())
        return bundledToolchain(Desktop).value("compiler").toString();
    const auto configured = QSettings().value("compiler/desktop").toString();
    if (!configured.isEmpty())
        return configured;
    auto env = compilerEnvironment();
    auto paths = env.value("PATH").split(QDir::listSeparator());
    paths.prepend(ApplicationPaths::dataDirectory() + "/toolchains/desktop/bin");
#ifdef Q_OS_WIN
    const QStringList names = {"cl.exe", "g++.exe", "clang++.exe"};
#else
    const QStringList names = {"g++", "clang++"};
#endif
    for (const auto &name : names) {
        auto found = QStandardPaths::findExecutable(name, paths);
        if (!found.isEmpty())
            return found;
    }
    return QString::fromUtf8(STUDIO_CXX_COMPILER);
}

// Preserve standard main() fall-through-to-zero semantics when its name is
// redirected to the runtime launcher. Strings/comments are masked so braces in
// a student's text or comments never change the insertion point.
static QString withMainReturn(QString source) {
    QString mask = source;
    auto blank = [&](int begin, int end) {
        for (int n = begin; n < end; ++n)
            if (mask[n] != '\n')
                mask[n] = ' ';
    };
    for (int i = 0; i < source.size();) {
        if (source.mid(i, 2) == "//") {
            int end = source.indexOf('\n', i + 2);
            if (end < 0)
                end = source.size();
            blank(i, end);
            i = end;
            continue;
        }
        if (source.mid(i, 2) == "/*") {
            int end = source.indexOf("*/", i + 2);
            end = end < 0 ? source.size() : end + 2;
            blank(i, end);
            i = end;
            continue;
        }
        if (source.mid(i, 2) == "R\"") {
            int open = source.indexOf('(', i + 2);
            if (open >= 0 && open - i <= 18) {
                auto close = ")" + source.mid(i + 2, open - i - 2) + "\"";
                int end = source.indexOf(close, open + 1);
                if (end >= 0) {
                    end += close.size();
                    blank(i, end);
                    i = end;
                    continue;
                }
            }
        }
        if (source[i] == '\"' || source[i] == '\'') {
            auto quote = source[i];
            int end = i + 1;
            while (end < source.size()) {
                if (source[end] == '\\') {
                    end += 2;
                    continue;
                }
                if (source[end++] == quote)
                    break;
            }
            end = std::min(end, int(source.size()));
            blank(i, end);
            i = end;
            continue;
        }
        ++i;
    }
    QRegularExpression mainPattern(QStringLiteral("\\bint\\s+main\\s*\\(\\s*(?:void\\s*)?\\)\\s*\\{"));
    auto match = mainPattern.match(mask);
    if (!match.hasMatch())
        return source;
    int depth = 1;
    for (int i = match.capturedEnd(); i < mask.size(); ++i) {
        if (mask[i] == '{')
            ++depth;
        else if (mask[i] == '}' && --depth == 0) {
            source.insert(i, QStringLiteral("return 0; "));
            break;
        }
    }
    return source;
}

static bool makeStudentWrapper(const QString &source, const QString &wrapper, QString *error,
                               bool mainUnit = true, const std::optional<QString> &sourceBuffer = std::nullopt) {
    QString original;
    if (sourceBuffer) {
        original = *sourceBuffer;
    } else {
        QFile input(source);
        if (!input.open(QIODevice::ReadOnly)) {
            *error = input.errorString();
            return false;
        }
        original = QString::fromUtf8(input.readAll());
    }
    auto text = TaskSyntax::prepareText(mainUnit ? withMainReturn(original) : original,
                                       QFileInfo(source).absoluteFilePath(), error);
    if (text.isNull())
        return false;
    QString filename = QDir::fromNativeSeparators(QFileInfo(source).absoluteFilePath());
    filename.replace('\\', "\\\\");
    filename.replace('"', "\\\"");
    filename.replace('\n', "\\n");
    filename.replace('\r', "\\r");
    const auto body = (mainUnit ? QStringLiteral("#include \"studio_ports.h\"\n")
                               : QStringLiteral("#include \"ev3.h\"\n")) +
                      (mainUnit ? QStringLiteral("#define main ev3_user_main\n") : QString()) +
                      QStringLiteral("#line 1 \"") + filename + QStringLiteral("\"\n") + text +
                      (mainUnit ? QStringLiteral("\n#undef main\n") : QStringLiteral("\n"));
    const auto bytes = body.toUtf8();
    QFile existing(wrapper);
    if (existing.open(QIODevice::ReadOnly) && existing.readAll() == bytes)
        return true;
    existing.close();
    QFile output(wrapper);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *error = output.errorString();
        return false;
    }
    if (output.write(bytes) != bytes.size()) {
        *error = output.errorString();
        return false;
    }
    return true;
}

bool BuildManager::desktopDigest(const QString &path, QByteArray *digest, QString *error) {
    const auto absolute = QFileInfo(path).absoluteFilePath();
    if (!m_desktopDigests.contains(absolute)) {
        QByteArray value;
        if (!fileContentDigest(absolute, &value, error))
            return false;
        m_desktopDigests[absolute] = value;
    }
    *digest = m_desktopDigests.value(absolute);
    return true;
}

bool BuildManager::desktopUnitInputs(DesktopUnit &unit, const QStringList &dependencies, QString *error) {
    QJsonObject hashes;
    QStringList paths = dependencies;
    paths << unit.source << unit.fixedInputs;
    paths.removeDuplicates();
    for (const auto &file : paths) {
        const auto path = absoluteBuildPath(file, m_process.workingDirectory());
        QByteArray digest;
        if (!desktopDigest(path, &digest, error))
            return false;
        hashes[path] = QString::fromLatin1(digest);
    }
    unit.dependencies = hashes;
    unit.inputDigest = jsonDigest({{"context", unit.context}, {"dependencies", hashes}});
    return true;
}

void BuildManager::startDesktopBuild(const QString &compiler, const QStringList &sources,
                                     const QString &runtime, const QString &studentSource, const QString &portHeader,
                                     const QString &sourceDirectory, const QString &directory,
                                     const QProcessEnvironment &originalEnvironment,
                                     const QStringList &extraFlags, bool portable) {
    QElapsedTimer trace;
    trace.start();
    m_stage = DesktopCompile;
    m_desktopUnits.clear();
    m_desktopUnitIndex = 0;
    // Prebuild independent simulator objects while the installer is running.
    // Leave one core available on small machines during this one-time step.
    const bool warming = QCoreApplication::arguments().contains("--prepare-desktop");
    m_desktopCompileJobs = warming ? qBound(1, QThread::idealThreadCount() - 1, 3)
                                   : (portable ? qBound(1, QThread::idealThreadCount(), 3) : 1);
    m_desktopDigests.clear();
    m_desktopLinkInputs = {};
    m_desktopRuntimeArchive = {};
    m_desktopTemporaryBinary.clear();
    m_desktopProof = QDir(directory).absoluteFilePath("studio-desktop-program.json");
    m_desktopCompiler = QFileInfo(compiler).isFile() ? QFileInfo(compiler).absoluteFilePath()
        : QStandardPaths::findExecutable(compiler, originalEnvironment.value("PATH").split(QDir::listSeparator()));
    if (m_desktopCompiler.isEmpty()) {
        failDesktopBuild(tr("Не найден компилятор 2D: %1").arg(compiler));
        return;
    }
    const auto name = QFileInfo(m_desktopCompiler).fileName();
    m_desktopMsvc = name.compare("cl.exe", Qt::CaseInsensitive) == 0 || name == "cl";
    auto environment = originalEnvironment;
    // Linux Qt WebEngine sets this graphics driver variable when its first 2D
    // view opens. It must not invalidate C++ objects shared with 3D.
    environment.remove("force_s3tc_enable");
    const auto compilerDirectory = QFileInfo(m_desktopCompiler).absolutePath();
    const bool isolatedCompiler = portable && !m_desktopMsvc && extraFlags.isEmpty();
    // The complete Windows distribution already supplies every GCC helper and
    // default library. Run its path queries in the installation, independently
    // of the projects and developer tools on the user's PATH.
    if (isolatedCompiler)
        environment.insert("PATH", QDir::toNativeSeparators(compilerDirectory));
    if (m_desktopMsvc)
        environment.insert("VSLANG", "1033"); // Stable /showIncludes prefix; paths still use the local codepage.
    m_process.setProcessEnvironment(environment);
    m_process.setWorkingDirectory(QFileInfo(directory).absoluteFilePath());

    QString error;
    QJsonObject tools;
    auto addTool = [&](const QString &file) {
        if (!QFileInfo(file).isFile())
            return true;
        const auto path = QFileInfo(file).absoluteFilePath();
        auto digest = m_verifiedDesktopTools.value(path);
        if (digest.isEmpty() && !desktopToolDigest(path, path == m_desktopCompiler, &digest, &error))
            return false;
        tools[path] = QString::fromLatin1(digest);
        return true;
    };
    if (!addTool(m_desktopCompiler)) {
        failDesktopBuild(error);
        return;
    }
    if (m_desktopMsvc) {
        const QDir bin(QFileInfo(m_desktopCompiler).absolutePath());
        for (const auto &file : {"c1xx.dll", "c2.dll", "link.exe", "mspdbcore.dll"})
            if (!addTool(bin.filePath(file))) {
                failDesktopBuild(error);
                return;
            }
        // Default /MD libraries and explicitly selected libraries are link inputs too.
        QStringList libraries{"msvcrt.lib", "msvcprt.lib", "vcruntime.lib", "ucrt.lib", "oldnames.lib",
                              "kernel32.lib", "ws2_32.lib"};
        QStringList libraryDirectories = environment.value("LIB").split(';', Qt::SkipEmptyParts);
        for (const auto &flag : extraFlags)
            if (flag.endsWith(".lib", Qt::CaseInsensitive))
                libraries << flag;
            else if (flag.startsWith("/LIBPATH:", Qt::CaseInsensitive))
                libraryDirectories << flag.mid(9);
        for (const auto &library : libraries) {
            const auto explicitFile = absoluteBuildPath(library, m_process.workingDirectory());
            if (QFileInfo(explicitFile).isFile()) {
                if (!addTool(explicitFile)) {
                    failDesktopBuild(error);
                    return;
                }
                continue;
            }
            for (const auto &path : libraryDirectories) {
                const auto file = QDir(absoluteBuildPath(path, m_process.workingDirectory())).filePath(library);
                if (QFileInfo(file).isFile()) {
                    if (!addTool(file)) {
                        failDesktopBuild(error);
                        return;
                    }
                    break;
                }
            }
        }
    } else {
        // GCC is a driver. Its backend, assembler, linker and default C++ libraries may
        // be replaced independently; fingerprint their bytes, not merely g++'s mtime.
        QStringList queries{"-print-prog-name=cc1plus", "-print-prog-name=as", "-print-prog-name=ld",
                            "-print-file-name=libstdc++.a", "-print-file-name=libgcc.a",
                            "-print-file-name=libgcc_eh.a", "-print-file-name=libc.a",
                            "-print-file-name=libpthread.a", "-print-file-name=libmingw32.a",
                            "-print-file-name=libmingwex.a", "-print-file-name=libstdc++.so",
                            "-print-file-name=libc.so", "-print-file-name=libm.so",
                            "-print-file-name=libws2_32.a", "-print-file-name=libkernel32.a",
                            "-print-file-name=libmsvcrt.a", "-print-file-name=libwinpthread.a",
                            "-print-file-name=crt2.o", "-print-file-name=crtbegin.o",
                            "-print-file-name=crtend.o"};
        for (int i = 0; i < extraFlags.size(); ++i) {
            const auto flag = extraFlags[i];
            if (flag.startsWith("-l") && flag.size() > 2)
                queries << "-print-file-name=lib" + flag.mid(2) + ".a"
                        << "-print-file-name=lib" + flag.mid(2) + ".so";
            const auto explicitFile = absoluteBuildPath(flag, m_process.workingDirectory());
            if (QFileInfo(explicitFile).isFile() && !addTool(explicitFile)) {
                failDesktopBuild(error);
                return;
            }
        }
        auto environmentList = environment.toStringList();
        environmentList.sort();
        const auto probeDirectory = isolatedCompiler ? compilerDirectory : m_process.workingDirectory();
        const auto resolutionKey = jsonDigest({{"compiler", tools},
            {"workingDirectory", probeDirectory},
            {"environment", QString::fromLatin1(QCryptographicHash::hash(
                environmentList.join(QChar::Null).toUtf8(), QCryptographicHash::Sha256).toHex())},
            {"flags", QJsonArray::fromStringList(extraFlags)}, {"queries", QJsonArray::fromStringList(queries)}});
        auto resolution = desktopToolResolutions.value(resolutionKey);
        // Only cache isolated lookups. The key covers driver, environment and flags.
        // Resolved binaries and libraries are still checked by addTool on every build.
        const auto lookupFile = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
            .filePath("compiler-lookups/" + resolutionKey + ".json");
        if (isolatedCompiler && resolution.isEmpty()) {
            const auto saved = readProof(lookupFile);
            const auto indexed = saved.value("resolution").toObject();
            if (saved.value("key") == QString::fromLatin1(resolutionKey) && saved.value("digest") == QString::fromLatin1(jsonDigest(indexed))
                && !indexed.value("directories").toObject().isEmpty()
                && indexed.value("paths").toObject().contains("-print-prog-name=cc1plus"))
                resolution = indexed;
        }
        const auto oldDirectories = resolution.value("directories").toObject();
        if (resolution.isEmpty() || oldDirectories != toolSearchDirectories(oldDirectories.keys())) {
            QJsonObject paths;
            QStringList directories = environment.value("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts);
            directories << compilerDirectory;
            directories << environment.value("LIBRARY_PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts);
            for (int i = 0; i < extraFlags.size(); ++i) {
                if (extraFlags[i] == "-L" && i + 1 < extraFlags.size()) directories << extraFlags[++i];
                else if (extraFlags[i].startsWith("-L")) directories << extraFlags[i].mid(2);
            }
            const auto allQueries = queries + QStringList{"-print-search-dirs"};
            QStringList answers;
            QString failedQuery;
            if (!probeDesktopCompiler(m_desktopCompiler, extraFlags, allQueries, environment, probeDirectory,
                                      isolatedCompiler, &answers, &failedQuery)) {
                failDesktopBuild(tr("Не удалось проверить состав компилятора 2D: %1").arg(failedQuery));
                return;
            }
            for (qsizetype i = 0; i < allQueries.size(); ++i) {
                const auto &query = allQueries.at(i);
                auto path = answers.at(i);
                if (query == "-print-search-dirs") {
                    for (const auto &line : path.split('\n')) {
                        const int separator = line.indexOf(": ");
                        if (separator < 0) continue;
                        auto value = line.mid(separator + 2);
                        if (value.startsWith('=')) value.remove(0, 1);
                        directories << value.split(QDir::listSeparator(), Qt::SkipEmptyParts);
                    }
                    continue;
                }
                const bool bareProgram = query.startsWith("-print-prog-name=") &&
                    !path.contains('/') && !path.contains('\\');
                const auto candidate = absoluteBuildPath(path, probeDirectory);
                if (!bareProgram && QFileInfo(candidate).isFile())
                    path = candidate;
                else {
                    auto search = environment.value("PATH").split(QDir::listSeparator());
                    for (auto &entry : search)
                        entry = absoluteBuildPath(entry, probeDirectory);
                    path = QStandardPaths::findExecutable(path, search);
                }
                if (!path.isEmpty()) {
                    path = QFileInfo(path).absoluteFilePath();
                    paths[query] = path;
                    directories << QFileInfo(path).absolutePath();
                }
            }
            for (auto &path : directories)
                path = absoluteBuildPath(path, probeDirectory);
            resolution = {{"paths", paths}, {"directories", toolSearchDirectories(directories)}};
            if (isolatedCompiler && QDir().mkpath(QFileInfo(lookupFile).absolutePath())) {
                QString ignored;
                writeProof(lookupFile, {{"key", QString::fromLatin1(resolutionKey)}, {"resolution", resolution},
                    {"digest", QString::fromLatin1(jsonDigest(resolution))}}, &ignored);
            }
        }
        desktopToolResolutions[resolutionKey] = resolution;
        const auto resolved = resolution.value("paths").toObject();
        for (auto it = resolved.begin(); it != resolved.end(); ++it) {
            if (!addTool(it.value().toString())) {
                failDesktopBuild(error);
                return;
            }
        }
        // GCC's -print-file-name does not consistently consult user -L options.
        // Fingerprint explicit -l candidates in the actual search directories too,
        // including relative paths resolved against the compiler's working directory.
        QStringList libraries;
        for (int i = 0; i < extraFlags.size(); ++i) {
            QString name;
            if (extraFlags[i] == "-l" && i + 1 < extraFlags.size())
                name = extraFlags[++i];
            else if (extraFlags[i].startsWith("-l"))
                name = extraFlags[i].mid(2);
            if (name.isEmpty())
                continue;
            if (name.startsWith(':'))
                libraries << name.mid(1);
            else
                libraries << "lib" + name + ".a" << "lib" + name + ".so" << "lib" + name + ".dll.a"
                          << name + ".dll.a" << name + ".lib" << "lib" + name + ".lib"
                          << name + ".dll" << "lib" + name + ".dll";
        }
        for (const auto &directory : resolution.value("directories").toObject().keys())
            for (const auto &library : libraries)
                if (!addTool(QDir(directory).filePath(library))) {
                    failDesktopBuild(error);
                    return;
                }
    }
    auto environmentValues = environment.toStringList();
    if (qEnvironmentVariableIsSet("ROBOMOST_BUILD_TRACE"))
        qInfo() << "Desktop tool fingerprint ms" << trace.elapsed();
    environmentValues.sort();
    m_desktopContext = {{"format", "robomost-desktop-objects"}, {"schemaVersion", 1},
        {"compiler", m_desktopCompiler}, {"tools", tools}, {"portable", portable},
        {"bundleManifestSha256", portable ? m_bundleDigest : QString()},
        {"environmentSha256", QString::fromLatin1(QCryptographicHash::hash(
            environmentValues.join(QChar::Null).toUtf8(), QCryptographicHash::Sha256).toHex())}};

    // Track header names as well as compiler-recorded contents. This notices a new
    // header that shadows a former search result without hashing an entire SDK.
    const auto buildDirectory = QFileInfo(directory).absoluteFilePath();
    const auto globalCache = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
                                 .absoluteFilePath("desktop-objects-v1");
    auto scanHeaders = [&](const QStringList &roots, QJsonObject *headers, bool contents) {
        *headers = {};
        QSet<QString> visited;
        QStringList pending = roots;
        while (!pending.isEmpty()) {
            const auto root = QFileInfo(pending.takeLast()).absoluteFilePath();
            if (visited.contains(root) || root == buildDirectory || root == globalCache)
                continue;
            visited.insert(root);
            for (const auto &file : QDir(root).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot |
                                                           QDir::Hidden, QDir::Name)) {
                if (file.isDir() && !file.isSymLink()) {
                    if (contents) {
                        const auto relative = QDir(runtime).relativeFilePath(file.absoluteFilePath());
                        if (relative == "zmrobo" || relative == "zmrobo3d" || relative == "vex/sdk")
                            continue;
                    }
                    if (file.fileName() != "CMakeFiles" && file.fileName() != ".git")
                        pending << file.absoluteFilePath();
                } else if (file.isFile() && headerInput(file.fileName())) {
                    if (contents) {
                        QByteArray digest;
                        if (!desktopDigest(file.absoluteFilePath(), &digest, &error))
                            return false;
                        (*headers)[file.absoluteFilePath()] = QString::fromLatin1(digest);
                    } else
                        (*headers)[file.absoluteFilePath()] = true;
                }
            }
        }
        return true;
    };
    if (!scanHeaders({runtime}, &m_desktopRuntimeHeaders, true)) {
        failDesktopBuild(error);
        return;
    }
    QStringList includeRoots{sourceDirectory};
    const auto runtimeList = desktopRuntimeSources(runtime);
    if (portable && !m_desktopMsvc && extraFlags.isEmpty()) {
        m_desktopRuntimeArchive = desktopRuntimeArchive(runtime, m_bundleDigest, runtimeList, m_desktopRuntimeHeaders);
        if (!m_desktopRuntimeArchive.isEmpty())
            m_desktopContext["runtimeArchive"] = m_desktopRuntimeArchive;
    }
    for (const auto &source : sources)
        if (!runtimeList.contains(source)) {
            includeRoots << QFileInfo(source).absolutePath();
            if (m_preparedSourceDirectories.contains(QFileInfo(source).absoluteFilePath()))
                includeRoots << m_preparedSourceDirectories.value(QFileInfo(source).absoluteFilePath());
        }
    if (!scanHeaders(includeRoots, &m_desktopProjectHeaders, false)) {
        failDesktopBuild(error);
        return;
    }
    includeRoots.clear();
    for (int i = 0; i < extraFlags.size(); ++i) {
        const auto flag = extraFlags[i];
        if ((flag == "-I" || flag == "-isystem" || flag == "-iquote" || flag == "/I") &&
            i + 1 < extraFlags.size())
            includeRoots << absoluteBuildPath(extraFlags[++i], m_process.workingDirectory());
        else if ((flag.startsWith("-I") || flag.startsWith("/I")) && flag.size() > 2)
            includeRoots << absoluteBuildPath(flag.mid(2), m_process.workingDirectory());
    }
    for (const auto &key : {"CPATH", "CPLUS_INCLUDE_PATH"})
        includeRoots << environment.value(key).split(QDir::listSeparator(), Qt::SkipEmptyParts);
    if (m_desktopMsvc)
        includeRoots << environment.value("INCLUDE").split(';', Qt::SkipEmptyParts);
    QJsonObject includeInventory;
    if (!scanHeaders(includeRoots, &includeInventory, false)) {
        failDesktopBuild(error);
        return;
    }
    m_desktopContext["includeInventory"] = includeInventory;
    QByteArray portDigest;
    if (!desktopDigest(portHeader, &portDigest, &error)) {
        failDesktopBuild(error);
        return;
    }
    m_desktopProjectHeaders[portHeader] = QString::fromLatin1(portDigest);
    QStringList common;
    if (m_desktopMsvc)
        common << "/nologo" << "/std:c++17" << "/EHsc" << "/utf-8" << "/W3" << "/MD" << "/I" + runtime;
    else
        common << "-std=c++17" << "-O0" << "-g0" << "-pthread" << "-I" << runtime;
    for (const auto &source : sources) {
        if (!m_desktopRuntimeArchive.isEmpty() && runtimeList.contains(source))
            continue;
        DesktopUnit unit;
        unit.source = QFileInfo(source).absoluteFilePath();
        if (unit.source == QFileInfo(sources.first()).absoluteFilePath())
            unit.fixedInputs << QFileInfo(studentSource).absoluteFilePath();
        if (m_preparedSourceInputs.contains(unit.source))
            unit.fixedInputs << m_preparedSourceInputs.value(unit.source);
        unit.runtime = runtimeList.contains(source);
        unit.arguments = common;
        if (!unit.runtime) {
            const auto originalDirectory = m_preparedSourceDirectories.value(unit.source);
            if (!originalDirectory.isEmpty()) {
                if (m_desktopMsvc)
                    unit.arguments << "/I" + originalDirectory;
                else
                    unit.arguments << "-iquote" << originalDirectory;
            }
            if (m_desktopMsvc)
                unit.arguments << "/I" + sourceDirectory << "/FI" + portHeader;
            else
                unit.arguments << "-I" << sourceDirectory << "-include" << portHeader;
        }
        unit.arguments << extraFlags;
        QJsonArray arguments;
        for (const auto &argument : unit.arguments)
            arguments.append(argument);
        unit.context = {{"build", m_desktopContext}, {"source", unit.source}, {"arguments", arguments},
                        {"headers", m_desktopRuntimeHeaders}};
        if (!unit.runtime)
            unit.context["projectHeaders"] = m_desktopProjectHeaders;
        const auto root = unit.runtime ? globalCache : QDir(buildDirectory).filePath(".desktop-objects");
        // Keep compiler paths comfortably below legacy Windows MAX_PATH. Full hashes
        // remain in the proof and are checked even though directory names are shorter.
        unit.directory = QDir(root).filePath(QString::fromLatin1(jsonDigest(unit.context).left(32)));
        unit.manifest = QDir(unit.directory).filePath("object.json");
        if (!QDir().mkpath(unit.directory)) {
            failDesktopBuild(tr("Не удалось создать папку кэша 2D: %1").arg(unit.directory));
            return;
        }
        m_desktopUnits << unit;
    }
    m_desktopLinkArguments.clear();
    if (m_desktopMsvc)
        m_desktopLinkArguments << "/nologo" << "/MD";
    else {
        m_desktopLinkArguments << "-pthread";
        if (portable)
            m_desktopLinkArguments << "-static" << "-static-libgcc" << "-static-libstdc++";
    }
    m_desktopExtraFlags = extraFlags;
    if (qEnvironmentVariableIsSet("ROBOMOST_BUILD_TRACE"))
        qInfo() << "Desktop context and header fingerprint ms" << trace.elapsed();
    emit output(tr("\nСборка для 2D-модели\nКомпилятор: %1\n").arg(m_desktopCompiler));
    if (reuseDesktopProgram())
        return;
    nextDesktopUnit();
}

void BuildManager::desktopProgramReady() {
    emit output(tr("Программа не изменилась. Используется готовая программа для 2D.\n"));
    m_stage = DesktopReady;
    QTimer::singleShot(0, this, [this] {
        if (m_stage != DesktopReady)
            return;
        if (m_desktopChecking) {
            m_desktopChecking = false;
            m_probeTimer.stop();
            m_stage = DesktopCheckBuild;
            finishDesktopCompilerCheck(0, QProcess::NormalExit);
            return;
        }
        m_stage = Idle;
        emit finished(!m_cancelled, m_binary, Desktop);
    });
}

bool BuildManager::reuseDesktopProgram() {
    const auto proof = readProof(m_desktopProof);
    const auto units = proof.value("compiledInputs").toObject();
    if (proof.value("format") != "robomost-desktop-program" || proof.value("schemaVersion").toInt() != 1 ||
        units.size() != m_desktopUnits.size() ||
        proof.value("linkArguments") != QJsonArray::fromStringList(m_desktopLinkArguments + m_desktopExtraFlags))
        return false;
    QString error;
    for (auto &unit : m_desktopUnits) {
        const auto previous = units.value(unit.source).toObject();
        const auto dependencies = previous.value("dependencies").toObject();
        if (!dependencies.contains(unit.source) ||
            previous.value("contextSha256") != QString::fromLatin1(jsonDigest(unit.context)) ||
            !desktopUnitInputs(unit, dependencies.keys(), &error) || dependencies != unit.dependencies)
            return false;
    }
    QByteArray digest;
    if (!desktopDigest(m_binary, &digest, &error) || proof.value("binarySha256") != QString::fromLatin1(digest))
        return false;
    desktopProgramReady();
    return true;
}

bool BuildManager::checkDesktopRuntimeArchive(QString *error) const {
    if (m_desktopRuntimeArchive.isEmpty())
        return true;
    QByteArray digest;
    if (!fileContentDigest(m_desktopRuntimeArchive.value("path").toString(), &digest, error))
        return false;
    if (m_desktopRuntimeArchive.value("sha256") == QString::fromLatin1(digest))
        return true;
    *error = tr("Библиотека симулятора изменилась во время сборки. Запусти программу ещё раз.");
    return false;
}

void BuildManager::failDesktopBuild(const QString &error) {
    if (!error.isEmpty())
        emit output(error + '\n');
    const auto compilers = m_desktopCompilers;
    m_desktopCompilers.clear();
    for (auto *process : compilers) {
        process->disconnect(this);
        process->kill();
    }
    for (auto *process : compilers) {
        process->waitForFinished(1000);
        process->deleteLater();
    }
    for (const auto &unit : m_desktopUnits) {
        if (!unit.temporaryObject.isEmpty()) QFile::remove(unit.temporaryObject);
        if (!unit.temporaryDependencies.isEmpty()) QFile::remove(unit.temporaryDependencies);
    }
    if (!m_desktopTemporaryBinary.isEmpty()) QFile::remove(m_desktopTemporaryBinary);
    if (m_desktopChecking) {
        m_desktopChecking = false;
        m_probeTimer.stop();
        m_probeError += error.toUtf8();
        m_stage = DesktopCheckBuild;
        finishDesktopCompilerCheck(-1, QProcess::CrashExit);
        return;
    }
    m_stage = Idle;
    emit finished(false, m_binary, Desktop);
}

void BuildManager::nextDesktopUnit() {
    QElapsedTimer trace;
    trace.start();
    if (m_cancelled) {
        failDesktopBuild(QString());
        return;
    }
    QString error;
    while (m_desktopUnitIndex < m_desktopUnits.size() && m_desktopCompilers.size() < m_desktopCompileJobs) {
        const auto index = m_desktopUnitIndex++;
        auto &unit = m_desktopUnits[index];
        const auto proof = readProof(unit.manifest);
        const auto dependencies = proof.value("dependencies").toObject().keys();
        const bool inputsAvailable = desktopUnitInputs(unit, dependencies, &error);
        const bool valid = proof.value("format") == "robomost-desktop-object" &&
            proof.value("schemaVersion").toInt() == 1 && inputsAvailable &&
            proof.value("inputSha256").toString() == QString::fromLatin1(unit.inputDigest);
        unit.object = proof.value("object").toString();
        QByteArray objectDigest;
        if (valid && QFileInfo(unit.object).absolutePath() == unit.directory &&
            desktopDigest(unit.object, &objectDigest, &error) &&
            proof.value("objectSha256").toString() == QString::fromLatin1(objectDigest)) {
            unit.objectDigest = objectDigest;
            continue;
        }
        error.clear(); // Missing/changed cache inputs cause a rebuild, never a stale success.
        if (!inputsAvailable && !desktopUnitInputs(unit, {}, &error)) {
            failDesktopBuild(error);
            return;
        }
        const auto nonce = QUuid::createUuid().toString(QUuid::Id128);
        unit.temporaryObject = QDir(unit.directory).filePath("pending-" + nonce + (m_desktopMsvc ? ".obj" : ".o"));
        unit.temporaryDependencies = QDir(unit.directory).filePath("pending-" + nonce + ".d");
        auto arguments = unit.arguments;
        if (m_desktopMsvc)
            arguments << "/c" << "/showIncludes" << unit.source << "/Fo" + unit.temporaryObject;
        else
            arguments << "-c" << "-MD" << "-MF" << unit.temporaryDependencies << "-MT" << "studio_object"
                      << unit.source << "-o" << unit.temporaryObject;
        auto *process = new QProcess(this);
        process->setProcessEnvironment(m_process.processEnvironment());
        process->setWorkingDirectory(m_process.workingDirectory());
        process->setProcessChannelMode(QProcess::MergedChannels);
        m_desktopCompilers.insert(process);
        if (!m_desktopMsvc)
            connect(process, &QProcess::readyRead, this, [this, process] {
                emit output(QString::fromLocal8Bit(process->readAll()));
            });
        connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this, process, index](int code, QProcess::ExitStatus status) {
                    m_desktopCompilers.remove(process);
                    const auto diagnostics = process->readAll();
                    process->deleteLater();
                    if (!m_desktopMsvc && !diagnostics.isEmpty())
                        emit output(QString::fromLocal8Bit(diagnostics));
                    finishDesktopUnit(index, diagnostics, code, status);
                });
        connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError failure) {
            if (failure == QProcess::FailedToStart)
                failDesktopBuild(tr("Не удалось запустить средство сборки: %1").arg(process->errorString()));
        });
        m_stage = DesktopCompile;
        emit output(tr("Компиляция: %1\n").arg(QFileInfo(unit.source).fileName()));
        if (!m_desktopCompilers.contains(process))
            return;
        process->start(m_desktopCompiler, arguments);
        // On Windows FailedToStart can be delivered during start().
        if (!m_desktopCompilers.contains(process))
            return;
    }
    if (!m_desktopCompilers.isEmpty())
        return;

    QJsonArray objects;
    if (qEnvironmentVariableIsSet("ROBOMOST_BUILD_TRACE"))
        qInfo() << "Desktop object cache validation ms" << trace.elapsed();
    auto arguments = m_desktopLinkArguments;
    QMap<QString, QByteArray> verified;
    for (const auto &unit : m_desktopUnits) {
        // Verify every dependency again before linking, in case a source was edited
        // while another translation unit was compiling.
        const auto expected = unit.dependencies;
        for (auto it = expected.begin(); it != expected.end(); ++it) {
            if (!verified.contains(it.key())) {
                QByteArray digest;
                if (!fileContentDigest(it.key(), &digest, &error)) {
                    failDesktopBuild(error);
                    return;
                }
                verified[it.key()] = digest;
            }
            if (it.value() != QString::fromLatin1(verified.value(it.key()))) {
                failDesktopBuild(tr("Исходники изменились во время сборки. Запусти программу ещё раз."));
                return;
            }
        }
        objects.append(QJsonObject{{"path", unit.object}, {"sha256", QString::fromLatin1(unit.objectDigest)}});
        arguments << unit.object;
    }
    if (qEnvironmentVariableIsSet("ROBOMOST_BUILD_TRACE"))
        qInfo() << "Desktop dependency recheck ms" << trace.elapsed();
    QJsonArray linkFlags;
    for (const auto &argument : m_desktopLinkArguments + m_desktopExtraFlags)
        linkFlags.append(argument);
    m_desktopLinkInputs = {{"build", m_desktopContext}, {"objects", objects}, {"arguments", linkFlags}};
    const auto digest = QString::fromLatin1(jsonDigest(m_desktopLinkInputs));
    const auto proof = readProof(m_desktopProof);
    QByteArray binaryDigest;
    if (proof.value("format") == "robomost-desktop-program" && proof.value("schemaVersion").toInt() == 1 &&
        proof.value("inputSha256").toString() == digest &&
        desktopDigest(m_binary, &binaryDigest, &error) &&
        proof.value("binarySha256").toString() == QString::fromLatin1(binaryDigest)) {
        desktopProgramReady();
        return;
    }
    if (QFileInfo::exists(m_desktopProof) && !QFile::remove(m_desktopProof)) {
        failDesktopBuild(tr("Не удалось обновить кэш готовой программы 2D."));
        return;
    }
    m_desktopTemporaryBinary = m_binary + ".pending-" + QUuid::createUuid().toString(QUuid::Id128)
#ifdef Q_OS_WIN
        + ".exe"
#endif
        ;
    // Static -l archives must follow the objects whose unresolved symbols they
    // provide. Passing extra libraries before the objects silently discards them.
    if (!checkDesktopRuntimeArchive(&error)) {
        failDesktopBuild(error);
        return;
    }
    if (!m_desktopRuntimeArchive.isEmpty())
        arguments << m_desktopRuntimeArchive.value("path").toString();
    arguments << m_desktopExtraFlags;
    if (m_desktopMsvc)
        arguments << "/Fe:" + m_desktopTemporaryBinary << "/link" << "ws2_32.lib";
    else {
        arguments << "-o" << m_desktopTemporaryBinary;
#ifdef Q_OS_WIN
        arguments << "-lws2_32";
#endif
    }
    emit output(tr("Сборка программы…\n"));
    m_stage = DesktopLink;
    m_process.start(m_desktopCompiler, arguments);
}

void BuildManager::finishDesktopUnit(int index, QByteArray diagnostics, int code, QProcess::ExitStatus status) {
    bool success = code == 0 && status == QProcess::NormalExit && !m_cancelled;
    QString error;
    auto &unit = m_desktopUnits[index];
    QStringList dependencies;
    if (m_desktopMsvc) {
        for (const auto &bytes : diagnostics.split('\n')) {
            const auto line = QString::fromLocal8Bit(bytes);
            auto text = line.trimmed();
            const auto prefix = QStringLiteral("Note: including file:");
            if (text.startsWith(prefix)) {
                const auto rawPath = bytes.mid(bytes.indexOf("Note: including file:") + prefix.size()).trimmed();
                dependencies << decodeDependencyPath(rawPath, m_process.workingDirectory());
            }
            else {
                // English VSLANG is preferred. A successful localized MSVC still
                // prints the absolute header path after its localized prefix.
                const auto match = QRegularExpression("(?:^|: )([A-Za-z]:[\\\\/].*|/.*)$").match(text);
                if (match.hasMatch() && QFileInfo(match.captured(1)).isFile())
                    dependencies << match.captured(1);
                else {
                    const auto utf8 = QRegularExpression("(?:^|: )([A-Za-z]:[\\\\/].*|/.*)$")
                                          .match(QString::fromUtf8(bytes).trimmed());
                    if (utf8.hasMatch() && QFileInfo(utf8.captured(1)).isFile())
                        dependencies << utf8.captured(1);
                    else if (!text.isEmpty())
                        emit output(line + '\n');
                }
            }
        }
    } else {
        QFile file(unit.temporaryDependencies);
        if (file.open(QIODevice::ReadOnly))
            dependencies = makeDependencies(file.readAll(), m_process.workingDirectory());
        if (dependencies.isEmpty() && success) {
            success = false;
            error = tr("Компилятор не создал список зависимостей программы 2D.");
        }
    }
    // Do not certify a different source as the one compiled by this process.
    const auto previousDependencies = unit.dependencies;
    m_desktopDigests.clear();
    for (auto it = previousDependencies.begin(); success && it != previousDependencies.end(); ++it) {
        QByteArray digest;
        if (!desktopDigest(it.key(), &digest, &error) || it.value() != QString::fromLatin1(digest)) {
            success = false;
            error = tr("Исходники изменились во время сборки. Запусти программу ещё раз.");
        }
    }
    if (success && (!desktopUnitInputs(unit, dependencies, &error) ||
                    !desktopDigest(unit.temporaryObject, &unit.objectDigest, &error)))
        success = false;
    if (!success) {
        failDesktopBuild(error);
        return;
    }
    unit.object = QDir(unit.directory).filePath(QString::fromLatin1(unit.inputDigest.left(32)) + '-' +
        QString::fromLatin1(unit.objectDigest.left(16)) + (m_desktopMsvc ? ".obj" : ".o"));
    if (QFileInfo::exists(unit.object)) {
        QByteArray current;
        if (fileContentDigest(unit.object, &current, &error) && current == unit.objectDigest)
            QFile::remove(unit.temporaryObject);
        else if (!QFile::remove(unit.object) || !QFile::rename(unit.temporaryObject, unit.object)) {
            failDesktopBuild(tr("Не удалось обновить объектный файл программы 2D."));
            return;
        }
    } else if (!QFile::rename(unit.temporaryObject, unit.object)) {
        failDesktopBuild(tr("Не удалось сохранить объектный файл программы 2D."));
        return;
    }
    QFile::remove(unit.temporaryDependencies);
    const QJsonObject proof{{"format", "robomost-desktop-object"}, {"schemaVersion", 1},
        {"inputSha256", QString::fromLatin1(unit.inputDigest)}, {"dependencies", unit.dependencies},
        {"object", unit.object}, {"objectSha256", QString::fromLatin1(unit.objectDigest)}};
    if (!writeProof(unit.manifest, proof, &error)) {
        failDesktopBuild(error);
        return;
    }
    nextDesktopUnit();
}

void BuildManager::finishDesktopStage(int code, QProcess::ExitStatus status) {
    const bool success = code == 0 && status == QProcess::NormalExit && !m_cancelled;
    QString error;
    QByteArray binaryDigest;
    if (!success || !fileContentDigest(m_desktopTemporaryBinary, &binaryDigest, &error) ||
        !checkDesktopRuntimeArchive(&error)) {
        failDesktopBuild(error);
        return;
    }
    QMap<QString, QByteArray> verified;
    for (const auto &unit : m_desktopUnits)
        for (auto it = unit.dependencies.begin(); it != unit.dependencies.end(); ++it) {
            if (!verified.contains(it.key())) {
                QByteArray digest;
                if (!fileContentDigest(it.key(), &digest, &error)) {
                    failDesktopBuild(error);
                    return;
                }
                verified[it.key()] = digest;
            }
            if (it.value() != QString::fromLatin1(verified.value(it.key()))) {
                failDesktopBuild(tr("Исходники изменились во время сборки. Запусти программу ещё раз."));
                return;
            }
        }
    if ((QFileInfo::exists(m_binary) && !QFile::remove(m_binary)) ||
        !QFile::rename(m_desktopTemporaryBinary, m_binary)) {
        failDesktopBuild(tr("Не удалось заменить готовую программу 2D. Закрой её и повтори запуск."));
        return;
    }
    QJsonObject compiledInputs;
    for (const auto &unit : m_desktopUnits)
        compiledInputs[unit.source] = QJsonObject{
            {"contextSha256", QString::fromLatin1(jsonDigest(unit.context))}, {"dependencies", unit.dependencies}};
    const QJsonObject proof{{"format", "robomost-desktop-program"}, {"schemaVersion", 1},
        {"inputSha256", QString::fromLatin1(jsonDigest(m_desktopLinkInputs))},
        {"binarySha256", QString::fromLatin1(binaryDigest)}, {"compiledInputs", compiledInputs},
        {"linkArguments", QJsonArray::fromStringList(m_desktopLinkArguments + m_desktopExtraFlags)}};
    if (!writeProof(m_desktopProof, proof, &error)) {
        failDesktopBuild(error);
        return;
    }
    if (m_desktopChecking) {
        m_desktopChecking = false;
        m_probeTimer.stop();
        m_stage = DesktopCheckBuild;
        finishDesktopCompilerCheck(0, QProcess::NormalExit);
    } else {
        m_stage = Idle;
        emit finished(true, m_binary, Desktop);
    }
}

void BuildManager::build(const QString &source, const QString &directory, Target target,
                         const std::optional<QString> &sourceBuffer) {
    if (busy())
        return;
    m_target = target;
    m_brickFirstError.clear();
    m_brickOutputLine.clear();
    m_brickErrorLine.clear();
    m_cancelled = false;
    m_pendingSourceBuffer = sourceBuffer;
    m_verifiedDesktopTools.clear();
    QJsonObject portable;
    QMap<QString, QByteArray> verifiedToolDigests;
    const bool usePortable = normalWindowsBundle() && !m_developerCompilerOverride;
    m_activeBundledBuild = usePortable;
    if (usePortable) {
        QString error;
        portable = verifyBundledToolchain(target, &error, &verifiedToolDigests);
        if (portable.isEmpty()) {
            emit installationIncomplete(error);
            emit finished(false, {}, target);
            return;
        }
        if (target == Desktop)
            m_verifiedDesktopTools = verifiedToolDigests;
        m_bundleDigest = portable.value("manifestSha256").toString();
        if (target == Desktop && m_verifiedDesktopDigest != m_bundleDigest &&
            !nativeProofExists(m_bundleDigest, "desktop") &&
            desktopRuntimeArchiveProof(runtimeDirectory(), m_bundleDigest).isEmpty()) {
            startDesktopCompilerCheck(portable, source, directory);
            return;
        }
    }
    if (target == Brick && !m_toolchainResolved && discoverBrickToolchain(source, directory))
        return;
    const auto runtime = runtimeDirectory();
    if (!QFileInfo::exists(runtime + "/ev3.h")) {
        emit output(tr("Не найдена библиотека EV3: %1\n").arg(runtime));
        emit finished(false, {}, target);
        return;
    }
    QDir().mkpath(directory);
    QString wrapper = QDir(directory).absoluteFilePath("student_wrapper.cpp"), wrapperError;
    const auto portHeader = QDir(directory).absoluteFilePath("studio_ports.h");
    QFile studentSource(source);
    auto portConfiguration = m_robotConfiguration;
    if (studentSource.open(QIODevice::ReadOnly)) {
        portConfiguration = PortDeclarations::programConfiguration(QString::fromUtf8(studentSource.readAll()), portConfiguration);
        studentSource.close();
    }
    if (!ProjectResources::writePortHeader(portConfiguration, portHeader, &wrapperError) ||
        !ProjectResources::writeDeviceConfig(
            m_robotConfiguration, QDir(directory).absoluteFilePath("studio-config.txt"), &wrapperError) ||
        !ProjectResources::stageAssets(m_projectDirectory.isEmpty() ? QFileInfo(source).absolutePath()
                                                                    : m_projectDirectory,
                                       m_assets, directory, &wrapperError)) {
        emit output(wrapperError);
        emit finished(false, {}, target);
        return;
    }
    if (!makeStudentWrapper(source, wrapper, &wrapperError, true, sourceBuffer)) {
        emit output(wrapperError);
        emit finished(false, {}, target);
        return;
    }
    // Keep the on-disk student files intact. Generated translation units are
    // stable by content, so the immutable desktop/ARM cache sees every change
    // to the syntax transformation as well as every original source change.
    m_preparedSourceDirectories.clear();
    m_preparedSourceInputs.clear();
    QStringList preparedAdditionalSources, additionalSourceDirectories;
    for (const auto &file : m_additionalSources) {
        if (QFileInfo(file).canonicalFilePath() == QFileInfo(source).canonicalFilePath() ||
            !QFileInfo::exists(file))
            continue;
        const auto absolute = QFileInfo(file).absoluteFilePath();
        if (QFileInfo(absolute).suffix().compare("c", Qt::CaseInsensitive) == 0) {
            // The task extension is C++. Retain a C helper's original language
            // and linkage for the ARM CMake project.
            if (!preparedAdditionalSources.contains(absolute)) {
                preparedAdditionalSources << absolute;
                additionalSourceDirectories << QFileInfo(absolute).absolutePath();
            }
            continue;
        }
        const auto identity = QString::fromLatin1(QCryptographicHash::hash(
            absolute.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
        const auto prepared = QDir(directory).absoluteFilePath(".task-sources/" + identity + ".cpp");
        if (preparedAdditionalSources.contains(prepared))
            continue;
        if (!QDir().mkpath(QFileInfo(prepared).absolutePath()) ||
            !makeStudentWrapper(absolute, prepared, &wrapperError, false)) {
            emit output(wrapperError);
            emit finished(false, {}, target);
            return;
        }
        preparedAdditionalSources << prepared;
        additionalSourceDirectories << QFileInfo(absolute).absolutePath();
        m_preparedSourceDirectories[prepared] = QFileInfo(absolute).absolutePath();
        m_preparedSourceInputs[prepared] = absolute;
    }
    if (target == Brick) {
        const bool useWsl = !usePortable && QSettings().value("compiler/armUseWsl", false).toBool();
        auto environment = usePortable ? bundleEnvironment(portable)
                           : useWsl    ? QProcessEnvironment::systemEnvironment()
                                       : compilerEnvironment(m_developerCompilerOverride);
        auto distro = QSettings().value("compiler/wslDistro", "Ubuntu").toString().trimmed();
        if (distro.isEmpty())
            distro = "Ubuntu";
        auto findTool = [&](const QString &name, const QString &setting) {
            if (usePortable)
                return portable.value(name).toString();
            QString configured = QSettings().value(setting).toString();
            if (!configured.isEmpty())
                return configured;
            auto paths = environment.value("PATH").split(QDir::listSeparator());
            const auto vs = environment.value("VSINSTALLDIR");
            if (!vs.isEmpty())
                paths << QDir(vs).filePath("Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin")
                      << QDir(vs).filePath("Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja");
            paths << ApplicationPaths::dataDirectory() + "/tools";
#ifdef Q_OS_MACOS
            paths.prepend(ApplicationPaths::dataDirectory() + "/toolchains/desktop/bin");
#endif
            return QStandardPaths::findExecutable(name, paths);
        };
        auto cpp = usePortable ? portable.value("compiler").toString()
                               : QSettings().value("compiler/arm").toString();
        if (cpp.isEmpty() && useWsl)
            cpp = "/opt/ev3-studio-toolchain/bin/arm-c4ev3-linux-uclibceabi-g++";
        if (cpp.isEmpty()) {
            QStringList armPaths = {ApplicationPaths::dataDirectory() + "/toolchains/ev3/bin",
                                    QString::fromUtf8(STUDIO_SOURCE_DIR) + "/toolchains/ev3/bin"};
            armPaths << environment.value("PATH").split(QDir::listSeparator());
            for (const auto &name : QStringList{"arm-c4ev3-linux-uclibceabi-g++",
                                                "arm-c4ev3-linux-gnueabi-g++", "arm-linux-gnueabi-g++"}) {
                cpp = QStandardPaths::findExecutable(name, armPaths);
                if (!cpp.isEmpty())
                    break;
            }
        }
        if (cpp.isEmpty()) {
            failBrickToolchain(tr("Для программы на кирпиче нужен отдельный ARM/Linux-компилятор EV3. "
                                  "Установи локальный комплект или выбери существующий в настройках."));
            return;
        }
        auto cc = usePortable ? portable.value("cCompiler").toString()
                              : QSettings().value("compiler/armC").toString();
        if (cc.isEmpty()) {
            cc = cpp;
            auto end = cc.lastIndexOf("g++");
            if (end >= 0)
                cc.replace(end, 3, "gcc");
            else {
                emit output(tr("Для выбранного ARM-компилятора укажи также compiler/armC (C-компилятор).\n"));
                emit finished(false, {}, target);
                return;
            }
        }
        QString configureProgram, sourcePath = QFileInfo(source).absoluteFilePath(), runtimePath = runtime;
        QStringList configurePrefix, buildPrefix;
        m_buildDirectory = QFileInfo(directory).absoluteFilePath();
        m_binary = QDir(m_buildDirectory).absoluteFilePath("program.elf");
        QString cmakeBuildPath = m_buildDirectory, wrapperPath = wrapper, headerPath = portHeader, ninja;
        QString wsl;
        auto wslPath = [&](const QString &path) -> QString {
            const int cached = m_wslHostPaths.indexOf(QFileInfo(path).absoluteFilePath());
            if (cached >= 0 && cached < m_wslLinuxPaths.size())
                return m_wslLinuxPaths[cached];
            QProcess convert;
            convert.start(wsl, {"--distribution", distro, "--exec", "wslpath", "-a", "-u",
                                QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath())});
            if (!convert.waitForFinished(15000) || convert.exitCode() != 0) {
                emit output(tr("WSL не смог преобразовать путь: %1\n%2\n")
                                .arg(path, QString::fromUtf8(convert.readAllStandardError())));
                return {};
            }
            return QString::fromUtf8(convert.readAllStandardOutput()).trimmed();
        };
        if (useWsl) {
#ifdef Q_OS_WIN
            wsl = QStandardPaths::findExecutable("wsl.exe");
            if (wsl.isEmpty())
                wsl = qEnvironmentVariable("WINDIR") + "/System32/wsl.exe";
            if (!QFileInfo::exists(wsl)) {
                emit output(tr("Не найден WSL. Установи Ubuntu командой wsl --install -d Ubuntu и выполни "
                               "scripts/setup-ev3-wsl.ps1.\n"));
                emit finished(false, {}, target);
                return;
            }
            sourcePath = wslPath(sourcePath);
            runtimePath = wslPath(runtimePath);
            cmakeBuildPath = wslPath(m_buildDirectory);
            wrapperPath = wslPath(wrapper);
            headerPath = wslPath(portHeader);
            if (sourcePath.isEmpty() || runtimePath.isEmpty() || cmakeBuildPath.isEmpty() ||
                wrapperPath.isEmpty() || headerPath.isEmpty()) {
                emit finished(false, {}, target);
                return;
            }
            m_cmake = QSettings().value("compiler/wslCmake", "/usr/bin/cmake").toString();
            ninja = QSettings().value("compiler/wslNinja", "/usr/bin/ninja").toString();
            configureProgram = wsl;
            configurePrefix = QStringList{"--distribution", distro, "--exec", m_cmake};
            buildPrefix = configurePrefix;
#else
            emit output(tr("Режим WSL предназначен для Windows. На Linux укажи локальный ARM-компилятор и "
                           "отключи WSL.\n"));
            emit finished(false, {}, target);
            return;
#endif
        } else {
            m_cmake = findTool("cmake", "compiler/cmake");
            ninja = findTool("ninja", "compiler/ninja");
            if (m_cmake.isEmpty() || ninja.isEmpty()) {
                emit output(tr(
                    "Для сборки EV3 нужны CMake и Ninja. Добавь их в PATH или укажи пути в настройках.\n"));
                emit finished(false, {}, target);
                return;
            }
            if (usePortable) {
                runtimePath = brickToolPath(runtimePath);
                cmakeBuildPath = brickToolPath(cmakeBuildPath);
                sourcePath = brickToolPath(sourcePath);
                wrapperPath = brickToolPath(wrapperPath);
                headerPath = brickToolPath(headerPath);
                cpp = brickToolPath(cpp);
                cc = brickToolPath(cc);
                ninja = brickToolPath(ninja);
                m_cmake = brickToolPath(m_cmake);
            }
            configureProgram = m_cmake;
        }
        if (!QFileInfo::exists(runtime + "/brick/CMakeLists.txt")) {
            emit output(tr("Не найден runtime/brick/CMakeLists.txt.\n"));
            emit finished(false, {}, target);
            return;
        }
        QJsonObject buildInputs;
        QString buildInputError;
        // Native SDKs are hashed directly. WSL tools are fingerprinted below inside their distro.
        if (!brickBuildInputs(runtime, useWsl ? QStringList{} : QStringList{cpp, cc, m_cmake, ninja},
                              usePortable ? m_bundleDigest : QString(), environment, verifiedToolDigests,
                              &buildInputs, &buildInputError)) {
            emit output(buildInputError + '\n');
            emit finished(false, {}, target);
            return;
        }
        if (useWsl) {
            QProcess fingerprint;
            fingerprint.setProcessEnvironment(environment);
            const QString script =
                "set -eu; for tool in \"$@\"; do case \"$tool\" in /*) path=$tool;; "
                "*) path=$(command -v \"$tool\");; esac; sha256sum -- \"$path\"; done";
            fingerprint.start(wsl, {"--distribution", distro, "--exec", "sh", "-c", script,
                                     "studio-toolchain", cpp, cc, m_cmake, ninja});
            if (!fingerprint.waitForFinished(15000) || fingerprint.exitStatus() != QProcess::NormalExit ||
                fingerprint.exitCode() != 0) {
                fingerprint.kill();
                fingerprint.waitForFinished(2000);
                emit output(tr("Не удалось проверить содержимое инструментов в WSL.\n") +
                            QString::fromUtf8(fingerprint.readAllStandardError()));
                emit finished(false, {}, target);
                return;
            }
            buildInputs["wslDistribution"] = distro;
            buildInputs["wslToolContentSha256"] = QString::fromLatin1(QCryptographicHash::hash(
                fingerprint.readAllStandardOutput(), QCryptographicHash::Sha256).toHex());
        }
        bool invalidated = false;
        if (!prepareBrickBuildCache(m_buildDirectory, buildInputs, &invalidated, &buildInputError)) {
            emit output(buildInputError);
            emit finished(false, {}, target);
            return;
        }
        if (invalidated)
            emit output(tr("Библиотека EV3 или инструменты изменились. Обновляем кэш ARM-сборки.\n"));
        // A build directory may survive moving the project or switching from native Windows to WSL.
        // Only generated CMake metadata is discarded; student sources and staged assets are retained.
        QFile cache(QDir(m_buildDirectory).filePath("CMakeCache.txt"));
        if (cache.open(QIODevice::ReadOnly)) {
            const auto text = QString::fromUtf8(cache.readAll());
            cache.close();
            auto cachedValue = [&](const QString &name) {
                const auto match =
                    QRegularExpression("^" + name + ":[^=]*=(.*)$", QRegularExpression::MultilineOption)
                        .match(text);
                return match.hasMatch() ? match.captured(1).trimmed() : QString();
            };
            const auto home = cachedValue("CMAKE_HOME_DIRECTORY"),
                       compiler = cachedValue("CMAKE_CXX_COMPILER");
            if ((!home.isEmpty() && home != runtimePath + "/brick") ||
                (!compiler.isEmpty() && compiler != cpp)) {
                if (!cache.remove() ||
                    !removeGeneratedPath(QDir(m_buildDirectory).filePath("CMakeFiles"))) {
                    emit output(tr("Не удалось обновить служебный кэш ARM-сборки. Закрой другие сборки и "
                                   "повтори попытку.\n"));
                    emit finished(false, {}, target);
                    return;
                }
            }
        }
        QStringList args = configurePrefix;
        args << "-S" << runtimePath + "/brick" << "-B" << cmakeBuildPath << "-G" << "Ninja"
             << "-DCMAKE_MAKE_PROGRAM=" + ninja << "-DCMAKE_C_COMPILER=" + cc << "-DCMAKE_CXX_COMPILER=" + cpp
             << "-DSTUDENT_SOURCE=" + sourcePath << "-DSTUDENT_WRAPPER=" + wrapperPath
             << "-DSTUDENT_CONFIG_HEADER=" + headerPath << "-DCMAKE_BUILD_TYPE=Release"
             << "-DEV3STUDIO_STATIC=ON";
        QStringList extraSources;
        for (const auto &file : preparedAdditionalSources) {
            auto extra = useWsl ? wslPath(file) : QFileInfo(file).absoluteFilePath();
            if (extra.isEmpty()) {
                emit finished(false, {}, target);
                return;
            }
            extraSources << (usePortable ? brickToolPath(extra) : extra);
        }
        args << "-DSTUDENT_EXTRA_SOURCES=" + extraSources.join(';');
        QStringList extraDirectories;
        for (const auto &path : additionalSourceDirectories) {
            const auto converted = useWsl ? wslPath(path) : path;
            if (converted.isEmpty()) {
                emit finished(false, {}, target);
                return;
            }
            extraDirectories << (usePortable ? brickToolPath(converted) : converted);
        }
        args << "-DSTUDENT_EXTRA_SOURCE_DIRS=" + extraDirectories.join(';');
        QString extraFlags;
        if (usePortable) {
            QStringList flags;
            for (const auto &flag : portable.value("flags").toArray())
                flags << flag.toString();
            extraFlags = flags.join(' ');
            args << "-DCMAKE_C_FLAGS=" + extraFlags;
        } else {
#ifdef Q_OS_MACOS
            const auto armBin = QDir(ApplicationPaths::dataDirectory()).filePath("toolchains/ev3/bin");
            if (QFileInfo(cpp).absolutePath() == armBin) {
                extraFlags = QStringLiteral("-mcpu=arm926ej-s -mfloat-abi=soft");
                args << "-DCMAKE_C_FLAGS=" + extraFlags;
            }
#endif
            extraFlags = QSettings().value("compiler/armFlags", extraFlags).toString();
        }
        args << "-DCMAKE_CXX_FLAGS=" + extraFlags;
        if (usePortable) {
            // The bundled build always configures the single-config Ninja generator.
            // Execute that known Ninja directly, including on incremental no-op builds.
            m_brickBuildProgram = ninja;
            m_brickBuildArguments = QStringList{"-C", cmakeBuildPath, "-j",
                                                 QString::number(qBound(1, QThread::idealThreadCount(), 4))};
        } else {
            m_brickBuildProgram = configureProgram;
            m_brickBuildArguments = buildPrefix;
            m_brickBuildArguments << "--build" << cmakeBuildPath << "--config" << "Release" << "--parallel"
                                  << "2";
        }
        m_process.setWorkingDirectory(m_buildDirectory);
        m_process.setProcessEnvironment(environment);
        emit output(tr("\nСборка для EV3 (ARM/Linux%1)\nC++: %2\nC: %3\nCMake: %4\n")
                        .arg(useWsl ? ", WSL " + distro : QString(), cpp, cc, m_cmake));
        QJsonArray configureInputs{configureProgram, runtimePath, usePortable ? m_bundleDigest : QString(),
                                   QString::fromLatin1(QCryptographicHash::hash(
                                       QJsonDocument(buildInputs).toJson(QJsonDocument::Compact),
                                       QCryptographicHash::Sha256).toHex())};
        for (const auto &argument : args)
            configureInputs.append(argument);
        QFile cmakeSource(runtime + "/brick/CMakeLists.txt");
        if (cmakeSource.open(QIODevice::ReadOnly))
            configureInputs.append(QString::fromLatin1(
                QCryptographicHash::hash(cmakeSource.readAll(), QCryptographicHash::Sha256).toHex()));
        m_brickConfigureDigest = QString::fromLatin1(QCryptographicHash::hash(
            QJsonDocument(configureInputs).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
        m_brickConfigureStamp = QDir(m_buildDirectory).filePath("studio-configure.sha256");
        QFile configureStamp(m_brickConfigureStamp);
        const bool configured = QFileInfo::exists(QDir(m_buildDirectory).filePath("CMakeCache.txt")) &&
                                QFileInfo::exists(QDir(m_buildDirectory).filePath("build.ninja")) &&
                                configureStamp.open(QIODevice::ReadOnly) &&
                                configureStamp.readAll() == m_brickConfigureDigest.toLatin1();
        if (configured) {
            m_stage = BrickBuild;
            emit output(tr("Параметры сборки не изменились. Используется кэш ARM-проекта.\n"));
            m_process.start(m_brickBuildProgram, m_brickBuildArguments);
        } else {
            // A failed reconfigure may already have changed CMake's cache.
            // Retire the previous proof before starting that mutation.
            configureStamp.close();
            if (QFileInfo::exists(m_brickConfigureStamp) && !QFile::remove(m_brickConfigureStamp)) {
                emit output(tr("Не удалось обновить кэш параметров ARM-сборки.\n"));
                m_stage = Idle;
                emit finished(false, m_binary, target);
                return;
            }
            m_stage = BrickConfigure;
            m_process.start(configureProgram, args);
        }
        return;
    }
    QString compiler;
    if (usePortable)
        compiler = portable.value("compiler").toString();
    else if (target == Desktop && m_developerCompilerOverride) {
        compiler = QSettings().value("compiler/desktop").toString();
        if (compiler.isEmpty()) {
            const auto env = compilerEnvironment(true);
            const auto paths = env.value("PATH").split(QDir::listSeparator());
            for (const auto &name : QStringList{"cl.exe", "g++", "clang++"}) {
                compiler = QStandardPaths::findExecutable(name, paths);
                if (!compiler.isEmpty())
                    break;
            }
            if (compiler.isEmpty())
                compiler = QString::fromUtf8(STUDIO_CXX_COMPILER);
        }
    } else
        compiler = target == Desktop ? desktopCompiler() : QSettings().value("compiler/arm").toString();
    if (compiler.isEmpty()) {
        emit output(tr("Укажи компилятор ARM/Linux для EV3 в настройках.\n"));
        emit finished(false, {}, target);
        return;
    }
    m_binary = QDir(directory).absoluteFilePath(
#ifdef Q_OS_WIN
        "program.exe"
#else
        "program"
#endif
    );
    QStringList sources{wrapper};
    sources << desktopRuntimeSources(runtime);
    sources << preparedAdditionalSources;
    const auto extras = usePortable ? QStringList{} : QProcess::splitCommand(
        QSettings().value("compiler/desktopFlags").toString());
    startDesktopBuild(compiler, sources, runtime, source, portHeader, QFileInfo(source).absolutePath(), directory,
                      usePortable ? bundleEnvironment(portable)
                                  : compilerEnvironment(m_developerCompilerOverride),
                      extras, usePortable);
}
} // namespace studio
