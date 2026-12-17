#include "ComponentInteraction.h"
#include "ComponentAppearance.h"

#include <QFont>
#include <QPainter>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace studio { namespace arduino {
namespace {
using Kind = ComponentControlKind;
constexpr double pi = 3.14159265358979323846;

QJsonValue current(const ComponentControl &control, const QJsonObject &parameters)
{
    // These controls describe an environment while the saved legacy model is
    // a resistor equivalent. Reading back the physical value prevents two UI
    // values disagreeing when an older project contains only resistance.
    const QString physical = control.parameter == "gasLevel" ? QStringLiteral("gasResistance") : QStringLiteral("resistance");
    if ((control.parameter == "lightLevel" || control.parameter == "bendAngle" || control.parameter == "gasLevel") && parameters.contains(physical)) {
        const double resistance = parameters.value(physical).toDouble(-1);
        if (std::isfinite(resistance) && resistance > 0) {
            const double value = control.parameter == "bendAngle" ? 180 * std::log10(resistance / 10000.0)
                                                                 : 25 * std::log10(1000000.0 / resistance);
            return std::clamp(value, control.minimum, control.maximum);
        }
    }
    return parameters.contains(control.parameter) ? parameters.value(control.parameter) : control.defaultValue;
}

QRectF inputRect(const ComponentControl &control)
{
    return control.overlay && control.kind == Kind::Slider ? control.rect.adjusted(0, 14, 0, 0) : control.rect;
}

QRectF normalized(const QRectF &art, double x, double y, double width, double height)
{
    return {art.left() + x * art.width(), art.top() + y * art.height(), width * art.width(), height * art.height()};
}

QRectF footprint(const ComponentDefinition &definition)
{
    QRectF result = ComponentAppearance::bounds(definition.id);
    for (const auto &pin : definition.pins)
        result = result.united(QRectF(pin.position - QPointF(.1, .1), QSizeF(.2, .2)));
    return result.isEmpty() ? QRectF(0, 0, 40, 40) : result;
}

ComponentControl makeControl(const QString &id, const QString &label, const QString &parameter,
                             Kind kind, const QRectF &rect, const QJsonValue &choice = {})
{
    ComponentControl control;
    control.id = id; control.label = label; control.parameter = parameter;
    control.kind = kind; control.rect = rect; control.choice = choice;
    return control;
}

QSet<int> sections(const QJsonValue &value)
{
    QSet<int> result;
    for (const auto &entry : value.toString().split(',', Qt::SkipEmptyParts)) {
        bool ok = false; const int section = entry.trimmed().toInt(&ok);
        if (ok && section > 0) result.insert(section);
    }
    return result;
}

QString sectionText(const QSet<int> &values)
{
    auto ordered = values.values(); std::sort(ordered.begin(), ordered.end());
    QStringList text; for (const auto value : ordered) text.append(QString::number(value));
    return text.join(',');
}

double number(const ComponentControl &control, const QJsonObject &parameters)
{
    const auto value = current(control, parameters);
    const double numeric = value.isBool() ? (value.toBool() ? 1.0 : 0.0) : value.toDouble(control.minimum);
    return std::isfinite(numeric) ? std::clamp(numeric, control.minimum, control.maximum) : control.minimum;
}
}

