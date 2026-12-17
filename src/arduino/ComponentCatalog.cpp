#include "ComponentCatalog.h"
#include "ComponentAppearance.h"
#include "CircuitModelSupport.h"
#include "CircuitDocument.h"

namespace studio { namespace arduino {
namespace {

QList<PinDefinition> pair(const QString& a, const QString& b)
{
    return {{a, a, QPointF(0, 30)}, {b, b, QPointF(100, 30)}};
}

ComponentDefinition definition(const QString& id, const QString& name,
                               const QString& category, const QString& model,
                               const QList<PinDefinition>& pins,
                               const QJsonObject& defaults = {})
{
    ComponentDefinition d;
    d.id = id;
    d.name = name;
    d.category = category;
    d.model = model;
    d.pins = pins;
    d.defaults = defaults;
    d.implemented = model != QStringLiteral("unavailable");
    d.status = d.implemented ? QStringLiteral("Модель доступна")
                            : QStringLiteral("Модель запланирована; симуляция пока недоступна");
    return d;
}

ComponentDefinition board(const QString& id, const QString& name, int digital, int analog,
                          const QString& mcu, const QString& fqbn)
{
    QList<PinDefinition> pins;
    const int columns = digital > 14 ? 27 : 14;
    for (int i = 0; i < digital; ++i) {
        const QString pin = QStringLiteral("D%1").arg(i);
        pins.append({pin, pin, QPointF((i % columns) * 12, (i / columns) * 110)});
    }
    for (int i = 0; i < analog; ++i) {
        const QString pin = QStringLiteral("A%1").arg(i);
        pins.append({pin, pin, QPointF(i * 12, digital > 14 ? 140 : 90)});
    }
    pins.append({QStringLiteral("5V"), QStringLiteral("5V"), QPointF(110, 55)});
    pins.append({QStringLiteral("3V3"), QStringLiteral("3V3"), QPointF(135, 55)});
    pins.append({QStringLiteral("GND"), QStringLiteral("GND"), QPointF(160, 55)});
    auto d = definition(id, name, QStringLiteral("Платы"), QStringLiteral("arduino"), pins,
                        {{QStringLiteral("mcu"), mcu}, {QStringLiteral("fqbn"), fqbn},
                         {QStringLiteral("frequency"), 16000000}, {QStringLiteral("voltage"), 5.0},
                         {QStringLiteral("usbPowered"), true}});
    d.status = QStringLiteral("Питание и AVR: режимы прошивки проверяются отдельно");
    return d;
}

ComponentDefinition breadboard(const QString& id, const QString& name, int rows, bool rails)
{
    QList<PinDefinition> pins;
    for (int row = 1; row <= rows; ++row) {
        for (int column = 0; column < 10; ++column) {
            const QString pin = QString(QChar('A' + column)) + QString::number(row);
            const int y = column * 10 + (column >= 5 ? 10 : 0);
            pins.append({pin, pin, QPointF((row - 1) * 10, y)});
        }
        if (rails) {
            const QString suffix = QString::number(row);
            pins.append({QStringLiteral("L+") + suffix, QStringLiteral("+"), QPointF((row - 1) * 10, -30)});
            pins.append({QStringLiteral("L-") + suffix, QStringLiteral("−"), QPointF((row - 1) * 10, -20)});
            pins.append({QStringLiteral("R+") + suffix, QStringLiteral("+"), QPointF((row - 1) * 10, 120)});
            pins.append({QStringLiteral("R-") + suffix, QStringLiteral("−"), QPointF((row - 1) * 10, 130)});
        }
    }
    auto d = definition(id, name, QStringLiteral("Макетные платы"), QStringLiteral("breadboard"), pins,
                        {{QStringLiteral("rows"), rows}, {QStringLiteral("rails"), rails},
                         {QStringLiteral("railSplitAt"), rows > 30 ? 32 : 0}});
    d.status = rows > 30 ? QStringLiteral("Группы A–E/F–J; шины разделены между 31 и 32")
                        : QStringLiteral("Группы A–E/F–J; непрерывные отдельные шины");
    return d;
}

}

const QList<ComponentDefinition>& ComponentCatalog::all()
{
    static const QList<ComponentDefinition> catalog = [] {
        QList<ComponentDefinition> entries;
        const auto add = [&](const QString& id, const QString& name, const QString& category,
                             const QString& model, const QList<PinDefinition>& pins,
                             const QJsonObject& defaults = {}) {
            entries.append(definition(id, name, category, model, pins, defaults));
        };
        const auto planned = [&](const QString& id, const QString& name, const QString& category,
                                 const QStringList& libraries = {}) {
            auto d = definition(id, name, category, QStringLiteral("unavailable"), {});
            d.libraries = libraries;
            entries.append(d);
        };
        const QString passive = QStringLiteral("Пассивные элементы");
        add("resistor", QStringLiteral("Резистор"), passive, "resistor", pair("a", "b"), {{"resistance", 1000.0}});
        add("capacitor", QStringLiteral("Конденсатор"), passive, "capacitor", pair("p", "n"), {{"capacitance", 0.000001}});
        add("capacitor-polarized", QStringLiteral("Поляризованный конденсатор"), passive, "capacitor", pair("p", "n"), {{"capacitance", 0.0001}, {"polarized", true}});
        add("diode", QStringLiteral("Диод"), passive, "diode", pair("p", "n"), {{"forwardVoltage", 0.7}});
        entries.last().status = QStringLiteral("Кусочно-линейная модель; обратный пробой не моделируется");
        add("zener", QStringLiteral("Стабилитрон"), passive, "zener", pair("p", "n"), {{"forwardVoltage", 0.7}, {"zenerVoltage", 5.1}, {"onResistance", 10.0}});
        entries.last().status = QStringLiteral("Кусочно-линейная модель прямой проводимости и обратного пробоя");
        add("inductor", QStringLiteral("Индуктивность"), passive, "inductor", pair("p", "n"), {{"inductance", 0.001}});
        entries.last().status = QStringLiteral("Идеальная катушка; неявный Эйлер, без насыщения и потерь сердечника");
        add("ground", QStringLiteral("Общий провод (GND)"), passive, "ground", {{"gnd", "GND", QPointF(40, 0)}});

        const QString inputs = QStringLiteral("Входы");
        add("button", QStringLiteral("Кнопка (4 вывода)"), inputs, "switch",
            {{"a", "1", QPointF(0, 15)}, {"a2", "2", QPointF(0, 55)},
             {"b", "3", QPointF(100, 15)}, {"b2", "4", QPointF(100, 55)}},
            {{"closed", false}});
        entries.last().status = QStringLiteral("Внутренние пары 1–2 и 3–4; нажатие соединяет стороны");
        entries.last().libraries = QStringList{"EncButton"};
        add("switch", QStringLiteral("Переключатель"), inputs, "switch", pair("a", "b"), {{"closed", false}});
        planned("slide-switch", QStringLiteral("Ползунковый переключатель (3 контакта)"), inputs);
        add("potentiometer", QStringLiteral("Потенциометр"), inputs, "potentiometer",
            {{"a", "1", QPointF(0, 40)}, {"w", QStringLiteral("движок"), QPointF(50, 0)}, {"b", "3", QPointF(100, 40)}},
            {{"resistance", 10000.0}, {"position", 0.5}});
        for (const auto& item : QList<QPair<QString, QString>>{
                 {"photoresistor", QStringLiteral("Фоторезистор")},
                 {"flex-sensor", QStringLiteral("Датчик изгиба")}}) {
            add(item.first, item.second, inputs, "resistor", pair("a", "b"), {{"resistance", 10000.0}});
            entries.last().status = QStringLiteral("Резистивный эквивалент: сопротивление задаётся вручную");
        }
        planned("photodiode", QStringLiteral("Фотодиод"), inputs);
        planned("light-sensor", QStringLiteral("Световой датчик"), inputs);
        planned("impact-sensor", QStringLiteral("Датчик удара"), inputs);
        planned("ir-receiver", QStringLiteral("ИК-приёмник"), inputs, {"IRremote", "NecDecoder"});
        planned("ultrasonic-hcsr04", QStringLiteral("Ультразвуковой HC-SR04 (4 контакта)"), inputs, {"GyverPing"});
        planned("ultrasonic-three-pin", QStringLiteral("Ультразвуковой датчик (3 контакта)"), inputs);
        planned("pir", QStringLiteral("PIR-датчик движения"), inputs);
        planned("soil-moisture", QStringLiteral("Датчик влажности почвы"), inputs);
        planned("tilt-sensor", QStringLiteral("Датчик наклона"), inputs, {"EncButton"});
        planned("temperature-tmp36", QStringLiteral("Датчик температуры TMP36"), inputs);
        planned("gas-sensor", QStringLiteral("Датчик газа"), inputs);
        planned("keypad-4x4", QStringLiteral("Клавиатура 4×4"), inputs, {"Keypad", "GyverKey"});
        for (int count : {2, 4, 6})
            planned(QStringLiteral("dip-switch-%1").arg(count), QStringLiteral("DIP-переключатель ×%1").arg(count), inputs, {"EncButton"});

        const QString outputs = QStringLiteral("Выходы");
        add("led", QStringLiteral("Светодиод"), outputs, "led", pair("p", "n"), {{"forwardVoltage", 2.0}, {"color", "#e44141"}});
        entries.last().status = QStringLiteral("Яркость по току; учебная модель повреждения при перегрузке");
        planned("led-rgb", QStringLiteral("RGB-светодиод (4 вывода)"), outputs);
        planned("lamp", QStringLiteral("Лампа"), outputs);
        planned("neopixel", "NeoPixel", outputs, {"Adafruit NeoPixel", "microLED"});
        for (int count : {12, 16, 24})
            planned(QStringLiteral("neopixel-ring-%1").arg(count), QStringLiteral("Кольцо NeoPixel ×%1").arg(count), outputs, {"Adafruit NeoPixel", "microLED"});
        for (int count : {4, 6, 8, 10, 12, 16, 20})
            planned(QStringLiteral("neopixel-strip-%1").arg(count), QStringLiteral("Полоса NeoPixel ×%1").arg(count), outputs, {"Adafruit NeoPixel", "microLED"});
        planned("vibration-motor", QStringLiteral("Вибропривод"), outputs);
        planned("dc-motor", QStringLiteral("Двигатель постоянного тока"), outputs, {"GyverMotor2"});
        planned("gearmotor", QStringLiteral("Мотор-редуктор"), outputs, {"GyverMotor2"});
        planned("encoder-motor", QStringLiteral("Двигатель с энкодером"), outputs, {"GyverMotor2"});
        planned("micro-servo", QStringLiteral("Микросервопривод"), outputs, {"Servo", "ServoSmooth"});
        planned("piezo", QStringLiteral("Пьезоэлемент"), outputs);
        planned("ir-remote", QStringLiteral("ИК-пульт"), outputs, {"IRremote", "NecDecoder"});
        planned("seven-segment", QStringLiteral("Семисегментный индикатор"), outputs, {"GyverSegment"});
        planned("seven-segment-four", QStringLiteral("Четырёхразрядный индикатор"), outputs, {"SevSeg", "GyverSegment"});
        planned("lcd-16x2", QStringLiteral("LCD 16×2 (параллельный)"), outputs, {"LiquidCrystal"});
        planned("lcd-16x2-i2c", QStringLiteral("LCD 16×2 (I2C-backpack)"), outputs, {"LiquidCrystal_I2C", "GyverLCD"});

        const QString power = QStringLiteral("Питание");
        add("ac-source", QStringLiteral("Источник переменного напряжения 50 Гц"), power, "voltage-source",
            pair("p", "n"), {{"rmsVoltage", 220.0}, {"enabled", true}});
        entries.last().status = QStringLiteral("Синусоида, 0–220 В (действующее значение)");
        add("voltage-source", QStringLiteral("Регулируемый источник питания"), power, "voltage-source", pair("p", "n"), {{"voltage", 5.0}});
        for (const auto& item : QList<QPair<QString, double>>{{"battery-9v", 9.0}, {"battery-1v5", 1.5}, {"battery-3v", 3.0}}) {
            add(item.first, QStringLiteral("Батарея %1 В").arg(item.second), power, "voltage-source", pair("p", "n"), {{"voltage", item.second}});
            entries.last().status = QStringLiteral("Идеальный источник постоянного напряжения");
        }
        planned("solar-cell", QStringLiteral("Солнечная батарея"), power);
        planned("potato-battery", QStringLiteral("Батарея из картофеля"), power);
        planned("lemon-battery", QStringLiteral("Батарея из лимона"), power);

        entries.append(breadboard("breadboard-mini", QStringLiteral("Малая макетная плата"), 17, false));
        entries.append(breadboard("breadboard-half", QStringLiteral("Средняя макетная плата"), 30, true));
        entries.append(breadboard("breadboard-full", QStringLiteral("Большая макетная плата"), 63, true));
        entries.append(board("arduino-uno", "Arduino Uno R3", 14, 6, "atmega328p", "arduino:avr:uno"));
        entries.append(board("arduino-nano", "Arduino Nano (ATmega328P)", 14, 8, "atmega328p", "arduino:avr:nano:cpu=atmega328"));
        entries.append(board("arduino-mega", "Arduino Mega 2560", 54, 16, "atmega2560", "arduino:avr:mega:cpu=atmega2560"));
        planned("microbit", "micro:bit", QStringLiteral("Платы"));
        entries.last().status = QStringLiteral("В исходном каталоге; модель и программирование требуют определения");
        planned("microbit-breakout", QStringLiteral("micro:bit с переходной платой"), QStringLiteral("Платы"));
        entries.last().status = QStringLiteral("В исходном каталоге; модель и программирование требуют определения");
        planned("attiny-unspecified", QStringLiteral("ATtiny (модель не определена)"), QStringLiteral("Платы"));
        entries.last().status = QStringLiteral("Точная маркировка и поддержка программирования не определены");

        const QString instruments = QStringLiteral("Приборы");
        add("multimeter", QStringLiteral("Мультиметр"), instruments, "multimeter", pair("p", "n"), {{"mode", "voltage"}});
        entries.last().status = QStringLiteral("Напряжение: вход 10 МОм; ток: шунт 0,01 Ом (mode voltage/current)");
        add("ammeter", QStringLiteral("Амперметр"), instruments, "ammeter", pair("p", "n"));
        entries.last().status = QStringLiteral("Последовательное включение; шунт 0,01 Ом");
        add("signal-generator", QStringLiteral("Генератор сигналов"), instruments, "signal-generator", pair("p", "n"),
            {{"frequency", 1.0}, {"amplitude", 2.5}, {"offset", 2.5}, {"waveform", "sine"}, {"outputResistance", 50.0}});
        entries.last().status = QStringLiteral("sine/square/triangle; частота в Гц, амплитуда и смещение в В, выход 50 Ом");
        add("oscilloscope", QStringLiteral("Осциллограф (пробник)"), instruments, "oscilloscope", pair("p", "n"));
        entries.last().status = QStringLiteral("Вход 1 МОм; напряжение на каждом шаге расчёта; полоса ограничена шагом");

        const QString analog = QStringLiteral("Аналоговые ИС");
        planned("timer-555", QStringLiteral("Таймер 555"), analog);
        planned("timer-556", QStringLiteral("Двойной таймер 556"), analog);
        planned("opamp", QStringLiteral("Операционный усилитель"), analog);
        planned("comparator-lm339", QStringLiteral("Компаратор LM339"), analog);
        planned("comparator-lm393", QStringLiteral("Компаратор LM393"), analog);
        planned("optocoupler-4n35", QStringLiteral("Оптрон 4N35"), analog);

        const QString control = QStringLiteral("Силовые элементы");
        planned("transistor-npn", QStringLiteral("Транзистор NPN"), control);
        planned("transistor-pnp", QStringLiteral("Транзистор PNP"), control);
        planned("mosfet-n", QStringLiteral("N-канальный MOSFET"), control);
        planned("mosfet-p", QStringLiteral("P-канальный MOSFET"), control);
        planned("mosfet-n-depletion", QStringLiteral("N-MOSFET обеднённого типа"), control);
        planned("mosfet-p-depletion", QStringLiteral("P-MOSFET обеднённого типа"), control);
        planned("darlington-tip120", QStringLiteral("Транзистор TIP120"), control);
        planned("relay", QStringLiteral("Реле (общая модель)"), control);
        planned("relay-spdt", QStringLiteral("Однополюсное реле (SPDT)"), control);
        planned("relay-dpdt", QStringLiteral("Двухполюсное реле (DPDT)"), control);
        planned("regulator-5v", QStringLiteral("Стабилизатор напряжения 5 В"), control);
        planned("regulator-3v3", QStringLiteral("Стабилизатор напряжения 3,3 В"), control);
        planned("motor-driver-l293d", QStringLiteral("Драйвер двигателя L293D"), control, {"GyverMotor2"});
        planned("pin-header", QStringLiteral("Разъём с 8 выводами"), QStringLiteral("Соединители"));
        planned("usb-connector", QStringLiteral("USB-разъём"), QStringLiteral("Соединители"));

        const QString logic = QStringLiteral("Логика");
        for (const auto& item : QList<QPair<QString, QString>>{
                 {"and", QStringLiteral("И")}, {"or", QStringLiteral("ИЛИ")},
                 {"not", QStringLiteral("НЕ")}, {"nand", QStringLiteral("И-НЕ")},
                 {"nor", QStringLiteral("ИЛИ-НЕ")}, {"xor", QStringLiteral("Исключающее ИЛИ")}}) {
            QList<PinDefinition> pins{{"A", "A", QPointF(0, 20)}};
            if (item.first != "not") pins.append({"B", "B", QPointF(0, 60)});
            pins.append({"Y", "Y", QPointF(100, 40)});
            pins.append({"VCC", "VCC", QPointF(35, 0)});
            pins.append({"GND", "GND", QPointF(65, 80)});
            add("logic-" + item.first, QStringLiteral("Логический элемент ") + item.second,
                logic, "logic-" + item.first, pins, {{"threshold", 2.5}});
            entries.last().status = QStringLiteral("Идеальная логика с питанием; не корпус конкретной ИС");
        }
        for (const QString& chip : QStringList{"74HC00", "74HC02", "74HC08", "74HC32", "74HC86", "74HC04", "74HC14", "74HC132", "74HC10", "74HC11", "74HC27", "74HC21", "74HC20", "74HC73", "74HC74", "74HC75", "74HC93", "74HC283", "74HC4017", "CD4511"})
            planned(QStringLiteral("ic-") + chip.toLower(), chip, logic);
        planned("ic-74hc595", QStringLiteral("Сдвиговый регистр 74HC595"), logic, {"GyverShift"});
        planned("ic-pcf8574", QStringLiteral("Расширитель портов PCF8574"), logic, {"PCF8574"});
        configureAnalogModels(entries);
        configureDigitalModels(entries);
        configurePeripheralModels(entries);
        configureStepperModels(entries);
        // Electrical IDs remain stable; artwork owns physical contact geometry.
        // Applying this once makes wires, insertion, hit testing and rendering
        // use the exact same pin locations instead of independent approximations.
        for (auto &entry : entries) {
            const auto physicalPins = ComponentAppearance::pins(entry.id);
            if (!physicalPins.isEmpty()) {
                const auto labelledPins = entry.pins;
                entry.pins = physicalPins;
                for (auto &pin : entry.pins) for (const auto &labelled : labelledPins)
                    if (labelled.id == pin.id && labelled.label != labelled.id) {
                        pin.label = labelled.label;
                        break;
                    }
            }
            const auto physicalDefaults = ComponentAppearance::defaults(entry.id);
            for (auto it = physicalDefaults.begin(); it != physicalDefaults.end(); ++it)
                entry.defaults.insert(it.key(), it.value());
            if (entry.id == QLatin1String("breadboard-full") && entry.defaults.value("railHoles").toInt() == 50)
                entry.status = QStringLiteral("64 ряда A–E/F–J; по 50 гнёзд на шину, разрыв между 25 и 26");
            // The user's supplied pictures define the selectable inventory.
            // Resistor and potentiometer are confirmed parts of their circuit
            // and feedback; the remaining vector/legacy entries stay loadable.
            entry.catalogVisible = (ComponentAppearance::has(entry.id) ||
                entry.id == QLatin1String("resistor") || entry.id == QLatin1String("potentiometer")) &&
                entry.id != QLatin1String("ammeter") && entry.id != QLatin1String("transistor-npn-single");
        }
        return entries;
    }();
    return catalog;
}

const ComponentDefinition* ComponentCatalog::find(const QString& id)
{
    if (id == QLatin1String(wireJunctionType)) {
        static const auto junction = [] {
            auto part = definition(wireJunctionType, QStringLiteral("Узел соединения"), {}, wireJunctionType,
                                   {{wireJunctionPin, QStringLiteral("Узел соединения"), {}}});
            part.catalogVisible = false;
            return part;
        }();
        return &junction;
    }
    const auto& entries = all();
    for (const auto& entry : entries)
        if (entry.id == id) return &entry;
    return nullptr;
}

}}
