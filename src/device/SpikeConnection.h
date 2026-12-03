#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>

namespace studio {
class SpikeConnection final : public QObject {
    Q_OBJECT
  public:
    explicit SpikeConnection(QObject *parent);
    ~SpikeConnection() override;
    const QJsonObject &state() const { return m_state; }
    bool connected() const { return !m_state.isEmpty(); }
    bool busy() const { return !m_action.isEmpty(); }
    void request(const QString &action, QJsonObject data = {});
    void cancelConnectionAttempt();

  signals:
    void changed();
    void devicesFound(const QJsonArray &devices);
    void output(const QString &text);
    void finished(const QString &action, const QString &error, const QJsonObject &result);

  private:
    QProcess m_process;
    QTimer m_timer;
    QJsonObject m_state, m_pending;
    QByteArray m_buffer;
    QString m_action;
    int m_id = 0;
    bool m_ready = false, m_closing = false;

    void receive();
    void send();
    void complete(const QString &error = {}, bool logged = false, const QJsonObject &result = {});
    void closeBridge();
};
}
