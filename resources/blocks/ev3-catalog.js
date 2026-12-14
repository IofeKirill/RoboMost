/* RoboMost EV3 block metadata. Source API: src/editor/CommandCatalog.cpp.
 * Public cards and historical serialized IDs; hidden cards are not in the palette. */
(function (root, factory) {
    const api = factory();
    if (typeof module === "object" && module.exports) module.exports = api;
    root.RoboMostCatalog = api;
})(typeof globalThis !== "undefined" ? globalThis : this, function () {
    "use strict";
    const data = {
  "schemaVersion": 1,
  "controller": "EV3",
  "commands": [
    {
      "id": "SetMotorSpeed",
      "type": "ev3_SetMotorSpeed",
      "function": "SetMotorSpeed",
      "category": "motors",
      "group": "Моторы",
      "title": "Задать скорость",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "Порты",
          "type": "MotorPort",
          "motorPorts": true,
          "default": "B"
        },
        {
          "name": "speed",
          "key": "SPEED",
          "label": "скорость, %",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Запускает мотор с регулируемой скоростью. Контроллер старается поддерживать заданную долю скорости при изменении нагрузки.",
      "notes": "В поле «Порты» можно перечислить до четырёх портов через запятую. Команда действует до смены скорости или остановки. Проценты не равны градусам в секунду.",
      "sourceSignature": "SetMotorSpeed(port, speed)"
    },
    {
      "id": "SetMotorPower",
      "type": "ev3_SetMotorPower",
      "function": "SetMotorPower",
      "category": "motors",
      "group": "Моторы",
      "title": "Задать мощность",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "Порты",
          "type": "MotorPort",
          "motorPorts": true,
          "default": "B"
        },
        {
          "name": "power",
          "key": "POWER",
          "label": "мощность, %",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Задаёт мощность без регулирования скорости по энкодеру. При разной нагрузке одинаковая мощность может дать разную скорость.",
      "notes": "Чтобы задать одинаковую мощность нескольким моторам, перечисли до четырёх портов через запятую. Для поддержания скорости используй «Задать скорость».",
      "sourceSignature": "SetMotorPower(port, power)"
    },
    {
      "id": "SetMotorDegrees",
      "type": "ev3_SetMotorDegrees",
      "function": "SetMotorDegrees",
      "category": "motors",
      "group": "Моторы",
      "title": "Повернуть на угол",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "Порты",
          "type": "MotorPort",
          "motorPorts": true,
          "default": "B"
        },
        {
          "name": "speed",
          "key": "SPEED",
          "label": "скорость, %",
          "type": "Number",
          "default": 30
        },
        {
          "name": "degrees",
          "key": "DEGREES",
          "label": "угол, °",
          "type": "Number",
          "default": 90
        },
        {
          "name": "brake",
          "key": "BRAKE",
          "label": "тормозить",
          "type": "Boolean",
          "default": true
        },
        {
          "name": "wait",
          "key": "WAIT",
          "label": "ждать завершения",
          "type": "Boolean",
          "default": true
        }
      ],
      "description": "Поворачивает вал на заданное число градусов относительно текущего положения энкодера.",
      "notes": "В поле «Порты» можно перечислить до четырёх портов через запятую. При wait = true программа ждёт завершения всех указанных моторов. При wait = false сразу переходит к следующей команде.",
      "sourceSignature": "SetMotorDegrees(port, speed, degrees, brake = true, wait = true)"
    },
    {
      "id": "SetMotorTime",
      "type": "ev3_SetMotorTime",
      "function": "SetMotorTime",
      "category": "motors",
      "group": "Моторы",
      "title": "Вращать заданное время",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "Порты",
          "type": "MotorPort",
          "motorPorts": true,
          "default": "B"
        },
        {
          "name": "speed",
          "key": "SPEED",
          "label": "скорость, %",
          "type": "Number",
          "default": 30
        },
        {
          "name": "milliseconds",
          "key": "MILLISECONDS",
          "label": "время, с",
          "type": "Number",
          "default": 1,
          "unit": "seconds"
        },
        {
          "name": "brake",
          "key": "BRAKE",
          "label": "тормозить",
          "type": "Boolean",
          "default": true
        }
      ],
      "description": "Вращает мотор в течение заданного времени и останавливает его. Текущая задача ждёт окончания движения.",
      "notes": "Перечисли до четырёх портов через запятую. Все указанные моторы работают один общий интервал. 1000 мс = 1 с.",
      "sourceSignature": "SetMotorTime(port, speed, milliseconds, brake = true)"
    },
    {
      "id": "StopMotor",
      "type": "ev3_StopMotor",
      "function": "StopMotor",
      "category": "motors",
      "group": "Моторы",
      "title": "Остановить мотор",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "Порты",
          "type": "MotorPort",
          "motorPorts": true,
          "default": "B"
        },
        {
          "name": "brake",
          "key": "BRAKE",
          "label": "тормозить",
          "type": "Boolean",
          "default": true
        }
      ],
      "description": "Останавливает моторы на выбранных портах. По умолчанию включает торможение.",
      "notes": "Перечисли до четырёх портов через запятую. Свободный ход позволяет валу продолжить движение по инерции.",
      "sourceSignature": "StopMotor(port, brake = true)"
    },
    {
      "id": "StopAllMotors",
      "type": "ev3_StopAllMotors",
      "function": "StopAllMotors",
      "category": "motors",
      "group": "Моторы",
      "title": "Остановить все моторы",
      "returnType": "Void",
      "args": [
        {
          "name": "brake",
          "key": "BRAKE",
          "label": "тормозить",
          "type": "Boolean",
          "default": true
        }
      ],
      "description": "Останавливает моторы всех четырёх портов текущего EV3.",
      "notes": "Команда относится к одному кирпичу. Программа другого робота на поле продолжает работать.",
      "sourceSignature": "StopAllMotors(brake = true)"
    },
    {
      "id": "GetMotorEncoder",
      "type": "ev3_GetMotorEncoder",
      "function": "GetMotorEncoder",
      "category": "motors",
      "group": "Моторы",
      "title": "Прочитать энкодер",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Возвращает накопленный угол поворота моторного вала. Показания могут быть положительными или отрицательными.",
      "notes": "360° — один оборот моторного вала. Редуктор конструкции меняет поворот колеса или механизма относительно вала.",
      "sourceSignature": "GetMotorEncoder(port)"
    },
    {
      "id": "ResetMotorEncoder",
      "type": "ev3_ResetMotorEncoder",
      "function": "ResetMotorEncoder",
      "category": "motors",
      "group": "Моторы",
      "title": "Обнулить энкодер",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Принимает текущее положение вала за ноль энкодера.",
      "notes": "Обычно энкодер обнуляют перед началом измеряемого движения. Обнуление не поворачивает мотор.",
      "sourceSignature": "ResetMotorEncoder(port)"
    },
    {
      "id": "IsMotorBusy",
      "type": "ev3_IsMotorBusy",
      "function": "IsMotorBusy",
      "category": "motors",
      "group": "Моторы",
      "title": "Проверить завершение",
      "returnType": "Boolean",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Сообщает, выполняет ли мотор команду движения до заданного угла.",
      "notes": "Для непрерывной SetMotorSpeed задавай своё условие остановки: целевого угла у неё нет.",
      "sourceSignature": "IsMotorBusy(port)"
    },
    {
      "id": "GetMotorSpeed",
      "type": "ev3_GetMotorSpeed",
      "function": "GetMotorSpeed",
      "category": "motors",
      "group": "Моторы",
      "title": "Измерить скорость вала",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Читает скорость вращения моторного вала.",
      "notes": "Результат измерения имеет единицы град/с, а аргумент SetMotorSpeed задаётся в процентах.",
      "sourceSignature": "GetMotorSpeed(port)"
    },
    {
      "id": "GetMotorPower",
      "type": "ev3_GetMotorPower",
      "function": "GetMotorPower",
      "category": "motors",
      "group": "Моторы",
      "title": "Прочитать команду мощности",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Возвращает последнее запрошенное для мотора значение мощности или скорости в процентах.",
      "notes": "Это заданное значение, а не измеренная потребляемая электрическая мощность.",
      "sourceSignature": "GetMotorPower(port)"
    },
    {
      "id": "GetColorReflected",
      "type": "ev3_GetColorReflected",
      "function": "GetColorReflected",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Отражённый свет",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Включает красную подсветку датчика цвета и измеряет отражённый от поверхности свет.",
      "notes": "Измерь свои пороги на светлом фоне и на линии. Высота датчика и материал поверхности влияют на показания.",
      "sourceSignature": "GetColorReflected(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColorAmbient",
      "type": "ev3_GetColorAmbient",
      "function": "GetColorAmbient",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Внешнее освещение",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Читает освещённость без рабочего красного луча отражённого света.",
      "notes": "Это отдельный режим COL-AMBIENT. Его показания не следует сравнивать с порогом режима отражения без калибровки.",
      "sourceSignature": "GetColorAmbient(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColor",
      "type": "ev3_GetColor",
      "function": "GetColor",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Номер цвета (ID)",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Возвращает номер распознанного цвета в штатном режиме COL-COLOR.",
      "notes": "Код цвета не является яркостью. Для порога линии используй GetColorReflected.",
      "sourceSignature": "GetColor(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColorReflectionRaw",
      "type": "ev3_GetColorReflectionRaw",
      "function": "GetColorReflectionRaw",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Сырое отражение",
      "returnType": "RawReflection",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Читает два необработанных значения режима REF-RAW: отражённый сигнал и фоновый канал.",
      "notes": "Сырые значения не ограничены шкалой 0–100 %. Реальные диапазоны определяй измерением; они зависят от устройства и режима.",
      "sourceSignature": "GetColorReflectionRaw(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColorRGBRaw",
      "type": "ev3_GetColorRGBRaw",
      "function": "GetColorRGBRaw",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Сырые RGB",
      "returnType": "RGB",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Читает сырые красный, зелёный и синий каналы режима RGB-RAW.",
      "notes": "Это необработанные значения датчика, а не обязательно каналы изображения 0–255. Для точных цветовых порогов проведи калибровку на своей конструкции.",
      "sourceSignature": "GetColorRGBRaw(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColorHSV",
      "type": "ev3_GetColorHSV",
      "function": "GetColorHSV",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Цвет в HSV",
      "returnType": "HSV",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Преобразует считанные сырые RGB-каналы в цветовой тон, насыщенность и яркость.",
      "notes": "HSV вычисляет библиотека по RGB; это не шестой аппаратный режим. При слабом сигнале или почти серой поверхности оттенок может быть неустойчивым.",
      "sourceSignature": "GetColorHSV(port)",
      "visible": false,
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColorHue",
      "type": "ev3_GetColorHue",
      "function": "GetColorHue",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Цветовой тон H",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Вычисляет цветовой тон H по текущим сырым каналам RGB.",
      "notes": "Красный расположен у границы шкалы: около 0° и около 360°. Проверяй диапазон с учётом перехода через ноль.",
      "sourceSignature": "GetColorHue(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColorSaturation",
      "type": "ev3_GetColorSaturation",
      "function": "GetColorSaturation",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Насыщенность S",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Вычисляет насыщенность S по текущим сырым каналам RGB.",
      "notes": "У белого, серого и чёрного насыщенность мала. Проверка только оттенка в этом случае ненадёжна.",
      "sourceSignature": "GetColorSaturation(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColorValue",
      "type": "ev3_GetColorValue",
      "function": "GetColorValue",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Яркость V",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Вычисляет яркость V по текущим сырым каналам RGB.",
      "notes": "V вычисляется из RGB. Этот показатель не совпадает по определению с GetColorReflected.",
      "sourceSignature": "GetColorValue(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "SetColorSensorMode",
      "type": "ev3_SetColorSensorMode",
      "function": "SetColorSensorMode",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Выбрать режим датчика цвета",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        },
        {
          "name": "mode",
          "key": "MODE",
          "label": "режим",
          "type": "ColorSensorMode",
          "default": "ColorSensorMode::Reflected"
        }
      ],
      "description": "Переключает датчик цвета в один из пяти пользовательских аппаратных режимов.",
      "notes": "Специальные команды GetColor… сами выбирают необходимый режим. Не переключай один порт из разных задач без согласованной логики.",
      "sourceSignature": "SetColorSensorMode(port, mode)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetColorSensorMode",
      "type": "ev3_GetColorSensorMode",
      "function": "GetColorSensorMode",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Узнать режим цвета",
      "returnType": "ColorSensorMode",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Возвращает текущий режим датчика цвета, выбранный библиотекой.",
      "notes": "Любая команда чтения, которой требуется другой аппаратный режим, может изменить это значение.",
      "sourceSignature": "GetColorSensorMode(port)",
      "sensorGroup": "Цвет"
    },
    {
      "id": "SetColorCalibration",
      "type": "ev3_SetColorCalibration",
      "function": "SetColorCalibration",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Калибровать RGB и HSV",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        },
        {
          "name": "black",
          "key": "BLACK",
          "label": "чёрный RGB",
          "type": "RGB",
          "default": [
            0,
            0,
            0,
            0
          ]
        },
        {
          "name": "white",
          "key": "WHITE",
          "label": "белый RGB",
          "type": "RGB",
          "default": [
            1020,
            1020,
            1020,
            0
          ]
        }
      ],
      "description": "Задаёт измеренные чёрную и белую точки для нормирования сырых каналов перед вычислением HSV.",
      "notes": "Это калибровка библиотеки, а не служебный режим прошивки датчика. Белая точка должна быть выше чёрной по каждому каналу; положение и высота датчика должны сохраняться.",
      "sourceSignature": "SetColorCalibration(port, black, white)",
      "visible": false,
      "sensorGroup": "Цвет"
    },
    {
      "id": "ResetColorCalibration",
      "type": "ev3_ResetColorCalibration",
      "function": "ResetColorCalibration",
      "category": "sensors",
      "group": "Датчик цвета",
      "title": "Сбросить калибровку HSV",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Возвращает исходную шкалу преобразования RGB в HSV: чёрная точка 0, белая 1020 для каждого канала.",
      "notes": "Калибровка влияет на вычисленный HSV и не меняет сырые измерения RGB или штатный номер цвета.",
      "sourceSignature": "ResetColorCalibration(port)",
      "visible": false,
      "sensorGroup": "Цвет"
    },
    {
      "id": "GetUltrasonicDistance",
      "type": "ev3_GetUltrasonicDistance",
      "function": "GetUltrasonicDistance",
      "category": "sensors",
      "group": "Ультразвук",
      "title": "Расстояние в сантиметрах",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Читает расстояние до отражающего препятствия в непрерывном режиме ультразвукового датчика.",
      "notes": "Проверь датчик и условие остановки перед движением. Наклонные и мягкие поверхности могут плохо отражать ультразвук.",
      "sourceSignature": "GetUltrasonicDistance(port)",
      "sensorGroup": "Ультразвук"
    },
    {
      "id": "GetUltrasonicDistanceInches",
      "type": "ev3_GetUltrasonicDistanceInches",
      "function": "GetUltrasonicDistanceInches",
      "category": "sensors",
      "group": "Ультразвук",
      "title": "Расстояние в дюймах",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Измеряет расстояние непрерывным ультразвуком с результатом в дюймах.",
      "notes": "Пороги должны быть в тех же единицах, что и выбранная команда чтения.",
      "sourceSignature": "GetUltrasonicDistanceInches(port)",
      "sensorGroup": "Ультразвук"
    },
    {
      "id": "GetUltrasonicSingleDistance",
      "type": "ev3_GetUltrasonicSingleDistance",
      "function": "GetUltrasonicSingleDistance",
      "category": "sensors",
      "group": "Ультразвук",
      "title": "Одиночный импульс, см",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Запускает отдельное ультразвуковое измерение. Каждый вызов соответствует новому импульсу.",
      "notes": "Оставляй паузу между измерениями. Несколько ультразвуковых датчиков могут мешать друг другу.",
      "sourceSignature": "GetUltrasonicSingleDistance(port)",
      "sensorGroup": "Ультразвук"
    },
    {
      "id": "GetUltrasonicSingleDistanceInches",
      "type": "ev3_GetUltrasonicSingleDistanceInches",
      "function": "GetUltrasonicSingleDistanceInches",
      "category": "sensors",
      "group": "Ультразвук",
      "title": "Одиночный импульс, дюймы",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Запускает одиночное измерение с результатом в дюймах.",
      "notes": "Для сантиметров используй GetUltrasonicSingleDistance; выбор единиц должен совпадать с порогами программы.",
      "sourceSignature": "GetUltrasonicSingleDistanceInches(port)",
      "sensorGroup": "Ультразвук"
    },
    {
      "id": "GetUltrasonicListen",
      "type": "ev3_GetUltrasonicListen",
      "function": "GetUltrasonicListen",
      "category": "sensors",
      "group": "Ультразвук",
      "title": "Слушать ультразвук",
      "returnType": "Boolean",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Переключает датчик в режим прослушивания ультразвуковых сигналов других датчиков.",
      "notes": "Режим прослушивания не измеряет расстояние. В модели проверяется наличие ультразвукового датчика другого робота в радиусе 255 см; распространение звука и перекрытие стеной не рассчитываются.",
      "sourceSignature": "GetUltrasonicListen(port)",
      "sensorGroup": "Ультразвук"
    },
    {
      "id": "GetGyroAngle",
      "type": "ev3_GetGyroAngle",
      "function": "GetGyroAngle",
      "category": "sensors",
      "group": "Гироскоп",
      "title": "Угол гироскопа",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Возвращает накопленный угол поворота относительно последнего сброса гироскопа.",
      "notes": "До запуска проверь знак показаний при выбранном направлении. На настоящем датчике возможен дрейф, а торможение не происходит мгновенно.",
      "sourceSignature": "GetGyroAngle(port)",
      "sensorGroup": "Гироскоп"
    },
    {
      "id": "GetGyroRate",
      "type": "ev3_GetGyroRate",
      "function": "GetGyroRate",
      "category": "sensors",
      "group": "Гироскоп",
      "title": "Угловая скорость",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Измеряет скорость вращения гироскопа.",
      "notes": "Угловая скорость и угол имеют разные единицы. Для накопленного поворота используй GetGyroAngle.",
      "sourceSignature": "GetGyroRate(port)",
      "sensorGroup": "Гироскоп"
    },
    {
      "id": "GetGyroAngleAndRate",
      "type": "ev3_GetGyroAngleAndRate",
      "function": "GetGyroAngleAndRate",
      "category": "sensors",
      "group": "Гироскоп",
      "title": "Угол и скорость вместе",
      "returnType": "GyroReading",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Получает угол и угловую скорость одним чтением комбинированного режима гироскопа.",
      "notes": "Если нужны оба значения, эта команда позволяет не переключать режим ради отдельных чтений.",
      "sourceSignature": "GetGyroAngleAndRate(port)",
      "visible": false,
      "sensorGroup": "Гироскоп"
    },
    {
      "id": "ResetGyro",
      "type": "ev3_ResetGyro",
      "function": "ResetGyro",
      "category": "sensors",
      "group": "Гироскоп",
      "title": "Обнулить угол",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Принимает текущее направление гироскопа за нулевой угол.",
      "notes": "Во время сброса держи робот неподвижным. Сброс показания не исправляет механическую установку датчика.",
      "sourceSignature": "ResetGyro(port)",
      "sensorGroup": "Гироскоп"
    },
    {
      "id": "GetTouch",
      "type": "ev3_GetTouch",
      "function": "GetTouch",
      "category": "sensors",
      "group": "Касание",
      "title": "Датчик касания нажат?",
      "returnType": "Boolean",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Возвращает текущее состояние кнопки датчика касания.",
      "notes": "Это текущее состояние, а не счётчик нажатий. Чтобы считать отдельные нажатия, отслеживай переход из false в true.",
      "sourceSignature": "GetTouch(port)",
      "sensorGroup": "Касание"
    },
    {
      "id": "GetIRProximity",
      "type": "ev3_GetIRProximity",
      "function": "GetIRProximity",
      "category": "sensors",
      "group": "Инфракрасный датчик",
      "title": "Близость препятствия",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Читает относительную близость препятствия в режиме IR-PROX.",
      "notes": "Шкала не является сантиметрами и зависит от поверхности. Измерь порог на реальном объекте.",
      "sourceSignature": "GetIRProximity(port)",
      "sensorGroup": "ИК"
    },
    {
      "id": "GetIRBeacon",
      "type": "ev3_GetIRBeacon",
      "function": "GetIRBeacon",
      "category": "sensors",
      "group": "Инфракрасный датчик",
      "title": "Найти ИК-маяк",
      "returnType": "IRBeacon",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        },
        {
          "name": "channel",
          "key": "CHANNEL",
          "label": "канал",
          "type": "Number",
          "default": 1
        }
      ],
      "description": "Читает направление и относительную дальность инфракрасного маяка выбранного канала.",
      "notes": "Сначала проверяй detected. Относительная дальность маяка не равна сантиметрам; канал датчика должен совпадать с каналом пульта.",
      "sourceSignature": "GetIRBeacon(port, channel = 1)",
      "sensorGroup": "ИК"
    },
    {
      "id": "GetIRRemote",
      "type": "ev3_GetIRRemote",
      "function": "GetIRRemote",
      "category": "sensors",
      "group": "Инфракрасный датчик",
      "title": "Кнопки ИК-пульта",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        },
        {
          "name": "channel",
          "key": "CHANNEL",
          "label": "канал",
          "type": "Number",
          "default": 1
        }
      ],
      "description": "Возвращает код текущей комбинации кнопок инфракрасного пульта в выбранном канале.",
      "notes": "Коды: 1 — левая верхняя; 2 — левая нижняя; 3 — правая верхняя; 4 — правая нижняя; 5 — обе верхние; 6 — левая верхняя + правая нижняя; 7 — левая нижняя + правая верхняя; 8 — обе нижние; 9 — маяк; 10 — обе левые; 11 — обе правые. Канал должен совпадать с каналом пульта.",
      "sourceSignature": "GetIRRemote(port, channel = 1)",
      "sensorGroup": "ИК"
    },
    {
      "id": "Wait",
      "type": "ev3_Wait",
      "function": "Wait",
      "category": "time",
      "group": "Время",
      "title": "Подождать",
      "returnType": "Void",
      "args": [
        {
          "name": "milliseconds",
          "key": "MILLISECONDS",
          "label": "время, с",
          "type": "Number",
          "default": 1,
          "unit": "seconds"
        }
      ],
      "description": "Приостанавливает текущую задачу на заданное время. Остальные задачи продолжают выполняться.",
      "notes": "В модели используется время симуляции, поэтому ускорение и пауза действуют на Wait. 1000 мс = 1 с.",
      "sourceSignature": "Wait(milliseconds)"
    },
    {
      "id": "Time",
      "type": "ev3_Time",
      "function": "Time",
      "category": "time",
      "group": "Время",
      "title": "Прочитать время",
      "returnType": "Number",
      "args": [],
      "description": "Возвращает время от начала выполнения программы.",
      "notes": "Все задачи одного робота видят общую шкалу времени. В модели это время симуляции.",
      "sourceSignature": "Time()"
    },
    {
      "id": "Watch",
      "visible": false,
      "simulationOnly": true,
      "type": "ev3_Watch",
      "function": "Watch",
      "category": "debug",
      "group": "Отладка 2D",
      "title": "Значение на графике 2D",
      "returnType": "Void",
      "args": [
        {
          "name": "name",
          "key": "NAME",
          "label": "имя",
          "type": "String",
          "default": "значение"
        },
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Any",
          "default": 0
        }
      ],
      "description": "Отладка только 2D: публикует значение под выбранным именем в показаниях модели. Числа доступны на графиках.",
      "notes": "Для обновления повторяй вызов Watch. Это не вывод на LCD и не готовая телеметрия физического EV3. Для экрана кирпича используй ScreenTextLine.",
      "sourceSignature": "Watch(name, value)"
    },
    {
      "id": "ScreenText",
      "type": "ev3_ScreenText",
      "function": "ScreenText",
      "category": "screen",
      "group": "Экран",
      "title": "Текст на экране",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "текст",
          "type": "String",
          "default": "Привет!"
        }
      ],
      "description": "Рисует текст на экране кирпича в указанных координатах.",
      "notes": "Координаты задают левый верхний угол текста. Общий растровый шрифт обеспечивает одинаковую картинку в модели и на кирпиче; поддерживается UTF-8, включая русский текст.",
      "sourceSignature": "ScreenText(x, y, text, ...)"
    },
    {
      "id": "ClearScreen",
      "type": "ev3_ClearScreen",
      "function": "ClearScreen",
      "category": "screen",
      "group": "Экран",
      "title": "Очистить экран",
      "returnType": "Void",
      "args": [],
      "description": "Очищает экран текущего кирпича.",
      "notes": "Очистка экрана не изменяет значения переменных и каналы графиков модели.",
      "sourceSignature": "ClearScreen()"
    },
    {
      "id": "ButtonPressed",
      "type": "ev3_ButtonPressed",
      "function": "ButtonPressed",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Проверить кнопку",
      "returnType": "Boolean",
      "args": [
        {
          "name": "button",
          "key": "BUTTON",
          "label": "кнопка",
          "type": "BrickButton",
          "default": "Enter"
        }
      ],
      "description": "Проверяет, удерживается ли выбранная кнопка EV3.",
      "notes": "В модели нажимай кнопки во вкладке «Кирпич». Удерживание и отпускание передаются программе отдельно.",
      "sourceSignature": "ButtonPressed(button)"
    },
    {
      "id": "SetLED",
      "type": "ev3_SetLED",
      "function": "SetLED",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Световой индикатор",
      "returnType": "Void",
      "args": [
        {
          "name": "color",
          "key": "COLOR",
          "label": "цвет",
          "type": "LEDColor",
          "default": "Green"
        }
      ],
      "description": "Меняет состояние светового индикатора EV3.",
      "notes": "Имена — значения LEDColor. Передавай Green, а не номер цвета датчика.",
      "sourceSignature": "SetLED(color)"
    },
    {
      "id": "PlayTone",
      "type": "ev3_PlayTone",
      "function": "PlayTone",
      "category": "sound",
      "group": "Звук",
      "title": "Воспроизвести тон",
      "returnType": "Void",
      "args": [
        {
          "name": "frequency",
          "key": "FREQUENCY",
          "label": "частота, Гц",
          "type": "Number",
          "default": 440
        },
        {
          "name": "milliseconds",
          "key": "MILLISECONDS",
          "label": "время, с",
          "type": "Number",
          "default": 1,
          "unit": "seconds"
        },
        {
          "name": "volume",
          "key": "VOLUME",
          "label": "громкость, %",
          "type": "Number",
          "default": -1
        }
      ],
      "description": "Сразу запускает тон выбранной частоты вместо текущего звука; текущая задача продолжает выполнение. В модели активный тон показывается звуковыми волнами возле робота.",
      "notes": "Команда не очищает очередь QueueTone и не ждёт окончания тона. Для последовательности звуков используй QueueTone или задавай паузы явно. Частота: 0 (тишина) или 250–10000 Гц; длительность: 0–60 с. Значение громкости −1 использует сохранённую громкость (по умолчанию 50 %).",
      "sourceSignature": "PlayTone(frequency, milliseconds, volume = -1)"
    },
    {
      "id": "StartTask",
      "type": "ev3_StartTask",
      "function": "StartTask",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Запустить задачу",
      "returnType": "Task",
      "args": [
        {
          "name": "function",
          "key": "FUNCTION",
          "label": "задача",
          "type": "Function",
          "default": "1"
        }
      ],
      "description": "Запускает указанную функцию параллельно с основной программой.",
      "notes": "Возврат из main завершает программу. Для общих простых значений между задачами используй SharedValue; обычные составные данные требуют синхронизации.",
      "sourceSignature": "StartTask(function)",
      "visible": false
    },
    {
      "id": "StopTask",
      "type": "ev3_StopTask",
      "function": "StopTask",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Запросить остановку",
      "returnType": "Void",
      "args": [
        {
          "name": "task",
          "key": "TASK",
          "label": "задача",
          "type": "Task",
          "default": "1"
        }
      ],
      "description": "Запрашивает кооперативную остановку выбранной задачи.",
      "notes": "Задача должна вызывать API, Wait или проверять TaskShouldStop. StopTask не уничтожает поток посреди произвольного C++-кода.",
      "sourceSignature": "StopTask(task)",
      "visible": false
    },
    {
      "id": "WaitTask",
      "type": "ev3_WaitTask",
      "function": "WaitTask",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Дождаться задачи",
      "returnType": "Void",
      "args": [
        {
          "name": "task",
          "key": "TASK",
          "label": "задача",
          "type": "Task",
          "default": "1"
        }
      ],
      "description": "Приостанавливает текущую задачу до завершения другой задачи.",
      "notes": "Если задача бесконечная, сначала задай условие её завершения или вызови StopTask.",
      "sourceSignature": "WaitTask(task)",
      "visible": false
    },
    {
      "id": "TaskRunning",
      "type": "ev3_TaskRunning",
      "function": "TaskRunning",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Проверить задачу",
      "returnType": "Boolean",
      "args": [
        {
          "name": "task",
          "key": "TASK",
          "label": "задача",
          "type": "Task",
          "default": "1"
        }
      ],
      "description": "Проверяет, продолжает ли выполняться задача.",
      "notes": "Для обычного ожидания окончания удобнее WaitTask.",
      "sourceSignature": "TaskRunning(task)",
      "visible": false
    },
    {
      "id": "TaskShouldStop",
      "type": "ev3_TaskShouldStop",
      "function": "TaskShouldStop",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Проверить запрос остановки",
      "returnType": "Boolean",
      "args": [],
      "description": "Проверяет запрос остановки внутри текущей задачи.",
      "notes": "Проверка используется внутри функции задачи. Вызов сам по себе не завершает цикл: используй его в условии или сделай return.",
      "sourceSignature": "TaskShouldStop()",
      "visible": false
    },
    {
      "id": "SharedValue",
      "type": "ev3_SharedValue",
      "function": "SharedValue",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Общее значение",
      "returnType": "Void",
      "args": [
        {
          "name": "name",
          "key": "NAME",
          "label": "имя",
          "type": "Identifier",
          "default": "counter"
        },
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Хранит простое атомарное значение, доступное нескольким задачам без гонки чтения и записи одного значения.",
      "notes": "SharedValue не делает атомарной последовательность нескольких операций и не предназначен для произвольных строк, массивов или классов.",
      "sourceSignature": "SharedValue<T>"
    },
    {
      "id": "ConnectRobot",
      "type": "ev3_ConnectRobot",
      "function": "ConnectRobot",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Подключиться к EV3",
      "returnType": "Void",
      "args": [
        {
          "name": "peer",
          "key": "PEER",
          "label": "имя или адрес EV3",
          "type": "String",
          "default": "EV3"
        }
      ],
      "description": "Подключает текущую программу к другому роботу для обмена сообщениями.",
      "notes": "На настоящем EV3 сначала выполни сопряжение кирпичей. На втором роботе запусти WaitForRobot. Компьютер посредником для обмена двух программ не является.",
      "sourceSignature": "ConnectRobot(peer)"
    },
    {
      "id": "WaitForRobot",
      "type": "ev3_WaitForRobot",
      "function": "WaitForRobot",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Ждать подключения",
      "returnType": "Void",
      "args": [],
      "description": "Ожидает подключения другой программы EV3 Studio к текущему кирпичу.",
      "notes": "На настоящем кирпиче этот вызов должен быть выполнен перед ожиданием сообщений. В модели соединение задаётся именем или id второго робота.",
      "sourceSignature": "WaitForRobot()"
    },
    {
      "id": "SendMessage.number",
      "type": "ev3_SendMessage_number",
      "function": "SendMessage",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Отправить число",
      "returnType": "Void",
      "args": [
        {
          "name": "mailbox",
          "key": "MAILBOX",
          "label": "ящик",
          "type": "String",
          "default": "data"
        },
        {
          "name": "number",
          "key": "NUMBER",
          "label": "число",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Отправляет число в именованный почтовый ящик подключённого робота.",
      "notes": "На получателе используй то же имя ящика и ReadNumber.",
      "sourceSignature": "SendMessage(mailbox, number)"
    },
    {
      "id": "SendMessage.text",
      "type": "ev3_SendMessage_text",
      "function": "SendMessage",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Отправить текст",
      "returnType": "Void",
      "args": [
        {
          "name": "mailbox",
          "key": "MAILBOX",
          "label": "ящик",
          "type": "String",
          "default": "data"
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "текст",
          "type": "String",
          "default": "Привет!"
        }
      ],
      "description": "Отправляет текстовое сообщение подключённому роботу.",
      "notes": "Сообщения передаются между программами EV3 Studio. Совместимость с протоколом ящиков EV3-G этим API не заявлена.",
      "sourceSignature": "SendMessage(mailbox, text)"
    },
    {
      "id": "SendMessage.bool",
      "type": "ev3_SendMessage_bool",
      "function": "SendMessage",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Отправить условие",
      "returnType": "Void",
      "args": [
        {
          "name": "mailbox",
          "key": "MAILBOX",
          "label": "ящик",
          "type": "String",
          "default": "data"
        },
        {
          "name": "flag",
          "key": "FLAG",
          "label": "условие",
          "type": "Boolean",
          "default": false
        }
      ],
      "description": "Отправляет логическое значение true или false.",
      "notes": "На получателе используй ReadBoolean с таким же именем ящика.",
      "sourceSignature": "SendMessage(mailbox, flag)"
    },
    {
      "id": "MessageAvailable",
      "type": "ev3_MessageAvailable",
      "function": "MessageAvailable",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Проверить сообщения",
      "returnType": "Boolean",
      "args": [
        {
          "name": "mailbox",
          "key": "MAILBOX",
          "label": "ящик",
          "type": "String",
          "default": "data"
        }
      ],
      "description": "Проверяет, есть ли непрочитанное сообщение в выбранном ящике.",
      "notes": "Проверка не удаляет сообщение. Цикл ожидания должен уступать время другим задачам через Wait.",
      "sourceSignature": "MessageAvailable(mailbox)"
    },
    {
      "id": "ReadNumber",
      "type": "ev3_ReadNumber",
      "function": "ReadNumber",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Получить число",
      "returnType": "Number",
      "args": [
        {
          "name": "mailbox",
          "key": "MAILBOX",
          "label": "ящик",
          "type": "String",
          "default": "data"
        }
      ],
      "description": "Читает и удаляет из очереди следующее числовое сообщение.",
      "notes": "Сначала проверь наличие сообщения. Читать текст командой ReadNumber нельзя.",
      "sourceSignature": "ReadNumber(mailbox)"
    },
    {
      "id": "ReadMessage",
      "type": "ev3_ReadMessage",
      "function": "ReadMessage",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Получить текст",
      "returnType": "String",
      "args": [
        {
          "name": "mailbox",
          "key": "MAILBOX",
          "label": "ящик",
          "type": "String",
          "default": "data"
        }
      ],
      "description": "Читает и удаляет следующее сообщение из выбранного ящика.",
      "notes": "После чтения сообщение удаляется. Для повторного использования сохрани его в переменную.",
      "sourceSignature": "ReadMessage(mailbox)"
    },
    {
      "id": "ReadBoolean",
      "type": "ev3_ReadBoolean",
      "function": "ReadBoolean",
      "category": "communication",
      "group": "Bluetooth",
      "title": "Получить условие",
      "returnType": "Boolean",
      "args": [
        {
          "name": "mailbox",
          "key": "MAILBOX",
          "label": "ящик",
          "type": "String",
          "default": "data"
        }
      ],
      "description": "Читает и удаляет следующее логическое сообщение.",
      "notes": "Логическое сообщение отправляется как true/false, а не как строка с этими словами.",
      "sourceSignature": "ReadBoolean(mailbox)"
    },
    {
      "id": "SetMotorTarget",
      "type": "ev3_SetMotorTarget",
      "function": "SetMotorTarget",
      "category": "motors",
      "group": "Моторы",
      "title": "Перейти к положению",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "position",
          "key": "POSITION",
          "label": "положение, °",
          "type": "Number",
          "default": 90
        },
        {
          "name": "speed",
          "key": "SPEED",
          "label": "скорость, %",
          "type": "Number",
          "default": 30
        },
        {
          "name": "wait",
          "key": "WAIT",
          "label": "ждать завершения",
          "type": "Boolean",
          "default": false
        }
      ],
      "description": "Перемещает вал к абсолютному показанию энкодера. Положение отсчитывается от последнего сброса энкодера.",
      "notes": "Второй вызов поворачивает ещё на 180°, а не на 540°. Для относительного поворота используй SetMotorDegrees.",
      "sourceSignature": "SetMotorTarget(port, position, speed, wait = false)"
    },
    {
      "id": "GetMotorTarget",
      "type": "ev3_GetMotorTarget",
      "function": "GetMotorTarget",
      "category": "motors",
      "group": "Моторы",
      "title": "Прочитать цель мотора",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Возвращает установленное абсолютное целевое показание энкодера.",
      "notes": "Цель и текущее положение — разные значения. Текущее положение читается GetMotorEncoder.",
      "sourceSignature": "GetMotorTarget(port)"
    },
    {
      "id": "SetMotorReversed",
      "type": "ev3_SetMotorReversed",
      "function": "SetMotorReversed",
      "category": "motors",
      "group": "Моторы",
      "title": "Реверс мотора",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "reversed",
          "key": "REVERSED",
          "label": "реверс",
          "type": "Boolean",
          "default": false
        }
      ],
      "description": "Устанавливает программное направление выбранного моторного порта.",
      "notes": "Настройка относится к данному порту. Проверь физическую установку и знак энкодера на небольшом движении.",
      "sourceSignature": "SetMotorReversed(port, reversed)"
    },
    {
      "id": "SetMotorBrakeMode",
      "type": "ev3_SetMotorBrakeMode",
      "function": "SetMotorBrakeMode",
      "category": "motors",
      "group": "Моторы",
      "title": "Режим торможения",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "brake",
          "key": "BRAKE",
          "label": "тормозить",
          "type": "Boolean",
          "default": true
        }
      ],
      "description": "Устанавливает сохранённый режим торможения выбранного порта.",
      "notes": "Настройка относится к данному порту. Проверь физическую установку и знак энкодера на небольшом движении.",
      "sourceSignature": "SetMotorBrakeMode(port, brake)"
    },
    {
      "id": "GetMotorReversed",
      "type": "ev3_GetMotorReversed",
      "function": "GetMotorReversed",
      "category": "motors",
      "group": "Моторы",
      "title": "Прочитать реверс",
      "returnType": "Boolean",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Проверяет, включено ли обращение направления мотора.",
      "notes": "Чтение настройки не запускает и не останавливает мотор.",
      "sourceSignature": "GetMotorReversed(port)"
    },
    {
      "id": "GetMotorBrakeMode",
      "type": "ev3_GetMotorBrakeMode",
      "function": "GetMotorBrakeMode",
      "category": "motors",
      "group": "Моторы",
      "title": "Прочитать торможение",
      "returnType": "Boolean",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Проверяет сохранённый режим торможения порта.",
      "notes": "Чтение настройки не запускает и не останавливает мотор.",
      "sourceSignature": "GetMotorBrakeMode(port)"
    },
    {
      "id": "GetMotorRPM",
      "type": "ev3_GetMotorRPM",
      "function": "GetMotorRPM",
      "category": "motors",
      "group": "Моторы",
      "title": "Обороты в минуту",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Возвращает угловую скорость в оборотах в минуту по измерению вращения.",
      "notes": "RPM не является заданным процентом мощности. Для устойчивого измерения нужен ненулевой промежуток времени.",
      "sourceSignature": "GetMotorRPM(port)"
    },
    {
      "id": "WaitUntilMotorStop",
      "type": "ev3_WaitUntilMotorStop",
      "function": "WaitUntilMotorStop",
      "category": "motors",
      "group": "Моторы",
      "title": "Дождаться мотора",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "MotorPort",
          "default": "B"
        }
      ],
      "description": "Ожидает завершения движения к цели выбранного мотора, уступая выполнение остальным задачам.",
      "notes": "У непрерывно включённого мотора нет конечной цели; перед ожиданием задай целевой угол или ограниченное движение.",
      "sourceSignature": "WaitUntilMotorStop(port)"
    },
    {
      "id": "SetMotorSync",
      "type": "ev3_SetMotorSync",
      "function": "SetMotorSync",
      "category": "motors",
      "group": "Моторы",
      "title": "Синхронное движение",
      "returnType": "Void",
      "args": [
        {
          "name": "first",
          "key": "FIRST",
          "label": "первый мотор",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "second",
          "key": "SECOND",
          "label": "второй мотор",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "ratio",
          "key": "RATIO",
          "label": "поворот, %",
          "type": "Number",
          "default": 0
        },
        {
          "name": "speed",
          "key": "SPEED",
          "label": "скорость, %",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Запускает синхронную пару моторов без ограничения времени.",
      "notes": "В настройках портов учти зеркальную установку моторов. Синхронизация использует обратную связь энкодеров.",
      "sourceSignature": "SetMotorSync(first, second, ratio, speed)",
      "visible": false
    },
    {
      "id": "SetMotorSyncTime",
      "type": "ev3_SetMotorSyncTime",
      "function": "SetMotorSyncTime",
      "category": "motors",
      "group": "Моторы",
      "title": "Синхронно по времени",
      "returnType": "Void",
      "args": [
        {
          "name": "first",
          "key": "FIRST",
          "label": "первый мотор",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "second",
          "key": "SECOND",
          "label": "второй мотор",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "ratio",
          "key": "RATIO",
          "label": "поворот, %",
          "type": "Number",
          "default": 0
        },
        {
          "name": "milliseconds",
          "key": "MILLISECONDS",
          "label": "время, с",
          "type": "Number",
          "default": 1,
          "unit": "seconds"
        },
        {
          "name": "speed",
          "key": "SPEED",
          "label": "скорость, %",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Двигает синхронную пару в течение заданного времени.",
      "notes": "В настройках портов учти зеркальную установку моторов. Синхронизация использует обратную связь энкодеров.",
      "sourceSignature": "SetMotorSyncTime(first, second, ratio, milliseconds, speed)",
      "visible": false
    },
    {
      "id": "SetMotorSyncEncoder",
      "type": "ev3_SetMotorSyncEncoder",
      "function": "SetMotorSyncEncoder",
      "category": "motors",
      "group": "Моторы",
      "title": "Синхронно по энкодеру",
      "returnType": "Void",
      "args": [
        {
          "name": "first",
          "key": "FIRST",
          "label": "первый мотор",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "second",
          "key": "SECOND",
          "label": "второй мотор",
          "type": "MotorPort",
          "default": "B"
        },
        {
          "name": "ratio",
          "key": "RATIO",
          "label": "поворот, %",
          "type": "Number",
          "default": 0
        },
        {
          "name": "degrees",
          "key": "DEGREES",
          "label": "угол, °",
          "type": "Number",
          "default": 90
        },
        {
          "name": "speed",
          "key": "SPEED",
          "label": "скорость, %",
          "type": "Number",
          "default": 30
        },
        {
          "name": "wait",
          "key": "WAIT",
          "label": "ждать завершения",
          "type": "Boolean",
          "default": true
        }
      ],
      "description": "Двигает синхронную пару на заданное число градусов.",
      "notes": "В настройках портов учти зеркальную установку моторов. Синхронизация использует обратную связь энкодеров.",
      "sourceSignature": "SetMotorSyncEncoder(first, second, ratio, degrees, speed, wait = true)",
      "visible": false
    },
    {
      "id": "GetScreenSize",
      "type": "ev3_GetScreenSize",
      "function": "GetScreenSize",
      "category": "screen",
      "group": "Экран",
      "title": "Размер экрана",
      "returnType": "ScreenSize",
      "args": [],
      "description": "Возвращает размеры монохромного экрана EV3.",
      "notes": "Координаты начинаются в левом верхнем углу: X вправо, Y вниз. Последний пиксель — (177, 127).",
      "sourceSignature": "GetScreenSize()"
    },
    {
      "id": "SelectFont",
      "type": "ev3_SelectFont",
      "function": "SelectFont",
      "category": "screen",
      "group": "Экран",
      "title": "Выбрать шрифт",
      "returnType": "Void",
      "args": [
        {
          "name": "font",
          "key": "FONT",
          "label": "шрифт",
          "type": "ScreenFont",
          "default": "ScreenFont::Normal"
        }
      ],
      "description": "Выбирает растровый шрифт для последующих операций с текстом.",
      "notes": "Шрифты имеют фиксированный размер в пикселях: Normal 8×9, Small 8×8, Large 16×16, Tiny 5×7.",
      "sourceSignature": "SelectFont(font)"
    },
    {
      "id": "GetScreenFont",
      "type": "ev3_GetScreenFont",
      "function": "GetScreenFont",
      "category": "screen",
      "group": "Экран",
      "title": "Текущий шрифт",
      "returnType": "ScreenFont",
      "args": [],
      "description": "Возвращает выбранный шрифт экрана.",
      "notes": "Значение используется для сохранения и восстановления настройки при рисовании интерфейса.",
      "sourceSignature": "GetScreenFont()"
    },
    {
      "id": "SetScreenAutoUpdate",
      "type": "ev3_SetScreenAutoUpdate",
      "function": "SetScreenAutoUpdate",
      "category": "screen",
      "group": "Экран",
      "title": "Автообновление экрана",
      "returnType": "Void",
      "args": [
        {
          "name": "enabled",
          "key": "ENABLED",
          "label": "включено",
          "type": "Boolean",
          "default": false
        }
      ],
      "description": "Включает или отключает отправку картинки после каждой операции рисования.",
      "notes": "Пакетная отрисовка полезна для интерфейсов и анимации: пользователь видит целый готовый кадр.",
      "sourceSignature": "SetScreenAutoUpdate(enabled)"
    },
    {
      "id": "UpdateScreen",
      "type": "ev3_UpdateScreen",
      "function": "UpdateScreen",
      "category": "screen",
      "group": "Экран",
      "title": "Обновить экран",
      "returnType": "Void",
      "args": [],
      "description": "Отправляет текущую пиксельную картинку на экран кирпича или модели.",
      "notes": "Пакетная отрисовка полезна для интерфейсов и анимации: пользователь видит целый готовый кадр.",
      "sourceSignature": "UpdateScreen()"
    },
    {
      "id": "BeginScreenUpdate",
      "type": "ev3_BeginScreenUpdate",
      "function": "BeginScreenUpdate",
      "category": "screen",
      "group": "Экран",
      "title": "Начать кадр",
      "returnType": "Void",
      "args": [],
      "description": "Начинает пакет рисования без промежуточных обновлений экрана.",
      "notes": "Пакетная отрисовка полезна для интерфейсов и анимации: пользователь видит целый готовый кадр.",
      "sourceSignature": "BeginScreenUpdate()"
    },
    {
      "id": "EndScreenUpdate",
      "type": "ev3_EndScreenUpdate",
      "function": "EndScreenUpdate",
      "category": "screen",
      "group": "Экран",
      "title": "Показать кадр",
      "returnType": "Void",
      "args": [],
      "description": "Завершает пакет рисования и показывает готовую картинку.",
      "notes": "Пакетная отрисовка полезна для интерфейсов и анимации: пользователь видит целый готовый кадр.",
      "sourceSignature": "EndScreenUpdate()"
    },
    {
      "id": "ScreenInverseText",
      "type": "ev3_ScreenInverseText",
      "function": "ScreenInverseText",
      "category": "screen",
      "group": "Экран",
      "title": "Инверсный текст",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "текст",
          "type": "String",
          "default": "Привет!"
        }
      ],
      "description": "Рисует текст с обратными цветами по координатам.",
      "notes": "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен соответствовать типу аргумента.",
      "sourceSignature": "ScreenInverseText(x, y, text, ...)"
    },
    {
      "id": "ScreenTextLine",
      "type": "ev3_ScreenTextLine",
      "function": "ScreenTextLine",
      "category": "screen",
      "group": "Экран",
      "title": "Текст в строке",
      "returnType": "Void",
      "args": [
        {
          "name": "line",
          "key": "LINE",
          "label": "строка (от 0)",
          "type": "Number",
          "default": 0
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "текст",
          "type": "String",
          "default": "Привет!"
        }
      ],
      "description": "Выводит текст в строку выбранного шрифта.",
      "notes": "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен соответствовать типу аргумента. Полностью видимые строки: Normal 0–11, Small 0–13, Large 0–7, Tiny 0–15.",
      "sourceSignature": "ScreenTextLine(line, text, ...)"
    },
    {
      "id": "ScreenCenteredTextLine",
      "type": "ev3_ScreenCenteredTextLine",
      "function": "ScreenCenteredTextLine",
      "category": "screen",
      "group": "Экран",
      "title": "Текст по центру",
      "returnType": "Void",
      "args": [
        {
          "name": "line",
          "key": "LINE",
          "label": "строка (от 0)",
          "type": "Number",
          "default": 0
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "текст",
          "type": "String",
          "default": "Привет!"
        }
      ],
      "description": "Выводит текст по центру строки.",
      "notes": "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен соответствовать типу аргумента. Полностью видимые строки: Normal 0–11, Small 0–13, Large 0–7, Tiny 0–15.",
      "sourceSignature": "ScreenCenteredTextLine(line, text, ...)"
    },
    {
      "id": "ScreenBigTextLine",
      "type": "ev3_ScreenBigTextLine",
      "function": "ScreenBigTextLine",
      "category": "screen",
      "group": "Экран",
      "title": "Крупная строка",
      "returnType": "Void",
      "args": [
        {
          "name": "line",
          "key": "LINE",
          "label": "строка (от 0)",
          "type": "Number",
          "default": 0
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "текст",
          "type": "String",
          "default": "Привет!"
        }
      ],
      "description": "Выводит строку крупным шрифтом 16×16.",
      "notes": "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен соответствовать типу аргумента. Крупный шрифт: строки 0–7.",
      "sourceSignature": "ScreenBigTextLine(line, text, ...)"
    },
    {
      "id": "ScreenCenteredBigTextLine",
      "type": "ev3_ScreenCenteredBigTextLine",
      "function": "ScreenCenteredBigTextLine",
      "category": "screen",
      "group": "Экран",
      "title": "Крупно по центру",
      "returnType": "Void",
      "args": [
        {
          "name": "line",
          "key": "LINE",
          "label": "строка (от 0)",
          "type": "Number",
          "default": 0
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "текст",
          "type": "String",
          "default": "Привет!"
        }
      ],
      "description": "Выводит крупную строку по центру экрана.",
      "notes": "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен соответствовать типу аргумента. Крупный шрифт: строки 0–7.",
      "sourceSignature": "ScreenCenteredBigTextLine(line, text, ...)"
    },
    {
      "id": "ScreenInverseTextLine",
      "type": "ev3_ScreenInverseTextLine",
      "function": "ScreenInverseTextLine",
      "category": "screen",
      "group": "Экран",
      "title": "Инверсная строка",
      "returnType": "Void",
      "args": [
        {
          "name": "line",
          "key": "LINE",
          "label": "строка (от 0)",
          "type": "Number",
          "default": 0
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "текст",
          "type": "String",
          "default": "Привет!"
        }
      ],
      "description": "Выводит строку с обратными цветами.",
      "notes": "Номер строки 0 — верхняя строка. Крупный шрифт занимает больше места; формат должен соответствовать типу аргумента. Полностью видимые строки: Normal 0–11, Small 0–13, Large 0–7, Tiny 0–15.",
      "sourceSignature": "ScreenInverseTextLine(line, text, ...)"
    },
    {
      "id": "ClearScreenLine",
      "type": "ev3_ClearScreenLine",
      "function": "ClearScreenLine",
      "category": "screen",
      "group": "Экран",
      "title": "Очистить строку",
      "returnType": "Void",
      "args": [
        {
          "name": "line",
          "key": "LINE",
          "label": "строка (от 0)",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Стирает одну текстовую строку с учётом выбранного шрифта.",
      "notes": "Остальная часть картинки сохраняется. Полностью видимые строки: Normal 0–11, Small 0–13, Large 0–7, Tiny 0–15.",
      "sourceSignature": "ClearScreenLine(line)"
    },
    {
      "id": "ScrollScreen",
      "type": "ev3_ScrollScreen",
      "function": "ScrollScreen",
      "category": "screen",
      "group": "Экран",
      "title": "Прокрутить экран",
      "returnType": "Void",
      "args": [
        {
          "name": "pixels",
          "key": "PIXELS",
          "label": "пиксели",
          "type": "Number",
          "default": 8
        }
      ],
      "description": "Сдвигает пиксельную картинку вертикально, освобождённую область очищает.",
      "notes": "Единица прокрутки — пиксель, а не номер строки.",
      "sourceSignature": "ScrollScreen(pixels)"
    },
    {
      "id": "SetPixel",
      "type": "ev3_SetPixel",
      "function": "SetPixel",
      "category": "screen",
      "group": "Экран",
      "title": "Установить пиксель",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "black",
          "key": "BLACK",
          "label": "чёрный",
          "type": "Boolean",
          "default": true
        }
      ],
      "description": "Делает пиксель чёрным или белым.",
      "notes": "Картинка одинакова в модели и на кирпиче. Чтение пикселя не изменяет экран.",
      "sourceSignature": "SetPixel(x, y, black = true)"
    },
    {
      "id": "ClearPixel",
      "type": "ev3_ClearPixel",
      "function": "ClearPixel",
      "category": "screen",
      "group": "Экран",
      "title": "Стереть пиксель",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Делает выбранный пиксель белым.",
      "notes": "Картинка одинакова в модели и на кирпиче. Чтение пикселя не изменяет экран.",
      "sourceSignature": "ClearPixel(x, y)"
    },
    {
      "id": "InvertPixel",
      "type": "ev3_InvertPixel",
      "function": "InvertPixel",
      "category": "screen",
      "group": "Экран",
      "title": "Инвертировать пиксель",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Меняет белый пиксель на чёрный, а чёрный на белый.",
      "notes": "Картинка одинакова в модели и на кирпиче. Чтение пикселя не изменяет экран.",
      "sourceSignature": "InvertPixel(x, y)"
    },
    {
      "id": "GetPixel",
      "type": "ev3_GetPixel",
      "function": "GetPixel",
      "category": "screen",
      "group": "Экран",
      "title": "Прочитать пиксель",
      "returnType": "Boolean",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Читает текущее состояние пикселя из картинки экрана.",
      "notes": "Картинка одинакова в модели и на кирпиче. Чтение пикселя не изменяет экран.",
      "sourceSignature": "GetPixel(x, y)"
    },
    {
      "id": "DrawLine",
      "type": "ev3_DrawLine",
      "function": "DrawLine",
      "category": "screen",
      "group": "Экран",
      "title": "Нарисовать линию",
      "returnType": "Void",
      "args": [
        {
          "name": "x1",
          "key": "X1",
          "label": "x1",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y1",
          "key": "Y1",
          "label": "y1",
          "type": "Number",
          "default": 0
        },
        {
          "name": "x2",
          "key": "X2",
          "label": "x2",
          "type": "Number",
          "default": 100
        },
        {
          "name": "y2",
          "key": "Y2",
          "label": "y2",
          "type": "Number",
          "default": 60
        }
      ],
      "description": "Рисует чёрный контур фигуры.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "DrawLine(x1, y1, x2, y2)"
    },
    {
      "id": "EraseLine",
      "type": "ev3_EraseLine",
      "function": "EraseLine",
      "category": "screen",
      "group": "Экран",
      "title": "Стереть линию",
      "returnType": "Void",
      "args": [
        {
          "name": "x1",
          "key": "X1",
          "label": "x1",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y1",
          "key": "Y1",
          "label": "y1",
          "type": "Number",
          "default": 0
        },
        {
          "name": "x2",
          "key": "X2",
          "label": "x2",
          "type": "Number",
          "default": 100
        },
        {
          "name": "y2",
          "key": "Y2",
          "label": "y2",
          "type": "Number",
          "default": 60
        }
      ],
      "description": "Стирает соответствующие пиксели белым.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "EraseLine(x1, y1, x2, y2)"
    },
    {
      "id": "InvertLine",
      "type": "ev3_InvertLine",
      "function": "InvertLine",
      "category": "screen",
      "group": "Экран",
      "title": "Инвертировать линию",
      "returnType": "Void",
      "args": [
        {
          "name": "x1",
          "key": "X1",
          "label": "x1",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y1",
          "key": "Y1",
          "label": "y1",
          "type": "Number",
          "default": 0
        },
        {
          "name": "x2",
          "key": "X2",
          "label": "x2",
          "type": "Number",
          "default": 100
        },
        {
          "name": "y2",
          "key": "Y2",
          "label": "y2",
          "type": "Number",
          "default": 60
        }
      ],
      "description": "Меняет цвета соответствующих пикселей на противоположные.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "InvertLine(x1, y1, x2, y2)"
    },
    {
      "id": "DrawRect",
      "type": "ev3_DrawRect",
      "function": "DrawRect",
      "category": "screen",
      "group": "Экран",
      "title": "Нарисовать прямоугольник",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "width",
          "key": "WIDTH",
          "label": "ширина",
          "type": "Number",
          "default": 50
        },
        {
          "name": "height",
          "key": "HEIGHT",
          "label": "высота",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Рисует чёрный контур фигуры.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "DrawRect(x, y, width, height)"
    },
    {
      "id": "FillRect",
      "type": "ev3_FillRect",
      "function": "FillRect",
      "category": "screen",
      "group": "Экран",
      "title": "Залить прямоугольник",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "width",
          "key": "WIDTH",
          "label": "ширина",
          "type": "Number",
          "default": 50
        },
        {
          "name": "height",
          "key": "HEIGHT",
          "label": "высота",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Закрашивает фигуру чёрным фигуры.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "FillRect(x, y, width, height)"
    },
    {
      "id": "EraseRect",
      "type": "ev3_EraseRect",
      "function": "EraseRect",
      "category": "screen",
      "group": "Экран",
      "title": "Стереть прямоугольник",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "width",
          "key": "WIDTH",
          "label": "ширина",
          "type": "Number",
          "default": 50
        },
        {
          "name": "height",
          "key": "HEIGHT",
          "label": "высота",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Очищает белым всю внутреннюю область фигуры, включая её границу.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "EraseRect(x, y, width, height)"
    },
    {
      "id": "InvertRect",
      "type": "ev3_InvertRect",
      "function": "InvertRect",
      "category": "screen",
      "group": "Экран",
      "title": "Инвертировать прямоугольник",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "width",
          "key": "WIDTH",
          "label": "ширина",
          "type": "Number",
          "default": 50
        },
        {
          "name": "height",
          "key": "HEIGHT",
          "label": "высота",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Инвертирует все пиксели внутри фигуры, включая её границу: чёрные становятся белыми и наоборот.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "InvertRect(x, y, width, height)"
    },
    {
      "id": "DrawEllipse",
      "type": "ev3_DrawEllipse",
      "function": "DrawEllipse",
      "category": "screen",
      "group": "Экран",
      "title": "Нарисовать эллипс",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "width",
          "key": "WIDTH",
          "label": "ширина",
          "type": "Number",
          "default": 50
        },
        {
          "name": "height",
          "key": "HEIGHT",
          "label": "высота",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Рисует чёрный контур фигуры.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "DrawEllipse(x, y, width, height)"
    },
    {
      "id": "FillEllipse",
      "type": "ev3_FillEllipse",
      "function": "FillEllipse",
      "category": "screen",
      "group": "Экран",
      "title": "Залить эллипс",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "width",
          "key": "WIDTH",
          "label": "ширина",
          "type": "Number",
          "default": 50
        },
        {
          "name": "height",
          "key": "HEIGHT",
          "label": "высота",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Закрашивает фигуру чёрным фигуры.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "FillEllipse(x, y, width, height)"
    },
    {
      "id": "EraseEllipse",
      "type": "ev3_EraseEllipse",
      "function": "EraseEllipse",
      "category": "screen",
      "group": "Экран",
      "title": "Стереть эллипс",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "width",
          "key": "WIDTH",
          "label": "ширина",
          "type": "Number",
          "default": 50
        },
        {
          "name": "height",
          "key": "HEIGHT",
          "label": "высота",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Очищает белым всю внутреннюю область фигуры, включая её границу.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "EraseEllipse(x, y, width, height)"
    },
    {
      "id": "InvertEllipse",
      "type": "ev3_InvertEllipse",
      "function": "InvertEllipse",
      "category": "screen",
      "group": "Экран",
      "title": "Инвертировать эллипс",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "width",
          "key": "WIDTH",
          "label": "ширина",
          "type": "Number",
          "default": 50
        },
        {
          "name": "height",
          "key": "HEIGHT",
          "label": "высота",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Инвертирует все пиксели внутри фигуры, включая её границу: чёрные становятся белыми и наоборот.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "InvertEllipse(x, y, width, height)"
    },
    {
      "id": "DrawCircle",
      "type": "ev3_DrawCircle",
      "function": "DrawCircle",
      "category": "screen",
      "group": "Экран",
      "title": "Нарисовать круг",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "radius",
          "key": "RADIUS",
          "label": "радиус",
          "type": "Number",
          "default": 15
        }
      ],
      "description": "Рисует чёрный контур фигуры.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "DrawCircle(x, y, radius)"
    },
    {
      "id": "FillCircle",
      "type": "ev3_FillCircle",
      "function": "FillCircle",
      "category": "screen",
      "group": "Экран",
      "title": "Залить круг",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "radius",
          "key": "RADIUS",
          "label": "радиус",
          "type": "Number",
          "default": 15
        }
      ],
      "description": "Закрашивает фигуру чёрным фигуры.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "FillCircle(x, y, radius)"
    },
    {
      "id": "EraseCircle",
      "type": "ev3_EraseCircle",
      "function": "EraseCircle",
      "category": "screen",
      "group": "Экран",
      "title": "Стереть круг",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "radius",
          "key": "RADIUS",
          "label": "радиус",
          "type": "Number",
          "default": 15
        }
      ],
      "description": "Очищает белым всю внутреннюю область фигуры, включая её границу.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "EraseCircle(x, y, radius)"
    },
    {
      "id": "InvertCircle",
      "type": "ev3_InvertCircle",
      "function": "InvertCircle",
      "category": "screen",
      "group": "Экран",
      "title": "Инвертировать круг",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "radius",
          "key": "RADIUS",
          "label": "радиус",
          "type": "Number",
          "default": 15
        }
      ],
      "description": "Инвертирует все пиксели внутри фигуры, включая её границу: чёрные становятся белыми и наоборот.",
      "notes": "Начало координат — левый верхний угол. Изображение обрезается границами 178×128. Размеры задаются в пикселях, не миллиметрах.",
      "sourceSignature": "InvertCircle(x, y, radius)"
    },
    {
      "id": "DrawImage",
      "type": "ev3_DrawImage",
      "function": "DrawImage",
      "category": "screen",
      "group": "Экран",
      "title": "Нарисовать изображение",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "path",
          "key": "PATH",
          "label": "файл",
          "type": "String",
          "default": "data.txt"
        },
        {
          "name": "inverted",
          "key": "INVERTED",
          "label": "инверсия",
          "type": "Boolean",
          "default": false
        }
      ],
      "description": "Рисует изображение из файла проекта в монохромном виде.",
      "notes": "Добавь файл в ресурсы проекта. PNG может быть преобразован приложением в .ev3img; произвольный формат не читается автоматически.",
      "sourceSignature": "DrawImage(x, y, path, inverted = false)"
    },
    {
      "id": "DrawIcon",
      "type": "ev3_DrawIcon",
      "function": "DrawIcon",
      "category": "screen",
      "group": "Экран",
      "title": "Нарисовать значок",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        },
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "icon",
          "key": "ICON",
          "label": "значок",
          "type": "ScreenIcon",
          "default": "ScreenIcon::Info"
        },
        {
          "name": "size",
          "key": "SIZE",
          "label": "размер",
          "type": "Number",
          "default": 16
        }
      ],
      "description": "Рисует один из встроенных значков без внешнего файла.",
      "notes": "Значки рисуются в общем пиксельном буфере, поэтому их можно стирать, читать и инвертировать.",
      "sourceSignature": "DrawIcon(x, y, icon, size = 16)"
    },
    {
      "id": "GetButtonPressCount",
      "type": "ev3_GetButtonPressCount",
      "function": "GetButtonPressCount",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Число нажатий",
      "returnType": "Number",
      "args": [
        {
          "name": "button",
          "key": "BUTTON",
          "label": "кнопка",
          "type": "BrickButton",
          "default": "Enter"
        },
        {
          "name": "reset",
          "key": "RESET",
          "label": "сбросить счётчик",
          "type": "Boolean",
          "default": false
        }
      ],
      "description": "Читает накопленный счётчик событий выбранной кнопки кирпича.",
      "notes": "Удерживание кнопки и новое нажатие — разные вещи. Для текущего состояния используй ButtonPressed.",
      "sourceSignature": "GetButtonPressCount(button, reset = false)"
    },
    {
      "id": "GetButtonReleaseCount",
      "type": "ev3_GetButtonReleaseCount",
      "function": "GetButtonReleaseCount",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Число отпусканий",
      "returnType": "Number",
      "args": [
        {
          "name": "button",
          "key": "BUTTON",
          "label": "кнопка",
          "type": "BrickButton",
          "default": "Enter"
        },
        {
          "name": "reset",
          "key": "RESET",
          "label": "сбросить счётчик",
          "type": "Boolean",
          "default": false
        }
      ],
      "description": "Читает накопленный счётчик событий выбранной кнопки кирпича.",
      "notes": "Удерживание кнопки и новое нажатие — разные вещи. Для текущего состояния используй ButtonPressed.",
      "sourceSignature": "GetButtonReleaseCount(button, reset = false)"
    },
    {
      "id": "WaitForButtonPress",
      "type": "ev3_WaitForButtonPress",
      "function": "WaitForButtonPress",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Дождаться нажатия кнопки",
      "returnType": "BrickButton",
      "args": [
        {
          "name": "mask",
          "key": "MASK",
          "label": "кнопка",
          "type": "Number",
          "default": 63,
          "editor": "buttonMask"
        }
      ],
      "description": "Ждёт нажатия одной из выбранных кнопок кирпича.",
      "notes": "Ожидание уступает выполнение другим задачам и реагирует на запрос завершения программы.",
      "sourceSignature": "WaitForButtonPress(mask = 63)"
    },
    {
      "id": "WaitForButtonRelease",
      "type": "ev3_WaitForButtonRelease",
      "function": "WaitForButtonRelease",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Дождаться отпускания кнопки",
      "returnType": "Void",
      "args": [
        {
          "name": "button",
          "key": "BUTTON",
          "label": "кнопка",
          "type": "BrickButton",
          "default": "Enter"
        }
      ],
      "description": "Ждёт, пока выбранная кнопка будет отпущена.",
      "notes": "Полезно перед повторной обработкой Enter: удерживание не должно считаться новым нажатием.",
      "sourceSignature": "WaitForButtonRelease(button)"
    },
    {
      "id": "ClearButtonEvents",
      "type": "ev3_ClearButtonEvents",
      "function": "ClearButtonEvents",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Очистить события кнопок",
      "returnType": "Void",
      "args": [],
      "description": "Удаляет накопленные события и обнуляет счётчики кнопок.",
      "notes": "Очистка истории не меняет физическое состояние удерживаемой кнопки.",
      "sourceSignature": "ClearButtonEvents()"
    },
    {
      "id": "GenerateButtonPress",
      "type": "ev3_GenerateButtonPress",
      "function": "GenerateButtonPress",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Создать нажатие",
      "returnType": "Void",
      "args": [
        {
          "name": "button",
          "key": "BUTTON",
          "label": "кнопка",
          "type": "BrickButton",
          "default": "Enter"
        }
      ],
      "description": "Создаёт программное событие выбранной кнопки для проверки интерфейса.",
      "notes": "Программное событие предназначено для интерфейса программы, а не для управления системным меню прошивки.",
      "sourceSignature": "GenerateButtonPress(button)"
    },
    {
      "id": "GenerateButtonRelease",
      "type": "ev3_GenerateButtonRelease",
      "function": "GenerateButtonRelease",
      "category": "brick",
      "group": "Кнопки и свет",
      "title": "Создать отпускание",
      "returnType": "Void",
      "args": [
        {
          "name": "button",
          "key": "BUTTON",
          "label": "кнопка",
          "type": "BrickButton",
          "default": "Enter"
        }
      ],
      "description": "Создаёт программное событие выбранной кнопки для проверки интерфейса.",
      "notes": "Программное событие предназначено для интерфейса программы, а не для управления системным меню прошивки.",
      "sourceSignature": "GenerateButtonRelease(button)"
    },
    {
      "id": "SetSoundVolume",
      "type": "ev3_SetSoundVolume",
      "function": "SetSoundVolume",
      "category": "sound",
      "group": "Звук",
      "title": "Задать громкость",
      "returnType": "Void",
      "args": [
        {
          "name": "volume",
          "key": "VOLUME",
          "label": "громкость, %",
          "type": "Number",
          "default": 50
        }
      ],
      "description": "Устанавливает громкость по умолчанию.",
      "notes": "Громкость 0 отключает звук.",
      "sourceSignature": "SetSoundVolume(volume)"
    },
    {
      "id": "GetSoundVolume",
      "type": "ev3_GetSoundVolume",
      "function": "GetSoundVolume",
      "category": "sound",
      "group": "Звук",
      "title": "Прочитать громкость",
      "returnType": "Number",
      "args": [],
      "description": "Читает громкость по умолчанию.",
      "notes": "Значение относится к звуку этой программы.",
      "sourceSignature": "GetSoundVolume()"
    },
    {
      "id": "PlaySoundFile",
      "type": "ev3_PlaySoundFile",
      "function": "PlaySoundFile",
      "category": "sound",
      "group": "Звук",
      "title": "Воспроизвести звуковой файл",
      "returnType": "Void",
      "args": [
        {
          "name": "path",
          "key": "PATH",
          "label": "файл",
          "type": "String",
          "default": "sound.wav"
        },
        {
          "name": "wait",
          "key": "WAIT",
          "label": "ждать завершения",
          "type": "Boolean",
          "default": false
        }
      ],
      "description": "Запускает звуковой ресурс проекта. При wait = false текущая задача сразу продолжает выполнение; при wait = true ждёт окончания звука.",
      "notes": "Добавь файл звука в ресурсы проекта. Переносимый пример sound.wav — несжатый моно PCM WAV 8000 Гц, 8 бит. Модель также воспроизводит PCM WAV 8/16 бит (моно или стерео) и RSF/RSO (PCM или ADPCM). Приложение преобразует поддерживаемые WAV и RSF/RSO (PCM или ADPCM) в моно PCM WAV 8000 Гц для кирпича. Без подготовленного ресурса аппаратный модуль принимает моно PCM WAV 8000 Гц (8/16 бит) или несжатый RSF 8000 Гц; MP3 не поддерживается. Команда заменяет текущий звук, но не очищает очередь QueueTone.",
      "sourceSignature": "PlaySoundFile(path, wait = false)"
    },
    {
      "id": "StopSound",
      "type": "ev3_StopSound",
      "function": "StopSound",
      "category": "sound",
      "group": "Звук",
      "title": "Остановить звук",
      "returnType": "Void",
      "args": [],
      "description": "Останавливает текущее воспроизведение и очищает очередь тонов QueueTone.",
      "notes": "Управление звуком не останавливает моторы.",
      "sourceSignature": "StopSound()"
    },
    {
      "id": "ClearSounds",
      "type": "ev3_ClearSounds",
      "function": "ClearSounds",
      "category": "sound",
      "group": "Звук",
      "title": "Очистить очередь звуков",
      "returnType": "Void",
      "args": [],
      "description": "Очищает очередь и останавливает воспроизведение звуков программы.",
      "notes": "Используй при выходе из звукового меню или перезапуске мелодии.",
      "sourceSignature": "ClearSounds()"
    },
    {
      "id": "IsSoundPlaying",
      "type": "ev3_IsSoundPlaying",
      "function": "IsSoundPlaying",
      "category": "sound",
      "group": "Звук",
      "title": "Проверить звук",
      "returnType": "Boolean",
      "args": [],
      "description": "Проверяет, воспроизводится ли сейчас тон или звуковой файл.",
      "notes": "Проверка не ждёт окончания сама по себе и не сообщает о ещё не запущенных тонах в очереди.",
      "sourceSignature": "IsSoundPlaying()"
    },
    {
      "id": "QueueTone",
      "type": "ev3_QueueTone",
      "function": "QueueTone",
      "category": "sound",
      "group": "Звук",
      "title": "Тон в очередь",
      "returnType": "Void",
      "args": [
        {
          "name": "frequency",
          "key": "FREQUENCY",
          "label": "частота, Гц",
          "type": "Number",
          "default": 440
        },
        {
          "name": "milliseconds",
          "key": "MILLISECONDS",
          "label": "время, с",
          "type": "Number",
          "default": 1,
          "unit": "seconds"
        },
        {
          "name": "volume",
          "key": "VOLUME",
          "label": "громкость, %",
          "type": "Number",
          "default": -1
        }
      ],
      "description": "Добавляет тон к очереди последовательного воспроизведения.",
      "notes": "Вызов сразу продолжает программу. Очередь играет тоны последовательно после текущего звука. StopSound и ClearSounds останавливают воспроизведение и очищают очередь. Частота: 0 (тишина) или 250–10000 Гц; длительность: 0–60 с. Значение громкости −1 использует сохранённую громкость (по умолчанию 50 %).",
      "sourceSignature": "QueueTone(frequency, milliseconds, volume = -1)"
    },
    {
      "id": "PlayImmediateTone",
      "type": "ev3_PlayImmediateTone",
      "function": "PlayImmediateTone",
      "category": "sound",
      "group": "Звук",
      "title": "Немедленный тон",
      "returnType": "Void",
      "args": [
        {
          "name": "frequency",
          "key": "FREQUENCY",
          "label": "частота, Гц",
          "type": "Number",
          "default": 440
        },
        {
          "name": "milliseconds",
          "key": "MILLISECONDS",
          "label": "время, с",
          "type": "Number",
          "default": 1,
          "unit": "seconds"
        },
        {
          "name": "volume",
          "key": "VOLUME",
          "label": "громкость, %",
          "type": "Number",
          "default": -1
        }
      ],
      "description": "Начинает тон немедленно, прерывая текущий звук и очищая очередь QueueTone. Текущая задача сразу продолжает выполнение.",
      "notes": "В EV3 Studio длительность всегда задаётся в миллисекундах; RobotC использует другую единицу для playTone. Частота: 0 (тишина) или 250–10000 Гц; длительность: 0–60 с. Значение громкости −1 использует сохранённую громкость (по умолчанию 50 %).",
      "sourceSignature": "PlayImmediateTone(frequency, milliseconds, volume = -1)"
    },
    {
      "id": "GetBatteryVoltage",
      "type": "ev3_GetBatteryVoltage",
      "function": "GetBatteryVoltage",
      "category": "brick",
      "group": "Питание",
      "title": "Напряжение аккумулятора",
      "returnType": "Number",
      "args": [],
      "description": "Читает напряжение питания кирпича.",
      "notes": "В модели используется заданное модельное значение. Реальные измерения доступны только при выполнении на кирпиче.",
      "sourceSignature": "GetBatteryVoltage()"
    },
    {
      "id": "GetBatteryCurrent",
      "type": "ev3_GetBatteryCurrent",
      "function": "GetBatteryCurrent",
      "category": "brick",
      "group": "Питание",
      "title": "Ток аккумулятора",
      "returnType": "Number",
      "args": [],
      "description": "Читает ток, потребляемый кирпичом.",
      "notes": "В модели используется заданное модельное значение. Реальные измерения доступны только при выполнении на кирпиче.",
      "sourceSignature": "GetBatteryCurrent()"
    },
    {
      "id": "GetPowerDownTimer",
      "type": "ev3_GetPowerDownTimer",
      "function": "GetPowerDownTimer",
      "category": "brick",
      "group": "Питание",
      "title": "Таймер отключения",
      "returnType": "Number",
      "args": [],
      "description": "Читает установленный интервал автоматического отключения.",
      "notes": "В модели используется заданное модельное значение. Реальные измерения доступны только при выполнении на кирпиче.",
      "sourceSignature": "GetPowerDownTimer()"
    },
    {
      "id": "SetPowerDownTimer",
      "type": "ev3_SetPowerDownTimer",
      "function": "SetPowerDownTimer",
      "category": "brick",
      "group": "Питание",
      "title": "Настроить отключение",
      "returnType": "Void",
      "args": [
        {
          "name": "minutes",
          "key": "MINUTES",
          "label": "минуты",
          "type": "Number",
          "default": 30
        }
      ],
      "description": "Настраивает интервал автоматического отключения кирпича.",
      "notes": "В модели настройка сохраняется. Управление таймером через аппаратный backend пока не подтверждено для штатной прошивки и может завершиться явной ошибкой unsupported. Это не задержка Wait.",
      "sourceSignature": "SetPowerDownTimer(minutes)"
    },
    {
      "id": "RuntimeResourcePath",
      "type": "ev3_RuntimeResourcePath",
      "function": "RuntimeResourcePath",
      "category": "files",
      "group": "Файлы",
      "title": "Путь к ресурсу проекта",
      "returnType": "String",
      "args": [
        {
          "name": "relativePath",
          "key": "RELATIVEPATH",
          "label": "ресурс",
          "type": "String",
          "default": "image.ev3img"
        }
      ],
      "description": "Возвращает переносимый путь к ресурсу текущего проекта.",
      "notes": "Добавь файл в проект, чтобы приложение скопировало его вместе с программой. Ресурсы и записываемые данные программы имеют разные каталоги.",
      "sourceSignature": "RuntimeResourcePath(relativePath)"
    },
    {
      "id": "FileDataPath",
      "type": "ev3_FileDataPath",
      "function": "FileDataPath",
      "category": "files",
      "group": "Файлы",
      "title": "Путь к файлу данных",
      "returnType": "String",
      "args": [
        {
          "name": "name",
          "key": "NAME",
          "label": "имя",
          "type": "String",
          "default": "значение"
        }
      ],
      "description": "Возвращает путь к файлу в каталоге данных текущей программы.",
      "notes": "Каталог данных модели и каталог данных на кирпиче физически различаются. Для переносимого пути используй FileDataPath и ресурсы проекта.",
      "sourceSignature": "FileDataPath(name)"
    },
    {
      "id": "FileExists",
      "type": "ev3_FileExists",
      "function": "FileExists",
      "category": "files",
      "group": "Файлы",
      "title": "Проверить файл",
      "returnType": "Boolean",
      "args": [
        {
          "name": "path",
          "key": "PATH",
          "label": "файл",
          "type": "String",
          "default": "data.txt"
        }
      ],
      "description": "Проверяет наличие файла данных.",
      "notes": "Каталог данных модели и каталог данных на кирпиче физически различаются. Для переносимого пути используй FileDataPath и ресурсы проекта.",
      "sourceSignature": "FileExists(path)"
    },
    {
      "id": "ReadTextFile",
      "type": "ev3_ReadTextFile",
      "function": "ReadTextFile",
      "category": "files",
      "group": "Файлы",
      "title": "Прочитать текстовый файл",
      "returnType": "String",
      "args": [
        {
          "name": "path",
          "key": "PATH",
          "label": "файл",
          "type": "String",
          "default": "data.txt"
        }
      ],
      "description": "Читает текстовый файл целиком.",
      "notes": "Каталог данных модели и каталог данных на кирпиче физически различаются. Для переносимого пути используй FileDataPath и ресурсы проекта.",
      "sourceSignature": "ReadTextFile(path)"
    },
    {
      "id": "WriteTextFile",
      "type": "ev3_WriteTextFile",
      "function": "WriteTextFile",
      "category": "files",
      "group": "Файлы",
      "title": "Записать в файл",
      "returnType": "Void",
      "args": [
        {
          "name": "path",
          "key": "PATH",
          "label": "файл",
          "type": "String",
          "default": "data.txt"
        },
        {
          "name": "text",
          "key": "TEXT",
          "label": "значение",
          "type": "String",
          "default": "Привет!"
        },
        {
          "name": "append",
          "key": "APPEND",
          "label": "режим записи",
          "type": "Boolean",
          "default": false,
          "editor": "fileWriteMode"
        }
      ],
      "description": "Записывает значение в файл данных программы. Вставь в поле блок чтения датчика, переменную, число или выражение. Для записи с новой строки добавь перевод строки к значению.",
      "notes": "Каталог данных модели и каталог данных на кирпиче физически различаются. Для переносимого пути используй FileDataPath и ресурсы проекта.",
      "sourceSignature": "WriteTextFile(path, text, append = false)"
    },
    {
      "id": "DegreesToRadians",
      "type": "ev3_DegreesToRadians",
      "function": "DegreesToRadians",
      "category": "math",
      "group": "Математика",
      "title": "Градусы в радианы",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "угол, °",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Переводит угол из градусов в радианы.",
      "notes": "Функция доступна из библиотеки RoboMost. В блоках Scratch sin/cos/tan используют градусы; стандартные функции std::sin/cos/tan — радианы.",
      "sourceSignature": "DegreesToRadians(value)"
    },
    {
      "id": "RadiansToDegrees",
      "type": "ev3_RadiansToDegrees",
      "function": "RadiansToDegrees",
      "category": "math",
      "group": "Математика",
      "title": "Радианы в градусы",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "угол, рад",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Переводит угол из радиан в градусы.",
      "notes": "Функция доступна из библиотеки RoboMost. В блоках Scratch sin/cos/tan используют градусы; стандартные функции std::sin/cos/tan — радианы.",
      "sourceSignature": "RadiansToDegrees(value)"
    },
    {
      "id": "SinDegrees",
      "type": "ev3_SinDegrees",
      "function": "SinDegrees",
      "category": "math",
      "group": "Математика",
      "title": "Синус в градусах",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "угол, °",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет синус угла, заданного в градусах.",
      "notes": "Функция доступна из библиотеки RoboMost. В блоках Scratch sin/cos/tan используют градусы; стандартные функции std::sin/cos/tan — радианы.",
      "sourceSignature": "SinDegrees(value)"
    },
    {
      "id": "CosDegrees",
      "type": "ev3_CosDegrees",
      "function": "CosDegrees",
      "category": "math",
      "group": "Математика",
      "title": "Косинус в градусах",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "угол, °",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет косинус угла, заданного в градусах.",
      "notes": "Функция доступна из библиотеки RoboMost. В блоках Scratch sin/cos/tan используют градусы; стандартные функции std::sin/cos/tan — радианы.",
      "sourceSignature": "CosDegrees(value)"
    },
    {
      "id": "std::sin",
      "type": "ev3_std__sin",
      "function": "std::sin",
      "category": "math",
      "group": "Математика",
      "title": "Синус (радианы)",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "угол, рад",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет синус угла в радианах.",
      "notes": "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.",
      "sourceSignature": "std::sin(value)"
    },
    {
      "id": "std::cos",
      "type": "ev3_std__cos",
      "function": "std::cos",
      "category": "math",
      "group": "Математика",
      "title": "Косинус (радианы)",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "угол, рад",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет косинус угла в радианах.",
      "notes": "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.",
      "sourceSignature": "std::cos(value)"
    },
    {
      "id": "std::tan",
      "type": "ev3_std__tan",
      "function": "std::tan",
      "category": "math",
      "group": "Математика",
      "title": "Тангенс (радианы)",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "угол, рад",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет тангенс угла в радианах.",
      "notes": "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.",
      "sourceSignature": "std::tan(value)"
    },
    {
      "id": "std::asin",
      "type": "ev3_std__asin",
      "function": "std::asin",
      "category": "math",
      "group": "Математика",
      "title": "Арксинус (радианы)",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "число",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Возвращает угол в радианах.",
      "notes": "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.",
      "sourceSignature": "std::asin(value)"
    },
    {
      "id": "std::acos",
      "type": "ev3_std__acos",
      "function": "std::acos",
      "category": "math",
      "group": "Математика",
      "title": "Арккосинус (радианы)",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "число",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Возвращает угол в радианах.",
      "notes": "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.",
      "sourceSignature": "std::acos(value)"
    },
    {
      "id": "std::atan",
      "type": "ev3_std__atan",
      "function": "std::atan",
      "category": "math",
      "group": "Математика",
      "title": "Арктангенс (радианы)",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "число",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Возвращает угол в радианах.",
      "notes": "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.",
      "sourceSignature": "std::atan(value)"
    },
    {
      "id": "std::atan2",
      "type": "ev3_std__atan2",
      "function": "std::atan2",
      "category": "math",
      "group": "Математика",
      "title": "Угол по двум координатам (радианы)",
      "returnType": "Number",
      "args": [
        {
          "name": "y",
          "key": "Y",
          "label": "y",
          "type": "Number",
          "default": 0
        },
        {
          "name": "x",
          "key": "X",
          "label": "x",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Возвращает угол направления (y, x) с учётом четверти.",
      "notes": "Добавь #include <cmath> в начало файла. Тригонометрические функции <cmath> используют радианы.",
      "sourceSignature": "std::atan2(y, x)"
    },
    {
      "id": "std::sqrt",
      "type": "ev3_std__sqrt",
      "function": "std::sqrt",
      "category": "math",
      "group": "Математика",
      "title": "Квадратный корень",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет квадратный корень неотрицательного числа.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "std::sqrt(value)"
    },
    {
      "id": "std::pow",
      "type": "ev3_std__pow",
      "function": "std::pow",
      "category": "math",
      "group": "Математика",
      "title": "Возвести в степень",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "основание",
          "type": "Number",
          "default": 0
        },
        {
          "name": "exponent",
          "key": "EXPONENT",
          "label": "показатель",
          "type": "Number",
          "default": 2
        }
      ],
      "description": "Возводит основание в степень.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "std::pow(base, exponent)"
    },
    {
      "id": "std::fabs",
      "type": "ev3_std__fabs",
      "function": "std::fabs",
      "category": "math",
      "group": "Математика",
      "title": "Модуль",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Возвращает абсолютное значение числа.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "std::fabs(value)"
    },
    {
      "id": "Sign",
      "type": "ev3_Sign",
      "function": "Sign",
      "category": "math",
      "group": "Математика",
      "title": "Знак числа",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Возвращает знак числа: −1, 0 или 1.",
      "notes": "Функция доступна из библиотеки RoboMost. В блоках Scratch sin/cos/tan используют градусы; стандартные функции std::sin/cos/tan — радианы.",
      "sourceSignature": "Sign(value)"
    },
    {
      "id": "std::floor",
      "type": "ev3_std__floor",
      "function": "std::floor",
      "category": "math",
      "group": "Математика",
      "title": "Округлить вниз",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Округляет к меньшему целому.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "std::floor(value)"
    },
    {
      "id": "std::ceil",
      "type": "ev3_std__ceil",
      "function": "std::ceil",
      "category": "math",
      "group": "Математика",
      "title": "Округлить вверх",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Округляет к большему целому.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "std::ceil(value)"
    },
    {
      "id": "round",
      "type": "ev3_round",
      "function": "::round",
      "category": "math",
      "group": "Математика",
      "title": "Округлить до целого",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Округляет к ближайшему целому, половины от нуля.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "::round(value)"
    },
    {
      "id": "std::exp",
      "type": "ev3_std__exp",
      "function": "std::exp",
      "category": "math",
      "group": "Математика",
      "title": "Экспонента",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет экспоненту.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "std::exp(value)"
    },
    {
      "id": "std::log",
      "type": "ev3_std__log",
      "function": "std::log",
      "category": "math",
      "group": "Математика",
      "title": "Натуральный логарифм",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет логарифм по основанию e.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "std::log(value)"
    },
    {
      "id": "std::log10",
      "type": "ev3_std__log10",
      "function": "std::log10",
      "category": "math",
      "group": "Математика",
      "title": "Десятичный логарифм",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "label": "значение",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Вычисляет логарифм по основанию 10.",
      "notes": "Добавь #include <cmath> в начало файла. Проверь допустимую область определения функции.",
      "sourceSignature": "std::log10(value)"
    },
    {
      "id": "std::mt19937",
      "type": "ev3_std__mt19937",
      "function": "std::mt19937",
      "category": "math",
      "group": "Математика",
      "title": "Случайные числа",
      "returnType": "Void",
      "args": [
        {
          "name": "seed",
          "key": "SEED",
          "label": "начальное число",
          "type": "Number",
          "default": 1
        }
      ],
      "description": "Создаёт стандартный воспроизводимый генератор случайных чисел.",
      "notes": "Добавь #include <random>. Одинаковое начальное значение даёт одинаковую последовательность.",
      "sourceSignature": "std::mt19937(seed)"
    },
    {
      "id": "GetSensorValues",
      "type": "ev3_GetSensorValues",
      "function": "GetSensorValues",
      "category": "sensors",
      "group": "I2C и NXT",
      "title": "Прочитать все каналы",
      "returnType": "NumberList",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Читает все значения текущего режима датчика.",
      "notes": "У неподключённого порта нет режима. Для сторонних I2C устройств настрой адрес, регистр и формат данных. В модели ИК-сикер в режимах dc/ac возвращает направление 0–9 и пять уровней сигнала 0–255; 0 означает отсутствие сигнала. Компас в режиме heading возвращает угол 0–359°. Компас и ИК-сикер пока доступны только в модели; это отдельные типы, не ИК-датчик EV3.",
      "sourceSignature": "GetSensorValues(port)",
      "sensorGroup": "Общие"
    },
    {
      "id": "GetSensorValue",
      "type": "ev3_GetSensorValue",
      "function": "GetSensorValue",
      "category": "sensors",
      "group": "I2C и NXT",
      "title": "Прочитать канал",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        },
        {
          "name": "index",
          "key": "INDEX",
          "label": "индекс канала (от 0)",
          "type": "Number",
          "default": 0
        }
      ],
      "description": "Читает один канал выбранного режима.",
      "notes": "У неподключённого порта нет режима. Для сторонних I2C устройств настрой адрес, регистр и формат данных в настройках датчика.",
      "sourceSignature": "GetSensorValue(port, index = 0)",
      "sensorGroup": "Общие"
    },
    {
      "id": "SetSensorMode",
      "type": "ev3_SetSensorMode",
      "function": "SetSensorMode",
      "category": "sensors",
      "group": "I2C и NXT",
      "title": "Выбрать режим датчика",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        },
        {
          "name": "mode",
          "key": "MODE",
          "label": "режим",
          "type": "String",
          "default": "reflected"
        }
      ],
      "description": "Выбирает один из режимов настроенного типа датчика.",
      "notes": "У неподключённого порта нет режима. Идентификаторы доступны в настройках датчика. В модели у компаса есть heading, у отдельного ИК-сикера — dc/ac. Эти два типа на настоящем кирпиче пока не поддерживаются. Режим seeker ИК-датчика EV3 относится к другому устройству.",
      "sourceSignature": "SetSensorMode(port, mode)",
      "sensorGroup": "Общие"
    },
    {
      "id": "GetSensorMode",
      "type": "ev3_GetSensorMode",
      "function": "GetSensorMode",
      "category": "sensors",
      "group": "I2C и NXT",
      "title": "Текущий режим датчика",
      "returnType": "String",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Возвращает строковый идентификатор текущего режима.",
      "notes": "У неподключённого порта нет режима. Для сторонних I2C устройств настрой адрес, регистр и формат данных в настройках датчика.",
      "sourceSignature": "GetSensorMode(port)",
      "sensorGroup": "Общие"
    },
    {
      "id": "GetTouchBumps",
      "type": "ev3_GetTouchBumps",
      "function": "GetTouchBumps",
      "category": "sensors",
      "group": "Касание",
      "title": "Счётчик касаний",
      "returnType": "Number",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Считает завершённые циклы нажатия и отпускания датчика касания.",
      "notes": "Это программный счётчик, а не отдельный электрический канал датчика. Очень короткие импульсы могут быть пропущены частотой опроса.",
      "sourceSignature": "GetTouchBumps(port)",
      "sensorGroup": "Касание"
    },
    {
      "id": "ResetTouchBumps",
      "type": "ev3_ResetTouchBumps",
      "function": "ResetTouchBumps",
      "category": "sensors",
      "group": "Касание",
      "title": "Сбросить счётчик касаний",
      "returnType": "Void",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        }
      ],
      "description": "Обнуляет накопленный счётчик завершённых касаний.",
      "notes": "Сброс не меняет физическое состояние кнопки датчика.",
      "sourceSignature": "ResetTouchBumps(port)",
      "sensorGroup": "Касание"
    },
    {
      "id": "GetIRRemoteAdvanced",
      "type": "ev3_GetIRRemoteAdvanced",
      "function": "GetIRRemoteAdvanced",
      "category": "sensors",
      "group": "Инфракрасный датчик",
      "title": "Расширенный ИК-пульт",
      "returnType": "IntList",
      "args": [
        {
          "name": "port",
          "key": "PORT",
          "label": "порт",
          "type": "SensorPort",
          "default": "S1"
        },
        {
          "name": "channel",
          "key": "CHANNEL",
          "label": "канал",
          "type": "Number",
          "default": 1
        }
      ],
      "description": "Читает сырое значение расширенного режима инфракрасного пульта.",
      "notes": "IR-REM-A возвращает сырое 16-битное значение. Для обычного кода кнопок нужного канала используй GetIRRemote.",
      "sourceSignature": "GetIRRemoteAdvanced(port, channel = 1)",
      "sensorGroup": "ИК"
    },
    {
      "id": "ScreenQuestion",
      "type": "ev3_ScreenQuestion",
      "function": "ScreenQuestion",
      "category": "screen",
      "group": "Экран",
      "title": "Вопрос с выбором",
      "returnType": "Boolean",
      "args": [
        {
          "name": "question",
          "key": "QUESTION",
          "label": "вопрос",
          "type": "String",
          "default": "Продолжить?"
        },
        {
          "name": "left",
          "key": "LEFT",
          "label": "левый ответ",
          "type": "String",
          "default": "Нет"
        },
        {
          "name": "right",
          "key": "RIGHT",
          "label": "правый ответ",
          "type": "String",
          "default": "Да"
        }
      ],
      "description": "Показывает вопрос с двумя вариантами ответа на экране кирпича и ждёт выбора кнопками.",
      "notes": "Вызов блокирует только текущую задачу и реагирует на запрос её остановки. Текст рисуется теми же растровыми шрифтами, что и остальные команды экрана.",
      "sourceSignature": "ScreenQuestion(question, left = \"Нет\", right = \"Да\")"
    },
    {
      "id": "task",
      "type": "ev3_named_task_definition",
      "function": "task",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Объявить задачу",
      "returnType": "Void",
      "args": [],
      "description": "Объявляет параллельную задачу с собственным именем. Объявление размещают вне main; сама задача начинает работу после startTask(Monitor).",
      "notes": "При сборке среда добавляет проверки остановки в обычные циклы задач и вызываемых функций. Для обмена значениями между задачами используй SharedValue; составные операции защищай мьютексом.",
      "sourceSignature": "task Monitor()",
      "visible": false
    },
    {
      "id": "startTask",
      "type": "ev3_startTask",
      "function": "startTask",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Запустить задачу по имени",
      "returnType": "Task",
      "args": [
        {
          "name": "function",
          "key": "FUNCTION",
          "label": "имя задачи",
          "type": "Identifier",
          "default": "Monitor"
        }
      ],
      "description": "Запускает ранее объявленную задачу параллельно с текущей.",
      "notes": "Повторный запуск уже работающей задачи ничего не меняет. Завершившуюся или остановленную задачу можно запустить снова. Обычная main продолжает выполнение сразу после запуска.",
      "sourceSignature": "startTask(Monitor)",
      "visible": false
    },
    {
      "id": "stopTask",
      "type": "ev3_stopTask",
      "function": "stopTask",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Остановить задачу по имени",
      "returnType": "Void",
      "args": [
        {
          "name": "function",
          "key": "FUNCTION",
          "label": "имя задачи",
          "type": "Identifier",
          "default": "Monitor"
        }
      ],
      "description": "Запрашивает остановку именованной задачи и ждёт её завершения.",
      "notes": "Остановка выполняется при очередной проверке отмены, вызове API или Wait. Произвольная блокирующая функция сторонней библиотеки может задержать остановку. Для полной остановки робота отдельно вызови StopAllMotors и StopSound.",
      "sourceSignature": "stopTask(Monitor)",
      "visible": false
    },
    {
      "id": "waitTask",
      "type": "ev3_waitTask",
      "function": "waitTask",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Дождаться задачи по имени",
      "returnType": "Void",
      "args": [
        {
          "name": "function",
          "key": "FUNCTION",
          "label": "имя задачи",
          "type": "Identifier",
          "default": "Monitor"
        }
      ],
      "description": "Приостанавливает текущую задачу до завершения именованной задачи.",
      "notes": "Если задача содержит бесконечный цикл, сначала обеспечь условие выхода или останови её. Ожидание одной задачи не приостанавливает остальные.",
      "sourceSignature": "waitTask(Monitor)",
      "visible": false
    },
    {
      "id": "taskRunning",
      "type": "ev3_taskRunning",
      "function": "taskRunning",
      "category": "tasks",
      "group": "Параллельные задачи",
      "title": "Проверить задачу по имени",
      "returnType": "Boolean",
      "args": [
        {
          "name": "function",
          "key": "FUNCTION",
          "label": "имя задачи",
          "type": "Identifier",
          "default": "Monitor"
        }
      ],
      "description": "Проверяет, продолжает ли выполняться именованная задача.",
      "notes": "Проверка не ждёт завершения. Если другие действия во время ожидания не нужны, используй waitTask.",
      "sourceSignature": "taskRunning(Monitor)",
      "visible": false
    }
  ],
  "categories": [
    {
      "id": "motors",
      "name": "Моторы",
      "colour": "#4c97ff"
    },
    {
      "id": "sensors",
      "name": "Датчики",
      "colour": "#0cb8cf"
    },
    {
      "id": "time",
      "name": "Время",
      "colour": "#ffab19"
    },
    {
      "id": "debug",
      "name": "Отладка 2D",
      "colour": "#5e80b5"
    },
    {
      "id": "screen",
      "name": "Экран",
      "colour": "#9966ff"
    },
    {
      "id": "brick",
      "name": "EV3",
      "colour": "#855cd6"
    },
    {
      "id": "sound",
      "name": "Звуки",
      "colour": "#cf63cf"
    },
    {
      "id": "tasks",
      "name": "Задачи",
      "colour": "#855cd6"
    },
    {
      "id": "communication",
      "name": "Связь",
      "colour": "#0cb8cf"
    },
    {
      "id": "files",
      "name": "Файлы",
      "colour": "#a87d45"
    },
    {
      "id": "math",
      "name": "Математика",
      "colour": "#59c059"
    }
  ],
  "sourceCatalogCount": 166
};
    const byId = Object.create(null), byType = Object.create(null);
    for (const command of data.commands) { byId[command.id] = command; byType[command.type] = command; }
    data.byId = byId; data.byType = byType;
    data.parseMotorPorts = value => {
        const input = String(value ?? '');
        const oldPair = input.includes('+') && !input.includes(',');
        const names = input.split(oldPair ? '+' : ',').map(name => name.trim());
        if (names.length > (oldPair ? 2 : 4) || new Set(names).size !== names.length ||
            !names.every(name => /^[\p{L}_][\p{L}\p{N}_]*$/u.test(name))) return null;
        return names;
    };
    return data;
});
