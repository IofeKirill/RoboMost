#include "ZMROBOConnection.h"
#include <QtEndian>
#include "../app/Localization.h"
#include "../app/PythonRunner.h"
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <limits>
#ifdef Q_OS_WIN
#include <cstddef>
#include <qt_windows.h>
#include <winioctl.h>
#endif

namespace studio {
namespace {
void diagnostic(const QString &text) {
    if (text.isEmpty()) return;
    const QDir directory(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
    if (!directory.mkpath(QStringLiteral("logs"))) return;
    QFile file(directory.filePath(QStringLiteral("logs/zmrobo.log")));
    const auto mode = file.size() >= 512 * 1024 ? QIODevice::Truncate : QIODevice::Append;
    if (file.open(QIODevice::WriteOnly | mode))
        file.write((QDateTime::currentDateTime().toString(Qt::ISODate) + ' ' + text.left(4000) + '\n').toUtf8());
}

bool usesGyroLibrary(QString source) {
    // A comment or help string mentioning gyro_lib does not request a file copy.
    source.replace(QRegularExpression(R"py('''[\s\S]*?'''|"""[\s\S]*?"""|'(?:\\.|[^'\\\n])*'|"(?:\\.|[^"\\\n])*"|#[^\n]*)py"), " ");
    return QRegularExpression("(?:\\bfrom\\s+gyro_lib\\s+import\\b|(?:^|[;\\n])\\s*import\\s+[^;\\n]*\\bgyro_lib\\b)").match(source).hasMatch();
}

bool isProgramUpload(const QString &action) {
    return action == "upload" || action == "uploadBinary" || action == "upload_gyro_program";
}

bool isFirmwareCheck(const QString &action) {
    return action == "check_firmware" || action == "check_storage_firmware";
}

bool isFirmwareInstall(const QString &action) {
    return action == "install_firmware" || action == "install_storage_firmware";
}

bool isMemoryOperation(const QString &action) {
    return action == "read_memory" || action == "write_memory";
}

int commandTimeout(const QString &action) {
    if (isProgramUpload(action) || action == "play_gyro_program" || isFirmwareInstall(action)) return 180000;
    if (isMemoryOperation(action)) return 90000;
    if (isFirmwareCheck(action)) return 65000;
    if (action == "connect" || action == "reconnect" || action == "play") return 45000;
    if (action == "scan") return 35000;
    return 15000;
}

bool validControllerModel(const QString &model) {
    return model == "E6" || model == "M6" || model == "E7";
}

QByteArray programOwnerMarker(const QString &owner) {
    return "\n# RoboMost source: " + owner.toLatin1() + '\n';
}

bool ownedProgram(const QFileInfo &info, const QByteArray &marker) {
    if (!info.isFile() || info.isSymLink()) return false;
    QFile file(info.filePath());
    return file.open(QIODevice::ReadOnly) && file.size() >= marker.size() &&
           file.seek(file.size() - marker.size()) && file.read(marker.size()) == marker;
}

QString availableProgramName(const QDir &directory, const QString &name, const QByteArray &marker) {
    const auto stem = name.chopped(3);
    const auto extension = name.right(3);
    const QRegularExpression related(QStringLiteral("^%1(?:_(\\d+))?%2$").arg(
        QRegularExpression::escape(stem), QRegularExpression::escape(extension)),
        QRegularExpression::CaseInsensitiveOption);
    QSet<int> occupied;
    QString ownedName;
    auto ownedNumber = std::numeric_limits<int>::max();
    for (const auto &entry : directory.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        const auto match = related.match(entry.fileName());
        if (!match.hasMatch()) continue;
        bool ok = false;
        const auto number = match.captured(1).isEmpty() ? 1 : match.captured(1).toInt(&ok);
        if (!match.captured(1).isEmpty() && (!ok || number < 2)) continue;
        occupied.insert(number);
        if (number < ownedNumber && ownedProgram(entry, marker)) {
            ownedName = entry.fileName();
            ownedNumber = number;
        }
    }
    if (!ownedName.isEmpty()) return ownedName;
    if (!occupied.contains(1)) return name;
    int number = 2;
    while (occupied.contains(number)) ++number;
    return stem + '_' + QString::number(number) + extension;
}

#ifdef Q_OS_WIN
bool isUsbVolume(const QString &mount) {
    static const QRegularExpression driveRoot(QStringLiteral("^[a-zA-Z]:[/\\\\]$"));
    if (!driveRoot.match(mount).hasMatch()) return false;
    const auto root = QDir::toNativeSeparators(mount);
    const auto type = GetDriveTypeW(reinterpret_cast<LPCWSTR>(root.utf16()));
    if (type == DRIVE_REMOVABLE) return true;
    if (type != DRIVE_FIXED) return false;
    const auto path = QStringLiteral(R"(\\.\)") + mount.left(2);
    const auto handle = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), 0,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    STORAGE_PROPERTY_QUERY query{};
    query.PropertyId = StorageDeviceProperty;
    query.QueryType = PropertyStandardQuery;
    struct {
        STORAGE_DEVICE_DESCRIPTOR descriptor;
        char properties[512];
    } result{};
    DWORD read = 0;
    const bool ok = DeviceIoControl(handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query),
                                    &result, sizeof(result), &read, nullptr);
    CloseHandle(handle);
    return ok && read >= offsetof(STORAGE_DEVICE_DESCRIPTOR, RawPropertiesLength) &&
           result.descriptor.BusType == BusTypeUsb;
}

QString controllerLabelModel(const QString &label) {
    static const QRegularExpression modelLabel(
        QStringLiteral("^(E6|M6|E7)[- _]?RCU$"), QRegularExpression::CaseInsensitiveOption);
    return modelLabel.match(label.trimmed()).captured(1).toUpper();
}

QString usbVolumeModel(const QStorageInfo &volume) {
    if (!volume.isValid() || !volume.isReady() || volume.isReadOnly() ||
        !volume.device().startsWith(R"(\\?\Volume{)")) return {};
    const auto model = controllerLabelModel(volume.name());
    return !model.isEmpty() && isUsbVolume(volume.rootPath()) ? model : QString();
}
#endif
}
ZMROBOConnection::ZMROBOConnection(QObject *parent) : QObject(parent) {
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("Истекло время команды ZMROBO «%1». Проверь подключение и журнал.").arg(m_pendingAction));
        closeBridge();
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &ZMROBOConnection::receive);
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        const auto text = QString::fromUtf8(m_process.readAllStandardError()).trimmed();
        diagnostic(text);
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (m_disposing) return;
        if (error == QProcess::FailedToStart) { fail(QStringLiteral("Не удалось запустить клиент подключения: ") + m_process.errorString()); closeBridge(); }
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int code, QProcess::ExitStatus) {
        if (m_disposing) return;
        receive();
        if (m_pendingId || isConnected()) fail(QStringLiteral("Клиент подключения завершён, код %1.").arg(code));
        m_ready = false;
        setState({});
    });
}

ZMROBOConnection::~ZMROBOConnection() {
    m_disposing = true;
    if (m_programPreparation) {
        m_programPreparation->disconnect(this);
        m_programPreparation->kill();
        m_programPreparation->waitForFinished(1000);
    }
    m_process.disconnect(this);
    m_process.closeWriteChannel();
    if (m_process.state() != QProcess::NotRunning) { m_process.kill(); m_process.waitForFinished(1000); }
}

bool ZMROBOConnection::isConnected() const { return !m_state["address"].toString().isEmpty(); }
bool ZMROBOConnection::busy() const { return m_pendingId != 0 || m_programPreparation; }
bool ZMROBOConnection::running() const { return m_state["running"].toBool(); }
QString ZMROBOConnection::name() const { return m_state["name"].toString(); }
QString ZMROBOConnection::controllerModel() const {
    if (!isConnected()) return {};
    if (m_transport == USBSerial || m_transport == Bluetooth) {
        const auto model = m_state["controller"].toString();
        return validControllerModel(model) ? model : QString();
    }
#ifdef Q_OS_WIN
    if (m_transport == USBStorage && m_mountVolume.isValid())
        return controllerLabelModel(m_mountVolume.name());
#endif
    return {};
}
QString ZMROBOConnection::address() const { return m_state["address"].toString(); }
QString ZMROBOConnection::mountpoint() const { return m_mount; }
QStringList ZMROBOConnection::mountCandidates() const {
    QStringList paths;
    for (const auto &value : m_state.value("mountpoints").toArray())
        if (!value.toString().isEmpty()) paths.append(value.toString());
    paths.removeDuplicates();
    return paths;
}
void ZMROBOConnection::selectMountpoint(const QString &path) {
    if (mountCandidates().contains(path)) setMount(path);
}
void ZMROBOConnection::cancelConnectionAttempt() {
    if (m_pendingAction == "scan" || m_pendingAction == "connect" || m_pendingAction == "connect_usb" ||
        m_pendingAction == "reconnect") closeBridge();
}
ZMROBOConnection::Transport ZMROBOConnection::transport() const { return m_transport; }

QString ZMROBOConnection::validFileName(const QString &name, bool binary) {
    const auto suffix = binary ? QStringLiteral(".bin") : QStringLiteral(".py");
    if (name.isEmpty() || name.trimmed() != name || !name.endsWith(suffix, Qt::CaseInsensitive) ||
        name.contains(QRegularExpression("[\\\\/:*?\"<>|\\x00-\\x1f]")) || name.endsWith('.') || name.endsWith(' ') ||
        QRegularExpression("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\\.|$)", QRegularExpression::CaseInsensitiveOption).match(name).hasMatch())
        return binary ? QStringLiteral("Укажи корректное имя файла .bin без пути и запрещённых символов.")
                      : QStringLiteral("Укажи корректное имя Python-файла без пути и запрещённых символов.");
    return {};
}

bool ZMROBOConnection::isSupportedDevice(const QJsonObject &device) {
    for (const char *key : {"controller", "model"}) {
        const auto model = device.value(key).toString().trimmed().toUpper();
        if (model == "H" || model == "H-RCU") return false;
    }
    static const QRegularExpression removedController(
        "(?:^|[^A-Za-z0-9])(?:H[-_ ]?RCU|RCU[-_ ]?H)(?:$|[^A-Za-z0-9])",
        QRegularExpression::CaseInsensitiveOption);
    for (const char *key : {"name", "address", "port", "path", "mountpoint"})
        if (removedController.match(device.value(key).toString()).hasMatch()) return false;
    return true;
}

QJsonArray ZMROBOConnection::storageDevices() {
    QJsonArray result;
    for (const auto &volume : QStorageInfo::mountedVolumes()) {
        if (!volume.isValid() || !volume.isReady() || volume.isReadOnly()) continue;
        const auto label = volume.displayName() + ' ' + volume.name();
        if (!isSupportedDevice({{"name", label}, {"address", volume.rootPath()}}) ||
            !QRegularExpression("E[67]|M6|RCU|JOINMAX|ZMROBO|MICROPY", QRegularExpression::CaseInsensitiveOption).match(label).hasMatch()) continue;
        QJsonObject device{{"address", volume.rootPath()}, {"mountpoint", volume.rootPath()},
                           {"name", volume.displayName().isEmpty() ? QStringLiteral("USB-диск контроллера") : volume.displayName()}};
#ifdef Q_OS_WIN
        if (!volume.device().startsWith(R"(\\?\Volume{)") || !isUsbVolume(volume.rootPath())) continue;
        device["volumeId"] = QString::fromLatin1(volume.device());
        const auto model = controllerLabelModel(volume.name());
        if (!model.isEmpty()) device["controller"] = model;
#endif
        result.append(device);
    }
    return result;
}

#ifdef Q_OS_WIN
QJsonObject ZMROBOConnection::usbStorageDevice(const QString &path) {
    if (path.isEmpty()) return {};
    const QStorageInfo volume(path);
    if (!volume.isValid() || !volume.isReady() || volume.isReadOnly() || volume.device().isEmpty() ||
        QDir(path).absolutePath().compare(QDir(volume.rootPath()).absolutePath(), Qt::CaseInsensitive) != 0 ||
        !isUsbVolume(volume.rootPath())) return {};
    auto label = volume.name();
    if (!isSupportedDevice({{"name", label}, {"address", volume.rootPath()}})) return {};
    const auto model = controllerLabelModel(label);
    if (label.isEmpty()) label = QStringLiteral("USB-диск");
    return {{"address", volume.rootPath()}, {"mountpoint", volume.rootPath()},
            {"name", QStringLiteral("%1 (%2)").arg(label, QDir::toNativeSeparators(volume.rootPath()))},
            {"volumeId", QString::fromLatin1(volume.device())}, {"controller", model}};
}
#endif

void ZMROBOConnection::setMount(const QString &path) {
    m_mount = path;
#ifdef Q_OS_WIN
    m_mountVolume = path.isEmpty() ? QStorageInfo() : QStorageInfo(path);
#endif
}

void ZMROBOConnection::setState(const QJsonObject &state) {
    const bool previous = isConnected();
    const bool wasRunning = running();
    const auto previousName = name();
    const auto previousAddress = address();
    m_state = state;
    if (!isConnected()) {
        setMount({});
    } else if (m_transport == USBSerial && m_mount.isEmpty()) {
        const auto candidates = mountCandidates();
        if (candidates.size() == 1) setMount(candidates.first());
    }
#ifdef Q_OS_WIN
    if (m_transport == USBStorage && m_mountVolume.isValid() && !m_mountVolume.device().isEmpty()) {
        const auto model = controllerModel();
        if (validControllerModel(model)) m_preferredUsbVolumes.insert(model, m_mountVolume.device());
    }
#endif
    if (previous != isConnected() || previousName != name() || previousAddress != address())
        emit connectedChanged(isConnected(), name());
    if (wasRunning != running()) emit runningChanged(running());
}

void ZMROBOConnection::closeBridge() {
    m_timeout.stop(); m_ready = false; m_pendingId = 0;
    m_bluetoothRecoverable = false;
    m_request = {}; m_pendingAction.clear(); m_buffer.clear();
    m_disposing = true;
    if (m_process.state() != QProcess::NotRunning) { m_process.kill(); m_process.waitForFinished(1000); }
    m_disposing = false;
    setState({});
}

bool ZMROBOConnection::ensureBridge() {
    if (m_process.state() != QProcess::NotRunning) return true;
    QString reason;
    const auto python = PythonRunner::executable(&reason);
    const auto launcher = PythonRunner::runtimeDirectory() + "/transport/bridge_launcher.py";
    if (python.isEmpty() || !QFileInfo::exists(launcher)) {
        fail(python.isEmpty() ? reason : QStringLiteral("В комплекте отсутствует клиент подключения ZMROBO."));
        return false;
    }
    m_ready = false; m_buffer.clear();
    auto environment = PythonRunner::environment();
    environment.insert(QStringLiteral("ROBOMOST_UI_LANGUAGE"), Localization::language());
    m_process.setProcessEnvironment(environment);
    m_process.start(python, {"-I", "-B", "-u", launcher, m_transport == Bluetooth ? "bluetooth_bridge.py" : "usb_bridge.py"});
    return true;
}

bool ZMROBOConnection::request(const QString &action, const QJsonObject &data) {
    if (m_pendingId || m_programPreparation) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return false; }
    m_pendingId = m_nextId++;
    m_pendingAction = action;
    m_request = data; m_request["action"] = action; m_request["id"] = m_pendingId;
    if (!ensureBridge()) return false;
    m_timeout.start(m_ready ? commandTimeout(action) : 15000);
    if (m_ready) sendRequest();
    return true;
}

bool ZMROBOConnection::readMemory(const QJsonArray &addresses) {
    return m_transport != USBStorage && !running() && !controllerModel().isEmpty()
        && !addresses.isEmpty() && request("read_memory", {{"addresses", addresses}});
}

bool ZMROBOConnection::writeMemory(const QJsonObject &cells) {
    return m_transport != USBStorage && !running() && !controllerModel().isEmpty()
        && !cells.isEmpty() && request("write_memory", {{"cells", cells}});
}

void ZMROBOConnection::sendRequest() {
    if (!m_pendingId || !m_ready || m_request.isEmpty()) return;
    m_timeout.start(commandTimeout(m_pendingAction));
    m_process.write(QJsonDocument(m_request).toJson(QJsonDocument::Compact) + '\n');
    m_request = {};
}

void ZMROBOConnection::scan(Transport transport, bool refresh) {
    if (transport == USBStorage) { emit devicesFound(storageDevices(), transport); return; }
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    if (transport != m_transport) { closeBridge(); m_transport = transport; }
    request("scan", transport == Bluetooth ? QJsonObject{{"refresh", refresh}} : QJsonObject{});
}

void ZMROBOConnection::connectDevice(Transport transport, const QString &address, const QString &mount,
                                    const QString &storageIdentity) {
    const QStorageInfo volume(transport == USBStorage ? address : QString());
    const auto label = transport == USBStorage ? volume.displayName() + ' ' + volume.name() : QString();
    const auto reject = [this, transport](const QString &reason) {
        emit errorOccurred(reason);
        if (transport == USBStorage) emit operationFinished("connect_storage", false);
    };
    if (!isSupportedDevice({{"address", address}, {"mountpoint", mount}, {"name", label}}) ||
        m_rejectedAddresses.value(int(transport)).contains(address)) {
        reject(QStringLiteral("Контроллер H-RCU больше не поддерживается в RoboMost."));
        return;
    }
    if (busy()) { reject(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    if (transport == USBStorage) {
        if (address.trimmed().isEmpty() || !QFileInfo(address).isAbsolute()) {
            reject(QStringLiteral("Выбери USB-диск контроллера из найденных устройств.")); return;
        }
        const QFileInfo info(address);
        if (!info.isDir() || !info.isWritable() || !volume.isValid() || !volume.isReady() || volume.isReadOnly()) {
            reject(QStringLiteral("USB-диск контроллера недоступен для записи.")); return;
        }
        if (!storageIdentity.isEmpty() && QString::fromLatin1(volume.device()) != storageIdentity) {
            reject(QStringLiteral("USB-диск контроллера изменился. Обнови список и выбери его снова.")); return;
        }
    }
    if (transport != m_transport) closeBridge();
    m_transport = transport;
    m_bluetoothRecoverable = false;
    setMount(mount);
    if (transport == USBStorage) {
        setMount(QDir(address).absolutePath());
#ifdef Q_OS_WIN
        m_mountVolume = volume;
#endif
        setState({{"address", m_mount}, {"name", QStringLiteral("USB-диск ZMROBO")}});
        emit operationFinished("connect_storage", true);
        return;
    }
    if (m_mount.isEmpty() && transport == USBSerial) {
        for (const auto &row : m_devices) {
            const auto device = row.toObject();
            if (device["address"].toString() != address) continue;
            const auto mounts = device["mountpoints"].toArray();
            if (mounts.size() == 1) setMount(mounts[0].toString());
        }
    }
    request("connect", {{"address", address}});
}

bool ZMROBOConnection::connectUsb(const QString &controller) {
#ifdef Q_OS_WIN
    const auto model = controller.trimmed().toUpper();
    if (!validControllerModel(model) || busy()) return false;
    if (m_transport != USBSerial) {
        closeBridge();
        m_transport = USBSerial;
    }
    return request("connect_usb", {{"controller", model}, {"address", m_preferredUsbAddresses.value(model)}});
#else
    Q_UNUSED(controller);
    return false;
#endif
}

bool ZMROBOConnection::reconnectBluetooth(const QString &controller) {
    if (controller.trimmed().compare(QStringLiteral("E7"), Qt::CaseInsensitive) != 0 ||
        m_transport != Bluetooth || isConnected() || busy() || !m_bluetoothRecoverable) return false;
    m_bluetoothRecoverable = false;
    return request("reconnect");
}

void ZMROBOConnection::disconnectDevice() {
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    m_bluetoothRecoverable = false;
    const auto model = controllerModel();
    if (m_transport == USBSerial) m_preferredUsbAddresses.remove(model);
#ifdef Q_OS_WIN
    if (m_transport != Bluetooth) m_preferredUsbVolumes.remove(model);
#endif
    if (m_transport == USBStorage || !isConnected()) { setState({}); return; }
    request("disconnect");
}

bool ZMROBOConnection::writeFile(const QString &name, const QByteArray &data, QString *error,
                                const QStorageInfo &volume, const QByteArray &ownerMarker) {
    const auto validation = validFileName(name, name.endsWith(".bin", Qt::CaseInsensitive));
    if (!validation.isEmpty()) { if (error) *error = validation; return false; }
    const auto mount = volume.isValid() ? volume.rootPath() : m_mount;
    const auto &expectedVolume = volume.isValid() ? volume : m_mountVolume;
    const auto sameVolume = [&] {
#ifdef Q_OS_WIN
        if (!expectedVolume.isValid() || !expectedVolume.isReady() || expectedVolume.device().isEmpty()) return false;
#else
        if (!expectedVolume.isValid()) return true;
#endif
        const QStorageInfo current(mount);
        return current.isValid() && current.isReady() && !current.isReadOnly() &&
               current.device() == expectedVolume.device() && current.name() == expectedVolume.name();
    };
    if (mount.isEmpty() || !QFileInfo(mount).isDir() || !sameVolume()) {
        if (error) *error = QStringLiteral("Не найден USB-диск выбранного контроллера. Подключи его и повтори поиск устройств.");
        return false;
    }
    const auto destination = QDir(mount).filePath(name);
    const QFileInfo target(destination);
    if (target.isSymLink()) { if (error) *error = QStringLiteral("Файл назначения является ссылкой. Выбери другое имя."); return false; }
    const auto conflicted = [&] {
        if (error) *error = QStringLiteral("Имя программы занято на контроллере. Повтори загрузку, чтобы подобрать свободное имя.");
        return false;
    };
    if (!ownerMarker.isEmpty() && !target.exists()) {
        // Rename refuses an existing destination, including one created during the copy.
        QTemporaryFile file(QDir(mount).filePath(QStringLiteral(".robomost-upload-XXXXXX.tmp")));
        if (!file.open() || file.write(data) != data.size() || !file.flush()) {
            if (error) *error = QStringLiteral("Не удалось записать файл на USB-диск: ") + file.errorString();
            return false;
        }
        const auto temporary = file.fileName();
        file.close();
        if (!sameVolume()) {
            if (error) *error = QStringLiteral("USB-диск контроллера изменился. Подключи его заново и повтори загрузку.");
            return false;
        }
        QFile stagedFile(temporary);
        if (!stagedFile.rename(destination)) {
            if (QFileInfo::exists(destination)) return conflicted();
            if (error) *error = QStringLiteral("Не удалось записать файл на USB-диск: ") + stagedFile.errorString();
            return false;
        }
        file.setAutoRemove(false);
        return true;
    }
    if (!ownerMarker.isEmpty() && !ownedProgram(target, ownerMarker)) return conflicted();
    QSaveFile file(destination);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
        if (error) *error = QStringLiteral("Не удалось записать файл на USB-диск: ") + file.errorString();
        return false;
    }
    if (!sameVolume()) {
        file.cancelWriting();
        if (error) *error = QStringLiteral("USB-диск контроллера изменился. Подключи его заново и повтори загрузку.");
        return false;
    }
    if (!ownerMarker.isEmpty() && !ownedProgram(QFileInfo(destination), ownerMarker)) {
        file.cancelWriting();
        return conflicted();
    }
    if (!file.commit()) {
        if (error) *error = QStringLiteral("Не удалось записать файл на USB-диск: ") + file.errorString();
        return false;
    }
    return true;
}

bool ZMROBOConnection::uploadToUsb(const QString &filename, const QString &source, const QString &controller,
                                  const QString &disk, const QString &storageIdentity, const QString &sourcePath,
                                  const QByteArray &binary) {
#ifdef Q_OS_WIN
    // The disk transport does not own the active COM or BLE session.
    if (busy() || (disk.isEmpty() && isConnected() && m_transport == Bluetooth)) return false;
    const auto expectedModel = controller.trimmed().toUpper();
    if (!expectedModel.isEmpty() && !validControllerModel(expectedModel)) return false;
    QStorageInfo target;
    if (!disk.isEmpty()) {
        const auto chosen = usbStorageDevice(disk);
        const auto model = chosen.value("controller").toString();
        if (chosen.isEmpty() || storageIdentity.isEmpty() ||
            chosen.value("volumeId").toString() != storageIdentity ||
            (!model.isEmpty() && !expectedModel.isEmpty() && model != expectedModel)) return false;
        target = QStorageInfo(chosen.value("address").toString());
        if (QString::fromLatin1(target.device()) != storageIdentity) return false;
    } else {
        const auto boundVolume = isConnected() && m_transport == USBStorage ? m_mountVolume.device() : QByteArray();
        if (isConnected() && m_transport == USBStorage && boundVolume.isEmpty()) return false;
        for (const auto &volume : QStorageInfo::mountedVolumes()) {
            const auto model = usbVolumeModel(volume);
            if (model.isEmpty() || (!expectedModel.isEmpty() && model != expectedModel)) continue;
            if (!boundVolume.isEmpty()) {
                if (volume.device() != boundVolume) continue;
                target = volume;
                break;
            }
            const auto preferred = m_preferredUsbVolumes.value(model);
            if (!preferred.isEmpty() && volume.device() != preferred) continue;
            if (target.isValid()) return false;
            target = volume;
        }
    }
    if (!target.isValid()) return false;
    if (!binary.isEmpty()) { uploadBinary(filename, binary, target); return true; }
    const auto validation = validFileName(filename);
    if (!validation.isEmpty()) {
        emit errorOccurred(validation);
        emit uploadFinished(false);
    } else {
        const auto model = controllerLabelModel(target.name());
        if (!model.isEmpty()) m_preferredUsbVolumes.insert(model, target.device());
        if (!prepareProgram(filename, source, true, sourcePath, target)) transferProgram(filename, source, false, target);
    }
    return true;
#else
    Q_UNUSED(filename);
    Q_UNUSED(source);
    Q_UNUSED(controller);
    Q_UNUSED(disk);
    Q_UNUSED(storageIdentity);
    Q_UNUSED(sourcePath);
    Q_UNUSED(binary);
    return false;
#endif
}

void ZMROBOConnection::uploadBinary(const QString &filename, const QByteArray &image, const QStorageInfo &volume) {
    const auto reject = [this](const QString &message) {
        emit errorOccurred(message);
        emit uploadFinished(false);
    };
    if (busy() || (!volume.isValid() && !isConnected())) {
        reject(QStringLiteral("Подключись к ZMROBO и дождись завершения текущей команды."));
        return;
    }
    auto model = controllerModel();
#ifdef Q_OS_WIN
    if (volume.isValid()) model = usbVolumeModel(volume);
#endif
    const auto validation = validFileName(filename, true);
    const bool e7 = model == "E7";
    const quint32 entry = image.size() >= 8 ? qFromLittleEndian<quint32>(image.constData() + 4) : 0;
    const quint32 base = e7 ? 0x081A0000u : 0x080E0000u;
    if (!validation.isEmpty() || !validControllerModel(model) || image.size() < 8 ||
        image.size() > (e7 ? 256 : 128) * 1024 || !(entry & 1) || entry < base ||
        entry - base >= quint32(image.size()) ||
        qFromLittleEndian<quint32>(image.constData()) != (e7 ? 0x24080000u : 0x20020000u)) {
        reject(validation.isEmpty() ? QStringLiteral("Проверь модель контроллера и файл программы C/C++.") : validation);
        return;
    }
    if (volume.isValid() || m_transport == USBStorage) {
        QString reason;
        if (!writeFile(filename, image, &reason, volume)) { reject(reason); return; }
        emit operationFinished("uploadBinary", true);
        emit uploadFinished(true);
    } else if (m_transport == Bluetooth) {
        if (!request("uploadBinary", {{"name", filename}, {"base64", QString::fromLatin1(image.toBase64())}}))
            emit uploadFinished(false);
    } else {
        reject(QStringLiteral("Для C/C++ выбери USB-диск ZMROBO или Bluetooth."));
    }
}

void ZMROBOConnection::upload(const QString &filename, const QString &source, const QString &sourcePath) {
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    const auto validation = validFileName(filename);
    if (!isConnected() || !validation.isEmpty()) { emit errorOccurred(isConnected() ? validation : QStringLiteral("Подключись к контроллеру ZMROBO.")); emit uploadFinished(false); return; }
#ifdef Q_OS_WIN
    if (prepareProgram(filename, source, true, sourcePath)) return;
#else
    Q_UNUSED(sourcePath);
#endif
    transferProgram(filename, source, false);
}

bool ZMROBOConnection::prepareProgram(const QString &filename, const QString &source, bool upload,
                                      const QString &sourcePath, const QStorageInfo &volume) {
    static const QRegularExpression nonAscii(QStringLiteral("[^\\x00-\\x7f]"));
    if (!nonAscii.match(filename).hasMatch() && !nonAscii.match(source).hasMatch()) return false;

    const auto reportError = [this, upload](const QString &reason) {
        emit errorOccurred(reason);
        if (upload) emit uploadFinished(false);
    };
    QString reason;
    const auto python = PythonRunner::executable(&reason);
    if (python.isEmpty()) { reportError(reason); return true; }
    QFile script(QStringLiteral(":/robomost/zmrobo/transliterate_program.py"));
    if (!script.open(QIODevice::ReadOnly)) {
        reportError(QStringLiteral("Не удалось прочитать встроенный модуль подготовки программы ZMROBO."));
        return true;
    }
    const auto helper = script.readAll();

    auto *process = new QProcess(this);
    m_programPreparation = process;
    process->setProcessEnvironment(PythonRunner::environment());
    const auto finish = [this, process, upload, volume, device = address(), transport = m_transport,
                         reportError](bool success) {
        if (m_programPreparation != process) return;
        m_programPreparation = nullptr;
        const auto result = QJsonDocument::fromJson(process->readAllStandardOutput()).object();
        diagnostic(QString::fromUtf8(process->readAllStandardError()).trimmed());
        process->deleteLater();
        if (!success || !result.value("ok").toBool() || !result.value("source").isString()) {
            reportError(result.value("error").toString(QStringLiteral("Не удалось подготовить латинские имена для контроллера.")));
            return;
        }
        if (!volume.isValid() && (!isConnected() || address() != device || m_transport != transport)) {
            reportError(QStringLiteral("При подготовке программы соединение с контроллером изменилось. Подключись и повтори отправку."));
            return;
        }
        const auto deviceFilename = result.value("filename").toString();
        const auto validation = validFileName(deviceFilename);
        if (!validation.isEmpty()) { reportError(validation); return; }
        const auto deviceSource = result.value("source").toString();
        transferProgram(deviceFilename, deviceSource, !upload, volume, result.value("owner").toString());
    };
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [finish](int code, QProcess::ExitStatus status) { finish(code == 0 && status == QProcess::NormalExit); });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    const QFileInfo originFile(sourcePath);
    auto origin = originFile.canonicalFilePath();
    if (origin.isEmpty() && !sourcePath.isEmpty()) origin = originFile.absoluteFilePath();
#ifdef Q_OS_WIN
    origin = origin.toCaseFolded();
#endif
    connect(process, &QProcess::started, process, [process, helper, filename, source, origin] {
        const QJsonObject request{{"filename", filename}, {"source", source}, {"origin", origin}};
        process->write(QByteArray::number(helper.size()) + '\n' + helper);
        process->write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
        process->closeWriteChannel();
    });
    QTimer::singleShot(5000, process, [process] { process->kill(); });
    // The short bootstrap reads the trusted helper first. The remaining bytes
    // are its JSON input, so program source is never treated as bootstrap code.
    process->start(python, {"-I", "-B", "-u", "-c",
        "import sys; stream = sys.stdin.buffer; size = int(stream.readline()); "
        "exec(compile(stream.read(size), 'transliterate_program.py', 'exec'))"});
    return true;
}

void ZMROBOConnection::transferProgram(const QString &filename, const QString &source, bool play, const QStorageInfo &volume,
                                      const QString &owner) {
    const bool gyro = usesGyroLibrary(source);
    if (play && !gyro) { request("play", {{"source", source}}); return; }

    const auto reportError = [this, play](const QString &reason) {
        emit errorOccurred(reason);
        if (!play) emit uploadFinished(false);
    };
    QByteArray gyroSource;
    if (gyro) {
        if (filename.compare(QStringLiteral("gyro_lib.py"), Qt::CaseInsensitive) == 0) {
            reportError(QStringLiteral("Выбери другое имя программы. gyro_lib.py используется для библиотеки гироскопа."));
            return;
        }
        QFile file(PythonRunner::runtimeDirectory() + "/simulator/gyro_lib.py");
        if (!file.open(QIODevice::ReadOnly)) { reportError(QStringLiteral("В комплекте отсутствует gyro_lib.py.")); return; }
        gyroSource = file.readAll();
    }
    if (volume.isValid() || m_transport != Bluetooth) {
        QString reason;
        const auto marker = owner.isEmpty() ? QByteArray{} : programOwnerMarker(owner);
        const auto mount = volume.isValid() ? volume.rootPath() : m_mount;
        const auto destination = marker.isEmpty() || mount.isEmpty() ? filename : availableProgramName(QDir(mount), filename, marker);
        // The helper is an import dependency. Complete the user's named file
        // last, including before a debug run that needs to install the helper.
        if ((gyro && !writeFile("gyro_lib.py", gyroSource, &reason, volume)) ||
            !writeFile(destination, source.toUtf8() + marker, &reason, volume, marker)) {
            reportError(reason); return;
        }
        if (!owner.isEmpty()) emit output(QStringLiteral("Имя программы на контроллере: %1").arg(destination));
        diagnostic(QStringLiteral("На USB-диск загружен %1").arg(destination));
        if (play) request("play", {{"source", source}});
        else { emit uploadFinished(true); emit operationFinished("upload", true); }
        return;
    }
    QJsonObject data{{"name", filename}, {"source", source}};
    if (!owner.isEmpty()) data["owner"] = owner;
    if (gyro) data["gyroSource"] = QString::fromUtf8(gyroSource);
    request(gyro ? (play ? "play_gyro_program" : "upload_gyro_program") : "upload", data);
}

void ZMROBOConnection::play(const QString &filename, const QString &source, const QString &sourcePath) {
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    if (!isConnected() || m_transport == USBStorage) { emit errorOccurred(QStringLiteral("Для запуска подключись по Bluetooth или USB COM.")); return; }
    const auto validation = validFileName(filename);
    if (!validation.isEmpty()) { emit errorOccurred(validation); return; }
#ifdef Q_OS_WIN
    if (prepareProgram(filename, source, false, sourcePath)) return;
#else
    Q_UNUSED(sourcePath);
#endif
    transferProgram(filename, source, true);
}

void ZMROBOConnection::stopProgram() {
    if (!isConnected() || m_transport == USBStorage) { emit errorOccurred(QStringLiteral("Для остановки подключись по Bluetooth или USB COM.")); return; }
    request("stop");
}

void ZMROBOConnection::checkFirmware() {
    if (!isConnected() || m_transport != USBSerial) {
        emit errorOccurred(QStringLiteral("Связь с контроллером по USB прервана. Подключись и повтори проверку."));
        return;
    }
    request("check_firmware");
}

void ZMROBOConnection::installFirmware() {
    if (!isConnected() || m_transport != USBSerial) {
        emit errorOccurred(QStringLiteral("USB-подключение к контроллеру потеряно. Подключись и проверь обновление снова."));
        return;
    }
    request("install_firmware");
}

#ifdef Q_OS_WIN
void ZMROBOConnection::checkDiskFirmware(const QJsonObject &disk) {
    const auto model = disk.value("controller").toString();
    const auto mount = disk.value("mountpoint").toString();
    const auto volumeId = disk.value("volumeId").toString();
    if (!validControllerModel(model) || mount.isEmpty() || volumeId.isEmpty()) {
        emit errorOccurred(QStringLiteral("Выбери USB-диск контроллера из списка."));
        return;
    }
    request("check_storage_firmware", {{"controller", model}, {"mountpoint", QDir::toNativeSeparators(mount)},
                                      {"volumeId", volumeId}});
}

void ZMROBOConnection::installDiskFirmware() {
    request("install_storage_firmware");
}
#endif

void ZMROBOConnection::fail(const QString &reason) {
    m_timeout.stop();
    const auto action = m_pendingAction;
    m_pendingId = 0; m_pendingAction.clear(); m_request = {};
    emit errorOccurred(reason);
    if (isMemoryOperation(action)) emit memoryFinished(action, {}, reason);
    if (isProgramUpload(action)) emit uploadFinished(false);
    if (!action.isEmpty()) emit operationFinished(action, false);
}

void ZMROBOConnection::receive() {
    m_buffer += m_process.readAllStandardOutput();
    if (m_buffer.size() > 1024 * 1024) { fail(QStringLiteral("Некорректный ответ клиента ZMROBO.")); closeBridge(); return; }
    while (m_buffer.contains('\n')) {
        const auto end = m_buffer.indexOf('\n');
        const auto line = m_buffer.left(end).trimmed(); m_buffer.remove(0, end + 1);
        if (line.isEmpty()) continue;
        const auto doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) { emit output(QString::fromUtf8(line)); continue; }
        const auto message = doc.object();
        const auto event = message["event"].toString();
        if (event == "ready") { m_ready = true; sendRequest(); }
        else if (event == "fatal") { fail(message["message"].toString()); closeBridge(); return; }
        else if (event == "state") {
            if (m_pendingAction == "connect" || m_pendingAction == "connect_usb" || m_pendingAction == "reconnect") continue;
            if (!isSupportedDevice(message)) {
                fail(QStringLiteral("Контроллер H-RCU больше не поддерживается в RoboMost."));
                closeBridge(); return;
            }
            setState(message);
        }
        else if (event == "disconnected") {
            m_bluetoothRecoverable = m_transport == Bluetooth && message.value("recoverable").toBool();
            setState({});
            emit output(message["message"].toString());
        }
        else if (event == "pairing") emit pairingRequired(message["message"].toString());
        else if (event == "progress") emit progress(message["percent"].toInt());
        else if (event == "firmwareStatus" && (isFirmwareCheck(m_pendingAction) || isFirmwareInstall(m_pendingAction))) {
            emit firmwareStatus(message);
        }
        else if (event == "log") diagnostic(message["message"].toString());
        else if (event == "devicesUpdated" && m_transport == USBSerial) {
            m_devices = {};
            for (const auto &value : message.value("devices").toArray())
                if (isSupportedDevice(value.toObject())) m_devices.append(value);
            emit devicesFound(m_devices, m_transport);
        }
        else if (event == "e6Play") {
            const auto stage = message["stage"].toString();
            if (stage == "missing") emit output(Localization::text("E6 · нет подтверждения завершения. Проверь состояние робота."));
        }
        else if (event == "runtimeError") emit errorOccurred(message["message"].toString());
        else if (message["id"].toInt() == m_pendingId && m_pendingId) {
            m_timeout.stop();
            const auto action = m_pendingAction;
            m_pendingId = 0; m_pendingAction.clear();
            if (!message["ok"].toBool()) {
                // Keep action for fail() to publish the correct result.
                m_pendingAction = action;
                fail(message["error"].toString(QStringLiteral("Ошибка команды ZMROBO.")));
                continue;
            }
            if (action == "scan") {
                m_devices = {};
                auto &rejected = m_rejectedAddresses[int(m_transport)];
                rejected.clear();
                for (const auto &value : message["result"].toArray()) {
                    const auto device = value.toObject();
                    if (isSupportedDevice(device)) {
                        m_devices.append(device);
                    } else {
                        for (const char *key : {"address", "port", "path"}) {
                            const auto address = device.value(key).toString();
                            if (!address.isEmpty()) rejected.insert(address);
                        }
                    }
                }
                emit devicesFound(m_devices, m_transport);
            } else if (action == "connect" || action == "connect_usb" || action == "reconnect" || action == "disconnect") {
                const auto state = message["result"].toObject();
                if (!isSupportedDevice(state)) {
                    m_pendingAction = action;
                    fail(QStringLiteral("Контроллер H-RCU больше не поддерживается в RoboMost."));
                    closeBridge(); return;
                }
                if (m_transport == USBSerial && action != "disconnect") {
                    const auto model = state["controller"].toString();
                    const auto address = state["address"].toString();
                    if (validControllerModel(model) && !address.isEmpty())
                        m_preferredUsbAddresses.insert(model, address);
                }
                if (action == "connect_usb") setMount({});
                setState(state);
            } else if (isFirmwareCheck(action)) {
                emit firmwareChecked(message["result"].toObject());
            } else if (isFirmwareInstall(action)) {
                emit firmwareInstalled(message["result"].toObject());
            } else if (isMemoryOperation(action)) {
                const auto result = message["result"].toObject();
                emit memoryFinished(action, result["cells"].toObject(), result["failed"].toString());
            }
            emit operationFinished(action, true);
            if (isProgramUpload(action)) {
                const auto result = message["result"].toObject();
                if (result.value("translated").toBool())
                    emit output(QStringLiteral("Имя программы на контроллере: %1").arg(result.value("fileName").toString()));
                emit uploadFinished(true);
            }
        }
    }
}
} // namespace studio
