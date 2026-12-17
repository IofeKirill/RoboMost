#pragma once
#include "CircuitDocument.h"
#include "CircuitModelSupport.h"
#include <QStringList>
#include <QSharedPointer>

namespace studio { namespace arduino {
struct CircuitResult {
    bool success = false;
    double nextInputSeconds = 0;
    bool repeatableInputs = false;
    void scheduleInput(double seconds) {
        if(seconds>0 && (!nextInputSeconds||seconds<nextInputSeconds))nextInputSeconds=seconds;
    }
    QString error;
    QStringList warnings;
    QMap<QString, double> voltages; // PinRef::key() -> volts relative to circuit ground
    QMap<QString, double> currents; // component id -> amperes, first terminal to second
    QMap<QString, double> pinCurrents; // current entering each component terminal (A)
    QMap<QString, double> states; // LED brightness 0..1, digital output 0/1
    QMap<QString, QString> texts; // LCD/readout text keyed by component id
};
class CircuitSolver {
public:
    // External AVR output pins are Thevenin sources (25 ohm output impedance).
    // dt > 0 performs backward-Euler capacitor integration; reset before a new run.
    CircuitResult solve(const CircuitDocument &document,
                        const QMap<QString, double> &externalDrives = {}, double dt = 0,
                        const QMap<QString, double> &externalPullups = {});
    void reset();
    CircuitResult settle(const CircuitDocument &document,
                         const QMap<QString, double> &externalDrives = {},
                         const QMap<QString, double> &externalPullups = {});
    // AVR hardware TWI is exposed by simavr as byte transactions. Route those
    // transactions only to powered devices on the board's actual SDA/SCL nets.
    QJsonObject transferI2c(const CircuitDocument &document, const QString &boardComponentId,
                           const QJsonObject &request);
private:
    struct DriveFrame;
    QList<QSharedPointer<const DriveFrame>> driveFrames_;
    CircuitDocument driveCircuit_;
    QMap<QString, double> capacitorVoltages_;
    QMap<QString, double> inductorCurrents_;
    QMap<QString, double> previousVoltages_;
    QMap<QString, double> lastExternalDrives_;
    QMap<QString, double> previousSourceCurrents_;
    QMap<QString, double> lastExternalPullups_;
    QMap<QString, CircuitModelMemory> modelMemory_;
    QMap<QString, CircuitModelMemory> wireDamage_;
    bool holdingReactiveState_ = false;
    double elapsedTime_ = 0;
};
}}
