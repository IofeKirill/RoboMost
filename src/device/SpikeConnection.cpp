#include "SpikeConnection.h"
#include "../app/Localization.h"
#include "../app/PythonRunner.h"
#include <QFileInfo>
#include <QJsonDocument>

namespace studio {
SpikeConnection::SpikeConnection(QObject *parent) : QObject(parent) {
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        closeBridge();
        complete("Хаб SPIKE не ответил вовремя. Подключи его снова.");
    });
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &SpikeConnection::receive);
    connect(&m_process, &QProcess::readyReadStandardError, this, [this] {
        const auto text = QString::fromUtf8(m_process.readAllStandardError());
        if (!text.isEmpty()) emit output(text);
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (!m_closing && error == QProcess::FailedToStart) {
            m_ready = false;
            complete("Не удалось запустить подключение SPIKE: " + m_process.errorString());
        }
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int, QProcess::ExitStatus) {
        if (m_closing) return;
        receive();
        m_ready = false;
        m_state = {};
        if (busy()) complete("Подключение SPIKE завершилось раньше команды.");
        else emit changed();
    });
}

SpikeConnection::~SpikeConnection() {
    m_process.disconnect(this);
    closeBridge();
}

void SpikeConnection::closeBridge() {
    m_closing = true;
    m_ready = false;
    m_state = {};
    m_buffer.clear();
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(500);
    }
    m_closing = false;
}

void SpikeConnection::cancelConnectionAttempt() {
    if (m_action != "scan" && m_action != "connect") return;
    closeBridge();
    complete();
}

void SpikeConnection::complete(const QString &error, bool logged, const QJsonObject &result) {
    m_timer.stop();
    const auto action = m_action;
    m_action.clear();
    m_pending = {};
    emit changed();
    if (!logged && !error.isEmpty() && (action == "scan" || action == "connect")) emit output(error);
    if (!action.isEmpty()) emit finished(action, error, result);
}

void SpikeConnection::request(const QString &action, QJsonObject data) {
    if (busy()) return;
    m_action = action;
    m_pending = data;
    m_pending.insert("action", action);
    m_pending.insert("id", ++m_id);
    if (m_process.state() == QProcess::NotRunning) {
        m_ready = false;
        m_buffer.clear();
        QString error;
        const auto executable = PythonRunner::executable(&error);
        const auto bridge = PythonRunner::spikeRuntimeDirectory() + "/ble_bridge.py";
        if (executable.isEmpty() || !QFileInfo::exists(bridge)) {
            complete(executable.isEmpty() ? error : QStringLiteral("В комплекте отсутствует клиент подключения SPIKE."));
            return;
        }
        auto environment = PythonRunner::environment();
        const auto language = Localization::language();
        if (language == "ru") {
            environment.remove("ROBOMOST_SPIKE_MESSAGES");
        } else {
            environment.insert("ROBOMOST_SPIKE_MESSAGES", Localization::directory().filePath(language + ".json"));
        }
        m_process.setProcessEnvironment(environment);
        m_process.start(executable, {"-I", "-B", "-u", bridge});
    }
    m_timer.start(action == "upload" || action == "play" ? 180000 : 50000);
    emit changed();
    if (m_ready) send();
}

void SpikeConnection::send() {
    m_process.write(QJsonDocument(m_pending).toJson(QJsonDocument::Compact) + '\n');
}

void SpikeConnection::receive() {
    if (m_closing) return;
    m_buffer += m_process.readAllStandardOutput();
    while (true) {
        const auto end = m_buffer.indexOf('\n');
        if (end < 0) return;
        const auto message = QJsonDocument::fromJson(m_buffer.left(end)).object();
        m_buffer.remove(0, end + 1);
        const auto event = message["event"].toString();
        if (event == "ready") {
            m_ready = true;
            if (busy()) send();
        } else if (event == "state") {
            m_state = message["state"].toObject();
            emit changed();
        } else if (event == "log") {
            emit output(message["text"].toString());
        } else if (busy() && message["id"].toInt() == m_id) {
            const auto error = message["ok"].toBool() ? QString() :
                message["error"].toString("Ошибка команды SPIKE.");
            if (error.isEmpty() && m_action == "scan") emit devicesFound(message["result"].toArray());
            complete(error, message["logged"].toBool(), message["result"].toObject());
        }
    }
}
}
