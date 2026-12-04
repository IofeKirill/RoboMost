#include "arduino/ArduinoToolchain.h"
#include "arduino/AvrSimulator.h"
#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <cmath>
#include <functional>

using namespace studio::arduino;
namespace {
bool await(const std::function<void(QEventLoop &, bool &)> &start, int timeoutMs = 15000)
{
    QEventLoop loop;
    QTimer deadline;
    bool success = false;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    deadline.start(timeoutMs);
    start(loop, success);
    if (!success) loop.exec();
    return success;
}
void add(CircuitDocument &d, const QString &id, const QString &type, const QJsonObject &parameters = {})
{
    CircuitComponent c;
    c.id = id; c.typeId = type; c.parameters = parameters;
    c.position = {double(d.components.size()) * 1000, 1000};
    d.components.append(c);
}
void wire(CircuitDocument &d, const QString &a, const QString &ap, const QString &b, const QString &bp)
{
    CircuitWire w;
    w.id = QString::number(d.wires.size()); w.from = {a, ap}; w.to = {b, bp};
    d.wires.append(w);
}
QMap<QString, double> boardValues(const QJsonObject &pins)
{
    QMap<QString, double> result;
    for (auto it = pins.begin(); it != pins.end(); ++it)
        if (it.value().isDouble()) result["board:" + it.key()] = it.value().toDouble();
    return result;
}
QMap<QString, double> boardValues(const QMap<QString, double> &pins)
{
    QMap<QString, double> result;
    for (auto it = pins.begin(); it != pins.end(); ++it) result["board:" + it.key()] = it.value();
    return result;
}
CircuitDocument circuit(const QString &driver)
{
    CircuitDocument d;
    d.boardId = "uno"; d.physicalContactsEnabled = false;
    const bool unipolar = driver == "stepper-driver-uln2003";
    add(d, "board", "arduino-uno");
    add(d, "power", "voltage-source", {{"voltage", unipolar ? 5.0 : 12.0}});
    add(d, "driver", driver);
    add(d, "motor", unipolar ? "stepper-28byj48" : "stepper-nema17");
    wire(d, "board", "GND", "power", "n");
    wire(d, "board", "GND", "driver", "GND");
    if (unipolar) {
        wire(d, "power", "p", "driver", "VCC");
        wire(d, "driver", "COM", "motor", "COM");
        for (int n = 0; n < 4; ++n) {
            wire(d, "board", QStringLiteral("D%1").arg(8 + n), "driver", QStringLiteral("IN%1").arg(1 + n));
            wire(d, "driver", QStringLiteral("OUT%1").arg(1 + n), "motor", QString(QChar('A' + n)));
        }
    } else {
        const bool a4988 = driver == "stepper-driver-a4988";
        const bool s2210 = driver == "stepper-driver-s2210";
        wire(d, "power", "p", "driver", s2210 ? "VM" : "VMOT");
        wire(d, "power", "n", "driver", "GND_M");
        if (a4988 || s2210) wire(d, "board", "5V", "driver", a4988 ? "VDD" : "VIO");
        wire(d, "board", "D2", "driver", "STEP");
        wire(d, "board", "D3", "driver", "DIR");
        wire(d, "board", "GND", "driver", "EN");
        if (!s2210) {
            wire(d, "board", "5V", "driver", "RESET");
            wire(d, "board", "5V", "driver", "SLEEP");
        }
        const QStringList motorPins{"A1", "A2", "B1", "B2"};
        const QStringList outputPins = a4988 ? QStringList{"1A", "1B", "2A", "2B"} : motorPins;
        for (int n = 0; n < motorPins.size(); ++n) wire(d, "driver", outputPins[n], "motor", motorPins[n]);
    }
    return d;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("AvrStepperTests");
    QTextStream out(stdout), err(stderr);
    int failures = 0;
    const auto expect = [&](bool condition, const QString &message) {
        if (!condition) { ++failures; err << "FAIL: " << message << '\n'; err.flush(); }
    };
    ArduinoToolchain tool;
    AvrSimulator simulator;
    const auto sdk = qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");
    if (sdk.isEmpty() || !simulator.available()) {
        out << "SKIP: official Arduino SDK/current AVR helper required.\n";
        return 77;
    }
    // The constructor selects ROBOMOST_ARDUINO_SDK and starts preparation of
    // bundled files asynchronously. Re-selecting it while busy would reject a
    // perfectly valid bundle before any firmware could be compiled.
    if (tool.sdkRoot() != QDir(sdk).absolutePath() && !tool.configureSdk(sdk)) {
        err << "FAIL: configure official SDK: " << tool.errorString() << '\n'; return 1;
    }
    if (tool.initializing()) {
        const bool prepared = await([&](QEventLoop &loop, bool &success) {
            QObject::connect(&tool, &ArduinoToolchain::sdkReady, &loop,
                [&](bool ok) { success = ok; loop.quit(); });
        }, 60000);
        if (!prepared) { err << "FAIL: prepare official SDK: " << tool.errorString() << '\n'; return 1; }
    }
    if (!tool.available()) { err << "FAIL: SDK unavailable: " << tool.errorString() << '\n'; return 1; }
    QTemporaryDir temporary;
    if (!temporary.isValid()) { err << "FAIL: create temporary firmware directory\n"; return 1; }
    // These sketches run on a real AVR CPU. Serial handshakes hold each
    // checkpoint until the host has read the electrically solved rotor pose.
    // The host never infers motion by recognizing functions in the source.
    const QByteArray fourWire = R"INO(#include <Stepper.h>
Stepper motor(2048, 8, 10, 9, 11);
void checkpoint(const char* label) {
  Serial.println(label);
  while (!Serial.available()) delay(1);
  while (Serial.available()) Serial.read();
}
void setup() {
  Serial.begin(115200);
  motor.setSpeed(15);
  motor.step(1);
  checkpoint("READY");
  motor.step(16); checkpoint("FORWARD");
  motor.step(-16); checkpoint("REVERSE");
  motor.step(16); Serial.println("OFF");
}
void loop() { delay(100); }
)INO";
    const QByteArray stepDir = R"INO(#include <AccelStepper.h>
AccelStepper motor(AccelStepper::DRIVER, 2, 3);
void checkpoint(const char* label) {
  Serial.println(label);
  while (!Serial.available()) delay(1);
  while (Serial.available()) Serial.read();
}
void setup() {
  Serial.begin(115200);
  motor.setMaxSpeed(600);
  motor.setAcceleration(20000);
  checkpoint("READY");
  motor.runToNewPosition(16); checkpoint("FORWARD");
  motor.runToNewPosition(0); checkpoint("REVERSE");
  motor.runToNewPosition(16); Serial.println("OFF");
}
void loop() { delay(100); }
)INO";
    QMap<QString, QString> firmware;
    for (const QString &kind : QStringList{"fourwire", "stepdir"}) {
        const QString sketch = temporary.filePath(kind);
        QDir().mkpath(sketch);
        QFile source(QDir(sketch).filePath(kind + ".ino"));
        if (!source.open(QIODevice::WriteOnly)) { expect(false, "write " + kind + " sketch"); continue; }
        source.write(kind == "fourwire" ? fourWire : stepDir); source.close();
        QJsonObject compilation;
        const bool compiled = await([&](QEventLoop &loop, bool &success) {
            QObject::connect(&tool, &ArduinoToolchain::completed, &loop,
                [&](const QString &operation, bool ok, const QJsonObject &result) {
                    if (operation == "compile") { compilation = result; success = ok; loop.quit(); }
                });
            tool.compile(sketch, "uno", temporary.filePath("build-" + kind));
        }, 180000);
        expect(compiled, "compile actual Uno " + kind + " library firmware: " + compilation.value("error").toString());
        if (compiled) firmware[kind] = compilation.value("elf").toString(); else tool.stop();
    }
    for (const QString &driver : QStringList{"stepper-driver-uln2003", "stepper-driver-a4988", "stepper-driver-drv8825", "stepper-driver-s2210"}) {
        const bool unipolar = driver == "stepper-driver-uln2003";
        const QString image = firmware.value(unipolar ? "fourwire" : "stepdir");
        if (image.isEmpty()) continue;
        auto document = circuit(driver);
        CircuitSolver solver;
        CircuitResult electrical = solver.solve(document);
        expect(electrical.success, driver + " initial powered network solves: " + electrical.error);
        QByteArray serial;
        QString error;
        quint64 ioEvents = 0, totalCycles = 0;
        QMap<QString, double> drives, pulls;
        const auto inputs = [&] {
            QJsonObject result;
            for (const auto &pin : ComponentCatalog::find("arduino-uno")->pins)
                if (pin.id.startsWith('D') || pin.id.startsWith('A')) result[pin.id] = electrical.voltages.value("board:" + pin.id);
            return result;
        };
        const auto evaluate = [&](quint64 cycles) {
            totalCycles += cycles;
            electrical = solver.solve(document, drives, double(cycles) / 16000000.0, pulls);
            if (!electrical.success) error = electrical.error;
        };
        simulator.setIoQuantum(0);
        simulator.setIoHandler([&](const QJsonObject &request) {
            ++ioEvents;
            drives = boardValues(request.value("outputs").toObject());
            pulls = boardValues(request.value("pullups").toObject());
            evaluate(quint64(request.value("cycles").toDouble()));
            return QJsonObject{{"inputs", inputs()}};
        });
        const auto serialConnection = QObject::connect(&simulator, &AvrSimulator::serialData, &app,
            [&](const QByteArray &bytes) { serial += bytes; });
        const auto errorConnection = QObject::connect(&simulator, &AvrSimulator::failed, &app,
            [&](const QString &message) { error = message; });
        const bool started = await([&](QEventLoop &loop, bool &success) {
            QObject::connect(&simulator, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            QObject::connect(&simulator, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
            simulator.start(image, "uno");
        });
        expect(started, driver + " starts actual AVR: " + error);
        QList<double> positions;
        double inputMicrosteps = 1.0;
        const QStringList labels{"READY", "FORWARD", "REVERSE", "OFF"};
        for (int checkpoint = 0; started && checkpoint < labels.size() && error.isEmpty(); ++checkpoint) {
            const QByteArray marker = labels[checkpoint].toLatin1() + "\r\n";
            for (int frame = 0; frame < 300 && !serial.contains(marker) && simulator.running() && error.isEmpty(); ++frame) {
                const bool stepped = await([&](QEventLoop &loop, bool &success) {
                    QObject::connect(&simulator, &AvrSimulator::stepped, &loop,
                        [&](const QMap<QString, double> &outputs, quint64 tail) {
                            if (tail) { drives = boardValues(outputs); pulls = boardValues(simulator.pullups()); evaluate(tail); }
                            success = electrical.success; loop.quit();
                        });
                    QObject::connect(&simulator, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                    simulator.advance(16000);
                }, 30000);
                if (!stepped) { expect(false, driver + " advances real AVR: " + error); break; }
            }
            if (!serial.contains(marker)) { expect(false, driver + " reaches " + labels[checkpoint] + ": " + QString::fromLatin1(serial)); break; }
            expect(electrical.states.contains("motor/stepCount"), driver + " publishes solved rotor step count");
            positions.append(electrical.states.value("motor/stepCount"));
            if (checkpoint == 0 && !unipolar)
                inputMicrosteps = electrical.states.value("driver/microsteps", 1.0);
            if (checkpoint == 2) {
                document.component("power")->parameters["voltage"] = 0.0;
                electrical = solver.settle(document, drives, pulls);
                expect(electrical.success, driver + " disconnected motor supply settles: " + electrical.error);
            }
            if (checkpoint < 3) simulator.writeSerial("x");
        }
        simulator.stop(); simulator.setIoHandler({});
        QObject::disconnect(serialConnection); QObject::disconnect(errorConnection);
        expect(error.isEmpty(), driver + " has no runtime/electrical error: " + error);
        expect(ioEvents >= 40, driver + " actual library GPIO transitions reach the network");
        if (positions.size() == 4) {
            const double delta = positions[1] - positions[0];
            // Winding conventions set the sign. The physical amount and inverse
            // displacement are checked without choosing a cosmetic direction.
            expect(inputMicrosteps >= 1.0 && inputMicrosteps <= 64.0, driver + " reports its configured input microstep divisor");
            const double expectedSteps = 16.0 / inputMicrosteps;
            expect(std::abs(std::abs(delta) - expectedSteps) < 0.51 / inputMicrosteps, driver + " sixteen actual STEP pulses move the connected rotor by the configured full/microsteps");
            expect(std::abs(positions[2] - positions[0]) < 0.51 / inputMicrosteps, driver + " reverse steps return to the initial rotor position");
            expect(std::abs(positions[3] - positions[2]) < 0.001, driver + " GPIO pulses cannot move a motor with disconnected supply");
        }
        out << "AVR stepper " << driver << ": cycles=" << totalCycles << ",GPIO=" << ioEvents << ",positions=";
        for (double position : positions) out << position << ',';
        out << "serial=" << QString::fromLatin1(serial).trimmed() << '\n'; out.flush();
    }
    out << (failures ? "FAILED: " : "PASS: ") << failures << " failures\n";
    return failures ? 1 : 0;
}
