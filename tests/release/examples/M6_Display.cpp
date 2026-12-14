#define _TASK_1_ 1
#include "zmrobo.h"

constexpr int square(int x) { return x * x; }

void task1(void) {
    char label[] = "M6 C++";
    SetLCDClear(0x0000);
    SetDisplayString(1, (int8_t*)label, 0xFFFF, 0x0000);
    for (int i = 1; i <= 3; ++i) {
        SetDisplayVar(2, square(i), 0xFFE0, 0x0000);
        SetWaitForTime(1);
    }
    SetWaitForTime(2);
}
