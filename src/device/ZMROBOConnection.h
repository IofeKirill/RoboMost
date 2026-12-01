#pragma once
#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QQueue>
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
    void scan(Transport transport);
    void connectDevice(Transport transport, const QString &address, const QString &mountpoint = {});
    bool connectUsb(const QString &controller);
    void disconnectDevice();
    void cancelConnectionAttempt();
    QStringList mountCandidates() const;
    void selectMountpoint(const QString &path);
    void upload(const QString &filename, const QString &source);
    bool uploadToUsb(const QString &filename, const QString &source, const QString &controller = {});
    void play(const QString &filename, const QString &source);
    void stopProgram();
    void checkFirmware();
    void installFirmware();
    bool isConnected() const;
    bool busy() const;
    QString name() const;
    QString controllerModel() const;
    QString address() const;
    QString mountpoint() const;
    Transport transport() const;
    static QJsonArray storageDevices();
    static bool isSupportedDevice(const QJsonObject &device);
    static QString validFileName(const QString &name);
  signals:
    void devicesFound(const QJsonArray &devices, studio::ZMROBOConnection::Transport transport);
    void connectedChanged(bool connected, const QString &name);
    void output(const QString &text);
    void errorOccurred(const QString &text);
    void uploadFinished(bool success);
    void firmwareChecked(const QJsonObject &update);
    void firmwareInstalled(const QJsonObject &update);
    void firmwareStatus(const QJsonObject &status);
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
    QQueue<QJsonObject> m_uploads;
    QString m_mount, m_pendingAction;
    QStorageInfo m_mountVolume;
    Transport m_transport = USBSerial;
    int m_nextId = 1, m_pendingId = 0;
    bool m_ready = false, m_disposing = false;
    bool request(const QString &action, const QJsonObject &data = {});
    bool ensureBridge();
    void sendRequest();
    void receive();
    void fail(const QString &reason);
    void closeBridge();
    void setMount(const QString &path);
    void setState(const QJsonObject &state);
    bool prepareProgram(const QString &filename, const QString &source, bool upload, const QStorageInfo &volume = {});
    void uploadProgram(const QString &filename, const QString &source, const QStorageInfo &volume = {});
    void playProgram(const QString &source);
    void uploadNext();
    bool writeFile(const QString &name, const QByteArray &data, QString *error, const QStorageInfo &volume = {});
};
} // namespace studio
