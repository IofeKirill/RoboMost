#include "ZMROBOConnection.h"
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

int commandTimeout(const QString &action) {
    if (action == "upload" || action == "install_firmware") return 180000;
    if (action == "check_firmware") return 65000;
    if (action == "connect" || action == "play") return 45000;
    if (action == "scan") return 35000;
    return 15000;
}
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
bool ZMROBOConnection::busy() const { return m_pendingId != 0 || m_programPreparation || !m_uploads.isEmpty(); }
QString ZMROBOConnection::name() const { return m_state["name"].toString(); }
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
    if (mountCandidates().contains(path)) m_mount = path;
}
void ZMROBOConnection::cancelConnectionAttempt() {
    if (m_pendingAction == "scan" || m_pendingAction == "connect") closeBridge();
}
ZMROBOConnection::Transport ZMROBOConnection::transport() const { return m_transport; }

QString ZMROBOConnection::validFileName(const QString &name) {
    if (name.isEmpty() || name.trimmed() != name || !name.endsWith(".py", Qt::CaseInsensitive) ||
        name.contains(QRegularExpression("[\\\\/:*?\"<>|\\x00-\\x1f]")) || name.endsWith('.') || name.endsWith(' ') ||
        QRegularExpression("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\\.|$)", QRegularExpression::CaseInsensitiveOption).match(name).hasMatch())
        return QStringLiteral("Укажи корректное имя Python-файла без пути и запрещённых символов.");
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
        result.append(QJsonObject{{"address", volume.rootPath()}, {"mountpoint", volume.rootPath()},
                                  {"name", volume.displayName().isEmpty() ? QStringLiteral("USB-диск контроллера") : volume.displayName()}});
    }
    return result;
}

void ZMROBOConnection::setState(const QJsonObject &state) {
    const bool previous = isConnected();
    const auto previousName = name();
    m_state = state;
    if (m_transport == USBSerial && m_mount.isEmpty()) {
        const auto candidates = mountCandidates();
        if (candidates.size() == 1) m_mount = candidates.first();
    }
    if (previous != isConnected() || previousName != name()) emit connectedChanged(isConnected(), name());
}

void ZMROBOConnection::closeBridge() {
    m_timeout.stop(); m_ready = false; m_pendingId = 0;
    m_request = {}; m_pendingAction.clear(); m_buffer.clear(); m_uploads.clear();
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
    m_process.setProcessEnvironment(PythonRunner::environment());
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

void ZMROBOConnection::sendRequest() {
    if (!m_pendingId || !m_ready || m_request.isEmpty()) return;
    m_timeout.start(commandTimeout(m_pendingAction));
    m_process.write(QJsonDocument(m_request).toJson(QJsonDocument::Compact) + '\n');
    m_request = {};
}

void ZMROBOConnection::scan(Transport transport) {
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    if (transport == USBStorage) { emit devicesFound(storageDevices(), transport); return; }
    if (transport != m_transport) { closeBridge(); m_transport = transport; m_mount.clear(); }
    request("scan");
}

void ZMROBOConnection::connectDevice(Transport transport, const QString &address, const QString &mount) {
    const QStorageInfo volume(transport == USBStorage ? address : QString());
    const auto label = transport == USBStorage ? volume.displayName() + ' ' + volume.name() : QString();
    if (!isSupportedDevice({{"address", address}, {"mountpoint", mount}, {"name", label}}) ||
        m_rejectedAddresses.value(int(transport)).contains(address)) {
        emit errorOccurred(QStringLiteral("Контроллер H-RCU больше не поддерживается в RoboMost."));
        return;
    }
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    if (transport != m_transport) closeBridge();
    m_transport = transport; m_mount = mount;
    if (transport == USBStorage) {
        if (address.trimmed().isEmpty() || !QFileInfo(address).isAbsolute()) {
            emit errorOccurred(QStringLiteral("Выбери USB-диск контроллера из найденных устройств.")); return;
        }
        m_mount = QDir(address).absolutePath();
        const QFileInfo info(m_mount);
        if (!info.isDir() || !info.isWritable()) { emit errorOccurred(QStringLiteral("USB-диск контроллера недоступен для записи.")); return; }
        setState({{"address", m_mount}, {"name", QStringLiteral("USB-диск ZMROBO")}});
        return;
    }
    if (m_mount.isEmpty() && transport == USBSerial) {
        for (const auto &row : m_devices) {
            const auto device = row.toObject();
            if (device["address"].toString() != address) continue;
            const auto mounts = device["mountpoints"].toArray();
            if (mounts.size() == 1) m_mount = mounts[0].toString();
        }
    }
    request("connect", {{"address", address}});
}

void ZMROBOConnection::disconnectDevice() {
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    if (m_transport == USBStorage || !isConnected()) { setState({}); m_mount.clear(); return; }
    request("disconnect");
}

bool ZMROBOConnection::writeFile(const QString &name, const QByteArray &data, QString *error) {
    const auto validation = validFileName(name);
    if (!validation.isEmpty()) { if (error) *error = validation; return false; }
    if (m_mount.isEmpty() || !QFileInfo(m_mount).isDir()) {
        if (error) *error = QStringLiteral("Не найден USB-диск выбранного контроллера. Подключи его и повтори поиск устройств.");
        return false;
    }
    const auto destination = QDir(m_mount).filePath(name);
    if (QFileInfo(destination).isSymLink()) { if (error) *error = QStringLiteral("Файл назначения является ссылкой. Выбери другое имя."); return false; }
    QSaveFile file(destination);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        if (error) *error = QStringLiteral("Не удалось записать файл на USB-диск: ") + file.errorString();
        return false;
    }
    return true;
}

