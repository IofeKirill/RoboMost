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
    },
    {
      "id": "strings",
      "name": "Строки NXT",
      "colour": "#349897"
    },
    {
      "id": "files",
      "name": "Файлы NXT",
      "colour": "#927452"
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
      "description": "Запускает выбранные моторы NXT вперёд с заданной мощностью в процентах. Вызов сразу продолжает программу.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Запускает выбранные моторы NXT назад с заданной мощностью в процентах. Вызов сразу продолжает программу.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Останавливает выбранные моторы. Off удерживает вал, Float позволяет свободное вращение.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Останавливает выбранные моторы. Off удерживает вал, Float позволяет свободное вращение.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Ожидает поворота выбранного мотора на заданное число градусов и останавливает его.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Управляет стандартной парой выходов NXT с заданным соотношением вращения.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Управляет стандартной парой выходов NXT с заданным соотношением вращения.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Возвращает накопленный угол вала одного мотора NXT в градусах. Группы выходов не допускаются.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Возвращает заданную мощность одного мотора NXT в процентах. Группы выходов не допускаются.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Возвращает скорость одного мотора NXT в процентах. Группы выходов не допускаются.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Возвращает код состояния одного мотора NXT. Группы выходов не допускаются.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Устанавливает начало отсчёта тахометрического счётчика.    Порты OUT_A–OUT_C и их группы; мощность в процентах. Ex задаёт сброс счётчиков флагами RESET_*. Регулирование и синхронизация в 2D учебные: электрическая нагрузка и точная динамика регулятора прошивки не воспроизводятся.",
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
      "description": "Настраивает выбранный вход для чтения датчика касания NXT. Добавь сам датчик в настройках портов.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Настраивает вход для чтения датчика света NXT; параметр active включает или выключает подсветку.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
      "sourceSignature": "SetSensorLight(input, active)"
    },
    {
      "id": "SetSensorSound",
      "name": "SetSensorSound",
      "function": "SetSensorSound",
      "type": "nxt_SetSensorSound",
      "title": "Настроить датчик звука",
      "category": "sensors",
      "group": "Звук NXT",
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
      "description": "Настраивает вход для чтения датчика звука NXT; параметр db выбирает режим dB или dBA.    Громкость NXC 0–4. loop=true повторяет до StopSound. На физический блок загрузи RSO-файл; добавь его к ресурсам проекта для 2D. Воспроизведение зависит от доступного аудиоустройства; коды SoundState описывают текущее воспроизведение.",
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
      "description": "Настраивает вход NXT для низкоскоростного I²C-датчика, например ультразвукового. Параметр power включает питание 9 В.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Настраивает выбранный вход для распознавания цветов датчиком цвета NXT.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Настраивает датчик цвета NXT и включает красную подсветку на выбранном входе.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Настраивает датчик цвета NXT и включает зелёную подсветку на выбранном входе.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Настраивает датчик цвета NXT и включает синюю подсветку на выбранном входе.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Возвращает показание выбранного входа NXT в настроенном режиме. Константы IN_1…IN_4 имеют значения 0…3.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Возвращает расстояние ультразвукового датчика на выбранном входе NXT в сантиметрах.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Возвращает нормированное значение АЦП на выбранном входе NXT в диапазоне 0–1023.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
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
      "description": "Возвращает необработанное значение АЦП на выбранном входе NXT в диапазоне 0–1023.    Входы IN_1–IN_4 нумеруются от нуля в NXC. Перед чтением установи тип и режим. В 2D подключи соответствующий датчик к выбранному входу в настройках робота.",
      "sourceSignature": "SensorRaw(input)"
    },
    {
      "id": "Wait",
      "name": "Wait",
      "function": "Wait",
      "type": "nxt_Wait",
      "title": "Подождать",
      "category": "control",
      "group": "Время NXT",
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
      "description": "Приостанавливает текущую задачу NXC на заданное количество миллисекунд.    Миллисекунды с начала работы: в 2D время идёт по часам симуляции. FirstTick возвращает начальную отметку программы.",
      "sourceSignature": "Wait(milliseconds)"
    },
    {
      "id": "CurrentTick",
      "name": "CurrentTick",
      "function": "CurrentTick",
      "type": "nxt_CurrentTick",
      "title": "Время от запуска, мс",
      "category": "control",
      "group": "Время NXT",
      "returnType": "Number",
      "args": [],
      "description": "Возвращает показание системного таймера модели.    Миллисекунды с начала работы: в 2D время идёт по часам симуляции. FirstTick возвращает начальную отметку программы.",
      "sourceSignature": "CurrentTick()"
    },
    {
      "id": "Yield",
      "name": "Yield",
      "function": "Yield",
      "type": "nxt_Yield",
      "title": "Передать управление",
      "category": "control",
      "group": "Задачи NXT",
      "returnType": "Void",
      "args": [],
      "description": "Позволяет другим задачам выполнить очередной шаг.    NXC использует task, StartTask/StopTask и mutex Acquire/Release. В 2D задачи кооперативно отменяются, имеют независимые потоки; точный планировщик, приоритеты и квант времени VM не воспроизводятся. Циклы и Wait поддерживают остановку.",
      "sourceSignature": "Yield()"
    },
    {
      "id": "StopAllTasks",
      "name": "StopAllTasks",
      "function": "StopAllTasks",
      "type": "nxt_StopAllTasks",
      "title": "Завершить программу",
      "category": "control",
      "group": "Задачи NXT",
      "returnType": "Void",
      "args": [],
      "description": "Завершает все задачи этой программы NXT.    NXC использует task, StartTask/StopTask и mutex Acquire/Release. В 2D задачи кооперативно отменяются, имеют независимые потоки; точный планировщик, приоритеты и квант времени VM не воспроизводятся. Циклы и Wait поддерживают остановку.",
      "sourceSignature": "StopAllTasks()"
    },
    {
      "id": "ButtonPressed",
      "name": "ButtonPressed",
      "function": "ButtonPressed",
      "type": "nxt_ButtonPressed",
      "title": "Кнопка нажата?",
      "category": "buttons",
      "group": "Кнопки NXT",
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
      "description": "Проверяет одну из четырёх кнопок NXT: влево, вправо, центральную или выход.    BTNEXIT, BTNRIGHT, BTNLEFT, BTNCENTER. Счётчики относятся к нажатиям и отпусканиям. В 2D ButtonState передаёт текущий бит 0x80; переходные флаги прошивки не воспроизводятся.",
      "sourceSignature": "ButtonPressed(button, reset)"
    },
    {
      "id": "BatteryLevel",
      "name": "BatteryLevel",
      "function": "BatteryLevel",
      "type": "nxt_BatteryLevel",
      "title": "Напряжение, мВ",
      "category": "buttons",
      "group": "Питание NXT",
      "returnType": "Number",
      "args": [],
      "description": "Возвращает напряжение батареи в единицах NXC — милливольтах.    Время сна задаётся в минутах; 0 отключает автоматическое выключение в виртуальной модели. ResetSleepTimer сбрасывает отсчёт. PowerDown в 2D выключает моторы, звук и экран и завершает задачи; повторный запуск включает виртуальный блок.",
      "sourceSignature": "BatteryLevel()"
    },
    {
      "id": "ClearScreen",
      "name": "ClearScreen",
      "function": "ClearScreen",
      "type": "nxt_ClearScreen",
      "title": "Очистить экран",
      "category": "screen",
      "group": "Экран NXT",
      "returnType": "Void",
      "args": [],
      "description": "Очищает виртуальный экран NXT.    LCD 100×64: начало координат слева снизу. options использует DRAW_OPT_*. Размеры и радиусы в пикселях. Очистка и инверсия поддерживаются в 2D; шрифт и служебная строка могут отличаться от прошивки.",
      "sourceSignature": "ClearScreen()"
    },
    {
      "id": "TextOut",
      "name": "TextOut",
      "function": "TextOut",
      "type": "nxt_TextOut",
      "title": "Вывести текст",
      "category": "screen",
      "group": "Экран NXT",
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
      "description": "Выводит текст в системе координат NXT 100×64. LCD_LINE1 — верхняя строка.    LCD 100×64: начало координат слева снизу. options использует DRAW_OPT_*. Размеры и радиусы в пикселях. Очистка и инверсия поддерживаются в 2D; шрифт и служебная строка могут отличаться от прошивки.",
      "sourceSignature": "TextOut(x, y, text, options)"
    },
    {
      "id": "NumOut",
      "name": "NumOut",
      "function": "NumOut",
      "type": "nxt_NumOut",
      "title": "Вывести число",
      "category": "screen",
      "group": "Экран NXT",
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
      "description": "Выводит числовое значение в выбранной позиции экрана NXT.    LCD 100×64: начало координат слева снизу. options использует DRAW_OPT_*. Размеры и радиусы в пикселях. Очистка и инверсия поддерживаются в 2D; шрифт и служебная строка могут отличаться от прошивки.",
      "sourceSignature": "NumOut(x, y, number, options)"
    },
    {
      "id": "PlayTone",
      "name": "PlayTone",
      "function": "PlayTone",
      "type": "nxt_PlayTone",
      "title": "Воспроизвести тон",
      "category": "screen",
      "group": "Звук NXT",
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
      "description": "Запускает тон заданной частоты в герцах и длительности в миллисекундах. Для ожидания окончания добавь Wait с той же длительностью.    Громкость NXC 0–4. loop=true повторяет до StopSound. На физический блок загрузи RSO-файл; добавь его к ресурсам проекта для 2D. Воспроизведение зависит от доступного аудиоустройства; коды SoundState описывают текущее воспроизведение.",
      "sourceSignature": "PlayTone(frequency, duration)"
    },
    {
      "id": "atan2",
      "name": "atan2",
      "function": "atan2",
      "type": "nxt_atan2",
      "title": "Угол по двум координатам",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "y",
          "key": "Y",
          "type": "Number",
          "default": 0,
          "label": "y"
        },
        {
          "name": "x",
          "key": "X",
          "type": "Number",
          "default": 1,
          "label": "x"
        }
      ],
      "description": "Возвращает угол в радианах с учётом четверти.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "atan2(y, x)"
    },
    {
      "id": "sind",
      "name": "sind",
      "function": "sind",
      "type": "nxt_sind",
      "title": "Синус угла в градусах",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "angle",
          "key": "ANGLE",
          "type": "Number",
          "default": 30,
          "label": "angle"
        }
      ],
      "description": "В отличие от sin, принимает градусы.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "sind(x)"
    },
    {
      "id": "cosd",
      "name": "cosd",
      "function": "cosd",
      "type": "nxt_cosd",
      "title": "Косинус угла в градусах",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "angle",
          "key": "ANGLE",
          "type": "Number",
          "default": 60,
          "label": "angle"
        }
      ],
      "description": "В отличие от cos, принимает градусы.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "cosd(x)"
    },
    {
      "id": "tand",
      "name": "tand",
      "function": "tand",
      "type": "nxt_tand",
      "title": "Тангенс угла в градусах",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "angle",
          "key": "ANGLE",
          "type": "Number",
          "default": 45,
          "label": "angle"
        }
      ],
      "description": "Принимает градусы; избегай углов 90 + 180·k.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "tand(x)"
    },
    {
      "id": "asind",
      "name": "asind",
      "function": "asind",
      "type": "nxt_asind",
      "title": "Арксинус в градусах",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "type": "Number",
          "default": 0.5,
          "label": "value"
        }
      ],
      "description": "Аргумент от −1 до 1, результат в градусах.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "asind(x)"
    },
    {
      "id": "acosd",
      "name": "acosd",
      "function": "acosd",
      "type": "nxt_acosd",
      "title": "Арккосинус в градусах",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "type": "Number",
          "default": 0.5,
          "label": "value"
        }
      ],
      "description": "Аргумент от −1 до 1, результат в градусах.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "acosd(x)"
    },
    {
      "id": "atand",
      "name": "atand",
      "function": "atand",
      "type": "nxt_atand",
      "title": "Арктангенс в градусах",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "type": "Number",
          "default": 1,
          "label": "value"
        }
      ],
      "description": "Результат в градусах.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "atand(x)"
    },
    {
      "id": "atan2d",
      "name": "atan2d",
      "function": "atan2d",
      "type": "nxt_atan2d",
      "title": "Угол по координатам в градусах",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "y",
          "key": "Y",
          "type": "Number",
          "default": 1,
          "label": "y"
        },
        {
          "name": "x",
          "key": "X",
          "type": "Number",
          "default": 0,
          "label": "x"
        }
      ],
      "description": "Учитывает четверть; результат в градусах.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "atan2d(y, x)"
    },
    {
      "id": "sinh",
      "name": "sinh",
      "function": "sinh",
      "type": "nxt_sinh",
      "title": "Гиперболический синус",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "type": "Number",
          "default": 1,
          "label": "value"
        }
      ],
      "description": "Гиперболическая функция.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "sinh(x)"
    },
    {
      "id": "cosh",
      "name": "cosh",
      "function": "cosh",
      "type": "nxt_cosh",
      "title": "Гиперболический косинус",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "type": "Number",
          "default": 1,
          "label": "value"
        }
      ],
      "description": "Гиперболическая функция.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "cosh(x)"
    },
    {
      "id": "tanh",
      "name": "tanh",
      "function": "tanh",
      "type": "nxt_tanh",
      "title": "Гиперболический тангенс",
      "category": "math",
      "group": "Математика NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "value",
          "key": "VALUE",
          "type": "Number",
          "default": 1,
          "label": "value"
        }
      ],
      "description": "Гиперболическая функция.    Функция NXC над числами; тригонометрия без суффикса d использует радианы. Для расширенной математики установи Enhanced NXC 1.32. В 2D расчёт выполняется на ПК; точность округления может отличаться от VM блока.",
      "sourceSignature": "tanh(x)"
    },
    {
      "id": "Pos",
      "name": "Pos",
      "function": "Pos",
      "type": "nxt_Pos",
      "title": "Найти подстроку",
      "category": "strings",
      "group": "Строки NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "substring",
          "key": "SUBSTRING",
          "type": "String",
          "default": "XT",
          "label": "substring"
        },
        {
          "name": "text",
          "key": "TEXT",
          "type": "String",
          "default": "NXT",
          "label": "text"
        }
      ],
      "description": "Индекс первого совпадения с нуля; −1, если совпадения нет.    Строки NXC состоят из байтов; длины и индексы относятся к байтам. Для переносимых надписей на реальном LCD используй латиницу. Функции проверки регистра и символов в 2D работают с ASCII.",
      "sourceSignature": "Pos(part, value)"
    },
    {
      "id": "StrIndex",
      "name": "StrIndex",
      "function": "StrIndex",
      "type": "nxt_StrIndex",
      "title": "Прочитать байт строки",
      "category": "strings",
      "group": "Строки NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "text",
          "key": "TEXT",
          "type": "String",
          "default": "NXT",
          "label": "text"
        },
        {
          "name": "index",
          "key": "INDEX",
          "type": "Number",
          "default": 1,
          "label": "index"
        }
      ],
      "description": "Возвращает байт по индексу с нуля; 0 за концом строки. Индекс относится к байтам, не символам UTF-8.    Строки NXC состоят из байтов; длины и индексы относятся к байтам. Для переносимых надписей на реальном LCD используй латиницу. Функции проверки регистра и символов в 2D работают с ASCII.",
      "sourceSignature": "StrIndex(text, index)"
    },
    {
      "id": "StrReplace",
      "name": "StrReplace",
      "function": "StrReplace",
      "type": "nxt_StrReplace",
      "title": "Заменить участок строки",
      "category": "strings",
      "group": "Строки NXT",
      "returnType": "String",
      "args": [
        {
          "name": "text",
          "key": "TEXT",
          "type": "String",
          "default": "NXT",
          "label": "text"
        },
        {
          "name": "index",
          "key": "INDEX",
          "type": "Number",
          "default": 1,
          "label": "index"
        },
        {
          "name": "replacement",
          "key": "REPLACEMENT",
          "type": "String",
          "default": "ew",
          "label": "replacement"
        }
      ],
      "description": "Возвращает строку с заменой участка, начиная с указанного индекса.    Строки NXC состоят из байтов; длины и индексы относятся к байтам. Для переносимых надписей на реальном LCD используй латиницу. Функции проверки регистра и символов в 2D работают с ASCII.",
      "sourceSignature": "StrReplace(text, index, replacement)"
    },
    {
      "id": "atoi",
      "name": "atoi",
      "function": "atoi",
      "type": "nxt_atoi",
      "title": "Строка в целое число",
      "category": "strings",
      "group": "Строки NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "text",
          "key": "TEXT",
          "type": "String",
          "default": "123",
          "label": "text"
        }
      ],
      "description": "Преобразует начальную числовую часть строки в целое число.    Строки NXC состоят из байтов; длины и индексы относятся к байтам. Для переносимых надписей на реальном LCD используй латиницу. Функции проверки регистра и символов в 2D работают с ASCII.",
      "sourceSignature": "atoi(text)"
    },
    {
      "id": "atol",
      "name": "atol",
      "function": "atol",
      "type": "nxt_atol",
      "title": "Строка в длинное целое",
      "category": "strings",
      "group": "Строки NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "text",
          "key": "TEXT",
          "type": "String",
          "default": "123456",
          "label": "text"
        }
      ],
      "description": "Преобразует строку в 32-битное целое число.    Строки NXC состоят из байтов; длины и индексы относятся к байтам. Для переносимых надписей на реальном LCD используй латиницу. Функции проверки регистра и символов в 2D работают с ASCII.",
      "sourceSignature": "atol(text)"
    },
    {
      "id": "FreeMemory",
      "name": "FreeMemory",
      "function": "FreeMemory",
      "type": "nxt_FreeMemory",
      "title": "Свободная память файлов",
      "category": "files",
      "group": "Файлы NXT",
      "returnType": "Number",
      "args": [],
      "description": "Возвращает свободное место. В 2D отдельное хранилище на 60000 байт для данного робота.    Возвращает код загрузчика: LDR_SUCCESS при успехе, LDR_* при ошибке. Имя — латиница, цифры, точка, дефис или подчёркивание, до 19 байтов. В 2D файлы сохраняются между запусками отдельно для каждого робота и проекта: 60000 байт, до 128 файлов и 16 открытых дескрипторов. Проверяй результат открытия; закрывай файл.",
      "sourceSignature": "FreeMemory()"
    },
    {
      "id": "CloseFile",
      "name": "CloseFile",
      "function": "CloseFile",
      "type": "nxt_CloseFile",
      "title": "Закрыть файл",
      "category": "files",
      "group": "Файлы NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "handle",
          "key": "HANDLE",
          "type": "Number",
          "default": 0,
          "label": "handle"
        }
      ],
      "description": "Освобождает открытый дескриптор; код LDR_SUCCESS при успехе.    Возвращает код загрузчика: LDR_SUCCESS при успехе, LDR_* при ошибке. Имя — латиница, цифры, точка, дефис или подчёркивание, до 19 байтов. В 2D файлы сохраняются между запусками отдельно для каждого робота и проекта: 60000 байт, до 128 файлов и 16 открытых дескрипторов. Проверяй результат открытия; закрывай файл.",
      "sourceSignature": "CloseFile(handle)"
    },
    {
      "id": "DeleteFile",
      "name": "DeleteFile",
      "function": "DeleteFile",
      "type": "nxt_DeleteFile",
      "title": "Удалить файл",
      "category": "files",
      "group": "Файлы NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "filename",
          "key": "FILENAME",
          "type": "String",
          "default": "test.txt",
          "label": "filename"
        }
      ],
      "description": "Удаляет закрытый файл, освобождая его зарезервированную память.    Возвращает код загрузчика: LDR_SUCCESS при успехе, LDR_* при ошибке. Имя — латиница, цифры, точка, дефис или подчёркивание, до 19 байтов. В 2D файлы сохраняются между запусками отдельно для каждого робота и проекта: 60000 байт, до 128 файлов и 16 открытых дескрипторов. Проверяй результат открытия; закрывай файл.",
      "sourceSignature": "DeleteFile(name)"
    },
    {
      "id": "RenameFile",
      "name": "RenameFile",
      "function": "RenameFile",
      "type": "nxt_RenameFile",
      "title": "Переименовать файл",
      "category": "files",
      "group": "Файлы NXT",
      "returnType": "Number",
      "args": [
        {
          "name": "oldName",
          "key": "OLDNAME",
          "type": "String",
          "default": "test.txt",
          "label": "oldName"
        },
        {
          "name": "newName",
          "key": "NEWNAME",
          "type": "String",
          "default": "saved.txt",
          "label": "newName"
        }
      ],
      "description": "Переименовывает закрытый файл. Возвращает код ошибки при отсутствии исходного или наличии целевого файла.    Возвращает код загрузчика: LDR_SUCCESS при успехе, LDR_* при ошибке. Имя — латиница, цифры, точка, дефис или подчёркивание, до 19 байтов. В 2D файлы сохраняются между запусками отдельно для каждого робота и проекта: 60000 байт, до 128 файлов и 16 открытых дескрипторов. Проверяй результат открытия; закрывай файл.",
      "sourceSignature": "RenameFile(oldName, newName)"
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
