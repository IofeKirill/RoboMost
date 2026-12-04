#pragma once
#include "ev3.h"
#include <string>
// Speeds are percentages; angles are degrees; every time argument is milliseconds.
void SetMotorTarget(MotorPort port, double position, double speed, bool wait = false);
double GetMotorTarget(MotorPort port);
void SetMotorReversed(MotorPort port, bool reversed);
bool GetMotorReversed(MotorPort port);
void SetMotorBrakeMode(MotorPort port, bool brake);
bool GetMotorBrakeMode(MotorPort port);
double GetMotorRPM(MotorPort port);
void WaitUntilMotorStop(MotorPort port);
void SetMotorSync(MotorPort first, MotorPort second, double turnRatio, double speed);
void SetMotorSyncTime(MotorPort first, MotorPort second, double turnRatio, int milliseconds, double speed);
void SetMotorSyncEncoder(MotorPort first, MotorPort second, double turnRatio, double degrees, double speed,
                         bool wait = true);
int GetButtonPressCount(BrickButton button, bool reset = false);
int GetButtonReleaseCount(BrickButton button, bool reset = false);
BrickButton WaitForButtonPress(int mask = 63);
void WaitForButtonRelease(BrickButton button);
void ClearButtonEvents();
void GenerateButtonPress(BrickButton button);
void GenerateButtonRelease(BrickButton button);
void SetSoundVolume(int volume);
int GetSoundVolume();
void PlayImmediateTone(int frequency, int milliseconds, int volume = -1);
void QueueTone(int frequency, int milliseconds, int volume = -1);
void PlaySoundFile(const std::string &path, bool wait = false);
void StopSound();
void ClearSounds();
bool IsSoundPlaying();
// Battery voltage in volts; current in amperes. The simulator uses its configured values.
double GetBatteryVoltage();
double GetBatteryCurrent();
int GetPowerDownTimer();
void SetPowerDownTimer(int minutes);
std::string RuntimeResourcePath(const std::string &relativePath);
std::string FileDataPath(const std::string &name);
bool FileExists(const std::string &path);
std::string ReadTextFile(const std::string &path);
void WriteTextFile(const std::string &path, const std::string &text, bool append = false);
double DegreesToRadians(double degrees);
double RadiansToDegrees(double radians);
double SinDegrees(double degrees);
double CosDegrees(double degrees);
int Sign(double value);
