#pragma once
#include <QJsonObject>
#include <QMap>
#include <QWidget>

class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QFormLayout;
class QGroupBox;
class QVBoxLayout;
namespace studio {
class World;
class Canvas;
class SensorPropertiesEditor;

// The selected robot's construction, mechanism and sensor controls stay visible
// beside the field. All edits go through Canvas so they share undo/redo.
class RobotSettingsPanel final : public QWidget {
    Q_OBJECT
  public:
    RobotSettingsPanel(World *world, Canvas *canvas, QWidget *parent = nullptr);
    void setRobotId(int id);
    void selectSensor(int robotId, int port);
    void refresh();
    void setEditingEnabled(bool enabled);
  signals:
    void configurationEdited(int robotId);
    void errorOccurred(const QString &message);
  private:
    void commit();
    void refreshSensor();
    void visibility();
    QDoubleSpinBox *addNumber(QFormLayout *, const QString &, const QString &, double, double,
                              const QString &suffix = QStringLiteral(" мм"));
    World *m_world;
    Canvas *m_canvas;
    int m_robotId = 0;
    bool m_updating = false, m_editable = true;
    QMap<QString, QDoubleSpinBox *> m_numbers;
    QComboBox *m_mechanism, *m_port, *m_shape, *m_kickerLength, *m_sensorPicker;
    QComboBox *m_drivePort, *m_steeringPort;
    QComboBox *m_controller, *m_chassis, *m_motorType, *m_spikeModel;
    QCheckBox *m_differential;
    QGroupBox *m_carGroup, *m_sensorGroup;
    QWidget *m_sensorContainer;
    QVBoxLayout *m_sensorLayout;
    SensorPropertiesEditor *m_sensorEditor = nullptr;
    int m_sensorEditorRobotId = -1;
    QJsonObject m_lastSensor;
    QJsonObject m_lastRobot;
    int m_lastCanvasRobot = -1, m_lastCanvasSensor = -1;
};
}
