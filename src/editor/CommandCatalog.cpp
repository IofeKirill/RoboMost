#include "CommandCatalog.h"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <cmath>

namespace studio {
namespace {
QString text(const char *value) {
    return QString::fromUtf8(value);
}

QString html(const QString &value) {
    return value.toHtmlEscaped().replace('\n', "<br>");
}

QString functionName(const CommandInfo &command) {
    if (command.id == QStringLiteral("task"))
        return command.id;
    auto match =
        QRegularExpression(QStringLiteral("\\b((?:[A-Za-z_][A-Za-z_0-9]*::)*[A-Za-z_][A-Za-z_0-9]*)\\s*\\("))
            .match(command.signature);
    return match.hasMatch() ? match.captured(1) : command.id.section('.', 0, 0);
}

QColor syntaxColor(const char *dark, const char *light, bool lightTheme) {
    return QColor(QLatin1String(lightTheme ? light : dark));
}

QString categoryKey(const QString &path) {
    const auto name = path.toLower();
    if (name.contains("мотор") || name.contains("серво") || name.contains("колёс") || name.contains("колес") || name == "motors" || name == "drive") return QStringLiteral("Моторы");
    if (name.contains("гироскоп") || name.contains("gyro")) return QStringLiteral("Гироскоп");
    if (name.contains("ультразв") || name.contains("расстоян") || name.contains("distance")) return QStringLiteral("Ультразвук");
    if (name.contains("касани") || name.contains("force")) return QStringLiteral("Касание");
    if (name.contains("инфракрас") || name.startsWith("ик")) return QStringLiteral("ИК");
    if (name.contains("датчик цвета") || name == "цвет") return QStringLiteral("Датчик цвета");
    if (name.contains("датчик") || name == "sensors") return QStringLiteral("Датчики");
    if (name=="движение") return QStringLiteral("Движение");
    if (name=="пульт") return QStringLiteral("Пульт");
    if (name=="пневматика") return QStringLiteral("Пневматика");
    if (name=="камеры") return QStringLiteral("Камеры");
    if (name.contains("экран") || name == "display") return QStringLiteral("Экран");
    if (name.contains("звук") || name == "sound") return QStringLiteral("Звук");
    if (name.contains("bluetooth") || name.contains("радио") || name.contains("wifi") || name.contains("iot") || name == "связь") return QStringLiteral("Bluetooth");
    if (name.contains("математ") || name == "math" || name == "operators" || name == "операторы") return QStringLiteral("Математика");
    if (name.contains("цикл") || name.contains("услов") || name == "control") return QStringLiteral("Управление");
    if (name.contains("функц") || name.contains("мои блок") || name == "procedures") return QStringLiteral("Функции");
    if (name.contains("задач") || name == "tasks") return QStringLiteral("Параллельные задачи");
    if (name.contains("переменн") || name == "variables") return QStringLiteral("Переменные");
    if (name.contains("врем") || name == "time") return QStringLiteral("Время");
    if (name.contains("контроллер") || name == "hub" || name == "rcu") return QStringLiteral("Контроллер");
    if (name.contains("питани")) return QStringLiteral("Питание");
    if (name.contains("файл") || name == "files") return QStringLiteral("Файлы");
    return path;
}
} // namespace

bool CommandCatalog::isLightTheme() {
    if (const auto *app = QCoreApplication::instance()) {
        const auto preference = app->property("studioLightTheme");
        if (preference.isValid())
            return preference.toBool();
    }
    return qobject_cast<QGuiApplication *>(QCoreApplication::instance()) &&
           QGuiApplication::palette().color(QPalette::Base).lightness() >= 128;
}

QColor CommandCatalog::displayColor(const QColor &color, bool lightTheme) {
    if (!lightTheme || !color.isValid())
        return color;
    auto luminance = [](const QColor &value) {
        auto linear = [](double component) {
            return component <= 0.04045 ? component / 12.92 : std::pow((component + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(value.redF()) + 0.7152 * linear(value.greenF()) +
               0.0722 * linear(value.blueF());
    };
    QColor result = color;
    // Preserve each device's hue, with enough contrast on a light code or tree background.
    const double backgroundLuminance = luminance(QColor("#d8ddd4"));
    while (((backgroundLuminance + 0.05) / (luminance(result) + 0.05)) < 5.2 && result.lightnessF() > 0.05)
        result.setHslF(result.hslHueF(), result.hslSaturationF(), result.lightnessF() * 0.92,
                       result.alphaF());
    return result;
}

QColor CommandCatalog::categoryColor(const QString &path) {
    const auto category = categoryKey(path);
    if (category == QStringLiteral("Моторы"))
        return QColor("#f3b061");
    if (category == QStringLiteral("Датчики") || category == QStringLiteral("Датчик цвета") ||
        category == QStringLiteral("Цвет"))
        return QColor("#6dd3a5");
    if (category == QStringLiteral("Ультразвук"))
        return QColor("#69c7ec");
    if (category == QStringLiteral("Гироскоп"))
        return QColor("#b6a2ef");
    if (category == QStringLiteral("Касание"))
        return QColor("#ee9eaa");
    if (category == QStringLiteral("Инфракрасный датчик") || category == QStringLiteral("ИК"))
        return QColor("#e1b27a");
    if (category == QStringLiteral("Энергометр"))
        return QColor("#d7ca78");
    if (category == QStringLiteral("I2C и NXT") || category == QStringLiteral("Общие"))
        return QColor("#a9c4e1");
    if (category == QStringLiteral("Звук"))
        return QColor("#eb9fc9");
    if (category == QStringLiteral("Питание"))
        return QColor("#c7d77b");
    if (category == QStringLiteral("Файлы"))
        return QColor("#c5ae8f");
    if (category == QStringLiteral("Математика"))
        return QColor("#c0b2ed");
    if (category == QStringLiteral("Экран"))
        return QColor("#8eb5f4");
    if (category == QStringLiteral("Время"))
        return QColor("#ded16e");
    if ((category == QStringLiteral("Вывод и экран") || category == QStringLiteral("Экран") ||
         category == QStringLiteral("Отладка 2D")))
        return QColor("#8eb5f4");
    if (category == QStringLiteral("Кнопки и свет"))
        return QColor("#b8d584");
    if (category == QStringLiteral("Параллельные задачи"))
        return QColor("#d5a0e9");
    if (category == QStringLiteral("Управление") || category == QStringLiteral("Функции"))
        return QColor("#d5a0e9");
    if (category == QStringLiteral("Переменные"))
        return QColor("#f3b061");
    if (category == QStringLiteral("Контроллер"))
        return QColor("#c7d77b");
    if (category == QStringLiteral("Bluetooth"))
        return QColor("#6dcbd0");
    return QColor("#adbdcf");
}

const QList<CommandInfo> &CommandCatalog::all() {
    static const QList<CommandInfo> commands = [] {
        QList<CommandInfo> list;
        auto add = [&](const char *id, const char *category, const char *title, const char *signature,
                       const char *snippet, const char *description, const char *parameters,
                       const char *returns, const char *example, const char *notes) {
            CommandInfo c{text(id),
                          text(category),
                          text(title),
                          text(signature),
                          text(snippet),
                          text(description),
                          text(parameters),
                          text(returns),
                          text(example),
                          text(notes),
                          {},
                          {},
                          {}};
            c.color = categoryColor(c.category);
            const QStringList sensors = {QStringLiteral("Датчик цвета"),
                                         QStringLiteral("Ультразвук"),
                                         QStringLiteral("Гироскоп"),
                                         QStringLiteral("Касание"),
                                         QStringLiteral("Инфракрасный датчик"),
                                         QStringLiteral("Энергометр"),
                                         QStringLiteral("I2C и NXT")};
            if (sensors.contains(c.category)) {
                c.subtype = c.category;
                c.category = QStringLiteral("Датчики");
                c.sensorGroup = c.subtype;
                if (c.subtype == QStringLiteral("Датчик цвета"))
                    c.sensorGroup = QStringLiteral("Цвет");
                else if (c.subtype == QStringLiteral("Инфракрасный датчик"))
                    c.sensorGroup = QStringLiteral("ИК");
                else if (c.subtype == QStringLiteral("I2C и NXT"))
                    c.sensorGroup = QStringLiteral("Общие");
            }
            list.append(c);
        };
        add("SetMotorSpeed", "Моторы", "Задать скорость", "SetMotorSpeed(port, speed)",
            "SetMotorSpeed(B, 40);",
            "Запускает мотор с регулируемой скоростью. Контроллер старается поддерживать заданную долю "
            "скорости при изменении нагрузки.",
            "port — A, B, C или D.\nspeed — скорость от −100 до 100 %. Отрицательное значение меняет "
            "направление.",
            "Ничего (void).",
            "int main()\n{\n    SetMotorSpeed(B, 35);\n    SetMotorSpeed(C, 35);\n    Wait(1000);\n    "
            "StopAllMotors();\n}",
            "Команда продолжает действовать после вызова. Для движения в течение заданного времени добавь "
            "Wait и остановку. Проценты не равны градусам в секунду. "
            "Можно перечислить до четырёх разных портов перед скоростью, например SetMotorSpeed(A, B, C, D, 35).");
        add("SetMotorPower", "Моторы", "Задать мощность", "SetMotorPower(port, power)",
            "SetMotorPower(B, 40);",
            "Задаёт мощность без регулирования скорости по энкодеру. При разной нагрузке одинаковая мощность "
            "может дать разную скорость.",
            "port — A–D.\npower — мощность от −100 до 100 %.", "Ничего (void).",
            "int main()\n{\n    SetMotorPower(A, 25);\n    Wait(500);\n    StopMotor(A);\n}",
            "Не подменяй мощность скоростью. Для обычного движения робота удобнее SetMotorSpeed. "
            "Можно перечислить до четырёх разных портов перед мощностью, например SetMotorPower(B, C, 25).");
        add("SetMotorDegrees", "Моторы", "Повернуть на угол",
            "SetMotorDegrees(port, speed, degrees, brake = true, wait = true)", "SetMotorDegrees(A, 30, 90);",
            "Поворачивает вал на заданное число градусов относительно текущего положения энкодера.",
            "port — A–D.\nspeed — модуль скорости, 0–100 %.\ndegrees — относительный угол; отрицательный "
            "угол задаёт обратное вращение.\nbrake — тормозить в конце.\nwait — ждать завершения перед "
            "следующей строкой.",
            "Ничего (void).",
            "int main()\n{\n    ResetMotorEncoder(A);\n    SetMotorDegrees(A, 30, 90);\n    "
            "ScreenTextLine(0, \"%.1f\", GetMotorEncoder(A));\n    Wait(1500);\n}",
            "Перечисли нужные порты перед скоростью. Например, SetMotorDegrees(B, C, D, 30, 90) "
            "поворачивает три мотора и ждёт завершения всех. При wait = false программа идёт дальше сразу.");
        add("SetMotorTime", "Моторы", "Вращать заданное время",
            "SetMotorTime(port, speed, milliseconds, brake = true)", "SetMotorTime(A, 30, 1000);",
            "Вращает мотор в течение заданного времени и останавливает его. Текущая задача ждёт окончания "
            "движения.",
            "port — A–D.\nspeed — скорость −100…100 %.\nmilliseconds — время в миллисекундах.\nbrake — "
            "тормозить в конце.",
            "Ничего (void).", "int main()\n{\n    SetMotorTime(A, 25, 800);\n}",
            "1000 мс = 1 с. Перечисли нужные порты перед скоростью, чтобы моторы работали один общий интервал. "
            "Например, SetMotorTime(B, C, 25, 800).");
        add("StopMotor", "Моторы", "Остановить мотор", "StopMotor(port, brake = true)", "StopMotor(B);",
            "Останавливает указанные моторы. По умолчанию включает торможение.",
            "port — A–D.\nbrake = true — торможение; false — свободный ход.", "Ничего (void).",
            "int main()\n{\n    SetMotorSpeed(B, 30);\n    Wait(500);\n    StopMotor(B);\n}",
            "Свободный ход позволяет валу продолжить движение по инерции. "
            "Можно перечислить до четырёх разных портов, например StopMotor(A, B, C, D, true).");
        add("StopAllMotors", "Моторы", "Остановить все моторы", "StopAllMotors(brake = true)",
            "StopAllMotors();", "Останавливает моторы всех четырёх портов текущего EV3.",
            "brake — включить торможение или свободный ход.", "Ничего (void).",
            "int main()\n{\n    SetMotorSpeed(B, 30);\n    SetMotorSpeed(C, 30);\n    Wait(1000);\n    "
            "StopAllMotors();\n}",
            "Команда относится к одному кирпичу. Программа другого робота на поле продолжает работать.");
        add("GetMotorEncoder", "Моторы", "Прочитать энкодер", "GetMotorEncoder(port)", "GetMotorEncoder(B)",
            "Возвращает накопленный угол поворота моторного вала. Показания могут быть положительными или "
            "отрицательными.",
            "port — A–D.", "double — угол в градусах.",
            "int main()\n{\n    ResetMotorEncoder(B);\n    SetMotorDegrees(B, 30, 360);\n    double angle = "
            "GetMotorEncoder(B);\n    ScreenTextLine(0, \"%.1f\", angle);\n    Wait(1500);\n}",
            "360° — один оборот моторного вала. Редуктор конструкции меняет поворот колеса или механизма "
            "относительно вала.");
        add("ResetMotorEncoder", "Моторы", "Обнулить энкодер", "ResetMotorEncoder(port)",
            "ResetMotorEncoder(B);", "Принимает текущее положение вала за ноль энкодера.", "port — A–D.",
            "Ничего (void).",
            "int main()\n{\n    ResetMotorEncoder(B);\n    SetMotorSpeed(B, 25);\n    while "
            "(GetMotorEncoder(B) < 180) Wait(5);\n    StopMotor(B);\n}",
            "Обычно энкодер обнуляют перед началом измеряемого движения. Обнуление не поворачивает мотор.");
        add("IsMotorBusy", "Моторы", "Проверить завершение", "IsMotorBusy(port)", "IsMotorBusy(B)",
            "Сообщает, выполняет ли мотор команду движения до заданного угла.", "port — A–D.",
            "bool — true, пока целевое движение не завершено.",
            "int main()\n{\n    SetMotorDegrees(B, 30, 360, true, false);\n    SetMotorDegrees(C, 30, 360, "
            "true, false);\n    while (IsMotorBusy(B) || IsMotorBusy(C)) Wait(5);\n    StopAllMotors();\n}",
            "Для непрерывной SetMotorSpeed задавай своё условие остановки: целевого угла у неё нет.");
        add("GetMotorSpeed", "Моторы", "Измерить скорость вала", "GetMotorSpeed(port)", "GetMotorSpeed(B)",
            "Читает скорость вращения моторного вала.", "port — A–D.", "double — градусы в секунду.",
            "int main()\n{\n    SetMotorSpeed(B, 40);\n    Wait(300);\n    ScreenTextLine(0, \"speed: "
            "%.1f\", GetMotorSpeed(B));\n    StopMotor(B);\n    Wait(1500);\n}",
            "Результат измерения имеет единицы град/с, а аргумент SetMotorSpeed задаётся в процентах.");
        add("GetMotorPower", "Моторы", "Прочитать команду мощности", "GetMotorPower(port)",
            "GetMotorPower(B)",
            "Возвращает последнее запрошенное для мотора значение мощности или скорости в процентах.",
            "port — A–D.", "double — значение в процентах.",
            "int main()\n{\n    SetMotorPower(A, 25);\n    ScreenTextLine(0, \"%.1f\", GetMotorPower(A));\n  "
            "  StopMotor(A);\n    Wait(1500);\n}",
            "Это заданное значение, а не измеренная потребляемая электрическая мощность.");

        add("GetColorReflected", "Датчик цвета", "Отражённый свет", "GetColorReflected(port)",
            "GetColorReflected(S1)",
            "Включает красную подсветку датчика цвета и измеряет отражённый от поверхности свет.",
            "port — S1–S4 с датчиком цвета.", "int — отражение от 0 до 100 %.",
            "int main()\n{\n    int light = GetColorReflected(S1);\n    ScreenTextLine(0, \"reflection: "
            "%d\", light);\n    Wait(1500);\n}",
            "Измерь свои пороги на светлом фоне и на линии. Высота датчика и материал поверхности влияют на "
            "показания.");
        add("GetColorAmbient", "Датчик цвета", "Внешнее освещение", "GetColorAmbient(port)",
            "GetColorAmbient(S1)", "Читает освещённость без рабочего красного луча отражённого света.",
            "port — S1–S4 с датчиком цвета.", "int — освещённость от 0 до 100 %.",
            "int main()\n{\n    ScreenTextLine(0, \"%d\", GetColorAmbient(S1));\n    Wait(1500);\n}",
            "Это отдельный режим COL-AMBIENT. Его показания не следует сравнивать с порогом режима отражения "
            "без калибровки.");
        add("GetColor", "Датчик цвета", "Номер цвета (ID)", "GetColor(port)", "GetColor(S1)",
            "Возвращает номер распознанного цвета в штатном режиме COL-COLOR.",
            "port — S1–S4 с датчиком цвета.",
            "int — 0: нет цвета; 1: чёрный; 2: синий; 3: зелёный; 4: жёлтый; 5: красный; 6: белый; 7: "
            "коричневый.",
            "int main()\n{\n    if (GetColor(S1) == Black) ScreenTextLine(0, \"Black\");\n    Wait(1500);\n}",
            "Код цвета не является яркостью. Для порога линии используй GetColorReflected.");
        add("GetColorReflectionRaw", "Датчик цвета", "Сырое отражение", "GetColorReflectionRaw(port)",
            "GetColorReflectionRaw(S1)",
            "Читает два необработанных значения режима REF-RAW: отражённый сигнал и фоновый канал.",
            "port — S1–S4 с датчиком цвета.",
            "RawReflection — light: разность сигнала с выключенной и включённой подсветкой; background: "
            "сигнал с выключенной подсветкой.",
            "int main()\n{\n    auto raw = GetColorReflectionRaw(S1);\n    ScreenTextLine(0, \"rawLight: "
            "%d\", raw.light);\n    ScreenTextLine(1, \"background: %d\", raw.background);\n    "
            "Wait(1500);\n}",
            "Сырые значения не ограничены шкалой 0–100 %. Реальные диапазоны определяй измерением; они "
            "зависят от устройства и режима.");
        add("GetColorRGBRaw", "Датчик цвета", "Сырые RGB", "GetColorRGBRaw(port)",
            "GetColorRGBRaw(S1)", "Читает сырые красный, зелёный и синий каналы режима RGB-RAW.",
            "port — S1–S4 с датчиком цвета.", "RGB — поля red, green, blue и background.",
            "int main()\n{\n    auto rgb = GetColorRGBRaw(S1);\n    ScreenTextLine(0, \"red: %d\", "
            "rgb.red);\n    ScreenTextLine(1, \"green: %d\", rgb.green);\n    ScreenTextLine(2, \"blue: "
            "%d\", rgb.blue);\n    Wait(1500);\n}",
            "Это необработанные значения датчика, а не обязательно каналы изображения 0–255. Для точных "
            "цветовых порогов проведи калибровку на своей конструкции.");
        add("GetColorHSV", "Датчик цвета", "Цвет в HSV", "GetColorHSV(port)", "GetColorHSV(S1)",
            "Преобразует считанные сырые RGB-каналы в цветовой тон, насыщенность и яркость.",
            "port — S1–S4 с датчиком цвета.", "HSV — hue: 0–360°; saturation: 0–100 %; value: 0–100 %.",
            "int main()\n{\n    auto hsv = GetColorHSV(S1);\n    ScreenTextLine(0, \"hue: %.1f\", "
            "hsv.hue);\n    ScreenTextLine(1, \"saturation: %.1f\", hsv.saturation);\n    ScreenTextLine(2, "
            "\"value: %.1f\", hsv.value);\n    Wait(1500);\n}",
            "HSV вычисляет библиотека по RGB; это не шестой аппаратный режим. При слабом сигнале или почти "
            "серой поверхности оттенок может быть неустойчивым.");
        add("GetColorHue", "Датчик цвета", "Цветовой тон H", "GetColorHue(port)", "GetColorHue(S1)",
            "Вычисляет цветовой тон H по текущим сырым каналам RGB.", "port — S1–S4 с датчиком цвета.", "double — угол 0–360°.",
            "int main()\n{\n    double hue = GetColorHue(S1);\n    ScreenTextLine(0, \"hue: %.1f\", hue);\n  "
            "  Wait(1500);\n}",
            "Красный расположен у границы шкалы: около 0° и около 360°. Проверяй диапазон с учётом перехода "
            "через ноль.");
        add("GetColorSaturation", "Датчик цвета", "Насыщенность S", "GetColorSaturation(port)",
            "GetColorSaturation(S1)", "Вычисляет насыщенность S по текущим сырым каналам RGB.", "port — S1–S4 с датчиком цвета.",
            "double — 0–100 %.",
            "int main()\n{\n    ScreenTextLine(0, \"saturation: %.1f\", GetColorSaturation(S1));\n    "
            "Wait(1500);\n}",
            "У белого, серого и чёрного насыщенность мала. Проверка только оттенка в этом случае ненадёжна.");
        add("GetColorValue", "Датчик цвета", "Яркость V", "GetColorValue(port)", "GetColorValue(S1)",
            "Вычисляет яркость V по текущим сырым каналам RGB.", "port — S1–S4 с датчиком цвета.", "double — 0–100 %.",
            "int main()\n{\n    ScreenTextLine(0, \"value: %.1f\", GetColorValue(S1));\n    Wait(1500);\n}",
            "V вычисляется из RGB. Этот показатель не совпадает по определению с GetColorReflected.");
        add("SetColorSensorMode", "Датчик цвета", "Выбрать режим датчика цвета", "SetColorSensorMode(port, mode)",
            "SetColorSensorMode(S1, ColorSensorMode::Reflected);",
            "Переключает датчик цвета в один из пяти пользовательских аппаратных режимов.",
            "port — S1–S4.\nmode — ColorSensorMode::Reflected, Ambient, Color, ReflectedRaw или RGBRaw.",
            "Ничего (void).",
            "int main()\n{\n    SetColorSensorMode(S1, ColorSensorMode::RGBRaw);\n    auto rgb = "
            "GetColorRGBRaw(S1);\n    ScreenTextLine(0, \"%d\", rgb.red);\n    Wait(1500);\n}",
            "Специальные команды GetColor… сами выбирают необходимый режим. Не переключай один порт из "
            "разных задач без согласованной логики.");
        add("GetColorSensorMode", "Датчик цвета", "Узнать режим цвета", "GetColorSensorMode(port)",
            "GetColorSensorMode(S1)", "Возвращает текущий режим датчика цвета, выбранный библиотекой.",
            "port — S1–S4.", "ColorSensorMode — выбранный режим.",
            "int main()\n{\n    SetColorSensorMode(S1, ColorSensorMode::Ambient);\n    auto mode = "
            "GetColorSensorMode(S1);\n    if (mode == ColorSensorMode::Ambient) ScreenTextLine(0, "
            "\"Ambient\");\n    Wait(1500);\n}",
            "Любая команда чтения, которой требуется другой аппаратный режим, может изменить это значение.");

        add("SetColorCalibration", "Датчик цвета", "Калибровать RGB и HSV",
            "SetColorCalibration(port, black, white)", "SetColorCalibration(S1, black, white);",
            "Задаёт измеренные чёрную и белую точки для нормирования сырых каналов перед вычислением HSV.",
            "port — S1–S4.\nblack, white — значения RGB, снятые на чёрном и белом образцах при рабочей "
            "высоте датчика.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    ScreenTextLine(0, \"На чёрное поле\");\n    "
            "ScreenTextLine(1, \"Нажми Enter\");\n    while (!ButtonPressed(Enter)) Wait(10);\n    RGB black "
            "= GetColorRGBRaw(S1);\n    while (ButtonPressed(Enter)) Wait(10);\n    ClearScreen();\n    "
            "ScreenTextLine(0, \"На белое поле\");\n    ScreenTextLine(1, \"Нажми Enter\");\n    while "
            "(!ButtonPressed(Enter)) Wait(10);\n    RGB white = GetColorRGBRaw(S1);\n    "
            "SetColorCalibration(S1, black, white);\n    ClearScreen();\n    ScreenTextLine(0, \"V: "
            "%.1f%%\", GetColorValue(S1));\n    Wait(1500);\n}",
            "Это калибровка библиотеки, а не служебный режим прошивки датчика. Белая точка должна быть выше "
            "чёрной по каждому каналу; положение и высота датчика должны сохраняться.");
        add("ResetColorCalibration", "Датчик цвета", "Сбросить калибровку HSV", "ResetColorCalibration(port)",
            "ResetColorCalibration(S1);",
            "Возвращает исходную шкалу преобразования RGB в HSV: чёрная точка 0, белая 1020 для каждого "
            "канала.",
            "port — S1–S4.", "Ничего (void).",
            "int main()\n{\n    ResetColorCalibration(S1);\n    auto hsv = GetColorHSV(S1);\n    "
            "ScreenTextLine(0, \"%.1f\", hsv.value);\n    Wait(1500);\n}",
            "Калибровка влияет на вычисленный HSV и не меняет сырые измерения RGB или штатный номер цвета.");

        add("GetUltrasonicDistance", "Ультразвук", "Расстояние в сантиметрах", "GetUltrasonicDistance(port)",
            "GetUltrasonicDistance(S2)",
            "Читает расстояние до отражающего препятствия в непрерывном режиме ультразвукового датчика.",
            "port — S1–S4 с ультразвуковым датчиком.",
            "double — расстояние в сантиметрах; 255 означает отсутствие эха в рабочем диапазоне.",
            "int main()\n{\n    SetMotorSpeed(B, 25);\n    SetMotorSpeed(C, 25);\n    while "
            "(GetUltrasonicDistance(S2) > 20) Wait(20);\n    StopAllMotors();\n}",
            "Проверь датчик и условие остановки перед движением. Наклонные и мягкие поверхности могут плохо "
            "отражать ультразвук.");
        add("GetUltrasonicDistanceInches", "Ультразвук", "Расстояние в дюймах",
            "GetUltrasonicDistanceInches(port)", "GetUltrasonicDistanceInches(S2)",
            "Измеряет расстояние непрерывным ультразвуком с результатом в дюймах.", "port — S1–S4.",
            "double — дюймы; 1 дюйм = 2,54 см.",
            "int main()\n{\n    ScreenTextLine(0, \"Distance: %.1f in\", GetUltrasonicDistanceInches(S2));\n "
            "   Wait(1500);\n}",
            "Пороги должны быть в тех же единицах, что и выбранная команда чтения.");
        add("GetUltrasonicSingleDistance", "Ультразвук", "Одиночный импульс, см",
            "GetUltrasonicSingleDistance(port)", "GetUltrasonicSingleDistance(S2)",
            "Запускает отдельное ультразвуковое измерение. Каждый вызов соответствует новому импульсу.",
            "port — S1–S4.", "double — расстояние в сантиметрах.",
            "int main()\n{\n    for (int i = 0; i < 10; ++i)\n    {\n        ScreenTextLine(0, \"distance: "
            "%.1f\", GetUltrasonicSingleDistance(S2));\n        Wait(100);\n    }\n    Wait(1500);\n}",
            "Оставляй паузу между измерениями. Несколько ультразвуковых датчиков могут мешать друг другу.");
        add("GetUltrasonicSingleDistanceInches", "Ультразвук", "Одиночный импульс, дюймы",
            "GetUltrasonicSingleDistanceInches(port)", "GetUltrasonicSingleDistanceInches(S2)",
            "Запускает одиночное измерение с результатом в дюймах.", "port — S1–S4.",
            "double — расстояние в дюймах.",
            "int main()\n{\n    ScreenTextLine(0, \"%.1f\", GetUltrasonicSingleDistanceInches(S2));\n    "
            "Wait(1500);\n}",
            "Для сантиметров используй GetUltrasonicSingleDistance; выбор единиц должен совпадать с порогами "
            "программы.");
        add("GetUltrasonicListen", "Ультразвук", "Слушать ультразвук", "GetUltrasonicListen(port)",
            "GetUltrasonicListen(S2)",
            "Переключает датчик в режим прослушивания ультразвуковых сигналов других датчиков.",
            "port — S1–S4.", "bool — обнаружен ли внешний ультразвуковой сигнал.",
            "int main()\n{\n    while (!GetUltrasonicListen(S2)) Wait(50);\n    ScreenTextLine(0, \"Signal "
            "detected\");\n    Wait(1500);\n}",
            "Режим прослушивания не измеряет расстояние. В модели проверяется наличие ультразвукового "
            "датчика другого робота в радиусе 255 см; распространение звука и перекрытие стеной не "
            "рассчитываются.");

        add("GetGyroAngle", "Гироскоп", "Угол гироскопа", "GetGyroAngle(port)", "GetGyroAngle(S3)",
            "Возвращает накопленный угол поворота относительно последнего сброса гироскопа.",
            "port — S1–S4 с гироскопом.", "double — угол в градусах; знак задаёт направление поворота.",
            "int main()\n{\n    ResetGyro(S3);\n    SetMotorSpeed(B, 20);\n    SetMotorSpeed(C, -20);\n    "
            "while (GetGyroAngle(S3) < 90) Wait(10);\n    StopAllMotors();\n}",
            "До запуска проверь знак показаний при выбранном направлении. На настоящем датчике возможен "
            "дрейф, а торможение не происходит мгновенно.");
        add("GetGyroRate", "Гироскоп", "Угловая скорость", "GetGyroRate(port)", "GetGyroRate(S3)",
            "Измеряет скорость вращения гироскопа.", "port — S1–S4 с гироскопом.",
            "double — градусы в секунду.",
            "int main()\n{\n    for (int i = 0; i < 100; ++i)\n    {\n        ScreenTextLine(0, "
            "\"angularRate: %.1f\", GetGyroRate(S3));\n        Wait(20);\n    }\n    Wait(1500);\n}",
            "Угловая скорость и угол имеют разные единицы. Для накопленного поворота используй "
            "GetGyroAngle.");
        add("GetGyroAngleAndRate", "Гироскоп", "Угол и скорость вместе", "GetGyroAngleAndRate(port)",
            "GetGyroAngleAndRate(S3)",
            "Получает угол и угловую скорость одним чтением комбинированного режима гироскопа.",
            "port — S1–S4 с гироскопом.", "GyroReading — поля angle (градусы) и rate (град/с).",
            "int main()\n{\n    auto gyro = GetGyroAngleAndRate(S3);\n    ScreenTextLine(0, \"angle: %.1f\", "
            "gyro.angle);\n    ScreenTextLine(1, \"rate: %.1f\", gyro.rate);\n    Wait(1500);\n}",
            "Если нужны оба значения, эта команда позволяет не переключать режим ради отдельных чтений.");
        add("ResetGyro", "Гироскоп", "Обнулить угол", "ResetGyro(port)", "ResetGyro(S3);",
            "Принимает текущее направление гироскопа за нулевой угол.", "port — S1–S4 с гироскопом.",
            "Ничего (void).",
            "int main()\n{\n    StopAllMotors();\n    Wait(300);\n    ResetGyro(S3);\n    ScreenTextLine(0, "
            "\"%.1f\", GetGyroAngle(S3));\n    Wait(1500);\n}",
            "Во время сброса держи робот неподвижным. Сброс показания не исправляет механическую установку "
            "датчика.");
        add("GetTouch", "Касание", "Датчик касания нажат?", "GetTouch(port)", "GetTouch(S4)",
            "Возвращает текущее состояние кнопки датчика касания.", "port — S1–S4 с датчиком касания.",
            "bool — true при нажатии, false при отпускании.",
            "int main()\n{\n    while (!GetTouch(S4)) Wait(10);\n    ScreenTextLine(0, \"Pressed\");\n    "
            "while (GetTouch(S4)) Wait(10);\n    ScreenTextLine(1, \"Released\");\n    Wait(1500);\n}",
            "Это текущее состояние, а не счётчик нажатий. Чтобы считать отдельные нажатия, отслеживай "
            "переход из false в true.");

        add("GetIRProximity", "Инфракрасный датчик", "Близость препятствия", "GetIRProximity(port)",
            "GetIRProximity(S4)", "Читает относительную близость препятствия в режиме IR-PROX.",
            "port — S1–S4 с инфракрасным датчиком.",
            "int — относительное расстояние 0–100; меньшее значение означает более близкий объект.",
            "int main()\n{\n    ScreenTextLine(0, \"proximity: %d\", GetIRProximity(S4));\n    "
            "Wait(1500);\n}",
            "Шкала не является сантиметрами и зависит от поверхности. Измерь порог на реальном объекте.");
        add("GetIRBeacon", "Инфракрасный датчик", "Найти ИК-маяк", "GetIRBeacon(port, channel = 1)",
            "GetIRBeacon(S4, 1)",
            "Читает направление и относительную дальность инфракрасного маяка выбранного канала.",
            "port — S1–S4 с ИК-датчиком.\nchannel — канал маяка от 1 до 4.",
            "IRBeacon — heading: направление −25…25; distance: относительная дальность 0–100, при отсутствии "
            "маяка 128; detected: обнаружен ли маяк.",
            "int main()\n{\n    auto beacon = GetIRBeacon(S4, 1);\n    if (beacon.detected)\n    {\n        "
            "ScreenTextLine(0, \"heading: %d\", beacon.heading);\n        ScreenTextLine(1, \"distance: "
            "%d\", beacon.distance);\n    }\n    Wait(1500);\n}",
            "Сначала проверяй detected. Относительная дальность маяка не равна сантиметрам; канал датчика "
            "должен совпадать с каналом пульта.");
        add("GetIRRemote", "Инфракрасный датчик", "Кнопки ИК-пульта", "GetIRRemote(port, channel = 1)",
            "GetIRRemote(S4, 1)",
            "Возвращает код текущей комбинации кнопок инфракрасного пульта в выбранном канале.",
            "port — S1–S4 с ИК-датчиком.\nchannel — канал от 1 до 4.",
            "int — код от 0 до 11; 0 означает отсутствие нажатия.",
            "int main()\n{\n    for (int i = 0; i < 100; ++i)\n    {\n        ScreenTextLine(0, "
            "\"remoteCode: %d\", GetIRRemote(S4, 1));\n        Wait(50);\n    }\n    Wait(1500);\n}",
            "Коды: 1 — левая верхняя; 2 — левая нижняя; 3 — правая верхняя; 4 — правая нижняя; 5 — обе "
            "верхние; 6 — левая верхняя + правая нижняя; 7 — левая нижняя + правая верхняя; 8 — обе нижние; "
            "9 — маяк; 10 — обе левые; 11 — обе правые. Канал должен совпадать с каналом пульта.");

        add("Wait", "Время", "Подождать", "Wait(milliseconds)", "Wait(1000);",
            "Приостанавливает текущую задачу на заданное время. Остальные задачи продолжают выполняться.",
            "milliseconds — время в миллисекундах, неотрицательное целое число.", "Ничего (void).",
            "int main()\n{\n    ScreenTextLine(0, \"Start\");\n    Wait(1000);\n    ScreenTextLine(1, "
            "\"Finish\");\n    Wait(1500);\n}",
            "В модели используется время симуляции, поэтому ускорение и пауза действуют на Wait. 1000 мс = 1 "
            "с.");
        add("Time", "Время", "Прочитать время", "Time()", "Time()",
            "Возвращает время от начала выполнения программы.", "Аргументов нет.",
            "std::int64_t — миллисекунды.",
            "int main()\n{\n    auto start = Time();\n    Wait(250);\n    ScreenTextLine(0, \"%lld\", "
            "static_cast<long long>(Time() - start));\n    Wait(1500);\n}",
            "Все задачи одного робота видят общую шкалу времени. В модели это время симуляции.");

        add("Watch", "Отладка 2D", "Значение на графике 2D", "Watch(name, value)", "Watch(\"value\", value);",
            "Отладка только 2D: публикует значение под выбранным именем в показаниях модели. Числа доступны "
            "на графиках.",
            "name — подпись канала.\nvalue — текущее значение.", "Ничего (void).",
            "int main()\n{\n    for (int i = 0; i < 20; ++i)\n    {\n        Watch(\"counter\", i);\n        "
            "Wait(50);\n    }\n}",
            "Для обновления повторяй вызов Watch. Это не вывод на LCD и не готовая телеметрия физического "
            "EV3. Для экрана кирпича используй ScreenTextLine.");
        add("ScreenText", "Экран", "Текст на экране", "ScreenText(x, y, text, ...)",
            "ScreenText(0, 0, \"EV3\");", "Рисует текст на экране кирпича в указанных координатах.",
            "x, y — координаты в пикселях.\ntext — текст UTF-8 или строка формата printf с последующими "
            "аргументами.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    ScreenText(4, 10, \"EV3 ready\");\n    ScreenText(4, 24, "
            "\"Value: %d\", 42);\n    Wait(1000);\n}",
            "Координаты задают левый верхний угол текста. Общий растровый шрифт обеспечивает одинаковую "
            "картинку в модели и на кирпиче; поддерживается UTF-8, включая русский текст.");
        add("ClearScreen", "Экран", "Очистить экран", "ClearScreen()", "ClearScreen();",
            "Очищает экран текущего кирпича.", "Аргументов нет.", "Ничего (void).",
            "int main()\n{\n    ScreenText(0, 0, \"First\");\n    Wait(500);\n    ClearScreen();\n    "
            "ScreenText(0, 0, \"Second\");\n}",
            "Очистка экрана не изменяет значения переменных и каналы графиков модели.");
        add("ButtonPressed", "Кнопки и свет", "Проверить кнопку", "ButtonPressed(button)",
            "ButtonPressed(Enter)", "Проверяет, удерживается ли выбранная кнопка EV3.",
            "button — Up, Enter, Down, Right, Left или Back.", "bool — true, пока кнопка нажата.",
            "int main()\n{\n    while (!ButtonPressed(Enter)) Wait(10);\n    ScreenTextLine(0, "
            "\"Pressed\");\n    Wait(1500);\n}",
            "В модели нажимай кнопки во вкладке «Кирпич». Удерживание и отпускание передаются программе "
            "отдельно.");
        add("SetLED", "Кнопки и свет", "Световой индикатор", "SetLED(color)", "SetLED(Green);",
            "Меняет состояние светового индикатора EV3.",
            "color — Off, Green, Red, Orange; варианты Flash мигают, варианты Pulse пульсируют.",
            "Ничего (void).", "int main()\n{\n    SetLED(Green);\n    Wait(1000);\n    SetLED(Off);\n}",
            "Имена — значения LEDColor. Передавай Green, а не номер цвета датчика.");
        add("PlayTone", "Звук", "Воспроизвести тон", "PlayTone(frequency, milliseconds, volume = -1)",
            "PlayTone(440, 200);",
            "Сразу запускает тон выбранной частоты вместо текущего звука; текущая задача продолжает "
            "выполнение. В модели активный тон показывается звуковыми волнами возле робота.",
            "frequency — частота в герцах.\nmilliseconds — длительность в миллисекундах.\nvolume — громкость "
            "0–100 %.",
            "Ничего (void).", "int main()\n{\n    PlayTone(440, 200, 50);\n    Wait(250);\n}",
            "Команда не очищает очередь QueueTone и не ждёт окончания тона. Для последовательности "
            "звуков используй QueueTone или задавай паузы явно.");
        add("StartTask", "Параллельные задачи", "Запустить задачу", "StartTask(function)",
            "auto task = StartTask(MyTask);",
            "Запускает указанную функцию параллельно с основной программой.",
            "function — функция без аргументов и возвращаемого значения, например void Monitor().",
            "Task — дескриптор запущенной задачи.",
            "void Monitor()\n{\n    while (!TaskShouldStop())\n    {\n        ScreenTextLine(0, \"light: "
            "%d\", GetColorReflected(S1));\n        Wait(20);\n    }\n}\n\nint main()\n{\n    auto task = "
            "StartTask(Monitor);\n    Wait(1000);\n    StopTask(task);\n    WaitTask(task);\n    "
            "Wait(1500);\n}",
            "Возврат из main завершает программу. Для общих простых значений между задачами используй "
            "SharedValue; обычные составные данные требуют синхронизации.");
        add("StopTask", "Параллельные задачи", "Запросить остановку", "StopTask(task)", "StopTask(task);",
            "Запрашивает кооперативную остановку выбранной задачи.",
            "task — дескриптор, полученный от StartTask.", "Ничего (void).",
            "void Worker()\n{\n    while (!TaskShouldStop()) Wait(10);\n}\n\nint main()\n{\n    auto task = "
            "StartTask(Worker);\n    Wait(100);\n    StopTask(task);\n    WaitTask(task);\n}",
            "Задача должна вызывать API, Wait или проверять TaskShouldStop. StopTask не уничтожает поток "
            "посреди произвольного C++-кода.");
        add("WaitTask", "Параллельные задачи", "Дождаться задачи", "WaitTask(task)", "WaitTask(task);",
            "Приостанавливает текущую задачу до завершения другой задачи.", "task — дескриптор от StartTask.",
            "Ничего (void); ошибка задачи передаётся ожидающей программе.",
            "void Action()\n{\n    SetMotorTime(A, 25, 300);\n}\n\nint main()\n{\n    auto task = "
            "StartTask(Action);\n    WaitTask(task);\n    ScreenTextLine(0, \"Done\");\n    Wait(1500);\n}",
            "Если задача бесконечная, сначала задай условие её завершения или вызови StopTask.");
        add("TaskRunning", "Параллельные задачи", "Проверить задачу", "TaskRunning(task)",
            "TaskRunning(task)", "Проверяет, продолжает ли выполняться задача.",
            "task — дескриптор от StartTask.", "bool — true, пока задача выполняется.",
            "void Action() { Wait(300); }\n\nint main()\n{\n    auto task = StartTask(Action);\n    while "
            "(TaskRunning(task)) Wait(10);\n    WaitTask(task);\n}",
            "Для обычного ожидания окончания удобнее WaitTask.");
        add("TaskShouldStop", "Параллельные задачи", "Проверить запрос остановки", "TaskShouldStop()",
            "TaskShouldStop()", "Проверяет запрос остановки внутри текущей задачи.", "Аргументов нет.",
            "bool — true, если задаче следует закончиться.",
            "void Worker()\n{\n    while (!TaskShouldStop())\n    {\n        ScreenTextLine(0, \"time: "
            "%lld\", static_cast<long long>(Time()));\n        Wait(20);\n    }\n}\n\nint main()\n{\n    "
            "auto task = StartTask(Worker);\n    Wait(200);\n    StopTask(task);\n    WaitTask(task);\n    "
            "Wait(1500);\n}",
            "Проверка используется внутри функции задачи. Вызов сам по себе не завершает цикл: используй его "
            "в условии или сделай return.");
        add("SharedValue", "Параллельные задачи", "Общее значение", "SharedValue<T>",
            "SharedValue<int> speed(30);",
            "Хранит простое атомарное значение, доступное нескольким задачам без гонки чтения и записи "
            "одного значения.",
            "T — простой поддерживаемый тип: int, double, bool и другие подходящие для std::atomic.\nGet() — "
            "прочитать; Set(value) — записать.",
            "Объект SharedValue<T>.",
            "SharedValue<int> speed(30);\n\nvoid Monitor()\n{\n    while (!TaskShouldStop())\n    {\n        "
            "ScreenTextLine(0, \"speed: %d\", speed.Get());\n        Wait(20);\n    }\n}\n\nint main()\n{\n  "
            "  auto task = StartTask(Monitor);\n    speed.Set(40);\n    Wait(200);\n    StopTask(task);\n    "
            "WaitTask(task);\n    Wait(1500);\n}",
            "SharedValue не делает атомарной последовательность нескольких операций и не предназначен для "
            "произвольных строк, массивов или классов.");
        add("ConnectRobot", "Bluetooth", "Подключиться к EV3", "ConnectRobot(peer)",
            "ConnectRobot(\"EV3 2\");",
            "Подключает текущую программу к другому роботу для обмена сообщениями.",
            "peer — имя второго EV3, Bluetooth-адрес либо id робота в модели.", "Ничего (void).",
            "int main()\n{\n    ConnectRobot(\"EV3 2\");\n    SendMessage(\"start\", true);\n}",
            "На настоящем EV3 сначала выполни сопряжение кирпичей. На втором роботе запусти WaitForRobot. "
            "Компьютер посредником для обмена двух программ не является.");
        add("WaitForRobot", "Bluetooth", "Ждать подключения", "WaitForRobot()", "WaitForRobot();",
            "Ожидает подключения другой программы EV3 Studio к текущему кирпичу.", "Аргументов нет.",
            "Ничего (void).",
            "int main()\n{\n    WaitForRobot();\n    while (!MessageAvailable(\"start\")) Wait(20);\n    if "
            "(ReadBoolean(\"start\")) ScreenTextLine(0, \"Start\");\n    Wait(1500);\n}",
            "На настоящем кирпиче этот вызов должен быть выполнен перед ожиданием сообщений. В модели "
            "соединение задаётся именем или id второго робота.");
        add("SendMessage.number", "Bluetooth", "Отправить число", "SendMessage(mailbox, number)",
            "SendMessage(\"data\", 42);",
            "Отправляет число в именованный почтовый ящик подключённого робота.",
            "mailbox — имя ящика.\nnumber — числовое значение.", "Ничего (void).",
            "int main()\n{\n    ConnectRobot(\"EV3 2\");\n    SendMessage(\"distance\", 25.5);\n}",
            "На получателе используй то же имя ящика и ReadNumber.");
        add("SendMessage.text", "Bluetooth", "Отправить текст", "SendMessage(mailbox, text)",
            "SendMessage(\"text\", \"Hello\");", "Отправляет текстовое сообщение подключённому роботу.",
            "mailbox — имя ящика.\ntext — строка текста.", "Ничего (void).",
            "int main()\n{\n    ConnectRobot(\"EV3 2\");\n    SendMessage(\"text\", \"Hello from EV3\");\n}",
            "Сообщения передаются между программами EV3 Studio. Совместимость с протоколом ящиков EV3-G этим "
            "API не заявлена.");
        add("SendMessage.bool", "Bluetooth", "Отправить условие", "SendMessage(mailbox, flag)",
            "SendMessage(\"start\", true);", "Отправляет логическое значение true или false.",
            "mailbox — имя ящика.\nflag — bool.", "Ничего (void).",
            "int main()\n{\n    ConnectRobot(\"EV3 2\");\n    SendMessage(\"start\", true);\n}",
            "На получателе используй ReadBoolean с таким же именем ящика.");
        add("MessageAvailable", "Bluetooth", "Проверить сообщения", "MessageAvailable(mailbox)",
            "MessageAvailable(\"data\")", "Проверяет, есть ли непрочитанное сообщение в выбранном ящике.",
            "mailbox — имя ящика.", "bool — true, если доступно сообщение.",
            "int main()\n{\n    WaitForRobot();\n    while (!MessageAvailable(\"data\")) Wait(20);\n    "
            "ScreenTextLine(0, \"%.1f\", ReadNumber(\"data\"));\n    Wait(1500);\n}",
            "Проверка не удаляет сообщение. Цикл ожидания должен уступать время другим задачам через Wait.");
        add("ReadNumber", "Bluetooth", "Получить число", "ReadNumber(mailbox)", "ReadNumber(\"data\")",
            "Читает и удаляет из очереди следующее числовое сообщение.", "mailbox — имя ящика.",
            "double — полученное число.",
            "int main()\n{\n    WaitForRobot();\n    while (!MessageAvailable(\"data\")) Wait(20);\n    "
            "double value = ReadNumber(\"data\");\n    ScreenTextLine(0, \"%.1f\", value);\n    "
            "Wait(1500);\n}",
            "Сначала проверь наличие сообщения. Читать текст командой ReadNumber нельзя.");
        add("ReadMessage", "Bluetooth", "Получить текст", "ReadMessage(mailbox)", "ReadMessage(\"text\")",
            "Читает и удаляет следующее сообщение из выбранного ящика.", "mailbox — имя ящика.",
            "std::string — текст сообщения.",
            "int main()\n{\n    WaitForRobot();\n    while (!MessageAvailable(\"text\")) Wait(20);\n    "
            "ScreenTextLine(0, ReadMessage(\"text\"));\n    Wait(1500);\n}",
            "После чтения сообщение удаляется. Для повторного использования сохрани его в переменную.");
        add("ReadBoolean", "Bluetooth", "Получить условие", "ReadBoolean(mailbox)", "ReadBoolean(\"start\")",
            "Читает и удаляет следующее логическое сообщение.", "mailbox — имя ящика.",
            "bool — полученное значение.",
            "int main()\n{\n    WaitForRobot();\n    while (!MessageAvailable(\"start\")) Wait(20);\n    "
            "bool start = ReadBoolean(\"start\");\n    if (start) ScreenTextLine(0, \"Go\");\n    "
            "Wait(1500);\n}",
            "Логическое сообщение отправляется как true/false, а не как строка с этими словами.");

        // Additional EV3 Studio 0.3 commands.
        add("SetMotorTarget", "Моторы", "Перейти к положению",
            "SetMotorTarget(port, position, speed, wait = false)", "SetMotorTarget(A, 720, 30);",
            "Перемещает вал к абсолютному показанию энкодера. Положение отсчитывается от последнего сброса "
            "энкодера.",
            "port — A–D.\nposition — целевое показание в градусах.\nspeed — модуль скорости в "
            "процентах.\nwait — дождаться окончания.",
            "Ничего (void).",
            "int main()\n{\n    ResetMotorEncoder(A);\n    SetMotorTarget(A, 360, 30, true);\n    "
            "SetMotorTarget(A, 540, 30, true);\n}\n",
            "Второй вызов поворачивает ещё на 180°, а не на 540°. Для относительного поворота используй "
            "SetMotorDegrees.");
        add("GetMotorTarget", "Моторы", "Прочитать цель мотора", "GetMotorTarget(port)", "GetMotorTarget(A)",
            "Возвращает установленное абсолютное целевое показание энкодера.", "port — A–D.",
            "double — градусы.",
            "int main()\n{\n    SetMotorTarget(A, 180, 25);\n    ScreenTextLine(0, \"target: %.1f\", "
            "GetMotorTarget(A));\n    WaitUntilMotorStop(A);\n    Wait(1500);\n}\n",
            "Цель и текущее положение — разные значения. Текущее положение читается GetMotorEncoder.");
        add("SetMotorReversed", "Моторы", "Реверс мотора", "SetMotorReversed(port, reversed)",
            "SetMotorReversed(A, true);", "Устанавливает программное направление выбранного моторного порта.",
            "port — A–D.\nreversed — true или false.", "Ничего (void).",
            "int main()\n{\n    SetMotorReversed(A, true);\n    SetMotorSpeed(A, 25);\n    Wait(300);\n    "
            "StopMotor(A);\n}\n",
            "Настройка относится к данному порту. Проверь физическую установку и знак энкодера на небольшом "
            "движении.");
        add("SetMotorBrakeMode", "Моторы", "Режим торможения", "SetMotorBrakeMode(port, brake)",
            "SetMotorBrakeMode(A, true);", "Устанавливает сохранённый режим торможения выбранного порта.",
            "port — A–D.\nbrake — true или false.", "Ничего (void).",
            "int main()\n{\n    SetMotorBrakeMode(A, true);\n    SetMotorSpeed(A, 25);\n    Wait(300);\n    "
            "StopMotor(A);\n}\n",
            "Настройка относится к данному порту. Проверь физическую установку и знак энкодера на небольшом "
            "движении.");
        add("GetMotorReversed", "Моторы", "Прочитать реверс", "GetMotorReversed(port)", "GetMotorReversed(A)",
            "Проверяет, включено ли обращение направления мотора.", "port — A–D.", "bool.",
            "int main()\n{\n    ScreenTextLine(0, \"%s\", GetMotorReversed(A) ? \"yes\" : \"no\");\n    "
            "Wait(1500);\n}\n",
            "Чтение настройки не запускает и не останавливает мотор.");
        add("GetMotorBrakeMode", "Моторы", "Прочитать торможение", "GetMotorBrakeMode(port)",
            "GetMotorBrakeMode(A)", "Проверяет сохранённый режим торможения порта.", "port — A–D.", "bool.",
            "int main()\n{\n    ScreenTextLine(0, \"%s\", GetMotorBrakeMode(A) ? \"yes\" : \"no\");\n    "
            "Wait(1500);\n}\n",
            "Чтение настройки не запускает и не останавливает мотор.");
        add("GetMotorRPM", "Моторы", "Обороты в минуту", "GetMotorRPM(port)", "GetMotorRPM(B)",
            "Возвращает угловую скорость в оборотах в минуту по измерению вращения.", "port — A–D.",
            "double — об/мин со знаком направления.",
            "int main()\n{\n    SetMotorSpeed(B, 30);\n    Wait(300);\n    ScreenTextLine(0, \"rpm: %.1f\", "
            "GetMotorRPM(B));\n    StopMotor(B);\n    Wait(1500);\n}\n",
            "RPM не является заданным процентом мощности. Для устойчивого измерения нужен ненулевой "
            "промежуток времени.");
        add("WaitUntilMotorStop", "Моторы", "Дождаться мотора", "WaitUntilMotorStop(port)",
            "WaitUntilMotorStop(A);",
            "Ожидает завершения движения к цели выбранного мотора, уступая выполнение остальным задачам.",
            "port — A–D.", "Ничего (void).",
            "int main()\n{\n    SetMotorTarget(A, 360, 30);\n    WaitUntilMotorStop(A);\n    "
            "ScreenTextLine(0, \"Done\");\n    Wait(1500);\n}\n",
            "У непрерывно включённого мотора нет конечной цели; перед ожиданием задай целевой угол или "
            "ограниченное движение.");
        add("SetMotorSync", "Моторы", "Синхронное движение", "SetMotorSync(first, second, ratio, speed)",
            "SetMotorSync(B, C, 0, 35);", "Запускает синхронную пару моторов без ограничения времени.",
            "first, second — разные моторные порты.\nratio — −100…100: 0 прямо, ±50 одно колесо стоит, ±100 "
            "разворот.\nspeed — проценты. Время — миллисекунды, угол — градусы.",
            "Ничего (void).",
            "int main()\n{\n    SetMotorSync(B, C, 0, 35);\n    Wait(1000);\n    StopAllMotors();\n}\n",
            "В настройках портов учти зеркальную установку моторов. Синхронизация использует обратную связь "
            "энкодеров.");
        add("SetMotorSyncTime", "Моторы", "Синхронно по времени",
            "SetMotorSyncTime(first, second, ratio, milliseconds, speed)",
            "SetMotorSyncTime(B, C, 0, 1000, 35);", "Двигает синхронную пару в течение заданного времени.",
            "first, second — разные моторные порты.\nratio — −100…100: 0 прямо, ±50 одно колесо стоит, ±100 "
            "разворот.\nspeed — проценты. Время — миллисекунды, угол — градусы.",
            "Ничего (void).", "int main()\n{\n    SetMotorSyncTime(B, C, 0, 1000, 35);\n}\n",
            "В настройках портов учти зеркальную установку моторов. Синхронизация использует обратную связь "
            "энкодеров.");
        add("SetMotorSyncEncoder", "Моторы", "Синхронно по энкодеру",
            "SetMotorSyncEncoder(first, second, ratio, degrees, speed, wait = true)",
            "SetMotorSyncEncoder(B, C, 0, 360, 35);", "Двигает синхронную пару на заданное число градусов.",
            "first, second — разные моторные порты.\nratio — −100…100: 0 прямо, ±50 одно колесо стоит, ±100 "
            "разворот.\nspeed — проценты. Время — миллисекунды, угол — градусы.",
            "Ничего (void).", "int main()\n{\n    SetMotorSyncEncoder(B, C, 0, 360, 35);\n}\n",
            "В настройках портов учти зеркальную установку моторов. Синхронизация использует обратную связь "
            "энкодеров.");
        add("GetScreenSize", "Экран", "Размер экрана", "GetScreenSize()", "GetScreenSize()",
            "Возвращает размеры монохромного экрана EV3.", "Аргументов нет.",
            "ScreenSize — width = 178, height = 128.",
            "int main()\n{\n    auto size = GetScreenSize();\n    ScreenTextLine(0, \"Width: %d\", "
            "size.width);\n    ScreenTextLine(1, \"Height: %d\", size.height);\n    Wait(1500);\n}\n",
            "Координаты начинаются в левом верхнем углу: X вправо, Y вниз. Последний пиксель — (177, 127).");
        add("SelectFont", "Экран", "Выбрать шрифт", "SelectFont(font)", "SelectFont(ScreenFont::Large);",
            "Выбирает растровый шрифт для последующих операций с текстом.",
            "font — ScreenFont::Normal, Small, Large или Tiny.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    SelectFont(ScreenFont::Large);\n    ScreenText(0, 0, "
            "\"EV3\");\n}\n",
            "Шрифты имеют фиксированный размер в пикселях: Normal 8×9, Small 8×8, Large 16×16, Tiny 5×7.");
        add("GetScreenFont", "Экран", "Текущий шрифт", "GetScreenFont()", "GetScreenFont()",
            "Возвращает выбранный шрифт экрана.", "Аргументов нет.", "ScreenFont.",
            "int main()\n{\n    SelectFont(ScreenFont::Small);\n    auto font = GetScreenFont();\n    "
            "ScreenTextLine(0, \"%d\", static_cast<int>(font));\n    Wait(1500);\n}\n",
            "Значение используется для сохранения и восстановления настройки при рисовании интерфейса.");
        add("SetScreenAutoUpdate", "Экран", "Автообновление экрана", "SetScreenAutoUpdate(enabled)",
            "SetScreenAutoUpdate(false);",
            "Включает или отключает отправку картинки после каждой операции рисования.",
            "enabled — true или false.", "Ничего (void).",
            "int main()\n{\n    SetScreenAutoUpdate(false);\n    ClearScreen();\n    DrawRect(2, 2, 100, "
            "50);\n    UpdateScreen();\n    SetScreenAutoUpdate(true);\n}\n",
            "Пакетная отрисовка полезна для интерфейсов и анимации: пользователь видит целый готовый кадр.");
        add("UpdateScreen", "Экран", "Обновить экран", "UpdateScreen()", "UpdateScreen();",
            "Отправляет текущую пиксельную картинку на экран кирпича или модели.", "Аргументов нет.",
            "Ничего (void).",
            "int main()\n{\n    SetScreenAutoUpdate(false);\n    ScreenText(0, 0, \"Frame\");\n    "
            "UpdateScreen();\n}\n",
            "Пакетная отрисовка полезна для интерфейсов и анимации: пользователь видит целый готовый кадр.");
        add("BeginScreenUpdate", "Экран", "Начать кадр", "BeginScreenUpdate()", "BeginScreenUpdate();",
            "Начинает пакет рисования без промежуточных обновлений экрана.", "Аргументов нет.",
            "Ничего (void).",
            "int main()\n{\n    BeginScreenUpdate();\n    ClearScreen();\n    DrawRect(5, 5, 80, 30);\n    "
            "ScreenText(10, 12, \"EV3\");\n    EndScreenUpdate();\n}\n",
            "Пакетная отрисовка полезна для интерфейсов и анимации: пользователь видит целый готовый кадр.");
        add("EndScreenUpdate", "Экран", "Показать кадр", "EndScreenUpdate()", "EndScreenUpdate();",
            "Завершает пакет рисования и показывает готовую картинку.", "Аргументов нет.", "Ничего (void).",
            "int main()\n{\n    BeginScreenUpdate();\n    FillRect(0, 0, 178, 128);\n    "
            "ScreenInverseText(8, 8, \"Ready\");\n    EndScreenUpdate();\n}\n",
            "Пакетная отрисовка полезна для интерфейсов и анимации: пользователь видит целый готовый кадр.");
        add("ScreenInverseText", "Экран", "Инверсный текст", "ScreenInverseText(x, y, text, ...)",
            "ScreenInverseText(8, 8, \"Value: %d\", 42);", "Рисует текст с обратными цветами по координатам.",
            "x, y — координаты в пикселях или номер строки от 0 сверху.\ntext — строка UTF-8; можно "
            "использовать %d, %.1f и другие форматы printf.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    ScreenInverseText(8, 8, \"Value: %d\", 42);\n}\n",
            "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен "
            "соответствовать типу аргумента.");
        add("ScreenTextLine", "Экран", "Текст в строке", "ScreenTextLine(line, text, ...)",
            "ScreenTextLine(0, \"Value: %d\", 42);", "Выводит текст в строку выбранного шрифта.",
            "line — номер строки от 0 сверху.\ntext — строка UTF-8; можно "
            "использовать %d, %.1f и другие форматы printf.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    ScreenTextLine(0, \"Value: %d\", 42);\n}\n",
            "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен "
            "соответствовать типу аргумента.");
        add("ScreenCenteredTextLine", "Экран", "Текст по центру", "ScreenCenteredTextLine(line, text, ...)",
            "ScreenCenteredTextLine(1, \"EV3\");", "Выводит текст по центру строки.",
            "line — номер строки от 0 сверху.\ntext — строка UTF-8; можно "
            "использовать %d, %.1f и другие форматы printf.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    ScreenCenteredTextLine(1, \"EV3\");\n}\n",
            "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен "
            "соответствовать типу аргумента.");
        add("ScreenBigTextLine", "Экран", "Крупная строка", "ScreenBigTextLine(line, text, ...)",
            "ScreenBigTextLine(0, \"EV3\");", "Выводит строку крупным шрифтом 16×16.",
            "line — номер строки от 0 сверху.\ntext — строка UTF-8; можно "
            "использовать %d, %.1f и другие форматы printf.",
            "Ничего (void).", "int main()\n{\n    ClearScreen();\n    ScreenBigTextLine(0, \"EV3\");\n}\n",
            "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен "
            "соответствовать типу аргумента.");
        add("ScreenCenteredBigTextLine", "Экран", "Крупно по центру",
            "ScreenCenteredBigTextLine(line, text, ...)", "ScreenCenteredBigTextLine(1, \"Ready\");",
            "Выводит крупную строку по центру экрана.",
            "line — номер строки от 0 сверху.\ntext — строка UTF-8; можно "
            "использовать %d, %.1f и другие форматы printf.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    ScreenCenteredBigTextLine(1, \"Ready\");\n}\n",
            "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен "
            "соответствовать типу аргумента.");
        add("ScreenInverseTextLine", "Экран", "Инверсная строка", "ScreenInverseTextLine(line, text, ...)",
            "ScreenInverseTextLine(2, \"Selected\");", "Выводит строку с обратными цветами.",
            "line — номер строки от 0 сверху.\ntext — строка UTF-8; можно "
            "использовать %d, %.1f и другие форматы printf.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    ScreenInverseTextLine(2, \"Selected\");\n}\n",
            "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен "
            "соответствовать типу аргумента.");
        add("ClearScreenLine", "Экран", "Очистить строку", "ClearScreenLine(line)", "ClearScreenLine(1);",
            "Стирает одну текстовую строку с учётом выбранного шрифта.", "line — номер строки от 0 сверху.",
            "Ничего (void).",
            "int main()\n{\n    ScreenTextLine(1, \"Old value\");\n    ClearScreenLine(1);\n    "
            "ScreenTextLine(1, \"New\");\n}\n",
            "Остальная часть картинки сохраняется.");
        add("ScrollScreen", "Экран", "Прокрутить экран", "ScrollScreen(pixels)", "ScrollScreen(10);",
            "Сдвигает пиксельную картинку вертикально, освобождённую область очищает.",
            "pixels — положительное число сдвигает вверх, отрицательное вниз.", "Ничего (void).",
            "int main()\n{\n    ScreenTextLine(1, \"First\");\n    ScreenTextLine(2, \"Second\");\n    "
            "ScrollScreen(10);\n}\n",
            "Единица прокрутки — пиксель, а не номер строки.");
        add("SetPixel", "Экран", "Установить пиксель", "SetPixel(x, y, black = true)",
            "SetPixel(20, 15, true);", "Делает пиксель чёрным или белым.",
            "x — 0…177, y — 0…127.\nblack — true для чёрного, false для белого.", "Ничего (void).",
            "int main()\n{\n    SetPixel(20, 15);\n    SetPixel(20, 15, true);\n}\n",
            "Картинка одинакова в модели и на кирпиче. Чтение пикселя не изменяет экран.");
        add("ClearPixel", "Экран", "Стереть пиксель", "ClearPixel(x, y)", "ClearPixel(20, 15);",
            "Делает выбранный пиксель белым.",
            "x — 0…177, y — 0…127.\nblack — true для чёрного, false для белого.", "Ничего (void).",
            "int main()\n{\n    SetPixel(20, 15);\n    ClearPixel(20, 15);\n}\n",
            "Картинка одинакова в модели и на кирпиче. Чтение пикселя не изменяет экран.");
        add("InvertPixel", "Экран", "Инвертировать пиксель", "InvertPixel(x, y)", "InvertPixel(20, 15);",
            "Меняет белый пиксель на чёрный, а чёрный на белый.",
            "x — 0…177, y — 0…127.\nblack — true для чёрного, false для белого.", "Ничего (void).",
            "int main()\n{\n    SetPixel(20, 15);\n    InvertPixel(20, 15);\n}\n",
            "Картинка одинакова в модели и на кирпиче. Чтение пикселя не изменяет экран.");
        add("GetPixel", "Экран", "Прочитать пиксель", "GetPixel(x, y)", "GetPixel(20, 15)",
            "Читает текущее состояние пикселя из картинки экрана.",
            "x — 0…177, y — 0…127.\nblack — true для чёрного, false для белого.",
            "bool — true для чёрного пикселя.",
            "int main()\n{\n    SetPixel(20, 15);\n    ScreenTextLine(0, \"%s\", GetPixel(20, 15) ? \"yes\" "
            ": \"no\");\n    Wait(1500);\n}\n",
            "Картинка одинакова в модели и на кирпиче. Чтение пикселя не изменяет экран.");
        add("DrawLine", "Экран", "Нарисовать линию", "DrawLine(x1, y1, x2, y2)", "DrawLine(5, 5, 150, 100);",
            "Рисует чёрный контур фигуры.", "Координаты двух концов линии в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    DrawLine(5, 5, 150, 100);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("EraseLine", "Экран", "Стереть линию", "EraseLine(x1, y1, x2, y2)", "EraseLine(5, 5, 150, 100);",
            "Стирает соответствующие пиксели белым.", "Координаты двух концов линии в пикселях.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    FillRect(0, 0, 178, 128);\n    EraseLine(5, 5, 150, "
            "100);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("InvertLine", "Экран", "Инвертировать линию", "InvertLine(x1, y1, x2, y2)",
            "InvertLine(5, 5, 150, 100);", "Меняет цвета соответствующих пикселей на противоположные.",
            "Координаты двух концов линии в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    InvertLine(5, 5, 150, 100);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("DrawRect", "Экран", "Нарисовать прямоугольник", "DrawRect(x, y, width, height)",
            "DrawRect(10, 10, 90, 50);", "Рисует чёрный контур фигуры.",
            "Координаты левого верхнего угла, ширина и высота в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    DrawRect(10, 10, 90, 50);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("FillRect", "Экран", "Залить прямоугольник", "FillRect(x, y, width, height)",
            "FillRect(10, 10, 90, 50);", "Закрашивает фигуру чёрным фигуры.",
            "Координаты левого верхнего угла, ширина и высота в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    FillRect(10, 10, 90, 50);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("EraseRect", "Экран", "Стереть прямоугольник", "EraseRect(x, y, width, height)",
            "EraseRect(10, 10, 90, 50);", "Стирает соответствующие пиксели белым.",
            "Координаты левого верхнего угла, ширина и высота в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    FillRect(0, 0, 178, 128);\n    EraseRect(10, 10, 90, "
            "50);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("InvertRect", "Экран", "Инвертировать прямоугольник", "InvertRect(x, y, width, height)",
            "InvertRect(10, 10, 90, 50);", "Меняет цвета соответствующих пикселей на противоположные.",
            "Координаты левого верхнего угла, ширина и высота в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    InvertRect(10, 10, 90, 50);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("DrawEllipse", "Экран", "Нарисовать эллипс", "DrawEllipse(x, y, width, height)",
            "DrawEllipse(10, 10, 90, 50);", "Рисует чёрный контур фигуры.",
            "Левый верхний угол и размер ограничивающего прямоугольника в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    DrawEllipse(10, 10, 90, 50);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("FillEllipse", "Экран", "Залить эллипс", "FillEllipse(x, y, width, height)",
            "FillEllipse(10, 10, 90, 50);", "Закрашивает фигуру чёрным фигуры.",
            "Левый верхний угол и размер ограничивающего прямоугольника в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    FillEllipse(10, 10, 90, 50);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("EraseEllipse", "Экран", "Стереть эллипс", "EraseEllipse(x, y, width, height)",
            "EraseEllipse(10, 10, 90, 50);", "Стирает соответствующие пиксели белым.",
            "Левый верхний угол и размер ограничивающего прямоугольника в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    FillRect(0, 0, 178, 128);\n    EraseEllipse(10, 10, 90, "
            "50);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("InvertEllipse", "Экран", "Инвертировать эллипс", "InvertEllipse(x, y, width, height)",
            "InvertEllipse(10, 10, 90, 50);", "Меняет цвета соответствующих пикселей на противоположные.",
            "Левый верхний угол и размер ограничивающего прямоугольника в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    InvertEllipse(10, 10, 90, 50);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("DrawCircle", "Экран", "Нарисовать круг", "DrawCircle(x, y, radius)", "DrawCircle(60, 60, 30);",
            "Рисует чёрный контур фигуры.", "Координаты центра и радиус в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    DrawCircle(60, 60, 30);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("FillCircle", "Экран", "Залить круг", "FillCircle(x, y, radius)", "FillCircle(60, 60, 30);",
            "Закрашивает фигуру чёрным фигуры.", "Координаты центра и радиус в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    FillCircle(60, 60, 30);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("EraseCircle", "Экран", "Стереть круг", "EraseCircle(x, y, radius)", "EraseCircle(60, 60, 30);",
            "Стирает соответствующие пиксели белым.", "Координаты центра и радиус в пикселях.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    FillRect(0, 0, 178, 128);\n    EraseCircle(60, 60, "
            "30);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("InvertCircle", "Экран", "Инвертировать круг", "InvertCircle(x, y, radius)",
            "InvertCircle(60, 60, 30);", "Меняет цвета соответствующих пикселей на противоположные.",
            "Координаты центра и радиус в пикселях.", "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    InvertCircle(60, 60, 30);\n}\n",
            "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры "
            "задаются в пикселях, не миллиметрах.");
        add("DrawImage", "Экран", "Нарисовать изображение", "DrawImage(x, y, path, inverted = false)",
            "DrawImage(0, 0, \"picture.bmp\");", "Рисует изображение из файла проекта в монохромном виде.",
            "x, y — левый верхний угол в пикселях.\npath — BMP, PBM или подготовленный ресурс "
            ".ev3img.\ninverted — поменять чёрный и белый.",
            "Ничего (void).", "int main()\n{\n    ClearScreen();\n    DrawImage(0, 0, \"picture.bmp\");\n}\n",
            "Добавь файл в ресурсы проекта. PNG может быть преобразован приложением в .ev3img; произвольный "
            "формат не читается автоматически.");
        add("DrawIcon", "Экран", "Нарисовать значок", "DrawIcon(x, y, icon, size = 16)",
            "DrawIcon(10, 10, ScreenIcon::Info);", "Рисует один из встроенных значков без внешнего файла.",
            "icon — ScreenIcon::Info, Warning, Error, Check, Cross, ArrowUp, ArrowDown, ArrowLeft, "
            "ArrowRight, Question, Heart или Robot.\nsize — размер в пикселях.",
            "Ничего (void).",
            "int main()\n{\n    ClearScreen();\n    DrawIcon(12, 12, ScreenIcon::Check, 24);\n}\n",
            "Значки рисуются в общем пиксельном буфере, поэтому их можно стирать, читать и инвертировать.");
        add("GetButtonPressCount", "Кнопки и свет", "Число нажатий",
            "GetButtonPressCount(button, reset = false)", "GetButtonPressCount(Enter)",
            "Читает накопленный счётчик событий выбранной кнопки кирпича.",
            "button — Up, Enter, Down, Right, Left или Back.\nreset — очистить счётчик после чтения.",
            "int — число событий.",
            "int main()\n{\n    ClearButtonEvents();\n    WaitForButtonPress();\n    ScreenTextLine(0, "
            "\"%d\", GetButtonPressCount(Enter, true));\n    Wait(1500);\n}\n",
            "Удерживание кнопки и новое нажатие — разные вещи. Для текущего состояния используй "
            "ButtonPressed.");
        add("GetButtonReleaseCount", "Кнопки и свет", "Число отпусканий",
            "GetButtonReleaseCount(button, reset = false)", "GetButtonReleaseCount(Enter)",
            "Читает накопленный счётчик событий выбранной кнопки кирпича.",
            "button — Up, Enter, Down, Right, Left или Back.\nreset — очистить счётчик после чтения.",
            "int — число событий.",
            "int main()\n{\n    ClearButtonEvents();\n    WaitForButtonPress();\n    ScreenTextLine(0, "
            "\"%d\", GetButtonReleaseCount(Enter, true));\n    Wait(1500);\n}\n",
            "Удерживание кнопки и новое нажатие — разные вещи. Для текущего состояния используй "
            "ButtonPressed.");
        add("WaitForButtonPress", "Кнопки и свет", "Дождаться нажатия кнопки", "WaitForButtonPress(mask = 63)",
            "WaitForButtonPress();", "Ждёт нажатия одной из выбранных кнопок кирпича.",
            "mask — кнопка Up, Enter, Down, Right, Left или Back. Значение 63 (по умолчанию) — любая "
            "из шести кнопок; оператор | объединяет несколько кнопок, например Enter | Back.",
            "BrickButton — нажатая кнопка.",
            "int main()\n{\n    auto button = WaitForButtonPress(Enter | Back);\n    ScreenTextLine(0, "
            "\"%d\", static_cast<int>(button));\n    Wait(1500);\n}\n",
            "Ожидание уступает выполнение другим задачам и реагирует на запрос завершения программы.");
        add("WaitForButtonRelease", "Кнопки и свет", "Дождаться отпускания кнопки", "WaitForButtonRelease(button)",
            "WaitForButtonRelease(Enter);", "Ждёт, пока выбранная кнопка будет отпущена.",
            "button — Up, Enter, Down, Right, Left или Back.", "Ничего (void).",
            "int main()\n{\n    WaitForButtonPress(Enter);\n    WaitForButtonRelease(Enter);\n    "
            "ScreenTextLine(0, \"Released\");\n    Wait(1500);\n}\n",
            "Полезно перед повторной обработкой Enter: удерживание не должно считаться новым нажатием.");
        add("ClearButtonEvents", "Кнопки и свет", "Очистить события кнопок", "ClearButtonEvents()",
            "ClearButtonEvents();", "Удаляет накопленные события и обнуляет счётчики кнопок.",
            "Аргументов нет.", "Ничего (void).",
            "int main()\n{\n    ClearButtonEvents();\n    WaitForButtonPress(Enter);\n    ScreenTextLine(0, "
            "\"%d\", GetButtonPressCount(Enter));\n    Wait(1500);\n}\n",
            "Очистка истории не меняет физическое состояние удерживаемой кнопки.");
        add("GenerateButtonPress", "Кнопки и свет", "Создать нажатие", "GenerateButtonPress(button)",
            "GenerateButtonPress(Enter);",
            "Создаёт программное событие выбранной кнопки для проверки интерфейса.",
            "button — Up, Enter, Down, Right, Left или Back.", "Ничего (void).",
            "int main()\n{\n    ClearButtonEvents();\n    GenerateButtonPress(Enter);\n    "
            "GenerateButtonRelease(Enter);\n    ScreenTextLine(0, \"%d\", GetButtonPressCount(Enter));\n    "
            "Wait(1500);\n}\n",
            "Программное событие предназначено для интерфейса программы, а не для управления системным меню "
            "прошивки.");
        add("GenerateButtonRelease", "Кнопки и свет", "Создать отпускание", "GenerateButtonRelease(button)",
            "GenerateButtonRelease(Enter);",
            "Создаёт программное событие выбранной кнопки для проверки интерфейса.",
            "button — Up, Enter, Down, Right, Left или Back.", "Ничего (void).",
            "int main()\n{\n    ClearButtonEvents();\n    GenerateButtonPress(Enter);\n    "
            "GenerateButtonRelease(Enter);\n    ScreenTextLine(0, \"%d\", GetButtonPressCount(Enter));\n    "
            "Wait(1500);\n}\n",
            "Программное событие предназначено для интерфейса программы, а не для управления системным меню "
            "прошивки.");
        add("SetSoundVolume", "Звук", "Задать громкость", "SetSoundVolume(volume)", "SetSoundVolume(50);",
            "Устанавливает громкость по умолчанию.", "volume — 0…100 %.", "Ничего (void).",
            "int main()\n{\n    SetSoundVolume(40);\n    PlayImmediateTone(440, 200);\n}\n",
            "Громкость 0 отключает звук.");
        add("GetSoundVolume", "Звук", "Прочитать громкость", "GetSoundVolume()", "GetSoundVolume()",
            "Читает громкость по умолчанию.", "Аргументов нет.", "int — проценты.",
            "int main()\n{\n    SetSoundVolume(40);\n    ScreenTextLine(0, \"%d\", GetSoundVolume());\n    "
            "Wait(1500);\n}\n",
            "Значение относится к звуку этой программы.");
        add("PlaySoundFile", "Звук", "Воспроизвести звуковой файл", "PlaySoundFile(path, wait = false)",
            "PlaySoundFile(\"sound.wav\");", "Запускает звуковой ресурс проекта. При wait = false текущая "
            "задача сразу продолжает выполнение; при wait = true ждёт окончания звука.",
            "path — имя добавленного в проект WAV, RSF или RSO.\nwait — ждать окончания воспроизведения.", "Ничего (void).",
            "int main()\n{\n    PlaySoundFile(\"sound.wav\", true);\n}\n",
            "Добавь файл звука в ресурсы проекта. Переносимый пример sound.wav — несжатый моно PCM WAV "
            "8000 Гц, 8 бит. Модель также воспроизводит PCM WAV 8/16 бит (моно или стерео) и RSF/RSO "
            "(PCM или ADPCM). Приложение преобразует поддерживаемые WAV и RSF/RSO "
            "(PCM или ADPCM) в моно PCM WAV 8000 Гц для кирпича. Без подготовленного ресурса аппаратный "
            "модуль принимает моно PCM WAV 8000 Гц (8/16 бит) или несжатый RSF 8000 Гц; MP3 не поддерживается. "
            "Команда заменяет текущий звук, но не очищает очередь QueueTone.");
        add("StopSound", "Звук", "Остановить звук", "StopSound()", "StopSound();",
            "Останавливает текущее воспроизведение и очищает очередь тонов QueueTone.", "Аргументов нет.", "Ничего (void).",
            "int main()\n{\n    PlayImmediateTone(440, 1000);\n    Wait(100);\n    StopSound();\n}\n",
            "Управление звуком не останавливает моторы.");
        add("ClearSounds", "Звук", "Очистить очередь звуков", "ClearSounds()", "ClearSounds();",
            "Очищает очередь и останавливает воспроизведение звуков программы.", "Аргументов нет.",
            "Ничего (void).",
            "int main()\n{\n    QueueTone(440, 100);\n    QueueTone(660, 100);\n    ClearSounds();\n}\n",
            "Используй при выходе из звукового меню или перезапуске мелодии.");
        add("IsSoundPlaying", "Звук", "Проверить звук", "IsSoundPlaying()", "IsSoundPlaying()",
            "Проверяет, воспроизводится ли сейчас тон или звуковой файл.", "Аргументов нет.", "bool — true во время воспроизведения.",
            "int main()\n{\n    PlayImmediateTone(440, 300);\n    while (IsSoundPlaying()) Wait(10);\n}\n",
            "Проверка не ждёт окончания сама по себе и не сообщает о ещё не запущенных тонах в очереди.");
        add("QueueTone", "Звук", "Тон в очередь", "QueueTone(frequency, milliseconds, volume = -1)",
            "QueueTone(440, 200);", "Добавляет тон к очереди последовательного воспроизведения.",
            "frequency — герцы.\nmilliseconds — миллисекунды.\nvolume — 0…100 %, −1 означает громкость по "
            "умолчанию.",
            "Ничего (void).",
            "int main()\n{\n    QueueTone(440, 150);\n    QueueTone(660, 150);\n    Wait(400);\n}\n",
            "Вызов сразу продолжает программу. Очередь играет тоны последовательно после текущего звука. "
            "StopSound и ClearSounds останавливают воспроизведение и очищают очередь.");
        add("PlayImmediateTone", "Звук", "Немедленный тон",
            "PlayImmediateTone(frequency, milliseconds, volume = -1)", "PlayImmediateTone(440, 200);",
            "Начинает тон немедленно, прерывая текущий звук и очищая очередь QueueTone. "
            "Текущая задача сразу продолжает выполнение.",
            "frequency — герцы.\nmilliseconds — миллисекунды.\nvolume — проценты или −1 для громкости по "
            "умолчанию.",
            "Ничего (void).",
            "int main()\n{\n    SetSoundVolume(30);\n    PlayImmediateTone(880, 200);\n    Wait(250);\n}\n",
            "В EV3 Studio длительность всегда задаётся в миллисекундах; RobotC использует другую единицу для "
            "playTone.");
        add("GetBatteryVoltage", "Питание", "Напряжение аккумулятора", "GetBatteryVoltage()",
            "GetBatteryVoltage()", "Читает напряжение питания кирпича.", "Аргументов нет.",
            "double — вольты.",
            "int main()\n{\n    ScreenTextLine(0, \"Battery: %.2f V\", GetBatteryVoltage());\n    "
            "Wait(1500);\n}\n",
            "В модели используется заданное модельное значение. Реальные измерения доступны только при "
            "выполнении на кирпиче.");
        add("GetBatteryCurrent", "Питание", "Ток аккумулятора", "GetBatteryCurrent()", "GetBatteryCurrent()",
            "Читает ток, потребляемый кирпичом.", "Аргументов нет.", "double — амперы.",
            "int main()\n{\n    ScreenTextLine(0, \"Current: %.3f A\", GetBatteryCurrent());\n    "
            "Wait(1500);\n}\n",
            "В модели используется заданное модельное значение. Реальные измерения доступны только при "
            "выполнении на кирпиче.");
        add("GetPowerDownTimer", "Питание", "Таймер отключения", "GetPowerDownTimer()", "GetPowerDownTimer()",
            "Читает установленный интервал автоматического отключения.", "Аргументов нет.", "int — минуты.",
            "int main()\n{\n    ScreenTextLine(0, \"%d\", GetPowerDownTimer());\n    Wait(1500);\n}\n",
            "В модели используется заданное модельное значение. Реальные измерения доступны только при "
            "выполнении на кирпиче.");
        add("SetPowerDownTimer", "Питание", "Настроить отключение", "SetPowerDownTimer(minutes)",
            "SetPowerDownTimer(30);", "Настраивает интервал автоматического отключения кирпича.",
            "minutes — время в минутах; поддерживаемый диапазон проверяется библиотекой.", "Ничего (void).",
            "int main()\n{\n    SetPowerDownTimer(30);\n    ScreenTextLine(0, \"%d\", "
            "GetPowerDownTimer());\n    Wait(1500);\n}\n",
            "В модели настройка сохраняется. Управление таймером через аппаратный backend пока не "
            "подтверждено для штатной прошивки и может завершиться явной ошибкой unsupported. Это не "
            "задержка Wait.");
        add("RuntimeResourcePath", "Файлы", "Путь к ресурсу проекта", "RuntimeResourcePath(relativePath)",
            "RuntimeResourcePath(\"picture.bmp\")", "Возвращает переносимый путь к ресурсу текущего проекта.",
            "relativePath — относительное имя файла изображения, звука или других данных.", "std::string.",
            "int main()\n{\n    ScreenTextLine(0, RuntimeResourcePath(\"picture.bmp\"));\n    "
            "Wait(1500);\n}\n",
            "Добавь файл в проект, чтобы приложение скопировало его вместе с программой. Ресурсы и "
            "записываемые данные программы имеют разные каталоги.");
        add("FileDataPath", "Файлы", "Путь к файлу данных", "FileDataPath(name)", "FileDataPath(\"log.txt\")",
            "Возвращает путь к файлу в каталоге данных текущей программы.", "name — относительное имя файла.",
            "std::string.",
            "int main()\n{\n    ScreenTextLine(0, FileDataPath(\"log.txt\"));\n    Wait(1500);\n}\n",
            "Каталог данных модели и каталог данных на кирпиче физически различаются. Для переносимого пути "
            "используй FileDataPath и ресурсы проекта.");
        add("FileExists", "Файлы", "Проверить файл", "FileExists(path)", "FileExists(\"log.txt\")",
            "Проверяет наличие файла данных.", "path — имя или путь к файлу.", "bool.",
            "int main()\n{\n    ScreenTextLine(0, \"%s\", FileExists(\"log.txt\") ? \"yes\" : \"no\");\n    "
            "Wait(1500);\n}\n",
            "Каталог данных модели и каталог данных на кирпиче физически различаются. Для переносимого пути "
            "используй FileDataPath и ресурсы проекта.");
        add("ReadTextFile", "Файлы", "Прочитать текстовый файл", "ReadTextFile(path)",
            "ReadTextFile(\"log.txt\")", "Читает текстовый файл целиком.", "path — имя файла данных.",
            "std::string.",
            "int main()\n{\n    if (FileExists(\"log.txt\"))\n        ScreenTextLine(0, "
            "ReadTextFile(\"log.txt\"));\n    Wait(1500);\n}\n",
            "Каталог данных модели и каталог данных на кирпиче физически различаются. Для переносимого пути "
            "используй FileDataPath и ресурсы проекта.");
        add("WriteTextFile", "Файлы", "Записать текстовый файл", "WriteTextFile(path, text, append = false)",
            "WriteTextFile(\"log.txt\", \"Ready\\n\");", "Записывает текст в файл данных программы.",
            "path — имя файла.\ntext — содержимое UTF-8.\nappend — режим записи: false — перезаписать "
            "файл (по умолчанию), true — дописать текст в конец. В блоках выбери «Перезаписать» или «Дописать».",
            "Ничего (void).",
            "int main()\n{\n    WriteTextFile(\"log.txt\", \"Ready\\n\");\n    WriteTextFile(\"log.txt\", "
            "\"Next\\n\", true);\n    ScreenTextLine(0, ReadTextFile(\"log.txt\"));\n    Wait(1500);\n}\n",
            "Каталог данных модели и каталог данных на кирпиче физически различаются. Для переносимого пути "
            "используй FileDataPath и ресурсы проекта.");
        add("DegreesToRadians", "Математика", "Градусы в радианы", "DegreesToRadians(value)",
            "DegreesToRadians(90)", "Переводит угол из градусов в радианы.", "value — число.",
            "Числовой результат.",
            "int main()\n{\n    ScreenTextLine(0, \"%.1f\", DegreesToRadians(90));\n    Wait(1500);\n}\n",
            "Для обычных функций стандартной библиотеки добавь нужный заголовок C++, например <cmath>.");
        add("RadiansToDegrees", "Математика", "Радианы в градусы", "RadiansToDegrees(value)",
            "RadiansToDegrees(3.141592653589793)", "Переводит угол из радиан в градусы.", "value — число.",
            "Числовой результат.",
            "int main()\n{\n    ScreenTextLine(0, \"%.1f\", RadiansToDegrees(3.141592653589793));\n    "
            "Wait(1500);\n}\n",
            "Для обычных функций стандартной библиотеки добавь нужный заголовок C++, например <cmath>.");
        add("SinDegrees", "Математика", "Синус в градусах", "SinDegrees(value)", "SinDegrees(30)",
            "Вычисляет синус угла, заданного в градусах.", "value — число.", "Числовой результат.",
            "int main()\n{\n    ScreenTextLine(0, \"%.1f\", SinDegrees(30));\n    Wait(1500);\n}\n",
            "Для обычных функций стандартной библиотеки добавь нужный заголовок C++, например <cmath>.");
        add("CosDegrees", "Математика", "Косинус в градусах", "CosDegrees(value)", "CosDegrees(60)",
            "Вычисляет косинус угла, заданного в градусах.", "value — число.", "Числовой результат.",
            "int main()\n{\n    ScreenTextLine(0, \"%.1f\", CosDegrees(60));\n    Wait(1500);\n}\n",
            "Для обычных функций стандартной библиотеки добавь нужный заголовок C++, например <cmath>.");
        add("Sign", "Математика", "Знак числа", "Sign(value)", "Sign(-12)",
            "Возвращает знак числа: −1, 0 или 1.", "value — число.", "Числовой результат.",
            "int main()\n{\n    ScreenTextLine(0, \"%d\", Sign(-12));\n    Wait(1500);\n}\n",
            "Для обычных функций стандартной библиотеки добавь нужный заголовок C++, например <cmath>.");
        add("std::sin", "Математика", "Синус (радианы)", "std::sin(value)", "std::sin(1.57079632679)",
            "Вычисляет синус угла в радианах.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::sin(1.57079632679));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::cos", "Математика", "Косинус (радианы)", "std::cos(value)", "std::cos(0.0)",
            "Вычисляет косинус угла в радианах.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::cos(0.0));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::tan", "Математика", "Тангенс (радианы)", "std::tan(value)", "std::tan(0.5)",
            "Вычисляет тангенс угла в радианах.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::tan(0.5));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::asin", "Математика", "Арксинус (радианы)", "std::asin(value)", "std::asin(0.5)",
            "Возвращает угол в радианах.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::asin(0.5));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::acos", "Математика", "Арккосинус (радианы)", "std::acos(value)", "std::acos(0.5)",
            "Возвращает угол в радианах.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::acos(0.5));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::atan", "Математика", "Арктангенс (радианы)", "std::atan(value)", "std::atan(1.0)",
            "Возвращает угол в радианах.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::atan(1.0));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::atan2", "Математика", "Угол по двум координатам (радианы)", "std::atan2(y, x)",
            "std::atan2(1.0, 1.0)", "Возвращает угол направления (y, x) с учётом четверти.",
            "y, x — координаты направления; порядок аргументов: сначала y, затем x.", "double — угол от −π до π радиан.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::atan2(1.0, 1.0));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::sqrt", "Математика", "Квадратный корень", "std::sqrt(value)", "std::sqrt(25.0)",
            "Вычисляет квадратный корень неотрицательного числа.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::sqrt(25.0));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::pow", "Математика", "Возвести в степень", "std::pow(base, exponent)", "std::pow(2.0, 3.0)",
            "Возводит основание в степень.",
            "base — основание; exponent — показатель степени. Для дробного показателя используй "
            "неотрицательное основание.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::pow(2.0, 3.0));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::fabs", "Математика", "Модуль", "std::fabs(value)", "std::fabs(-3.5)",
            "Возвращает абсолютное значение числа.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::fabs(-3.5));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::floor", "Математика", "Округлить вниз", "std::floor(value)", "std::floor(3.8)",
            "Округляет к меньшему целому.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::floor(3.8));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::ceil", "Математика", "Округлить вверх", "std::ceil(value)", "std::ceil(3.2)",
            "Округляет к большему целому.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::ceil(3.2));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("round", "Математика", "Округлить до целого", "::round(value)", "::round(3.5)",
            "Округляет к ближайшему целому, половины от нуля.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", ::round(3.5));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::exp", "Математика", "Экспонента", "std::exp(value)", "std::exp(1.0)",
            "Вычисляет экспоненту.", "Аргументы — числа double; проверь допустимую область определения.",
            "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::exp(1.0));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::log", "Математика", "Натуральный логарифм", "std::log(value)", "std::log(10.0)",
            "Вычисляет логарифм по основанию e.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::log(10.0));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::log10", "Математика", "Десятичный логарифм", "std::log10(value)", "std::log10(100.0)",
            "Вычисляет логарифм по основанию 10.",
            "Аргументы — числа double; проверь допустимую область определения.", "double.",
            "#include <cmath>\nint main()\n{\n    ScreenTextLine(0, \"%.1f\", std::log10(100.0));\n    "
            "Wait(1500);\n}\n",
            "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.");
        add("std::mt19937", "Математика", "Случайные числа", "std::mt19937(seed)",
            "std::mt19937 generator(12345);",
            "Создаёт стандартный воспроизводимый генератор случайных чисел.",
            "seed — начальное значение генератора.\nstd::uniform_int_distribution<int>(min, max) задаёт "
            "равномерный диапазон.",
            "Объект генератора.",
            "#include <random>\nint main()\n{\n    std::mt19937 generator(12345);\n    "
            "std::uniform_int_distribution<int> distribution(1, 6);\n    ScreenTextLine(0, \"%d\", "
            "distribution(generator));\n    Wait(1500);\n}\n",
            "Добавь #include <random>. Одинаковое начальное значение даёт одинаковую последовательность.");
        add("GetSensorValues", "I2C и NXT", "Прочитать все каналы", "GetSensorValues(port)",
            "GetSensorValues(S1)", "Читает все значения текущего режима датчика.",
            "port — S1–S4 или имя из настроек портов.",
            "std::vector<double> — каналы в порядке выбранного режима.",
            "int main()\n{\n    auto values = GetSensorValues(S1);\n    for (int channel = 0; channel < "
            "static_cast<int>(values.size()) && channel < 12; ++channel)\n        ScreenTextLine(channel, "
            "\"Ch %d: %.1f\", channel, values[channel]);\n    Wait(1500);\n}",
            "У неподключённого порта нет режима. Для сторонних I2C устройств настрой адрес, регистр и формат "
            "данных. В модели ИК-сикер в режимах dc/ac возвращает направление 0–9 и пять уровней "
            "сигнала 0–255; 0 означает отсутствие сигнала. Компас в режиме heading возвращает угол "
            "0–359°. Компас и ИК-сикер пока доступны только в модели; это отдельные типы, не ИК-датчик "
            "EV3.");
        add("GetSensorValue", "I2C и NXT", "Прочитать канал", "GetSensorValue(port, index = 0)",
            "GetSensorValue(S1)", "Читает один канал выбранного режима.",
            "port — S1–S4 или имя из настроек портов.\nindex — "
            "номер канала от 0.",
            "double.",
            "int main()\n{\n    ScreenTextLine(0, \"sensor: %.1f\", GetSensorValue(S1));\n    "
            "Wait(1500);\n}\n",
            "У неподключённого порта нет режима. Для сторонних I2C устройств настрой адрес, регистр и формат "
            "данных в настройках датчика.");
        add("SetSensorMode", "I2C и NXT", "Выбрать режим датчика", "SetSensorMode(port, mode)",
            "SetSensorMode(S1, \"reflected\");", "Выбирает один из режимов настроенного типа датчика.",
            "port — S1–S4 или имя из настроек портов.\nmode — строковый идентификатор режима данного типа.",
            "Ничего (void).",
            "int main()\n{\n    SetSensorMode(S1, \"reflected\");\n    ScreenTextLine(0, \"%.1f\", "
            "GetSensorValue(S1));\n    Wait(1500);\n}\n",
            "У неподключённого порта нет режима. Идентификаторы доступны в настройках датчика. "
            "В модели у компаса есть heading, у отдельного ИК-сикера — dc/ac. Эти два типа на настоящем "
            "кирпиче пока не поддерживаются. Режим seeker ИК-датчика EV3 относится к другому устройству.");
        add("GetSensorMode", "I2C и NXT", "Текущий режим датчика", "GetSensorMode(port)", "GetSensorMode(S1)",
            "Возвращает строковый идентификатор текущего режима.", "port — S1–S4 или имя из настроек портов.",
            "std::string.", "int main()\n{\n    ScreenTextLine(0, GetSensorMode(S1));\n    Wait(1500);\n}\n",
            "У неподключённого порта нет режима. Для сторонних I2C устройств настрой адрес, регистр и формат "
            "данных в настройках датчика.");
        add("GetTouchBumps", "Касание", "Счётчик касаний", "GetTouchBumps(port)", "GetTouchBumps(S4)",
            "Считает завершённые циклы нажатия и отпускания датчика касания.",
            "port — S1–S4 с датчиком касания.", "int — количество завершённых циклов.",
            "int main()\n{\n    ResetTouchBumps(S4);\n    while (GetTouchBumps(S4) < 3) Wait(10);\n    "
            "ScreenTextLine(0, \"Three touches\");\n    Wait(1500);\n}\n",
            "Это программный счётчик, а не отдельный электрический канал датчика. Очень короткие импульсы "
            "могут быть пропущены частотой опроса.");
        add("ResetTouchBumps", "Касание", "Сбросить счётчик касаний", "ResetTouchBumps(port)",
            "ResetTouchBumps(S4);", "Обнуляет накопленный счётчик завершённых касаний.",
            "port — S1–S4 с датчиком касания.", "Ничего (void).",
            "int main()\n{\n    ResetTouchBumps(S4);\n    ScreenTextLine(0, \"%d\", GetTouchBumps(S4));\n    "
            "Wait(1500);\n}\n",
            "Сброс не меняет физическое состояние кнопки датчика.");
        add("GetIRRemoteAdvanced", "Инфракрасный датчик", "Расширенный ИК-пульт",
            "GetIRRemoteAdvanced(port, channel = 1)", "GetIRRemoteAdvanced(S4, 1)",
            "Читает сырое значение расширенного режима инфракрасного пульта.",
            "port — S1–S4 с ИК-датчиком; channel — только 1 для аппаратного режима IR-REM-A.",
            "std::vector<int> — сырые значения режима.",
            "int main()\n{\n    auto values = GetIRRemoteAdvanced(S4);\n    for (int channel = 0; channel < "
            "static_cast<int>(values.size()) && channel < 12; ++channel)\n        ScreenTextLine(channel, "
            "\"Ch %d: %d\", channel, values[channel]);\n    Wait(1500);\n}",
            "IR-REM-A возвращает сырое 16-битное значение. Для обычного кода кнопок нужного канала используй "
            "GetIRRemote.");
        add("ScreenQuestion", "Экран", "Вопрос с выбором",
            "ScreenQuestion(question, left = \"Нет\", right = \"Да\")", "ScreenQuestion(\"Продолжить?\")",
            "Показывает вопрос с двумя вариантами ответа на экране кирпича и ждёт выбора кнопками.",
            "question — текст вопроса.\nleft, right — подписи вариантов. Left/Right выбирают, Enter "
            "подтверждает, Back отменяет.",
            "bool — true для правого варианта, false для левого или отмены.",
            "int main()\n{\n    bool proceed = ScreenQuestion(\"Продолжить?\", \"Нет\", \"Да\");\n    "
            "SetLED(proceed ? Green : Red);\n}\n",
            "Вызов блокирует только текущую задачу и реагирует на запрос её остановки. Текст рисуется теми "
            "же растровыми шрифтами, что и остальные команды экрана.");
        add("task", "Параллельные задачи", "Объявить задачу", "task Monitor()",
            "task Monitor()\n{\n    while (true)\n    {\n        Wait(20);\n    }\n}\n",
            "Объявляет параллельную задачу с собственным именем. Объявление размещают вне main; "
            "сама задача начинает работу после startTask(Monitor).",
            "Monitor — имя задачи: латинские буквы, цифры и знак подчёркивания; имя не начинается с цифры. "
            "Задача не принимает аргументов и не возвращает значение.", "Ничего (void).",
            "task Monitor()\n{\n    while (true)\n    {\n        ScreenTextLine(0, \"%d\", GetTouch(S4));\n        Wait(20);\n    }\n}\n\n"
            "int main()\n{\n    startTask(Monitor);\n    Wait(1000);\n    stopTask(Monitor);\n}\n",
            "При сборке среда добавляет проверки остановки в обычные циклы задач и вызываемых функций. "
            "Для обмена значениями между задачами используй SharedValue; составные операции защищай мьютексом.");
        add("startTask", "Параллельные задачи", "Запустить задачу по имени", "startTask(Monitor)",
            "startTask(Monitor);", "Запускает ранее объявленную задачу параллельно с текущей.",
            "Monitor — имя задачи, объявленной как task Monitor().", "Task — дескриптор запущенной задачи; "
            "для обычного запуска сохранять его не требуется.",
            "task Monitor()\n{\n    while (true)\n    {\n        SetLED(Green);\n        Wait(100);\n    }\n}\n\n"
            "int main()\n{\n    startTask(Monitor);\n    Wait(1000);\n    stopTask(Monitor);\n}\n",
            "Повторный запуск уже работающей задачи ничего не меняет. Завершившуюся или остановленную "
            "задачу можно запустить снова. Обычная main продолжает выполнение сразу после запуска.");
        add("stopTask", "Параллельные задачи", "Остановить задачу по имени", "stopTask(Monitor)",
            "stopTask(Monitor);", "Запрашивает остановку именованной задачи и ждёт её завершения.",
            "Monitor — имя ранее объявленной задачи.", "Ничего (void).",
            "task Monitor()\n{\n    while (true) Wait(20);\n}\n\nint main()\n{\n    startTask(Monitor);\n"
            "    Wait(1000);\n    stopTask(Monitor);\n}\n",
            "Остановка выполняется при очередной проверке отмены, вызове API или Wait. "
            "Произвольная блокирующая функция сторонней библиотеки может задержать остановку. "
            "Для полной остановки робота отдельно вызови StopAllMotors и StopSound.");
        add("waitTask", "Параллельные задачи", "Дождаться задачи по имени", "waitTask(Monitor)",
            "waitTask(Monitor);", "Приостанавливает текущую задачу до завершения именованной задачи.",
            "Monitor — имя ранее объявленной задачи.", "Ничего (void).",
            "task Monitor()\n{\n    PlayTone(440, 200);\n    Wait(250);\n}\n\nint main()\n{\n"
            "    startTask(Monitor);\n    waitTask(Monitor);\n}\n",
            "Если задача содержит бесконечный цикл, сначала обеспечь условие выхода или останови её. "
            "Ожидание одной задачи не приостанавливает остальные.");
        add("taskRunning", "Параллельные задачи", "Проверить задачу по имени", "taskRunning(Monitor)",
            "taskRunning(Monitor)", "Проверяет, продолжает ли выполняться именованная задача.",
            "Monitor — имя ранее объявленной задачи.", "bool — true, пока задача выполняется.",
            "task Monitor()\n{\n    Wait(100);\n}\n\nint main()\n{\n    startTask(Monitor);\n"
            "    while (taskRunning(Monitor)) Wait(10);\n}\n",
            "Проверка не ждёт завершения. Если другие действия во время ожидания не нужны, используй waitTask.");
        for (auto &command : list) {
            if (command.category == QStringLiteral("Математика")) {
                if (QStringList{"DegreesToRadians", "RadiansToDegrees", "SinDegrees", "CosDegrees", "Sign"}
                        .contains(command.id))
                    command.notes = QStringLiteral("Функция доступна из библиотеки RoboMost. В блоках "
                        "Scratch sin/cos/tan используют градусы; стандартные функции std::sin/cos/tan — радианы.");
                else if (command.id != QStringLiteral("std::mt19937") &&
                         !QStringList{"std::sin", "std::cos", "std::tan", "std::asin", "std::acos", "std::atan", "std::atan2"}
                              .contains(command.id))
                    command.notes = QStringLiteral("Добавь #include <cmath> в начало файла. Проверь "
                                                   "допустимую область определения функции.");
            }
            if (QStringList{"PlayTone", "PlayImmediateTone", "QueueTone"}.contains(command.id))
                command.parameters = QStringLiteral(
                    "frequency — 0 (тишина) либо 250–10000 Гц.\nmilliseconds — 0–60000 мс; 0 останавливает "
                    "тон.\nvolume — 0–100 %, −1 использует сохранённую громкость (по умолчанию 50 %).");
            if (QStringList{"ScreenBigTextLine", "ScreenCenteredBigTextLine"}.contains(command.id))
                command.notes += QStringLiteral(" Крупный шрифт: строки 0–7.");
            else if (QStringList{"ScreenTextLine", "ScreenCenteredTextLine", "ScreenInverseTextLine",
                                 "ClearScreenLine"}
                         .contains(command.id))
                command.notes += QStringLiteral(
                    " Полностью видимые строки: Normal 0–11, Small 0–13, Large 0–7, Tiny 0–15.");
            if (QStringList{"EraseRect", "EraseEllipse", "EraseCircle"}.contains(command.id))
                command.description =
                    QStringLiteral("Очищает белым всю внутреннюю область фигуры, включая её границу.");
            if (QStringList{"InvertRect", "InvertEllipse", "InvertCircle"}.contains(command.id))
                command.description = QStringLiteral("Инвертирует все пиксели внутри фигуры, включая её "
                                                     "границу: чёрные становятся белыми и наоборот.");
        }
        // Keep the sign function next to absolute value in the teaching sequence.
        for (int index = 0; index < list.size(); ++index) {
            if (list[index].id != QStringLiteral("Sign"))
                continue;
            const auto sign = list.takeAt(index);
            for (int next = 0; next < list.size(); ++next)
                if (list[next].id == QStringLiteral("std::fabs")) {
                    list.insert(next + 1, sign);
                    break;
                }
            break;
        }
        return list;
    }();
    return commands;
}

CommandInfo CommandCatalog::find(const QString &id) {
    for (const auto &command : all())
        if (command.id == id)
            return command;
    return {};
}

bool CommandCatalog::isVisible(const QString &id) {
    // Keep advanced and legacy calls available to completion, help and saved programs.
    // This single policy is shared by the command panel and exported block metadata.
    static const QSet<QString> hidden = {
        QStringLiteral("SetMotorSync"), QStringLiteral("SetMotorSyncTime"),
        QStringLiteral("SetMotorSyncEncoder"), QStringLiteral("GetGyroAngleAndRate"),
        QStringLiteral("SetColorCalibration"), QStringLiteral("ResetColorCalibration"),
        QStringLiteral("GetColorHSV"), QStringLiteral("StartTask"), QStringLiteral("StopTask"),
        QStringLiteral("WaitTask"), QStringLiteral("TaskRunning"), QStringLiteral("TaskShouldStop"),
        QStringLiteral("Watch")};
    return !hidden.contains(id) && find(id).isValid();
}

const QList<CommandInfo> &CommandCatalog::visible() {
    static const QList<CommandInfo> commands = [] {
        QList<CommandInfo> result;
        for (const auto &command : all())
            if (isVisible(command.id))
                result.append(command);
        return result;
    }();
    return commands;
}

QString CommandCatalog::highlightedCode(const QString &source) {
    return highlightedCode(source, isLightTheme());
}

QString CommandCatalog::highlightedCode(const QString &source, bool lightTheme) {
    // Tokenize before escaping. Applying regular expressions to HTML would color
    // entities and can turn a student string into actual document markup.
    static const QSet<QString> keywords = {"alignas",      "alignof",
                                           "asm",          "auto",
                                           "break",        "case",
                                           "catch",        "class",
                                           "const",        "constexpr",
                                           "const_cast",   "continue",
                                           "decltype",     "default",
                                           "delete",       "do",
                                           "dynamic_cast", "else",
                                           "enum",         "explicit",
                                           "export",       "extern",
                                           "false",        "for",
                                           "friend",       "if",
                                           "inline",       "mutable",
                                           "namespace",    "new",
                                           "noexcept",     "nullptr",
                                           "operator",     "private",
                                           "protected",    "public",
                                           "register",     "reinterpret_cast",
                                           "return",       "sizeof",
                                           "static",       "static_assert",
                                           "static_cast",  "struct",
                                           "switch",       "template",
                                           "this",         "thread_local",
                                           "throw",        "true",
                                           "try",          "typedef",
                                           "typeid",       "typename",
                                           "union",        "using",
                                           "virtual",      "volatile",
                                           "while",        "task",          "override",
                                           "final"};
    static const QSet<QString> types = {"bool",        "char",
                                        "char16_t",    "char32_t",
                                        "double",      "float",
                                        "int",         "long",
                                        "short",       "signed",
                                        "unsigned",    "void",
                                        "wchar_t",     "Task",
                                        "RGB",         "RawReflection",
                                        "HSV",         "GyroReading",
                                        "IRBeacon",    "SharedValue",
                                        "MotorPort",   "SensorPort",
                                        "BrickButton", "LEDColor",
                                        "ColorID",     "ColorSensorMode",
                                        "ScreenFont",  "ScreenIcon",
                                        "ScreenSize",  "ScreenImage",
                                        "string",      "int64_t",
                                        "size_t",      "vector",
                                        "array"};
    static const QSet<QString> constants = {
        "A",          "B",        "C",           "D",          "S1",       "S2",
        "S3",         "S4",       "Up",          "Enter",      "Down",     "Right",
        "Left",       "Back",     "Off",         "Green",      "Red",      "Orange",
        "GreenFlash", "RedFlash", "OrangeFlash", "GreenPulse", "RedPulse", "OrangePulse",
        "NoColor",    "Black",    "Blue",        "GreenColor", "Yellow",   "RedColor",
        "White",      "Brown",    "Reflected",   "Ambient",    "Color",    "ReflectedRaw",
        "RGBRaw",     "Normal",   "Small",       "Large",      "Tiny"};
    static const QRegularExpression number(QStringLiteral(
        "^(?:0[xX][0-9a-fA-F]+|0[bB][01]+|(?:\\d+(?:\\.\\d*)?|\\.\\d+)(?:[eE][+-]?\\d+)?)[uUlLfF]*"));
    QMap<QString, QColor> commands;
    const bool colouredCommands = QSettings().value("commands/coloured", true).toBool();
    for (const auto &command : all())
        commands.insert(functionName(command), colouredCommands ? displayColor(command.color, lightTheme) : QColor());
    QString result;
    auto append = [&](int start, int length, const QColor &color = QColor()) {
        QString token = source.mid(start, length).toHtmlEscaped();
        if (color.isValid())
            result += QStringLiteral("<span style=\"color:%1\">%2</span>").arg(color.name(), token);
        else
            result += token;
    };
    int i = 0;
    while (i < source.size()) {
        const int start = i;
        if (source.mid(i, 2) == QStringLiteral("//")) {
            const int end = static_cast<int>(source.indexOf(QLatin1Char('\n'), i));
            i = end < 0 ? static_cast<int>(source.size()) : end;
            append(start, i - start, syntaxColor("#67778e", "#59675f", lightTheme));
        } else if (source.mid(i, 2) == QStringLiteral("/*")) {
            const int end = static_cast<int>(source.indexOf(QStringLiteral("*/"), i + 2));
            i = end < 0 ? static_cast<int>(source.size()) : end + 2;
            append(start, i - start, syntaxColor("#67778e", "#59675f", lightTheme));
        } else if (source.mid(i, 2) == QStringLiteral("R\"")) {
            // Raw string delimiters are at most sixteen characters in C++.
            const int open = static_cast<int>(source.indexOf(QLatin1Char('('), i + 2));
            if (open >= 0 && open - i <= 18) {
                const QString endToken =
                    QLatin1Char(')') + source.mid(i + 2, open - i - 2) + QLatin1Char('"');
                const int end = static_cast<int>(source.indexOf(endToken, open + 1));
                i = end < 0 ? static_cast<int>(source.size()) : end + endToken.size();
            } else
                i += 2;
            append(start, i - start, syntaxColor("#c3e88d", "#456b1f", lightTheme));
        } else if (source[i] == QLatin1Char('"') || source[i] == QLatin1Char('\'')) {
            const QChar quote = source[i++];
            while (i < source.size()) {
                if (source[i] == QLatin1Char('\\')) {
                    i = qMin(i + 2, static_cast<int>(source.size()));
                    continue;
                }
                if (source[i++] == quote)
                    break;
            }
            append(start, i - start, syntaxColor("#c3e88d", "#456b1f", lightTheme));
        } else if (source[i] == QLatin1Char('#') &&
                   (i == 0 || source.left(i).section(QLatin1Char('\n'), -1).trimmed().isEmpty())) {
            ++i;
            while (i < source.size() && (source[i].isSpace() || source[i].isLetter()) &&
                   source[i] != QLatin1Char('\n'))
                ++i;
            append(start, i - start, syntaxColor("#89ddff", "#225e85", lightTheme));
        } else if (source[i].isDigit() ||
                   (source[i] == QLatin1Char('.') && i + 1 < source.size() && source[i + 1].isDigit())) {
            const auto match = number.match(source.mid(i));
            i += match.hasMatch() ? match.capturedLength() : 1;
            append(start, i - start, syntaxColor("#f78c6c", "#a6411d", lightTheme));
        } else if (source[i].isLetter() || source[i] == QLatin1Char('_')) {
            ++i;
            while (i < source.size() && (source[i].isLetterOrNumber() || source[i] == QLatin1Char('_')))
                ++i;
            const QString word = source.mid(start, i - start);
            QColor color;
            if (types.contains(word))
                color = syntaxColor("#80d4c6", "#006e65", lightTheme);
            else if (keywords.contains(word))
                color = syntaxColor("#c792ea", "#8250a8", lightTheme);
            else if (constants.contains(word))
                color = syntaxColor("#f0ce80", "#875e0e", lightTheme);
            else if (commands.contains(word))
                color = commands.value(word);
            else if (start >= 2 && source.mid(start - 2, 2) == QStringLiteral("::") &&
                     commands.contains(QStringLiteral("std::") + word))
                color = commands.value(QStringLiteral("std::") + word);
            else {
                int next = i;
                while (next < source.size() && source[next].isSpace())
                    ++next;
                if (colouredCommands && next < source.size() && source[next] == QLatin1Char('('))
                    color = syntaxColor("#a5bff1", "#3562a8", lightTheme);
            }
            append(start, i - start, color);
        } else {
            ++i;
            append(start, 1);
        }
    }
    return result;
}

QString CommandCatalog::helpHtml(const CommandInfo &command) {
    return helpHtml(command, isLightTheme());
}

QString CommandCatalog::helpHtml(const CommandInfo &command, bool lightTheme) {
    if (!command.isValid())
        return {};
    const QString background = lightTheme ? QStringLiteral("#d8ddd4") : QStringLiteral("#14202e");
    const QString foreground = lightTheme ? QStringLiteral("#20312d") : QStringLiteral("#dce6f2");
    const QString heading = lightTheme ? QStringLiteral("#174b42") : QStringLiteral("#bad0e6");
    const QString muted = lightTheme ? QStringLiteral("#65756f") : QStringLiteral("#93a9c1");
    const QString codeBackground = lightTheme ? QStringLiteral("#e5e8df") : QStringLiteral("#0d1620");
    const QString border = lightTheme ? QStringLiteral("#c5d0c1") : QStringLiteral("#344960");
    const QString noteBackground = lightTheme ? QStringLiteral("#e5e8df") : QStringLiteral("#1b2b3e");
    const QString accent = QSettings().value("commands/coloured", true).toBool()
                               ? displayColor(command.color, lightTheme).name() : foreground;
    const QString style =
        QStringLiteral("body{background:%1;color:%2;font-family:'Segoe UI',sans-serif;"
                       "font-size:11pt;margin:22px;}"
                       "h1{font-size:20pt;margin:0 0 5px;color:%3;}"
                       "h2{font-size:12pt;color:%4;margin:20px 0 7px;}"
                       ".category{color:%5;margin-bottom:18px;}"
                       "code,pre{font-family:Consolas,monospace;}"
                       "pre{background:%6;color:%2;border:1px solid %7;"
                       "padding:13px;white-space:pre-wrap;}"
                       ".note{border-left:3px solid %3;background:%8;padding:12px;}"
                       ".signature{font-size:12pt;}")
            .arg(background, foreground, accent, heading, muted, codeBackground, border, noteBackground);
    return QStringLiteral(
               "<!doctype html><html lang='ru'><head><meta charset='utf-8'><style>%1</style></head><body>"
               "<h1>%2</h1><div class='category'>%3</div><pre class='signature'>%4</pre>"
               "<p>%5</p><h2>Параметры</h2><p>%6</p><h2>Результат</h2><p>%7</p>"
               "<h2>Пример</h2><pre>%8</pre><h2>Как использовать</h2><div class='note'>%9</div>"
               "</body></html>")
        .arg(style, html(command.title),
             html(command.subtype.isEmpty() ? command.category
                                            : command.category + QStringLiteral(" · ") + command.subtype),
             highlightedCode(command.signature, lightTheme), html(command.description),
             html(command.parameters), html(command.returns), highlightedCode(command.example, lightTheme),
             html(command.notes));
}

QStringList CommandCatalog::completionWords() {
    QSet<QString> names;
    for (const auto &command : all())
        if (command.category != QStringLiteral("Отладка 2D"))
            names.insert(functionName(command));
    QStringList result = names.values();
    result.sort(Qt::CaseInsensitive);
    return result;
}

QIcon CommandCatalog::icon(const CommandInfo &command, int pixels) {
    return categoryIcon(command.subtype.isEmpty() ? command.category : command.subtype, pixels);
}

QIcon CommandCatalog::categoryIcon(const QString &path, int pixels) {
    const auto category = categoryKey(path);
    const QColor color = categoryColor(category);
    QPixmap pixmap(pixels, pixels);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(pixels / 24.0, pixels / 24.0);
    painter.setBrush(QColor(color.red(), color.green(), color.blue(), 35));
    painter.setPen(QPen(color, 1.6));
    painter.drawRoundedRect(QRectF(1.5, 1.5, 21, 21), 5, 5);
    painter.setBrush(Qt::NoBrush);
    if (category == QStringLiteral("Моторы")) {
        painter.drawEllipse(QPointF(12, 12), 5, 5);
        painter.drawLine(12, 4, 12, 7);
        painter.drawLine(12, 17, 12, 20);
        painter.drawLine(4, 12, 7, 12);
        painter.drawLine(17, 12, 20, 12);
    } else if (category=="Датчики") {
        painter.drawRoundedRect(QRectF(6,6,12,12),2,2);
        painter.drawEllipse(QPointF(12,12),2.3,2.3);
        for (const int p : {9,15}) {
            painter.drawLine(p,4,p,6); painter.drawLine(p,18,p,20);
            painter.drawLine(4,p,6,p); painter.drawLine(18,p,20,p);
        }
    } else if (category=="Движение") {
        QPainterPath route;
        route.moveTo(6,19); route.lineTo(6,12); route.quadTo(6,7,11,7); route.lineTo(19,7);
        route.moveTo(16,4); route.lineTo(19,7); route.lineTo(16,10);
        painter.drawPath(route);
    } else if (category=="Пульт") {
        painter.drawRoundedRect(QRectF(4,7,16,10),3,3);
        painter.drawLine(6,12,11,12); painter.drawLine(8.5,9.5,8.5,14.5);
        painter.drawEllipse(QPointF(15,11),1,1); painter.drawEllipse(QPointF(17.5,13),1,1);
    } else if (category=="Пневматика") {
        painter.drawRect(QRectF(4,8,11,8));
        painter.drawLine(10,8,10,16); painter.drawLine(10,12,20,12);
        painter.drawLine(17,9,20,12); painter.drawLine(17,15,20,12);
    } else if (category=="Камеры") {
        painter.drawRoundedRect(QRectF(5,7,14,11),2,2);
        painter.drawEllipse(QPointF(12,12.5),3,3);
        painter.drawLine(9,7,10,5); painter.drawLine(10,5,14,5);
    } else if (category == QStringLiteral("Bluetooth")) {
        QPainterPath p;
        p.moveTo(11, 4);
        p.lineTo(17, 9);
        p.lineTo(7, 17);
        p.moveTo(11, 4);
        p.lineTo(11, 20);
        p.lineTo(17, 15);
        p.lineTo(7, 7);
        painter.drawPath(p);
    } else if (category == QStringLiteral("Управление")) {
        QPainterPath branch;
        branch.moveTo(12, 4); branch.lineTo(17, 9); branch.lineTo(12, 14); branch.lineTo(7, 9); branch.closeSubpath();
        branch.moveTo(7, 9); branch.lineTo(4, 9); branch.lineTo(4, 19); branch.lineTo(9, 19);
        branch.moveTo(17, 9); branch.lineTo(20, 9); branch.lineTo(20, 19); branch.lineTo(15, 19);
        painter.drawPath(branch);
    } else if (category == QStringLiteral("Функции")) {
        QPainterPath function;
        function.moveTo(9, 5); function.cubicTo(5, 5, 8, 11, 4, 12); function.cubicTo(8, 13, 5, 19, 9, 19);
        function.moveTo(15, 5); function.cubicTo(19, 5, 16, 11, 20, 12); function.cubicTo(16, 13, 19, 19, 15, 19);
        painter.drawPath(function);
    } else if (category == QStringLiteral("Переменные")) {
        painter.drawLine(5, 8, 11, 16); painter.drawLine(11, 8, 5, 16);
        painter.drawLine(15, 10, 20, 10); painter.drawLine(15, 14, 20, 14);
    } else if (category == QStringLiteral("Контроллер")) {
        painter.drawRoundedRect(QRectF(5, 4, 14, 16), 2, 2);
        painter.drawRect(QRectF(8, 7, 8, 5));
        painter.drawLine(9, 15, 9, 18); painter.drawLine(QPointF(7.5, 16.5), QPointF(10.5, 16.5));
        painter.drawEllipse(QPointF(15.5, 16.5), 1, 1);
    } else if (category == QStringLiteral("Параллельные задачи")) {
        painter.drawLine(6, 7, 17, 7);
        painter.drawLine(6, 12, 17, 12);
        painter.drawLine(6, 17, 17, 17);
    } else if ((category == QStringLiteral("Вывод и экран") || category == QStringLiteral("Экран") ||
                category == QStringLiteral("Отладка 2D"))) {
        painter.drawRoundedRect(QRectF(5, 6, 14, 11), 1, 1);
        painter.drawLine(8, 20, 16, 20);
        painter.drawLine(12, 17, 12, 20);
    } else if (category == QStringLiteral("Время")) {
        painter.drawEllipse(QPointF(12, 12), 7, 7);
        painter.drawLine(12, 7, 12, 12);
        painter.drawLine(12, 12, 16, 14);
    } else if (category == QStringLiteral("Кнопки и свет")) {
        painter.drawEllipse(QPointF(12, 11), 4, 5);
        painter.drawLine(9, 18, 15, 18);
    } else if (category == QStringLiteral("Звук")) {
        QPainterPath speaker;
        speaker.moveTo(5, 10);
        speaker.lineTo(9, 10);
        speaker.lineTo(13, 6);
        speaker.lineTo(13, 18);
        speaker.lineTo(9, 14);
        speaker.lineTo(5, 14);
        speaker.closeSubpath();
        painter.drawPath(speaker);
        painter.drawArc(QRectF(10, 6, 10, 12), -60 * 16, 120 * 16);
    } else if (category == QStringLiteral("Питание")) {
        painter.drawRoundedRect(QRectF(5, 8, 13, 9), 1, 1);
        painter.drawLine(20, 11, 20, 14);
        painter.drawLine(9, 10, 9, 15);
        painter.drawLine(7, 12, 11, 12);
        painter.drawLine(14, 12, 16, 12);
    } else if (category == QStringLiteral("Файлы")) {
        QPainterPath page;
        page.moveTo(6, 4);
        page.lineTo(14, 4);
        page.lineTo(18, 8);
        page.lineTo(18, 20);
        page.lineTo(6, 20);
        page.closeSubpath();
        painter.drawPath(page);
        painter.drawLine(9, 12, 15, 12);
        painter.drawLine(9, 16, 15, 16);
    } else if (category == QStringLiteral("Математика")) {
        QPainterPath sum;
        sum.moveTo(18, 5);
        sum.lineTo(6, 5);
        sum.lineTo(12, 12);
        sum.lineTo(6, 19);
        sum.lineTo(18, 19);
        painter.drawPath(sum);
    } else {
        painter.drawRoundedRect(QRectF(5, 8, 14, 10), 2, 2);
        painter.drawEllipse(QPointF(9, 12), 1.5, 1.5);
        painter.drawEllipse(QPointF(15, 12), 1.5, 1.5);
        painter.drawLine(9, 5, 15, 5);
    }
    return QIcon(pixmap);
}

} // namespace studio
