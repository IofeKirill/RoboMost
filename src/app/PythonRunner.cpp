#include "ApplicationPaths.h"
#include "PythonRunner.h"
#include "ControlScan.h"
#include "VexIQ.h"
#include "PythonRuntime.h"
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
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>

namespace studio {
struct PythonRunner::Session {
    QPointer<QProcess> process;
    QByteArray buffer;
    QElapsedTimer turn;
    unsigned callsSinceWake = 0;
    double resumeAt = 0;
    bool shortWait = false;
    bool synchronizedScan = false, batchAllowed = false;
    ControlScan scan;
    QJsonArray nextLights, frameReads;
    bool frameRequest = false;
    bool waiting = false, failed = false, spike = false, vex = false, exited = false, normalExit = false;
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

QString PythonRunner::executable(QString *error) { return PythonRuntime::executable(error); }
QProcessEnvironment PythonRunner::environment() { return PythonRuntime::environment(); }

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
                                 const QStringList &commands, std::function<void(const QJsonArray &)> ready,
                                 EditorTarget target) {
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
    const bool ev3 = target == EditorTarget::EV3;
    const auto request = ev3 ? source.toUtf8() :
        QJsonDocument(QJsonObject{{"filename", filename}, {"source", source}, {"live", true},
                                  {"commands", QJsonArray::fromStringList(commands)}}).toJson(QJsonDocument::Compact) + '\n';
    connect(process, &QProcess::started, process, [process, request] {
        process->write(request);
        process->closeWriteChannel();
    });
    QTimer::singleShot(5000, process, [process] { process->kill(); });
    QStringList arguments{"-I", "-B", "-u", ev3
        ? ApplicationPaths::dataDirectory() + "/runtime/ev3-python/lower.py"
        : runtimeDirectory() + "/check_program.py"};
    if (ev3) arguments << "--check";
    process->start(python, arguments);
}

bool PythonRunner::running(int robotId) const {
    return robotId < 0 ? !m_sessions.isEmpty() : m_sessions.contains(robotId);
}

bool PythonRunner::runningOnlyZmrobo(bool includeVex) const {
    for (const auto *session : m_sessions)
        if (session->spike || (session->vex && !includeVex))
            return false;
    return !m_sessions.isEmpty();
}

bool PythonRunner::synchronizedTiming() const {
    // SPIKE and VEX can poll the clock or a motor until it changes without
    // issuing a wait. Allow those loops to progress, but keep the world
    // still during a normal round trip after waking a sleeping controller.
    for (const auto *session : m_sessions)
        if ((session->spike || session->vex) && !session->waiting &&
            session->turn.isValid() &&
            (session->turn.elapsed() >= 100 ||
             (session->callsSinceWake >= 3 && session->turn.elapsed() >= 4)))
            return false;
    return !m_sessions.isEmpty();
}

double PythonRunner::stepBeforeWait(double budget, bool synchronized) const {
    const double now = time();
    for (auto *session : m_sessions) {
        session->synchronizedScan = synchronized;
        session->batchAllowed = synchronized && m_sessions.size()==1;
        if (synchronized && (!session->waiting || session->resumeAt <= now + 1e-9))
            return 0;
        if (session->waiting && session->resumeAt > now + 1e-9)
            budget = std::min(budget, session->resumeAt - now);
    }
    return budget;
}

bool PythonRunner::start(int id, const QString &filename, const QString &source, QString *error,
                         const QString &workingDirectory) {
    const auto robot = m_world->robotConfig(id);
    const bool spike = robot["controller"].toString() == "SPIKE";
    const bool vex = VexIQ::matches(robot);
    if (!spike && !vex && robot["platform"].toString() != "zmrobo") {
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
    auto worker = spike ? spikeRuntimeDirectory() + "/robot_worker.py" : runtimeDirectory() + "/simulator/robot_worker.py";
    if (vex) {
        worker = ApplicationPaths::dataDirectory() + "/runtime/vex/robot_worker.py";
        if (!QFileInfo(worker).isFile()) worker = QStringLiteral(STUDIO_SOURCE_DIR "/runtime/vex/robot_worker.py");
    }
    if (!QFileInfo(worker).isFile()) {
        if (error) *error = QStringLiteral("В комплекте отсутствует Python-клиент 2D: ") + worker;
        return false;
    }
    stop(id);
    auto *session = new Session;
    session->spike = spike;
    session->vex = vex;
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
    connect(process, &QProcess::started, this, [this, id, filename, source, spike, vex] {
        if (auto *s = m_sessions.value(id)) s->turn.start();
        reply(id, QJsonObject{{"controllerFrames", !spike && !vex},
                             {"program", QJsonObject{{"filename", filename}, {"source", source}}},
                             {"robot", spike ? m_world->spikeMetadata(id) : vex ? QJsonObject{{"rightPort", m_world->robotConfig(id).value("vexRightPort").toInt(6)}} : m_world->zmMetadata(id)}});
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
            if (session->spike || session->vex) {
                session->turn.start();
                session->callsSinceWake = 0;
            }
            if (session->scan.period>0) {
                if (session->scan.remaining>0) {
                    scheduleScan(id,session);
                } else {
                    reply(id,{{"result",session->scan.result}});
                    session->scan={};
                }
                continue;
            }
            QJsonObject response{{"result", QJsonValue::Null}};
            if (session->synchronizedScan && !session->nextLights.isEmpty()) {
                // In lockstep the world cannot move until this scan has finished.
                // Return each requested port once, sampled after the physics step.
                QJsonObject lights;
                for (const auto &port : session->nextLights) {
                    const int p = port.toInt();
                    if (p < 1 || p > 8) continue;
                    QString error;
                    const auto value = m_world->zmCommand(id, "read", {p, "light"}, &error);
                    if (error.isEmpty() && value.isDouble()) lights.insert(QString::number(p), value);
                }
                response.insert("lights", lights);
            }
            if (session->frameRequest && session->synchronizedScan && m_sessions.size()==1) {
                QJsonArray values;
                for (auto item : std::as_const(session->frameReads)) {
                    auto query = item.toArray();
                    const auto op = query.isEmpty() ? QString() : query.takeAt(0).toString();
                    const bool safe = (op=="system_time" && query.isEmpty()) ||
                        (op=="read" && query.size()==3 && query.at(1)=="light" && query.at(2).isNull()) ||
                        (op=="get_default" && query.size()==3 && query.at(0)=="cells");
                    QString error;
                    const auto v = safe ? m_world->zmCommand(id,op,query,&error) : QJsonValue();
                    values.append(error.isEmpty() && v.isDouble() ? v : QJsonValue(QJsonValue::Null));
                }
                response.insert("result", values);
            }
            session->frameReads = {};
            session->frameRequest = false;
            session->synchronizedScan = false;
            session->nextLights = {};
            reply(id, response);
        }
    }
}

void PythonRunner::scheduleScan(int id, Session *session) {
    QString reason;
    if (!session->scan.execute(*m_world,id,reason)) {
        session->scan={};
        reply(id,{{"error",reason.isEmpty()?QStringLiteral("Invalid control scan"):reason}});
        return;
    }
    session->waiting=true;
    session->shortWait=true;
    session->resumeAt=time()+session->scan.period;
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
            if ((session->spike || session->vex) && session->callsSinceWake < 3)
                ++session->callsSinceWake;
            const auto op = message["op"].toString();
            const auto args = message["args"].toArray();
            if (op == "control_scan") {
                ControlScan scan;
                if (session->spike || session->vex || m_sessions.size()!=1 ||
                    !session->batchAllowed || session->waiting || !scan.load(args)) {
                    reply(id,{{"result",QJsonValue::Null}});
                    continue;
                }
                session->scan=std::move(scan);
                session->nextLights={};
                scheduleScan(id,session);
                if (session->waiting) emit scanReady();
            } else if (op == "advance") {
                const auto duration = args.isEmpty() ? -1 : args[0].toDouble(-1);
                if (!std::isfinite(duration) || duration < 0 || duration > 3600) {
                    reply(id, QJsonObject{{"error", QStringLiteral("Некорректная длительность ожидания.")}});
                } else {
                    if (!session->spike && !session->vex && args.size()==3) {
                        auto reads=args.at(1).toArray(), drives=args.at(2).toArray();
                        if (reads.size()>16 || drives.size()>2) {
                            reply(id,{{"error",QStringLiteral("Некорректный запрос симулятора.")}});
                            continue;
                        }
                        QString error;
                        for(auto entry:std::as_const(drives)) {
                            m_world->zmCommand(id,"motor",entry.toArray(),&error);
                            if(!error.isEmpty()) break;
                        }
                        if(!error.isEmpty()){reply(id,{{"error",error}}); continue;}
                        session->frameRequest=true;
                        session->frameReads=reads;
                    }
                    session->waiting = true;
                    session->shortWait = duration > 0 && duration <= .004;
                    session->resumeAt = time() + duration;
                    if (duration == 0) QTimer::singleShot(0, this, &PythonRunner::wake);
                    else {
                        auto lights = message.value("lights").toArray();
                        if (lights.size() <= 8) session->nextLights = lights;
                        emit scanReady();
                    }
                }
            } else {
                QString reason;
                const auto result = session->spike ? m_world->spikeCommand(id, op, args, &reason)
                                                   : session->vex ? m_world->vexCommand(id, op, args, &reason)
                                                                  : m_world->zmCommand(id, op, args, &reason);
                reply(id, reason.isEmpty() ? QJsonObject{{"result", result}} : QJsonObject{{"error", reason}});
            }
        } else if (kind == "drive" && !session->spike && !session->vex) {
            // Ordered, nonblocking writes only for already validated motor channels.
            QString reason;
            m_world->zmCommand(id, "motor", message.value("args").toArray(), &reason);
            if (!reason.isEmpty()) {
                emit errorOccurred(id, reason);
                finish(id, false);
                return;
            }
        } else if (kind == "log") emit output(id, message["text"].toString());
        else if (kind == "variables") emit variablesChanged(id, message["values"].toObject());
        else if (kind == "display" && !session->spike) {
            m_world->updateZmDisplay(id, message.value("command").toObject());
        }
        else if (kind == "error") {
            session->failed = true;
            if (message["native"].isObject()) {
                setProperty("nativeReport",message["native"].toObject());
                emit errorOccurred(id,QStringLiteral("C/C++"));
                setProperty("nativeReport",QVariant());
                continue;
            }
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
    if (VexIQ::matches(m_world->robotConfig(id))) {
        m_world->command(id, "stop_all", {});
        return;
    }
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
