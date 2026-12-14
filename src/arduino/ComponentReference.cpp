#include "../app/ApplicationPaths.h"
#include "ComponentReference.h"
#include "ComponentCatalog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

namespace studio { namespace arduino {
namespace {
const QJsonObject &records()
{
    static const QJsonObject data = [] {
        QStringList paths{
            QDir(ApplicationPaths::dataDirectory()).filePath("resources/arduino/reference/components.json"),
            QDir::current().filePath("resources/arduino/reference/components.json")};
#ifdef STUDIO_SOURCE_DIR
        paths.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/arduino/reference/components.json");
#endif
        paths.append(QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath())
                         .filePath("../../resources/arduino/reference/components.json"));
        for (const auto &path : paths) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) continue;
            QJsonParseError error;
            const auto root = QJsonDocument::fromJson(file.readAll(), &error).object();
            if (error.error == QJsonParseError::NoError && root.value("schemaVersion").toInt() == 1 &&
                root.value("components").isObject()) return root.value("components").toObject();
        }
        return QJsonObject{};
    }();
    return data;
}

QString boardPin(const ComponentDefinition &definition, const PinDefinition &pin)
{
    const auto id = pin.id;
    if (id == "RESET") return QStringLiteral("Вход сброса платы. При низком уровне микроконтроллер перезапускается.");
    if (id == "AREF") return QStringLiteral("Внешнее опорное напряжение для аналоговых входов при выборе analogReference(EXTERNAL).");
    if (id.startsWith("GND")) return QStringLiteral("Общий провод платы; все контакты GND относятся к общей опоре питания и сигналов.");
    if (id.startsWith("5V")) return QStringLiteral("Шина питания 5 В; не подавай сюда моторное напряжение внешнего драйвера.");
    if (id == "3V3") return QStringLiteral("Шина питания 3,3 В; это не отдельный цифровой выход.");
    const bool mega = definition.id == "arduino-mega", nano = definition.id == "arduino-nano";
    if (id == "SDA") return QStringLiteral("Данные I²C; на Uno этот контакт дублирует A4.");
    if (id == "SCL") return QStringLiteral("Такт I²C; на Uno этот контакт дублирует A5.");
    if (id.startsWith('A')) {
        const int n = id.mid(1).toInt();
        QString text = QStringLiteral("Аналоговый вход АЦП; напряжение измеряется относительно GND и выбранной опоры.");
        if (nano && n >= 6) text += QStringLiteral(" A6/A7 классической Nano не работают как цифровые выходы.");
        else text += QStringLiteral(" Может также использоваться как цифровой вывод.");
        if (!mega && n == 4) text += QStringLiteral(" Альтернативное назначение: SDA шины I²C.");
        if (!mega && n == 5) text += QStringLiteral(" Альтернативное назначение: SCL шины I²C.");
        return text;
    }
    if (id.startsWith('D')) {
        const int n = id.mid(1).toInt();
        QStringList functions;
        functions.append(QStringLiteral("Цифровой вход/выход; режим задаётся pinMode()."));
        const QSet<int> pwm = mega ? QSet<int>{2,3,4,5,6,7,8,9,10,11,12,13,44,45,46} : QSet<int>{3,5,6,9,10,11};
        if (pwm.contains(n)) functions.append(QStringLiteral("Поддерживает аппаратный PWM через analogWrite()."));
        if (n == 0) functions.append(QStringLiteral("RX основного Serial — приём данных."));
        if (n == 1) functions.append(QStringLiteral("TX основного Serial — передача данных."));
        if (n == 13) functions.append(QStringLiteral("Связан со встроенным LED_BUILTIN."));
        if (mega) {
            if (n == 14) functions.append(QStringLiteral("TX3 аппаратного Serial3."));
            if (n == 15) functions.append(QStringLiteral("RX3 аппаратного Serial3."));
            if (n == 16) functions.append(QStringLiteral("TX2 аппаратного Serial2."));
            if (n == 17) functions.append(QStringLiteral("RX2 аппаратного Serial2."));
            if (n == 18) functions.append(QStringLiteral("TX1 аппаратного Serial1."));
            if (n == 19) functions.append(QStringLiteral("RX1 аппаратного Serial1."));
            if (n == 20) functions.append(QStringLiteral("SDA — данные I²C."));
            if (n == 21) functions.append(QStringLiteral("SCL — такт I²C."));
            if (n == 50) functions.append(QStringLiteral("MISO аппаратного SPI."));
            if (n == 51) functions.append(QStringLiteral("MOSI аппаратного SPI."));
            if (n == 52) functions.append(QStringLiteral("SCK аппаратного SPI."));
            if (n == 53) functions.append(QStringLiteral("SS аппаратного SPI."));
        } else {
            if (n == 10) functions.append(QStringLiteral("SS аппаратного SPI."));
            if (n == 11) functions.append(QStringLiteral("MOSI аппаратного SPI."));
            if (n == 12) functions.append(QStringLiteral("MISO аппаратного SPI."));
            if (n == 13) functions.append(QStringLiteral("SCK аппаратного SPI."));
        }
        if ((mega && QSet<int>{2,3,18,19,20,21}.contains(n)) || (!mega && (n == 2 || n == 3)))
            functions.append(QStringLiteral("Возможен внешний interrupt через digitalPinToInterrupt()."));
        return functions.join(' ');
    }
    return pin.label;
}

