#pragma once
#include "CircuitDocument.h"
#include "ComponentCatalog.h"
#include <QByteArray>
#include <QMap>
#include <functional>
#include <algorithm>

namespace studio { namespace arduino {
struct CircuitResult;

// State changes are committed only after a converged electrical solve. Stamping
// may run repeatedly while finding that working point and must not advance time.
struct CircuitModelMemory {
    QMap<QString, double> numbers;
    QMap<QString, QString> strings;
    QMap<QString, QByteArray> bytes;
};

struct CircuitModelContext {
    const CircuitComponent &component;
    const ComponentDefinition &definition;
    const QJsonObject &parameters;
    double dt = 0;
    double time = 0;
    CircuitModelMemory &memory;
    CircuitResult &result;
    std::function<double(const QString &)> voltage;
    std::function<void(const QString &, const QString &, double)> conductance;
    std::function<void(const QString &, const QString &, double)> current;
    // Dependent current a -> b = gm * (V(controlA) - V(controlB)).
    // This stamps the Newton Jacobian, so feedback amplifiers do not rely on
    // explicit one-iteration delayed voltage-source approximations.
    std::function<void(const QString &, const QString &, const QString &, const QString &, double)> transconductance;
    const CircuitDocument *document = nullptr;

    double number(const QString &key, double fallback) const { return parameters.value(key).toDouble(fallback); }
    bool flag(const QString &key, bool fallback = false) const { return parameters.value(key).toBool(fallback); }
    bool hasPin(const QString &id) const {
        for (const auto &pin : definition.pins) if (pin.id == id) return true;
        return false;
    }
    void resistor(const QString &a, const QString &b, double ohms) const {
        if (hasPin(a) && hasPin(b)) conductance(a, b, 1.0 / std::max(0.01, ohms));
    }
    void drive(const QString &pin, const QString &reference, double volts, double ohms = 25.0) const {
        if (!hasPin(pin) || !hasPin(reference)) return;
        const double g = 1.0 / std::max(0.01, ohms);
        conductance(pin, reference, g);
        current(pin, reference, -volts * g);
    }
    double relative(const QString &pin, const QString &reference) const { return voltage(pin) - voltage(reference); }
    bool high(const QString &pin, const QString &ground, double supply = 5.0) const { return relative(pin, ground) > supply * 0.5; }
};

void configureStepperModels(QList<ComponentDefinition> &entries);
bool stampStepperModel(CircuitModelContext &context);
void updateStepperModel(CircuitModelContext &context);

void configureAnalogModels(QList<ComponentDefinition> &entries);
bool stampAnalogModel(CircuitModelContext &context);
void updateAnalogModel(CircuitModelContext &context);
void configureDigitalModels(QList<ComponentDefinition> &entries);
bool stampDigitalModel(CircuitModelContext &context);
void updateDigitalModel(CircuitModelContext &context);
QJsonObject transferDigitalI2c(CircuitModelContext &context, const QJsonObject &request);
void configurePeripheralModels(QList<ComponentDefinition> &entries);
bool stampPeripheralModel(CircuitModelContext &context);
void updatePeripheralModel(CircuitModelContext &context);
QJsonObject transferPeripheralI2c(CircuitModelContext &context, const QJsonObject &request);

}}
