#pragma once

#include "ComponentCatalog.h"
#include <QJsonValue>
#include <QRectF>

class QPainter;

namespace studio { namespace arduino {

enum class ComponentControlKind { Toggle, Momentary, Slider, Knob, Choice };

// One geometry describes both the input target and its visible affordance.
// Rectangles use the same local scene units as the component pins and artwork.
struct ComponentControl {
    QString id;
    QString label;
    QString parameter;
    ComponentControlKind kind = ComponentControlKind::Toggle;
    QRectF rect;
    double minimum = 0;
    double maximum = 1;
    QJsonValue choice;
    QJsonValue defaultValue = QJsonValue(QJsonValue::Undefined);
    QString unit;
    bool overlay = false;
    bool logarithmic = false;
    bool integer = false;
    bool inverted = false;
};

class ComponentInteraction {
public:
    static QList<ComponentControl> controls(const ComponentDefinition &definition,
                                           const QJsonObject &parameters = {});
    static int hitControl(const QList<ComponentControl> &controls, const QPointF &point);
    // Each result is only a parameter delta. Callers retain other parameters,
    // source buffers, wire routes, selection and the running solver state.
    static QJsonObject press(const ComponentControl &control, const QJsonObject &parameters,
                             const QPointF &point);
    static QJsonObject move(const ComponentControl &control, const QJsonObject &parameters,
                            const QPointF &point);
    static QJsonObject release(const ComponentControl &control, const QJsonObject &parameters);
    static double fraction(const ComponentControl &control, const QJsonObject &parameters);
    static QString valueText(const ComponentControl &control, const QJsonObject &parameters);
    // Pictured buttons/knobs are painted by ComponentRenderer. This draws only
    // additional sensor sliders/toggles marked overlay=true.
    static void drawControls(QPainter *painter, const QList<ComponentControl> &controls,
                             const QJsonObject &parameters, bool light);
};

}}
