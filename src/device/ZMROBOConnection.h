#pragma once
#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QStorageInfo>
#include <QTimer>

namespace studio {
// Native shell for the extension's verified USB/BLE protocol clients.
class ZMROBOConnection final : public QObject {
    Q_OBJECT
  public:
    enum Transport { USBSerial, Bluetooth, USBStorage };
    Q_ENUM(Transport)
    explicit ZMROBOConnection(QObject *parent = nullptr);
    ~ZMROBOConnection() override;
    void scan(Transport transport, bool refresh = false);
    void connectDevice(Transport transport, const QString &address, const QString &mountpoint = {},
                       const QString &storageIdentity = {});
    bool connectUsb(const QString &controller);
    bool reconnectBluetooth(const QString &controller);
    void disconnectDevice();
    void cancelConnectionAttempt();
    QStringList mountCandidates() const;
    void selectMountpoint(const QString &path);
    void upload(const QString &filename, const QString &source, const QString &sourcePath = {});
    void uploadBinary(const QString &filename, const QByteArray &image, const QStorageInfo &volume = {});
    bool uploadToUsb(const QString &filename, const QString &source, const QString &controller = {},
                     const QString &disk = {}, const QString &storageIdentity = {}, const QString &sourcePath = {},
                     const QByteArray &binary = {});
    void play(const QString &filename, const QString &source, const QString &sourcePath = {});
    void stopProgram();
    bool readMemory(const QJsonArray &addresses);
    bool writeMemory(const QJsonObject &cells);
    void checkFirmware();
    void installFirmware();
#ifdef Q_OS_WIN
    static QJsonObject usbStorageDevice(const QString &path);
    void checkDiskFirmware(const QJsonObject &disk);
    void installDiskFirmware();
#endif
    bool isConnected() const;
    bool busy() const;
    bool running() const;
    QString name() const;
    QString controllerModel() const;
    QString address() const;
    QString mountpoint() const;
    Transport transport() const;
    static QJsonArray storageDevices();
    static bool isSupportedDevice(const QJsonObject &device);
    static QString validFileName(const QString &name, bool binary = false);
  signals:
    void devicesFound(const QJsonArray &devices, studio::ZMROBOConnection::Transport transport);
    void connectedChanged(bool connected, const QString &name);
    void runningChanged(bool running);
    void output(const QString &text);
    void errorOccurred(const QString &text);
    void uploadFinished(bool success);
    void firmwareChecked(const QJsonObject &update);
    void firmwareInstalled(const QJsonObject &update);
    void firmwareStatus(const QJsonObject &status);
    void memoryFinished(const QString &action, const QJsonObject &cells, const QString &error);
    void progress(int percent);
    void pairingRequired(const QString &message);
    void operationFinished(const QString &action, bool success);
  private:
    QProcess m_process;
    QProcess *m_programPreparation = nullptr;
    QTimer m_timeout;
    QByteArray m_buffer;
    QJsonObject m_state, m_request;
    QJsonArray m_devices;
    QHash<int, QSet<QString>> m_rejectedAddresses;
    QHash<QString, QString> m_preferredUsbAddresses;
#ifdef Q_OS_WIN
    QHash<QString, QByteArray> m_preferredUsbVolumes;
#endif
    QString m_mount, m_pendingAction;
    QStorageInfo m_mountVolume;
    Transport m_transport = USBSerial;
    int m_nextId = 1, m_pendingId = 0;
    bool m_ready = false, m_disposing = false;
    bool m_bluetoothRecoverable = false;
    bool request(const QString &action, const QJsonObject &data = {});
    bool ensureBridge();
    void sendRequest();
    void receive();
    void fail(const QString &reason);
    void closeBridge();
    void setMount(const QString &path);
    void setState(const QJsonObject &state);
    bool prepareProgram(const QString &filename, const QString &source, bool upload, const QString &sourcePath,
                        const QStorageInfo &volume = {});
    void transferProgram(const QString &filename, const QString &source, bool play, const QStorageInfo &volume = {},
                         const QString &owner = {});
    bool writeFile(const QString &name, const QByteArray &data, QString *error, const QStorageInfo &volume = {},
                   const QByteArray &ownerMarker = {});
};
} // namespace studio
