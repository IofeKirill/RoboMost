#include "ApplicationPaths.h"
#include "PythonRunner.h"
#include "../sim/World.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace studio {
struct PythonRunner::Session {
    QPointer<QProcess> process;
    QByteArray buffer;
    double resumeAt = 0;
    bool shortWait = false;
    bool waiting = false, failed = false, spike = false, exited = false, normalExit = false;
};

PythonRunner::PythonRunner(World *world, QObject *parent) : QObject(parent), m_world(world) {
    connect(world, &World::advanced, this, &PythonRunner::wake);
}

PythonRunner::~PythonRunner() {
    stopAll();
    const auto checks = m_editorChecks.values();
    m_editorChecks.clear();
    for (auto *process : checks)
        process->kill();
    // Normal Stop is asynchronous; reap any last killed child only at app shutdown.
    for (auto *process : findChildren<QProcess *>())
        if (process->state() != QProcess::NotRunning) process->waitForFinished(1000);
}

QString PythonRunner::runtimeDirectory() {
    QStringList candidates{ApplicationPaths::dataDirectory() + "/runtime/zmrobo"};
#ifdef STUDIO_SOURCE_DIR
    candidates << QStringLiteral(STUDIO_SOURCE_DIR) + "/runtime/zmrobo";
#endif
    for (const auto &path : candidates)
        if (QFileInfo::exists(path + "/simulator/robot_worker.py")) return path;
    return candidates.first();
}

QString PythonRunner::spikeRuntimeDirectory() {
    QStringList candidates{ApplicationPaths::dataDirectory() + "/runtime/spike"};
#ifdef STUDIO_SOURCE_DIR
    candidates << QStringLiteral(STUDIO_SOURCE_DIR) + "/runtime/spike";
#endif
    for (const auto &path : candidates)
        if (QFileInfo::exists(path + "/robot_worker.py")) return path;
    return candidates.first();
}

QString PythonRunner::executable(QString *error) {
    const auto configured = QSettings().value("tools/python").toString().trimmed();
    if (!configured.isEmpty()) {
        const auto resolved = QFileInfo(configured).isAbsolute() ? configured : QStandardPaths::findExecutable(configured);
        if (QFileInfo(resolved).isFile()) return resolved;
        if (error) *error = QStringLiteral("Не найден выбранный Python: ") + configured;
        return {};
    }
#ifdef Q_OS_WIN
    const QStringList bundled{QCoreApplication::applicationDirPath() + "/python/python.exe",
                              runtimeDirectory() + "/python/python.exe"};
    for (const auto &path : bundled)
        if (QFileInfo(path).isFile()) return path;
    const QStringList names{"python.exe", "python3.exe", "py.exe"};
#else
#ifdef Q_OS_MACOS
    const auto bundled = QDir(ApplicationPaths::dataDirectory()).filePath("python/bin/python3");
    if (QFileInfo(bundled).isExecutable()) return bundled;
#endif
    const QStringList names{"python3", "python"};
#endif
    for (const auto &name : names) {
        const auto path = QStandardPaths::findExecutable(name);
        if (!path.isEmpty()) return path;
    }
    if (error) *error = QStringLiteral("Не найден Python. Восстанови папку runtime/zmrobo/python из комплекта RoboMost или укажи Python в настройках.");
    return {};
}

QProcessEnvironment PythonRunner::environment() {
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("PYTHONHOME"); env.remove("PYTHONPATH");
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUNBUFFERED", "1");
    env.insert("PYTHONDONTWRITEBYTECODE", "1");
    return env;
}

bool PythonRunner::check(const QString &filename, const QString &source, QString *error) {
    QString reason;
    const auto python = executable(&reason);
    if (python.isEmpty()) { if (error) *error = reason; return false; }
    QProcess process;
    process.setProcessEnvironment(environment());
    process.start(python, {"-I", "-B", "-u", runtimeDirectory() + "/check_program.py"});
    if (!process.waitForStarted(5000)) {
        if (error) *error = QStringLiteral("Python не запустился: ") + process.errorString();
        return false;
    }
    process.write(QJsonDocument(QJsonObject{{"filename", filename}, {"source", source}}).toJson(QJsonDocument::Compact) + '\n');
    process.closeWriteChannel();
    if (!process.waitForFinished(5000)) {
        process.kill(); process.waitForFinished(1000);
        if (error) *error = QStringLiteral("Проверка Python не завершилась за 5 секунд.");
        return false;
    }
    const auto result = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
    if (result["ok"].toBool()) return true;
    const auto detail = result["details"].toObject();
    if (error) {
        *error = detail["message"].toString();
        if (detail["line"].toInt() > 0) *error += QStringLiteral(" Строка %1.").arg(detail["line"].toInt());
        if (!detail["hint"].toString().isEmpty()) *error += '\n' + detail["hint"].toString();
        if (error->isEmpty()) *error = QString::fromUtf8(process.readAllStandardError()).trimmed();
        if (error->isEmpty()) *error = QStringLiteral("Python вернул некорректный ответ проверки.");
    }
    return false;
}

