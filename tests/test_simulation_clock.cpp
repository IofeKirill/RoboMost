#include "arduino/SimulationClock.h"

#include <QCoreApplication>
#include <QTextStream>
#include <limits>

using studio::arduino::SimulationClock;

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream out(stdout), err(stderr); int checks = 0, failures = 0;
    auto expect = [&](bool ok, const QString &message) {
        ++checks; if (!ok) { ++failures; err << "FAIL: " << message << '\n'; }
    };
    SimulationClock clock;
    expect(!clock.active() && !clock.inFlight() && clock.nextStep(1000000000) == 0, "inactive clock cannot accumulate old work");
    clock.start(0);
    expect(clock.nextStep(500000) == 0, "wait for a useful batch instead of spinning sub-millisecond requests");
    expect(clock.nextStep(1000000) == 16000 && clock.inFlight(), "one wall millisecond reserves one real MCU millisecond");
    expect(clock.nextStep(2000000) == 0 && clock.backlogCycles() == 16000, "busy clock accrues wall time but never queues a second helper step");
    expect(clock.completeStep(16004) && !clock.inFlight() && clock.completedCycles() == 16004, "actual instruction overshoot is counted once");
    expect(!clock.completeStep(16004), "duplicate completion cannot count MCU work twice");
    expect(clock.nextStep(2000000) == 0, "instruction overshoot is credit against the next batch");
    expect(clock.nextStep(2000250) == 16000, "four-cycle credit is reconciled at the exact following deadline");
    expect(clock.completeStep(16000), "complete reconciled batch");

    clock.start(0);
    expect(clock.nextStep(1, 1) == 0, "a fractional MCU cycle is not executed early");
    expect(clock.nextStep(63, 1) == 1 && clock.completeStep(1), "fractional nanoseconds carry into the next cycle");
    expect(clock.nextStep(125, 1) == 1 && clock.completeStep(1) && clock.completedCycles() == 2,
           "repeated short clock samples preserve sub-cycle fractions");

    clock.start(0);
    auto batch = clock.nextStep(2000000000);
    expect(batch == 160000 && clock.discardedCycles() == 28000000 && clock.backlogCycles() == 3840000,
           "long UI stalls have a bounded 250-ms debt and a bounded 10-ms helper batch");
    quint64 executed = 0; int batches = 0;
    while (batch && batches < 100) {
        executed += batch; ++batches; expect(clock.completeStep(batch), "catch-up completion");
        batch = clock.nextStep(2000000000);
    }
    expect(batches == 25 && executed == 4000000 && clock.completedCycles() == executed && clock.backlogCycles() == 0,
           "catch-up executes the bounded debt as real cycles without synthesizing skipped MCU time");

    clock.start(0);
    expect(clock.nextStep(10000000) == 160000 && clock.completeStep(40000), "a dense-IO helper can yield after a real partial batch");
    expect(clock.completedCycles() == 40000 && clock.backlogCycles() == 120000
           && clock.nextStep(10000000) == 120000 && clock.completeStep(120000) && clock.completedCycles() == 160000,
           "partial completion refunds every unexecuted cycle for the next real MCU step");
    clock.start(0);
    expect(clock.nextStep(10000000) == 160000 && clock.nextStep(2000000000) == 0 && clock.completeStep(1)
           && clock.backlogCycles() == SimulationClock::MaximumBacklogCycles,
           "partial refunds cannot exceed the bounded debt after a long busy interval");

    clock.start(1000000000);
    expect(clock.nextStep(1005000000) == 80000, "five late milliseconds are dispatched together");
    clock.stop();
    expect(!clock.active() && !clock.inFlight() && clock.backlogCycles() == 0 && clock.completedCycles() == 0
           && clock.discardedCycles() == 0 && !clock.completeStep(80000), "stop clears outstanding work, timing debt and stale completions");
    clock.start(9000000000);
    expect(clock.nextStep(9000000000) == 0 && clock.nextStep(9001000000) == 16000,
           "resume/restart uses a fresh wall-clock epoch without executing paused time");
    expect(clock.completeStep(16000), "complete resumed step");
    expect(clock.nextStep(8000000000) == 0, "a backwards clock sample cannot manufacture a time debt");
    expect(clock.nextStep(9002000000, 16000) == 16000 && clock.completeStep(16000), "a caller can constrain circuit integration to one millisecond");

    clock.start(0);
    expect(clock.nextStep(std::numeric_limits<qint64>::max()) == 160000 && clock.backlogCycles() <= SimulationClock::MaximumBacklogCycles,
           "very long elapsed times cannot overflow cycle arithmetic or bypass bounds");
    expect(!clock.completeStep(0) && !clock.completeStep(std::numeric_limits<quint64>::max()), "invalid completions are rejected");
    clock.start(0, 1000000);
    expect(clock.frequencyHz() == 1000000 && clock.nextStep(500000) == 0 && clock.nextStep(1000000) == 1000,
           "one millisecond on a 1 MHz board reserves exactly 1000 oscillator ticks");
    expect(clock.completeStep(1000), "complete low-frequency step");
    expect(clock.nextStep(1000000000) == 160000 && clock.backlogCycles() == 90000,
           "a 1 MHz board keeps the same 250-ms backlog limit");
    clock.stop();
    out << (failures ? "FAILED: " : "PASS: ") << failures << " failures, " << checks << " checks\n";
    return failures ? 1 : 0;
}