QList<ComponentControl> ComponentInteraction::controls(const ComponentDefinition &definition,
                                                      const QJsonObject &parameters)
{
    QList<ComponentControl> result;
    const QString id = definition.id;
    const QRectF art = ComponentAppearance::bounds(id).isEmpty() ? footprint(definition) : ComponentAppearance::bounds(id);
    const auto addSensor = [&](const QString &parameter, const QString &label, const QString &unit,
                               double low, double high, bool logarithmic = false, bool integer = false,
                               bool inverted = false) {
        const auto body = footprint(definition);
        auto control = makeControl(id + '/' + parameter, label, parameter, Kind::Slider,
                                   QRectF(body.center().x() - 52, body.top() - 40, 104, 28));
        control.minimum = low; control.maximum = high; control.unit = unit; control.overlay = true;
        control.logarithmic = logarithmic; control.integer = integer; control.inverted = inverted;
        result.append(control);
    };
    const auto addToggle = [&](const QString &parameter, const QString &label, Kind kind) {
        const auto body = footprint(definition);
        auto control = makeControl(id + '/' + parameter, label, parameter, kind,
                                   QRectF(body.center().x() - 52, body.top() - 30, 104, 18), true);
        control.overlay = true; result.append(control);
    };

    if (id == "potentiometer") {
        auto control = makeControl("potentiometer/position", QStringLiteral("Положение"), "position", Kind::Knob,
                                   QRectF(2, -28, 16, 16));
        control.unit = "%"; result.append(control);
    } else if (id == "button") {
        result.append(makeControl("button/press", QStringLiteral("Нажать кнопку"), "closed", Kind::Momentary,
                                  normalized(art, .21, .27, .58, .45), true));
    } else if (id == "switch" || id == "slide-switch") {
        result.append(makeControl(id + "/toggle", QStringLiteral("Переключить"), id == "switch" ? "closed" : "position",
                                  Kind::Toggle, id == "switch" ? footprint(definition).adjusted(5, 0, -5, 0)
                                                               : normalized(art, .15, .2, .7, .64),
                                  id == "switch" ? QJsonValue(true) : QJsonValue(1)));
    } else if (id.startsWith("dip-switch-")) {
        const int count = id == "dip-switch-2" ? 1 : id == "dip-switch-4" ? 4 : 6;
        for (int n = 0; n < count; ++n) {
            const double x = count == 1 ? .33 : count == 4 ? .105 + n * .22 : .094 + n * .146;
            const double width = count == 1 ? .34 : count == 4 ? .12 : .093;
            result.append(makeControl(id + QStringLiteral("/%1").arg(n + 1), QStringLiteral("Секция %1").arg(n + 1),
                                      "switches", Kind::Toggle, normalized(art, x, count == 1 ? .33 : count == 4 ? .32 : .27,
                                                                          width, count == 1 ? .4 : count == 4 ? .38 : .39), n + 1));
        }
    } else if (id == "keypad-4x4") {
        const QString keys = QStringLiteral("123A456B789C*0#D");
        for (int row = 0; row < 4; ++row) for (int column = 0; column < 4; ++column) {
            const QString key(keys[row * 4 + column]);
            result.append(makeControl("keypad/" + key, key, "pressedKey", Kind::Momentary,
                                      normalized(art, .11 + column * .201, .11 + row * .146, .17, .128), key));
        }
    } else if (id == "ir-remote") {
        // Command values belong to this generic 21-key NEC model. Physical
        // remotes may use another address/command assignment.
        const QStringList labels{QStringLiteral("Питание"), QStringLiteral("Громче"), QStringLiteral("Функция / стоп"), QStringLiteral("Назад"),
                                 QStringLiteral("Пауза / пуск"), QStringLiteral("Вперёд"), QStringLiteral("Вниз"), QStringLiteral("Тише"),
                                 QStringLiteral("Вверх"), "0", QStringLiteral("Эквалайзер"), QStringLiteral("Повтор"), "1", "2", "3", "4", "5", "6", "7", "8", "9"};
        const int commands[]{0x45,0x46,0x47,0x44,0x40,0x43,0x07,0x15,0x09,0x16,0x19,0x0d,0x0c,0x18,0x5e,0x08,0x1c,0x5a,0x42,0x52,0x4a};
        const double rows[]{.112,.237,.366,.497,.626,.751,.883};
        const double columns[]{.207,.503,.793};
        for (int n = 0; n < 21; ++n)
            result.append(makeControl(QStringLiteral("remote/%1").arg(n), labels[n], "command", Kind::Momentary,
                                      normalized(art, columns[n % 3] - .116, rows[n / 3] - .06, .232, .12), commands[n]));
    } else if (id == "ac-source") {
        auto knob=makeControl("supply/rmsVoltage",QStringLiteral("Действующее напряжение, В"),"rmsVoltage",Kind::Knob,
                              normalized(art,.68,.095,.23,.28));
        knob.minimum=0; knob.maximum=220; knob.defaultValue=220; knob.unit=QStringLiteral("В");
        result.append(knob);
        auto power=makeControl("supply/enabled",QStringLiteral("Включить питание"),"enabled",Kind::Toggle,
                               normalized(art,.04,.835,.24,.14),true);
        power.defaultValue=true;
        result.append(power);
    } else if (id == "voltage-source") {
        const QStringList keys{"voltage", "currentLimit"};
        const QStringList labels{QStringLiteral("Напряжение"), QStringLiteral("Ограничение тока")};
        for (int n = 0; n < 2; ++n) {
            auto control = makeControl("supply/" + keys[n], labels[n], keys[n], Kind::Knob,
                                       normalized(art, .68, .095 + n * .375, .23, .28));
            control.minimum = n == 0 ? 0 : .001; control.maximum = n == 0 ? 30 : 5;
            control.unit = n == 0 ? QStringLiteral("В") : QStringLiteral("А");
            if (n == 1) control.defaultValue = 2;
            result.append(control);
        }
        auto power = makeControl("supply/enabled", QStringLiteral("Включить питание"), "enabled", Kind::Toggle,
                                 normalized(art, .04, .835, .24, .14), true);
        power.defaultValue = true; result.append(power);
    } else if (id == "multimeter") {
        const QStringList modes{"voltage", "current", "resistance"};
        const QStringList labels{QStringLiteral("Измерить напряжение"), QStringLiteral("Измерить ток"), QStringLiteral("Измерить сопротивление")};
        for (int n = 0; n < 3; ++n) {
            auto control = makeControl("meter/" + modes[n], labels[n], "mode", Kind::Choice,
                                       normalized(art, .88, .16 + n * .2225, .075, .18), modes[n]);
            control.defaultValue = QStringLiteral("voltage"); result.append(control);
        }
    } else if (id == "signal-generator") {
        const QStringList waves{"square", "sine", "triangle"};
        const QStringList names{QStringLiteral("Прямоугольный сигнал"), QStringLiteral("Синус"), QStringLiteral("Треугольный сигнал")};
        for (int n = 0; n < 3; ++n)
            result.append(makeControl("generator/" + waves[n], names[n], "waveform", Kind::Choice,
                                      normalized(art, .596 + n * .129, .078, .105, .17), waves[n]));
        const QStringList keys{"frequency", "amplitude", "offset"};
        const QStringList labels{QStringLiteral("Частота"), QStringLiteral("Амплитуда"), QStringLiteral("Смещение")};
        for (int n = 0; n < 3; ++n) {
            auto control = makeControl("generator/" + keys[n], labels[n], keys[n], Kind::Knob,
                                       normalized(art, .4, .067 + n * .273, .13, .20));
            control.minimum = n == 0 ? 1 : n == 1 ? 0 : -5; control.maximum = n == 0 ? 1e6 : n == 1 ? 10 : 5;
            control.logarithmic = n == 0; control.unit = n == 0 ? QStringLiteral("Гц") : QStringLiteral("В"); result.append(control);
        }
        auto power = makeControl("generator/enabled", QStringLiteral("Включить генератор"), "enabled", Kind::Toggle,
                                 normalized(art, .025, .88, .14, .09), true);
        power.defaultValue = true; result.append(power);
    } else if (id == "temperature-tmp36") addSensor("temperature", QStringLiteral("Температура"), QStringLiteral("°C"), -40, 125, false, true);
    else if (id == "soil-moisture") addSensor("moisture", QStringLiteral("Влажность"), "%", 0, 100, false, true);
    else if (id == "photodiode" || id == "light-sensor") addSensor("illuminance", QStringLiteral("Свет"), QStringLiteral("лк"), 0, 1000, false, true);
    else if (id == "photoresistor") addSensor("lightLevel", QStringLiteral("Свет"), "%", 0, 100, false, true);
    else if (id == "flex-sensor") addSensor("bendAngle", QStringLiteral("Изгиб"), QStringLiteral("°"), 0, 180, false, true);
    else if (id == "impact-sensor") addSensor("force", QStringLiteral("Усилие"), QStringLiteral("Н"), 0, 100, false, true);
    else if (id == "gas-sensor") addSensor("gasLevel", QStringLiteral("Газ"), "%", 0, 100, false, true);
    else if (id == "ultrasonic-three-pin" || id == "ultrasonic-hcsr04") addSensor("distance", QStringLiteral("Расстояние"), QStringLiteral("см"), 2, 300, false, true);
    else if (id == "solar-cell") addSensor("illumination", QStringLiteral("Освещённость"), "%", 0, 100, false, true);
    else if (id == "pir") addToggle("motion", QStringLiteral("Движение"), Kind::Toggle);
    else if (id == "ir-receiver") addToggle("active", QStringLiteral("ИК-сигнал"), Kind::Momentary);

    for (auto &control : result) if (control.defaultValue.isUndefined() && definition.defaults.contains(control.parameter))
        control.defaultValue = definition.defaults.value(control.parameter);
    for (auto &control : result) if (control.defaultValue.isUndefined()) {
        QJsonObject legacy = definition.defaults; for (auto it=parameters.begin();it!=parameters.end();++it) legacy.insert(it.key(),it.value());
        control.defaultValue = current(control, legacy);
    }
    return result;
}

