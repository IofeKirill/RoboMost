#include <cmath>
#include "arduino/ArduinoToolchain.h"
#include "arduino/AvrSimulator.h"
#include "arduino/AvrCircuitInputs.h"
#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <functional>
using namespace studio::arduino;
namespace {
bool waitFor(const std::function<void(QEventLoop &, bool &)> &start, int milliseconds = 30000) {
    QEventLoop loop; QTimer deadline; bool ok = false;
    deadline.setSingleShot(true); QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    deadline.start(milliseconds); start(loop, ok); if (!ok) loop.exec(); return ok;
}
void add(CircuitDocument &d, const QString &id, const QString &type, const QJsonObject &parameters = {}) {
    CircuitComponent c; c.id = id; c.typeId = type; c.parameters = parameters;
    c.position = {double(d.components.size()) * 1000, 1000}; d.components.append(c);
}
void wire(CircuitDocument &d, const QString &a, const QString &ap, const QString &b, const QString &bp) {
    CircuitWire w; w.id = QString::number(d.wires.size()); w.from = {a, ap}; w.to = {b, bp}; d.wires.append(w);
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("RoboMostTests"); QCoreApplication::setApplicationName("AvrIrRemote");
    QTextStream out(stdout), err(stderr); int checks = 0, failures = 0;
    const auto expect = [&](bool ok, const QString &message) {
        ++checks; if (!ok) { ++failures; err << "FAIL: " << message << '\n'; err.flush(); }
    };
    ArduinoToolchain tool; AvrSimulator sim;
    const auto sdk = qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");
    if (sdk.isEmpty() || !sim.available()) { out << "SKIP: official Arduino SDK/current AVR helper required\n"; return 77; }
    if (!tool.configureSdk(sdk)) { err << "FAIL: official SDK configuration\n"; return 1; }
    QTemporaryDir temporary;
    const auto sketch = temporary.filePath("ir_remote_probe"); QDir().mkpath(sketch);
    QFile source(QDir(sketch).filePath("ir_remote_probe.ino"));
    expect(source.open(QIODevice::WriteOnly), "create real IRremote firmware");
    source.write(R"INO(#define DECODE_NEC
#include <IRremote.hpp>
void setup() {
    Serial.begin(115200);
    IrReceiver.begin(2, DISABLE_LED_FEEDBACK);
}
void loop() {
    if (IrReceiver.decode()) {
        Serial.print("IR="); Serial.print(IrReceiver.decodedIRData.address);
        Serial.print(','); Serial.print(IrReceiver.decodedIRData.command);
        Serial.print(','); Serial.print(IrReceiver.decodedIRData.numberOfBits);
        Serial.print(','); Serial.println((IrReceiver.decodedIRData.flags & IRDATA_FLAGS_IS_REPEAT) ? 1 : 0);
        IrReceiver.resume();
    }
}
)INO"); source.close();
    QJsonObject build;
    const bool compiled = waitFor([&](QEventLoop &loop, bool &ok) {
        QObject::connect(&tool, &ArduinoToolchain::completed, &loop,
            [&](const QString &operation, bool success, const QJsonObject &result) {
                if (operation == "compile") { build = result; ok = success; loop.quit(); }
            });
        tool.compile(sketch, "uno", temporary.filePath("build"));
    }, 120000);
    expect(compiled, "compile actual bundled IRremote decoder: " + build.value("error").toString());
    if (!compiled) { tool.stop(); return 1; }
    CircuitDocument document; document.physicalContactsEnabled = false;
    add(document, "board", "arduino-uno"); add(document, "receiver", "ir-receiver");
    add(document, "remote", "ir-remote", {{"address", 0x2a}, {"command", 0x45}});
    wire(document, "board", "5V", "receiver", "VCC");
    wire(document, "board", "GND", "receiver", "GND");
    wire(document, "board", "D2", "receiver", "OUT");
    CircuitSolver solver; auto last = solver.solve(document);
    expect(last.success, "actual receiver powered and wired to Uno D2");
    quint64 elapsed = 0, ioEvents = 0;
    QByteArray serial; QString electricalError, runtimeError;
    bool firstDown = false, firstUp = false, secondDown = false, secondUp = false, heldDown = false, heldUp = false;
    const auto evaluate = [&](const QMap<QString, double> &outputs, const QMap<QString, double> &pullups, quint64 cycles) {
        elapsed += cycles; const double time = double(elapsed) / 16000000.0;
        auto &parameters = document.component("remote")->parameters;
        if (!firstDown && time >= .037) { firstDown = true; parameters["transmitting"] = true; }
        if (!firstUp && time >= .087) { firstUp = true; parameters["transmitting"] = false; parameters["command"] = 0x19; }
        if (!secondDown && time >= .167) { secondDown = true; parameters["transmitting"] = true; }
        if (!secondUp && time >= .217) { secondUp = true; parameters["transmitting"] = false; }
        if (!heldDown && time >= .337) {
            heldDown = true; parameters["transmitting"] = true; parameters["address"] = 0x35; parameters["command"] = 0x16;
        }
        if (!heldUp && time >= .562) { heldUp = true; parameters["transmitting"] = false; }
        QMap<QString, double> drives, pulls;
        for (auto it = outputs.cbegin(); it != outputs.cend(); ++it) drives["board:" + it.key()] = it.value();
        for (auto it = pullups.cbegin(); it != pullups.cend(); ++it) pulls["board:" + it.key()] = it.value();
        last = cycles ? solver.solve(document, drives, double(cycles) / 16000000.0, pulls) : solver.settle(document, drives, pulls);
        if (!last.success) electricalError = last.error;
        QJsonObject inputs;
        for (const auto &pin : ComponentCatalog::find("arduino-uno")->pins)
            if (pin.id.startsWith('D') || pin.id.startsWith('A')) inputs[pin.id] = last.voltages.value("board:" + pin.id);
        return inputs;
    };
    const bool adaptive=qEnvironmentVariableIsSet("ROBOMOST_TEST_ADAPTIVE_IO");
    auto quantum=[&](){return adaptive?int(std::min(160000.,std::ceil(last.nextInputSeconds*16000000.))):320;};
    sim.setIoQuantum(quantum()); // Actual MCU/receiver feedback every 20us between GPIO changes.
    sim.setIoHandler([&](const QJsonObject &request) {
        ++ioEvents; QMap<QString, double> outputs, pulls;
        const auto outputJson = request.value("outputs").toObject(), pullupJson = request.value("pullups").toObject();
        for (auto it = outputJson.begin(); it != outputJson.end(); ++it) outputs[it.key()] = it.value().toDouble();
        for (auto it = pullupJson.begin(); it != pullupJson.end(); ++it) pulls[it.key()] = it.value().toDouble();
        return QJsonObject{{"inputs", evaluate(outputs, pulls, quint64(request.value("cycles").toDouble()))},{"ioQuantumCycles",quantum()}};
    });
    QObject::connect(&sim, &AvrSimulator::serialData, &app, [&](const QByteArray &data) { serial += data; });
    QObject::connect(&sim, &AvrSimulator::failed, &app, [&](const QString &message) { runtimeError = message; });
    const bool started = waitFor([&](QEventLoop &loop, bool &ok) {
        QObject::connect(&sim, &AvrSimulator::ready, &loop, [&] { ok = true; loop.quit(); });
        QObject::connect(&sim, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
        sim.start(build.value("elf").toString(), "uno");
    });
    expect(started, "start real AVR receiver firmware: " + runtimeError);
    for (int step = 0; started && step < 85 && sim.running() && electricalError.isEmpty(); ++step) {
        const bool stepped = waitFor([&](QEventLoop &loop, bool &ok) {
            QObject::connect(&sim, &AvrSimulator::stepped, &loop, [&](const QMap<QString, double> &outputs, quint64 tail) {
                if (tail) evaluate(outputs, sim.pullups(), tail); ok = true; loop.quit();
            });
            QObject::connect(&sim, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
            sim.setIoQuantum(quantum());
            // Match CircuitWorkspace::tick. The trailing part of a batch may
            // contain a new input event even when there is no GPIO callback.
            sim.advance(160000, avrCircuitInputs(document, *document.component("board"), last.voltages));
        });
        expect(stepped, "advance actual AVR through optical frame: " + runtimeError); if (!stepped) break;
    }
    sim.stop();
    expect(electricalError.isEmpty(), "electrical receiver network remains valid: " + electricalError);
    expect(runtimeError.isEmpty(), "MCU bridge has no runtime failure: " + runtimeError);
    expect(elapsed >= 13600000 && (adaptive?(ioEvents>50&&ioEvents<1500):ioEvents>1000), "complete 850ms scenario executes with real periodic receiver feedback");
    QJsonArray messages, payloads;
    const QRegularExpression pattern(QStringLiteral("IR=(\\d+),(\\d+),(\\d+),([01])\\r?\\n"));
    auto matches = pattern.globalMatch(QString::fromLatin1(serial));
    while (matches.hasNext()) {
        const auto match = matches.next();
        const QJsonArray payload{match.captured(1).toInt(), match.captured(2).toInt(), match.captured(3).toInt()};
        payloads.append(payload);
        auto message = payload; message.append(match.captured(4).toInt()); messages.append(message);
    }
    const QJsonArray expected{QJsonArray{42, 69, 32}, QJsonArray{42, 25, 32}, QJsonArray{53, 22, 32}, QJsonArray{53, 22, 0}, QJsonArray{53, 22, 0}};
    // IRremote also marks closely spaced *full* frames as NEC2 repeats solely
    // from their preceding gap, even if their payload changed. numberOfBits
    // distinguishes complete commands from NEC's short zero-data repeat code.
    expect(payloads == expected, "real IRremote decodes both short clicks, held command and exactly two short repeats: " + QString::fromLatin1(serial));
    expect(messages.size() == 5 && messages[3].toArray()[3].toInt() == 1 && messages[4].toArray()[3].toInt() == 1,
           "the two genuine short repeat codes are flagged as repeats by the actual library");
    expect(last.voltages.value("receiver:OUT") > 4.9 && last.states.value("receiver:failed") == 0 && last.states.value("board:failed") == 0,
           "released receiver remains idle and the correctly powered receiver/board survive");
    const auto proof = qEnvironmentVariable("ROBOMOST_IR_REPORT");
    if (!proof.isEmpty()) {
        QFile file(proof); expect(file.open(QIODevice::WriteOnly), "write real IRremote integration proof");
        file.write(QJsonDocument(QJsonObject{{"checks", checks}, {"failures", failures}, {"messages", messages}, {"messageColumns", QJsonArray{"address", "command", "numberOfBits", "isRepeat"}},
            {"cycles", double(elapsed)}, {"ioEvents", double(ioEvents)}, {"inputQuantumCycles", 320},
            {"firmwareLibrary", "bundled Arduino-IRremote"}, {"hostSourceRecognition", false}}).toJson(QJsonDocument::Indented));
    }
    out << (failures ? "FAIL" : "PASS") << " avr_ir_remote_tests " << checks << " checks; " << messages.size() << " real decoded frames\n";
    return failures ? 1 : 0;
}
