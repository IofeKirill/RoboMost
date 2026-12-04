#include "ev3.h"
#include "blocks_runtime.h"

RoboMost::Variable counter{0.0};
RoboMost::Variable items{RoboMost::Value::MakeList()};

task task1() {
    if (!taskHandle(task1).Valid() || !taskHandle(task2).Valid()) throw std::runtime_error("Tasks began before every handle was initialized");
    for (int i = 0; i < 20000; ++i) counter.Change(1);
    for (int i = 0; i < 1000; ++i) RoboMost::ListAppend(items.Get(), i);
}

task task2() {
    if (!taskHandle(task1).Valid() || !taskHandle(task2).Valid()) throw std::runtime_error("Tasks began before every handle was initialized");
    for (int i = 0; i < 20000; ++i) counter.Change(1);
    for (int i = 0; i < 1000; ++i) RoboMost::ListAppend(items.Get(), i);
}

int main() {
    startTask({task1, task2});
    waitTask(task1);
    waitTask(task2);
    return 0;
}
