#include "arduino/ArduinoToolchain.h"
#include "arduino/AvrSimulator.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <functional>

using namespace studio::arduino;
namespace {
bool writeFile(const QString &path, const QByteArray &bytes) {
    QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
bool waitFor(const std::function<void(QEventLoop &, bool &)> &start, int timeout = 15000) {
    QEventLoop loop; QTimer deadline; bool success = false;
    deadline.setSingleShot(true); QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    deadline.start(timeout); start(loop, success); if (!success) loop.exec(); return success;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("RoboMostTests"); QCoreApplication::setApplicationName("AvrI2cBridgeTests");
    QTextStream out(stdout), err(stderr); int failures = 0;
    auto expect = [&](bool ok, const QString &message) { if (!ok) { ++failures; err << "FAIL: " << message << '\n'; err.flush(); } };
    const auto sdk = qEnvironmentVariable("ROBOMOST_ARDUINO_SDK");
    ArduinoToolchain tool; AvrSimulator avr;
    if (sdk.isEmpty() || !avr.available()) { out << "SKIP: offline Arduino SDK and native AVR helper are required.\n"; return 77; }
    expect(tool.configureSdk(sdk), "select real offline Arduino toolchain");
    QTemporaryDir temporary; expect(temporary.isValid(), "temporary Wire integration workspace");
    const auto sketch = temporary.filePath("wire_bridge_probe"); QDir().mkpath(sketch);
    expect(writeFile(QDir(sketch).filePath("wire_bridge_probe.ino"),
        "#include <Wire.h>\n"
        "void setup(){Serial.begin(115200);Wire.begin();Wire.setWireTimeout(25000,true);"
        "Wire.beginTransmission(0x27);Wire.write(0x5A);uint8_t w=Wire.endTransmission();"
        "Wire.beginTransmission(0x33);Wire.write(0x99);uint8_t n=Wire.endTransmission();"
        "Wire.beginTransmission(0x27);Wire.write(0x03);uint8_t p=Wire.endTransmission(false);"
        "uint8_t r=Wire.requestFrom((uint8_t)0x27,(uint8_t)2,(uint8_t)true);"
        "int a=Wire.available()?Wire.read():-1;int b=Wire.available()?Wire.read():-1;"
        "Serial.print(\"W=\");Serial.print(w);Serial.print(\",N=\");Serial.print(n);"
        "Serial.print(\",P=\");Serial.print(p);Serial.print(\",R=\");Serial.print(r);"
        "Serial.print(\",A=\");Serial.print(a);Serial.print(\",B=\");Serial.println(b);}\n"
        "void loop(){while(Serial.available())Serial.write(Serial.read());}\n"), "write genuine Wire master firmware");
    for (const auto &board : QStringList{"uno", "nano", "mega"}) {
        QJsonObject firmware;
        const bool compiled = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&tool, &ArduinoToolchain::completed, &loop, [&](const QString &operation, bool ok, const QJsonObject &result) {
                if (operation != "compile") return; success = ok; firmware = result; loop.quit();
            });
            tool.compile(sketch, board, temporary.filePath("build-" + board));
        }, 180000);
        expect(compiled, board + " compiles genuine Wire firmware: " + firmware.value("error").toString());
        if (!compiled) { tool.stop(); continue; }

