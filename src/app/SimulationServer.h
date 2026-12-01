#pragma once
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QHash>

namespace studio {
class World;

class SimulationServer : public QObject {
    Q_OBJECT
  public:
    explicit SimulationServer(World *world, QObject *parent = nullptr);
    bool listen();
    quint16 port() const;
    QString token() const;
    void disconnectAll();
  signals:
    void log(const QString &);

  private:
    World *m_world;
    QTcpServer m_server;
    QString m_token;
    QHash<QTcpSocket *, int> m_clients;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    void receive(QTcpSocket *socket);
};
} // namespace studio
