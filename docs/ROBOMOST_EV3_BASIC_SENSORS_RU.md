# Компас HiTechnic и сторонние датчики в BASIC для EV3

1. Подключите HiTechnic NXT Compass Sensor к порту S2 на EV3.
2. Откройте «Устройства и порты» и выберите для S2 «Компас HiTechnic».
3. Загрузите программу на EV3. На экране появится курс в градусах от 0 до 359.

```basic
Include "Compass"

While 1 = 1
    heading = Compass.ReadHeading(2)
    LCD.Clear()
    LCD.Text(1, 0, 0, 0, heading)
    Program.Delay(200)
EndWhile
```

`Compass` входит в RoboMost. Строку `Include "Compass"` можно оставить в программе, перенесённой из CLEVER. Файл `HTCompass.bpi` предназначен для CLEVER, а `hitechnic-compass.h` является заголовком C/C++. RoboMost распознаёт имена `Compass` и `HTCompass` для встроенного модуля.

Для других I²C-датчиков выберите «I²C — пользовательский (NXT)» в настройках порта. По документации к датчику укажите 7-битный адрес, регистр, длину и формат ответа. В BASIC `Sensor.ReadRawValue(2, 0)` читает первый элемент ответа на S2. Нумерация элементов начинается с нуля. Выберите питание порта в свойствах датчика.