QString pinDescription(const ComponentDefinition &definition, const PinDefinition &pin)
{
    const auto &id = definition.id;
    const auto &p = pin.id;
    if (definition.model == "arduino") return boardPin(definition, pin);
    if (definition.model == "breadboard") {
        static const QRegularExpression row(QStringLiteral("^([A-J])(\\d+)$"));
        const auto match = row.match(p);
        if (match.hasMatch()) {
            const auto first = match.captured(1).at(0) <= 'E' ? QStringLiteral("A") : QStringLiteral("F");
            const auto last = first == "A" ? QStringLiteral("E") : QStringLiteral("J");
            return QStringLiteral("Гнездо %1: соединено с %2…%3 того же ряда; через центральный разрыв соединения нет.")
                .arg(pin.label, first, last);
        }
        const int n = p.mid(2).toInt();
        return QStringLiteral("Гнездо %1 шины %2. %3")
            .arg(QString::number(n), p.left(2),
                 id == "breadboard-full" ? (n <= 25 ? QStringLiteral("Первая отдельная половина шины, гнёзда 1…25.")
                                                               : QStringLiteral("Вторая отдельная половина шины, гнёзда 26…50."))
                                         : QStringLiteral("Непрерывная полоса этой шины; другие шины изолированы."));
    }
    if (id.startsWith("dip-switch-")) {
        return QStringLiteral("Контакт %1 секции %2; во включённом положении замыкается с %3%2.")
            .arg(p.left(1).toUpper(), p.mid(1), p.startsWith('a') ? QStringLiteral("b") : QStringLiteral("a"));
    }
    if (id == "keypad-4x4") return p.startsWith('R') ?
        QStringLiteral("Строка %1 матрицы; нажатая кнопка соединяет её с соответствующим столбцом.").arg(p.mid(1)) :
        QStringLiteral("Столбец %1 матрицы; нажатая кнопка соединяет его с соответствующей строкой.").arg(p.mid(1));
    if (id == "lcd-16x2" && p.startsWith('D')) return QStringLiteral("Линия данных %1. %2").arg(p, p.mid(1).toInt() < 4 ?
        QStringLiteral("Используется в восьмибитном режиме; в четырёхбитном не подключается.") :
        QStringLiteral("Используется и в четырёхбитном, и в восьмибитном режиме."));
    if (id.startsWith("microbit")) {
        if (p.startsWith("GND")) return QStringLiteral("Общий провод платы, опора 3-вольтовых сигналов.");
        if (p == "3V") return QStringLiteral("Шина питания 3 В.");
        return QStringLiteral("Вывод %1 ручной модели: −1 = вход, 0 = LOW, 1 = HIGH. Прошивка ARM не исполняется.").arg(p);
    }
    if (id == "attiny-unspecified") return QStringLiteral("Вывод корпуса %1; питание и GND выбираются в параметрах, точная распиновка ATtiny не заявлена.").arg(p);
    if (id == "stepper-driver-uln2003") {
        if (p.startsWith("IN")) return p.mid(2).toInt() <= 4 ? QStringLiteral("Управляющий вход канала %1 от Arduino; HIGH включает соответствующий OUT%1.").arg(p.mid(2)) :
            QStringLiteral("Вход канала %1; соответствующий силовой выход на моторный разъём этой платы не выведен.").arg(p.mid(2));
        if (p.startsWith("OUT")) return QStringLiteral("Открытый коллектор канала %1: при включении притягивает полуобмотку двигателя к GND.").arg(p.mid(3));
    }
    if (id.startsWith("stepper-driver-")) {
        if (p == "STEP") return QStringLiteral("Каждый восходящий фронт LOW→HIGH задаёт один выбранный полный или микрошаг.");
        if (p == "DIR") return QStringLiteral("Направление; уровень должен быть задан до очередного фронта STEP.");
        if (p == "EN") return QStringLiteral("Разрешение силовых выходов, активное LOW; HIGH отключает ток обмоток.");
        if (p == "RESET") return QStringLiteral("Сброс переводчика шагов, активный LOW; для работы удерживай HIGH.");
        if (p == "SLEEP") return QStringLiteral("Сон при LOW; для работы удерживай HIGH.");
        if (p == "VMOT" || p == "VM") return QStringLiteral("Плюс силового питания двигателя; не подключается к GPIO.");
        if (p == "VDD" || p == "VIO") return QStringLiteral("Положительное питание логики и опора уровней управляющих входов.");
        if (p == "GND_M") return QStringLiteral("Общий провод моторного питания; на плате связан с логическим GND.");
        if (p == "GND") return QStringLiteral("Общий провод логики и Arduino; на плате связан с моторной землёй.");
        if (p == "FAULT") return QStringLiteral("Выход неисправности с открытым стоком; у платы связан со SLEEP через 10 кОм. Это не VDD.");
        if (p == "INDEX") return QStringLiteral("Дополнительная площадка открытого стока: отметка нулевого положения электрической фазы, нужна подтяжка.");
        if (p == "ERROR") return QStringLiteral("Дополнительная площадка открытого стока: активный LOW сигнал ошибки; для HIGH нужна подтяжка.");
        if (p == "NC") return QStringLiteral("Не подключён внутри платы; оставь свободным.");
        if (p == "CFG0" || p == "CFG1") return QStringLiteral("Аппаратный выбор разрешения входного шага совместно с другим CFG-входом; по умолчанию оба LOW дают 1/8.");
        if (p == "CFG2") return QStringLiteral("Аппаратная настройка диапазона рабочего тока; в плате учтена подтяжка вверх.");
        if (p == "CFG5") return QStringLiteral("Аппаратный выбор режима чоппера; различие высокочастотных режимов в модели не воспроизводится.");
        if (p.startsWith("MS") || p == "M0" || p == "M1" || p == "M2")
            return QStringLiteral("Вход аппаратного выбора микрошагов; его комбинация с остальными входами режима определяет число импульсов на полный шаг.");
        if (QStringList{"1A","1B","2A","2B","A1","A2","B1","B2"}.contains(p))
            return QStringLiteral("Силовой вывод обмотки %1; соединяется с соответствующим концом одной из двух обмоток двигателя.")
                .arg(p.startsWith('1') || p.startsWith('A') ? QStringLiteral("A") : QStringLiteral("B"));
    }
    return pin.label.isEmpty() ? QStringLiteral("Электрический контакт %1.").arg(p) : pin.label;
}

