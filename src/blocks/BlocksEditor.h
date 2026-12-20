#pragma once

#include "VisualProgram.h"
#include <QJsonObject>
#include <QStringList>
#include <QWidget>

class QLabel;
class QStackedLayout;
class QTimer;

namespace studio {
class BlocksWebView;

class BlocksEditor : public QWidget {
    Q_OBJECT
public:
    explicit BlocksEditor(QWidget *parent = nullptr);
    static QJsonObject emptyProject(const QString &controller = QStringLiteral("EV3"));
    static QJsonObject emptyDiagram(const QString &controller = QStringLiteral("EV3"),
                                    const QString &spikeProfile = {});
    static bool validateProject(const QJsonObject &project, QString *error = nullptr);
    static QString assetDirectory();

    void setProject(const QJsonObject &project);
    bool switchZmProject(const QJsonObject &candidate, bool previewOnly, QString *error);
    bool waitForSnapshot(QString *error);
    QJsonObject project() const;
    // The host binds this widget to a program, independently of which tab is
    // visible. Text programs and a closed project must not run a hidden loader.
    void setActive(bool active);
    bool isActive() const;
    void setRobotConfiguration(const QJsonObject &robot);
    void setProgramPortNames(const QJsonObject &names);
    void setDeviceConfiguration(const QJsonObject &configuration);
    void setInitialSensorModes(const QJsonObject &modes);
    void setDarkTheme(bool dark, bool blue = false);
    void setDeviceConnected(bool connected, const QString &name = {});
    void setBusy(bool busy, const QString &text = {});
    QString cppSource() const;
    QString ev3Source(const QString &language, QString *error) const;
    QString e6CSource(QString *error) const;
    QJsonObject ev3Configuration() const;
    QStringList errors() const;
    bool isReady() const;
    bool flush(QString *error = nullptr, int timeoutMs = 2500);
    QJsonObject diagramMenuState() const;

public slots:
    void requestCompile();
    void requestUpload();
    void requestOpen2D();
    void requestAction(const QString &action);
    void reload();

signals:
    void workspaceChanged();
    void generatedCodeChanged(const QString &source);
    void compileRequested(const QString &source);
    void uploadRequested(const QString &source);
    void ev3UploadMenuRequested();
    void open2DRequested(const QString &source);
    void run2DRequested(const QString &source);
    void fileActionRequested(const QString &action);
    void connectDeviceRequested();
    void stopRequested();
    void themeToggleRequested();
    void readyChanged(bool ready);
    void errorOccurred(const QString &message);
    void stateSynchronized(const QString &requestId);
    void diagramMenuStateChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    QJsonObject robotForGenerator() const;
    void receive(const QJsonObject &message);
    void transferSubprogram(const QString &action, const QJsonObject &subprogram, quint64 revision);
    void synchronize();
    void showFailure(const QString &message);

    BlocksWebView *m_view = nullptr;
    QWidget *m_statusPage = nullptr;
    QLabel *m_status = nullptr;
    QStackedLayout *m_stack = nullptr;
    QTimer *m_startTimer = nullptr;
    QJsonObject m_project, m_robot, m_diagramMenuState;
    QString m_code, m_document, m_documentSession;
    QStringList m_errors;
    bool m_dark = true, m_ready = false, m_started = false, m_active = true;
    bool m_blueAccent = false;
    bool m_transportReady = false, m_loadingProject = true;
    bool m_flushing = false;
    bool m_dispatchingSnapshot = false;
    bool m_connected = false, m_busy = false;
    QString m_deviceName, m_busyText;
    quint64 m_syncCounter = 0, m_revision = 0;
};

} // namespace studio
