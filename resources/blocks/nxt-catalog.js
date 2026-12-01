/* NXT command cards: original NXC API and firmware port enumerations. */
(function(root,factory){const api=factory();if(typeof module==='object'&&module.exports)module.exports=api;root.NXT_CATALOG=api;})(typeof globalThis!=='undefined'?globalThis:this,function(){'use strict';const data={
  "controller": "NXT",
  "language": "nxc",
  "categories": [
    {
      "id": "motors",
      "name": "Моторы NXT",
      "colour": "#e87935"
    },
    {
      "id": "sensors",
      "name": "Датчики NXT",
      "colour": "#4189ce"
    },
    {
      "id": "screen",
      "name": "Экран и звук",
      "colour": "#9265c8"
    },
    {
      "id": "control",
      "name": "Время и задачи",
      "colour": "#c75c67"
    },
    {
      "id": "buttons",
      "name": "Кнопки и питание",
      "colour": "#578f6d"
    }
  ],
  "commands": [
    {
      "id": "OnFwd",
      "name": "OnFwd",
      "function": "OnFwd",
      "type": "nxt_OnFwd",
      "title": "Вращать моторы вперёд",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "outputs",
          "key": "OUTPUTS",
          "type": "OutputPort",
          "default": "OUT_B",
          "label": "моторы"
        },
        {
          "name": "power",
          "key": "POWER",
          "type": "Number",
          "default": 30,
          "label": "мощность, %"
        }
      ],
      "description": "Запускает выбранные моторы NXT вперёд с заданной мощностью в процентах. Вызов сразу продолжает программу.",
      "sourceSignature": "OnFwd(outputs, power)"
    },
    {
      "id": "OnRev",
      "name": "OnRev",
      "function": "OnRev",
      "type": "nxt_OnRev",
      "title": "Вращать моторы назад",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "outputs",
          "key": "OUTPUTS",
          "type": "OutputPort",
          "default": "OUT_B",
          "label": "моторы"
        },
        {
          "name": "power",
          "key": "POWER",
          "type": "Number",
          "default": 30,
          "label": "мощность, %"
        }
      ],
      "description": "Запускает выбранные моторы NXT назад с заданной мощностью в процентах. Вызов сразу продолжает программу.",
      "sourceSignature": "OnRev(outputs, power)"
    },
    {
      "id": "Off",
      "name": "Off",
      "function": "Off",
      "type": "nxt_Off",
      "title": "Остановить с тормозом",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "outputs",
          "key": "OUTPUTS",
          "type": "OutputPort",
          "default": "OUT_B",
          "label": "моторы"
        }
      ],
      "description": "Останавливает выбранные моторы. Off удерживает вал, Float позволяет свободное вращение.",
      "sourceSignature": "Off(outputs)"
    },
    {
      "id": "Float",
      "name": "Float",
      "function": "Float",
      "type": "nxt_Float",
      "title": "Остановить без тормоза",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "outputs",
          "key": "OUTPUTS",
          "type": "OutputPort",
          "default": "OUT_B",
          "label": "моторы"
        }
      ],
      "description": "Останавливает выбранные моторы. Off удерживает вал, Float позволяет свободное вращение.",
      "sourceSignature": "Float(outputs)"
    },
    {
      "id": "RotateMotor",
      "name": "RotateMotor",
      "function": "RotateMotor",
      "type": "nxt_RotateMotor",
      "title": "Повернуть на угол",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "outputs",
          "key": "OUTPUTS",
          "type": "OutputPort",
          "default": "OUT_B",
          "label": "моторы"
        },
        {
          "name": "power",
          "key": "POWER",
          "type": "Number",
          "default": 30,
          "label": "мощность, %"
        },
        {
          "name": "angle",
          "key": "ANGLE",
          "type": "Number",
          "default": 90,
          "label": "угол, °"
        }
      ],
      "description": "Ожидает поворота выбранного мотора на заданное число градусов и останавливает его.",
      "sourceSignature": "RotateMotor(outputs, power, angle)"
    },
    {
      "id": "OnFwdSync",
      "name": "OnFwdSync",
      "function": "OnFwdSync",
      "type": "nxt_OnFwdSync",
      "title": "Синхронно вперёд",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "outputs",
          "key": "OUTPUTS",
          "type": "OutputPort",
          "default": "OUT_BC",
          "label": "моторы"
        },
        {
          "name": "power",
          "key": "POWER",
          "type": "Number",
          "default": 30,
          "label": "мощность, %"
        },
        {
          "name": "turn",
          "key": "TURN",
          "type": "Number",
          "default": 0,
          "label": "поворот, %"
        }
      ],
      "description": "Управляет стандартной парой выходов NXT с заданным соотношением вращения.",
      "sourceSignature": "OnFwdSync(outputs, power, turn)"
    },
    {
      "id": "OnRevSync",
      "name": "OnRevSync",
      "function": "OnRevSync",
      "type": "nxt_OnRevSync",
      "title": "Синхронно назад",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "outputs",
          "key": "OUTPUTS",
          "type": "OutputPort",
          "default": "OUT_BC",
          "label": "моторы"
        },
        {
          "name": "power",
          "key": "POWER",
          "type": "Number",
          "default": 30,
          "label": "мощность, %"
        },
        {
          "name": "turn",
          "key": "TURN",
          "type": "Number",
          "default": 0,
          "label": "поворот, %"
        }
      ],
      "description": "Управляет стандартной парой выходов NXT с заданным соотношением вращения.",
      "sourceSignature": "OnRevSync(outputs, power, turn)"
    },
    {
      "id": "MotorTachoCount",
      "name": "MotorTachoCount",
      "function": "MotorTachoCount",
      "type": "nxt_MotorTachoCount",
      "title": "Показание энкодера",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "output",
          "key": "OUTPUT",
          "type": "SingleOutputPort",
          "default": "OUT_B",
          "label": "мотор"
        }
      ],
      "description": "Возвращает накопленный угол вала одного мотора NXT в градусах. Группы выходов не допускаются.",
      "sourceSignature": "MotorTachoCount(output)"
    },
    {
      "id": "MotorPower",
      "name": "MotorPower",
      "function": "MotorPower",
      "type": "nxt_MotorPower",
      "title": "Заданная мощность",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "output",
          "key": "OUTPUT",
          "type": "SingleOutputPort",
          "default": "OUT_B",
          "label": "мотор"
        }
      ],
      "description": "Возвращает заданную мощность одного мотора NXT в процентах. Группы выходов не допускаются.",
      "sourceSignature": "MotorPower(output)"
    },
    {
      "id": "MotorActualSpeed",
      "name": "MotorActualSpeed",
      "function": "MotorActualSpeed",
      "type": "nxt_MotorActualSpeed",
      "title": "Скорость мотора, %",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "output",
          "key": "OUTPUT",
          "type": "SingleOutputPort",
          "default": "OUT_B",
          "label": "мотор"
        }
      ],
      "description": "Возвращает скорость одного мотора NXT в процентах. Группы выходов не допускаются.",
      "sourceSignature": "MotorActualSpeed(output)"
    },
    {
      "id": "MotorRunState",
      "name": "MotorRunState",
      "function": "MotorRunState",
      "type": "nxt_MotorRunState",
      "title": "Состояние мотора",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "output",
          "key": "OUTPUT",
          "type": "SingleOutputPort",
          "default": "OUT_B",
          "label": "мотор"
        }
      ],
      "description": "Возвращает код состояния одного мотора NXT. Группы выходов не допускаются.",
      "sourceSignature": "MotorRunState(output)"
    },
    {
      "id": "ResetTachoCount",
      "name": "ResetTachoCount",
      "function": "ResetTachoCount",
      "type": "nxt_ResetTachoCount",
      "title": "Обнулить энкодер",
      "category": "motors",
      "group": "Моторы NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "outputs",
          "key": "OUTPUTS",
          "type": "OutputPort",
          "default": "OUT_B",
          "label": "моторы"
        }
      ],
      "description": "Устанавливает начало отсчёта тахометрического счётчика.",
      "sourceSignature": "ResetTachoCount(outputs)"
    },
    {
      "id": "SetSensorTouch",
      "name": "SetSensorTouch",
      "function": "SetSensorTouch",
      "type": "nxt_SetSensorTouch",
      "title": "Настроить датчик касания",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Настраивает выбранный вход для чтения датчика касания NXT. Добавь сам датчик в настройках портов.",
      "sourceSignature": "SetSensorTouch(input)"
    },
    {
      "id": "SetSensorLight",
      "name": "SetSensorLight",
      "function": "SetSensorLight",
      "type": "nxt_SetSensorLight",
      "title": "Настроить датчик света",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        },
        {
          "name": "active",
          "key": "ACTIVE",
          "type": "Boolean",
          "default": true,
          "label": "подсветка"
        }
      ],
      "description": "Настраивает вход для чтения датчика света NXT; параметр active включает или выключает подсветку.",
      "sourceSignature": "SetSensorLight(input, active)"
    },
    {
      "id": "SetSensorSound",
      "name": "SetSensorSound",
      "function": "SetSensorSound",
      "type": "nxt_SetSensorSound",
      "title": "Настроить датчик звука",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        },
        {
          "name": "db",
          "key": "DB",
          "type": "Boolean",
          "default": true,
          "label": "режим dB (иначе dBA)"
        }
      ],
      "description": "Настраивает вход для чтения датчика звука NXT; параметр db выбирает режим dB или dBA.",
      "sourceSignature": "SetSensorSound(input, db)"
    },
    {
      "id": "SetSensorLowspeed",
      "name": "SetSensorLowspeed",
      "function": "SetSensorLowspeed",
      "type": "nxt_SetSensorLowspeed",
      "title": "Настроить ультразвуковой датчик",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        },
        {
          "name": "power",
          "key": "POWER",
          "type": "Boolean",
          "default": true,
          "label": "питание 9 В"
        }
      ],
      "description": "Настраивает вход NXT для низкоскоростного I²C-датчика, например ультразвукового. Параметр power включает питание 9 В.",
      "sourceSignature": "SetSensorLowspeed(input, power)"
    },
    {
      "id": "SetSensorColorFull",
      "name": "SetSensorColorFull",
      "function": "SetSensorColorFull",
      "type": "nxt_SetSensorColorFull",
      "title": "Настроить распознавание цвета",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Настраивает выбранный вход для распознавания цветов датчиком цвета NXT.",
      "sourceSignature": "SetSensorColorFull(input)"
    },
    {
      "id": "SetSensorColorRed",
      "name": "SetSensorColorRed",
      "function": "SetSensorColorRed",
      "type": "nxt_SetSensorColorRed",
      "title": "Включить красную подсветку",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Настраивает датчик цвета NXT и включает красную подсветку на выбранном входе.",
      "sourceSignature": "SetSensorColorRed(input)"
    },
    {
      "id": "SetSensorColorGreen",
      "name": "SetSensorColorGreen",
      "function": "SetSensorColorGreen",
      "type": "nxt_SetSensorColorGreen",
      "title": "Включить зелёную подсветку",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Настраивает датчик цвета NXT и включает зелёную подсветку на выбранном входе.",
      "sourceSignature": "SetSensorColorGreen(input)"
    },
    {
      "id": "SetSensorColorBlue",
      "name": "SetSensorColorBlue",
      "function": "SetSensorColorBlue",
      "type": "nxt_SetSensorColorBlue",
      "title": "Включить синюю подсветку",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Void",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Настраивает датчик цвета NXT и включает синюю подсветку на выбранном входе.",
      "sourceSignature": "SetSensorColorBlue(input)"
    },
    {
      "id": "Sensor",
      "name": "Sensor",
      "function": "Sensor",
      "type": "nxt_Sensor",
      "title": "Показание датчика",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Возвращает показание выбранного входа NXT в настроенном режиме. Константы IN_1…IN_4 имеют значения 0…3.",
      "sourceSignature": "Sensor(input)"
    },
    {
      "id": "SensorUS",
      "name": "SensorUS",
      "function": "SensorUS",
      "type": "nxt_SensorUS",
      "title": "Расстояние, см",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Возвращает расстояние ультразвукового датчика на выбранном входе NXT в сантиметрах.",
      "sourceSignature": "SensorUS(input)"
    },
    {
      "id": "SensorNormalized",
      "name": "SensorNormalized",
      "function": "SensorNormalized",
      "type": "nxt_SensorNormalized",
      "title": "Нормированное значение АЦП",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Возвращает нормированное значение АЦП на выбранном входе NXT в диапазоне 0–1023.",
      "sourceSignature": "SensorNormalized(input)"
    },
    {
      "id": "SensorRaw",
      "name": "SensorRaw",
      "function": "SensorRaw",
      "type": "nxt_SensorRaw",
      "title": "Необработанное значение АЦП",
      "category": "sensors",
      "group": "Датчики NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "input",
          "key": "INPUT",
          "type": "InputPort",
          "default": "IN_1",
          "label": "порт датчика"
        }
      ],
      "description": "Возвращает необработанное значение АЦП на выбранном входе NXT в диапазоне 0–1023.",
      "sourceSignature": "SensorRaw(input)"
    },
    {
      "id": "Wait",
      "name": "Wait",
      "function": "Wait",
      "type": "nxt_Wait",
      "title": "Подождать",
      "category": "control",
      "group": "Время и задачи",
      "returnType": "Void",
      "args": [
        {
          "name": "milliseconds",
          "key": "MILLISECONDS",
          "type": "Number",
          "default": 1000,
          "label": "время, мс"
        }
      ],
      "description": "Приостанавливает текущую задачу NXC на заданное количество миллисекунд.",
      "sourceSignature": "Wait(milliseconds)"
    },
    {
      "id": "CurrentTick",
      "name": "CurrentTick",
      "function": "CurrentTick",
      "type": "nxt_CurrentTick",
      "title": "Время от запуска, мс",
      "category": "control",
      "group": "Время и задачи",
      "returnType": "Number",
      "args": [],
      "description": "Возвращает показание системного таймера модели.",
      "sourceSignature": "CurrentTick()"
    },
    {
      "id": "Yield",
      "name": "Yield",
      "function": "Yield",
      "type": "nxt_Yield",
      "title": "Передать управление",
      "category": "control",
      "group": "Время и задачи",
      "returnType": "Void",
      "args": [],
      "description": "Позволяет другим задачам выполнить очередной шаг.",
      "sourceSignature": "Yield()"
    },
    {
      "id": "StopAllTasks",
      "name": "StopAllTasks",
      "function": "StopAllTasks",
      "type": "nxt_StopAllTasks",
      "title": "Завершить программу",
      "category": "control",
      "group": "Время и задачи",
      "returnType": "Void",
      "args": [],
      "description": "Завершает все задачи этой программы NXT.",
      "sourceSignature": "StopAllTasks()"
    },
    {
      "id": "ButtonPressed",
      "name": "ButtonPressed",
      "function": "ButtonPressed",
      "type": "nxt_ButtonPressed",
      "title": "Кнопка нажата?",
      "category": "buttons",
      "group": "Кнопки и питание",
      "returnType": "Boolean",
      "args": [
        {
          "name": "button",
          "key": "BUTTON",
          "type": "NXTButton",
          "default": "BTNCENTER",
          "label": "кнопка"
        },
        {
          "name": "reset",
          "key": "RESET",
          "type": "Boolean",
          "default": false,
          "label": "сбросить счётчик"
        }
      ],
      "description": "Проверяет одну из четырёх кнопок NXT: влево, вправо, центральную или выход.",
      "sourceSignature": "ButtonPressed(button, reset)"
    },
    {
      "id": "BatteryLevel",
      "name": "BatteryLevel",
      "function": "BatteryLevel",
      "type": "nxt_BatteryLevel",
      "title": "Напряжение, мВ",
      "category": "buttons",
      "group": "Кнопки и питание",
      "returnType": "Number",
      "args": [],
      "description": "Возвращает напряжение батареи в единицах NXC — милливольтах.",
      "sourceSignature": "BatteryLevel()"
    },
    {
      "id": "ClearScreen",
      "name": "ClearScreen",
      "function": "ClearScreen",
      "type": "nxt_ClearScreen",
      "title": "Очистить экран",
      "category": "screen",
      "group": "Экран и звук",
      "returnType": "Void",
      "args": [],
      "description": "Очищает виртуальный экран NXT.",
      "sourceSignature": "ClearScreen()"
    },
    {
      "id": "TextOut",
      "name": "TextOut",
      "function": "TextOut",
      "type": "nxt_TextOut",
      "title": "Вывести текст",
      "category": "screen",
      "group": "Экран и звук",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "type": "Number",
          "default": 0,
          "label": "X"
        },
        {
          "name": "y",
          "key": "Y",
          "type": "NXTLine",
          "default": "LCD_LINE1",
          "label": "Y или строка"
        },
        {
          "name": "text",
          "key": "TEXT",
          "type": "String",
          "default": "Hello",
          "label": "текст"
        }
      ],
      "description": "Выводит текст в системе координат NXT 100×64. LCD_LINE1 — верхняя строка.",
      "sourceSignature": "TextOut(x, y, text)"
    },
    {
      "id": "NumOut",
      "name": "NumOut",
      "function": "NumOut",
      "type": "nxt_NumOut",
      "title": "Вывести число",
      "category": "screen",
      "group": "Экран и звук",
      "returnType": "Void",
      "args": [
        {
          "name": "x",
          "key": "X",
          "type": "Number",
          "default": 0,
          "label": "X"
        },
        {
          "name": "y",
          "key": "Y",
          "type": "NXTLine",
          "default": "LCD_LINE2",
          "label": "Y или строка"
        },
        {
          "name": "value",
          "key": "VALUE",
          "type": "Number",
          "default": 0,
          "label": "число"
        }
      ],
      "description": "Выводит числовое значение в выбранной позиции экрана NXT.",
      "sourceSignature": "NumOut(x, y, value)"
    },
    {
      "id": "PlayTone",
      "name": "PlayTone",
      "function": "PlayTone",
      "type": "nxt_PlayTone",
      "title": "Воспроизвести тон",
      "category": "screen",
      "group": "Экран и звук",
      "returnType": "Number",
      "args": [
        {
          "name": "frequency",
          "key": "FREQUENCY",
          "type": "Number",
          "default": 440,
          "label": "частота, Гц"
        },
        {
          "name": "duration",
          "key": "DURATION",
          "type": "Number",
          "default": 300,
          "label": "длительность, мс"
        }
      ],
      "description": "Запускает тон заданной частоты в герцах и длительности в миллисекундах. Для ожидания окончания добавь Wait с той же длительностью.",
      "sourceSignature": "PlayTone(frequency, duration)"
    }
  ],
  "enums": {
    "OutputPort": [
      [
        "OUT_A",
        "OUT_A"
      ],
      [
        "OUT_B",
        "OUT_B"
      ],
      [
        "OUT_C",
        "OUT_C"
      ],
      [
        "OUT_AB",
        "OUT_AB"
      ],
      [
        "OUT_AC",
        "OUT_AC"
      ],
      [
        "OUT_BC",
        "OUT_BC"
      ],
      [
        "OUT_ABC",
        "OUT_ABC"
      ]
    ],
    "SingleOutputPort": [
      [
        "OUT_A",
        "OUT_A"
      ],
      [
        "OUT_B",
        "OUT_B"
      ],
      [
        "OUT_C",
        "OUT_C"
      ]
    ],
    "InputPort": [
      [
        "Порт 1",
        "IN_1"
      ],
      [
        "Порт 2",
        "IN_2"
      ],
      [
        "Порт 3",
        "IN_3"
      ],
      [
        "Порт 4",
        "IN_4"
      ]
    ],
    "NXTButton": [
      [
        "Влево",
        "BTNLEFT"
      ],
      [
        "Вправо",
        "BTNRIGHT"
      ],
      [
        "Центр",
        "BTNCENTER"
      ],
      [
        "Выход",
        "BTNEXIT"
      ]
    ],
    "NXTLine": [
      [
        "Строка 1",
        "LCD_LINE1"
      ],
      [
        "Строка 2",
        "LCD_LINE2"
      ],
      [
        "Строка 3",
        "LCD_LINE3"
      ],
      [
        "Строка 4",
        "LCD_LINE4"
      ],
      [
        "Строка 5",
        "LCD_LINE5"
      ],
      [
        "Строка 6",
        "LCD_LINE6"
      ],
      [
        "Строка 7",
        "LCD_LINE7"
      ],
      [
        "Строка 8",
        "LCD_LINE8"
      ]
    ]
  }
};data.byId=Object.fromEntries(data.commands.map(x=>[x.id,x]));return data;});
