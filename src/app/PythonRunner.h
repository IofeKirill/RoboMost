#pragma once

#include <QObject>
#include <QHash>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QStringList>
#include <functional>

class QJsonArray;
class QProcess;

namespace studio {
class World;

// One interpreter per robot; all physical state stays in the shared native World.
class PythonRunner final : public QObject {
    Q_OBJECT
  public:
    explicit PythonRunner(World *world, QObject *parent = nullptr);
    ~PythonRunner() override;
    static QString executable(QString *error = nullptr);
    static QString runtimeDirectory();
    static QString spikeRuntimeDirectory();
    static QProcessEnvironment environment();
    bool start(int robotId, const QString &filename, const QString &source, QString *error = nullptr,
               const QString &workingDirectory = {});
    bool check(const QString &filename, const QString &source, QString *error = nullptr);
    enum class EditorTarget { Generic, EV3 };
    void checkInEditor(QObject *editor, const QString &filename, const QString &source,
                       const QStringList &commands, std::function<void(const QJsonArray &)> ready,
                       EditorTarget target = EditorTarget::Generic);
    bool running(int robotId = -1) const;
    bool runningOnlyZmrobo(bool includeVex = false) const;
    bool synchronizedTiming() const;
    double stepBeforeWait(double budget, bool synchronized) const;
    void stop(int robotId);
    void stopAll();
  signals:
    void scanReady();
    void output(int robotId, const QString &text);
    void errorOccurred(int robotId, const QString &text);
    void finished(int robotId, bool success);
    void variablesChanged(int robotId, const QJsonObject &values);
  private:
    struct Session;
    World *m_world;
    QHash<int, Session *> m_sessions;
    QHash<QObject *, QProcess *> m_editorChecks;
    void scheduleScan(int robotId, Session *session);
    void receive(int robotId);
    void finish(int robotId, bool success);
    void reply(int robotId, const QJsonObject &value);
    void wake();
    void haltMotors(int robotId);
    double time() const;
};
} // namespace studio