void PythonRunner::checkInEditor(QObject *editor, const QString &filename, const QString &source,
                                 const QStringList &commands, std::function<void(const QJsonArray &)> ready) {
    if (auto *previous = m_editorChecks.take(editor))
        previous->kill();
    const auto python = executable();
    if (python.isEmpty() || source.toUtf8().size() > 2 * 1024 * 1024)
        return;
    auto *process = new QProcess(this);
    m_editorChecks.insert(editor, process);
    process->setProcessEnvironment(environment());
    const auto finish = [this, editor, process, ready](bool success) {
        if (m_editorChecks.value(editor) == process) {
            m_editorChecks.remove(editor);
            if (success) {
                const auto result = QJsonDocument::fromJson(process->readAllStandardOutput()).object();
                if (result["ok"].toBool())
                    ready(result["diagnostics"].toArray());
            }
        }
        process->deleteLater();
    };
    connect(editor, &QObject::destroyed, process, [this, editor, process] {
        if (m_editorChecks.value(editor) == process)
            m_editorChecks.remove(editor);
        process->kill();
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [finish](int code, QProcess::ExitStatus status) { finish(code == 0 && status == QProcess::NormalExit); });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false);
    });
    connect(process, &QProcess::started, process, [process, filename, source, commands] {
        const QJsonObject request{{"filename", filename}, {"source", source}, {"live", true},
                                  {"commands", QJsonArray::fromStringList(commands)}};
        process->write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
        process->closeWriteChannel();
    });
    QTimer::singleShot(5000, process, [process] { process->kill(); });
    process->start(python, {"-I", "-B", "-u", runtimeDirectory() + "/check_program.py"});
}

bool PythonRunner::running(int robotId) const {
    return robotId < 0 ? !m_sessions.isEmpty() : m_sessions.contains(robotId);
}

bool PythonRunner::runningOnlyZmrobo() const {
    for (const auto *session : m_sessions)
        if (session->spike)
            return false;
    return !m_sessions.isEmpty();
}

double PythonRunner::stepBeforeShortWait(double budget) const {
    const double now = time();
    for (const auto *session : m_sessions)
        if (session->waiting && session->shortWait && session->resumeAt > now + 1e-9)
            budget = std::min(budget, session->resumeAt - now);
    return budget;
}

bool PythonRunner::start(int id, const QString &filename, const QString &source, QString *error,
                         const QString &workingDirectory) {
    const auto robot = m_world->robotConfig(id);
    const bool spike = robot["controller"].toString() == "SPIKE";
    if (!spike && robot["platform"].toString() != "zmrobo") {
        if (error) *error = QStringLiteral("Python-программа должна быть назначена роботу ZMROBO или SPIKE.");
        return false;
    }
    if (source.toUtf8().size() > 2 * 1024 * 1024) {
        if (error) *error = QStringLiteral("Python-программа превышает 2 МиБ.");
        return false;
    }
    QString reason;
    const auto python = executable(&reason);
    if (python.isEmpty()) { if (error) *error = reason; return false; }
    const auto worker = spike ? spikeRuntimeDirectory() + "/robot_worker.py" : runtimeDirectory() + "/simulator/robot_worker.py";
    if (!QFileInfo(worker).isFile()) {
        if (error) *error = QStringLiteral("В комплекте отсутствует Python-клиент 2D: ") + worker;
        return false;
    }
    stop(id);
    auto *session = new Session;
    session->spike = spike;
    auto *process = new QProcess(this);
    session->process = process;
    m_sessions.insert(id, session);
    process->setProcessEnvironment(environment());
    const auto directory = workingDirectory.isEmpty() ? QFileInfo(filename).absolutePath() : workingDirectory;
    if (QDir(directory).exists()) process->setWorkingDirectory(directory);
    connect(process, &QProcess::readyReadStandardOutput, this, [this, id] { receive(id); });
    connect(process, &QProcess::readyReadStandardError, this, [this, id, process] {
        const auto text = QString::fromUtf8(process->readAllStandardError());
        if (!text.isEmpty()) emit output(id, text);
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, id, process](int code, QProcess::ExitStatus status) {
        if (!m_sessions.contains(id) || m_sessions[id]->process != process) return;
        m_sessions[id]->exited = true;
        m_sessions[id]->normalExit = status == QProcess::NormalExit && code == 0;
        receive(id);
    });
    connect(process, &QProcess::errorOccurred, this, [this, id, process](QProcess::ProcessError code) {
        if (!m_sessions.contains(id) || m_sessions[id]->process != process) return;
        emit errorOccurred(id, QStringLiteral("Python: ") + process->errorString());
        m_sessions[id]->failed = true;
        if (code == QProcess::FailedToStart) finish(id, false);
    });
    connect(process, &QProcess::started, this, [this, id, filename, source, spike] {
        reply(id, QJsonObject{{"program", QJsonObject{{"filename", filename}, {"source", source}}},
                             {"robot", spike ? m_world->spikeMetadata(id) : m_world->zmMetadata(id)}});
    });
    process->start(python, {"-I", "-B", "-u", worker});
    return true;
}

