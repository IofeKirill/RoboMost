#pragma once

#include <QObject>
#include <QMap>
#include <QByteArray>
#include <QStringList>
#include <QSet>
#include <QMutex>
#include <QDeadlineTimer>
#include <memory>

namespace studio {

// Stock LEGO EV3 wire protocol. All operations are synchronous and bounded by a timeout.
// USB uses the operating system HID interface, Bluetooth uses a paired serial RFCOMM port.
class EV3Connection final : public QObject {
    Q_OBJECT
  public:
    enum class Transport { None, USB, Bluetooth };
    Q_ENUM(Transport)
    explicit EV3Connection(QObject *parent = nullptr);
    ~EV3Connection() override;
    static QStringList discoverUSB();
    static QStringList discoverUpdateUSB();
    static QStringList discoverBluetoothPorts();
    bool connectUSB(const QString &path = QString());
    bool connectBluetooth(const QString &port);
    // Adopt a verified connection prepared by a worker after it has returned to this thread.
    void takeConnection(EV3Connection &ready);
    void disconnectDevice();
    bool isConnected() const;
    QString name() const;
    QString lastError() const;
    Transport transport() const;
    void setTimeout(int milliseconds);

    // A direct command contains bytecode only; system=true expects an opcode as its first byte.
    // Result is the reply payload after the counter/type, including system opcode/status for system replies.
    QByteArray transact(const QByteArray &command, bool system = true, int globalBytes = 0,
                        int localBytes = 0);
    bool uploadFile(const QString &localPath, const QString &remotePath);
    bool uploadBytes(const QByteArray &data, const QString &remotePath);
    // Upload a persistent manually launchable EV3 project; does not start it.
    bool uploadProgram(const QString &localElf, const QString &projectName,
                       const QMap<QString, QString> &extraFiles = {});
    bool uploadVmProgram(const QByteArray &program, const QString &projectName);
    bool uploadAndRun(const QString &localElf, const QString &projectName,
                      const QMap<QString, QString> &extraFiles = {});
    QString uploadedProgramPath() const;
    QString uploadedProgramMenuName() const;
    bool startProgram(const QString &remoteRbf);
    bool stopProgram();
    double readBattery(); // volts; negative on error
    QStringList listFiles(const QString &remoteDirectory = QStringLiteral("../prjs"));
    QByteArray downloadFile(const QString &remotePath, qint64 maximumBytes = 1024 * 1024);
    QString activeProgramDirectory() const;

    // Pure protocol helpers, also used by automated codec tests.
    static QByteArray frame(quint16 counter, const QByteArray &command, bool system, int globalBytes = 0,
                            int localBytes = 0);
    static QByteArray makeLauncher(const QString &shellCommand,
                                   const QString &ownedProcessPoll = QString());
    static QString safeProgramName(const QString &value);
    static QByteArray nativeLauncherForProject(const QString &projectName);

  signals:
    void log(const QString &text);
    void transferDetail(const QString &text);
    void uploadProgress(qint64 sent, qint64 total);
    void connectionChanged(bool connected);

  private:
    struct Native;
    struct ProjectLocation {
        QString menuName, folder, absoluteDirectory, programPath;
        bool created = false;
    };
    std::unique_ptr<Native> native_;
    QMutex mutex_;
    Transport transport_ = Transport::None;
    QString name_, endpoint_, error_, activeDir_, uploadedRbf_, uploadedMenuName_;
    QSet<QString> vmOnlyFolders_;
    quint16 counter_ = 0;
    int timeout_ = 4000;
    QByteArray pending_;
    bool fail(const QString &message);
    bool writePacket(const QByteArray &packet);
    QByteArray readPacket(const QDeadlineTimer &deadline);
    QByteArray transactUnlocked(const QByteArray &command, bool system, int globals = 0, int locals = 0);
    bool ensureDirectory(const QString &path, bool *created = nullptr);
    bool prepareProgramFolder(const QString &projectName, ProjectLocation &location);
    void rememberUploadedProgram(const ProjectLocation &location, bool native);
    static QByteArray nativeLauncher(const QString &directory);
    bool checkSystem(const QByteArray &reply, quint8 opcode, bool allowEof = false,
                     const QString &context = QString());
    void closeUploadHandle(quint8 handle);
    bool sendShell(const QString &command);
    bool stopOwnedNative(const QString &managedDirectory);
};

} // namespace studio
