// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone simavr process. This file is distributed under the same license as
// simavr; see third_party/simavr/COPYING. No simavr symbols enter RoboMost itself.
#include "SimulationClock.h"
#include "AvrClockPrescaler.h"
#include "AvrFirmwareImage.h"
#include "AvrPowerController.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QJsonParseError>
#include <QScopedValueRollback>
#include <QStringList>
#include <QVector>
#include <QSet>
#include <iostream>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <memory>
extern "C" {
#include "sim_avr.h"
#include "sim_io.h"
#include "avr_ioport.h"
#include "avr_adc.h"
#include "avr_acomp.h"
#include "avr_uart.h"
#include "avr_usart.h"
#include "avr_twi.h"
#include "avr_spi.h"
#include "avr_flash.h"
#include "avr_timer.h"
}

namespace {
using studio::arduino::AvrClockPrescaler;
using studio::arduino::AvrPowerController;
struct Pin {
    QString name;
    char port;
    int bit;
    int adc = -1;
    int comparator = -1;
    avr_ioport_pin_t gpio{};
};
QByteArray serial;
QByteArray serialQueue;
avr_irq_t *serialInput = nullptr;
avr_irq_t *twiInput = nullptr;
bool serialOff = false, serialPumping = false, serialOverflow = false;
QString bridgeError, twiSda, twiScl;
QVector<QJsonObject> deferredCommands;
quint64 bridgeRequestId = 0;
int twiRequestsThisStep = 0;
avr_t *twiCpu = nullptr;
bool gpioDirty = false;
bool physicalTwi = false;
void emitJson(const QJsonObject &object) {
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    std::cout.write(bytes.constData(), bytes.size()); std::cout << std::endl;
}
int error(const QString &message) { emitJson({{"event", "error"}, {"message", message}}); return 1; }
void logger(avr_t *, int, const char *format, va_list args) { vfprintf(stderr, format, args); }
void uartOutput(avr_irq_t *, uint32_t value, void *) {
    if (serial.size() < 65536) serial.append(char(value & 255));
    else serialOverflow = true;
}
void pumpSerial() {
    if (!serialInput || serialPumping) return;
    serialPumping = true;
    while (!serialOff && !serialQueue.isEmpty()) {
        const auto value = quint8(serialQueue[0]); serialQueue.remove(0, 1);
        avr_raise_irq(serialInput, value);
    }
    serialPumping = false;
}
void uartXon(avr_irq_t *, uint32_t, void *) { serialOff = false; pumpSerial(); }
void uartXoff(avr_irq_t *, uint32_t, void *) { serialOff = true; }

bool readCommand(QJsonObject *request, QString *reason) {
    // std::getline would allocate an unbounded line before its size check.
    std::string text;
    char ch;
    while (std::cin.get(ch)) {
        if (ch == '\n') break;
        if (text.size() >= 1024 * 1024) { *reason = "Слишком большой запрос AVR."; return false; }
        text.push_back(ch);
    }
    if (text.empty() && !std::cin) return false;
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(text), &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) {
        *reason = "Некорректный JSON-запрос AVR."; return false;
    }
    *request = document.object();
    return true;
}

bool enqueueSerial(const QJsonObject &request, QString *reason) {
    const auto data = QByteArray::fromBase64(request.value("data").toString().toLatin1());
    if (serialQueue.size() + data.size() > 65536) {
        *reason = "Переполнена очередь виртуального последовательного порта (64 КиБ).";
        return false;
    }
    serialQueue.append(data); pumpSerial();
    return true;
}

bool waitBridgeReply(const QString &operation, quint64 id, QJsonObject *response) {
    for (;;) {
        QJsonObject request; QString reason;
        if (!readCommand(&request, &reason)) {
            bridgeError = reason.isEmpty() ? QStringLiteral("Связь с электрической моделью прервана.") : reason;
            return false;
        }
        const auto incoming = request.value("op").toString();
        if (incoming == "serial") {
            if (!enqueueSerial(request, &bridgeError)) return false;
            continue;
        }
        if (incoming == "step") {
            int queuedBytes = QJsonDocument(request).toJson(QJsonDocument::Compact).size();
            for (const auto &queued : deferredCommands) queuedBytes += QJsonDocument(queued).toJson(QJsonDocument::Compact).size();
            if (deferredCommands.size() >= 16 || queuedBytes > 1024 * 1024) {
                bridgeError = "Переполнена очередь команд AVR во время обмена с электрической моделью.";
                return false;
            }
            deferredCommands.append(request);
            continue;
        }
        if (incoming != operation
            || (request.contains("requestId") && request.value("requestId").toDouble(-1) != double(id))) {
            bridgeError = "Неожиданный ответ электрической модели AVR.";
            return false;
        }
        *response = request;
        return true;
    }
}

