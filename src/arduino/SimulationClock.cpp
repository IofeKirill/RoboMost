#include "SimulationClock.h"

#include <limits>

namespace studio { namespace arduino {
namespace {
quint64 saturatedAdd(quint64 left, quint64 right) {
    const auto limit = std::numeric_limits<quint64>::max();
    return right > limit - left ? limit : left + right;
}
}

void SimulationClock::start(qint64 wallNanoseconds, quint64 frequencyHz) {
    stop();
    frequencyHz_ = supportsFrequency(frequencyHz) ? frequencyHz : Frequency;
    active_ = true;
    lastWallNanoseconds_ = qMax<qint64>(0, wallNanoseconds);
}

void SimulationClock::stop() {
    active_ = false;
    lastWallNanoseconds_ = balance_ = 0;
    fraction_ = reservedCycles_ = discardedCycles_ = completedCycles_ = 0;
}

void SimulationClock::accrue(qint64 wallNanoseconds) {
    if (!active_ || wallNanoseconds <= lastWallNanoseconds_) return;
    const auto elapsed = quint64(wallNanoseconds - lastWallNanoseconds_);
    lastWallNanoseconds_ = wallNanoseconds;
    // Split seconds before multiplication so long application pauses do not
    // overflow. Carry sub-cycle fractions instead of losing time every tick.
    const auto numerator = (elapsed % 1000000000) * frequencyHz_ + fraction_;
    const auto cycles = (elapsed / 1000000000) * frequencyHz_ + numerator / 1000000000;
    fraction_ = numerator % 1000000000;
    balance_ += qint64(cycles);
    limitBacklog();
}

void SimulationClock::limitBacklog() {
    const auto limit = qint64(qMax<quint64>(1, MaximumBacklogCycles * frequencyHz_ / Frequency));
    if (balance_ > limit) {
        discardedCycles_ = saturatedAdd(discardedCycles_, quint64(balance_ - limit));
        balance_ = limit;
    }
}

quint64 SimulationClock::nextStep(qint64 wallNanoseconds, quint64 maximumCycles) {
    if (!active_) return 0;
    accrue(wallNanoseconds);
    if (inFlight() || maximumCycles == 0 || balance_ <= 0) return 0;
    maximumCycles = qMin(maximumCycles, MaximumStepCycles);
    const auto minimum = qMin(qMax<quint64>(1, MinimumStepCycles * frequencyHz_ / Frequency), maximumCycles);
    if (quint64(balance_) < minimum) return 0;
    reservedCycles_ = qMin(quint64(balance_), maximumCycles);
    balance_ -= qint64(reservedCycles_);
    return reservedCycles_;
}

bool SimulationClock::completeStep(quint64 actualCycles) {
    if (!active_ || !inFlight() || actualCycles == 0
        || actualCycles > quint64(std::numeric_limits<qint64>::max() / 4)) return false;
    // avr_run finishes the current instruction, so the actual step can exceed
    // its budget by a few cycles. Retain that small credit against future work.
    balance_ += qint64(reservedCycles_) - qint64(actualCycles);
    reservedCycles_ = 0;
    completedCycles_ = saturatedAdd(completedCycles_, actualCycles);
    limitBacklog();
    return true;
}

}}
