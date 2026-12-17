#include "CircuitModelSupport.h"
#include "CircuitSolver.h"
#include "ComponentAppearance.h"
#include "I2cSlaveModel.h"
#include <QJsonArray>
#include <QDataStream>
#include <QIODevice>
#include <QSet>
#include <cmath>

namespace studio { namespace arduino {
namespace {
using C = CircuitModelContext;
constexpr double Pi = 3.14159265358979323846;

ComponentDefinition &configure(QList<ComponentDefinition> &entries, const QString &id,
                               const QString &name, const QString &category,
                               const QJsonObject &defaults = {}, bool insertable = false)
{
    int index = -1;
    for (int i = 0; i < entries.size(); ++i) if (entries[i].id == id) { index = i; break; }
    if (index < 0) { entries.append(ComponentDefinition()); index = entries.size() - 1; }
    auto &d = entries[index]; d.id = id; d.name = name; d.category = category;
    d.model = QStringLiteral("peripheral-") + id; d.implemented = true;
    d.insertable = insertable; d.defaults = defaults;
    d.status = QStringLiteral("Учебная электрическая модель; параметры среды задаются вручную");
    d.pins.clear();
    return d;
}

QPointF point(const ComponentDefinition &d, double x, double y)
{
    const auto r = ComponentAppearance::bounds(d.id);
    return {r.left() + x * r.width(), r.top() + y * r.height()};
}
void pin(ComponentDefinition &d, const QString &id, const QString &label, double x, double y)
{
    d.pins.append({id, label, point(d, x, y)});
}
void bottomPins(ComponentDefinition &d, const QList<QPair<QString, QString>> &pins, bool grid = true)
{
    const auto r = ComponentAppearance::bounds(d.id);
    for (int i = 0; i < pins.size(); ++i) {
        const double x = grid ? r.center().x() + (i - (pins.size() - 1) * .5) * 10.0
                              : r.left() + (i + 1.0) * r.width() / (pins.size() + 1.0);
        d.pins.append({pins[i].first, pins[i].second, {x, r.bottom()}});
    }
}

double parameter(C &c, const char *key, double fallback, double lo = -1e12, double hi = 1e12)
{
    const auto value = c.parameters.value(QLatin1String(key));
    if (!value.isUndefined() && !value.isDouble()) {
        c.result.error = QStringLiteral("Некорректный числовой параметр «%1» у «%2».").arg(QLatin1String(key), c.definition.name);
        return fallback;
    }
    const double result = value.toDouble(fallback);
    if (!std::isfinite(result) || result < lo || result > hi) {
        c.result.error = QStringLiteral("Параметр «%1» вне допустимого диапазона у «%2».").arg(QLatin1String(key), c.definition.name);
        return fallback;
    }
    return result;
}
double supply(C &c, const QString &vcc = QStringLiteral("VCC"), const QString &gnd = QStringLiteral("GND"))
{
    return c.relative(vcc, gnd);
}
bool powered(C &c, double minimum = 2.0)
{
    const double v = supply(c); return v >= minimum && v <= 6.0;
}
bool i2cPowered(C &c)
{
    const double v = supply(c);
    return v >= (c.component.typeId == QLatin1String("seven-segment-four") ? 4.5 : 2.7) && v <= 5.5;
}
void logicOutput(C &c, const QString &pinId, bool value)
{
    if (powered(c)) c.drive(pinId, "GND", value ? supply(c) : 0, 50);
}
void warn(C &c, const QString &message)
{
    const auto text = c.definition.name + QStringLiteral(": ") + message;
    if (!c.result.warnings.contains(text)) c.result.warnings.append(text);
}
bool model(const C &c, const char *id) { return c.component.typeId == QLatin1String(id); }
bool motor(const C &c)
{
    return model(c, "dc-motor") || model(c, "gearmotor") || model(c, "encoder-motor") || model(c, "vibration-motor");
}

// Piecewise-linear diode current used for each individual LED segment.
double diode(C &c, const QString &a, const QString &k, double vf = 2.0, bool stamp = true)
{
    const double v = c.relative(a, k);
    if (stamp) {
        if (v > vf) { c.conductance(a, k, .1); c.current(a, k, -.1 * vf); }
        else c.conductance(a, k, 1e-10);
    }
    return v > vf ? (v - vf) / 10.0 : v * 1e-10;
}

// HD44780 DDRAM, the documented command set and real E/RS/RW/data edges.
// The glyph renderer uses the host font; CGRAM bytes are retained for readback.
void lcdReset(C &c)
{
    c.memory.bytes["lcd/ddram"] = QByteArray(128, ' ');
    c.memory.bytes["lcd/cgram"] = QByteArray(64, 0);
    c.memory.numbers["lcd/address"] = 0;
    c.memory.numbers["lcd/cgramSelected"] = 0;
    c.memory.numbers["lcd/increment"] = 1;
    c.memory.numbers["lcd/displayOn"] = 0;
    c.memory.numbers["lcd/fourBit"] = 0;
    c.memory.numbers["lcd/pendingNibble"] = -1;
    c.memory.numbers["lcd/readLow"] = 0;
    c.memory.numbers["lcd/enable"] = 0;
    c.memory.numbers["lcd/shift"] = 0;
}
void lcdByte(C &c, quint8 byte, bool data)
{
    if (!c.memory.bytes.contains("lcd/ddram")) lcdReset(c);
    auto &m = c.memory.numbers;
    if (data) {
        const bool cg = m.value("lcd/cgramSelected") != 0;
        auto &ram = c.memory.bytes[cg ? "lcd/cgram" : "lcd/ddram"];
        int address = int(m.value("lcd/address")) & (cg ? 63 : 127);
        ram[address] = char(byte); address = (address + (m.value("lcd/increment", 1) ? 1 : -1)) & (cg ? 63 : 127);
        m["lcd/address"] = address;
        if (m.value("lcd/entryShift")) m["lcd/shift"] = m.value("lcd/shift") + (m.value("lcd/increment", 1) ? 1 : -1);
    } else if (byte == 1) {
        c.memory.bytes["lcd/ddram"] = QByteArray(128, ' '); m["lcd/address"] = 0; m["lcd/shift"] = 0; m["lcd/cgramSelected"] = 0;
    } else if (byte == 2) {
        m["lcd/address"] = 0; m["lcd/shift"] = 0; m["lcd/cgramSelected"] = 0;
    } else if (byte & 128) {
        m["lcd/address"] = byte & 127; m["lcd/cgramSelected"] = 0;
    } else if (byte & 64) {
        m["lcd/address"] = byte & 63; m["lcd/cgramSelected"] = 1;
    } else if (byte & 32) {
        m["lcd/fourBit"] = !(byte & 16); m["lcd/pendingNibble"] = -1;
    } else if (byte & 16) {
        const int change = (byte & 4) ? -1 : 1;
        if (byte & 8) m["lcd/shift"] = m.value("lcd/shift") + change;
        else m["lcd/address"] = (int(m.value("lcd/address")) + change) & 127;
    } else if (byte & 8) {
        m["lcd/displayOn"] = bool(byte & 4); m["lcd/cursorOn"] = bool(byte & 2); m["lcd/blinkOn"] = bool(byte & 1);
    } else if (byte & 4) {
        m["lcd/increment"] = bool(byte & 2); m["lcd/entryShift"] = bool(byte & 1);
    }
}
void lcdLatch(C &c, bool enable, bool rs, bool rw, quint8 bus)
{
    auto &m = c.memory.numbers;
    if (!c.memory.bytes.contains("lcd/ddram")) lcdReset(c);
    const bool falling = m.value("lcd/enable") != 0 && !enable;
    m["lcd/enable"] = enable;
    if (!falling) return;
    if (rw) {
        const bool four = m.value("lcd/fourBit") != 0;
        const bool complete = !four || m.value("lcd/readLow") != 0;
        if (rs && complete) {
            const bool cg = m.value("lcd/cgramSelected") != 0;
            m["lcd/address"] = (int(m.value("lcd/address")) + (m.value("lcd/increment", 1) ? 1 : -1)) & (cg ? 63 : 127);
        }
        m["lcd/readLow"] = four && !complete;
        return;
    }
    m["lcd/readLow"] = 0;
    if (m.value("lcd/fourBit")) {
        const int nibble = (bus >> 4) & 15;
        const int pending = int(m.value("lcd/pendingNibble", -1));
        if (pending < 0) { m["lcd/pendingNibble"] = nibble; m["lcd/pendingRs"] = rs; }
        else { m["lcd/pendingNibble"] = -1; lcdByte(c, quint8((pending << 4) | nibble), m.value("lcd/pendingRs") != 0); }
    } else lcdByte(c, bus, rs);
}
quint8 lcdRead(C &c, bool data)
{
    const auto &m = c.memory.numbers;
    if (!data) return quint8(int(m.value("lcd/address")) & 127); // Commands complete between sampled bus transfers.
    const bool cg = m.value("lcd/cgramSelected") != 0;
    const auto ram = c.memory.bytes.value(cg ? "lcd/cgram" : "lcd/ddram", QByteArray(cg ? 64 : 128, ' '));
    return quint8(ram[int(m.value("lcd/address")) & (cg ? 63 : 127)]);
}
QString lcdText(C &c)
{
    if (!c.memory.numbers.value("lcd/displayOn")) return QString(16, QLatin1Char(' ')) + '\n' + QString(16, QLatin1Char(' '));
    const auto ram = c.memory.bytes.value("lcd/ddram", QByteArray(128, ' '));
    const int shift = int(c.memory.numbers.value("lcd/shift"));
    QString text;
    for (int row = 0; row < 2; ++row) {
        for (int column = 0; column < 16; ++column) {
            const int index = row * 64 + ((column + shift) % 40 + 40) % 40;
            const quint8 ch = quint8(ram[index]);
            text += ch == 223 ? QChar(0x00b0) : ch < 8 ? QChar(0x2588) : ch >= 32 ? QChar(ch) : QChar(' ');
        }
        if (!row) text += '\n';
    }
    return text;
}

I2cSlaveCallbacks peripheralI2cCallbacks(C &c)
{
    I2cSlaveCallbacks callbacks;
    if (model(c, "lcd-16x2-i2c")) {
        callbacks.write = [&c](quint8 data) {
            c.memory.numbers["lcd/backpack"] = data;
            lcdLatch(c, data & 4, data & 1, data & 2, quint8(data & 0xf0)); return true;
        };
        callbacks.read = [&c]() {
            quint8 data = lcdRead(c, (int(c.memory.numbers.value("lcd/backpack")) & 1) != 0);
            if (c.memory.numbers.value("lcd/readLow")) data = quint8(data << 4);
            return quint8((quint8(c.memory.numbers.value("lcd/backpack", 255)) & 15) | (data & 0xf0));
        };
    } else {
        callbacks.addressed = [&c](bool reading) { c.memory.numbers["ht/first"] = !reading; };
        callbacks.write = [&c](quint8 data) {
            if (!c.memory.bytes.contains("ht/ram")) c.memory.bytes["ht/ram"] = QByteArray(16, 0);
            if (c.memory.numbers.value("ht/first", 1)) {
                c.memory.numbers["ht/first"] = 0;
                if ((data & 0xf0) == 0) c.memory.numbers["ht/pointer"] = data & 15;
                else if ((data & 0xf0) == 0x20) c.memory.numbers["ht/oscillator"] = data & 1;
                else if ((data & 0xf0) == 0x80) { c.memory.numbers["ht/display"] = data & 1; c.memory.numbers["ht/blink"] = (data >> 1) & 3; }
                else if ((data & 0xf0) == 0xe0) c.memory.numbers["ht/brightness"] = data & 15;
            } else {
                const int pointer = int(c.memory.numbers.value("ht/pointer")) & 15;
                c.memory.bytes["ht/ram"][pointer] = char(data); c.memory.numbers["ht/pointer"] = (pointer + 1) & 15;
            }
            return true;
        };
        callbacks.read = [&c]() {
            const int pointer = int(c.memory.numbers.value("ht/pointer")) & 15;
            const auto ram = c.memory.bytes.value("ht/ram", QByteArray(16, 0)); c.memory.numbers["ht/pointer"] = (pointer + 1) & 15;
            return quint8(ram[pointer]);
        };
    }
    return callbacks;
}

int segmentCharacter(int mask)
{
    static const int masks[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    for (int i = 0; i < 10; ++i) if ((mask & 127) == masks[i]) return '0' + i;
    return (mask & 127) == 0 ? ' ' : (mask & 127) == 0x40 ? '-' : '?';
}
constexpr double NecRepeatPeriod = .110;
constexpr double NecFullDuration = .0680625;
constexpr double NecRepeatDuration = .0118125;
struct NecPress { quint8 address = 0, command = 0; double time = 0; };
struct NecTransmission {
    bool down = false, repeat = false;
    quint8 inputAddress = 0, inputCommand = 0, address = 0, command = 0;
    double start = -1;
    QList<NecPress> pending;
};
// NEC timings follow Renesas AN-1184 and Arduino-IRremote ir_NEC.hpp.
// A press sends one complete frame; holding sends the short repeat frame every
// 110ms. The optical carrier is intentionally not part of the electrical net.
bool necMark(double t, quint8 address, quint8 command, bool repeat, CircuitResult *schedule)
{
    if (t < 0) return false;
    auto edge=[&](double after,bool value){if(schedule)schedule->scheduleInput(after);return value;};
    if (t < .009) return edge(.009-t,true);
    t -= .009;
    const double headerSpace = repeat ? .00225 : .0045;
    if (t < headerSpace) return edge(headerSpace-t,false);
    t -= headerSpace;
    if (repeat) return t<.0005625 && edge(.0005625-t,true);
    const quint32 data = quint32(address) | (quint32(quint8(~address)) << 8) |
                         (quint32(command) << 16) | (quint32(quint8(~command)) << 24);
    for (int i = 0; i < 32; ++i) {
        if (t < .0005625) return edge(.0005625-t,true);
        t -= .0005625;
        const double space = data & (quint32(1) << i) ? .0016875 : .0005625;
        if (t < space) return edge(space-t,false);
        t -= space;
    }
    return t<.0005625 && edge(.0005625-t,true);
}
NecTransmission necTransmission(const CircuitModelMemory &memory, const QString &key,
                                const QJsonObject &parameters, double now)
{
    NecTransmission state;
    const auto &m = memory.numbers;
    state.down = m.value(key + "down") != 0;
    state.inputAddress = quint8(m.value(key + "inputAddress")); state.inputCommand = quint8(m.value(key + "inputCommand"));
    state.address = quint8(m.value(key + "address")); state.command = quint8(m.value(key + "command"));
    state.repeat = m.value(key + "repeat") != 0; state.start = m.value(key + "start", -1);
    const auto queued = memory.bytes.value(key + "pending");
    if (!queued.isEmpty()) {
        QDataStream stream(queued);
        // Internal state is bounded even if many UI events arrive in one frame.
        for (int count = 0; !stream.atEnd() && count < 16; ++count) {
            NecPress press; stream >> press.address >> press.command >> press.time;
            if (stream.status() == QDataStream::Ok) state.pending.append(press);
        }
    }
    const bool down = parameters.value("transmitting").toBool(false);
    const quint8 address = quint8(parameters.value("address").toInt(0));
    const quint8 command = quint8(parameters.value("command").toInt(0x45));
    if (down && (!state.down || address != state.inputAddress || command != state.inputCommand)) {
        if (state.pending.size() == 16) state.pending.removeLast();
        state.pending.append({address, command, now});
    }
    state.down = down; state.inputAddress = address; state.inputCommand = command;
    const double ready = state.start < 0 ? now : state.start + NecRepeatPeriod;
    if (now + 1e-12 >= ready) {
        if (!state.pending.isEmpty()) {
            const auto press = state.pending.takeFirst();
            state.start = std::max(ready, press.time); state.address = press.address; state.command = press.command;
            state.repeat = false;
        } else if (down && state.start >= 0) {
            const double periods = std::max(1.0, std::floor((now - state.start + 1e-12) / NecRepeatPeriod));
            state.start += periods * NecRepeatPeriod; state.repeat = true;
        }
    }
    return state;
}
bool necActive(const NecTransmission &state, double now)
{
    return state.start >= 0 && now >= state.start &&
        now < state.start + (state.repeat ? NecRepeatDuration : NecFullDuration);
}
void commitNec(CircuitModelMemory &memory, const QString &key, const NecTransmission &state)
{
    auto &m = memory.numbers;
    m[key + "down"] = state.down; m[key + "inputAddress"] = state.inputAddress; m[key + "inputCommand"] = state.inputCommand;
    m[key + "address"] = state.address; m[key + "command"] = state.command;
    m[key + "repeat"] = state.repeat; m[key + "start"] = state.start;
    if (state.pending.isEmpty()) memory.bytes.remove(key + "pending");
    else {
        QByteArray queued; QDataStream stream(&queued, QIODevice::WriteOnly);
        for (const auto &press : state.pending) stream << press.address << press.command << press.time;
        memory.bytes[key + "pending"] = queued;
    }
}
bool remoteSignal(C &c, bool commit = false)
{
    bool mark = c.flag("active");
    if (!c.document) return mark;
    for (const auto &part : c.document->components) if (part.typeId == "ir-remote") {
        // Each receiver projects the same independent optical transmitter from
        // the committed UI edges. Newton stamps only project; update commits.
        const QString key = QStringLiteral("ir/remote:") + part.id + '/';
        const auto state = necTransmission(c.memory, key, part.parameters, c.time);
        mark |= necActive(state, c.time) && necMark(c.time - state.start, state.address, state.command, state.repeat, commit?&c.result:nullptr);
        if(commit&&(state.down||!state.pending.isEmpty()))c.result.scheduleInput(state.start+NecRepeatPeriod-c.time);
        if (commit) commitNec(c.memory, key, state);
    }
    return mark;
}
}

void configurePeripheralModels(QList<ComponentDefinition> &entries)
{
    const QString input = QStringLiteral("Входы"), output = QStringLiteral("Выходы");
    {
        auto &d = configure(entries, "slide-switch", QStringLiteral("Ползунковый переключатель"), input, {{"position", 0}}, true);
        bottomPins(d, {{"a", QStringLiteral("Контакт 1")}, {"common", QStringLiteral("Общий контакт")}, {"b", QStringLiteral("Контакт 2")}});
        d.status = QStringLiteral("Общий контакт соединяется с выбранной стороной; сопротивление контакта 0,05 Ом");
    }
    for (int count : {2, 4, 6}) {
        const int sections = count == 2 ? 1 : count; // Supplied red artwork has one actuator/two contacts.
        auto &d = configure(entries, QStringLiteral("dip-switch-%1").arg(count), sections == 1 ? QStringLiteral("Односекционный DIP-переключатель") : QStringLiteral("DIP-переключатель ×%1").arg(sections), input, {{"switches", ""}}, true);
        const auto center = ComponentAppearance::bounds(d.id).center();
        for (int n = 0; n < sections; ++n) {
            const double x = center.x() + (n - (sections - 1) * .5) * 10;
            d.pins.append({QStringLiteral("a%1").arg(n + 1), QStringLiteral("Секция %1, контакт A").arg(n + 1), {x, center.y() - 15}});
            d.pins.append({QStringLiteral("b%1").arg(n + 1), QStringLiteral("Секция %1, контакт B").arg(n + 1), {x, center.y() + 15}});
        }
        d.status = QStringLiteral("Независимые пары контактов; перечисли включённые секции через запятую");
    }
    {
        auto &d = configure(entries, "photodiode", QStringLiteral("Фотодиод"), input, {{"illuminance", 500.0}, {"_sensitivity", 0.00000002}}, true);
        bottomPins(d, {{"n", QStringLiteral("Катод −")}, {"p", QStringLiteral("Анод +")}});
        d.status = QStringLiteral("Фототок от освещённости, прямая диодная ветвь; без точной спектральной характеристики");
    }
    {
        auto &d = configure(entries, "light-sensor", QStringLiteral("Фототранзистор"), input, {{"illuminance", 500.0}, {"_sensitivity", 0.000002}}, true);
        bottomPins(d, {{"C", QStringLiteral("Коллектор C")}, {"E", QStringLiteral("Эмиттер E")}});
        d.status = QStringLiteral("Освещённость управляет током коллектора; насыщение ограничивается напряжением C–E");
    }
    {
        auto &d = configure(entries, "impact-sensor", QStringLiteral("Датчик усилия"), input, {{"force", 0.0}}, true);
        bottomPins(d, {{"a", "1"}, {"b", "2"}});
        d.status = QStringLiteral("Резистивная учебная модель датчика усилия; сопротивление уменьшается при нажатии");
    }
    {
        auto &d = configure(entries, "ir-receiver", QStringLiteral("ИК-приёмник"), input, {{"active", false}}, true);
        bottomPins(d, {{"OUT", QStringLiteral("Выход, активный LOW")}, {"GND", "GND"}, {"VCC", QStringLiteral("Питание +")}});
        d.status = QStringLiteral("Демодулированный NEC-сигнал от пульта; требуется шаг, различающий импульсы 562,5 мкс");
    }
    {
        auto &d = configure(entries, "ultrasonic-three-pin", QStringLiteral("Ультразвуковой датчик PING"), input, {{"distance", 100.0}}, true);
        const auto r = ComponentAppearance::bounds(d.id);
        const double middle = r.left() + r.width() * .47;
        d.pins = {{"GND", "GND", {middle - 10, r.bottom()}}, {"VCC", "+5 V", {middle, r.bottom()}}, {"SIG", QStringLiteral("Сигнал запуска и эха"), {middle + 10, r.bottom()}}};
        d.status = QStringLiteral("Один SIG: импульс запуска и эхо 58,3 мкс/см; точность ограничена шагом расчёта");
    }
    {
        auto &d = configure(entries, "pir", QStringLiteral("PIR-датчик движения"), input, {{"motion", false}}, true);
        bottomPins(d, {{"VCC", QStringLiteral("Питание +")}, {"OUT", QStringLiteral("Обнаружено движение")}, {"GND", "GND"}});
    }
    {
        auto &d = configure(entries, "soil-moisture", QStringLiteral("Датчик влажности почвы"), input, {{"moisture", 50.0}}, false);
        pin(d, "VCC", QStringLiteral("Питание +"), .22, .06); pin(d, "GND", "GND", .5, .06); pin(d, "OUT", QStringLiteral("Аналоговый выход"), .78, .06);
        d.status = QStringLiteral("Нормированный аналоговый выход 0…VCC по влажности 0…100%; не калибровка реальной почвы");
    }
    {
        auto &d = configure(entries, "temperature-tmp36", QStringLiteral("Датчик температуры TMP36"), input, {{"temperature", 25.0}}, true);
        bottomPins(d, {{"VCC", QStringLiteral("Питание 2,7…5,5 В")}, {"OUT", QStringLiteral("Выход: 500 мВ + 10 мВ/°C")}, {"GND", "GND"}});
        d.status = QStringLiteral("TMP36: 500 мВ при 0 °C, 10 мВ/°C; питание 2,7…5,5 В");
    }
    {
        auto &d = configure(entries, "gas-sensor", QStringLiteral("Датчик газа MQ-2"), input, {{"gasResistance", 10000.0}}, false);
        const auto center = ComponentAppearance::bounds(d.id).center();
        const QStringList ids{"A1", "H1", "B1", "A2", "H2", "B2"};
        for (int n = 0; n < 6; ++n) d.pins.append({ids[n], ids[n].startsWith('H') ? QStringLiteral("Нагреватель ") + ids[n] : QStringLiteral("Электрод ") + ids[n],
            {center.x() + (n % 3 - 1) * 20, center.y() + (n < 3 ? -40 : 40)}});
        d.status = QStringLiteral("Нагреватель 30 Ом, пары A и B; чувствительное сопротивление задаётся вручную, без выдуманной калибровки ppm");
    }
    {
        auto &d = configure(entries, "keypad-4x4", QStringLiteral("Клавиатура 4×4"), input, {{"pressedKey", ""}}, false);
        for (int i = 0; i < 8; ++i) pin(d, i < 4 ? QStringLiteral("R%1").arg(i + 1) : QStringLiteral("C%1").arg(i - 3),
            i < 4 ? QStringLiteral("Строка %1").arg(i + 1) : QStringLiteral("Столбец %1").arg(i - 3), .37 + i * .036, .98);
        d.status = QStringLiteral("Нажатая клавиша соединяет соответствующие строку и столбец; поддерживается сканирование Keypad");
    }
    {
        auto &d = configure(entries, "led-rgb", QStringLiteral("RGB-светодиод"), output, {{"commonAnode", false}, {"forwardVoltage", 2.0}}, true);
        bottomPins(d, {{"R", QStringLiteral("Красный R")}, {"COM", QStringLiteral("Общий вывод")}, {"G", QStringLiteral("Зелёный G")}, {"B", QStringLiteral("Синий B")}});
        d.status = QStringLiteral("Три независимые светодиодные ветви; общий катод или анод, для каждого канала нужен резистор");
    }
    {
        auto &d = configure(entries, "lamp", QStringLiteral("Лампа"), output, {{"nominalVoltage", 6.0}, {"power", 1.0}}, false);
        bottomPins(d, {{"p", "1"}, {"n", "2"}}, false);
        d.status = QStringLiteral("Яркость по мощности; учебная модель перегорания при перегрузке");
    }
    for (const QString &id : QStringList{"vibration-motor", "dc-motor", "gearmotor", "encoder-motor"}) {
        const bool gear = id == "gearmotor", encoder = id == "encoder-motor";
        const QString name = id == "vibration-motor" ? QStringLiteral("Вибропривод") : gear ? QStringLiteral("Мотор-редуктор") : encoder ? QStringLiteral("Двигатель с энкодером") : QStringLiteral("Двигатель постоянного тока");
        auto &d = configure(entries, id, name, output,
            {{"nominalVoltage", 6.0}, {"windingResistance", 20.0}, {"noLoadRpm", gear ? 200.0 : 3000.0}, {"timeConstant", .1}, {"encoderPulses", 20}}, false);
        if (encoder) {
            const QStringList ids{"p", "n", "VCC", "GND", "A", "B"};
            const QStringList labels{QStringLiteral("Двигатель +"), QStringLiteral("Двигатель −"), QStringLiteral("Питание энкодера"), "GND", QStringLiteral("Энкодер A"), QStringLiteral("Энкодер B")};
            for (int i = 0; i < 6; ++i) pin(d, ids[i], labels[i], .08 + i * .166, .95);
        } else bottomPins(d, {{"p", QStringLiteral("Двигатель +")}, {"n", QStringLiteral("Двигатель −")}}, false);
        d.status = QStringLiteral("Обмотка, противо-ЭДС и разгон; обороты по напряжению, без механической нагрузки") + (encoder ? QStringLiteral("; квадратурные A/B при питании энкодера") : QString());
    }
    {
        auto &d = configure(entries, "micro-servo", QStringLiteral("Микросервопривод"), output, {{"minimumPulse", 1000.0}, {"maximumPulse", 2000.0}}, false);
        pin(d, "GND", "GND", .25, .02); pin(d, "VCC", QStringLiteral("Питание +5 В"), .5, .02); pin(d, "SIG", QStringLiteral("Управляющий импульс"), .75, .02);
        d.status = QStringLiteral("Положение по длительности реального импульса SIG; 1000…2000 мкс = 0…180°, без нагрузки");
    }
    {
        auto &d = configure(entries, "piezo", QStringLiteral("Пьезоэлемент"), output, {}, true);
        bottomPins(d, {{"p", "+"}, {"n", "−"}});
        d.status = QStringLiteral("Высокоомная нагрузка; частота реального сигнала отображается числом, звук в этой модели не воспроизводится");
    }
    {
        auto &d = configure(entries, "ir-remote", QStringLiteral("ИК-пульт"), output, {{"transmitting", false}, {"address", 0}, {"command", 69}}, false);
        d.status = QStringLiteral("Оптический источник NEC: адрес и код кнопки, удержание повторяет полный кадр; электрических выводов нет");
    }
    {
        auto &d = configure(entries, "seven-segment", QStringLiteral("Семисегментный индикатор"), output, {{"commonAnode", false}, {"forwardVoltage", 2.0}}, true);
        // Ten-pin generic display, viewed from the front. Two common terminals.
        const QStringList lower{"e", "d", "COM1", "c", "dp"}, upper{"g", "f", "COM2", "a", "b"};
        const auto center = ComponentAppearance::bounds(d.id).center();
        for (int i = 0; i < 5; ++i) {
            d.pins.append({lower[i], lower[i].startsWith("COM") ? QStringLiteral("Общий вывод") : QStringLiteral("Сегмент ") + lower[i], {center.x() + (i - 2) * 10, center.y() + 30}});
            d.pins.append({upper[i], upper[i].startsWith("COM") ? QStringLiteral("Общий вывод") : QStringLiteral("Сегмент ") + upper[i], {center.x() + (i - 2) * 10, center.y() - 30}});
        }
        d.status = QStringLiteral("Семь LED-сегментов и точка, два общих контакта; общий катод или анод");
    }
    {
        auto &d = configure(entries, "seven-segment-four", QStringLiteral("Четырёхразрядный индикатор HT16K33"), output,
            {{"address", 112}, {"_i2cSda", "SDA"}, {"_i2cScl", "SCL"}, {"_i2cVcc", "VCC"}, {"_i2cGround", "GND"}}, false);
        pin(d, "VCC", QStringLiteral("Питание +5 В"), .414, .04); pin(d, "GND", "GND", .464, .04); pin(d, "SDA", "SDA", .514, .04); pin(d, "SCL", "SCL", .564, .04);
        d.status = QStringLiteral("HT16K33 I²C: адрес 0x70, RAM и команды включения/яркости; необходим захват каждого фронта шины");
    }
    {
        auto &d = configure(entries, "lcd-16x2", QStringLiteral("LCD 16×2"), output, {}, false);
        const QStringList ids{"VSS", "VDD", "VO", "RS", "RW", "E", "D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", "A", "K"};
        const QStringList labels{"GND", "+5 V", QStringLiteral("Контраст VO"), QStringLiteral("Команда/данные RS"), QStringLiteral("Чтение/запись RW"), QStringLiteral("Строб E"), "D0", "D1", "D2", "D3", "D4", "D5", "D6", "D7", QStringLiteral("Подсветка +"), QStringLiteral("Подсветка −")};
        for (int i = 0; i < 16; ++i) pin(d, ids[i], labels[i], .09 + i * .0313, .035);
        d.status = QStringLiteral("HD44780: реальные E/RS/RW и 4/8 бит, DDRAM/CGRAM; точная форма символов и длительность busy не моделируются");
    }
    {
        auto &d = configure(entries, "lcd-16x2-i2c", QStringLiteral("LCD 16×2 с I²C-переходником"), output,
            {{"address", 39}, {"_i2cSda", "SDA"}, {"_i2cScl", "SCL"}, {"_i2cVcc", "VCC"}, {"_i2cGround", "GND"}}, false);
        pin(d, "GND", "GND", .005, .20); pin(d, "VCC", "+5 V", .005, .27); pin(d, "SDA", "SDA", .005, .34); pin(d, "SCL", "SCL", .005, .41);
        d.status = QStringLiteral("PCF8574 backpack 0x27: P0 RS, P1 RW, P2 E, P3 подсветка, P4…P7 D4…D7; захват каждого фронта I²C");
    }
    for (const QString &id : QStringList{"microbit", "microbit-breakout"}) {
        QJsonObject defaults{{"usbPowered", true}};
        const QList<int> available = id == "microbit" ? QList<int>{0, 1, 2}
            : QList<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 19, 20};
        for (int n : available) defaults[QStringLiteral("output%1").arg(n)] = -1;
        auto &d = configure(entries, id, id == "microbit" ? QStringLiteral("micro:bit — ручное управление выводами") : QStringLiteral("micro:bit с переходником — ручное управление выводами"), QStringLiteral("Платы"), defaults, false);
        if (id == "microbit") {
            pin(d, "P0", "P0", .075, .965); pin(d, "P1", "P1", .272, .965); pin(d, "P2", "P2", .5, .965); pin(d, "3V", "3V", .725, .965); pin(d, "GND", "GND", .925, .965);
        } else {
            pin(d, "GND", "GND", 48.0 / 350, 300.0 / 315);
            pin(d, "GND2", "GND", 60.0 / 350, 300.0 / 315);
            pin(d, "3V", "3V", 72.0 / 350, 300.0 / 315);
            for (int i = 0; i < available.size(); ++i) pin(d, QStringLiteral("P%1").arg(available[i]), QStringLiteral("P%1").arg(available[i]), (84.0 + i * 12) / 350, 300.0 / 315);
        }
        d.status = QStringLiteral("Ручная плата выводов 3 В: −1 = вход, 0/1 = выход. ARM-прошивка micro:bit здесь не исполняется");
    }
    {
        QJsonObject defaults{{"powerPin", 8}, {"groundPin", 4}};
        for (int n = 1; n <= 8; ++n) defaults[QStringLiteral("output%1").arg(n)] = -1;
        auto &d = configure(entries, "attiny-unspecified", QStringLiteral("ATtiny — ручная проверка 8 выводов"), QStringLiteral("Платы"), defaults, true);
        const auto center = ComponentAppearance::bounds(d.id).center();
        for (int n = 1; n <= 4; ++n) {
            d.pins.append({QString::number(n), QStringLiteral("Вывод %1").arg(n), {center.x() + (n - 2.5) * 10, center.y() + 15}});
            d.pins.append({QString::number(9 - n), QStringLiteral("Вывод %1").arg(9 - n), {center.x() + (n - 2.5) * 10, center.y() - 15}});
        }
        d.status = QStringLiteral("Маркировка ATtiny не задана: только ручная проверка выводов. Питание/земля выбираются явно; прошивка не исполняется");
    }
}

bool stampPeripheralModel(C &c)
{
    if (!c.definition.model.startsWith("peripheral-")) return false;
    if (model(c, "slide-switch")) {
        const int side = int(parameter(c, "position", 0, 0, 1)); c.resistor("common", side ? "b" : "a", .05);
    } else if (c.component.typeId.startsWith("dip-switch-")) {
        auto active = c.parameters.value("switches").toString().split(',', Qt::SkipEmptyParts);
        for (auto &section : active) section = section.trimmed();
        const int count = c.component.typeId == QLatin1String("dip-switch-2") ? 1 : c.component.typeId.section('-', -1).toInt();
        for (int n = 1; n <= count; ++n) if (active.contains(QString::number(n))) c.resistor(QStringLiteral("a%1").arg(n), QStringLiteral("b%1").arg(n), .05);
    } else if (model(c, "photodiode")) {
        diode(c, "p", "n", .7);
        c.current("n", "p", parameter(c, "illuminance", 500, 0, 1e7) * parameter(c, "_sensitivity", 2e-8, 0, 1));
    } else if (model(c, "light-sensor")) {
        const double photo = parameter(c, "illuminance", 500, 0, 1e7) * parameter(c, "_sensitivity", 2e-6, 0, 1);
        // Smoothly approaches the photocurrent above saturation, no source of power.
        const double v = std::max(0.0, c.relative("C", "E"));
        const double g = photo / std::max(.1, v);
        c.conductance("C", "E", std::max(1e-10, g));
    } else if (model(c, "impact-sensor")) {
        const double force = parameter(c, "force", 0, 0, 1000); c.resistor("a", "b", force <= 0 ? 1e7 : std::clamp(100000.0 / force, 100.0, 1e7));
    } else if (model(c, "pir")) {
        c.resistor("VCC", "GND", 10000); logicOutput(c, "OUT", c.flag("motion"));
    } else if (model(c, "soil-moisture")) {
        c.resistor("VCC", "GND", 5000);
        const double moisture = parameter(c, "moisture", 50, 0, 100);
        if (powered(c)) c.drive("OUT", "GND", supply(c) * moisture / 100, 1000);
    } else if (model(c, "temperature-tmp36")) {
        const double t = parameter(c, "temperature", 25, -40, 125), v = supply(c);
        c.resistor("VCC", "GND", 100000);
        if (v >= 2.7 && v <= 5.5) c.drive("OUT", "GND", .5 + .01 * t, 1);
    } else if (model(c, "gas-sensor")) {
        c.resistor("H1", "H2", 30); c.resistor("A1", "A2", .01); c.resistor("B1", "B2", .01);
        if (std::abs(c.relative("H1", "H2")) >= 4.5) c.resistor("A1", "B1", parameter(c, "gasResistance", 10000, 100, 1e8));
        else c.resistor("A1", "B1", 1e9);
    } else if (model(c, "ir-receiver")) {
        c.resistor("VCC", "GND", 10000); logicOutput(c, "OUT", !remoteSignal(c));
    } else if (model(c, "ultrasonic-three-pin")) {
        c.resistor("VCC", "GND", 166.7);
        const double start = c.memory.numbers.value("ping/start", -1), end = c.memory.numbers.value("ping/end", -1);
        if (powered(c, 4.5) && start >= 0 && c.time >= start && c.time < end) c.drive("SIG", "GND", supply(c), 50);
        else if (powered(c, 4.5) && end >= 0 && c.time >= end && c.time < end + .0002) c.drive("SIG", "GND", 0, 50);
    } else if (model(c, "keypad-4x4")) {
        const QString selected = c.parameters.value("pressedKey").toString().toUpper();
        const QString keys = QStringLiteral("123A456B789C*0#D");
        const int index = selected.size() == 1 ? keys.indexOf(selected[0]) : -1;
        if (index >= 0) c.resistor(QStringLiteral("R%1").arg(index / 4 + 1), QStringLiteral("C%1").arg(index % 4 + 1), .05);
    } else if (model(c, "led-rgb")) {
        const double vf = parameter(c, "forwardVoltage", 2, 0, 10);
        for (const auto &p : QStringList{"R", "G", "B"}) diode(c, c.flag("commonAnode") ? QStringLiteral("COM") : p, c.flag("commonAnode") ? p : QStringLiteral("COM"), vf);
    } else if (model(c, "lamp")) {
        const double v = parameter(c, "nominalVoltage", 6, .1, 1000), watts = parameter(c, "power", 1, .001, 100000); c.resistor("p", "n", v * v / watts);
    } else if (motor(c)) {
        const double nominal = parameter(c, "nominalVoltage", 6, .1, 1000), rpm = parameter(c, "noLoadRpm", 3000, 1, 1e7), resistance = parameter(c, "windingResistance", 20, .01, 1e9);
        c.drive("p", "n", nominal * c.memory.numbers.value("motor/rpm") / rpm * .9, resistance);
        if (model(c, "encoder-motor") && powered(c)) {
            const double phase = c.memory.numbers.value("motor/phase");
            logicOutput(c, "A", std::fmod(phase + 1000000, 1.0) < .5);
            logicOutput(c, "B", std::fmod(phase + 1000000.25, 1.0) < .5);
        }
    } else if (model(c, "micro-servo")) {
        c.resistor("VCC", "GND", 1000); c.resistor("SIG", "GND", 1e6);
    } else if (model(c, "piezo")) c.resistor("p", "n", 1e6);
    else if (model(c, "seven-segment")) {
        c.resistor("COM1", "COM2", .01);
        const double vf = parameter(c, "forwardVoltage", 2, 0, 10);
        for (const auto &p : QStringList{"a", "b", "c", "d", "e", "f", "g", "dp"}) diode(c, c.flag("commonAnode") ? QStringLiteral("COM1") : p, c.flag("commonAnode") ? p : QStringLiteral("COM1"), vf);
    } else if (model(c, "lcd-16x2")) {
        c.resistor("VDD", "VSS", 10000); c.resistor("A", "K", 100);
        const double v = c.relative("VDD", "VSS");
        if (v >= 2.7 && v <= 5.5 && c.high("RW", "VSS", v) && c.high("E", "VSS", v)) {
            quint8 value = lcdRead(c, c.high("RS", "VSS", v));
            const bool four = c.memory.numbers.value("lcd/fourBit") != 0;
            if (four && c.memory.numbers.value("lcd/readLow")) value = quint8(value << 4);
            for (int n = four ? 4 : 0; n < 8; ++n) c.drive(QStringLiteral("D%1").arg(n), "VSS", value & (1 << n) ? v : 0, 100);
        }
    } else if (model(c, "lcd-16x2-i2c") || model(c, "seven-segment-four")) {
        c.resistor("VCC", "GND", 10000); c.resistor("SDA", "VCC", 4700); c.resistor("SCL", "VCC", 4700);
        if (i2cPowered(c) && i2cSlavePullsLow(c.memory)) c.resistor("SDA", "GND", .05);
    } else if (model(c, "microbit") || model(c, "microbit-breakout")) {
        if (c.hasPin("GND2")) c.resistor("GND", "GND2", .01);
        if (c.flag("usbPowered", true)) c.drive("3V", "GND", 3.0, .2);
        const double v = c.relative("3V", "GND");
        if (v >= 2.5 && v <= 3.6) for (int n = 0; n <= 20; ++n) {
            const int setting = int(parameter(c, qPrintable(QStringLiteral("output%1").arg(n)), -1, -1, 1));
            if (setting >= 0) c.drive(QStringLiteral("P%1").arg(n), "GND", setting ? v : 0, 25);
        }
    } else if (model(c, "attiny-unspecified")) {
        const int vpin = int(parameter(c, "powerPin", 8, 1, 8)), gpin = int(parameter(c, "groundPin", 4, 1, 8));
        const double v = c.relative(QString::number(vpin), QString::number(gpin));
        if (vpin == gpin) c.result.error = QStringLiteral("У ручной платы ATtiny питание и земля должны быть разными выводами.");
        if (v >= 1.8 && v <= 5.5) for (int n = 1; n <= 8; ++n) if (n != vpin && n != gpin) {
            const int setting = int(parameter(c, qPrintable(QStringLiteral("output%1").arg(n)), -1, -1, 1));
            if (setting >= 0) c.drive(QString::number(n), QString::number(gpin), setting ? v : 0, 25);
        }
    }
    return true;
}

void updatePeripheralModel(C &c)
{
    if (!c.definition.model.startsWith("peripheral-")) return;
    const auto id = c.component.id;
    auto &m = c.memory.numbers;
    if (model(c, "led-rgb")) {
        double total = 0, brightness = 0;
        for (const auto &p : QStringList{"R", "G", "B"}) {
            const double amps = diode(c, c.flag("commonAnode") ? QStringLiteral("COM") : p, c.flag("commonAnode") ? p : QStringLiteral("COM"), c.number("forwardVoltage", 2), false);
            c.result.currents[id + "/" + p.toLower()] = amps;
            c.result.states[id + "/" + p.toLower()] = std::clamp(amps / .02, 0.0, 1.0); total += amps; brightness = std::max(brightness, c.result.states[id + "/" + p.toLower()]);
            if (amps > .04) warn(c, QStringLiteral("канал %1: ток выше 40 мА; нужен ограничивающий резистор").arg(p));
        }
        c.result.currents[id] = total; c.result.states[id] = brightness;
    } else if (model(c, "lamp")) {
        const double voltage = c.relative("p", "n"), nominal = c.number("nominalVoltage", 6), watts = c.number("power", 1);
        c.result.currents[id] = voltage * watts / (nominal * nominal);
        c.result.states[id] = std::clamp(voltage * voltage / (nominal * nominal), 0.0, 1.0);
    } else if (motor(c)) {
        const double voltage = c.relative("p", "n"), nominal = c.number("nominalVoltage", 6), rpm0 = c.number("noLoadRpm", 3000), resistance = c.number("windingResistance", 20);
        const double target = voltage / nominal * rpm0;
        const double oldRpm = m.value("motor/rpm"), tau = parameter(c, "timeConstant", .1, .000001, 1000);
        const double rpm = c.dt > 0 ? oldRpm + (target - oldRpm) * (1 - std::exp(-c.dt / tau)) : oldRpm;
        c.result.currents[id] = (voltage - nominal * oldRpm / rpm0 * .9) / resistance;
        m["motor/rpm"] = rpm;
        // A separate physical shaft angle is integrated once per committed
        // model step. Encoder pulse phase below deliberately keeps its own
        // established timing and must not become a presentation clock.
        double shaftAngle = std::fmod(m.value("motor/shaftAngleDegrees") + rpm * c.dt * 6.0, 360.0);
        if (shaftAngle < 0) shaftAngle += 360.0;
        m["motor/shaftAngleDegrees"] = shaftAngle;
        c.result.states[id + "/shaftAngleDegrees"] = shaftAngle;
        double encoderPhase = std::fmod(m.value("motor/phase") + rpm * c.dt / 60.0 * parameter(c, "encoderPulses", 20, 1, 100000), 1.0);
        if (encoderPhase < 0) encoderPhase += 1.0;
        m["motor/phase"] = encoderPhase;
        if(model(c,"encoder-motor")&&powered(c)){
            const double rate=std::abs(rpm)*parameter(c,"encoderPulses",20,1,100000)/60;
            if(rate>0)c.result.scheduleInput(std::clamp(.125/rate,.000020,.001));
            else if(std::abs(c.relative("p","n"))>.001)c.result.scheduleInput(.000020);
        }
        c.result.states[id] = rpm; c.result.texts[id] = QString::number(rpm, 'f', 0) + QStringLiteral(" об/мин");
    } else if (model(c, "micro-servo")) {
        if (powered(c, 4)) {
            const bool high = c.high("SIG", "GND", supply(c));
            if (high && !m.value("servo/high")) m["servo/rise"] = c.time;
            if (!high && m.value("servo/high")) {
                const double width = (c.time - m.value("servo/rise")) * 1e6;
                const double minimum = parameter(c, "minimumPulse", 1000, 100, 10000), maximum = parameter(c, "maximumPulse", 2000, minimum + 1, 20000);
                if (width >= minimum * .5 && width <= maximum * 1.5) m["servo/angle"] = std::clamp((width - minimum) / (maximum - minimum) * 180, 0.0, 180.0);
            }
            m["servo/high"] = high;
        } else { m["servo/high"] = 0; }
        c.result.states[id] = m.value("servo/angle", 90); c.result.texts[id] = QString::number(c.result.states[id], 'f', 0) + QChar(0x00b0);
    } else if (model(c, "piezo")) {
        const bool high = c.relative("p", "n") > .5;
        if (high && !m.value("piezo/high")) {
            if (m.contains("piezo/rise") && c.time > m.value("piezo/rise")) m["piezo/frequency"] = 1.0 / (c.time - m.value("piezo/rise"));
            m["piezo/rise"] = c.time;
        }
        if (c.time - m.value("piezo/rise", -1) > .25) m["piezo/frequency"] = 0;
        m["piezo/high"] = high; c.result.states[id] = m.value("piezo/frequency");
        c.result.texts[id] = QString::number(c.result.states[id], 'f', 0) + QStringLiteral(" Гц");
    } else if (model(c, "ir-receiver")) {
        remoteSignal(c, true);
        c.result.states[id] = powered(c) && !c.high("OUT", "GND", supply(c)) ? 1 : 0;
    } else if (model(c, "ultrasonic-three-pin")) {
        const bool high = c.high("SIG", "GND", 5);
        const bool echoActive = c.time >= m.value("ping/start", 1e20) && c.time < m.value("ping/end", -1);
        const bool wasResponding = m.value("ping/responding") != 0;
        if (wasResponding && c.time >= m.value("ping/start", 1e20)) {
            m["ping/high"] = 0;
            if (c.time >= m.value("ping/end", -1) + .0002) m["ping/responding"] = 0;
            else c.result.scheduleInput(m.value("ping/end")+(echoActive?0:.0002)-c.time);
            c.result.states[id] = echoActive ? 1 : 0;
            return;
        }
        if (powered(c, 4.5) && !echoActive) {
            if (high && !m.value("ping/high")) m["ping/triggerRise"] = c.time;
            if (!high && m.value("ping/high") && c.time - m.value("ping/triggerRise") >= .000002 && c.time - m.value("ping/end", -1) >= .0002) {
                const double distance = parameter(c, "distance", 100, 2, 300);
                m["ping/start"] = c.time + .00075; m["ping/end"] = m.value("ping/start") + distance * .0000583;
                m["ping/responding"] = 1;
            }
        }
        if(m.value("ping/responding"))c.result.scheduleInput(m.value("ping/start")-c.time);
        m["ping/high"] = high; c.result.states[id] = echoActive ? 1 : 0;
    } else if (model(c, "seven-segment")) {
        int mask = 0; double total = 0; int bit = 0;
        for (const auto &p : QStringList{"a", "b", "c", "d", "e", "f", "g", "dp"}) {
            const double amps = diode(c, c.flag("commonAnode") ? QStringLiteral("COM1") : p, c.flag("commonAnode") ? p : QStringLiteral("COM1"), c.number("forwardVoltage", 2), false);
            if (amps > .0001) mask |= 1 << bit;
            total += amps; ++bit;
            if (amps > .04) warn(c, QStringLiteral("ток сегмента %1 выше 40 мА").arg(p));
        }
        c.result.states[id] = mask; c.result.currents[id] = total;
    } else if (model(c, "lcd-16x2")) {
        const double v = c.relative("VDD", "VSS");
        if (v >= 2.7 && v <= 5.5) {
            quint8 bus = 0; for (int n = 0; n < 8; ++n) if (c.high(QStringLiteral("D%1").arg(n), "VSS", v)) bus |= quint8(1 << n);
            lcdLatch(c, c.high("E", "VSS", v), c.high("RS", "VSS", v), c.high("RW", "VSS", v), bus);
            c.result.texts[id] = lcdText(c); c.result.states[id] = m.value("lcd/displayOn");
        } else { c.result.texts[id] = QString(); c.result.states[id] = 0; if (m.value("lcd/powered")) lcdReset(c); }
        m["lcd/powered"] = v >= 2.7 && v <= 5.5;
    } else if (model(c, "lcd-16x2-i2c") || model(c, "seven-segment-four")) {
        if (!i2cPowered(c)) {
            resetI2cSlave(c.memory);
            if (m.value("i2cDevice/powered")) {
                if (model(c, "lcd-16x2-i2c")) lcdReset(c);
                else {
                    c.memory.bytes["ht/ram"] = QByteArray(16, 0);
                    m["ht/oscillator"] = 0; m["ht/display"] = 0; m["ht/brightness"] = 15; m["ht/pointer"] = 0;
                }
            }
            m["i2cDevice/powered"] = 0; m["bridge/addressed"] = 0;
            c.result.states[id] = 0; c.result.texts[id] = QString(); return;
        }
        m["i2cDevice/powered"] = 1;
        const int address = int(parameter(c, "address", model(c, "lcd-16x2-i2c") ? 39 : 112, 0, 127));
        const auto callbacks = peripheralI2cCallbacks(c);
        updateI2cSlave(c.memory, c.high("SCL", "GND", supply(c)), c.high("SDA", "GND", supply(c)), address, callbacks);
        if (model(c, "lcd-16x2-i2c")) { c.result.texts[id] = lcdText(c); c.result.states[id] = m.value("lcd/displayOn"); }
        else {
            const auto ram = c.memory.bytes.value("ht/ram", QByteArray(16, 0));
            bool visible = m.value("ht/oscillator") && m.value("ht/display");
            const int blink = int(m.value("ht/blink"));
            if (blink) visible = visible && std::fmod(c.time * (blink == 1 ? 2 : blink == 2 ? 1 : .5), 1.0) < .5;
            const int offsets[] = {0, 2, 6, 8}; QString display;
            for (int i = 0; i < 4; ++i) { const int mask = visible ? quint8(ram[offsets[i]]) : 0; c.result.states[id + QStringLiteral("/digit%1").arg(i)] = mask; display += QChar(segmentCharacter(mask)); }
            c.result.states[id + "/colon"] = visible && (quint8(ram[4]) & 2);
            c.result.states[id] = visible ? (m.value("ht/brightness", 15) + 1) / 16.0 : 0; c.result.texts[id] = display;
        }
    } else if (model(c, "pir")) c.result.states[id] = powered(c) && c.flag("motion") ? 1 : 0;
    else if (model(c, "temperature-tmp36") || model(c, "soil-moisture")) c.result.states[id] = c.relative("OUT", "GND");
    else if (model(c, "ir-remote")) {
        const auto state = necTransmission(c.memory, QStringLiteral("ir/self/"), c.parameters, c.time);
        commitNec(c.memory, QStringLiteral("ir/self/"), state);
        c.result.states[id] = state.down || necActive(state, c.time) || !state.pending.isEmpty() ? 1 : 0;
    }
    else if (model(c, "photodiode")) c.result.currents[id] = diode(c, "p", "n", .7, false) - c.number("illuminance", 500) * c.number("_sensitivity", 2e-8);
    else if (model(c, "light-sensor")) c.result.currents[id] = c.relative("C", "E") > 0 ? std::min(c.number("illuminance", 500) * c.number("_sensitivity", 2e-6), c.relative("C", "E") * 10) : 0;
    else if (model(c, "microbit") || model(c, "microbit-breakout") || model(c, "attiny-unspecified")) {
        c.result.texts[id] = QStringLiteral("Ручные выводы"); c.result.states[id] = 1;
    }
}

QJsonObject transferPeripheralI2c(C &c, const QJsonObject &request)
{
    if (!model(c, "lcd-16x2-i2c") && !model(c, "seven-segment-four")) return {{"ack", false}};
    auto &m = c.memory.numbers;
    if (!i2cPowered(c)) { m["bridge/addressed"] = 0; return {{"ack", false}}; }
    const int address = int(parameter(c, "address", model(c, "lcd-16x2-i2c") ? 39 : 112, 0, 127));
    const auto condition = request.value("condition").toString();
    const auto callbacks = peripheralI2cCallbacks(c);
    if (condition == "start") {
        const bool matches = request.value("address").toInt(-1) == address;
        m["bridge/addressed"] = matches;
        m["bridge/reading"] = request.value("read").toBool(false);
        if (matches && callbacks.addressed) callbacks.addressed(m.value("bridge/reading") != 0);
        return {{"ack", matches}};
    }
    if (condition == "stop") {
        if (m.value("bridge/addressed") && callbacks.stopped) callbacks.stopped();
        m["bridge/addressed"] = 0; return {{"ack", true}};
    }
    if (!m.value("bridge/addressed")) return {{"ack", false}};
    if (condition == "write" && !m.value("bridge/reading")) {
        const bool ack = !callbacks.write || callbacks.write(quint8(request.value("data").toInt()));
        return {{"ack", ack}};
    }
    if (condition == "read" && m.value("bridge/reading")) return {{"ack", true}, {"data", callbacks.read ? int(callbacks.read()) : 255}};
    return {{"ack", false}};
}

}}
