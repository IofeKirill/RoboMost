#include "arduino/CircuitDocument.h"
#include "arduino/CircuitSolver.h"
#include "arduino/ComponentCatalog.h"
#include "arduino/CircuitConnectivity.h"
#include "arduino/I2cSlaveModel.h"
#include <QCoreApplication>
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace studio::arduino;
namespace {
int checks = 0;
void require(bool condition, const char *message)
{
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
bool close(double a, double b, double tolerance = 1e-4) { return std::abs(a - b) <= tolerance; }
void add(CircuitDocument &d, const QString &id, const QString &type, const QJsonObject &parameters = {})
{
    CircuitComponent c; c.id = id; c.typeId = type; c.parameters = parameters;
    c.position = {double(d.components.size()) * 1000, 1000}; d.components.append(c);
}
void wire(CircuitDocument &d, const QString &a, const QString &ap, const QString &b, const QString &bp)
{
    CircuitWire w; w.id = QString::number(d.wires.size()); w.from = {a, ap}; w.to = {b, bp}; d.wires.append(w);
}
CircuitDocument sensor(const QString &type, const QJsonObject &parameters = {})
{
    CircuitDocument d; d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source", {{"voltage", 5}}); add(d, "x", type, parameters);
    wire(d, "s", "p", "x", "VCC"); wire(d, "s", "n", "x", "GND"); return d;
}
CircuitResult solve(CircuitSolver &solver, const CircuitDocument &d, const QMap<QString, double> &drives = {}, double dt = 0)
{
    auto r = solver.solve(d, drives, dt);
    if (!r.success) std::cerr << "Solver: " << r.error.toStdString() << '\n';
    require(r.success, "peripheral network solves"); return r;
}
struct BitBus {
    CircuitModelMemory memory;
    I2cSlaveCallbacks callbacks;
    bool scl = true, sda = true;
    bool data() const { return sda && !i2cSlavePullsLow(memory); }
    void sample() {
        for (int n = 0; n < 3; ++n) updateI2cSlave(memory, scl, data(), 0x27, callbacks);
    }
    void start() { scl = true; sda = true; sample(); sda = false; sample(); }
    void stop() { scl = false; sda = false; sample(); scl = true; sample(); sda = true; sample(); }
    bool write(quint8 byte) {
        for (int n = 7; n >= 0; --n) { scl = false; sample(); sda = byte & (1 << n); sample(); scl = true; sample(); scl = false; sample(); }
        sda = true; sample(); scl = true; sample(); const bool ack = !data(); scl = false; sample(); return ack;
    }
    quint8 read(bool acknowledge) {
        quint8 value = 0; sda = true; sample();
        for (int n = 0; n < 8; ++n) { scl = true; sample(); value = quint8((value << 1) | data()); scl = false; sample(); }
        sda = !acknowledge; sample(); scl = true; sample(); scl = false; sample(); sda = true; sample(); return value;
    }
};
struct IrPulse { bool mark = false; double start = 0, duration = 0; };
struct IrFrame { quint8 address = 0, command = 0; bool repeat = false; double start = 0; };
QList<IrFrame> decodeIr(const QList<IrPulse> &pulses)
{
    QList<IrFrame> frames;
    const auto near = [](double value, double expected) { return std::abs(value - expected) <= .000045; };
    for (int n = 0; n + 2 < pulses.size(); ++n) {
        if (!pulses[n].mark || !near(pulses[n].duration, .009) || pulses[n + 1].mark) continue;
        if (near(pulses[n + 1].duration, .00225)) {
            require(pulses[n + 2].mark && near(pulses[n + 2].duration, .0005625), "NEC short repeat has its complete stop mark");
            frames.append({0, 0, true, pulses[n].start}); continue;
        }
        require(near(pulses[n + 1].duration, .0045), "NEC full frame leader has a 4.5ms space");
        require(n + 66 < pulses.size(), "short button click still delivers all 32 bits and stop mark");
        quint32 data = 0;
        for (int bit = 0; bit < 32; ++bit) {
            const auto &mark = pulses[n + 2 + bit * 2], &space = pulses[n + 3 + bit * 2];
            require(mark.mark && near(mark.duration, .0005625) && !space.mark,
                    "NEC data mark/space order survives the actual receiver network");
            require(near(space.duration, .0005625) || near(space.duration, .0016875), "NEC spaces encode exact zero/one pulse distances");
            if (space.duration > .001) data |= quint32(1) << bit;
        }
        require(pulses[n + 66].mark && near(pulses[n + 66].duration, .0005625), "NEC full frame ends in a complete stop mark");
        require(quint8(data >> 8) == quint8(~quint8(data)) && quint8(data >> 24) == quint8(~quint8(data >> 16)),
                "NEC address/command inverse bytes agree after wire-level decoding");
        frames.append({quint8(data), quint8(data >> 16), false, pulses[n].start});
        n += 66;
    }
    return frames;
}
void irButtonRegression()
{
    CircuitDocument d = sensor("ir-receiver");
    add(d, "remote", "ir-remote", {{"address", 0x2a}, {"command", 0x45}});
    CircuitSolver solver;
    auto r = solve(solver, d);
    QList<IrPulse> pulses;
    bool previous = r.voltages.value("x:OUT") < 2.5;
    double start = 0;
    for (int tick = 1; tick <= 42500; ++tick) {
        // Two short 50ms clicks at arbitrary times, then a long press released
        // halfway through the final short repeat leader.
        if (tick == 1850) d.component("remote")->parameters["transmitting"] = true; // 37ms
        if (tick == 4350) { // 87ms: command edit after release must not alter the in-flight packet.
            d.component("remote")->parameters["transmitting"] = false;
            d.component("remote")->parameters["command"] = 0x19;
        }
        if (tick == 8350) d.component("remote")->parameters["transmitting"] = true; // 167ms
        if (tick == 10850) d.component("remote")->parameters["transmitting"] = false;
        if (tick == 16850) {
            d.component("remote")->parameters["transmitting"] = true;
            d.component("remote")->parameters["address"] = 0x35;
            d.component("remote")->parameters["command"] = 0x16;
        }
        if (tick == 28100) d.component("remote")->parameters["transmitting"] = false; // 562ms
        r = solve(solver, d, {}, .00002);
        const bool mark = r.voltages.value("x:OUT") < 2.5;
        const double now = tick * .00002;
        if (mark != previous) { pulses.append({previous, start, now - start}); start = now; previous = mark; }
    }
    pulses.append({previous, start, .85 - start});
    const auto frames = decodeIr(pulses);
    require(frames.size() == 5, "two short clicks and one held button yield three full frames and two repeats only");
    require(!frames[0].repeat && frames[0].address == 0x2a && frames[0].command == 0x45 && close(frames[0].start, .037, .000021),
            "first click starts its own leader and latches address/command at 37ms");
    require(!frames[1].repeat && frames[1].address == 0x2a && frames[1].command == 0x19 && close(frames[1].start, .167, .000021),
            "next pictured button sends its different command at its own press edge");
    require(!frames[2].repeat && frames[2].address == 0x35 && frames[2].command == 0x16,
            "held button begins with one fresh full command");
    require(frames[3].repeat && frames[4].repeat && close(frames[3].start - frames[2].start, .110, .000021) && close(frames[4].start - frames[3].start, .110, .000021),
            "held button sends proper NEC short repeats at 110ms start-to-start");
    require(r.voltages.value("x:OUT") > 4.9, "release finishes the current repeat and leaves the receiver idle without later repeats");

    // A second command arriving before the first frame ends is queued as a
    // complete new press rather than rewriting that first frame halfway.
    d.component("remote")->parameters = {{"address", 0x13}, {"command", 0x40}};
    solver.reset(); r = solve(solver, d); pulses.clear(); previous = false; start = 0;
    for (int tick = 1; tick <= 13000; ++tick) {
        if (tick == 1850) d.component("remote")->parameters["transmitting"] = true;
        if (tick == 2350) d.component("remote")->parameters["command"] = 0x43; // held key changes at 47ms
        if (tick == 2850) d.component("remote")->parameters["transmitting"] = false;
        r = solve(solver, d, {}, .00002);
        const bool mark = r.voltages.value("x:OUT") < 2.5;
        const double now = tick * .00002;
        if (mark != previous) { pulses.append({previous, start, now - start}); start = now; previous = mark; }
    }
    pulses.append({previous, start, .26 - start});
    const auto queuedFrames = decodeIr(pulses);
    require(queuedFrames.size() == 2 && queuedFrames[0].command == 0x40 && queuedFrames[1].command == 0x43 && !queuedFrames[1].repeat,
            "changing a held button queues its distinct full frame even if released before the first frame finishes");
    require(close(queuedFrames[1].start - queuedFrames[0].start, .110, .000021), "queued presses retain the NEC inter-frame gap");

    // Newton is allowed to stamp this projected press repeatedly. No transmit
    // state may be committed until update after the converged working point.
    const auto *receiver = d.component("x");
    const auto *definition = ComponentCatalog::find(receiver->typeId);
    CircuitModelMemory memory; CircuitResult result;
    d.component("remote")->parameters["transmitting"] = true;
    CircuitModelContext context{*receiver, *definition, definition->defaults, 0, .037, memory, result,
        [](const QString &pin) { return pin == "GND" ? 0.0 : 5.0; },
        [](const QString &, const QString &, double) {}, [](const QString &, const QString &, double) {}, {}, &d};
    for (int n = 0; n < 20; ++n) stampPeripheralModel(context);
    require(memory.numbers.isEmpty() && memory.bytes.isEmpty(), "IR projection never mutates memory during repeated Newton stamps");
    updatePeripheralModel(context);
    const auto committedNumbers = memory.numbers;
    const auto committedBytes = memory.bytes;
    for (int n = 0; n < 20; ++n) { stampPeripheralModel(context); updatePeripheralModel(context); }
    require(memory.numbers == committedNumbers && memory.bytes == committedBytes,
            "same-time zero-step settling does not restart the frame, enqueue duplicates or advance its phase");
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList ids{"slide-switch", "dip-switch-2", "dip-switch-4", "dip-switch-6", "photodiode", "light-sensor", "impact-sensor", "ir-receiver", "ultrasonic-three-pin", "pir", "soil-moisture", "temperature-tmp36", "gas-sensor", "keypad-4x4", "led-rgb", "lamp", "vibration-motor", "dc-motor", "gearmotor", "encoder-motor", "micro-servo", "piezo", "ir-remote", "seven-segment", "seven-segment-four", "lcd-16x2", "lcd-16x2-i2c", "microbit", "microbit-breakout", "attiny-unspecified"};
    for (const auto &id : ids) {
        const auto *d = ComponentCatalog::find(id);
        require(d && d->implemented && d->model.startsWith("peripheral-"), "supplied peripheral is an actual model");
        require(id == "ir-remote" || !d->pins.isEmpty(), "electrical peripheral has explicit pins");
        if (d->insertable && !d->pins.isEmpty()) for (const auto &p : d->pins) {
            const auto delta = p.position - d->pins.first().position;
            require(close(delta.x() / 10, std::round(delta.x() / 10)) && close(delta.y() / 10, std::round(delta.y() / 10)), "insertable peripheral leads share the physical 2.54mm breadboard grid");
        }
    }
    require(ComponentCatalog::find("microbit")->status.contains(QStringLiteral("не исполняется")), "manual microbit does not claim ARM execution");
    require(ComponentCatalog::find("attiny-unspecified")->status.contains(QStringLiteral("не исполняется")), "unspecified ATtiny does not invent a firmware target");

    for (const auto &item : QList<QPair<QString, QString>>{{"seven-segment", "B2"}, {"attiny-unspecified", "E2"}, {"dip-switch-6", "F2"}}) {
        CircuitDocument inserted; add(inserted, "bb", "breadboard-half"); add(inserted, "x", item.first);
        inserted.component("bb")->position = {0, 0};
        const auto *definition = ComponentCatalog::find(item.first);
        inserted.component("x")->position += inserted.pinPosition({"bb", item.second}) - inserted.pinPosition({"x", definition->pins.first().id});
        require(CircuitConnectivity::physicalContacts(inserted).size() == definition->pins.size(), "all leads of a supplied DIP/display footprint can physically enter actual breadboard holes");
    }

    CircuitSolver solver;
    auto d = sensor("temperature-tmp36"); auto r = solve(solver, d);
    require(close(r.voltages.value("x:OUT"), .75), "TMP36 25 C produces 750mV at its actual output");
    d.component("x")->parameters["temperature"] = 100; r = solve(solver, d);
    require(close(r.voltages.value("x:OUT"), 1.5), "TMP36 temperature scale is 10mV per degree");
    d.component("s")->parameters["voltage"] = 2; r = solve(solver, d);
    require(close(r.voltages.value("x:OUT"), 0), "unpowered TMP36 cannot create output power");

    d = sensor("soil-moisture", {{"moisture", 75}}); solver.reset(); r = solve(solver, d);
    require(close(r.voltages.value("x:OUT"), 3.75), "moisture changes the real analog voltage");
    d = sensor("pir", {{"motion", true}}); solver.reset(); r = solve(solver, d);
    require(r.voltages.value("x:OUT") > 4.99, "powered PIR detects manual motion");
    d.component("x")->parameters["motion"] = false; r = solve(solver, d);
    require(r.voltages.value("x:OUT") < .01, "PIR output returns low without motion");

    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "photodiode", {{"illuminance", 500}}); add(d, "r", "resistor", {{"resistance", 100000}});
    wire(d, "s", "p", "x", "n"); wire(d, "x", "p", "r", "a"); wire(d, "r", "b", "s", "n");
    solver.reset(); r = solve(solver, d);
    require(close(r.voltages.value("x:p"), 1, .001), "reverse-biased photodiode photocurrent develops voltage in a real load");
    d.component("x")->parameters["illuminance"] = 0; r = solve(solver, d);
    require(r.voltages.value("x:p") < .001, "photodiode load voltage disappears in darkness");
    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "light-sensor", {{"illuminance", 500}}); add(d, "r", "resistor");
    wire(d, "s", "p", "r", "a"); wire(d, "r", "b", "x", "C"); wire(d, "x", "E", "s", "n");
    solver.reset(); r = solve(solver, d);
    require(close(r.voltages.value("x:C"), 4, .001), "phototransistor current is controlled by illumination and the collector load");
    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "impact-sensor", {{"force", 100}}); add(d, "r", "resistor");
    wire(d, "s", "p", "r", "a"); wire(d, "r", "b", "x", "a"); wire(d, "x", "b", "s", "n");
    solver.reset(); r = solve(solver, d); require(close(r.voltages.value("x:a"), 2.5), "force sensor participates in an actual resistive divider");
    d.component("x")->parameters["force"] = 0; r = solve(solver, d); require(r.voltages.value("x:a") > 4.99, "released force sensor returns high resistance");
    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "gas-sensor"); add(d, "r", "resistor", {{"resistance", 10000}});
    wire(d, "s", "p", "x", "H1"); wire(d, "s", "n", "x", "H2"); wire(d, "s", "p", "x", "A2"); wire(d, "x", "B2", "r", "a"); wire(d, "r", "b", "s", "n");
    solver.reset(); r = solve(solver, d); require(close(r.voltages.value("x:B1"), 2.5, .001), "gas sensor electrode pairs and heater form the specified sensing divider");
    d = sensor("ir-receiver"); add(d, "remote", "ir-remote", {{"transmitting", true}, {"command", 0x45}});
    solver.reset(); r = solve(solver, d); require(r.voltages.value("x:OUT") < .01, "NEC optical leader is demodulated to active-low receiver output");
    r = solve(solver, d, {}, .010); require(r.voltages.value("x:OUT") > 4.9, "NEC leader space releases receiver high");
    d.component("remote")->parameters["transmitting"] = false; r = solve(solver, d); require(r.voltages.value("x:OUT") > 4.9, "release preserves the current leader-space level");
    irButtonRegression();

    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "slide-switch"); add(d, "r", "resistor");
    wire(d, "s", "p", "x", "a"); wire(d, "s", "n", "x", "b"); wire(d, "x", "common", "r", "a"); wire(d, "r", "b", "s", "n");
    solver.reset(); r = solve(solver, d); require(r.voltages.value("r:a") > 4.99, "slide switch first position closes common to terminal 1");
    d.component("x")->parameters["position"] = 1; r = solve(solver, d); require(r.voltages.value("r:a") < .01, "slide switch second position connects the other terminal");

    for (int count : {2, 4, 6}) {
        const int section = count == 2 ? 1 : count;
        d = CircuitDocument(); d.physicalContactsEnabled = false;
        add(d, "s", "voltage-source"); add(d, "x", QStringLiteral("dip-switch-%1").arg(count), {{"switches", QString::number(section)}}); add(d, "r", "resistor");
        wire(d, "s", "p", "x", QStringLiteral("a%1").arg(section)); wire(d, "x", QStringLiteral("b%1").arg(section), "r", "a"); wire(d, "r", "b", "s", "n");
        solver.reset(); r = solve(solver, d); require(r.currents.value("r") > .0049, "selected DIP section closes its own pair");
        d.component("x")->parameters["switches"] = ""; r = solve(solver, d); require(std::abs(r.currents.value("r")) < 1e-8, "cleared DIP section opens the circuit");
    }
    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "keypad-4x4", {{"pressedKey", "2"}}); add(d, "r", "resistor");
    wire(d, "s", "p", "x", "R1"); wire(d, "x", "C2", "r", "a"); wire(d, "r", "b", "s", "n");
    solver.reset(); r = solve(solver, d); require(r.currents.value("r") > .0049, "key 2 electrically connects row1 to column2");
    d.component("x")->parameters["pressedKey"] = "5"; r = solve(solver, d); require(std::abs(r.currents.value("r")) < 1e-8, "other keypad row is isolated");

    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "led-rgb"); add(d, "r", "resistor", {{"resistance", 220}});
    wire(d, "s", "p", "r", "a"); wire(d, "r", "b", "x", "R"); wire(d, "s", "n", "x", "COM");
    solver.reset(); r = solve(solver, d);
    require(r.states.value("x/r") > .5 && close(r.states.value("x/g"), 0) && close(r.states.value("x/b"), 0), "RGB channels are separate electrical LEDs");
    require(close(r.currents.value("x/r"), 3.0 / 230.0), "RGB current includes its external limiting resistor");

    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source", {{"voltage", 6}}); add(d, "x", "lamp", {{"nominalVoltage", 6}, {"power", 3}});
    wire(d, "s", "p", "x", "p"); wire(d, "s", "n", "x", "n"); solver.reset(); r = solve(solver, d);
    require(close(r.currents.value("x"), .5) && close(r.states.value("x"), 1), "rated lamp current and brightness follow actual power");
    d.component("x")->typeId = "dc-motor"; d.component("x")->parameters = {}; solver.reset(); r = solve(solver, d);
    require(close(r.currents.value("x"), .3), "stationary DC motor starts at winding stall current");
    for (int n = 0; n < 30; ++n) r = solve(solver, d, {}, .02);
    require(r.states.value("x") > 2900 && r.states.value("x") < 3001 && r.currents.value("x") < .04, "motor accelerates and back EMF lowers its current");

    d = sensor("encoder-motor", {{"nominalVoltage", 5}, {"noLoadRpm", 60}, {"timeConstant", .000001}, {"encoderPulses", 1}});
    wire(d, "s", "p", "x", "p"); wire(d, "s", "n", "x", "n"); solver.reset();
    solve(solver, d, {}, .125); r = solve(solver, d);
    require(r.voltages.value("x:A") > 4.9 && r.voltages.value("x:B") > 4.9, "motor encoder generates the first quadrature phase from shaft motion");
    solve(solver, d, {}, .125); r = solve(solver, d);
    require(r.voltages.value("x:A") > 4.9 && r.voltages.value("x:B") < .1, "motor encoder B changes a quarter-cycle before A");
    // Reverse only the winding; the encoder electronics retain +5V/GND.
    d.wires[2].from.pinId = "n"; d.wires[3].from.pinId = "p"; solver.reset();
    solve(solver, d, {}, .125); r = solve(solver, d);
    require(r.states.value("x") < -59 && r.voltages.value("x:A") < .1 && r.voltages.value("x:B") > 4.9,
            "reverse motor rotation changes A before B, opposite to forward quadrature");
    solve(solver, d, {}, .125); solve(solver, d, {}, .125); r = solve(solver, d);
    require(r.voltages.value("x:A") < .1 && r.voltages.value("x:B") < .1,
            "reverse quadrature subsequently changes B rather than leaving one channel stuck");
    solve(solver, d, {}, .25); r = solve(solver, d);
    require(r.voltages.value("x:A") > 4.9 && r.voltages.value("x:B") < .1,
            "reverse encoder continues through the remaining quadrature phases");

    d = CircuitDocument();d.physicalContactsEnabled=false;
    add(d,"s","voltage-source",{{"voltage",5}});add(d,"x","dc-motor",{{"nominalVoltage",5},{"noLoadRpm",60},{"timeConstant",.000001}});
    wire(d, "s", "p", "x", "p"); wire(d, "s", "n", "x", "n"); solver.reset();
    r = solve(solver, d, {}, .125);
    require(close(r.states.value("x/shaftAngleDegrees"),45), "motor shaft turns 45 degrees at 60rpm over 125ms of simulated time");
    r = solver.settle(d);
    require(close(r.states.value("x/shaftAngleDegrees"),45), "zero-time settling cannot rotate a motor shaft twice");
    r = solve(solver, d, {}, .125);
    require(close(r.states.value("x/shaftAngleDegrees"),90), "shaft angle accumulates across committed electrical steps");
    d.component("s")->parameters["voltage"] = -5; solver.reset();
    r = solve(solver, d, {}, .125);
    require(close(r.states.value("x/shaftAngleDegrees"),315), "reversed motor polarity rotates the shaft in the opposite direction");
    solver.reset();r = solve(solver, d);
    require(close(r.states.value("x/shaftAngleDegrees"),0), "a fresh simulation resets the mechanical phase");

    d = sensor("micro-servo"); solver.reset();
    solve(solver, d, {{"x:SIG", 0}}); solve(solver, d, {{"x:SIG", 5}});
    solve(solver, d, {{"x:SIG", 5}}, .0015); r = solve(solver, d, {{"x:SIG", 0}});
    require(close(r.states.value("x"), 90), "servo angle comes from a measured 1500us signal pulse");

    d = CircuitDocument(); d.physicalContactsEnabled = false; add(d, "a", "arduino-uno"); add(d, "x", "piezo");
    wire(d, "a", "D13", "x", "p"); wire(d, "a", "GND", "x", "n"); solver.reset();
    solve(solver, d, {{"a:D13", 0}}); solve(solver, d, {{"a:D13", 5}});
    solve(solver, d, {{"a:D13", 0}}, .0005); r = solve(solver, d, {{"a:D13", 5}}, .0005);
    require(close(r.states.value("x"), 1000), "piezo reports frequency from real electrical rising edges");
    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "seven-segment"); add(d, "r", "resistor", {{"resistance", 220}});
    wire(d, "s", "p", "r", "a"); wire(d, "r", "b", "x", "a"); wire(d, "x", "COM2", "s", "n"); solver.reset(); r = solve(solver, d);
    require(r.states.value("x") == 1 && r.currents.value("x") > .01, "single seven-segment lights only the physically powered segment through either common pin");
    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "x", "microbit", {{"output0", 1}}); add(d, "r", "resistor");
    wire(d, "x", "P0", "r", "a"); wire(d, "r", "b", "x", "GND"); solver.reset(); r = solve(solver, d);
    require(r.voltages.value("r:a") > 2.9 && r.voltages.value("r:a") < 3.1, "explicit manual microbit GPIO drives its real external load at 3V");
    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "attiny-unspecified", {{"output1", 1}}); add(d, "r", "resistor");
    wire(d, "s", "p", "x", "8"); wire(d, "s", "n", "x", "4"); wire(d, "x", "1", "r", "a"); wire(d, "r", "b", "s", "n"); solver.reset(); r = solve(solver, d);
    require(r.voltages.value("r:a") > 4.8, "explicit unspecified-ATtiny manual pin model obeys external power and chosen pin level");
    require(ComponentCatalog::find("microbit-breakout")->defaults.contains("output20") && !ComponentCatalog::find("microbit-breakout")->defaults.contains("output17"), "microbit breakout follows supplied printed pins, without invented P17/P18 GPIO");

    d = sensor("ultrasonic-three-pin", {{"distance", 100}}); solver.reset();
    solve(solver, d, {{"x:SIG", 0}}); solve(solver, d, {{"x:SIG", 5}});
    solve(solver, d, {{"x:SIG", 5}}, .000005); solve(solver, d, {{"x:SIG", 0}});
    r = solve(solver, d, {}, .000751); require(r.voltages.value("x:SIG") > 4.9, "PING releases its single signal line and emits echo after trigger");
    r = solve(solver, d, {}, .00583); require(r.voltages.value("x:SIG") < .1, "PING echo ends at the distance-dependent duration");
    r = solve(solver, d, {}, .01); require(r.voltages.value("x:SIG") < .1, "PING cannot retrigger itself from its own echo falling edge");

    // LCD: use real 4-bit E edges, including the standard 3,3,3,2 initialization.
    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "s", "voltage-source"); add(d, "x", "lcd-16x2");
    wire(d, "s", "p", "x", "VDD"); wire(d, "s", "n", "x", "VSS"); wire(d, "s", "n", "x", "RW");
    solver.reset();
    const auto nibble = [&](int value, bool rs) {
        QMap<QString, double> drives{{"x:E", 0}, {"x:RS", rs ? 5.0 : 0.0}};
        for (int bit = 0; bit < 4; ++bit) drives[QStringLiteral("x:D%1").arg(bit + 4)] = value & (1 << bit) ? 5 : 0;
        solve(solver, d, drives); drives["x:E"] = 5; solve(solver, d, drives); drives["x:E"] = 0; return solve(solver, d, drives);
    };
    const auto lcd = [&](int value, bool rs = false) { nibble(value >> 4, rs); return nibble(value & 15, rs); };
    nibble(3, false); nibble(3, false); nibble(3, false); nibble(2, false);
    lcd(0x28); lcd(0x0c); lcd(1); lcd('H', true); r = lcd('i', true);
    require(r.texts.value("x").startsWith("Hi"), "HD44780 decodes real four-bit data into DDRAM text");
    lcd(0xc0); r = lcd('2', true); require(r.texts.value("x").split('\n').value(1).startsWith("2"), "HD44780 second-line DDRAM address works");
    r = lcd(1); require(r.texts.value("x").trimmed().isEmpty(), "HD44780 clear instruction clears the actual display RAM");

    // The same byte engine is used by the electrical bit-level bus and AVR TWI bridge.
    BitBus bus; QByteArray received; int readIndex = 0; bool readAddressed = false;
    bus.callbacks.write = [&](quint8 value) { received.append(char(value)); return true; };
    bus.callbacks.read = [&]() { return quint8(readIndex++ == 0 ? 0xa5 : 0x3c); };
    bus.callbacks.addressed = [&](bool reading) { readAddressed = reading; };
    bus.sample(); bus.start(); require(bus.write(0x4e), "I2C slave acknowledges matching write address");
    require(bus.write(0x12) && bus.write(0xab), "I2C slave acknowledges data bytes"); bus.stop();
    require(received == QByteArray::fromHex("12ab"), "I2C bit-level writes preserve all eight bits and byte order");
    bus.start(); require(!bus.write(0x50), "I2C unmatched address is NACKed"); bus.stop();
    bus.start(); require(bus.write(0x4f) && readAddressed, "I2C slave accepts read direction");
    require(bus.read(true) == 0xa5 && bus.read(false) == 0x3c, "I2C read sends data and observes master ACK then NACK"); bus.stop();

    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "a", "arduino-uno"); add(d, "x", "lcd-16x2-i2c");
    wire(d, "a", "5V", "x", "VCC"); wire(d, "a", "GND", "x", "GND"); wire(d, "a", "A4", "x", "SDA"); wire(d, "a", "A5", "x", "SCL");
    solver.reset(); solve(solver, d);
    const auto transfer = [&](const QString &condition, int address, int data = 0, bool reading = false) {
        return solver.transferI2c(d, "a", {{"condition", condition}, {"address", address}, {"data", data}, {"read", reading}});
    };
    require(!transfer("start", 0x28).value("ack").toBool(), "LCD bridge rejects wrong I2C address");
    require(transfer("start", 0x27).value("ack").toBool(), "LCD bridge reaches powered device on actual SDA/SCL nets");
    const auto backpackNibble = [&](int value, bool rs) {
        const int base = (value << 4) | (rs ? 1 : 0) | 8;
        require(transfer("write", 0x27, base).value("ack").toBool(), "backpack accepts low enable");
        require(transfer("write", 0x27, base | 4).value("ack").toBool(), "backpack accepts high enable");
        require(transfer("write", 0x27, base).value("ack").toBool(), "backpack accepts falling enable");
    };
    const auto backpackByte = [&](int value, bool rs = false) { backpackNibble(value >> 4, rs); backpackNibble(value & 15, rs); };
    backpackNibble(3, false); backpackNibble(3, false); backpackNibble(3, false); backpackNibble(2, false);
    backpackByte(0x28); backpackByte(0x0c); backpackByte('O', true); backpackByte('K', true); transfer("stop", 0x27);
    r = solve(solver, d); require(r.texts.value("x").startsWith("OK"), "AVR byte bridge and PCF8574 enable edges write actual LCD DDRAM");
    d.wires.removeLast(); solve(solver, d);
    require(!transfer("start", 0x27).value("ack").toBool(), "disconnected clock prevents imaginary I2C communication");

    d = CircuitDocument(); d.physicalContactsEnabled = false;
    add(d, "a", "arduino-uno"); add(d, "x", "seven-segment-four");
    wire(d, "a", "5V", "x", "VCC"); wire(d, "a", "GND", "x", "GND"); wire(d, "a", "A4", "x", "SDA"); wire(d, "a", "A5", "x", "SCL");
    solver.reset(); solve(solver, d);
    const auto htWrite = [&](const QList<int> &bytes) {
        require(transfer("start", 0x70).value("ack").toBool(), "HT16K33 acknowledges its address");
        for (int value : bytes) require(transfer("write", 0x70, value).value("ack").toBool(), "HT16K33 accepts command or RAM byte");
        transfer("stop", 0x70);
    };
    htWrite({0x21}); htWrite({0x81}); htWrite({0xef}); htWrite({0, 0x06, 0, 0x5b, 0, 2, 0, 0x4f, 0, 0x66, 0});
    r = solve(solver, d);
    require(r.texts.value("x") == "1234" && r.states.value("x/colon") == 1, "HT16K33 real display RAM maps four digits and colon");
    htWrite({0x80}); r = solve(solver, d); require(r.states.value("x") == 0, "HT16K33 display-disable command blanks output without fake text");

    d = sensor("temperature-tmp36", {{"temperature", 1e99}}); solver.reset(); r = solver.solve(d);
    require(!r.success, "invalid sensor parameters are rejected rather than poisoning matrix values");
    std::cout << "PASS: " << checks << " peripheral model/protocol checks\n";
    return 0;
}
