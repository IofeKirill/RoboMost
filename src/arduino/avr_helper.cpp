// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone simavr process. This file is distributed under the same license as
// simavr; see third_party/simavr/COPYING. No simavr symbols enter RoboMost itself.
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QJsonParseError>
#include <QStringList>
#include <QVector>
#include <QSet>
#include <iostream>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
extern "C" {
#include "sim_avr.h"
#include "sim_io.h"
#include "avr_ioport.h"
#include "avr_adc.h"
#include "avr_uart.h"
#include "avr_twi.h"
}

namespace {
struct Pin { QString name; char port; int bit; int adc = -1; };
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

void twiOutput(avr_irq_t *, uint32_t value, void *) {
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
        {"sda", twiSda}, {"scl", twiScl}, {"cycle", double(twiCpu ? twiCpu->cycle : 0)}}}});

    // simavr expects the slave ACK synchronously inside this IRQ callback.
    // Firmware CPU execution resumes only after the connected circuit model has
    // answered. Serial requests can arrive first and retain normal FIFO flow.
    QJsonObject response;
    if (!waitBridgeReply("i2c-reply", id, &response)) return;
    if (!response.value("ack").isBool()) { bridgeError = "Некорректный ответ модели I2C."; return; }
    const auto responseData = response.value("data").toDouble(255);
    if ((response.contains("data") && !response.value("data").isDouble()) || !std::isfinite(responseData)
        || responseData < 0 || responseData > 255 || responseData != std::floor(responseData)) {
        bridgeError = "Некорректный байт ответа I2C."; return;
    }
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
IoSnapshot ioSnapshot(avr_t *avr, const QVector<Pin> &pinMap) {
    IoSnapshot result;
    QMap<char, avr_ioport_state_t> ports;
    for (const auto &pin : pinMap) {
        if (!pin.port) continue;
        if (!ports.contains(pin.port)) {
            avr_ioport_state_t state{};
            if (avr_ioctl(avr, AVR_IOCTL_IOPORT_GETSTATE(pin.port), &state) != 0) continue;
            ports.insert(pin.port, state);
        }
        const auto state = ports.value(pin.port);
        if (state.ddr & (1 << pin.bit)) result.outputs[pin.name] = state.pin & (1 << pin.bit) ? 5.0 : 0.0;
        else if (state.port & (1 << pin.bit)) result.pullups[pin.name] = 5.0;
    }
    return result;
}

bool applyInputs(avr_t *avr, const QVector<Pin> &pinMap, const QJsonObject &inputs) {
    if (inputs.size() > 256) { bridgeError = "Слишком много внешних входов AVR."; return false; }
    for (auto value = inputs.begin(); value != inputs.end(); ++value) {
        if (!value.value().isDouble() || !std::isfinite(value.value().toDouble()) || std::abs(value.value().toDouble()) > 100000) {
            bridgeError = "Некорректное напряжение внешнего входа AVR."; return false;
        }
    }
    for (const auto &pin : pinMap) {
        if (!inputs.contains(pin.name)) continue;
        const double voltage = inputs.value(pin.name).toDouble();
        if (pin.adc >= 0) if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_ADC_GETIRQ, ADC_IRQ_ADC0 + pin.adc))
            avr_raise_irq(irq, uint32_t(qRound(qBound(0.0, voltage, 5.0) * 1000)));
        if (pin.port) {
            avr_ioport_state_t state{}; avr_ioctl(avr, AVR_IOCTL_IOPORT_GETSTATE(pin.port), &state);
            if (!(state.ddr & (1 << pin.bit))) if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ(pin.port), pin.bit))
                avr_raise_irq(irq, voltage >= 2.5 ? 1 : 0);
        }
    }
    return true;
}

void gpioChanged(avr_irq_t *, uint32_t, void *) {
    gpioDirty = true;
    if (twiCpu) { twiCpu->run_cycle_limit = 1; twiCpu->run_cycle_count = 0; }
}

bool exchangeIo(avr_t *avr, const QVector<Pin> &pinMap, const IoSnapshot &snapshot, quint64 cycles) {
    const auto id = ++bridgeRequestId;
    emitJson({{"event", "io"}, {"requestId", double(id)}, {"request", QJsonObject{
        {"outputs", snapshot.outputs}, {"pullups", snapshot.pullups}, {"cycles", double(cycles)}, {"cycle", double(avr->cycle)}}}});
    QJsonObject reply;
    if (!waitBridgeReply("io-reply", id, &reply)) return false;
    if (reply.contains("inputs") && !reply.value("inputs").isObject()) {
        bridgeError = "Некорректный ответ электрической модели AVR."; return false;
    }
    return applyInputs(avr, pinMap, reply.value("inputs").toObject());
}

