#include "SensorCatalog.h"
#include "../app/VexIQ.h"
#include "../sim/ZMRobotData.h"

#include <QRegularExpression>
#include <QJsonArray>
#include <QSet>

namespace studio {

const QList<SensorTypeInfo> &SensorCatalog::all() {
    static const QList<SensorTypeInfo> types{
        {"none", "Не подключён", {}, {}, false},
        {"color",
         "Цвет (EV3)",
         {{"reflected", "Отражённый свет"},
          {"ambient", "Внешнее освещение"},
          {"color", "Номер цвета"},
          {"reflectedRaw", "Сырое отражение"},
          {"rgbRaw", "Сырые RGB"}},
         "Калибровка чёрного и белого используется для нормализации RGB и HSV.",
         false},
        {"ultrasonic",
         "Ультразвук (EV3)",
         {{"distanceCm", "Расстояние, см"},
          {"listen", "Прослушивание"},
          {"distanceInches", "Расстояние, дюймы"},
          {"singleCm", "Одно измерение, см"},
          {"singleInches", "Одно измерение, дюймы"}},
         "Расстояние определяется положением датчика и препятствий; предел измерения задаётся в сантиметрах.",
         false},
        {"gyro",
         "Гироскоп (EV3)",
         {{"angle", "Только угол"}, {"rate", "Только угловая скорость"}, {"angleAndRate", "Угол и скорость"}},
         "Ноль можно устанавливать при запуске; смещение задаётся в градусах.",
         false},
        {"touch",
         "Касание (EV3)",
         {{"touch", "Нажатие"}, {"bump", "Счётчик нажатий"}},
         "Полный цикл нажатия и отпускания учитывается с подавлением дребезга.",
         false},
        {"ir",
         "Инфракрасный (EV3)",
         {{"proximity", "Приближение"},
          {"seeker", "Поиск маяка"},
          {"remote", "Пульт"},
          {"remoteAdvanced", "Пульт — расширенный (канал 1)"}},
         "Канал маяка или пульта: от 1 до 4. Значения для модели можно задать явно.",
         false},
        {"energy",
         "Измеритель энергии (EV3)",
         {{"voltageIn", "Входное напряжение, В"},
          {"currentIn", "Входной ток, А"},
          {"voltageOut", "Выходное напряжение, В"},
          {"currentOut", "Выходной ток, А"},
          {"joule", "Энергия, Дж"},
          {"wattsIn", "Входная мощность, Вт"},
          {"wattsOut", "Выходная мощность, Вт"},
          {"all", "Все показания"}},
         "Для модели задай семь показаний: Uвх, Iвх, Uвых, Iвых, Дж, Pвх, Pвых. Реальный прибор читается "
         "отдельно.",
         true},
        {"i2c",
         "I²C — универсальный (EV3)",
         {{"normal", "Обычный режим"}, {"9v", "Питание 9 В"}},
         "Нужны адрес устройства, регистр, длина и формат ответа. В модели используются заданные значения "
         "ответа.",
         true},
        {"nxt_color",
         "Цвет (NXT)",
         {{"rgb", "RGB"},
          {"red", "Красный свет"},
          {"green", "Зелёный свет"},
          {"blue", "Синий свет"},
          {"ambient", "Внешнее освещение"}},
         "Выбери режим подсветки или чтения RGB. Проверка совместимости выполняется при обращении к "
         "устройству.",
         true},
        {"nxt_light",
         "Освещённость (NXT)",
         {{"reflected", "Отражённый свет"}, {"ambient", "Внешнее освещение"}},
         "Можно задать уровни чёрного и белого для нормализации показаний.",
         false},
        {"nxt_sound",
         "Звук (NXT)",
         {{"dB", "Уровень звука, dB"}, {"dBA", "Уровень звука, dBA"}},
         "В модели используется заданный уровень звука в процентах.",
         true},
        {"nxt_touch", "Касание (NXT)", {{"touch", "Нажатие"}},
         "Показание равно 1 при нажатии и 0 после отпускания.", false},
        {"nxt_ultrasonic",
         "Ультразвук (NXT)",
         {{"distanceCm", "Расстояние, см"}, {"distanceInches", "Расстояние, дюймы"}},
         "Используется расстояние до препятствия перед датчиком.",
         false},
        {"nxt_servo", "Сервоконтроллер NXTServo (8 каналов)", {{"positions", "Позиции, мкс"}}, "I²C-контроллер Mindsensors NXTServo; виртуальная модель регистров восьми каналов без механики нагрузки.", true},
        {"nxt_i2c",
         "I²C — пользовательский (NXT)",
         {{"normal", "Обычный режим"}, {"9v", "Питание 9 В"}},
         "Настрой адрес, регистр и формат обмена по описанию подключённого устройства.",
         true},
        {"irseeker",
         "ИК-сикер",
         {{"dc", "Постоянный сигнал (DC)"}, {"ac", "Модулированный сигнал (AC)"}},
         "Модель возвращает направление 0–9 и силу сигнала пяти приёмников. "
         "Аппаратный драйвер для реального EV3 пока не реализован.",
         true,
         false},
        {"compass",
         "Компас HiTechnic",
         {{"heading", "Направление, °"}},
         "Курс 0–359° с компаса HiTechnic на EV3. В модели показание следует направлению робота; его можно задать вручную.",
         true}};
    return types;
}

QList<SensorTypeInfo> SensorCatalog::forRobot(const QJsonObject &robot) {
    if (robot.value("platform").toString() == "zmrobo") {
        return {
            {"none", "Не подключён", {}, {}, false},
            {"light", "Датчик света", {{"reflected", "Отражённый свет"}},
             "Высота и подсветка влияют на показание. Модуль ZMROBO — 10 мм.", false},
            {"color", "Датчик цвета", {{"color", "Цвет"}, {"rgb", "RGB"}},
             "Цвет определяется поверхностью под датчиком или перед ним.", false},
            {"line", "Модуль линии", {{"line", "Семь фотодатчиков"}},
             "Расстояния между центральными датчиками 3–5: 3 см; 2–6: 5 см; 1–7: 10 см.", false},
            {"led", "Светодиод", {{"lamp", "Цвет подсветки"}}, {}, false},
            {"touch", "Датчик касания", {{"touch", "Нажатие"}}, {}, false},
            {"sonar", "Ультразвуковой датчик", {{"distanceCm", "Расстояние, см"}}, {}, false},
            {"laser", "Лазерный датчик", {{"distanceMm", "Расстояние, мм"}}, {}, false},
            {"ir", "ИК-датчик расстояния", {{"distanceCm", "Расстояние, см"}}, {}, false},
            {"eye", "Умный глаз", {{"code", "Код и расстояние"}}, {}, false},
            {"gyro", "Гироскоп", {{"angle", "Угол"}},
             "API ZMROBO возвращает угол в десятых долях градуса.", false},
            {"sound", "Звуковой модуль", {{"level", "Громкость"}}, {}, false},
            {"nfc", "NFC-модуль", {{"tag", "Метка"}}, {}, false},
            {"rf", "Радиомодуль", {{"value", "Данные"}}, {}, false},
            {"iot", "IoT-модуль", {{"value", "Данные"}}, {}, false},
            {"ai_camera", "ИИ-камера", {{"road", "Дорога"}, {"face", "Лицо"}, {"apriltag", "AprilTag"},
                                    {"qrcode", "QR-код"}, {"detector", "Объекты"}, {"color", "Цвет"},
                                    {"gesture", "Жест"}, {"human", "Человек"}, {"classifier", "Классификация"},
                                    {"image", "Изображение"}}, {}, false}
        };
    }
    if (robot.value("controller").toString() == "SPIKE") {
        return {{"none", "Не подключён", {}, {}, false},
                {"color", "Датчик цвета (SPIKE)", {{"reflection", "Отражение, %"}, {"color", "Номер цвета"}, {"rgbi", "RGBI"}}, "SPIKE Python: color_sensor.reflection, color_sensor.color, color_sensor.rgbi.", false},
                {"ultrasonic", "Датчик расстояния (SPIKE)", {{"distanceMm", "Расстояние, мм"}}, "SPIKE Python: distance_sensor.distance. Вне диапазона возвращает −1.", false},
                {"touch", "Датчик силы (SPIKE)", {{"force", "Усилие, 0–100"}, {"pressed", "Нажатие"}}, "SPIKE Python: force_sensor.force и force_sensor.pressed.", false}};
    }
    if (robot.value("platform")=="vex") {
        return {{"none","Не подключён",{}, {},false},
                {"color","Датчик цвета",{{"reflected","Отражение, %"},{"color","Цвет"}},{},false},
                {"ultrasonic","Датчик расстояния",{{"distanceMm","Расстояние, мм"}},{},false},
                {"touch","Датчик касания",{{"touch","Нажатие"}},{},false},
                {"gyro","Гироскоп",{{"angle","Угол"},{"rate","Угловая скорость"}},{},false},
                {"vex_vision","Камера",{{"objects","Объекты"}},{},false},
                {"vex_pneumatic","Пневматический клапан",{{"cylinders","Цилиндры"}},{},false}};
    }
    if (robot.value("controller").toString() == "NXT") {
        QList<SensorTypeInfo> result;
        for (const auto &entry : all())
            if (entry.id == "none" || entry.id.startsWith("nxt_") || entry.id == "compass" || entry.id == "irseeker")
                result << entry;
        return result;
    }
    return all();
}

SensorTypeInfo SensorCatalog::find(const QString &type, const QString &platform) {
    if (platform == "zmrobo") {
        for (const auto &entry : forRobot(QJsonObject{{"platform", platform}}))
            if (entry.id == type)
                return entry;
    }
    return find(type);
}

SensorTypeInfo SensorCatalog::find(const QString &type, const QJsonObject &robot) {
    const auto id=robot.value("platform").toString()=="zmrobo"?type:normaliseType(type);
    for (auto entry : forRobot(robot)) {
        if (entry.id != id) continue;
        if (robot.value("platform") == "vex" && robot.contains("vexDevice"))
            entry.title = VexIQ::hardware(VexIQ::sensorDevice(robot)).value("title").toString(entry.title);
        return entry;
    }
    return find(type,robot.value("platform").toString());
}

QString SensorCatalog::normaliseMode(const QString &type,const QJsonValue &mode,const QJsonObject &robot) {
    if(robot.value("controller").toString()!="SPIKE" && robot.value("platform")!="zmrobo" && robot.value("platform")!="vex")
        return normaliseMode(type,mode);
    const auto entry=find(type,robot);if(entry.modes.isEmpty())return {};
    if(mode.isDouble()){const int n=mode.toInt(-1);if(n>=0&&n<entry.modes.size())return entry.modes[n].id;}
    auto value=mode.toString();
    if(robot.value("controller").toString()=="SPIKE"){
        if(value=="reflected")value="reflection";else if(value=="rgbRaw"||value=="rgb")value="rgbi";
        else if(value=="distanceCm"||value=="distance"||value=="cm"||value=="distCm")value="distanceMm";
        else if(value=="touch")value="pressed";
    }
    for(const auto &item:entry.modes)if(item.id==value)return value;
    return entry.modes.first().id;
}

QString SensorCatalog::normaliseType(const QString &type) {
    if (type == "sonar")
        return "ultrasonic";
    if (type == "light")
        return "nxt_light";
    if (type == "sound")
        return "nxt_sound";
    if (type == "nxt_sonar")
        return "nxt_ultrasonic";
    if (type == "seeker" || type == "ir_seeker" || type == "nxt_irseeker")
        return "irseeker";
    if (type == "nxt_compass")
        return "compass";
    if (type.isEmpty())
        return "none";
    return type;
}

QJsonObject SensorCatalog::applyInitialModes(QJsonObject robot, const QJsonObject &modes) {
    if (modes.isEmpty()) return robot;
    QJsonArray sensors;
    for (const auto &item : robot.value("sensors").toArray()) {
        auto sensor = item.toObject();
        const auto mode = modes.value(QString::number(sensor.value("port").toInt())).toString();
        const auto type = sensor.value("type").toString();
        if (!mode.isEmpty() && normaliseMode(type, mode, robot) == mode) sensor["mode"] = mode;
        sensors.append(sensor);
    }
    robot["sensors"] = sensors;
    return robot;
}

SensorTypeInfo SensorCatalog::find(const QString &type) {
    const auto id = normaliseType(type);
    for (const auto &entry : all())
        if (entry.id == id)
            return entry;
    return {id, id, {}, "Пользовательский тип: параметры сохраняются без изменений.", true, false};
}

QString SensorCatalog::imagePath(const QString &type, const QString &direction) {
    const auto id = normaliseType(type);
    if (id == "nxt_color" || id == "nxt_light" || id == "nxt_sound" || id == "nxt_touch" || id == "nxt_ultrasonic")
        return ":/images/nxt_sensor_" + id.mid(4) + ".png";
    if (id == "color")
        return direction == "forward" ? ":/images/sensor_color_forward.png"
                                      : ":/images/sensor_color_down.png";
    if (id == "ultrasonic")
        return ":/images/sensor_ultrasonic.png";
    if (id == "gyro" || id == "touch" || id == "ir" || id == "irseeker" || id == "compass")
        return ":/images/sensor_" + id + ".png";
    return {};
}

QString SensorCatalog::normaliseMode(const QString &type, const QJsonValue &mode) {
    const auto entry = find(type);
    if (entry.modes.isEmpty())
        return {};
    if (mode.isDouble()) {
        const int n = mode.toInt(-1);
        if (n >= 0 && n < entry.modes.size())
            return entry.modes[n].id;
    }
    auto value = mode.toString();
    // Preserve the public mode spelling used by 0.2 fields and older saved projects.
    if (entry.id == "ultrasonic" || entry.id == "nxt_ultrasonic") {
        if (value == "cm" || value == "distance" || value == "distCm")
            value = "distanceCm";
        if (value == "inch" || value == "inches")
            value = "distanceInches";
    }
    if (entry.id == "gyro" && (value == "combined" || value == "angleRate"))
        value = "angleAndRate";
    for (const auto &item : entry.modes)
        if (item.id == value)
            return value;
    return entry.modes.first().id;
}

bool SensorCatalog::isIdentifier(const QString &name) {
    static const QRegularExpression identifier("^[A-Za-z][A-Za-z0-9_]*$");
    // Leading underscores are reserved in many C++ scopes; generated aliases are global.
    return identifier.match(name).hasMatch() && !name.contains("__");
}

QString SensorCatalog::aliasError(const QStringList &names) {
    static const QSet<QString> reserved{"EV3_STUDIO_PORT_DECLARATIONS", "RoboMost", "RoboMostProgram", "alignas",
                                        "alignof",
                                        "and",
                                        "and_eq",
                                        "asm",
                                        "atomic_cancel",
                                        "atomic_commit",
                                        "atomic_noexcept",
                                        "auto",
                                        "bitand",
                                        "bitor",
                                        "bool",
                                        "break",
                                        "case",
                                        "catch",
                                        "char",
                                        "char16_t",
                                        "char32_t",
                                        "class",
                                        "compl",
                                        "concept",
                                        "const",
                                        "constexpr",
                                        "const_cast",
                                        "continue",
                                        "co_await",
                                        "co_return",
                                        "co_yield",
                                        "decltype",
                                        "default",
                                        "delete",
                                        "do",
                                        "double",
                                        "dynamic_cast",
                                        "else",
                                        "enum",
                                        "explicit",
                                        "export",
                                        "extern",
                                        "false",
                                        "float",
                                        "for",
                                        "friend",
                                        "goto",
                                        "if",
                                        "inline",
                                        "int",
                                        "long",
                                        "mutable",
                                        "namespace",
                                        "new",
                                        "noexcept",
                                        "not",
                                        "not_eq",
                                        "nullptr",
                                        "operator",
                                        "or",
                                        "or_eq",
                                        "private",
                                        "protected",
                                        "public",
                                        "register",
                                        "reinterpret_cast",
                                        "requires",
                                        "return",
                                        "short",
                                        "signed",
                                        "sizeof",
                                        "static",
                                        "static_assert",
                                        "static_cast",
                                        "struct",
                                        "switch",
                                        "template",
                                        "this",
                                        "thread_local",
                                        "throw",
                                        "true",
                                        "try",
                                        "typedef",
                                        "typeid",
                                        "typename",
                                        "union",
                                        "unsigned",
                                        "using",
                                        "virtual",
                                        "void",
                                        "volatile",
                                        "wchar_t",
                                        "while",
                                        "xor",
                                        "xor_eq",
                                        "main",
                                        "std",
                                        "ev3studio",
                                        "NULL",
                                        "EOF",
                                        "NAN",
                                        "INFINITY",
                                        "A",
                                        "B",
                                        "C",
                                        "D",
                                        "S1",
                                        "S2",
                                        "S3",
                                        "S4",
                                        "Up",
                                        "Enter",
                                        "Down",
                                        "Right",
                                        "Left",
                                        "Back",
                                        "Off",
                                        "Green",
                                        "Red",
                                        "Orange",
                                        "GreenFlash",
                                        "RedFlash",
                                        "OrangeFlash",
                                        "GreenPulse",
                                        "RedPulse",
                                        "OrangePulse",
                                        "Black",
                                        "Blue",
                                        "White",
                                        "Brown",
                                        "Yellow",
                                        "NoColor",
                                        "GreenColor",
                                        "RedColor",
                                        "MotorPort",
                                        "SensorPort",
                                        "BrickButton",
                                        "LEDColor",
                                        "ColorID",
                                        "RGB",
                                        "RawReflection",
                                        "HSV",
                                        "GyroReading",
                                        "IRBeacon",
                                        "ColorSensorMode",
                                        "BeginScreenUpdate",
                                        "ClearButtonEvents",
                                        "ClearPixel",
                                        "ClearScreen",
                                        "ClearScreenLine",
                                        "ClearSounds",
                                        "CosDegrees",
                                        "DegreesToRadians",
                                        "DrawCircle",
                                        "DrawEllipse",
                                        "DrawIcon",
                                        "DrawImage",
                                        "DrawLine",
                                        "DrawRect",
                                        "EndScreenUpdate",
                                        "EraseCircle",
                                        "EraseEllipse",
                                        "EraseLine",
                                        "EraseRect",
                                        "FileDataPath",
                                        "FileExists",
                                        "FillCircle",
                                        "FillEllipse",
                                        "FillRect",
                                        "GenerateButtonPress",
                                        "GenerateButtonRelease",
                                        "GetBatteryCurrent",
                                        "GetBatteryVoltage",
                                        "GetButtonPressCount",
                                        "GetButtonReleaseCount",
                                        "GetIRRemoteAdvanced",
                                        "GetMotorBrakeMode",
                                        "GetMotorRPM",
                                        "GetMotorReversed",
                                        "GetMotorTarget",
                                        "GetPixel",
                                        "GetPowerDownTimer",
                                        "GetScreenFont",
                                        "GetScreenSize",
                                        "GetSensorMode",
                                        "GetSensorValue",
                                        "GetSensorValues",
                                        "GetSoundVolume",
                                        "GetTouchBumps",
                                        "InvertCircle",
                                        "InvertEllipse",
                                        "InvertLine",
                                        "InvertPixel",
                                        "InvertRect",
                                        "IsSoundPlaying",
                                        "PlayImmediateTone",
                                        "PlaySoundFile",
                                        "QueueTone",
                                        "RadiansToDegrees",
                                        "ReadTextFile",
                                        "ResetTouchBumps",
                                        "RuntimeResourcePath",
                                        "ScreenBigTextLine",
                                        "ScreenCenteredBigTextLine",
                                        "ScreenCenteredTextLine",
                                        "ScreenFont",
                                        "ScreenQuestion",
                                        "ScreenIcon",
                                        "ScreenInverseText",
                                        "ScreenInverseTextLine",
                                        "ScreenSize",
                                        "ScreenText",
                                        "ScreenTextLine",
                                        "ScrollScreen",
                                        "SelectFont",
                                        "SetMotorBrakeMode",
                                        "SetMotorReversed",
                                        "SetMotorSync",
                                        "SetMotorSyncEncoder",
                                        "SetMotorSyncTime",
                                        "SetMotorTarget",
                                        "SetPixel",
                                        "SetPowerDownTimer",
                                        "SetScreenAutoUpdate",
                                        "SetSensorMode",
                                        "SetSoundVolume",
                                        "Sign",
                                        "SinDegrees",
                                        "StopSound",
                                        "UpdateScreen",
                                        "WaitForButtonPress",
                                        "WaitForButtonRelease",
                                        "WaitUntilMotorStop",
                                        "WriteTextFile",
                                        "Task",
                                        "SharedValue",
                                        "SetMotorPower",
                                        "SetMotorSpeed",
                                        "SetMotorDegrees",
                                        "SetMotorTime",
                                        "IsMotorBusy",
                                        "GetMotorEncoder",
                                        "ResetMotorEncoder",
                                        "GetMotorSpeed",
                                        "GetMotorPower",
                                        "StopMotor",
                                        "StopAllMotors",
                                        "GetMotorRPM",
                                        "SetMotorTarget",
                                        "GetMotorTarget",
                                        "MoveMotorTarget",
                                        "WaitMotor",
                                        "SetMotorBrake",
                                        "GetMotorBrake",
                                        "SetMotorReversed",
                                        "GetMotorReversed",
                                        "SetMotorSync",
                                        "SetMotorSyncTime",
                                        "SetMotorSyncDegrees",
                                        "GetColorReflected",
                                        "GetColorAmbient",
                                        "GetColor",
                                        "GetColorReflectionRaw",
                                        "GetColorRGBRaw",
                                        "GetColorHSV",
                                        "GetColorHue",
                                        "GetColorSaturation",
                                        "GetColorValue",
                                        "SetColorCalibration",
                                        "ResetColorCalibration",
                                        "SetColorSensorMode",
                                        "GetColorSensorMode",
                                        "GetUltrasonicDistance",
                                        "GetUltrasonicDistanceInches",
                                        "GetUltrasonicSingleDistance",
                                        "GetUltrasonicSingleDistanceInches",
                                        "GetUltrasonicListen",
                                        "GetTouch",
                                        "GetTouchBumps",
                                        "ResetTouchBumps",
                                        "GetGyroAngle",
                                        "GetGyroRate",
                                        "GetGyroAngleAndRate",
                                        "ResetGyro",
                                        "GetIRProximity",
                                        "GetIRBeacon",
                                        "GetIRRemote",
                                        "GetIRRemoteAdvanced",
                                        "ReadSensor",
                                        "SetSensorMode",
                                        "GetSensorMode",
                                        "ReadI2C",
                                        "WriteI2C",
                                        "Motor",
                                        "MotorSpeed",
                                        "MotorDegrees",
                                        "MotorTime",
                                        "MotorBusy",
                                        "Encoder",
                                        "ResetEncoder",
                                        "ReadColorLight",
                                        "ReadAmbientLight",
                                        "ReadColor",
                                        "ReadRGB",
                                        "ReadUltrasonic",
                                        "ReadTouch",
                                        "ReadGyro",
                                        "ReadGyroRate",
                                        "ReadIR",
                                        "Time",
                                        "Wait",
                                        "ClearScreen",
                                        "ScreenText",
                                        "ScreenTextLine",
                                        "ScreenTextCentered",
                                        "SetScreenFont",
                                        "GetScreenWidth",
                                        "GetScreenHeight",
                                        "SetPixel",
                                        "GetPixel",
                                        "ClearPixel",
                                        "InvertPixel",
                                        "DrawLine",
                                        "DrawRect",
                                        "FillRect",
                                        "DrawCircle",
                                        "DrawEllipse",
                                        "FillEllipse",
                                        "EraseRect",
                                        "InvertRect",
                                        "ScreenImage",
                                        "ScreenUpdate",
                                        "ButtonPressed",
                                        "WaitButton",
                                        "SetLED",
                                        "PlayTone",
                                        "PlaySound",
                                        "PlaySoundFile",
                                        "StopSound",
                                        "GetSoundVolume",
                                        "SetSoundVolume",
                                        "SoundPlaying",
                                        "GetBatteryVoltage",
                                        "GetBatteryCurrent",
                                        "SetPowerDownTimer",
                                        "GetPowerDownTimer",
                                        "ConnectRobot",
                                        "WaitForRobot",
                                        "SendMessage",
                                        "MessageAvailable",
                                        "ReadMessage",
                                        "ReadNumber",
                                        "ReadBoolean",
                                        "StartTask",
                                        "WaitTask",
                                        "StopTask",
                                        "TaskShouldStop",
                                        "TaskRunning",
                                        "Print",
                                        "Watch"};
    QSet<QString> seen;
    for (auto value : names) {
        value = value.trimmed();
        if (value.isEmpty())
            continue;
        if (!isIdentifier(value))
            return "Имя «" + value +
                   "» должно начинаться с латинской буквы и содержать только латинские буквы, цифры и "
                   "одиночные подчёркивания.";
        if (reserved.contains(value))
            return "Имя «" + value + "» зарезервировано языком или командами среды.";
        if (seen.contains(value))
            return "Имя «" + value + "» используется для нескольких портов.";
        seen.insert(value);
    }
    return {};
}

namespace {
int motorPortsForRobot(const QJsonObject &robot) {
    return ZMRobotData::isZM(robot) ? ZMRobotData::motorCount(robot)
        : robot.value("controller").toString() == "SPIKE" ? 6
        : robot.value("controller").toString() == "NXT" ? 3 : 4;
}
int sensorPortsForRobot(const QJsonObject &robot) {
    return ZMRobotData::isZM(robot) ? ZMRobotData::sensorCount(robot)
        : robot.value("controller").toString() == "SPIKE" ? 6 : 4;
}
QString sensorAlias(const QJsonObject &robot, int port) {
    const auto names = robot.value("sensorNames").toObject();
    const auto key = QString::number(port);
    if (names.contains(key))
        return names.value(key).toString().trimmed();
    for (const auto &v : robot.value("sensors").toArray()) {
        const auto sensor = v.toObject();
        if (sensor.value("port").toInt() == port)
            return sensor.value("name").toString().trimmed();
    }
    return {};
}
} // namespace

QString SensorCatalog::validatePortNames(const QJsonObject &robot) {
    QStringList names;
    const auto motors = robot.value("motorNames").toObject();
    for (int i = 0; i < motorPortsForRobot(robot); ++i)
        names.append(motors.value(QString(QChar('A' + i))).toString());
    for (int i = 1; i <= sensorPortsForRobot(robot); ++i)
        names.append(sensorAlias(robot, i));
    for (auto &name : names)
        name = name.trimmed();
    for (int i = 4; i < motorPortsForRobot(robot); ++i)
        if (names.contains(QString(QChar('A' + i))))
            return "Имя совпадает с обозначением моторного порта.";
    for (int i = 5; i <= sensorPortsForRobot(robot); ++i)
        if (names.contains("S" + QString::number(i)))
            return "Имя совпадает с обозначением сенсорного порта.";
    return aliasError(names);
}

QMap<QString, QString> SensorCatalog::portAliases(const QJsonObject &robot) {
    QMap<QString, QString> out;
    const auto motors = robot.value("motorNames").toObject();
    for (int i = 0; i < motorPortsForRobot(robot); ++i) {
        const auto port = QString(QChar('A' + i));
        const auto name = motors.value(port).toString().trimmed();
        if (!name.isEmpty())
            out.insert(name, port);
    }
    for (int i = 1; i <= sensorPortsForRobot(robot); ++i) {
        const auto name = sensorAlias(robot, i);
        if (!name.isEmpty())
            out.insert(name, "S" + QString::number(i));
    }
    return out;
}

} // namespace studio