QJsonArray compatibleLibraries(const ComponentDefinition &definition)
{
    QStringList names = definition.libraries;
    if (definition.id == "seven-segment-four") names = QStringList{QStringLiteral("Wire: команды HT16K33")};
    if (definition.id == "stepper-nema17" || (definition.id.startsWith("stepper-driver-") && definition.id != "stepper-driver-uln2003"))
        names = QStringList{"AccelStepper", "GyverStepper", "FastAccelStepper"};
    if (definition.id == "stepper-28byj48" || definition.id == "stepper-driver-uln2003")
        names = QStringList{"Stepper", "AccelStepper", "GyverStepper"};
    QJsonArray array;
    for (const auto &name : names) array.append(name);
    return array;
}

QString paragraphs(const QJsonArray &array)
{
    QString html;
    for (const auto &item : array) if (item.isString() && !item.toString().isEmpty())
        html += "<p>" + item.toString().toHtmlEscaped() + "</p>";
    return html;
}

QJsonArray modelDefaults(const QJsonObject &values)
{
    static const struct {
        const char *key;
        const char *label;
        const char *unit;
        double scale;
    } parameters[] = {
        {"resistance", "Сопротивление", "Ом", 1.},
        {"capacitance", "Ёмкость", "мкФ", 1e6},
        {"inductance", "Индуктивность", "мГн", 1e3},
        {"forwardVoltage", "Прямое падение напряжения", "В", 1.},
        {"zenerVoltage", "Напряжение стабилизации", "В", 1.},
        {"voltage", "Напряжение источника", "В", 1.},
        {"nominalVoltage", "Номинальное напряжение", "В", 1.},
        {"windingResistance", "Сопротивление обмотки", "Ом", 1.},
        {"noLoadRpm", "Скорость без нагрузки", "об/мин", 1.},
        {"stepsPerRevolution", "Полных шагов на оборот", "", 1.},
        {"stepAngleDegrees", "Угол полного шага", "°", 1.},
        {"frequency", "Частота", "Гц", 1.},
        {"amplitude", "Амплитуда", "В", 1.},
    };
    QJsonArray result;
    for (const auto &parameter : parameters) {
        const auto value = values.value(QLatin1String(parameter.key));
        if (!value.isDouble()) continue;
        auto line = QStringLiteral("%1 — %2").arg(QString::fromUtf8(parameter.label),
            QString::number(value.toDouble() * parameter.scale, 'g', 5));
        if (*parameter.unit) line += QStringLiteral(" ") + QString::fromUtf8(parameter.unit);
        result.append(line);
    }
    return result;
}
}

