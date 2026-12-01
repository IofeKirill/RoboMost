#include "blocks_runtime.h"

#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace LifecycleProbe {
struct Schedule {
    std::atomic<bool> releaseB{false};
    std::atomic<bool> releaseA{false};
    std::atomic<bool> restartedA{false};
    std::atomic<bool> finishedA{false};
    std::atomic<bool> forcedInterleaving{false};
};

// The scheduler hook forces a legal interleaving between the first and second
// snapshots. Both values remain real TaskSlots backed by the real runtime.
struct Slot {
    RoboMost::TaskSlot *slot;
    Schedule *schedule;
    bool second;
};

Task TaskSnapshot(const Slot &probe) {
    if (probe.second && !probe.schedule->forcedInterleaving.exchange(true)) {
        probe.schedule->releaseB.store(true);
        while (TaskRunning(probe.slot->Get()))
            std::this_thread::yield();
    }
    return probe.slot->Get();
}
} // namespace LifecycleProbe

namespace {
long virtualMemoryKB() {
#ifdef __linux__
    std::ifstream status("/proc/self/status");
    std::string row;
    while (std::getline(status, row)) {
        if (row.rfind("VmSize:", 0) != 0)
            continue;
        std::istringstream number(row.substr(7));
        long result = -1;
        number >> result;
        return result;
    }
#endif
    return -1;
}
} // namespace

int main() {
#ifdef _WIN32
    _putenv_s("EV3STUDIO_PORT", "");
    _putenv_s("EV3STUDIO_TOKEN", "");
#else
    unsetenv("EV3STUDIO_PORT");
    unsetenv("EV3STUDIO_TOKEN");
#endif
    int failures = 0;
    LifecycleProbe::Schedule schedule;
    RoboMost::TaskSlot first, second;
    WaitTask(first.Start([] {}));
    second.Start([&] {
        while (!schedule.releaseB.load())
            std::this_thread::yield();
        first.Start([&] {
            schedule.restartedA.store(true);
            while (!schedule.releaseA.load())
                std::this_thread::yield();
            schedule.finishedA.store(true);
        });
    });
    std::thread release([&] {
        while (!schedule.restartedA.load())
            std::this_thread::yield();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        schedule.releaseA.store(true);
    });
    LifecycleProbe::Slot firstProbe{&first, &schedule, false};
    LifecycleProbe::Slot secondProbe{&second, &schedule, true};
    RoboMost::WaitForTasks({&firstProbe, &secondProbe});
    if (!schedule.finishedA.load() || TaskRunning(first.Get())) {
        std::cerr << "WaitForTasks missed a hat restarted between slot snapshots\n";
        ++failures;
    }
    schedule.releaseA.store(true);
    release.join();
    WaitTask(first.Get());
    WaitTask(second.Get());

    // Several observers may join the same completed invocation concurrently.
    std::atomic<int> observers{0};
    Task shared = StartTask([] { std::this_thread::sleep_for(std::chrono::milliseconds(10)); });
    std::vector<std::thread> waiters;
    for (int i = 0; i < 8; ++i)
        waiters.emplace_back([&] {
            WaitTask(shared);
            ++observers;
        });
    for (auto &waiter : waiters)
        waiter.join();
    if (observers.load() != 8) {
        std::cerr << "Concurrent WaitTask observers did not finish\n";
        ++failures;
    }

    // Finished joinable pthreads retain their entire stack until joined. On a
    // 32-bit EV3, hundreds of leaked stacks can exhaust its address space.
    RoboMost::TaskSlot repeat;
    const auto before = virtualMemoryKB();
    for (int i = 0; i < 500; ++i)
        WaitTask(repeat.Start([] {}));
    const auto after = virtualMemoryKB();
    if (before >= 0 && after >= 0 && after - before > 128 * 1024) {
        std::cerr << "500 finished hats retained " << after - before << " KB of virtual memory\n";
        ++failures;
    }
    // Exercise creation racing the final registry snapshot. Shutdown must stop
    // every published worker and reject workers arriving after it closes.
    std::atomic<int> accepted{0}, completed{0};
    std::thread creator([&] {
        for (int i = 0; i < 500; ++i) {
            try {
                StartTask([&] {
                    while (!TaskShouldStop())
                        ev3studio::platform::SleepMs(1);
                    ++completed;
                });
                ++accepted;
            } catch (const std::exception &) {
                break;
            }
        }
    });
    while (accepted.load() == 0)
        std::this_thread::yield();
    ev3studio::detail::Shutdown();
    creator.join();
    bool rejected = false;
    try { StartTask([] {}); }
    catch (const std::exception &) { rejected = true; }
    if (!rejected || completed.load() != accepted.load()) {
        std::cerr << "Shutdown missed a published worker or accepted a later worker\n";
        ++failures;
    }
    if (failures)
        return 1;
    std::cout << "Task lifecycle: restarted-hat completion, eight concurrent waiters, "
                 "500 completed restarts, and concurrent shutdown passed\n";
    return 0;
}
