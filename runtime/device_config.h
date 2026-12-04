#pragma once
#include <string>

namespace ev3studio {
namespace detail {
// Loaded once from EV3STUDIO_CONFIG, or ./studio-config.txt on the brick.
std::string DeviceSetting(const std::string &key, const std::string &fallback = "");
int DefaultSoundVolume();
// Desktop profiles: SPIKE 6/6, NXT 3/4, EV3 4/4. The physical EV3
// build always retains its four output and four input driver bounds.
int MotorPortCount();
int SensorPortCount();
bool MotorBrakeSetting(int port);
void SetMotorBrakeSetting(int port, bool brake);
} // namespace detail
} // namespace ev3studio
