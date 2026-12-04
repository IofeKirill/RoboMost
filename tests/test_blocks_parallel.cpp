#include "blocks_runtime.h"
#include <iostream>
#include <atomic>
#include <thread>
int BlocksParallelMain();
extern RoboMost::Variable counter; extern RoboMost::Variable items;
int main() {
    // This is a CPU-only execution of the real runtime's StartTask/WaitTask.
    // Clear optional simulator endpoints before Shutdown so the check cannot
    // accidentally talk to a separately running studio.
#ifdef _WIN32
    _putenv_s("EV3STUDIO_PORT", "");
    _putenv_s("EV3STUDIO_TOKEN", "");
#else
    unsetenv("EV3STUDIO_PORT");
    unsetenv("EV3STUDIO_TOKEN");
#endif
    const int result=BlocksParallelMain();
    const double counter=::counter.Get().Number();
    const double count=RoboMost::Length(::items.Get());
    const double sum=RoboMost::ListSum(::items.Get());
    Task endless=StartTask([]{while(!TaskShouldStop())ev3studio::platform::SleepMs(1);});
    Task failed=StartTask([]{throw std::runtime_error("visible background failure");});
    const auto started=std::chrono::steady_clock::now();
    bool failureVisible=false;
    try { RoboMost::WaitForTasks({&endless,&failed}); }
    catch(const std::runtime_error &error) { failureVisible=std::string(error.what())=="visible background failure"; }
    const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-started).count();
    StopTask(endless); WaitTask(endless);
    // Concurrent start requests publish exactly one live handle. Reads must be
    // synchronized even when another hat starts a completed task again.
    RoboMost::TaskSlot slot;
    RoboMost::TaskGate gate;
    std::atomic<int> starts{0};
    std::vector<std::thread> callers;
    for(int i=0;i<8;++i)callers.emplace_back([&]{
        for(int j=0;j<100;++j) {
            const Task handle=slot.Start([&]{++starts;gate.Wait();});
            if(!handle.Valid()||!slot.Get().Valid())std::terminate();
        }
    });
    for(auto &caller:callers)caller.join();
    gate.Open();
    RoboMost::WaitForTasks({&slot});
    if(starts.load()!=1){std::cerr<<"Concurrent task start duplicated a running hat\n";return 1;}
    RoboMost::TaskGate cancelledGate;
    Task waiting=StartTask([&]{cancelledGate.Wait();});
    StopTask(waiting); WaitTask(waiting);
    ev3studio::detail::Shutdown();
    if(!failureVisible || elapsed>2000) {std::cerr<<"Background task failure was hidden by a running task\n";return 1;}
    if(result || counter!=40000 || count!=2000 || sum!=999000){
        std::cerr<<"Parallel generated tasks lost values or failed to finish\n";return 1;
    }
    std::cout<<"Real StartTask/WaitTask executed both generated start hats: 40000 atomic changes and 2000 retained list entries\n";
}