int ComponentInteraction::hitControl(const QList<ComponentControl> &controls, const QPointF &point)
{
    if (!std::isfinite(point.x()) || !std::isfinite(point.y())) return -1;
    for (int n = controls.size() - 1; n >= 0; --n) {
        const auto &control = controls[n]; if (!inputRect(control).contains(point)) continue;
        if (control.kind == Kind::Knob) {
            const auto radius = control.rect.size() / 2; const auto delta = point - control.rect.center();
            if (radius.width() <= 0 || radius.height() <= 0 || std::pow(delta.x() / radius.width(), 2) + std::pow(delta.y() / radius.height(), 2) > 1) continue;
        }
        return n;
    }
    return -1;
}

QJsonObject ComponentInteraction::press(const ComponentControl &control, const QJsonObject &parameters, const QPointF &point)
{
    if (control.kind == Kind::Slider || control.kind == Kind::Knob) return move(control, parameters, point);
    if (control.kind == Kind::Choice) return {{control.parameter, control.choice}};
    if (control.kind == Kind::Momentary) {
        if (control.parameter == "command") return {{"command", control.choice}, {"transmitting", true}};
        return {{control.parameter, control.parameter == "pressedKey" ? control.choice : QJsonValue(true)}};
    }
    if (control.parameter == "switches") {
        auto enabled = sections(current(control, parameters)); const int section = control.choice.toInt();
        if (enabled.contains(section)) enabled.remove(section); else enabled.insert(section);
        return {{"switches", sectionText(enabled)}};
    }
    const auto value = current(control, parameters);
    if (value.isBool() || control.choice.isBool()) return {{control.parameter, !value.toBool(control.defaultValue.toBool(false))}};
    return {{control.parameter, value.toDouble() == 0 ? 1 : 0}};
}

