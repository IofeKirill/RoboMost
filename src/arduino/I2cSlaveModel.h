#pragma once
#include "CircuitModelSupport.h"
#include <functional>

namespace studio { namespace arduino {
// Electrical open-drain I2C slave. The caller supplies the pin voltages and
// device registers; no firmware/source-text recognition is used. Every clock
// and data transition must be sampled by the circuit simulation.
struct I2cSlaveCallbacks {
    std::function<bool(quint8)> write;
    std::function<quint8()> read;
    std::function<void(bool)> addressed;
    std::function<void()> stopped;
};

inline bool i2cSlavePullsLow(const CircuitModelMemory &memory, const QString &prefix = QStringLiteral("i2c/"))
{
    return memory.numbers.value(prefix + "low") != 0;
}

inline void resetI2cSlave(CircuitModelMemory &memory, const QString &prefix = QStringLiteral("i2c/"))
{
    const auto keys = memory.numbers.keys();
    for (const auto &key : keys) if (key.startsWith(prefix)) memory.numbers.remove(key);
}

inline void updateI2cSlave(CircuitModelMemory &memory, bool scl, bool sda,
                          int address, const I2cSlaveCallbacks &callbacks,
                          const QString &prefix = QStringLiteral("i2c/"))
{
    auto &m = memory.numbers;
    auto get = [&](const char *key, int fallback = 0) { return int(m.value(prefix + QLatin1String(key), fallback)); };
    auto set = [&](const char *key, int value) { m.insert(prefix + QLatin1String(key), value); };
    if (!m.contains(prefix + "initialized")) {
        set("initialized", 1); set("scl", scl); set("sda", sda); set("phase", 0); set("low", 0);
        return;
    }
    const bool oldScl = get("scl"), oldSda = get("sda");
    const bool rising = scl && !oldScl, falling = !scl && oldScl;
    // START and repeated START; slave SDA changes are made only while SCL is low.
    if (scl && oldScl && oldSda && !sda) {
        set("phase", 1); set("address", 1); set("bits", 0); set("rx", 0);
        set("matched", 0); set("low", 0); set("reading", 0);
    } else if (scl && oldScl && !oldSda && sda) {
        if (get("matched") && callbacks.stopped) callbacks.stopped();
        set("phase", 0); set("low", 0); set("matched", 0);
    } else {
        const int phase = get("phase");
        if (phase == 1 && rising) {
            const int data = ((get("rx") << 1) | int(sda)) & 255;
            set("rx", data); set("bits", get("bits") + 1);
            if (get("bits") == 8) {
                bool acknowledge = false;
                if (get("address")) {
                    const bool matched = (data >> 1) == address;
                    set("matched", matched); set("reading", data & 1); set("address", 0);
                    acknowledge = matched;
                    if (matched && callbacks.addressed) callbacks.addressed((data & 1) != 0);
                } else if (get("matched") && !get("reading")) {
                    acknowledge = !callbacks.write || callbacks.write(quint8(data));
                }
                set("ack", acknowledge); set("ackStage", 0); set("phase", 2);
            }
        } else if (phase == 2) {
            if (falling && get("ackStage") == 0) { set("low", get("ack")); set("ackStage", 1); }
            else if (rising && get("ackStage") == 1) set("ackStage", 2);
            else if (falling && get("ackStage") == 2) {
                set("low", 0); set("bits", 0); set("rx", 0);
                if (!get("matched") || !get("ack")) set("phase", 0);
                else if (get("reading")) {
                    const int data = callbacks.read ? callbacks.read() : 255;
                    set("tx", data); set("phase", 3); set("low", !(data & 128));
                } else set("phase", 1);
            }
        } else if (phase == 3) {
            if (rising) {
                set("bits", get("bits") + 1);
                if (get("bits") == 8) { set("phase", 4); set("ackStage", 0); }
            } else if (falling) set("low", !(get("tx") & (128 >> get("bits"))));
        } else if (phase == 4) {
            if (falling && get("ackStage") == 0) { set("low", 0); set("ackStage", 1); }
            else if (rising && get("ackStage") == 1) { set("ack", !sda); set("ackStage", 2); }
            else if (falling && get("ackStage") == 2) {
                if (get("ack")) {
                    const int data = callbacks.read ? callbacks.read() : 255;
                    set("tx", data); set("bits", 0); set("phase", 3); set("low", !(data & 128));
                } else { set("phase", 0); set("low", 0); }
            }
        }
    }
    set("scl", scl); set("sda", sda);
}
}}
