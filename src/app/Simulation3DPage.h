#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QPointer>
#include <QTemporaryDir>
#include <QWidget>

class QLabel;
class QProcess;

namespace studio {
class BlocksWebView;
class BlocksEditor;
class BuildManager;
class CodeEditor;

class Simulation3DPage final : public QWidget {
    Q_OBJECT

public:
    explicit Simulation3DPage(QWidget *parent = nullptr);
    ~Simulation3DPage() override;
    void setLightTheme(bool light, bool blue);
    bool waterOnly() const { return m_waterOnly; }
    bool isFrontendReady() const { return m_frontendReady; }
    void setWaterOnly(bool waterOnly);
    QString waterProfile() const;
    void selectWaterRobot(const QString &profile, const QString &controller);
    void offerRobot(const QString &controller, const QString &chassis);
    void attachArduinoSketch(const QString &reference, const QJsonObject &pins);
    void editProgramPorts(const QString &path, const QString &controller, const QString &robotId,
                          const QJsonValue &water, QWidget *owner, BlocksEditor *diagram = nullptr,
                          CodeEditor *code = nullptr);
    QJsonObject projectState(const QString &projectDirectory = {}) const;
    QJsonObject projectStateForSave(const QString &projectDirectory, QMap<QString, QString> &importedPrograms) const;
    QString activeController() const;
    void setProjectState(const QJsonObject &state, const QString &projectDirectory = {});
    QString boundRobotName(const QString &path) const;
    QString boundRobotId(const QString &path, const QString &preferred = {}) const;
    QJsonObject portsRobotConfiguration(const QString &robotId) const;
    bool applyRobotDevices(const QString &robotId, const QString &path,
                           const QJsonObject &configuration, QWidget *owner);
    QMap<QString, QJsonObject> linkedProgramCells() const;
    void setProgramCells(const QString &path, const QJsonObject &cells);
    void assignProgramFromEditor(const QString &path, const QString &controller);
    void applyForma(const QJsonObject &model);
    void focusProgram(const QString &path, const QString &controller);

signals:
    void formaRequested(const QJsonObject &intent);
    void formaFinished(bool ok, const QString &error);
    void frontendReady();
    void arduinoSchematicRequested(const QString &robotId, const QJsonObject &pins, bool open);
    void arduinoEditorRequested(const QString &reference, const QJsonObject &pins, bool water, const QString &robotId);
    void arduinoHeaderRequested(const QJsonObject &pins, bool water);
    void arduinoSketchResolution(const QString &reference, QString *source, QString *error);
    void openEditorRequested(const QString &path, const QString &controller, const QString &robotId = {},
                             const QJsonValue &water = {}, const QJsonObject &robot = {});
    void editorBufferRequested(const QString &path, QJsonValue *buffer);
    void blocksBufferRequested(const QString &path, QJsonValue *buffer);
    void vexBlocksRequested(const QJsonObject &project, const QJsonObject &robot, QJsonValue *result);
    void fullscreenRequested(bool enabled);
    void editorPinsChanged(const QString &path, const QString &robotId, const QJsonObject &pins);
    void projectStateChanged();
    void programCellsEdited(const QString &path, const QJsonObject &cells);
    void programAssigned(const QString &path, const QString &robotName);
    void adoptProgramFileRequested(const QString &path, QString *projectPath);
    void robotDevicesRequested(const QString &robotId, const QString &device);
    void robotDevicesApplied(int requestId, const QString &error);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void startHost();
    void send(const QJsonObject &message);
    void readHost();
    void handleRequest(const QJsonObject &message);
    void buildEv3ForScene(const QJsonValue &id, const QJsonObject &data);
    void cancelEv3Build();
    void respond(const QJsonValue &id, const QJsonValue &result);
    void showFailure(const QString &message);
    void deliverPending();
    void receiveEditorPorts(const QJsonObject &data);
    void receiveProjectState(const QJsonObject &state);
    void chooseProgramRobot(const QJsonObject &data);
    void cancelProgramAssignment();

    BlocksWebView *m_view;
    QLabel *m_status;
    QProcess *m_host;
    BuildManager *m_ev3Builder;
    QJsonValue m_ev3BuildId;
    QString m_ev3Source;
    QString m_ev3BuildLog;
    QByteArray m_output;
    QString m_media;
    bool m_light = false;
    bool m_blueAccent = false;
    bool m_fullscreen = false;
    bool m_frontendReady = false;
    bool m_waterOnly = false;
    QJsonObject m_robotOffer, m_formaPending;
    int m_formaId = 0;
    QJsonObject m_editorPortsRequest;
    QPointer<QWidget> m_editorPortsOwner;
    QPointer<BlocksEditor> m_editorPortsDiagram;
    QPointer<CodeEditor> m_editorPortsCode;
    int m_editorPortsSequence = 0;
    QJsonObject m_projectState;
    QJsonObject m_restoredProjectState;
    QJsonObject m_programRequest;
    QMap<QString, QJsonObject> m_pendingCells;
    QString m_projectDirectory;
    QTemporaryDir m_importedPrograms;
    bool m_projectLoadPending = false;
    bool m_programSelectionPending = false;
    int m_projectLoadId = 0;
    int m_projectSequence = 0;
};
}