QJsonObject ComponentInteraction::move(const ComponentControl &control, const QJsonObject &, const QPointF &point)
{
    if (!std::isfinite(point.x()) || !std::isfinite(point.y()) || control.maximum <= control.minimum) return {};
    double unit = 0;
    if (control.kind == Kind::Slider) {
        if (control.rect.width() <= 0) return {};
        const double margin = control.rect.width() > 12 ? 5 : 0;
        unit = std::clamp((point.x() - control.rect.left() - margin) / (control.rect.width() - 2 * margin), 0.0, 1.0);
    } else if (control.kind == Kind::Knob) {
        const auto delta = point - control.rect.center();
        if (std::hypot(delta.x(), delta.y()) < std::min(control.rect.width(), control.rect.height()) * .12) return {};
        const double angle = std::atan2(delta.x(), -delta.y()) * 180 / pi;
        unit = (std::clamp(angle, -135.0, 135.0) + 135) / 270;
    } else return {};
    if (control.inverted) unit = 1 - unit;
    double value = control.logarithmic && control.minimum > 0
        ? control.minimum * std::pow(control.maximum / control.minimum, unit)
        : control.minimum + unit * (control.maximum - control.minimum);
    if (control.integer) value = std::round(value);
    value = std::clamp(value, control.minimum, control.maximum);
    QJsonObject delta{{control.parameter, value}};
    // Educational environment conversion, not calibration of a particular
    // physical sensor. The solver still consumes its existing resistance key.
    if (control.parameter == "lightLevel") delta.insert("resistance", 1000000.0 * std::pow(.0001, value / 100));
    else if (control.parameter == "bendAngle") delta.insert("resistance", 10000.0 * std::pow(10.0, value / 180));
    else if (control.parameter == "gasLevel") delta.insert("gasResistance", 1000000.0 * std::pow(.0001, value / 100));
    return delta;
}

QJsonObject ComponentInteraction::release(const ComponentControl &control, const QJsonObject &)
{
    if (control.kind != Kind::Momentary) return {};
    if (control.parameter == "command") return {{"transmitting", false}};
    return {{control.parameter, control.parameter == "pressedKey" ? QJsonValue(QString()) : QJsonValue(false)}};
}