void PythonRunner::reply(int id, const QJsonObject &value) {
    auto *session = m_sessions.value(id, nullptr);
    if (session && session->process) session->process->write(QJsonDocument(value).toJson(QJsonDocument::Compact) + '\n');
}

double PythonRunner::time() const { return m_world->simulationTime(); }

void PythonRunner::wake() {
    if (m_sessions.isEmpty()) return;
    const auto now = time();
    for (int id : m_sessions.keys()) {
        auto *session = m_sessions.value(id, nullptr);
        if (session && session->waiting && session->resumeAt <= now + 1e-9) {
            session->waiting = false;
            reply(id, QJsonObject{{"result", QJsonValue::Null}});
        }
    }
}

void PythonRunner::receive(int id) {
    auto *session = m_sessions.value(id, nullptr);
    if (!session || !session->process) return;
    session->buffer += session->process->readAllStandardOutput();
    if (session->buffer.size() > 1024 * 1024) {
        emit errorOccurred(id, QStringLiteral("Python передал слишком большой ответ."));
        finish(id, false); return;
    }
    int budget = 64;
    while (session->buffer.contains('\n') && budget-- > 0) {
        const auto end = session->buffer.indexOf('\n');
        const auto line = session->buffer.left(end).trimmed();
        session->buffer.remove(0, end + 1);
        if (line.isEmpty()) continue;
        QJsonParseError parse;
        const auto doc = QJsonDocument::fromJson(line, &parse);
        if (parse.error != QJsonParseError::NoError || !doc.isObject()) {
            emit errorOccurred(id, QStringLiteral("Некорректный ответ Python-клиента 2D."));
            finish(id, false); return;
        }
        const auto message = doc.object();
        const auto kind = message["kind"].toString();
        if (kind == "call") {
            const auto op = message["op"].toString();
            const auto args = message["args"].toArray();
            if (op == "advance") {
                const auto duration = args.isEmpty() ? -1 : args[0].toDouble(-1);
                if (!std::isfinite(duration) || duration < 0 || duration > 3600) {
                    reply(id, QJsonObject{{"error", QStringLiteral("Некорректная длительность ожидания.")}});
                } else {
                    session->waiting = true;
                    session->shortWait = duration > 0 && duration <= .004;
                    session->resumeAt = time() + duration;
                    if (duration == 0) QTimer::singleShot(0, this, &PythonRunner::wake);
                }
            } else {
                QString reason;
                const auto result = session->spike ? m_world->spikeCommand(id, op, args, &reason)
                                                   : m_world->zmCommand(id, op, args, &reason);
                reply(id, reason.isEmpty() ? QJsonObject{{"result", result}} : QJsonObject{{"error", reason}});
            }
        } else if (kind == "log") emit output(id, message["text"].toString());
        else if (kind == "variables") emit variablesChanged(id, message["values"].toObject());
        else if (kind == "display" && !session->spike) {
            m_world->updateZmDisplay(id, message.value("command").toObject());
        }
        else if (kind == "error") {
            session->failed = true;
            const auto details = message["details"].toObject();
            QString text = message["text"].toString();
            if (!details["message"].toString().isEmpty()) text += '\n' + details["message"].toString();
            if (!details["hint"].toString().isEmpty()) text += '\n' + details["hint"].toString();
            emit errorOccurred(id, text);
        } else if (kind == "done" && !message["success"].toBool(true)) session->failed = true;
    }
    if (session->buffer.contains('\n')) QTimer::singleShot(0, this, [this, id] { receive(id); });
    else if (session->exited) finish(id, session->normalExit && !session->failed);
}

void PythonRunner::haltMotors(int id) {
    if (m_world->robotConfig(id)["controller"].toString() == "SPIKE") {
        for (const auto &port : m_world->spikeMetadata(id)["motorPorts"].toArray())
            m_world->spikeCommand(id, "motor.stop", {port, "brake"});
        return;
    }
    const int count = m_world->zmMetadata(id)["count"].toInt();
    for (int p = 1; p <= count; ++p) m_world->zmCommand(id, "motor", {p, 0});
}

void PythonRunner::finish(int id, bool success) {
    auto *session = m_sessions.take(id);
    if (!session) return;
    if (session->process) {
        session->process->disconnect(this);
        if (session->process->state() != QProcess::NotRunning) {
            connect(session->process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), session->process, &QObject::deleteLater);
            session->process->kill();
        } else session->process->deleteLater();
    }
    delete session;
    haltMotors(id);
    emit finished(id, success);
}

void PythonRunner::stop(int id) {
    auto *session = m_sessions.take(id);
    if (!session) return;
    if (session->process) {
        session->process->disconnect(this);
        if (session->process->state() != QProcess::NotRunning) {
            connect(session->process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), session->process, &QObject::deleteLater);
            session->process->kill();
        } else session->process->deleteLater();
    }
    delete session;
    haltMotors(id);
}

void PythonRunner::stopAll() { for (int id : m_sessions.keys()) stop(id); }
} // namespace studio
