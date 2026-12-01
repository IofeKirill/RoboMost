#include "arduino/ArduinoToolchain.h"
#include "arduino/AvrSimulator.h"
#include "arduino/CircuitSolver.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <functional>

using namespace studio::arduino;
namespace {
bool writeFile(const QString &path, const QByteArray &data) {
    QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
bool waitFor(const std::function<void(QEventLoop &, bool &)> &start, int milliseconds = 15000) {
    QEventLoop loop; QTimer deadline; bool success = false;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    deadline.start(milliseconds); start(loop, success); if (!success) loop.exec(); return success;
}
void add(CircuitDocument &document, const QString &id, const QString &type, const QJsonObject &parameters = {}) {
    CircuitComponent component; component.id = id; component.typeId = type; component.parameters = parameters;
    document.components.append(component);
}
void wire(CircuitDocument &document, const QString &from, const QString &fromPin, const QString &to, const QString &toPin) {
    CircuitWire connection; connection.id = QString::number(document.wires.size());
    connection.from = {from, fromPin}; connection.to = {to, toPin}; document.wires.append(connection);
}
}

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName("RoboMostTests"); QCoreApplication::setApplicationName("AvrIntegrationTests");
    QTextStream out(stdout), err(stderr); int failures = 0;
    auto expect = [&](bool ok, const QString &message) { if (!ok) { ++failures; err << "FAIL: " << message << '\n'; err.flush(); } };
    const QString sdk = qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");
    ArduinoToolchain tool;
    AvrSimulator simulator;
    if (sdk.isEmpty() || !simulator.available()) { out << "SKIP: set ROBOMOST_ARDUINO_SDK and provide robomost-avr-helper.\n"; return 77; }
    expect(tool.configureSdk(sdk), "configure official offline SDK");
    QTemporaryDir temporary;
    expect(temporary.isValid(), "temporary multi-file source directory");
    const QString sketch = temporary.filePath("avr_io_probe"); QDir().mkpath(sketch);
    const QByteArray header = "#pragma once\n#include <Arduino.h>\nvoid ConfigureOutputs();\n#if defined(__AVR_ATmega2560__)\n#define PROBE_LED_BIT 7\n#else\n#define PROBE_LED_BIT 5\n#endif\n";
    const QByteArray helper = "#include \"pins.h\"\nvoid ConfigureOutputs(){DDRB|=_BV(PROBE_LED_BIT);PORTB&=~_BV(PROBE_LED_BIT);\n#if defined(__AVR_ATmega2560__)\nDDRA|=_BV(0);PORTA|=_BV(0);DDRB|=_BV(0);PORTB|=_BV(0);\n#endif\n}\n";
    const QByteArray source = "#include \"pins.h\"\n#include <avr/interrupt.h>\nISR(TIMER1_COMPA_vect){PORTB^=_BV(PROBE_LED_BIT);}\nvoid setup(){Serial.begin(115200);pinMode(2,INPUT);pinMode(4,INPUT_PULLUP);ConfigureOutputs();TCCR1A=0;TCCR1B=_BV(WGM12)|_BV(CS10);OCR1A=15999;TIMSK1=_BV(OCIE1A);}\nvoid loop(){Serial.print(\"A=\");Serial.print(analogRead(A0));Serial.print(\",D=\");Serial.print(digitalRead(2));Serial.print(\",P=\");Serial.println(digitalRead(4));delay(2);}\n";
    expect(writeFile(QDir(sketch).filePath("pins.h"), header), "write register helper header");
    expect(writeFile(QDir(sketch).filePath("pins.cpp"), helper), "write register helper translation unit");
    expect(writeFile(QDir(sketch).filePath("avr_io_probe.ino"), source), "write real timer/ADC/UART firmware");
    for (const QString &board : QStringList{"uno", "nano", "mega"}) {
        QJsonObject compileResult;
        bool compileDelivered = false;
        const bool compiled = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&tool, &ArduinoToolchain::completed, &loop,
                [&](const QString &operation, bool ok, const QJsonObject &result) {
                    if (operation != "compile") return;
                    compileDelivered = true; success = ok; compileResult = result; loop.quit();
                });
            tool.compile(sketch, board, temporary.filePath("build-" + board));
        }, 180000);
        expect(compileDelivered && compiled, board + " actual compile: " + compileResult.value("error").toString());
        if (!compiled) { tool.stop(); continue; }
        QByteArray serial;
        QString runtimeError;
        QMap<QString, double> lastOutputs;
        const auto serialConnection = QObject::connect(&simulator, &AvrSimulator::serialData, &application,
            [&](const QByteArray &bytes) { serial += bytes; });
        const auto errorConnection = QObject::connect(&simulator, &AvrSimulator::failed, &application,
            [&](const QString &message) { runtimeError = message; });
        const bool started = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&simulator, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            QObject::connect(&simulator, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
            simulator.start(compileResult.value("elf").toString(), board);
        });
        expect(started && simulator.running(), board + " starts actual AVR CPU: " + runtimeError);
        if (!started) { QObject::disconnect(serialConnection); QObject::disconnect(errorConnection); continue; }

        CircuitDocument circuit; circuit.boardId = board;
        add(circuit, "board", board == "mega" ? "arduino-mega" : board == "nano" ? "arduino-nano" : "arduino-uno");
        add(circuit, "limit", "resistor", {{"resistance", 220}}); add(circuit, "light", "led");
        wire(circuit, "board", "D13", "limit", "a"); wire(circuit, "limit", "b", "light", "p"); wire(circuit, "light", "n", "board", "GND");
        CircuitSolver solver;
        bool sawHigh = false, sawLow = false, sawLit = false, sawDark = false, sawPullup = false;
        quint64 elapsedCycles = 0;
        auto step = [&](const QMap<QString, double> &inputs) {
            quint64 advanced = 0;
            const bool stepped = waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&simulator, &AvrSimulator::stepped, &loop,
                    [&](const QMap<QString, double> &outputs, quint64 cycles) {
                        success = true; lastOutputs = outputs; advanced = cycles; loop.quit();
                    });
                QObject::connect(&simulator, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                simulator.advance(4000, inputs);
            });
            if (!stepped) { expect(false, board + " CPU step: " + runtimeError); return false; }
            elapsedCycles += advanced;
            if (lastOutputs.contains("D13")) {
                sawHigh |= lastOutputs.value("D13") > 4;
                sawLow |= lastOutputs.value("D13") < 1;
            }
            sawPullup |= simulator.pullups().value("D4") > 4;
            QMap<QString, double> drives, pulls;
            for (auto it = lastOutputs.constBegin(); it != lastOutputs.constEnd(); ++it) drives.insert("board:" + it.key(), it.value());
            const auto pullups = simulator.pullups();
            for (auto it = pullups.constBegin(); it != pullups.constEnd(); ++it) pulls.insert("board:" + it.key(), it.value());
            const auto electrical = solver.solve(circuit, drives, double(advanced) / 16000000.0, pulls);
            if (!electrical.success) { expect(false, board + " real electrical solve: " + electrical.error); return false; }
            sawLit |= electrical.currents.value("light") > 0.01;
            sawDark |= electrical.currents.value("light") < 1e-7;
            return true;
        };
        for (int i = 0; i < 160 && simulator.running(); ++i) if (!step({{"A0", 2.5}, {"D2", 5.0}})) break;
        expect(sawHigh && sawLow, board + " register DDR/PORT output toggles through actual Timer1 interrupts");
        expect(sawLit && sawDark, board + " AVR pin drives actual resistor/LED network on and off");
        expect(sawPullup, board + " INPUT_PULLUP is exported separately from output driver");
        const QRegularExpression adcHigh("A=(51[0-3]),D=1,P=1");
        expect(adcHigh.match(QString::fromLatin1(serial)).hasMatch(), board + " ADC A0=2.5V, external digital HIGH and pullup HIGH: " + QString::fromLatin1(serial.left(180)));
        if (board == "mega") expect(lastOutputs.value("D22") > 4 && lastOutputs.value("D53") > 4, "Mega PA0/PB0 map to D22/D53");
        serial.clear();
        for (int i = 0; i < 100 && simulator.running(); ++i) if (!step({{"A0", 2.5}, {"D2", 0.0}, {"D4", 0.0}})) break;
        const QRegularExpression adcLow("A=(51[0-3]),D=0,P=0");
        expect(adcLow.match(QString::fromLatin1(serial)).hasMatch(), board + " external LOW reaches digital input and overrides weak pullup: " + QString::fromLatin1(serial.left(180)));
        expect(elapsedCycles >= 1000000, board + " runs real MCU cycles with delay/interrupts/UART");
        expect(runtimeError.isEmpty(), board + " no AVR runtime error: " + runtimeError);
        simulator.stop(); QObject::disconnect(serialConnection); QObject::disconnect(errorConnection);
        out << "AVR " << board << ": " << elapsedCycles << " cycles, timer=" << (sawHigh && sawLow)
            << ", circuit=" << (sawLit && sawDark) << '\n'; out.flush();
    }
    // A single monitor message must survive simavr's 64-byte UART FIFO boundary.
    // This is an actual AVR echo program: the host never mirrors the sent data.
    const QString echoSketch = temporary.filePath("serial_echo_probe");
    QDir().mkpath(echoSketch);
    expect(writeFile(QDir(echoSketch).filePath("serial_echo_probe.ino"),
        "void setup(){Serial.begin(115200);}\nvoid loop(){while(Serial.available()) Serial.write(Serial.read());}\n"),
        "write UART echo regression firmware");
    QJsonObject echoCompile;
    const bool echoCompiled = waitFor([&](QEventLoop &loop, bool &success) {
        QObject::connect(&tool, &ArduinoToolchain::completed, &loop,
            [&](const QString &operation, bool ok, const QJsonObject &result) {
                if (operation != "compile") return;
                success = ok; echoCompile = result; loop.quit();
            });
        tool.compile(echoSketch, "uno", temporary.filePath("build-serial-echo"));
    }, 180000);
    expect(echoCompiled, "compile real Uno UART echo firmware: " + echoCompile.value("error").toString());
    if (echoCompiled) {
        QByteArray received;
        QString serialError;
        const auto echoData = QObject::connect(&simulator, &AvrSimulator::serialData, &application,
            [&](const QByteArray &bytes) { received.append(bytes); });
        const auto echoError = QObject::connect(&simulator, &AvrSimulator::failed, &application,
            [&](const QString &message) { serialError = message; });
        const bool echoStarted = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&simulator, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            QObject::connect(&simulator, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
            simulator.start(echoCompile.value("elf").toString(), "uno");
        });
        expect(echoStarted, "start UART echo CPU: " + serialError);
        auto echoStep = [&] {
            return waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&simulator, &AvrSimulator::stepped, &loop,
                    [&](const QMap<QString, double> &, quint64) { success = true; loop.quit(); });
                QObject::connect(&simulator, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                simulator.advance(160000);
            });
        };
        if (echoStarted) {
            for (int i = 0; i < 3; ++i) expect(echoStep(), "initialize AVR UART");
            QByteArray payload;
            for (int i = 0; i < 256; ++i) payload.append(char('!' + i % 94));
            simulator.writeSerial(payload);
            for (int i = 0; i < 30 && received.size() < payload.size() && simulator.running(); ++i)
                if (!echoStep()) { expect(false, "drain AVR UART queue: " + serialError); break; }
            // Additional cycles catch duplicate delivery after the queue is emptied.
            for (int i = 0; i < 3 && simulator.running(); ++i) expect(echoStep(), "finish AVR UART queue");
            expect(received == payload, QString("256-byte UART message roundtrips exactly; received %1 bytes").arg(received.size()));
            expect(serialError.isEmpty(), "no UART queue error: " + serialError);
            out << "AVR serial echo: " << received.size() << "/256 bytes\n";
        }
        simulator.stop(); QObject::disconnect(echoData); QObject::disconnect(echoError);
    }

    const QString corruptHex = temporary.filePath("corrupt.hex");
    // EOF checksum must be FF. FE is intentionally invalid and must not execute.
    expect(writeFile(corruptHex, ":00000001FE\n"), "write malformed checksum HEX");
    QString hexError;
    bool unexpectedReady = false;
    const bool rejectedHex = waitFor([&](QEventLoop &loop, bool &success) {
        QObject::connect(&simulator, &AvrSimulator::ready, &loop, [&] { unexpectedReady = true; loop.quit(); });
        QObject::connect(&simulator, &AvrSimulator::failed, &loop,
            [&](const QString &message) { hexError = message; success = true; loop.quit(); });
        simulator.start(corruptHex, "uno");
    });
    expect(rejectedHex && !unexpectedReady && !simulator.running()
           && hexError.contains(QString::fromUtf8("Контрольная сумма"), Qt::CaseInsensitive),
           "malformed Intel HEX checksum reports explicit failure: " + hexError);
    simulator.stop();
    out << (failures ? "FAILED: " : "PASS: ") << failures << " failures\n";
    return failures ? 1 : 0;
}
