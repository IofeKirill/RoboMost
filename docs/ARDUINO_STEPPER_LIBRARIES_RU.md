# Библиотеки шаговых двигателей Arduino

В SDK добавлены четыре библиотеки. Вместе с прежними 22 библиотеками комплект содержит 26. Архивы загружены с официального сервера Arduino, размеры и SHA-256 сверены с сохранённым `library_index.json.gz`. В SDK сохранены исходники, `library.properties` и лицензии каждого пакета. Примеры и материалы разработчиков остаются в исходных ZIP; в интерфейс приложения готовые уроки не добавляются.

| Библиотека | Закреплённая версия | Подключение |
|---|---|---|
| Arduino Stepper | 1.1.3 | Четыре входа ULN2003 для 28BYJ-48, полношаговая коммутация; простой блокирующий `step()` |
| AccelStepper | 1.64.0 | `FULL4WIRE`/`HALF4WIRE` для ULN2003; `DRIVER` для STEP/DIR-драйверов A4988, DRV8825 и TMC2210 |
| GyverStepper | 2.7.3 | `GStepper` и `GStepper2`: четыре входа, полушаг, STEP/DIR, разрешение драйвера, скорость и ускорение |
| FastAccelStepper | 2.0.1 | STEP/DIR/ENABLE, аппаратные таймеры; ограничения подходящих выводов зависят от платы |

AccelStepper закреплён в версии 1.64.0 из официального реестра Arduino. Номер в `library.properties` этого архива — `1.64`. Документация автора также описывает более новую 1.66; она не подменяет проверенную реестровую поставку.

У TMC2210 управление STEP/DIR и настройка физическими выводами. Отдельный UART/SPI-интерфейс и библиотека TMCStepper для него не требуются. Микрошаг выбирается настройкой драйвера; библиотеке передаются импульсы, а количество импульсов на оборот должно соответствовать этому режиму.

Arduino Stepper и GyverStepper используют одноимённый глобальный тип `Stepper`; это альтернативные библиотеки для отдельного скетча. Их одновременное включение в один файл не заявляется.

## Проверка

Четыре минимальных скетча успешно скомпилированы настоящим Arduino CLI 1.6.0 и AVR core 1.8.8 для Uno, классической Nano (ATmega328P) и Mega 2560: **12 успешных сборок из 12**. Для AccelStepper проверены полушаговая четырёхвходовая коммутация и STEP/DIR; для GyverStepper — `GStepper<STEPPER4WIRE_HALF>` и `GStepper2<STEPPER2WIRE>`. Для FastAccelStepper использованы STEP D9 на Uno/Nano и D6 на Mega.

В журналах есть предупреждения `unused parameter` внутри исходников Arduino core `new.cpp`; ошибок компиляции нет. Скетчи, команды и журналы находятся в `references/arduino_sdk/stepper-validation/`. Проверка компиляции не подтверждает физическое подключение, запуск Windows или электрическую модель компонентов: эти возможности проверяются отдельно.

## Воспроизведение SDK

`references/arduino_sdk/DEPENDENCIES_LOCK.json` обновлён до 26 библиотек. Четыре новых оригинальных архива находятся в `references/arduino_sdk/stepper-archives/`; их происхождение и контрольные суммы — в `STEPPER_DOWNLOADS.json`.

Чтобы воспроизвести payload из прежнего полного Offline SDK, скопируй новые ZIP в его `arduino/dependency_cache/libraries/`, а обновлённый lock — в `arduino/dependency_cache/DEPENDENCIES_LOCK.json`. Затем запусти существующий `scripts/prepare_arduino_bundle.py` с этим кэшем и пустым целевым каталогом. Обе платформы собираются без сетевых загрузок. Скрипт проверяет каждый архив по lock, сохраняет нужные исходники и лицензии и генерирует manifest.

Новые идентификаторы payload:

- Linux x64: `2819c98b04eddb3e8eeb427a79429e103b6703316138ec3b73d767ceb407cfd3`.
- Windows x64: `d13c09e025849d4ced3edca58e49029e23a0839cdc501a0a1f6bd3067b04cceb`.

Идентификатор зависит от полного содержимого payload. При обновлении приложение выбирает новый собственный кэш SDK; пользовательские библиотеки остаются в пользовательском каталоге. Python нужен только разработчику при подготовке, в конечном приложении он не требуется.

## Источники

- [Arduino Stepper](https://github.com/arduino-libraries/Stepper), LGPL-2.1-or-later.
- [AccelStepper](https://www.airspayce.com/mikem/arduino/AccelStepper/), GPLv3 либо коммерческая лицензия автора; текст поставляется в `LICENSE`.
- [GyverStepper](https://github.com/GyverLibs/GyverStepper), MIT.
- [FastAccelStepper](https://github.com/gin66/FastAccelStepper), MIT.
- [Analog Devices TMC2210](https://www.analog.com/en/products/tmc2210.html), интерфейс STEP/DIR и настройки выводами.
