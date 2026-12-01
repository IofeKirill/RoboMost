#pragma once
#include "ev3.h"
#include <string>
#include <vector>

// Modes are the stable keys shown by the port settings (for example "angleAndRate").
// Values use physical SI units described in the command help; raw modes preserve raw channels.
std::vector<double> GetSensorValues(SensorPort port);
double GetSensorValue(SensorPort port, int index = 0);
void SetSensorMode(SensorPort port, const std::string &mode);
std::string GetSensorMode(SensorPort port);
// Count complete press/release cycles, with the debounce interval set in the project.
int GetTouchBumps(SensorPort port);
void ResetTouchBumps(SensorPort port);
// IR-REM-A is a raw 16-bit value and is only supported by the sensor on channel 1.
std::vector<int> GetIRRemoteAdvanced(SensorPort port, int channel = 1);
