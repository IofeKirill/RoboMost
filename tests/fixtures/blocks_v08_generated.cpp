#include "ev3.h"
#include "blocks_runtime.h"

RoboMost::Variable timeValue{0.0};
RoboMost::Variable ready{0.0};
RoboMost::Variable result{0.0};

RoboMost::Value Square(RoboMost::Value x);

RoboMost::Value Square(RoboMost::Value x) {
    return (RoboMost::Number(x) * RoboMost::Number(x));
    return RoboMost::Value();
}

task MainTask() {
    stopTask(Worker);
    timeValue.Set(0.0);
    ready.Set(0.0);
    startTask(Worker);
    while (RoboMost::Number(ready.Get()) == 0 || RoboMost::Number(timeValue.Get()) < 100) std::this_thread::yield();
    stopTask(Worker);
    waitTask(Worker);
    result.Set(Square(7.0));
}

task Worker() {
    if (!taskHandle(MainTask).Valid()) throw std::runtime_error("Main task is not published");
    ready.Set(1);
    while (true) timeValue.Change(1);
}

int main() {
    startTask({MainTask, Worker});
    waitTask(MainTask);
    waitTask(Worker);
    return 0;
}
