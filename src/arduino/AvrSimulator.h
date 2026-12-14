#pragma once
#include <QObject>
#include <QProcess>
#include <QMap>
#include <QJsonObject>
#include <QTimer>
#include <functional>
#include "SimulationClock.h"

namespace studio { namespace arduino {
// The GPL simavr helper runs in its own process. The application exchanges only
// JSON requests and never substitutes host-side Arduino-function recognition.
class AvrSimulator : public QObject {
    Q_OBJECT
public:
    explicit AvrSimulator(QObject *parent = nullptr);
    ~AvrSimulator() override;
    bool available() const;
    bool running() const;
    bool busy() const;
    QString helperPath() const;
    QMap<QString, double> pullups() const;
    // Full executed step, including GPIO boundaries already delivered via the
    // IO handler. stepped() itself retains its existing unprocessed-tail count.
    quint64 lastStepTotalCycles() const { return lastStepTotalCycles_; }
    bool lastStepYielded() const { return lastStepYielded_; }
    // Called for actual hardware-TWI transactions from the running AVR CPU.
    // Request: condition/start|write|read|stop, address (7-bit), read, data.
    // Reply: ack and data. An absent handler represents an unconnected bus.
    void setI2cHandler(std::function<QJsonObject(const QJsonObject &)> handler);
    // Optional per-instruction GPIO boundaries preserve short strobes/pulses.
    // Request: outputs, pullups, cycles since the previous processed boundary.
    // Reply: inputs. In this mode stepped() reports only the unprocessed tail.
    void setIoHandler(std::function<QJsonObject(const QJsonObject &)> handler);
    // Optional idle sampling for autonomous sensors. Zero keeps edge-only IO;
    // otherwise invoke IO at this MCU-cycle interval even when outputs are quiet.
    void setIoQuantum(quint64 cycles);
    void start(const QString &elfPath, const QString &boardId,
               quint64 frequencyHz = SimulationClock::Frequency);
    quint64 frequencyHz() const { return frequencyHz_; }
    void advance(quint64 cycles, const QMap<QString, double> &inputs = {}, bool allowPartial = false);
    void writeSerial(const QByteArray &data);
    void stop();
signals:
    void ready();
    void stepped(const QMap<QString, double> &outputs, quint64 cycles);
    void serialData(const QByteArray &data);
    void failed(const QString &message);
private:
    QProcess process_;
    QTimer watchdog_;
    QByteArray buffer_, error_;
    bool ready_ = false, pending_ = false, stopping_ = false;
    QMap<QString, double> pullups_;
    std::function<QJsonObject(const QJsonObject &)> i2cHandler_;
    std::function<QJsonObject(const QJsonObject &)> ioHandler_;
    int i2cRequests_ = 0;
    int ioRequests_ = 0;
    quint64 ioQuantumCycles_ = 0;
    quint64 frequencyHz_ = SimulationClock::Frequency;
    quint64 stepProcessedCycles_ = 0;
    quint64 lastStepTotalCycles_ = 0;
    quint64 requestedStepCycles_ = 0;
    bool allowPartialStep_ = false;
    bool lastStepYielded_ = false;
    void readOutput();
    void fail(const QString &message);
};
}}
