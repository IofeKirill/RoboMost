#include "ev3.h"
#include "platform.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
std::atomic<int> starts{0}, exits{0}, active{0}, peak{0}, ticks{0}, finiteRuns{0};
std::atomic<bool> controllerDone{false}, selfExited{false}, afterSelfStop{false};
std::atomic<int> groupedRuns{0}, groupedExits{0}, missingGroupHandles{0}, groupControllerRuns{0};
std::atomic<bool> groupRelease{false};
void GroupFirst();
void GroupSecond();
void Unstarted() { ++groupedRuns; }
void GroupFirst() {
    struct Cleanup { ~Cleanup() { ++groupedExits; } } cleanup;
    if (!taskHandle(GroupSecond).Valid()) ++missingGroupHandles;
    ++groupedRuns;
    while (!groupRelease.load()) ev3studio::detail::CheckCancelled();
}
void GroupSecond() {
    struct Cleanup { ~Cleanup() { ++groupedExits; } } cleanup;
    if (!taskHandle(GroupFirst).Valid()) ++missingGroupHandles;
    ++groupedRuns;
    while (!groupRelease.load()) ev3studio::detail::CheckCancelled();
}
void GroupController() {
    startTask({GroupController, GroupSecond});
    groupRelease.store(true);
    waitTask(GroupSecond);
    ++groupControllerRuns;
}
void GroupEndless() { for (;;) ev3studio::detail::CheckCancelled(); }
void GroupFailure() { throw std::runtime_error("group background failure"); }
struct Exit {
    ~Exit() { --active; ++exits; }
};
void CPU() {
    ++starts;
    const int current = ++active;
    int previous = peak.load();
    while (previous < current && !peak.compare_exchange_weak(previous, current)) {}
    Exit cleanup;
    for (;;) {
        // The IDE inserts this checkpoint for source-level task loops. The
        // frontend regression independently exercises its actual insertion.
        ev3studio::detail::CheckCancelled();
        ++ticks;
    }
}
void Finite() { ++finiteRuns; }
void Controller() {
    stopTask(CPU);
    startTask(CPU);
    while (starts.load() < 4) ev3studio::detail::CheckCancelled();
    stopTask(CPU);
    controllerDone.store(true);
}
void Self() {
    struct Cleanup { ~Cleanup() { selfExited.store(true); } } cleanup;
    stopTask(Self);
    afterSelfStop.store(true);
}
void Failure() { throw std::runtime_error("named task failure"); }
bool until(const std::function<bool()> &predicate) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}
int failures = 0;
void check(bool value, const char *message) {
    if (!value) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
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
    startTask(CPU);
    check(until([] { return ticks.load() >= 100; }), "real CPU task starts");
    std::vector<std::thread> starters;
    for (int i = 0; i < 8; ++i)
        starters.emplace_back([] { for (int n = 0; n < 50; ++n) startTask(CPU); });
    for (auto &thread : starters) thread.join();
    check(starts.load() == 1 && peak.load() == 1, "400 concurrent duplicate starts keep one active invocation");
    const auto stopStarted = std::chrono::steady_clock::now();
    stopTask(CPU);
    check(!taskRunning(CPU) && active.load() == 0 && exits.load() == 1, "stop joins task and unwinds local objects");
    check(std::chrono::steady_clock::now() - stopStarted < std::chrono::seconds(1), "CPU cancellation is responsive");
    startTask(CPU);
    check(until([] { return starts.load() == 2; }), "stopped task restarts");
    stopTask(CPU);
    for (int n = 0; n < 300; ++n) { startTask(Finite); waitTask(Finite); }
    check(finiteRuns.load() == 300 && !taskRunning(Finite), "finite task can repeatedly complete and restart");
    startTask(CPU);
    check(until([] { return starts.load() == 3; }), "controller target is running");
    startTask(Controller);
    waitTask(Controller);
    check(controllerDone.load() && !taskRunning(CPU) && starts.load() == 4, "a task stops and restarts another task");
    startTask(Self);
    waitTask(Self);
    check(selfExited.load() && !afterSelfStop.load(), "self-stop unwinds immediately");

    check(!taskHandle(Unstarted).Valid() && !taskRunning(Unstarted), "reading a never-started task handle does not launch it");
    bool invalidGroup = false;
    try { startTask({Unstarted, nullptr}); } catch (const std::invalid_argument &) { invalidGroup = true; }
    check(invalidGroup && !taskHandle(Unstarted).Valid(), "a null group member rejects the entire group before any launch");
    startTask({});
    startTask({GroupFirst, GroupSecond, GroupFirst});
    check(until([] { return groupedRuns.load() == 2; }), "all unique group members start");
    check(missingGroupHandles.load() == 0, "group publishes every handle before a new task body can run");
    starters.clear();
    for (int i = 0; i < 8; ++i)
        starters.emplace_back([] { for (int n = 0; n < 50; ++n) startTask({GroupFirst, GroupSecond}); });
    for (auto &thread : starters) thread.join();
    check(groupedRuns.load() == 2, "400 concurrent group starts do not duplicate running members");
    stopTask(GroupFirst);
    check(!taskRunning(GroupFirst) && taskRunning(GroupSecond) && groupedExits.load() == 1,
          "one grouped task can stop while another member remains running");
    const auto completedHandle = taskHandle(GroupFirst);
    check(completedHandle.Valid() && !TaskRunning(completedHandle) && groupedRuns.load() == 2,
          "legacy lookup retains the stopped handle without restarting its task");
    groupRelease.store(true);
    waitTask(GroupSecond);
    for (int n = 0; n < 150; ++n) {
        startTask({GroupFirst, GroupSecond});
        waitTask(GroupFirst); waitTask(GroupSecond);
    }
    check(groupedRuns.load() == 302 && groupedExits.load() == 302 && missingGroupHandles.load() == 0,
          "repeated finite grouped starts preserve handles and reclaim worker stacks");
    groupRelease.store(false);
    startTask(GroupController); waitTask(GroupController);
    check(groupControllerRuns.load() == 1 && !taskRunning(GroupSecond),
          "a task may include itself in a group without waiting for itself or duplicating its invocation");
    startTask({GroupEndless, GroupFailure});
    bool groupedError = false;
    try { waitTask(GroupEndless); }
    catch (const std::runtime_error &e) { groupedError = std::string(e.what()) == "group background failure"; }
    check(groupedError, "waiting for the first endless hat surfaces an error from another grouped hat");
    stopTask(GroupEndless); waitTask(GroupFailure);

    Task legacy = StartTask([] { throw std::runtime_error("legacy failure"); });
    bool legacyError = false;
    try { WaitTask(legacy); } catch (const std::runtime_error &e) { legacyError = std::string(e.what()) == "legacy failure"; }
    check(legacyError, "legacy handle API preserves exception propagation");
    ev3studio::detail::RethrowTaskFailures();

    startTask(Failure);
    check(until([] { return !taskRunning(Failure); }), "failing named task completes");
    bool namedError = false;
    try { ev3studio::detail::CheckCancelled(); }
    catch (const std::runtime_error &e) { namedError = std::string(e.what()) == "named task failure"; }
    check(namedError, "unobserved named failure reaches main checkpoint");
    ev3studio::detail::CheckCancelled();

    // No main-thread checkpoint observes this second failure before shutdown.
    // It must still be available to the launcher after the workers are joined.
    startTask(CPU);
    check(until([] { return starts.load() == 5; }), "shutdown target is running");
    startTask(Failure);
    check(until([] { return !taskRunning(Failure); }), "failed task can restart after its error is observed");
    ev3studio::detail::Shutdown();
    check(active.load() == 0 && !taskRunning(CPU), "main shutdown joins remaining named tasks");
    namedError = false;
    try { ev3studio::detail::RethrowTaskFailures(); }
    catch (const std::runtime_error &e) { namedError = std::string(e.what()) == "named task failure"; }
    check(namedError, "shutdown preserves an unobserved error for the launcher");
    bool closed = false;
    try { startTask(Finite); } catch (const std::exception &) { closed = true; }
    check(closed, "program registry rejects new tasks after shutdown");
    std::cout << "Named tasks: duplicate starts, cancellation, restart, task-to-task stop, self-stop, "
                 "finite completion, failures, shutdown, and legacy handles passed\n";
    return failures ? 1 : 0;
}