void ZMROBOConnection::upload(const QString &filename, const QString &source) {
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    const auto validation = validFileName(filename);
    if (!isConnected() || !validation.isEmpty()) { emit errorOccurred(isConnected() ? validation : QStringLiteral("Подключись к контроллеру ZMROBO.")); emit uploadFinished(false); return; }
#ifdef Q_OS_WIN
    if (prepareProgram(filename, source, true)) return;
#endif
    uploadProgram(filename, source);
}

bool ZMROBOConnection::prepareProgram(const QString &filename, const QString &source, bool upload) {
    static const QRegularExpression nonAscii(QStringLiteral("[^\\x00-\\x7f]"));
    if (!nonAscii.match(filename).hasMatch() && !nonAscii.match(source).hasMatch()) return false;

    const auto reportError = [this, upload](const QString &reason) {
        emit errorOccurred(reason);
        if (upload) emit uploadFinished(false);
    };
    QString reason;
    const auto python = PythonRunner::executable(&reason);
    const auto script = PythonRunner::runtimeDirectory() + "/transport/transliterate_program.py";
    if (python.isEmpty() || !QFileInfo::exists(script)) {
        reportError(python.isEmpty() ? reason : QStringLiteral("В комплекте отсутствует модуль подготовки программы ZMROBO."));
        return true;
    }

    auto *process = new QProcess(this);
    m_programPreparation = process;
    process->setProcessEnvironment(PythonRunner::environment());
    const auto finish = [this, process, upload, filename, device = address(), transport = m_transport, reportError](bool success) {
        if (m_programPreparation != process) return;
        m_programPreparation = nullptr;
        const auto result = QJsonDocument::fromJson(process->readAllStandardOutput()).object();
        diagnostic(QString::fromUtf8(process->readAllStandardError()).trimmed());
        process->deleteLater();
        if (!success || !result.value("ok").toBool() || !result.value("source").isString()) {
            reportError(result.value("error").toString(QStringLiteral("Не удалось подготовить латинские имена для контроллера.")));
            return;
        }
        if (!isConnected() || address() != device || m_transport != transport) {
            reportError(QStringLiteral("При подготовке программы соединение с контроллером изменилось. Подключись и повтори отправку."));
            return;
        }
        const auto deviceFilename = result.value("filename").toString();
        const auto validation = validFileName(deviceFilename);
        if (!validation.isEmpty()) { reportError(validation); return; }
        const auto deviceSource = result.value("source").toString();
        if (upload) {
            if (deviceFilename != filename)
                emit output(QStringLiteral("Имя программы на контроллере: %1").arg(deviceFilename));
            uploadProgram(deviceFilename, deviceSource);
        } else playProgram(deviceSource);
    };
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [finish](int code, QProcess::ExitStatus status) { finish(code == 0 && status == QProcess::NormalExit); });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    connect(process, &QProcess::started, process, [process, filename, source] {
        const QJsonObject request{{"filename", filename}, {"source", source}};
        process->write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
        process->closeWriteChannel();
    });
    QTimer::singleShot(5000, process, [process] { process->kill(); });
    process->start(python, {"-I", "-B", "-u", script});
    return true;
}

