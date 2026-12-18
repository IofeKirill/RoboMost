#include "SimulationServer.h"
#include "../sim/World.h"
#include <QUuid>
#include <QUrl>

namespace studio {
SimulationServer::SimulationServer(World *w, QObject *p)
    : QObject(p), m_world(w), m_token(QUuid::createUuid().toString(QUuid::Id128)) {
    connect(&m_server, &QTcpServer::newConnection, this, [this] {
        while (m_server.hasPendingConnections()) {
            auto *s = m_server.nextPendingConnection();
            // Small request/reply traffic, including timers and sensor polls.
            s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
            m_clients.insert(s, -1);
            m_buffers.insert(s, {});
            connect(s, &QTcpSocket::readyRead, this, [this, s] { receive(s); });
            connect(s, &QTcpSocket::disconnected, this, [this, s] {
                m_clients.remove(s);
                m_buffers.remove(s);
                s->deleteLater();
            });
        }
    });
}

bool SimulationServer::listen() {
    return m_server.isListening() || m_server.listen(QHostAddress::LocalHost, 0);
}

quint16 SimulationServer::port() const {
    return m_server.serverPort();
}

QString SimulationServer::token() const {
    return m_token;
}

void SimulationServer::disconnectAll() {
    const auto sockets = m_clients.keys();
    for (auto *s : sockets)
        s->abort();
}

void SimulationServer::receive(QTcpSocket *s) {
    auto &buffer = m_buffers[s];
    buffer += s->readAll();
    if (buffer.size() > 131072) {
        s->abort();
        return;
    }
    while (buffer.contains('\n')) {
        auto end = buffer.indexOf('\n');
        auto line = buffer.left(end);
        buffer.remove(0, end + 1);
        if (line.endsWith('\r'))
            line.chop(1);
        auto parts = line.split('\t');
        if (m_clients.value(s, -1) < 0) {
            bool ok = false;
            int robot = parts.size() == 3 ? parts[2].toInt(&ok) : -1;
            if (parts.size() != 3 || parts[0] != "HELLO" || QString::fromUtf8(parts[1]) != m_token || !ok ||
                m_world->robotConfig(robot).isEmpty()) {
                s->write("ERR\tAuthentication%20failed\n");
                s->disconnectFromHost();
                return;
            }
            m_clients[s] = robot;
            s->write("OK\n");
            continue;
        }
        if (parts.isEmpty())
            continue;
        QString op = QString::fromUtf8(parts.takeFirst());
        // A single atomic snapshot for a native task's sequence of short waits.
        if (op == "field_clock") {
            s->write("OK\t" + QByteArray::number(m_world->simulationTime()*1000., 'f', 6) +
                     "," + QByteArray::number(m_clockRate) + "\n");
            continue;
        }
        QStringList args;
        for (auto &p : parts)
            args << QUrl::fromPercentEncoding(p);
        QString error;
        auto result = m_world->command(m_clients[s], op, args, &error);
        if (error.isEmpty())
            s->write(
                "OK\t" +
                QUrl::toPercentEncoding(result.userType() == QMetaType::Bool
                                            ? (result.toBool() ? QStringLiteral("1") : QStringLiteral("0"))
                                            : result.toString()) +
                "\n");
        else
            s->write("ERR\t" + QUrl::toPercentEncoding(error) + "\n");
    }
}
} // namespace studio
