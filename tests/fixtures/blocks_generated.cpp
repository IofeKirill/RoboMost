#include "ev3.h"
#include "blocks_runtime.h"

RoboMost::Variable count{0.0};
RoboMost::Variable items{RoboMost::Value::MakeList()};
RoboMost::Variable channels{0.0};
RoboMost::Variable timeValue{0.0};

RoboMost::Value Square(RoboMost::Value x);

RoboMost::Value Square(RoboMost::Value x) {
    return (RoboMost::Number(x) * RoboMost::Number(x));
    return RoboMost::Value();
}

int main() {
    count.Set(1.0);
    timeValue.Set(5.0);
    for (double rm_repeat0 = 0, rm_count0 = std::max(0.0, ::trunc(3.0)); rm_repeat0 < rm_count0; ++rm_repeat0) {
        count.Change(2.0);
        Wait(0);
    }
    for (double rm_repeat1 = 0, rm_count1 = std::max(0.0, ::trunc(2.0)); rm_repeat1 < rm_count1; ++rm_repeat1) {
        Wait(0);
        continue;
        Wait(0);
    }
    RoboMost::ListAppend(items.Get(), count.Get());
    RoboMost::ListAppend(items.Get(), "семь");
    if (RoboMost::Contains(items.Get(), "СЕМЬ")) {
        ScreenTextLine(RoboMost::Integer(0.0), std::string(RoboMost::Join({"счёт=", Square(count.Get())})));
    } else {
        ScreenTextLine(RoboMost::Integer(0.0), std::string("error"));
    }
    count.Set("8");
    count.Change(2.0);
    ScreenTextLine(RoboMost::Integer(1.0), RoboMost::Text(count.Get()));
    channels.Set(GetColorRGBRaw(::S1));
    ScreenTextLine(RoboMost::Integer(2.0), RoboMost::Text((RoboMost::RGBValue(channels.Get())).green));
    SetMotorTime(::A, 30.0, 125, true);
    Wait(500);
    return 0;
}