double ComponentInteraction::fraction(const ComponentControl &control, const QJsonObject &parameters)
{
    const auto value = current(control, parameters);
    if (control.parameter == "switches") return sections(value).contains(control.choice.toInt()) ? 1 : 0;
    if (control.kind == Kind::Choice || (control.kind == Kind::Momentary && control.parameter == "pressedKey")) return value == control.choice ? 1 : 0;
    if (control.kind == Kind::Momentary && control.parameter == "command") return parameters.value("transmitting").toBool() && value == control.choice ? 1 : 0;
    if (control.kind == Kind::Toggle || control.kind == Kind::Momentary) return value.isBool() ? (value.toBool() ? 1 : 0) : value.toDouble() != 0 ? 1 : 0;
    if (control.maximum <= control.minimum) return 0;
    const double numeric = number(control, parameters);
    double unit = control.logarithmic && control.minimum > 0
        ? std::log(numeric / control.minimum) / std::log(control.maximum / control.minimum)
        : (numeric - control.minimum) / (control.maximum - control.minimum);
    unit = std::clamp(unit, 0.0, 1.0); return control.inverted ? 1 - unit : unit;
}

QString ComponentInteraction::valueText(const ComponentControl &control, const QJsonObject &parameters)
{
    const auto value = current(control, parameters);
    if (control.kind == Kind::Toggle || control.kind == Kind::Momentary) return fraction(control, parameters) > .5 ? QStringLiteral("Да") : QStringLiteral("Нет");
    if (control.kind == Kind::Choice) return value.toString();
    double numeric = number(control, parameters); QString unit = control.unit;
    if (control.parameter == "position" && unit == "%") numeric *= 100;
    else if (unit == QStringLiteral("Ом")) {
        if (std::abs(numeric) >= 1e6) { numeric /= 1e6; unit = QStringLiteral("МОм"); }
        else if (std::abs(numeric) >= 1000) { numeric /= 1000; unit = QStringLiteral("кОм"); }
    } else if (unit == QStringLiteral("Гц")) {
        if (std::abs(numeric) >= 1e6) { numeric /= 1e6; unit = QStringLiteral("МГц"); }
        else if (std::abs(numeric) >= 1000) { numeric /= 1000; unit = QStringLiteral("кГц"); }
    }
    return QString::number(numeric, 'g', 4) + (unit.isEmpty() ? QString() : ' ' + unit);
}

void ComponentInteraction::drawControls(QPainter *painter, const QList<ComponentControl> &controls,
                                        const QJsonObject &parameters, bool light)
{
    if (!painter) return;
    painter->save(); painter->setRenderHint(QPainter::Antialiasing);
    const QColor ink(light ? "#183d35" : "#d8e9f0"), background(light ? "#f3f6ee" : "#1b3041"), accent(light ? "#25825d" : "#62d7ac");
    QFont font = painter->font(); font.setPixelSize(7); painter->setFont(font);
    for (const auto &control : controls) {
        if (!control.overlay) continue;
        const auto rect = control.rect; const double unit = fraction(control, parameters);
        const auto active = inputRect(control);
        painter->setPen(QPen(light ? QColor("#81998e") : QColor("#72919d"), .7)); painter->setBrush(background); painter->drawRoundedRect(active, 3, 3);
        if (control.kind == Kind::Slider) {
            painter->setPen(ink); painter->drawText(QRectF(rect.left(), rect.top(), rect.width(), 10), Qt::AlignLeft | Qt::AlignVCenter,
                                                   control.label + ": " + valueText(control, parameters));
            const double x = active.left() + 5 + unit * (active.width() - 10); painter->setPen(QPen(accent, 1.4));
            painter->drawLine(QPointF(active.left() + 5, active.center().y()), QPointF(active.right() - 5, active.center().y()));
            painter->setBrush(accent); painter->setPen(QPen(ink, .6)); painter->drawEllipse(QPointF(x, active.center().y()), 3.5, 4.5);
        } else {
            painter->setPen(ink); painter->drawText(rect.adjusted(5, 0, -23, 0), Qt::AlignLeft | Qt::AlignVCenter, control.label);
            painter->setBrush(unit > .5 ? accent : light ? QColor("#bcc8c3") : QColor("#586975")); painter->setPen(QPen(ink, .7));
            painter->drawEllipse(QPointF(rect.right() - 11, rect.center().y()), 4, 4);
        }
    }
    painter->restore();
}

}}