void twiOutput(avr_irq_t *, uint32_t value, void *context) {
    if (!bridgeError.isEmpty() || !twiInput) return;
    avr_twi_msg_irq_t message{}; message.u.v = value;
    const auto flags = message.u.twi.msg;
    QString condition;
    if (flags & TWI_COND_START) condition = "start";
    else if (flags & TWI_COND_STOP) condition = "stop";
    else if (flags & TWI_COND_WRITE) condition = "write";
    else if (flags & TWI_COND_READ) condition = "read";
    else return; // Slave-mode status notifications are not master bus requests.
    // Keep the native decoder's fast path from running another instruction
    // after an externally observed peripheral boundary. The timer scheduler can
    // recompute count during callbacks, so reduce both its limit and count.
    if (twiCpu) { twiCpu->run_cycle_limit = 1; twiCpu->run_cycle_count = 0; }
    if (++twiRequestsThisStep > 4096) {
        bridgeError = "Слишком много I2C-операций за один шаг AVR."; return;
    }
    const auto id = ++bridgeRequestId;
    const auto address = quint8(message.u.twi.addr);
    emitJson({{"event", "i2c"}, {"requestId", double(id)}, {"request", QJsonObject{
        {"condition", condition}, {"address", int(address >> 1)}, {"read", bool(address & 1)},
        {"data", int(message.u.twi.data)}, {"masterAck", bool(flags & TWI_COND_ACK)},
        {"sda", twiSda}, {"scl", twiScl},
        {"cycle", double(static_cast<AvrClockPrescaler *>(context)->ticks(twiCpu))}}}});

    // simavr expects the slave ACK synchronously inside this IRQ callback.
    // Firmware CPU execution resumes only after the connected circuit model has
    // answered. Serial requests can arrive first and retain normal FIFO flow.
    QJsonObject response;
    if (!waitBridgeReply("i2c-reply", id, &response)) return;
    if (!response.value("ack").isBool()
        || (response.contains("handled") && !response.value("handled").isBool())) {
        bridgeError = "Некорректный ответ модели I2C."; return;
    }
    const auto responseData = response.value("data").toDouble(255);
    if ((response.contains("data") && !response.value("data").isDouble()) || !std::isfinite(responseData)
        || responseData < 0 || responseData > 255 || responseData != std::floor(responseData)) {
        bridgeError = "Некорректный байт ответа I2C."; return;
    }
    if (physicalTwi && !response.value("handled").toBool(true)) return;
    const bool ack = response.value("ack").toBool(false);
    if (condition == "start" || condition == "write") {
        avr_raise_irq(twiInput, avr_twi_irq_msg(TWI_COND_ACK, address, ack ? 1 : 0));
    } else if (condition == "read") {
        // ACK input uses bit 0 of its data field. Never combine it with a read
        // byte, whose least-significant bit is unrelated to acknowledgement.
        const auto data = ack ? quint8(response.value("data").toInt(255)) : quint8(255);
        avr_raise_irq(twiInput, avr_twi_irq_msg(TWI_COND_READ, address, data));
    }
}