void ZMROBOConnection::uploadProgram(const QString &filename, const QString &source) {
    const bool gyro = usesGyroLibrary(source);
    QString gyroSource;
    if (gyro) {
        QFile file(PythonRunner::runtimeDirectory() + "/simulator/gyro_lib.py");
        if (!file.open(QIODevice::ReadOnly)) { emit errorOccurred(QStringLiteral("В комплекте отсутствует gyro_lib.py.")); emit uploadFinished(false); return; }
        gyroSource = QString::fromUtf8(file.readAll());
    }
    if (m_transport != Bluetooth) {
        QString reason;
        if ((gyro && !writeFile("gyro_lib.py", gyroSource.toUtf8(), &reason)) || !writeFile(filename, source.toUtf8(), &reason)) {
            emit errorOccurred(reason); emit uploadFinished(false); return;
        }
        diagnostic(QStringLiteral("На USB-диск загружен %1").arg(filename));
        emit uploadFinished(true); emit operationFinished("upload", true); return;
    }
    if (gyro) m_uploads.enqueue({{"name", "gyro_lib.py"}, {"source", gyroSource}});
    m_uploads.enqueue({{"name", filename}, {"source", source}});
    uploadNext();
}

void ZMROBOConnection::uploadNext() {
    if (m_uploads.isEmpty()) { emit uploadFinished(true); return; }
    auto item = m_uploads.dequeue();
    const auto action = item.take("_action").toString("upload");
    request(action, item);
}

void ZMROBOConnection::play(const QString &filename, const QString &source) {
    if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
    if (!isConnected() || m_transport == USBStorage) { emit errorOccurred(QStringLiteral("Для запуска подключись по Bluetooth или USB COM.")); return; }
    const auto validation = validFileName(filename);
    if (!validation.isEmpty()) { emit errorOccurred(validation); return; }
#ifdef Q_OS_WIN
    if (prepareProgram(filename, source, false)) return;
#endif
    playProgram(source);
}

void ZMROBOConnection::playProgram(const QString &source) {
    if (usesGyroLibrary(source)) {
        QFile library(PythonRunner::runtimeDirectory() + "/simulator/gyro_lib.py");
        if (!library.open(QIODevice::ReadOnly)) { emit errorOccurred(QStringLiteral("В комплекте отсутствует gyro_lib.py.")); return; }
        const auto bytes = library.readAll();
        if (m_transport == Bluetooth) {
            if (busy()) { emit errorOccurred(QStringLiteral("Дождись завершения текущей команды ZMROBO.")); return; }
            m_uploads.enqueue({{"name", "gyro_lib.py"}, {"source", QString::fromUtf8(bytes)}});
            m_uploads.enqueue({{"_action", "play"}, {"source", source}});
            uploadNext(); return;
        }
        QString reason;
        if (!writeFile("gyro_lib.py", bytes, &reason)) { emit errorOccurred(reason); return; }
    }
    request("play", {{"source", source}});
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

void ZMROBOConnection::fail(const QString &reason) {
    m_timeout.stop();
    const auto action = m_pendingAction;
    const bool upload = action == "upload" || !m_uploads.isEmpty();
    m_pendingId = 0; m_pendingAction.clear(); m_request = {}; m_uploads.clear();
    emit errorOccurred(reason);
    if (upload) emit uploadFinished(false);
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
            if (m_pendingAction == "connect") continue;
            if (!isSupportedDevice(message)) {
                fail(QStringLiteral("Контроллер H-RCU больше не поддерживается в RoboMost."));
                closeBridge(); return;
            }
            setState(message);
        }
        else if (event == "disconnected") { setState({}); emit output(message["message"].toString()); }
        else if (event == "pairing") emit pairingRequired(message["message"].toString());
        else if (event == "progress") emit progress(message["percent"].toInt());
        else if (event == "firmwareStatus" && (m_pendingAction == "check_firmware" || m_pendingAction == "install_firmware")) {
            emit firmwareStatus(message);
        }
        else if (event == "log") diagnostic(message["message"].toString());
        else if (event == "devicesUpdated" && m_transport == USBSerial) {
            m_devices = {};
            for (const auto &value : message.value("devices").toArray())
                if (isSupportedDevice(value.toObject())) m_devices.append(value);
            emit devicesFound(m_devices, m_transport);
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
            } else if (action == "connect" || action == "disconnect") {
                const auto state = message["result"].toObject();
                if (!isSupportedDevice(state)) {
                    m_pendingAction = action;
                    fail(QStringLiteral("Контроллер H-RCU больше не поддерживается в RoboMost."));
                    closeBridge(); return;
                }
                setState(state);
            } else if (action == "check_firmware") {
                emit firmwareChecked(message["result"].toObject());
            } else if (action == "install_firmware") {
                emit firmwareInstalled(message["result"].toObject());
            }
            emit operationFinished(action, true);
            if (action == "upload") uploadNext();
        }
    }
}
} // namespace studio
