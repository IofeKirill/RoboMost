#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QWidget>
#include <functional>

class QComboBox;
class QLabel;
class QVBoxLayout;

namespace studio {

// Reused by the field properties panel and its standalone dialog wrapper.
class SensorPropertiesEditor final : public QWidget {
    Q_OBJECT
  public:
    explicit SensorPropertiesEditor(const QJsonObject &sensor, QWidget *parent = nullptr,
                                    bool showEv3RgbCalibration = true, bool showGeometry = true);
    bool configuration(QJsonObject *sensor, QString *error = nullptr) const;
    // Moving a sensor must not replace its form or discard in-progress input.
    void updatePlacement(const QJsonObject &sensor);

  signals:
    void changed();

  private:
    void rebuildSettings();
    QJsonObject m_sensor;
    QJsonObject m_settings;
    QComboBox *m_mode = nullptr;
    QWidget *m_settingsWidget = nullptr;
    QVBoxLayout *m_layout = nullptr;
    QList<std::function<QString(QJsonObject &)>> m_readers;
    QList<std::function<void(QJsonObject &)>> m_geometryReaders;
};

class SensorPropertiesDialog final : public QDialog {
    Q_OBJECT
  public:
    explicit SensorPropertiesDialog(const QJsonObject &sensor, QWidget *parent = nullptr);
    QJsonObject sensor() const;

  private:
    SensorPropertiesEditor *m_editor = nullptr;
    QJsonObject m_result;
};

} // namespace studio