QVector<Pin> pins(const QString &board) {
    QVector<Pin> result;
    if (board == "mega") {
        const QVector<QPair<char,int>> digital = {
            {'E',0},{'E',1},{'E',4},{'E',5},{'G',5},{'E',3},{'H',3},{'H',4},{'H',5},{'H',6},
            {'B',4},{'B',5},{'B',6},{'B',7},{'J',1},{'J',0},{'H',1},{'H',0},{'D',3},{'D',2},{'D',1},{'D',0},
            {'A',0},{'A',1},{'A',2},{'A',3},{'A',4},{'A',5},{'A',6},{'A',7},
            {'C',7},{'C',6},{'C',5},{'C',4},{'C',3},{'C',2},{'C',1},{'C',0},{'D',7},{'G',2},{'G',1},{'G',0},
            {'L',7},{'L',6},{'L',5},{'L',4},{'L',3},{'L',2},{'L',1},{'L',0},{'B',3},{'B',2},{'B',1},{'B',0}};
        for (int i = 0; i < digital.size(); ++i) result.append({"D" + QString::number(i), digital[i].first, digital[i].second, -1});
        for (int i = 0; i < 16; ++i) result.append({"A" + QString::number(i), char(i < 8 ? 'F' : 'K'), i % 8, i});
    } else {
        for (int i = 0; i < 14; ++i) result.append({"D" + QString::number(i), char(i < 8 ? 'D' : 'B'), i < 8 ? i : i - 8, -1});
        for (int i = 0; i < (board.startsWith("nano") ? 8 : 6); ++i)
            result.append({"A" + QString::number(i), char(i < 6 ? 'C' : 0), i, i});
    }
    return result;
}

struct IoSnapshot { QJsonObject outputs, pullups; };
IoSnapshot ioSnapshot(avr_t *avr, const QVector<Pin> &pinMap, const AvrPowerController *power) {
    IoSnapshot result;
    if (power && power->halted()) return result;
    const auto low = power ? power->groundVoltage() : 0.;
    const auto high = low + (power ? power->supplyVoltage() : 5.);
    QMap<char, avr_ioport_state_t> ports;
    for (const auto &pin : pinMap) {
        if (!pin.port) continue;
        if (!ports.contains(pin.port)) {
            avr_ioport_state_t state{};
            if (avr_ioctl(avr, AVR_IOCTL_IOPORT_GETSTATE(pin.port), &state) != 0) continue;
            ports.insert(pin.port, state);
        }
        const auto state = ports.value(pin.port);
        if (state.output_enable & (1 << pin.bit)) result.outputs[pin.name] = state.pin & (1 << pin.bit) ? high : low;
        else if (state.pullups & (1 << pin.bit)) result.pullups[pin.name] = high;
    }
    return result;
}

bool applyInputs(avr_t *avr, const QVector<Pin> &pinMap, AvrPowerController *power, const QJsonObject &inputs) {
    if (inputs.size() > 256) { bridgeError = "Слишком много внешних входов AVR."; return false; }
    for (auto value = inputs.begin(); value != inputs.end(); ++value) {
        if (!value.value().isDouble() || !std::isfinite(value.value().toDouble()) || std::abs(value.value().toDouble()) > 100000) {
            bridgeError = "Некорректное напряжение внешнего входа AVR."; return false;
        }
    }
    if (power) {
        const auto supply = power->supplyVoltage(), ground = power->groundVoltage();
        power->applyInputs(inputs);
        gpioDirty |= supply != power->supplyVoltage() || ground != power->groundVoltage();
    }
    const auto ground = power ? power->groundVoltage() : 0.;
    const auto supply = power ? power->supplyVoltage() : 5.;
    for (const auto &pin : pinMap) {
        if (!inputs.contains(pin.name)) continue;
        const double voltage = inputs.value(pin.name).toDouble() - ground;
        const auto millivolts = uint32_t(qRound(qBound(0., voltage, supply) * 1000));
        if (pin.adc >= 0) {
            if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_ADC_GETIRQ, ADC_IRQ_ADC0 + pin.adc))
                avr_raise_irq(irq, millivolts);
            if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_ACOMP_GETIRQ, ACOMP_IRQ_ADC0 + pin.adc))
                avr_raise_irq(irq, millivolts);
        }
        if (pin.comparator >= 0)
            if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_ACOMP_GETIRQ, ACOMP_IRQ_AIN0 + pin.comparator))
                avr_raise_irq(irq, millivolts);
        if (pin.gpio.port && !avr_ioport_is_output(pin.gpio))
            avr_ioport_drive_input(pin.gpio, true, supply > 0. && voltage >= supply * .5);
    }
    return true;
}

