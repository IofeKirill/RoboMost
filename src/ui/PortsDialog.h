#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <array>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace studio {

class PortsDialog : public QDialog {
    Q_OBJECT
  public:
    enum class Scope { Robot, Diagram, DiagramReadOnlyRobot };
    explicit PortsDialog(const QJsonObject &robot, QWidget *parent = nullptr,
                         Scope scope = Scope::Robot, const QJsonObject &initialModes = {},
                         const QJsonValue &portNames = {});
    QJsonObject configuration() const;
    QJsonObject initialSensorModes() const;
    QJsonObject programPortNames() const;
    bool programPortNamesChanged() const;

  private:
    void updateValidation();
    QString validationError() const;
    void updateSensorType(int index, const QString &mode = QString());

    QJsonObject m_robot;
    const Scope m_scope;
    const QJsonObject m_initialSensorModes;
    QJsonObject m_initialPortNames;
    bool m_nxt = false, m_spike = false;
    int m_motorCount = 4, m_sensorCount = 4;
    QStringList m_availableSensorTypes;
    std::array<QComboBox *, 6> m_motorTypes{};
    std::array<QComboBox *, 6> m_motorRoles{};
    std::array<QCheckBox *, 6> m_motorReverse{};
    std::array<QLineEdit *, 6> m_motorNames{};
    std::array<QComboBox *, 6> m_sensorTypes{};
    std::array<QComboBox *, 6> m_sensorModes{};
    std::array<QLineEdit *, 6> m_sensorNames{};
    std::array<QJsonObject, 6> m_sensorBases{};
    std::array<QJsonObject, 6> m_sensorSettings{};
    std::array<QMap<QString, QJsonObject>, 6> m_sensorProfiles{};
    std::array<QString, 6> m_currentSensorTypes{};
    QLabel *m_validation = nullptr;
    QPushButton *m_apply = nullptr;
};

} // namespace studio
