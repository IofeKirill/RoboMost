#pragma once
#include "CircuitDocument.h"
#include <QMap>
#include <algorithm>

namespace studio::arduino {
// Floating reset and analog reference lines use the AVR default, not the solver's zero for an open net.
inline QMap<QString, double> avrCircuitInputs(const CircuitDocument &doc, const CircuitComponent &board,
                                             const QMap<QString, double> &voltages) {
    QMap<QString, double> inputs;
    const auto prefix = board.id + ':';
    for (auto it = voltages.cbegin(); it != voltages.cend(); ++it) {
        if (!it.key().startsWith(prefix)) continue;
        const auto pin = it.key().mid(prefix.size());
        if (pin == "RESET" || pin == "AREF" || pin == "AVCC") {
            const PinRef endpoint{board.id, pin};
            const bool connected = std::any_of(doc.wires.cbegin(), doc.wires.cend(), [&](const auto &wire) {
                return wire.from == endpoint || wire.to == endpoint;
            });
            if (!connected) continue;
        }
        inputs[pin] = it.value();
    }
    return inputs;
}
}
