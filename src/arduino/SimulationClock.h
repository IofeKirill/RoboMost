#pragma once

#include <QtGlobal>

namespace studio { namespace arduino {

// Wall time determines how much real MCU work is due. A reservation represents
// one outstanding helper step; it never advances the circuit or changes a pin.
// Callers use a monotonic clock and request real execution of each oscillator
// tick budget. At divider one, an oscillator tick is an MCU cycle.
// If the helper yields early, completeStep refunds its unexecuted remainder.
class SimulationClock {
public:
    static constexpr quint64 Frequency = 16000000;
    static constexpr quint64 MaximumFrequency = 20000000;
    static constexpr quint64 MinimumStepCycles = 16000;   // 1 ms at 16 MHz
    static constexpr quint64 MaximumStepCycles = 160000;  // Helper protocol limit
    static constexpr quint64 MaximumBacklogCycles = 4000000; // 250 ms at 16 MHz

    static constexpr bool supportsFrequency(quint64 frequencyHz) {
        return frequencyHz > 0 && frequencyHz <= MaximumFrequency;
    }

    void start(qint64 wallNanoseconds, quint64 frequencyHz = Frequency);
    void stop();
    quint64 nextStep(qint64 wallNanoseconds, quint64 maximumCycles = MaximumStepCycles);
    bool completeStep(quint64 actualCycles);

    bool active() const { return active_; }
    quint64 frequencyHz() const { return frequencyHz_; }
    bool inFlight() const { return reservedCycles_ != 0; }
    quint64 backlogCycles() const { return balance_ > 0 ? quint64(balance_) : 0; }
    quint64 discardedCycles() const { return discardedCycles_; }
    quint64 completedCycles() const { return completedCycles_; }

private:
    bool active_ = false;
    quint64 frequencyHz_ = Frequency;
    qint64 lastWallNanoseconds_ = 0;
    qint64 balance_ = 0;
    quint64 fraction_ = 0;
    quint64 reservedCycles_ = 0;
    quint64 discardedCycles_ = 0;
    quint64 completedCycles_ = 0;
    void accrue(qint64 wallNanoseconds);
    void limitBacklog();
};

}}
