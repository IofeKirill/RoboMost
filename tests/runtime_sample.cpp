#include "ev3.h"
#include <cassert>
#include <stdexcept>

int ev3_user_main() {
    Motor(B, 42);
    assert(Encoder(B) == 123);
    ResetEncoder(B);
    MotorDegrees(C, 30, -90);
    assert(ReadColorLight(S1) == 77);
    const RGB rgb = ReadRGB(S1);
    assert(rgb.red == 10 && rgb.green == 20 && rgb.blue == 30);
    ScreenText(1, 2, "Привет\nEV3\t100%");
    Watch("Коэффициент kP", 0.125);
    SendMessage("box", "Текст");
    SendMessage("box", 42);
    SendMessage("box", true);
    SharedValue<int> count{0};
    auto task = StartTask([&] {
        while (!TaskShouldStop()) {
            count = count.Get() + 1;
            Wait(10);
        }
    });
    Wait(100);
    StopTask(task);
    WaitTask(task);
    assert(count.Get() > 0);
    auto failing = StartTask([] { throw std::runtime_error("expected"); });
    bool caught = false;
    try {
        WaitTask(failing);
    } catch (const std::runtime_error &) {
        caught = true;
    }
    assert(caught);
    Print("runtime-ok");
    return 0;
}