void gpioChanged(avr_irq_t *, uint32_t, void *) {
    gpioDirty = true;
    if (twiCpu) { twiCpu->run_cycle_limit = 1; twiCpu->run_cycle_count = 0; }
}

struct KnownInputs {IoSnapshot drive;QJsonObject inputs;};
bool exchangeIo(avr_t *avr, const QVector<Pin> &pinMap, AvrPowerController *power,
                const IoSnapshot &snapshot, quint64 cycles, quint64 timestamp, quint64 &quantum, QVector<KnownInputs> &known) {
    const auto id = ++bridgeRequestId;
    // The table lasts one AVR batch at most. Preserve all PWM edge timestamps
    // and apply the original voltages immediately on a repeated drive state.
    if(!quantum)for(const auto &entry:known){
        if(entry.drive.outputs!=snapshot.outputs||entry.drive.pullups!=snapshot.pullups)continue;
        emitJson({{"event","io"},{"requestId",double(id)},{"request",QJsonObject{
            {"outputs",snapshot.outputs},{"pullups",snapshot.pullups},{"cycles",double(cycles)},
            {"cycle",double(timestamp)},{"replay",true}}}});
        return applyInputs(avr,pinMap,power,entry.inputs);
    }
    emitJson({{"event", "io"}, {"requestId", double(id)}, {"request", QJsonObject{
        {"outputs", snapshot.outputs}, {"pullups", snapshot.pullups}, {"cycles", double(cycles)}, {"cycle", double(timestamp)}}}});
    QJsonObject reply;
    if (!waitBridgeReply("io-reply", id, &reply)) return false;
    if(reply.contains("ioQuantumCycles")){
        const int next=reply.value("ioQuantumCycles").toInt(-1);
        if(next<0||next>160000){bridgeError="Некорректный интервал опроса входов AVR.";return false;}
        quantum=quint64(next);
    }
    if (reply.contains("inputs") && !reply.value("inputs").isObject()) {
        bridgeError = "Некорректный ответ электрической модели AVR."; return false;
    }
    const auto inputs=reply.value("inputs").toObject();
    if(quantum||!reply.value("repeatable").toBool())known.clear();
    else if(known.size()<4)known.append(KnownInputs{snapshot,inputs});
    return applyInputs(avr, pinMap, power, inputs);
}

struct GpioBridge {
    avr_t *avr;
    const QVector<Pin> &pinMap;
    const AvrClockPrescaler &clock;
    AvrPowerController *power;
    IoSnapshot lastSnapshot;
    quint64 lastBoundary = 0;
    QVector<KnownInputs> known;
    quint64 quantum = 0;
    int requests = 0;
    bool reactive = false;
    bool exchanging = false;
    quint64 fieldSliceStart = 0;

    void publish(quint64 now, bool force = false) {
        if (!reactive || exchanging || !bridgeError.isEmpty()) return;
        gpioDirty = false;
        const auto snapshot = ioSnapshot(avr, pinMap, power);
        if (!force && snapshot.outputs == lastSnapshot.outputs && snapshot.pullups == lastSnapshot.pullups)
            return;
        if (++requests > 4096) {
            bridgeError = "Слишком много переключений GPIO за один шаг AVR. Уменьши частоту сигнала.";
            return;
        }
        // A timer may be serviced after the instruction containing its edge.
        // Preserve the edge even if a bridge boundary already passed that tick.
        // Updating an OCR can reschedule a PWM edge with the old period's
        // origin. Do not rewind a field that has executed past that point.
        // Leave the separate electrical solver's timeline unchanged.
        const auto timestamp = qMax(qMax(now, lastBoundary), fieldSliceStart);
        const QScopedValueRollback exchangeGuard(exchanging, true);
        if (exchangeIo(avr, pinMap, power, snapshot, timestamp - lastBoundary, timestamp, quantum, known)) {
            lastBoundary = timestamp;
            lastSnapshot = snapshot;
        }
    }

    static void timedEdge(void *context, avr_cycle_count_t cycle) {
        auto &bridge = *static_cast<GpioBridge *>(context);
        // A CPU instruction can span multiple peripheral edges.
        // Advance the circuit at each scheduled edge.
        bridge.publish(bridge.clock.ticksAt(cycle));
    }

