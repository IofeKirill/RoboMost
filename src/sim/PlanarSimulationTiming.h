#pragma once

#include <algorithm>
#include <cstdint>

namespace studio::PlanarSimulationTiming {
constexpr int nominalStepMs = 10;
constexpr double maximumStepSeconds = .020;
constexpr double maximumShortWaitCarrySeconds = .005;

constexpr int wallIntervalMs(int speedMultiplier, bool zmroboOnly = false) {
    // ZMROBO light reads and waits yield for as little as a millisecond.
    if (zmroboOnly)
        return 1;
    return std::max(1, nominalStepMs / std::max(1, speedMultiplier));
}

constexpr double advanceSeconds(std::int64_t wallNanoseconds, int speedMultiplier) {
    // Let the controller handle sensor reads and motor commands before the
    // next advance. Catching up a long UI stall in one event holds stale outputs.
    return std::clamp(double(wallNanoseconds) * std::max(1, speedMultiplier) / 1e9, 0., maximumStepSeconds);
}
// Keep a short backlog across controller round trips. Each completed scan
// releases at most one deadline. No held motor command crosses the next scan.
constexpr double maximumScanDebtSeconds = .100;
template<class Runner>
double synchronizedStep(const Runner &runner, std::int64_t elapsed, int rate, double &credit) {
    const double deadline = runner.stepBeforeWait(maximumStepSeconds, true);
    // Interpreter startup and paused time are not simulated time.
    if (credit < 0.) {
        if (deadline > 0.) credit = 0.;
        return 0.;
    }
    const double accrued = double(std::max<std::int64_t>(0, elapsed)) * std::max(1, rate) / 1e9;
    credit = std::min(maximumScanDebtSeconds, credit + accrued);
    if (deadline <= 0.) return 0.;
    // Avoid solving geometry and scoring five times for a single 5 ms scan.
    if (credit + 1e-9 < std::min(deadline, .005)) return 0.;
    const double dt = std::min(credit, deadline);
    credit = std::max(0., credit - dt);
    return dt;
}
} // namespace studio::PlanarSimulationTiming
