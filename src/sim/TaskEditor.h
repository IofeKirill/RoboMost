#pragma once
#include <QDialog>
#include <QJsonObject>
class QLineEdit;
class QPlainTextEdit;
class QComboBox;
class QDoubleSpinBox;
class QTableWidget;
class QTabWidget;

namespace studio {
class TaskEditor : public QDialog {
  public:
    explicit TaskEditor(const QJsonObject &scene, QWidget *parent = nullptr);
    QJsonObject configuration() const;

  private:
    void addStep(const QJsonObject &step = {});
    void addViolation(const QJsonObject &rule = {});
    void addRegion(const QJsonObject &region = {});
    QJsonObject builder() const;
    QJsonObject draftScene() const;
    void saveDraft();
    QJsonObject m_scene, m_result;
    QLineEdit *m_title = nullptr;
    QPlainTextEdit *m_description = nullptr, *m_json = nullptr;
    QComboBox *m_order = nullptr, *m_finish = nullptr, *m_timeout = nullptr;
    QDoubleSpinBox *m_limit = nullptr;
    QTableWidget *m_steps = nullptr, *m_violations = nullptr, *m_regions = nullptr;
    QTabWidget *m_tabs = nullptr;
};
} // namespace studio
