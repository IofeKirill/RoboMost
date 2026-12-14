#pragma once
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QTimer>
#include <QVector>
#include <optional>

namespace studio {
class BuildManager : public QObject {
    Q_OBJECT
  public:
    enum Target { Desktop, Brick };

    explicit BuildManager(QObject *parent = nullptr);
    void build(const QString &source, const QString &directory, Target target,
               const std::optional<QString> &sourceBuffer = std::nullopt);
    void cancel();

    // Developer verification only; never persisted to the user's compiler settings.
    void setDeveloperCompilerOverride(bool enabled) {
        m_developerCompilerOverride = enabled;
    }

    void setAdditionalSources(const QStringList &sources) {
        m_additionalSources = sources;
    }

    void setRobotConfiguration(const QJsonObject &robot) {
        m_robotConfiguration = robot;
    }

    void setProjectAssets(const QString &projectDirectory, const QStringList &assets) {
        m_projectDirectory = projectDirectory;
        m_assets = assets;
    }

    bool busy() const;
    static QString runtimeDirectory();
    static QString desktopCompiler();
    static QProcessEnvironment compilerEnvironment(bool developerOverride = false);
    static QString brickToolchainSetupCommand();
    static QJsonObject bundledToolchain(Target target, QString *error = nullptr);
  signals:
    void output(const QString &text);
    void finished(bool success, const QString &executable, studio::BuildManager::Target target);
    void brickToolchainSetupRequired(const QString &reason, const QString &setupCommand);
    void installationIncomplete(const QString &reason);

  private:
    friend struct BuildManagerCacheTestAccess;
    QProcess m_process;
    Target m_target = Desktop;
    QString m_binary;

    enum Stage {
        Idle,
        DesktopCompile,
        DesktopLink,
        DesktopReady,
        DesktopCheckBuild,
        DesktopCheckRun,
        BrickProbe,
        BrickProbeList,
        BrickConfigure,
        BrickBuild
    };

    Stage m_stage = Idle;
    QString m_cmake, m_buildDirectory, m_brickBuildProgram;
    QString m_brickConfigureDigest, m_brickConfigureStamp;
    QByteArray m_brickOutputLine, m_brickErrorLine, m_brickFirstError;
    void forwardCompilerOutput(const QByteArray &data, QByteArray &partial);
    QStringList m_brickBuildArguments;
    QStringList m_additionalSources, m_assets;
    QMap<QString, QString> m_preparedSourceDirectories;
    QMap<QString, QString> m_preparedSourceInputs;
    QString m_projectDirectory;
    QJsonObject m_robotConfiguration;
    bool m_cancelled = false;
    bool m_developerCompilerOverride = false;
    bool m_toolchainResolved = false, m_probeCustomCompiler = false, m_probeTimedOut = false;
    QTimer m_probeTimer;
    QByteArray m_probeOutput, m_probeError;
    QString m_wsl, m_probeDistro, m_pendingSource, m_pendingDirectory;
    std::optional<QString> m_pendingSourceBuffer;
    QStringList m_probedDistros;
    QStringList m_wslHostPaths, m_wslLinuxPaths;
    static QJsonObject verifyBundledToolchain(Target target, QString *error,
                                               QMap<QString, QByteArray> *verifiedDigests);
    bool discoverBrickToolchain(const QString &source, const QString &directory);
    void startWslProbe(const QString &distribution);
    void finishWslProbe(int code, QProcess::ExitStatus status);
    void failBrickToolchain(const QString &reason);
    bool probingToolchain() const;
    bool checkingDesktopToolchain() const;
    void startDesktopCompilerCheck(const QJsonObject &bundle, const QString &source,
                                   const QString &directory);
    void finishDesktopCompilerCheck(int code, QProcess::ExitStatus status);
    QString m_checkBinary, m_bundleDigest, m_verifiedDesktopDigest;
    QJsonObject m_checkBundle;
    bool m_activeBundledBuild = false;
    bool m_desktopChecking = false;

    struct DesktopUnit {
        QString source, directory, manifest, object, temporaryObject, temporaryDependencies;
        QStringList arguments, fixedInputs;
        QJsonObject context, dependencies;
        QByteArray inputDigest, objectDigest;
        bool runtime = false;
    };
    QVector<DesktopUnit> m_desktopUnits;
    int m_desktopUnitIndex = 0;
    int m_desktopCompileJobs = 1;
    QSet<QProcess *> m_desktopCompilers;
    bool m_desktopMsvc = false;
    QString m_desktopCompiler, m_desktopTemporaryBinary, m_desktopProof;
    QStringList m_desktopLinkArguments, m_desktopExtraFlags;
    QJsonObject m_desktopContext, m_desktopRuntimeHeaders, m_desktopProjectHeaders;
    QJsonObject m_desktopLinkInputs;
    QJsonObject m_desktopRuntimeArchive;
    QMap<QString, QByteArray> m_desktopDigests, m_verifiedDesktopTools;
    void startDesktopBuild(const QString &compiler, const QStringList &sources, const QString &runtime,
                           const QString &studentSource, const QString &portHeader, const QString &sourceDirectory,
                           const QString &directory, const QProcessEnvironment &environment,
                           const QStringList &extraFlags, bool portable);
    void nextDesktopUnit();
    void finishDesktopUnit(int index, QByteArray diagnostics, int code, QProcess::ExitStatus status);
    bool reuseDesktopProgram();
    void desktopProgramReady();
    void finishDesktopStage(int code, QProcess::ExitStatus status);
    bool desktopDigest(const QString &path, QByteArray *digest, QString *error);
    bool desktopUnitInputs(DesktopUnit &unit, const QStringList &dependencies, QString *error);
    bool checkDesktopRuntimeArchive(QString *error) const;
    void failDesktopBuild(const QString &error);
};
} // namespace studio
