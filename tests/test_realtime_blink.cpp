#include "arduino/ArduinoToolchain.h"
#include "arduino/AvrSimulator.h"
#include "arduino/CircuitSolver.h"
#include "arduino/SimulationClock.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <functional>

using namespace studio::arduino;
namespace {
bool writeFile(const QString &path, const QByteArray &bytes) {
    QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
void add(CircuitDocument &document, const QString &id, const QString &type, const QJsonObject &parameters = {}) {
    CircuitComponent component; component.id = id; component.typeId = type; component.parameters = parameters;
    document.components.append(component);
}
void wire(CircuitDocument &document, const QString &a, const QString &ap, const QString &b, const QString &bp) {
    CircuitWire connection; connection.id = QString::number(document.wires.size());
    connection.from = {a, ap}; connection.to = {b, bp}; document.wires.append(connection);
}
CircuitDocument ledCircuit() {
    CircuitDocument circuit; circuit.boardId = "uno"; circuit.physicalContactsEnabled = false;
    add(circuit, "board", "arduino-uno"); add(circuit, "breadboard", "breadboard-mini");
    add(circuit, "resistor", "resistor", {{"resistance", 220}}); add(circuit, "led", "led");
    wire(circuit, "board", "D13", "breadboard", "A1");
    wire(circuit, "breadboard", "E1", "resistor", "a");
    wire(circuit, "resistor", "b", "breadboard", "A2");
    wire(circuit, "breadboard", "E2", "led", "p");
    wire(circuit, "led", "n", "breadboard", "A3");
    wire(circuit, "breadboard", "E3", "board", "GND");
    return circuit;
}
struct Edge { bool on; qint64 wallNanoseconds; quint64 modelCycles; };
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("RoboMostTests"); QCoreApplication::setApplicationName("RealtimeBlinkTests");
    QTextStream out(stdout), err(stderr); int failures = 0;
    auto expect = [&](bool ok, const QString &message) { if (!ok) { ++failures; err << "FAIL: " << message << '\n'; err.flush(); } };
    const auto sdk = qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");
    ArduinoToolchain compiler; AvrSimulator availableProbe;
    if (sdk.isEmpty() || !availableProbe.available()) { out << "SKIP: provide offline Arduino SDK and AVR helper.\n"; return 77; }
    expect(compiler.sdkRoot() == QDir(sdk).absolutePath(), "load real Arduino SDK: " + compiler.errorString());
    QTemporaryDir temporary; expect(temporary.isValid(), "temporary real Blink workspace");
    const auto sketch = temporary.filePath("realtime_blink"); QDir().mkpath(sketch);
    expect(writeFile(QDir(sketch).filePath("realtime_blink.ino"),
        "void setup(){pinMode(13,OUTPUT);}\n"
        "void loop(){digitalWrite(13,HIGH);delay(200);digitalWrite(13,LOW);delay(200);}\n"), "write actual delay200 firmware");
    QJsonObject firmware;
    {
        QEventLoop loop; QTimer timeout; timeout.setSingleShot(true);
        QObject::connect(&compiler, &ArduinoToolchain::completed, &loop, [&](const QString &operation, bool ok, const QJsonObject &result) {
            if (operation != "compile") return; firmware = result;
            expect(ok, "compile delay200 firmware: " + result.value("error").toString()); loop.quit();
        });
        QObject::connect(&timeout, &QTimer::timeout, &loop, [&] { compiler.stop(); loop.quit(); });
        timeout.start(180000); compiler.compile(sketch, "uno", temporary.filePath("build")); loop.exec();
    }
    if (firmware.value("elf").toString().isEmpty()) { err << "No compiled firmware.\n"; return 1; }

    QJsonArray cases;
    for (unsigned hostLoadMicroseconds : {0U, 2000U}) {
        CircuitDocument circuit = ledCircuit(); CircuitSolver solver;
        CircuitResult latest = solver.solve(circuit, {}, 0);
        expect(latest.success, "initial real breadboard/resistor/LED solve: " + latest.error);
        AvrSimulator avr; SimulationClock clock; QElapsedTimer wall;
        QEventLoop loop; QTimer wakeup, deadline;
        wakeup.setTimerType(Qt::PreciseTimer); wakeup.setInterval(1); deadline.setSingleShot(true);
        QList<Edge> edges; bool sawOn = false, lastOn = false; QString failure;
        quint64 processedCycles = 0, steps = 0, largestBatch = 0;
        qint64 ioSolveNanoseconds = 0, tailSolveNanoseconds = 0, roundtripNanoseconds = 0;
        qint64 maxRoundtripNanoseconds = 0, dispatchedAt = 0;
        QMap<QString, double> drives, pulls;
        const auto observe = [&] {
            if (!latest.success) { failure = latest.error; loop.quit(); return; }
            const bool on = latest.currents.value("led") > 0.005;
            if (!sawOn && on) { sawOn = true; lastOn = true; edges.append({true, wall.nsecsElapsed(), processedCycles}); }
            else if (sawOn && on != lastOn) { lastOn = on; edges.append({on, wall.nsecsElapsed(), processedCycles}); }
        };
        const auto inputVoltages = [&] {
            QMap<QString, double> result;
            for (auto voltage = latest.voltages.begin(); voltage != latest.voltages.end(); ++voltage)
                if (voltage.key().startsWith("board:")) result.insert(voltage.key().mid(6), voltage.value());
            return result;
        };
        avr.setIoHandler([&](const QJsonObject &request) {
            drives.clear(); pulls.clear();
            const auto outputs = request.value("outputs").toObject(), pullups = request.value("pullups").toObject();
            for (auto pin = outputs.begin(); pin != outputs.end(); ++pin) drives.insert("board:" + pin.key(), pin.value().toDouble());
            for (auto pin = pullups.begin(); pin != pullups.end(); ++pin) pulls.insert("board:" + pin.key(), pin.value().toDouble());
            const auto cycles = quint64(request.value("cycles").toDouble()); processedCycles += cycles;
            QElapsedTimer cost; cost.start();
            latest = cycles ? solver.solve(circuit, drives, double(cycles) / SimulationClock::Frequency, pulls) : solver.settle(circuit, drives, pulls);
            ioSolveNanoseconds += cost.nsecsElapsed();
            observe();
            QJsonObject inputs; const auto values = inputVoltages();
            for (auto pin = values.begin(); pin != values.end(); ++pin) inputs.insert(pin.key(), pin.value());
            return QJsonObject{{"inputs", inputs}};
        });
        std::function<void()> pump = [&] {
            if (!clock.active() || !avr.running() || avr.busy()) return;
            const auto cycles = clock.nextStep(wall.nsecsElapsed());
            if (!cycles) return;
            largestBatch = qMax(largestBatch, cycles);
            dispatchedAt = wall.nsecsElapsed();
            avr.advance(cycles, inputVoltages(), true);
        };
        QObject::connect(&wakeup, &QTimer::timeout, &loop, [&] { pump(); });
        QObject::connect(&deadline, &QTimer::timeout, &loop, [&] { failure = "realtime integration timeout"; loop.quit(); });
        QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &message) { failure = message; loop.quit(); });
        QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] {
            wall.start(); clock.start(wall.nsecsElapsed()); wakeup.start(); pump();
        });
        QObject::connect(&avr, &AvrSimulator::stepped, &loop, [&](const QMap<QString, double> &outputs, quint64 tail) {
            ++steps;
            const auto roundtrip = wall.nsecsElapsed() - dispatchedAt;
            roundtripNanoseconds += roundtrip; maxRoundtripNanoseconds = qMax(maxRoundtripNanoseconds, roundtrip);
            if (!clock.completeStep(avr.lastStepTotalCycles())) { failure = "invalid complete-step accounting"; loop.quit(); return; }
            if (tail) {
                processedCycles += tail; drives.clear(); pulls.clear();
                for (auto pin = outputs.begin(); pin != outputs.end(); ++pin) drives.insert("board:" + pin.key(), pin.value());
                const auto pullups = avr.pullups();
                for (auto pin = pullups.begin(); pin != pullups.end(); ++pin) pulls.insert("board:" + pin.key(), pin.value());
                QElapsedTimer cost; cost.start();
                latest = solver.solve(circuit, drives, double(tail) / SimulationClock::Frequency, pulls);
                tailSolveNanoseconds += cost.nsecsElapsed(); observe();
            }
            // Explicit, bounded host-load case reproduces per-step scheduling/
            // processing overhead. Every virtual cycle still runs in the AVR.
            if (hostLoadMicroseconds) QThread::usleep(hostLoadMicroseconds);
            if (edges.size() >= 11 || !failure.isEmpty()) { wakeup.stop(); loop.quit(); return; }
            QTimer::singleShot(0, &loop, [&] { pump(); });
        });
        deadline.start(15000); avr.start(firmware.value("elf").toString(), "uno"); loop.exec();
        wakeup.stop(); deadline.stop();
        const double wallSeconds = wall.isValid() ? wall.nsecsElapsed() / 1000000000.0 : 0;
        const auto executed = clock.completedCycles(), discarded = clock.discardedCycles();
        avr.stop(); clock.stop(); avr.setIoHandler({});
        expect(failure.isEmpty(), "realtime AVR run: " + failure);
        expect(edges.size() >= 11, "observe ten actual LED on/off intervals");
        expect(executed == processedCycles, "scheduler completion equals all circuit IO deltas plus tails");
        expect(discarded == 0, "baseline and bounded host load do not need to discard catch-up debt");
        QJsonArray intervals, virtualIntervals; QList<double> sorted;
        double maxWallError = 0;
        for (int i = 1; i < edges.size(); ++i) {
            const double elapsedMs = double(edges[i].wallNanoseconds - edges[i-1].wallNanoseconds) / 1000000.0;
            const double modelMs = double(edges[i].modelCycles - edges[i-1].modelCycles) * 1000.0 / SimulationClock::Frequency;
            intervals.append(elapsedMs); virtualIntervals.append(modelMs); sorted.append(elapsedMs);
            maxWallError = qMax(maxWallError, std::abs(elapsedMs - 200.0));
            expect(std::abs(modelMs - 200.0) < 2.0, "delay200 remains a genuine 200-ms MCU/circuit interval");
            expect(std::abs(elapsedMs - 200.0) <= 40.0, QString("actual LED interval %1 ms stays within 200 +/- 40 ms (host load %2 us)").arg(elapsedMs).arg(hostLoadMicroseconds));
        }
        std::sort(sorted.begin(), sorted.end());
        const double median = sorted.isEmpty() ? 0 : sorted[sorted.size()/2];
        expect(std::abs(double(executed) / SimulationClock::Frequency - wallSeconds) < 0.080, "model time stays within 80 ms of monotonic wall time");
        cases.append(QJsonObject{{"hostLoadMicrosecondsPerStep", int(hostLoadMicroseconds)}, {"steps", double(steps)},
            {"largestBatchCycles", double(largestBatch)}, {"wallIntervalsMs", intervals}, {"virtualIntervalsMs", virtualIntervals},
            {"medianWallIntervalMs", median}, {"maxWallIntervalErrorMs", maxWallError}, {"wallSeconds", wallSeconds},
            {"executedCycles", double(executed)}, {"modelSeconds", double(executed) / SimulationClock::Frequency},
            {"discardedCycles", double(discarded)}, {"runtimeError", failure},
            {"ioSolveMilliseconds", double(ioSolveNanoseconds)/1000000.0}, {"tailSolveMilliseconds", double(tailSolveNanoseconds)/1000000.0},
            {"helperRoundtripMilliseconds", double(roundtripNanoseconds)/1000000.0}, {"maximumHelperRoundtripMilliseconds", double(maxRoundtripNanoseconds)/1000000.0}});
        out << "Blink host load " << hostLoadMicroseconds << " us: median=" << median << " ms, max error=" << maxWallError
            << " ms, largest batch=" << largestBatch << ", wall/model=" << wallSeconds << '/' << double(executed)/SimulationClock::Frequency << " s\n"; out.flush();
    }
    const QJsonObject report{{"status", failures ? "failed" : "passed"}, {"failures", failures},
        {"firmwareDelayMilliseconds", 200}, {"wallIntervalToleranceMilliseconds", 40}, {"cases", cases},
        {"scope", "Actual compiled Uno firmware plus real breadboard/220ohm/LED circuit, monotonic scheduling and live helper IPC. Extra host load is explicit. Full GUI and Windows runtime are separate checks."},
        {"nativeWindowsExecution", false}, {"physicalBoardExecution", false}};
    const auto reportPath = qEnvironmentVariable("ROBOMOST_REALTIME_PROOF");
    if (!reportPath.isEmpty()) expect(writeFile(reportPath, QJsonDocument(report).toJson()), "save requested realtime proof");
    out << (failures ? "FAILED: " : "PASS: ") << failures << " failures\n";
    return failures ? 1 : 0;
}