        for (bool connected : {true, false}) {
            QByteArray serial; QString failure; QList<QJsonObject> transactions;
            int readBytes = 0; bool pendingPreserved = true, injectedSerial = false;
            const QByteArray serialPayload("BRIDGE-SERIAL-INTERLEAVE");
            const auto serialConnection = QObject::connect(&avr, &AvrSimulator::serialData, &app, [&](const QByteArray &data) { serial += data; });
            const auto failureConnection = QObject::connect(&avr, &AvrSimulator::failed, &app, [&](const QString &message) { failure = message; });
            if (connected) avr.setI2cHandler([&](const QJsonObject &request) {
                transactions.append(request); pendingPreserved &= avr.busy();
                if (!injectedSerial) { injectedSerial = true; avr.writeSerial(serialPayload); }
                const bool ack = request.value("address").toInt() == 0x27;
                const auto condition = request.value("condition").toString();
                int byte = 255;
                if (ack && condition == "read") byte = readBytes++ == 0 ? 0xA5 : 0x3C;
                return QJsonObject{{"ack", ack}, {"data", byte}};
            });
            else avr.setI2cHandler({});

            const bool started = waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
                QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                avr.start(firmware.value("elf").toString(), board);
            });
            expect(started, board + " starts hardware-TWI CPU: " + failure);
            const QByteArray wanted = connected ? "W=0,N=2,P=0,R=2,A=165,B=60" : "W=2,N=2,P=2,R=0,A=-1,B=-1";
            int steps = 0;
            while (started && avr.running() && steps++ < 100
                   && (!serial.contains(wanted) || (connected && !serial.contains(serialPayload)))) {
                const bool stepped = waitFor([&](QEventLoop &loop, bool &success) {
                    QObject::connect(&avr, &AvrSimulator::stepped, &loop, [&](const QMap<QString, double> &, quint64) { success = true; loop.quit(); });
                    QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                    avr.advance(160000);
                });
                if (!stepped) { expect(false, board + " completes TWI-containing CPU step: " + failure); break; }
            }
            expect(serial.contains(wanted), board + (connected ? " Wire gets ACK/write/read/repeated-start and absent-address NAK: " : " absent handler yields address NAK without a hang: ") + QString::fromLatin1(serial));
            expect(failure.isEmpty(), board + " hardware-TWI execution has no bridge error: " + failure);
            if (connected) {
                bool wrote5a = false, repeatedStart = false, sawStop = false, readDirection = false, rightPins = true;
                for (int i = 0; i < transactions.size(); ++i) {
                    const auto &request = transactions[i];
                    rightPins &= request.value("sda").toString() == (board == "mega" ? "D20" : "A4")
                        && request.value("scl").toString() == (board == "mega" ? "D21" : "A5");
                    if (request.value("condition") == "write" && request.value("data").toInt() == 0x5A) wrote5a = true;
                    if (request.value("condition") == "stop") sawStop = true;
                    if (request.value("condition") == "read") readDirection |= request.value("read").toBool();
                    if (i + 1 < transactions.size() && request.value("condition") == "write" && request.value("data").toInt() == 3)
                        repeatedStart |= transactions[i+1].value("condition") == "start" && transactions[i+1].value("read").toBool();
                }
                expect(wrote5a && readBytes == 2 && sawStop && readDirection && repeatedStart, board + " observes genuine byte transactions including repeated START and STOP");
                expect(rightPins, board + " hardware TWI maps onto the board's actual SDA/SCL pins");
                expect(pendingPreserved, board + " I2C callbacks never complete the outstanding AVR step");
                expect(serial.count(serialPayload) == 1, board + " serial command queued before I2C reply survives exactly once");
            }
            avr.stop(); QObject::disconnect(serialConnection); QObject::disconnect(failureConnection);
            out << "Wire " << board << (connected ? " connected" : " unconnected") << ": " << steps << " steps, " << transactions.size() << " I2C events, " << QString::fromLatin1(serial).trimmed() << '\n'; out.flush();
        }

        if (board == "uno") {
            QString badReplyError;
            avr.setI2cHandler([](const QJsonObject &) { return QJsonObject{{"ack", true}, {"data", 300}}; });
            const auto errorConnection = QObject::connect(&avr, &AvrSimulator::failed, &app, [&](const QString &message) { badReplyError = message; });
            const bool ready = waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
                avr.start(firmware.value("elf").toString(), board);
            });
            expect(ready, "restart CPU for malformed I2C response regression");
            const bool rejected = waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { success = true; loop.quit(); });
                avr.advance(160000);
            });
            expect(rejected && !avr.running() && !avr.busy() && badReplyError.contains("I2C"), "malformed model response stops CPU promptly instead of stranding its synchronous callback");
            avr.stop(); QObject::disconnect(errorConnection);
        }
    }

    const auto gpioSketch = temporary.filePath("gpio_feedback_probe"); QDir().mkpath(gpioSketch);
    expect(writeFile(QDir(gpioSketch).filePath("gpio_feedback_probe.ino"),
        "void setup(){Serial.begin(115200);pinMode(2,INPUT);pinMode(4,INPUT_PULLUP);pinMode(8,OUTPUT);digitalWrite(8,LOW);"
        "for(int i=0;i<10;++i){digitalWrite(8,HIGH);digitalWrite(8,LOW);}"
        "digitalWrite(8,HIGH);int h=digitalRead(2);digitalWrite(8,LOW);int l=digitalRead(2);"
        "pinMode(8,INPUT_PULLUP);int p=digitalRead(8);pinMode(8,INPUT);int q=digitalRead(4);"
        "Serial.print(\"H=\");Serial.print(h);Serial.print(\",L=\");Serial.print(l);"
        "Serial.print(\",P=\");Serial.print(p);Serial.print(\",Q=\");Serial.println(q);}\n"
        "void loop(){while(Serial.available())Serial.write(Serial.read());}\n"), "write short-pulse electrical feedback firmware");
    avr.setI2cHandler({});
    for (const auto &board : QStringList{"uno", "mega"}) {
        QJsonObject firmware;
        const bool compiled = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&tool, &ArduinoToolchain::completed, &loop, [&](const QString &operation, bool ok, const QJsonObject &result) {
                if (operation != "compile") return; success = ok; firmware = result; loop.quit();
            });
            tool.compile(gpioSketch, board, temporary.filePath("gpio-build-" + board));
        }, 180000);
        expect(compiled, board + " compiles GPIO feedback fixture: " + firmware.value("error").toString());
        if (!compiled) continue;
        QByteArray serial; QString failure;
        const QByteArray payload("GPIO-SERIAL-INTERLEAVE");
        quint64 ioCycles = 0; int ioEvents = 0, rising = 0, falling = 0;
        bool previousPresent = false, previousHigh = false, released = false, pullup8 = false, injected = false, pendingPreserved = true;
        const auto dataConnection = QObject::connect(&avr, &AvrSimulator::serialData, &app, [&](const QByteArray &data) { serial += data; });
        const auto errorConnection = QObject::connect(&avr, &AvrSimulator::failed, &app, [&](const QString &message) { failure = message; });
        avr.setIoHandler([&](const QJsonObject &request) {
            ++ioEvents; ioCycles += quint64(request.value("cycles").toDouble()); pendingPreserved &= avr.busy();
            const auto outputs = request.value("outputs").toObject(), pulls = request.value("pullups").toObject();
            const bool present = outputs.contains("D8"), high = outputs.value("D8").toDouble() > 2.5;
            if (present && previousPresent && high != previousHigh) { if (high) ++rising; else ++falling; }
            if (!present && previousPresent) released = true;
            pullup8 |= pulls.value("D8").toDouble() > 4;
            previousPresent = present; previousHigh = high;
            if (!injected) { injected = true; avr.writeSerial(payload); }
            return QJsonObject{{"inputs", QJsonObject{{"D2", present && high ? 5.0 : 0.0}, {"D4", 5.0},
                {"D8", pulls.value("D8").toDouble() > 4 ? 5.0 : 0.0}}}};
        });
        const bool started = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
            avr.start(firmware.value("elf").toString(), board);
        });
        expect(started, board + " starts reactive GPIO CPU");
        int steps = 0;
        while (started && avr.running() && steps++ < 30 && (!serial.contains("H=1,L=0,P=1,Q=1") || !serial.contains(payload))) {
            ioCycles = 0; quint64 tail = 0;
            const bool stepped = waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&avr, &AvrSimulator::stepped, &loop, [&](const QMap<QString, double> &, quint64 cycles) { tail = cycles; success = true; loop.quit(); });
                QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                avr.advance(160000);
            });
            expect(stepped, board + " completes reactive GPIO CPU step: " + failure);
            if (!stepped) break;
            expect(ioCycles + tail >= 160000 && ioCycles + tail <= 160064, board + " processed GPIO boundaries plus step tail count MCU time exactly once");
        }
        expect(serial.contains("H=1,L=0,P=1,Q=1"), board + " immediate GPIO feedback reaches the next digitalRead within the same CPU step: " + QString::fromLatin1(serial));
        expect(rising == 11 && falling == 11, board + " preserves all 11 short HIGH/LOW pulses instead of sampling only the final LOW");
        expect(released && pullup8 && pendingPreserved, board + " exports DDR release and pullups without completing the outstanding step");
        expect(serial.count(payload) == 1, board + " serial queued during synchronous GPIO reply survives exactly once");
        expect(failure.isEmpty(), board + " no GPIO bridge error: " + failure);
        avr.stop(); QObject::disconnect(dataConnection); QObject::disconnect(errorConnection);
        out << "GPIO " << board << ": " << ioEvents << " boundaries, " << rising << '/' << falling << " edges, " << QString::fromLatin1(serial).trimmed() << '\n'; out.flush();
    }
    avr.setIoHandler({});

    const auto fastSketch = temporary.filePath("gpio_boundary_probe"); QDir().mkpath(fastSketch);
    expect(writeFile(QDir(fastSketch).filePath("gpio_boundary_probe.ino"),
        "#include <avr/io.h>\nint main(){DDRB|=1;for(;;){PORTB^=1;}}\n"), "write instruction-boundary firmware");
    QJsonObject fastFirmware;
    const bool fastCompiled = waitFor([&](QEventLoop &loop, bool &success) {
        QObject::connect(&tool, &ArduinoToolchain::completed, &loop, [&](const QString &operation, bool ok, const QJsonObject &result) {
            if (operation != "compile") return; success = ok; fastFirmware = result; loop.quit();
        });
        tool.compile(fastSketch, "uno", temporary.filePath("fast-gpio-build"));
    }, 180000);
    expect(fastCompiled, "compile instruction-boundary fixture: " + fastFirmware.value("error").toString());
    if (fastCompiled) {
        int events = 0; quint64 boundaryCycles = 0;
        avr.setIoHandler([&](const QJsonObject &request) {
            ++events; boundaryCycles += quint64(request.value("cycles").toDouble());
            return QJsonObject{{"inputs", QJsonObject()}};
        });
        const bool started = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            avr.start(fastFirmware.value("elf").toString(), "uno");
        });
        expect(started, "start instruction-boundary CPU");
        bool zeroTail = false;
        for (int i = 0; started && i < 512 && avr.running() && !zeroTail; ++i) {
            events = 0; boundaryCycles = 0; quint64 tail = 0;
            const bool stepped = waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&avr, &AvrSimulator::stepped, &loop, [&](const QMap<QString, double> &, quint64 cycles) { tail = cycles; success = true; loop.quit(); });
                QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                avr.advance(1);
            });
            expect(stepped && boundaryCycles + tail >= 1 && boundaryCycles + tail <= 8, "single-instruction boundaries preserve the exact time budget");
            zeroTail = events > 0 && tail == 0;
        }
        expect(zeroTail, "an edge on the final instruction emits an explicit zero-cycle step tail");
        avr.stop();

        QString frequencyError; events = 0;
        const auto failureConnection = QObject::connect(&avr, &AvrSimulator::failed, &app, [&](const QString &message) { frequencyError = message; });
        const bool fastStarted = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            avr.start(fastFirmware.value("elf").toString(), "uno");
        });
        expect(fastStarted, "restart high-frequency GPIO CPU");
        const bool bounded = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { success = true; loop.quit(); });
            avr.advance(160000);
        });
        expect(bounded && events == 4096 && !avr.running() && !avr.busy() && frequencyError.contains("GPIO"), "excessive GPIO frequency stops at its bounded event budget and releases the CPU");
        avr.stop(); QObject::disconnect(failureConnection); avr.setIoHandler({});
        out << "GPIO bounds: zero-tail=" << zeroTail << ", high-frequency limit=" << events << " events\n"; out.flush();

        int partialEvents = 0; quint64 partialCycles = 0, absoluteCycle = 0;
        avr.setIoHandler([&](const QJsonObject &request) {
            ++partialEvents; partialCycles += quint64(request.value("cycles").toDouble());
            absoluteCycle = quint64(request.value("cycle").toDouble());
            return QJsonObject{{"inputs", QJsonObject()}};
        });
        const bool partialStarted = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            avr.start(fastFirmware.value("elf").toString(), "uno");
        });
        expect(partialStarted, "restart dense GPIO firmware in optional realtime mode");
        quint64 previousAbsolute = 0;
        for (int iteration = 0; partialStarted && iteration < 2 && avr.running(); ++iteration) {
            partialEvents = 0; partialCycles = 0; quint64 tail = 0;
            const bool stepped = waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&avr, &AvrSimulator::stepped, &loop, [&](const QMap<QString, double> &, quint64 cycles) { tail = cycles; success = true; loop.quit(); });
                QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                avr.advance(160000, {}, true);
            });
            expect(stepped && avr.running() && avr.lastStepYielded() && partialEvents == 2048
                && avr.lastStepTotalCycles() > 0 && avr.lastStepTotalCycles() < 160000
                && avr.lastStepTotalCycles() == partialCycles + tail && absoluteCycle > previousAbsolute,
                "optional realtime batches yield before IO hard caps, preserve CPU state and report exact partial progress");
            previousAbsolute = absoluteCycle;
        }
        avr.stop(); avr.setIoHandler({});
        out << "GPIO optional partial batches: " << partialEvents << " events, last progress=" << partialCycles << " cycles\n"; out.flush();
    }

    const auto quietSketch = temporary.filePath("gpio_quiet_probe"); QDir().mkpath(quietSketch);
    expect(writeFile(QDir(quietSketch).filePath("gpio_quiet_probe.ino"),
        "int main(){for(;;){asm volatile(\"nop\");}}\n"), "write genuinely quiet AVR firmware");
    QJsonObject quietFirmware;
    const bool quietCompiled = waitFor([&](QEventLoop &loop, bool &success) {
        QObject::connect(&tool, &ArduinoToolchain::completed, &loop, [&](const QString &operation, bool ok, const QJsonObject &result) {
            if (operation != "compile") return; success = ok; quietFirmware = result; loop.quit();
        });
        tool.compile(quietSketch, "uno", temporary.filePath("quiet-gpio-build"));
    }, 180000);
    expect(quietCompiled, "compile quiet GPIO fixture: " + quietFirmware.value("error").toString());
    if (quietCompiled) for (quint64 quantum : {quint64(0), quint64(320)}) {
        int events = 0; quint64 processed = 0, tail = 0; bool quiet = true, intervalValid = true;
        avr.setIoQuantum(quantum);
        avr.setIoHandler([&](const QJsonObject &request) {
            ++events; const auto cycles = quint64(request.value("cycles").toDouble()); processed += cycles;
            quiet &= request.value("outputs").toObject().isEmpty() && request.value("pullups").toObject().isEmpty();
            intervalValid &= cycles >= 320 && cycles <= 324;
            // Updating an external input must not create a spurious output edge
            // or recursively trigger another zero-time IO exchange.
            return QJsonObject{{"inputs", QJsonObject{{"D2", events % 2 ? 5.0 : 0.0}}}};
        });
        const bool started = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            avr.start(quietFirmware.value("elf").toString(), "uno");
        });
        expect(started, "start quiet CPU with optional idle quantum");
        const bool stepped = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&avr, &AvrSimulator::stepped, &loop, [&](const QMap<QString, double> &, quint64 cycles) { tail = cycles; success = true; loop.quit(); });
            QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
            avr.advance(160000);
        });
        expect(stepped && quiet && processed + tail >= 160000 && processed + tail <= 160008, "quiet GPIO quantum accounts for MCU time once with unchanged outputs");
        if (quantum) expect(events >= 490 && events <= 500 && intervalValid && tail < 324, "320-cycle idle quantum advances autonomous inputs every 20 microseconds plus instruction granularity");
        else expect(events == 0 && processed == 0, "disabled idle quantum preserves the edge-only fast path");
        avr.stop();
        out << "GPIO quiet quantum=" << quantum << ": " << events << " boundaries, cycles=" << processed + tail << '\n'; out.flush();
    }
    avr.setIoQuantum(0); avr.setIoHandler({});

    const auto interruptSketch = temporary.filePath("low_interrupt_probe"); QDir().mkpath(interruptSketch);
    expect(writeFile(QDir(interruptSketch).filePath("low_interrupt_probe.ino"),
        "volatile uint8_t hits=0,edges=0;bool reported=false;"
        "void Low(){++hits;if(hits==3||hits==6)detachInterrupt(digitalPinToInterrupt(2));}"
        "void Rising(){++edges;}"
        "void setup(){Serial.begin(115200);pinMode(2,INPUT);delay(3);"
        "attachInterrupt(digitalPinToInterrupt(2),Low,LOW);while(hits<3){}uint8_t first=hits;"
        "delay(3);uint8_t masked=hits;attachInterrupt(digitalPinToInterrupt(2),Low,LOW);while(hits<6){}"
        "attachInterrupt(digitalPinToInterrupt(2),Rising,RISING);delay(2);"
        "Serial.print(\"LOW=\");Serial.print(first);Serial.print(\",MASKED=\");Serial.print(masked);"
        "Serial.print(\",REARM=\");Serial.print(hits);Serial.print(\",EDGE=\");Serial.println(edges);}"
        "void loop(){if(edges&&!reported){reported=true;Serial.print(\"RISING=\");Serial.println(edges);}}\n"),
        "write held-LOW interrupt masking/rearming firmware");
    for (const auto &board : QStringList{"uno", "mega"}) {
        QJsonObject firmware;
        const bool compiled = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&tool, &ArduinoToolchain::completed, &loop, [&](const QString &operation, bool ok, const QJsonObject &result) {
                if (operation != "compile") return; success = ok; firmware = result; loop.quit();
            });
            tool.compile(interruptSketch, board, temporary.filePath("interrupt-build-" + board));
        }, 180000);
        expect(compiled, board + " compiles LOW interrupt regression: " + firmware.value("error").toString());
        if (!compiled) continue;
        QByteArray serial; QString failure;
        const auto dataConnection = QObject::connect(&avr, &AvrSimulator::serialData, &app, [&](const QByteArray &data) { serial += data; });
        const auto errorConnection = QObject::connect(&avr, &AvrSimulator::failed, &app, [&](const QString &message) { failure = message; });
        const bool started = waitFor([&](QEventLoop &loop, bool &success) {
            QObject::connect(&avr, &AvrSimulator::ready, &loop, [&] { success = true; loop.quit(); });
            avr.start(firmware.value("elf").toString(), board);
        });
        expect(started, board + " starts held-LOW interrupt CPU");
        auto interruptStep = [&](double voltage) {
            return waitFor([&](QEventLoop &loop, bool &success) {
                QObject::connect(&avr, &AvrSimulator::stepped, &loop, [&](const QMap<QString, double> &, quint64) { success = true; loop.quit(); });
                QObject::connect(&avr, &AvrSimulator::failed, &loop, [&](const QString &) { loop.quit(); });
                avr.advance(160000, {{"D2", voltage}});
            });
        };
        for (int i = 0; started && avr.running() && i < 50 && !serial.contains("LOW=3,MASKED=3,REARM=6,EDGE=0"); ++i)
            if (!interruptStep(0)) { expect(false, board + " LOW interrupt CPU step: " + failure); break; }
        expect(serial.contains("LOW=3,MASKED=3,REARM=6,EDGE=0"), board + " held LOW repeats, stops while masked, rearms without a GPIO edge, and does not leak into RISING mode: " + QString::fromLatin1(serial));
        for (int i = 0; avr.running() && i < 10 && !serial.contains("RISING=1"); ++i)
            if (!interruptStep(5)) break;
        expect(serial.contains("RISING=1") && !serial.contains("RISING=2") && failure.isEmpty(), board + " changing to edge mode retains exactly one real rising-edge interrupt");
        avr.stop(); QObject::disconnect(dataConnection); QObject::disconnect(errorConnection);
        out << "LOW interrupt " << board << ": " << QString::fromLatin1(serial).trimmed() << '\n'; out.flush();
    }
    out << (failures ? "FAILED: " : "PASS: ") << failures << " failures\n";
    return failures ? 1 : 0;
}