    static void sampledEdge(void *context, avr_cycle_count_t cycle, uint8_t force) {
        auto &bridge = *static_cast<GpioBridge *>(context);
        bridge.publish(bridge.clock.ticksAt(cycle), force != 0);
    }
};

}

int main(int argc, char **argv) {
    using studio::arduino::SimulationClock;
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    const int fileArg = args.indexOf("--elf"), boardArg = args.indexOf("--board");
    if (fileArg < 0 || boardArg < 0 || fileArg + 1 >= args.size() || boardArg + 1 >= args.size()) return error("Нужны --elf и --board.");
    const auto board = args[boardArg + 1];
    if (!QStringList{"uno", "nano", "nano-old", "mega"}.contains(board)) return error("Неизвестная плата.");
    const auto maximumFrequency = board == "mega" ? SimulationClock::Frequency : SimulationClock::MaximumFrequency;
    quint64 frequencyHz = SimulationClock::Frequency;
    const int frequencyArg = args.indexOf("--frequency");
    if (frequencyArg >= 0) {
        bool ok = false;
        frequencyHz = args.value(frequencyArg + 1).toULongLong(&ok);
        if (!ok || !SimulationClock::supportsFrequency(frequencyHz) || frequencyHz > maximumFrequency)
            return error(QStringLiteral("Тактовая частота AVR должна быть от 1 до %1 Гц.").arg(maximumFrequency));
    }
    avr_global_logger_set(logger);
    avr_t *avr = avr_make_mcu_by_name(board == "mega" ? "atmega2560" : "atmega328p");
    if (!avr) return error("Не удалось создать модель AVR.");
    // avr_init sets a default before calling the input hook. Set the selected
    // clock there so the peripherals see it during initialization and reset.
    avr->custom.data = &frequencyHz;
    avr->custom.init = [](avr_t *mcu, void *data) {
        mcu->frequency = uint32_t(*static_cast<const quint64 *>(data));
    };
    if (avr_init(avr) != 0) return error("Не удалось создать модель AVR.");
    avr->vcc = avr->avcc = avr->aref = 5000;
    avr->sleep = [](avr_t *, avr_cycle_count_t) {};
    QString reason;
    studio::arduino::AvrFirmwareConfiguration firmware;
    if (!studio::arduino::loadAvrFirmwareImage(args[fileArg + 1], avr, board, firmware, &reason)) {
        avr_terminate(avr);
        return error(reason);
    }
    const bool m328p = board != "mega";
    const auto oscillatorHz = m328p ? AvrPowerController::oscillatorFrequency(frequencyHz, avr->fuse[AVR_FUSE_LOW]) : frequencyHz;
    // Arduino CLI emits the application without a bootloader section.
    // Full chip images can specify their reset vector using the high fuse.
    if (m328p) {
        avr_flash_apply_boot_fuses(avr, firmware.highFuseSupplied);
        // DS40002061A Table 24-2: nominal temperature sensor output at 25 °C.
        if (auto *temperature = avr_io_getirq(avr, AVR_IOCTL_ADC_GETIRQ, ADC_IRQ_TEMP))
            avr_raise_irq(temperature, 314);
    }
    AvrClockPrescaler clock(oscillatorHz);
    clock.attach(avr, (avr->fuse[AVR_FUSE_LOW] & 0x80) ? 0 : 3);  // CKDIV8 is active low.
    std::unique_ptr<AvrPowerController> power;
    if (m328p) {
        power = std::make_unique<AvrPowerController>(avr, clock, oscillatorHz,
                                                    firmware.lowFuseSupplied || firmware.highFuseSupplied);
    }
    uint32_t flags = 0; avr_ioctl(avr, AVR_IOCTL_UART_SET_FLAGS('0'), &flags);
    if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUTPUT)) avr_irq_register_notify(irq, uartOutput, nullptr);
    serialInput = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_INPUT);
    if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUT_XON)) avr_irq_register_notify(irq, uartXon, nullptr);
    if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUT_XOFF)) avr_irq_register_notify(irq, uartXoff, nullptr);
    twiInput = avr_io_getirq(avr, AVR_IOCTL_TWI_GETIRQ(0), TWI_IRQ_INPUT);
    auto *twiOutputIrq = avr_io_getirq(avr, AVR_IOCTL_TWI_GETIRQ(0), TWI_IRQ_OUTPUT);
    if (!twiInput || !twiOutputIrq) { avr_terminate(avr); return error("Аппаратный интерфейс I2C выбранного AVR недоступен."); }
    physicalTwi = m328p;
    twiCpu = avr; twiSda = board == "mega" ? "D20" : "A4"; twiScl = board == "mega" ? "D21" : "A5";
    avr_irq_register_notify(twiOutputIrq, twiOutput, &clock);
    auto pinMap = pins(board);
    if (m328p && !(avr->fuse[AVR_FUSE_HIGH] & 0x80))
        pinMap.append({"RESET", 'C', 6});
    const unsigned oscillatorSource = avr->fuse[AVR_FUSE_LOW] & 0x0f;
    if (m328p && (oscillatorSource == 2 || oscillatorSource == 3)) {
        pinMap.append({"TOSC1", 'B', 6});
        pinMap.append({"TOSC2", 'B', 7});
    }
    QSet<char> gpioPorts;
    for (auto &pin : pinMap) {
        if (!pin.port) continue;
        pin.gpio = avr_ioport_get_named_pin(avr, pin.port, uint8_t(pin.bit));
        if (board == "mega" && pin.port == 'E' && (pin.bit == 2 || pin.bit == 3))
            pin.comparator = pin.bit - 2;
        else if (board != "mega" && pin.port == 'D' && (pin.bit == 6 || pin.bit == 7))
            pin.comparator = pin.bit - 6;
        if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ(pin.port), pin.bit))
            avr_irq_register_notify(irq, gpioChanged, nullptr);
        gpioPorts.insert(pin.port);
    }
    for (const auto port : gpioPorts) for (int index : {IOPORT_IRQ_DIRECTION_ALL, IOPORT_IRQ_REG_PORT,
                                                       IOPORT_IRQ_PULLUP, IOPORT_IRQ_OUTPUT_ENABLE})
        if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ(port), index))
            avr_irq_register_notify(irq, gpioChanged, nullptr);
    GpioBridge gpio{avr, pinMap, clock, power.get(), ioSnapshot(avr, pinMap, power.get())};
    avr_spi_edge_observer_t spiObserver{GpioBridge::timedEdge, &gpio};
    avr_ioctl(avr, AVR_IOCTL_SPI_SET_EDGE_OBSERVER(0), &spiObserver);
    if (m328p) {
        avr_timer_edge_observer_t timerObserver{GpioBridge::timedEdge, &gpio};
        for (const char timer : {'0', '1', '2'})
            avr_ioctl(avr, AVR_IOCTL_TIMER_SET_EDGE_OBSERVER(timer), &timerObserver);
        avr_usart_edge_observer_t usartObserver{GpioBridge::sampledEdge, &gpio};
        avr_ioctl(avr, AVR_IOCTL_USART_SET_EDGE_OBSERVER(0), &usartObserver);
        avr_twi_edge_observer_t twiObserver{GpioBridge::sampledEdge, &gpio};
        avr_ioctl(avr, AVR_IOCTL_TWI_SET_EDGE_OBSERVER(0), &twiObserver);
    }
    emitJson({{"event", "ready"}, {"cpu", board == "mega" ? "atmega2560" : "atmega328p"},
                {"frequency", double(oscillatorHz)}, {"configuredFrequency", double(frequencyHz)}});
    for (;;) {
        QJsonObject request; QString commandError;
        if (!deferredCommands.isEmpty()) { request = deferredCommands.first(); deferredCommands.remove(0); }
        else if (!readCommand(&request, &commandError)) {
            if (!commandError.isEmpty()) { avr_terminate(avr); return error(commandError); }
            break;
        }
        const auto operation = request.value("op").toString();
        if (operation == "serial") {
            if (!enqueueSerial(request, &commandError)) { avr_terminate(avr); return error(commandError); }
            continue;
        }
        if (operation != "step") { error("Неизвестная команда AVR."); break; }
        if (request.contains("inputs") && !request.value("inputs").isObject()) { avr_terminate(avr); return error("Некорректные внешние входы AVR."); }
        const double cycles = request.value("cycles").toDouble(16000);
        if (!std::isfinite(cycles) || cycles < 1) { avr_terminate(avr); return error("Некорректное число тактов AVR."); }
        const quint64 requested = quint64(qBound(1.0, cycles, 160000.0));
        twiRequestsThisStep = 0;
        const auto begin = clock.ticks(avr);
        auto now = begin;
        gpio.lastBoundary = begin;
        const bool robotField = request.value("robotField").toBool(false);
        gpio.fieldSliceStart = robotField ? begin : 0;
        gpio.known.clear();
        gpio.reactive = request.value("reactive").toBool(false);
        const double quantumValue = request.value("ioQuantumCycles").toDouble(0);
        if (!std::isfinite(quantumValue) || quantumValue < 0 || quantumValue > 160000 || quantumValue != std::floor(quantumValue)) {
            avr_terminate(avr); return error("Некорректный интервал опроса входов AVR.");
        }
        auto &quantum=gpio.quantum;
        quantum = quint64(quantumValue);
        const bool allowPartial = request.value("allowPartial").toBool(false);
        bool yielded = false;
        gpio.requests = 0; gpioDirty = false;
        if (!applyInputs(avr, pinMap, power.get(), request.value("inputs").toObject())) {
            avr_terminate(avr); return error(bridgeError);
        }
        while (now - begin < requested) {
            if (robotField) gpio.fieldSliceStart = now;
            if (power && power->poll()) gpioDirty = true;
            if (gpioDirty) gpio.publish(now);
            auto tickBudget = requested - (now - begin);
            if (gpio.reactive && quantum)
                tickBudget = qMin(tickBudget, quantum - qMin(quantum, now - gpio.lastBoundary));
            if (power) tickBudget = power->limitTicks(tickBudget);
            // Use simavr's timer-aware decoder batching for quiet instructions.
            // Never enlarge its current count: that may already be constrained
            // by a Timer0/PWM/UART deadline. GPIO/TWI hooks above force a return
            // after the exact instruction that changed an observable signal.
            if (power && power->halted()) {
                power->advanceHalted(qMax<quint64>(1, tickBudget));
            } else {
                const auto limit = qMin<quint64>(256, clock.cyclesForTicks(tickBudget));
                avr->run_cycle_limit = qMax<quint64>(1, limit);
                if (avr->run_cycle_count > avr->run_cycle_limit) avr->run_cycle_count = avr->run_cycle_limit;
                const int state = avr_run(avr);
                clock.finishInstruction(avr);
                if (state == cpu_Done || state == cpu_Crashed || state == cpu_Stopped) {
                    avr_terminate(avr); return error("Выполнение AVR остановлено или произошёл сбой прошивки.");
                }
            }
            now = clock.ticks(avr);
            if (!bridgeError.isEmpty()) { avr_terminate(avr); return error(bridgeError); }
            if (power && power->poll()) gpioDirty = true;
            const bool quantumDue = gpio.reactive && quantum && now - gpio.lastBoundary >= quantum;
            if (gpioDirty || quantumDue) gpio.publish(now, quantumDue);
            if (!bridgeError.isEmpty()) { avr_terminate(avr); return error(bridgeError); }
            // A realtime catch-up batch is an upper budget. Return at a safe
            // instruction boundary before a dense GPIO/TWI burst hits hard caps;
            // the scheduler refunds every unexecuted cycle instead of skipping it.
            if (allowPartial && now - begin < requested
                && (gpio.requests >= 2048 || twiRequestsThisStep >= 2048)) { yielded = true; break; }
        }
        if (serialOverflow) { avr_terminate(avr); return error("Переполнен вывод виртуального последовательного порта (64 КиБ за шаг)."); }
        gpio.lastSnapshot = ioSnapshot(avr, pinMap, power.get());
        emitJson({{"event", "step"}, {"cycles", double(now - gpio.lastBoundary)}, {"totalCycles", double(now - begin)},
                  {"yielded", yielded}, {"outputs", gpio.lastSnapshot.outputs}, {"pullups", gpio.lastSnapshot.pullups}, {"serial", QString::fromLatin1(serial.toBase64())}});
        serial.clear();
    }
    avr_terminate(avr); return 0;
}
