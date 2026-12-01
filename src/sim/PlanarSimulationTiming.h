#pragma once

#include <algorithm>
#include <cstdint>

namespace studio::PlanarSimulationTiming {
constexpr int nominalStepMs = 10;

constexpr int wallIntervalMs(int speedMultiplier) {
    return std::max(1, nominalStepMs / std::max(1, speedMultiplier));
}

constexpr double advanceSeconds(std::int64_t wallNanoseconds, int speedMultiplier) {
    // Let the controller handle sensor reads and motor commands before the
    // next advance. Catching up a long UI stall in one event holds stale outputs.
    return std::clamp(double(wallNanoseconds) * std::max(1, speedMultiplier) / 1e9, 0., .020);
}
} // namespace studio::PlanarSimulationTiming