// Strict Intel HEX loader avoids a host libelf dependency on Windows. The same
// .hex produced alongside the ELF by Arduino CLI is executed on both hosts.
bool loadHex(const QString &path, avr_t *avr, QString *reason) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024) { *reason = "Не удалось открыть HEX-прошивку."; return false; }
    QByteArray flash(int(avr->flashend + 1), char(0xff));
    quint32 base = 0; int end = 0; bool eof = false;
    while (!file.atEnd()) {
        const auto line = file.readLine().trimmed(); if (line.isEmpty()) continue;
        if (eof || !line.startsWith(':') || line.size() < 11 || line.size() % 2 != 1) { *reason = "Неверная запись Intel HEX."; return false; }
        for (int i = 1; i < line.size(); ++i) if (!((line[i] >= '0' && line[i] <= '9') || (line[i] >= 'a' && line[i] <= 'f') || (line[i] >= 'A' && line[i] <= 'F'))) { *reason = "Неверный символ HEX."; return false; }
        const auto bytes = QByteArray::fromHex(line.mid(1));
        const int count = quint8(bytes[0]);
        if (bytes.size() != count + 5) { *reason = "Длина записи HEX не совпадает."; return false; }
        unsigned sum = 0; for (char b : bytes) sum += quint8(b);
        if (sum & 255) { *reason = "Контрольная сумма HEX не совпадает."; return false; }
        const auto address = (quint32(quint8(bytes[1])) << 8) | quint8(bytes[2]);
        const auto type = quint8(bytes[3]);
        if (type == 0) {
            const quint64 target = quint64(base) + address;
            if (target + unsigned(count) > quint64(flash.size())) { *reason = "HEX-прошивка превышает память выбранной платы."; return false; }
            for (int i = 0; i < count; ++i) flash[int(target) + i] = bytes[4+i];
            end = qMax(end, int(target) + count);
        } else if (type == 1 && count == 0) eof = true;
        else if ((type == 2 || type == 4) && count == 2) {
            base = ((quint32(quint8(bytes[4])) << 8) | quint8(bytes[5])) << (type == 2 ? 4 : 16);
        } else if (type != 3 && type != 5) { *reason = "Неподдержанная запись HEX."; return false; }
    }
    if (!eof || end == 0) { *reason = "HEX-прошивка пуста или не завершена."; return false; }
    avr_loadcode(avr, reinterpret_cast<uint8_t *>(flash.data()), unsigned(end), 0);
    avr->codeend = unsigned(end); return true;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    const int fileArg = args.indexOf("--elf"), boardArg = args.indexOf("--board");
    if (fileArg < 0 || boardArg < 0 || fileArg + 1 >= args.size() || boardArg + 1 >= args.size()) return error("Нужны --elf и --board.");
    const auto board = args[boardArg + 1];
    if (!QStringList{"uno", "nano", "nano-old", "mega"}.contains(board)) return error("Неизвестная плата.");
    auto firmware = args[fileArg + 1];
    if (firmware.endsWith(".elf", Qt::CaseInsensitive)) { firmware.chop(4); firmware += ".hex"; }
    avr_global_logger_set(logger);
    avr_t *avr = avr_make_mcu_by_name(board == "mega" ? "atmega2560" : "atmega328p");
    if (!avr || avr_init(avr) != 0) return error("Не удалось создать модель AVR.");
    avr->frequency = 16000000; avr->vcc = avr->avcc = avr->aref = 5000;
    avr->sleep = [](avr_t *, avr_cycle_count_t) {};
    QString reason;
    if (!loadHex(firmware, avr, &reason)) { avr_terminate(avr); return error(reason); }
    uint32_t flags = 0; avr_ioctl(avr, AVR_IOCTL_UART_SET_FLAGS('0'), &flags);
    if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUTPUT)) avr_irq_register_notify(irq, uartOutput, nullptr);
    serialInput = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_INPUT);
    if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUT_XON)) avr_irq_register_notify(irq, uartXon, nullptr);
    if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUT_XOFF)) avr_irq_register_notify(irq, uartXoff, nullptr);
    twiInput = avr_io_getirq(avr, AVR_IOCTL_TWI_GETIRQ(0), TWI_IRQ_INPUT);
    auto *twiOutputIrq = avr_io_getirq(avr, AVR_IOCTL_TWI_GETIRQ(0), TWI_IRQ_OUTPUT);
    if (!twiInput || !twiOutputIrq) { avr_terminate(avr); return error("Аппаратный интерфейс I2C выбранного AVR недоступен."); }
    twiCpu = avr; twiSda = board == "mega" ? "D20" : "A4"; twiScl = board == "mega" ? "D21" : "A5";
    avr_irq_register_notify(twiOutputIrq, twiOutput, nullptr);
    const auto pinMap = pins(board);
    QSet<char> gpioPorts;
    for (const auto &pin : pinMap) {
        if (!pin.port) continue;
        if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ(pin.port), pin.bit))
            avr_irq_register_notify(irq, gpioChanged, nullptr);
        gpioPorts.insert(pin.port);
    }
    for (const auto port : gpioPorts) for (int index : {IOPORT_IRQ_DIRECTION_ALL, IOPORT_IRQ_REG_PORT})
        if (auto *irq = avr_io_getirq(avr, AVR_IOCTL_IOPORT_GETIRQ(port), index))
            avr_irq_register_notify(irq, gpioChanged, nullptr);
    auto lastSnapshot = ioSnapshot(avr, pinMap);
    emitJson({{"event", "ready"}, {"cpu", board == "mega" ? "atmega2560" : "atmega328p"}, {"frequency", 16000000}});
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
        if (!applyInputs(avr, pinMap, request.value("inputs").toObject())) { avr_terminate(avr); return error(bridgeError); }
        const double cycles = request.value("cycles").toDouble(16000);
        if (!std::isfinite(cycles) || cycles < 1) { avr_terminate(avr); return error("Некорректное число тактов AVR."); }
        const quint64 requested = quint64(qBound(1.0, cycles, 160000.0));
        twiRequestsThisStep = 0;
        const auto begin = avr->cycle;
        auto lastBoundary = begin;
        const bool reactive = request.value("reactive").toBool(false);
        const double quantumValue = request.value("ioQuantumCycles").toDouble(0);
        if (!std::isfinite(quantumValue) || quantumValue < 0 || quantumValue > 160000 || quantumValue != std::floor(quantumValue)) {
            avr_terminate(avr); return error("Некорректный интервал опроса входов AVR.");
        }
        const auto quantum = quint64(quantumValue);
        const bool allowPartial = request.value("allowPartial").toBool(false);
        bool yielded = false;
        int ioRequests = 0; gpioDirty = false;
        while (avr->cycle - begin < requested) {
            // Use simavr's timer-aware decoder batching for quiet instructions.
            // Never enlarge its current count: that may already be constrained
            // by a Timer0/PWM/UART deadline. GPIO/TWI hooks above force a return
            // after the exact instruction that changed an observable signal.
            quint64 limit = qMin<quint64>(256, requested - (avr->cycle - begin));
            if (reactive && quantum) limit = qMin(limit, quantum - qMin<quint64>(quantum, avr->cycle - lastBoundary));
            avr->run_cycle_limit = qMax<quint64>(1, limit);
            if (avr->run_cycle_count > avr->run_cycle_limit) avr->run_cycle_count = avr->run_cycle_limit;
            const int state = avr_run(avr);
            if (!bridgeError.isEmpty()) { avr_terminate(avr); return error(bridgeError); }
            if (state == cpu_Done || state == cpu_Crashed || state == cpu_Stopped) { avr_terminate(avr); return error("Выполнение AVR остановлено или произошёл сбой прошивки."); }
            const bool quantumDue = reactive && quantum && avr->cycle - lastBoundary >= quantum;
            if (reactive && (gpioDirty || quantumDue)) {
                gpioDirty = false;
                const auto snapshot = ioSnapshot(avr, pinMap);
                if (quantumDue || snapshot.outputs != lastSnapshot.outputs || snapshot.pullups != lastSnapshot.pullups) {
                    if (++ioRequests > 4096) { avr_terminate(avr); return error("Слишком много переключений GPIO за один шаг AVR. Уменьши частоту сигнала."); }
                    if (!exchangeIo(avr, pinMap, snapshot, avr->cycle - lastBoundary)) { avr_terminate(avr); return error(bridgeError); }
                    lastBoundary = avr->cycle; lastSnapshot = snapshot;
                }
            }
            // A realtime catch-up batch is an upper budget. Return at a safe
            // instruction boundary before a dense GPIO/TWI burst hits hard caps;
            // the scheduler refunds every unexecuted cycle instead of skipping it.
            if (allowPartial && avr->cycle - begin < requested
                && (ioRequests >= 2048 || twiRequestsThisStep >= 2048)) { yielded = true; break; }
        }
        if (serialOverflow) { avr_terminate(avr); return error("Переполнен вывод виртуального последовательного порта (64 КиБ за шаг)."); }
        lastSnapshot = ioSnapshot(avr, pinMap);
        emitJson({{"event", "step"}, {"cycles", double(avr->cycle - lastBoundary)}, {"totalCycles", double(avr->cycle - begin)},
                  {"yielded", yielded}, {"outputs", lastSnapshot.outputs}, {"pullups", lastSnapshot.pullups}, {"serial", QString::fromLatin1(serial.toBase64())}});
        serial.clear();
    }
    avr_terminate(avr); return 0;
}
