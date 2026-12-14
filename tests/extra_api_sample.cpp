#include "ev3.h"
#include "blocks_runtime.h"
#include <cmath>
#include <stdexcept>

int ev3_user_main() {
    SetMotorBrakeMode(A, false);
    if (GetMotorBrakeMode(A))
        return 1;
    SetMotorTarget(A, 720, 40);
    if (GetMotorTarget(A) != 720)
        return 2;
    SetMotorReversed(A, true);
    if (!GetMotorReversed(A))
        return 3;
    if (std::abs(GetMotorRPM(A) - 60) > 1e-6)
        return 4;
    SetMotorSync(B, C, 0, 30);
    SetMotorSyncTime(B, C, 50, 20, 30);
    SetMotorSyncEncoder(B, C, 100, 360, 30);
    GenerateButtonPress(Enter);
    if (WaitForButtonPress() != Enter || GetButtonPressCount(Enter) != 1)
        return 5;
    GenerateButtonRelease(Enter);
    WaitForButtonRelease(Enter);
    if (GetButtonReleaseCount(Enter, true) != 1 || GetButtonReleaseCount(Enter) != 0)
        return 6;
    ClearButtonEvents();
    SetSoundVolume(23);
    PlayTone(440, 10);
    if (GetSoundVolume() != 23)
        return 7;
    QueueTone(550, 10);
    QueueTone(660, 10);
    Wait(60);
    ClearSounds();
    if (IsSoundPlaying())
        return 8;
    QueueTone(770, 10);
    Wait(25);
    ClearSounds();
    PlaySoundFile("sound.wav", true);
    if (GetBatteryVoltage() != 8.2 || GetBatteryCurrent() != .4)
        return 9;
    SetPowerDownTimer(10);
    if (GetPowerDownTimer() != 10)
        return 10;
    auto path = FileDataPath("records/результат.txt");
    WriteTextFile(path, "Привет\n");
    WriteTextFile(path, RoboMost::Text(GetMotorEncoder(B)) + "\n", true);
    WriteTextFile(path, RoboMost::Text(GetMotorEncoder(B) + 2), true);
    if (!FileExists(path) || ReadTextFile(path) != "Привет\n42.5\n44.5")
        return 11;
    if (std::abs(SinDegrees(90) - 1) > 1e-9 || std::abs(CosDegrees(180) + 1) > 1e-9 || Sign(-2) != -1)
        return 12;
    const auto hsv = GetColorHSV(S1);
    if (std::abs(hsv.hue) > 1e-6 || std::abs(hsv.saturation - 100) > 1e-6 || std::abs(hsv.value - 50) > 1e-6)
        return 13;
    Print("EXTRA_API_OK");
    return 0;
}