QJsonObject ComponentReference::entry(const QString &typeId)
{
    const auto *definition = ComponentCatalog::find(typeId);
    if (!definition) return {};
    const auto raw = records().value(typeId).toObject();
    auto result = raw;
    result["id"] = definition->id;
    result["title"] = definition->name;
    result["category"] = definition->category;
    result["contentAvailable"] = !raw.isEmpty();
    if (raw.isEmpty()) {
        result["summary"] = definition->name + QStringLiteral(" — компонент ранее сохранённой схемы.");
        result["model"] = definition->implemented ? definition->status : QStringLiteral("В этой сборке электрическая модель этого компонента недоступна.");
        result["connection"] = QJsonArray{QStringLiteral("Используй фактические контакты, перечисленные ниже. Назначение определяется подписями выводов сохранённого компонента.")};
    }
    QJsonObject pins;
    QJsonArray orderedPins;
    const auto supplied = raw.value("pins").toObject();
    for (const auto &pin : definition->pins) {
        const auto description = supplied.value(pin.id).toString(pinDescription(*definition, pin));
        pins[pin.id] = description;
        orderedPins.append(QJsonObject{{"id",pin.id},{"label",pin.label},{"description",description}});
    }
    result["pins"] = pins;
    result["orderedPins"] = orderedPins;
    result["libraries"] = compatibleLibraries(*definition);
    result["defaultParameters"] = modelDefaults(definition->defaults);
    return result;
}

QStringList ComponentReference::allIds()
{
    return records().keys();
}

