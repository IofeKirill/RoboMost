#pragma once

#include <QObject>
#include <QJsonObject>
#include <QProcess>
#include <QTimer>
#include <functional>

class QThread;

namespace studio::arduino {

// One owned process at a time. All CLI calls are argument lists, never shell commands.
class ArduinoToolchain : public QObject {
    Q_OBJECT
public:
    explicit ArduinoToolchain(QObject *parent = nullptr);
    ~ArduinoToolchain() override;
    bool configureSdk(const QString &root);
    QString sdkRoot() const { return sdkRoot_; }
    QString userDirectory() const { return userDirectory_; }
    QString configurationFile() const { return config_; }
    bool initializing() const { return initializing_; }
    bool usingBundledSdk() const { return bundled_; }
    bool available() const;
    QString errorString() const { return error_; }
    bool busy() const { return initializing_ || bool(deferred_) || !finished_ || process_.state() != QProcess::NotRunning; }
    bool monitoring() const { return !finished_ && operation_ == QLatin1String("monitor"); }
    static QString fqbn(const QString &boardId);
    bool compile(const QString &sketchDir, const QString &boardId, const QString &buildDir,
                 const QStringList &libraries = {}, quint64 frequencyHz = 0);
    bool upload(const QString &sketchDir, const QString &boardId, const QString &port,
                const QString &buildDir);
    bool discoverBoards();
    bool listLibraries();
    bool searchLibraries(const QString &query);
    bool installLibrary(const QString &name, const QString &version = {});
    bool installLibraryZip(const QString &path);
    bool listCores();
    bool installAvrCore(const QString &version = {});
    bool startMonitor(const QString &port, int baud = 115200);
    bool writeMonitor(const QByteArray &bytes);
    void stop();
    void setTimeoutMs(int milliseconds) { timeoutMs_ = qMax(1, milliseconds); }

signals:
    void output(const QString &text);
    void completed(const QString &operation, bool success, const QJsonObject &result);
    void firmwareReady(const QString &elfPath, const QString &hexPath);
    void monitorData(const QByteArray &data);
    void sdkReady(bool success);

private:
    bool run(const QString &operation, const QStringList &arguments, int timeoutMs = -1);
    bool reject(const QString &operation, const QString &message);
    void finish(int exitCode, QProcess::ExitStatus status);
    void readOutput();
    bool selectSdk(const QString &root, bool remember);
    bool defer(const QString &operation, std::function<void()> callback);
    QString compileContext() const;
    bool runCompile(QStringList arguments, const QJsonObject &previous, const QString &context);
    void deliverCompile(const QJsonObject &result);
    QString sdkRoot_, cli_, config_, userDirectory_, error_, operation_, buildDir_, sketchName_;
    QProcess process_;
    QTimer timeout_, cacheReply_;
    QByteArray stdout_, stderr_;
    QJsonObject pendingManifest_;
    QThread *initializer_ = nullptr;
    std::function<void()> deferred_;
    std::function<void()> cacheCompile_;
    QString deferredOperation_;
    bool initializing_ = false, bundled_ = false;
    bool cancelled_ = false, timedOut_ = false, finished_ = true;
    int timeoutMs_ = 180000;
};

} // namespace studio::arduino
