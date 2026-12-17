#include "AvrSimulator.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QPointer>
#include <cmath>
#include <exception>
#include <utility>

namespace studio { namespace arduino {
namespace {
bool validPinValues(const QJsonValue &value) {
    if (!value.isObject()) return false;
    const auto pins = value.toObject();
    if (pins.size() > 256) return false;
    for (auto pin = pins.begin(); pin != pins.end(); ++pin)
        if (pin.key().isEmpty() || pin.key().size() > 32 || !pin.value().isDouble()
            || !std::isfinite(pin.value().toDouble()) || std::abs(pin.value().toDouble()) > 100000) return false;
    return true;
}
}
AvrSimulator::AvrSimulator(QObject *parent) : QObject(parent) {
    watchdog_.setSingleShot(true);
    connect(&watchdog_, &QTimer::timeout, this, [this] { fail("AVR-движок не ответил вовремя."); });
    connect(&process_, &QProcess::readyReadStandardOutput, this, &AvrSimulator::readOutput);
    connect(&process_, &QProcess::readyReadStandardError, this, [this] {
        error_.append(process_.readAllStandardError());
        if (error_.size() > 16000) error_ = error_.right(16000);
    });
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (!stopping_ && error == QProcess::FailedToStart) fail(process_.errorString());
    });
    connect(&process_, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus) {
        watchdog_.stop(); ready_ = pending_ = false;
        if (!stopping_) emit failed(QString("AVR-движок завершился (%1). %2").arg(code).arg(QString::fromUtf8(error_)));
    });
}
AvrSimulator::~AvrSimulator() { stop(); }
QString AvrSimulator::helperPath() const {
    auto overridePath = qEnvironmentVariable("ROBOMOST_AVR_HELPER");
    if (!overridePath.isEmpty()) return QFileInfo(overridePath).isExecutable() ? overridePath : QString();
#ifdef Q_OS_WIN
    const auto name = QStringLiteral("robomost-avr-helper.exe");
#else
    const auto name = QStringLiteral("robomost-avr-helper");
#endif
    const auto sibling = QDir(QCoreApplication::applicationDirPath()).filePath(name);
    if (QFileInfo(sibling).isExecutable()) return sibling;
    return QStandardPaths::findExecutable(name);
}
bool AvrSimulator::available() const { return !helperPath().isEmpty(); }
bool AvrSimulator::running() const { return ready_ && process_.state() == QProcess::Running; }
bool AvrSimulator::busy() const { return pending_; }
QMap<QString,double> AvrSimulator::pullups() const { return pullups_; }
void AvrSimulator::setI2cHandler(std::function<QJsonObject(const QJsonObject &)> handler) {
    i2cHandler_ = std::move(handler);
}
void AvrSimulator::setIoHandler(std::function<QJsonObject(const QJsonObject &)> handler) {
    ioHandler_ = std::move(handler);
}
void AvrSimulator::setIoQuantum(quint64 cycles) { ioQuantumCycles_ = qMin<quint64>(cycles, 160000); }
void AvrSimulator::start(const QString &elfPath, const QString &boardId, quint64 frequencyHz) {
    stop();
    const auto helper = helperPath();
    if (helper.isEmpty()) { emit failed("Не установлен AVR-движок robomost-avr-helper. Электрические схемы без платы доступны."); return; }
    if (!QFileInfo(elfPath).isFile() || !QStringList{"uno", "nano", "nano-old", "mega"}.contains(boardId)) {
        emit failed("Нужны существующая AVR-прошивка ELF и профиль Uno, Nano или Mega."); return;
    }
    stopping_ = false; buffer_.clear(); error_.clear(); pullups_.clear(); pending_ = true; i2cRequests_ = ioRequests_ = 0;
    stepProcessedCycles_ = lastStepTotalCycles_ = 0;
    requestedStepCycles_ = 0; allowPartialStep_ = lastStepYielded_ = false;
    frequencyHz_ = frequencyHz;
    process_.setProgram(helper);
    process_.setArguments({"--elf", elfPath, "--board", boardId, "--frequency", QString::number(frequencyHz)});
    process_.start(); watchdog_.start(10000);
}
void AvrSimulator::advance(quint64 cycles, const QMap<QString,double> &inputs, bool allowPartial) {
    if (!running() || pending_) return;
    QJsonObject values;
    for (auto it = inputs.begin(); it != inputs.end(); ++it) if (std::isfinite(it.value())) values[it.key()] = it.value();
    requestedStepCycles_ = qBound<quint64>(1, cycles, 160000);
    allowPartialStep_ = allowPartial; lastStepYielded_ = false;
    QJsonObject request{{"op", "step"}, {"cycles", double(requestedStepCycles_)}, {"inputs", values},
                        {"reactive", bool(ioHandler_)}, {"ioQuantumCycles", double(ioQuantumCycles_)}, {"allowPartial", allowPartial}};
    pending_ = true; i2cRequests_ = ioRequests_ = 0; stepProcessedCycles_ = 0; watchdog_.start(10000);
    process_.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
}
void AvrSimulator::writeSerial(const QByteArray &data) {
    if (!running()) return;
    process_.write(QJsonDocument(QJsonObject{{"op", "serial"}, {"data", QString::fromLatin1(data.toBase64())}}).toJson(QJsonDocument::Compact) + '\n');
}
void AvrSimulator::stop() {
    stopping_ = true; watchdog_.stop(); ready_ = pending_ = false;
    if (process_.state() != QProcess::NotRunning) { process_.kill(); process_.waitForFinished(1000); }
    buffer_.clear(); pullups_.clear(); i2cRequests_ = ioRequests_ = 0;
    stepProcessedCycles_ = lastStepTotalCycles_ = 0;
    requestedStepCycles_ = 0; allowPartialStep_ = lastStepYielded_ = false;
}
void AvrSimulator::fail(const QString &message) { stop(); emit failed(message); }
void AvrSimulator::readOutput() {
    buffer_.append(process_.readAllStandardOutput());
    if (buffer_.size() > 1024 * 1024) { fail("Некорректный ответ AVR-движка."); return; }
    while (buffer_.contains('\n')) {
        auto line = buffer_.left(buffer_.indexOf('\n')); buffer_.remove(0, line.size() + 1);
        const auto object = QJsonDocument::fromJson(line).object();
        const auto kind = object.value("event").toString();
        if (kind == "ready") {
            const auto frequency = object.value("frequency").toDouble(double(frequencyHz_));
            if (!std::isfinite(frequency) || frequency < 1 || frequency > SimulationClock::MaximumFrequency) {
                fail(QStringLiteral("Некорректная частота AVR-движка."));
                return;
            }
            frequencyHz_ = quint64(frequency);
            watchdog_.stop(); pending_ = false; ready_ = true; emit ready();
        }
        else if (kind == "i2c" || kind == "io") {
            const bool i2c = kind == "i2c";
            const auto request = object.value("request").toObject();
            const auto id = object.value("requestId").toDouble(-1);
            bool valid = running() && pending_ && ++(i2c ? i2cRequests_ : ioRequests_) <= 4096
                && std::isfinite(id) && id >= 1 && id <= 9007199254740991.0 && id == std::floor(id);
            if (i2c) {
                const auto address = request.value("address").toDouble(-1), byte = request.value("data").toDouble(-1);
                valid = valid && QStringList{"start", "write", "read", "stop"}.contains(request.value("condition").toString())
                    && std::isfinite(address) && address >= 0 && address <= 127 && address == std::floor(address)
                    && request.value("read").isBool() && std::isfinite(byte) && byte >= 0 && byte <= 255 && byte == std::floor(byte);
            } else {
                const auto cycles = request.value("cycles").toDouble(-1);
                valid = valid && validPinValues(request.value("outputs")) && validPinValues(request.value("pullups"))
                    && std::isfinite(cycles) && cycles >= 0 && cycles <= 1000000 && cycles == std::floor(cycles);
            }
            if (!valid) { fail(i2c ? "Некорректный запрос аппаратного I2C-интерфейса AVR." : "Некорректный запрос GPIO-интерфейса AVR."); return; }
            if (!i2c) stepProcessedCycles_ += quint64(request.value("cycles").toDouble());
            QJsonObject response = i2c ? QJsonObject{{"ack", false}, {"data", 255}} : QJsonObject{{"inputs", QJsonObject()}};
            const auto handler = i2c ? i2cHandler_ : ioHandler_;
            if (handler) {
                QPointer<AvrSimulator> guard(this);
                try { response = handler(request); }
                catch (const std::exception &exception) {
                    if (guard) fail(QStringLiteral("Ошибка электрической модели AVR: ") + QString::fromUtf8(exception.what()));
                    return;
                } catch (...) {
                    if (guard) fail("Ошибка электрической модели AVR.");
                    return;
                }
                if (!guard || !running() || !pending_) return;
            }
            QJsonObject reply{{"op", i2c ? "i2c-reply" : "io-reply"}, {"requestId", id}};
            if (i2c) {
                const auto received = response.value("data").toDouble(255);
                if ((response.contains("ack") && !response.value("ack").isBool())
                    || (response.contains("data") && !response.value("data").isDouble())
                    || !std::isfinite(received) || received < 0 || received > 255 || received != std::floor(received)) {
                    fail("Модель I2C вернула некорректный ответ."); return;
                }
                reply.insert("ack", response.value("ack").toBool(false)); reply.insert("data", int(received));
            } else {
                // The helper has already applied the exact previously supplied
                // voltages. The handler above still accounts for every edge.
                if(request.value("replay").toBool())continue;
                if(response.value("repeatable").toBool())reply.insert("repeatable",true);
                if (response.contains("inputs") && !validPinValues(response.value("inputs"))) {
                    fail("Электрическая модель вернула некорректные входы AVR."); return;
                }
                reply.insert("inputs", response.value("inputs").toObject());
                if(response.contains("ioQuantumCycles"))reply.insert("ioQuantumCycles",response.value("ioQuantumCycles"));
            }
            // This is a response inside the outstanding step, not its completion.
            // Leave pending_ and its watchdog active until the real step frame.
            if (process_.write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n') < 0) {
                fail("Не удалось передать ответ электрической модели в AVR-движок."); return;
            }
        } else if (kind == "step") {
            const auto tail = object.value("cycles").toDouble(-1);
            if (!std::isfinite(tail) || tail < 0 || tail > 1000000 || tail != std::floor(tail)) {
                fail("Некорректное число выполненных тактов AVR."); return;
            }
            lastStepTotalCycles_ = stepProcessedCycles_ + quint64(tail);
            if (object.contains("totalCycles") && object.value("totalCycles").toDouble(-1) != double(lastStepTotalCycles_)) {
                fail("Не совпадает учёт времени AVR и электрической модели."); return;
            }
            lastStepYielded_ = object.value("yielded").toBool(false);
            if (lastStepTotalCycles_ == 0
                || (lastStepYielded_ && (!allowPartialStep_ || !object.value("totalCycles").isDouble()
                    || lastStepTotalCycles_ >= requestedStepCycles_))
                || (!lastStepYielded_ && lastStepTotalCycles_ < requestedStepCycles_)) {
                fail("AVR-движок вернул незавершённый шаг без корректного учёта времени."); return;
            }
            watchdog_.stop(); pending_ = false;
            QMap<QString,double> values; const auto outputs = object.value("outputs").toObject();
            for (auto it = outputs.begin(); it != outputs.end(); ++it) values[it.key()] = it.value().toDouble();
            pullups_.clear(); const auto pulls = object.value("pullups").toObject();
            for (auto it = pulls.begin(); it != pulls.end(); ++it) pullups_[it.key()] = it.value().toDouble();
            const auto serial = QByteArray::fromBase64(object.value("serial").toString().toLatin1());
            if (!serial.isEmpty()) emit serialData(serial);
            emit stepped(values, quint64(tail));
        } else if (kind == "error") { fail(object.value("message").toString()); return; }
    }
}
}}