QString ComponentReference::helpHtml(const QString &typeId, bool light)
{
    const auto item = entry(typeId);
    const QString ink = light ? "#23362f" : "#ececf0";
    const QString subtle = light ? "#4b6259" : "#b5b5c1";
    const QString edge = light ? "#c1d2c8" : "#44444e";
    const QString panel = light ? "#f3f7f2" : "#252529";
    const QString link = light ? "#087753" : "#c1e86b";
    QString html = QStringLiteral("<html><head><meta charset='utf-8'><style>body{font-family:sans-serif;color:%1;}h2{font-size:18px;}h3{font-size:14px;margin-top:16px;}p,li{line-height:1.35;}table{border-collapse:collapse;width:100%;}td,th{border:1px solid %2;padding:5px;vertical-align:top;}th{background:%3;text-align:left;}a{color:%4;}small{color:%5;}code{font-family:monospace;}</style></head><body>")
        .arg(ink,edge,panel,link,subtle);
    if (item.isEmpty()) return html + QStringLiteral("<h2>Компонент не найден</h2><p>Выбери деталь на схеме, чтобы открыть её справку.</p></body></html>");
    html += "<h2>" + item.value("title").toString().toHtmlEscaped() + "</h2><p>" + item.value("summary").toString().toHtmlEscaped() + "</p>";
    html += QStringLiteral("<h3>Подключение</h3>") + paragraphs(item.value("connection").toArray());
    if (!item.value("power").toString().isEmpty()) html += QStringLiteral("<h3>Питание и полярность</h3><p>") + item.value("power").toString().toHtmlEscaped() + "</p>";
    const auto defaults = item.value("defaultParameters").toArray();
    if (!defaults.isEmpty()) html += QStringLiteral("<h3>Параметры модели по умолчанию</h3>") + paragraphs(defaults);
    if (!item.value("orderedPins").toArray().isEmpty()) {
        html += QStringLiteral("<h3>Контакты</h3><table><tr><th>Вывод</th><th>Назначение</th></tr>");
        const auto groups = item.value("pinGroups").toArray();
        if (!groups.isEmpty()) {
            for (const auto &group : groups) {
                const auto object = group.toObject();
                html += "<tr><td>" + object.value("pin").toString().toHtmlEscaped() + "</td><td>" + object.value("description").toString().toHtmlEscaped() + "</td></tr>";
            }
        } else {
            for (const auto &value : item.value("orderedPins").toArray()) {
                const auto pin = value.toObject();
                html += "<tr><td><b>" + pin.value("id").toString().toHtmlEscaped() + "</b></td><td>" + pin.value("description").toString().toHtmlEscaped() + "</td></tr>";
            }
        }
        html += "</table>";
    }
    const auto libraries = item.value("libraries").toArray();
    if (!libraries.isEmpty()) {
        QStringList names;
        for (const auto &value : libraries) names.append(value.toString().toHtmlEscaped());
        html += QStringLiteral("<h3>Команды и библиотеки</h3><p>") + names.join(", ") + QStringLiteral(".</p><p>Выбери нужную библиотеку в каталоге команд. Наличие библиотеки само по себе не заменяет правильное подключение устройства.</p>");
    }
    if (!item.value("notes").toArray().isEmpty()) html += QStringLiteral("<h3>Особенности</h3>") + paragraphs(item.value("notes").toArray());
    if (!item.value("model").toString().isEmpty()) html += QStringLiteral("<h3>В симуляторе</h3><p>") + item.value("model").toString().toHtmlEscaped() + "</p>";
    const auto sources = item.value("sources").toArray();
    if (!sources.isEmpty()) {
        html += QStringLiteral("<h3>Документация</h3><ul>");
        for (const auto &value : sources) {
            const auto source = value.toObject();
            const auto url = source.value("url").toString();
            const QUrl parsed(url);
            if (parsed.isValid() && parsed.scheme() == "https")
                html += "<li><a href='" + url.toHtmlEscaped() + "'>" + source.value("title").toString().toHtmlEscaped() + "</a></li>";
        }
        html += "</ul>";
    }
    return html + "</body></html>";
}

}}
