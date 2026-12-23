# Сторонние компоненты

## Arduino — схемы

AVR-прошивки исполняет отдельная программа `robomost-avr-helper`, основанная на simavr v1.7 (GPL-3.0-or-later). Она взаимодействует с RoboMost через поток JSON; основной процесс не линкуется с simavr. Исходники, лицензии, происхождение и описание ограничений сборки находятся в `third_party/simavr`, `cmake/Simavr.cmake` и `src/arduino/avr_helper.cpp`. Соответствующие исходники поставляются вместе с архивом разработки. Регистровые заголовки avr-libc сохраняют собственные уведомления. В помощнике отсутствует сетевой GDB; HEX читается непосредственно, без libelf.

Windows-обновление Arduino включает готовую папку `arduino-sdk`: официальный Arduino CLI 1.6.0, AVR Boards 1.8.8, соответствующие GCC/avrdude и 22 Arduino-библиотеки. Приложение проверяет комплект и готовит отдельный доступный для записи профиль пользователя. Версии, исходные архивы и контрольные суммы каждого файла записаны в `arduino-sdk/ROBOMOST_BUNDLED_SDK.json`; исходный проверенный кэш — в ранее переданном `RoboMost_Arduino_Offline_SDK.zip`. Скрипт `scripts/prepare_arduino_bundle.py` воспроизводит комплект из этого кэша без скачивания. Лицензии CLI, инструментов, ядер и библиотек сохраняются в своих каталогах. Библиотечные примеры не добавляются в меню готовых уроков. Подключение пакета для компиляции не доказывает наличие виртуальной модели его устройства.

Изображения Arduino-компонентов предоставлены владельцем проекта. Общие изображения микросхем разрезаны на отдельные PNG; происхождение, SHA-256 оригинала, область вырезания и геометрия контактов сохранены в `resources/arduino/components/manifest.json`. Исходные изображения входят в архив исходников, в `references/component_originals`. Эти сведения не присваивают сторонним изображениям новую лицензию.

## Существующая поставка

Аппаратная библиотека c4ev3 находится в `runtime/vendor/c4ev3`. Сохранены исходники, файл `LICENSE`, ссылка на upstream и идентификатор версии `UPSTREAM_COMMIT`. Лицензия upstream: GPL-2.0-or-later.

Полная Windows-поставка содержит динамические библиотеки и плагины Qt, компиляторы и средства сборки в папке приложения. Архив исходников может распространяться отдельно, без этих больших двоичных комплектов. Версии и контрольные суммы конкретной поставки записаны в `distribution-manifest.json` и `toolchains/manifest.json`.

| Компонент Windows-комплекта: сохранённые инструменты 0.4 в RoboMost 0.6 | Лицензии и сведения в поставке | Исходный проект / исходники |
|---|---|---|
| Qt 6.8.3: динамические библиотеки, платформенный плагин, SVG и другие используемые плагины | `licenses/qt/`; тексты LGPL-3.0 и GPL-3.0; сведения отдельных модулей сохраняются из Qt | [Qt 6.8.3](https://download.qt.io/archive/qt/6.8/6.8.3/single/) |
| Компилятор ПК: Qt-поставка MinGW-w64 GCC 13.1, Windows x86_64 | `toolchains/desktop/licenses/`; лицензии GCC, GCC Runtime Library Exception и уведомления MinGW-w64, winpthreads и библиотек комплекта | [Архив Qt MinGW 13.1](https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/tools_mingw1310/qt.tools.win64_mingw1310/13.1.0-202407240918mingw1310.7z), [GCC](https://gcc.gnu.org/), [MinGW-w64](https://www.mingw-w64.org/) |
| Компилятор EV3: C4EV3 GCC 8.1, Windows i686 → ARM GNU/Linux; целевая glibc 2.8 | `toolchains/licenses/COPYING*`, `GCC-RUNTIME-EXCEPTION.txt`, `GLIBC-LGPL-2.1.txt`; GCC — GPL, библиотека GCC — с применимым Runtime Library Exception, glibc — LGPL | [C4EV3 2018-05-15](https://github.com/c4ev3/C4EV3.Toolchain/releases/tag/2018-05-15), [GCC 8.1.0](https://ftp.gnu.org/gnu/gcc/gcc-8.1.0/), [glibc 2.8](https://ftp.gnu.org/gnu/glibc/) |
| GNU binutils 2.31.1 для Windows i686 → ARM GNU/Linux | `toolchains/ev3/licenses/binutils/`; GPL и применимые уведомления исходного проекта | [Исходный архив GNU binutils 2.31.1](https://ftp.gnu.org/gnu/binutils/binutils-2.31.1.tar.xz) |
| 32-разрядная `libwinpthread-1.dll` для Windows-компилятора EV3 | `toolchains/licenses/winpthreads-copyright.txt`; уведомления MinGW-w64 из Debian | [Исходный пакет MinGW-w64 в Debian](https://deb.debian.org/debian/pool/main/m/mingw-w64/) |
| CMake 3.31.6 | `licenses/cmake/Copyright.txt`, `toolchains/licenses/CMake-Copyright.txt`; BSD-3-Clause и уведомления включённых компонентов | [CMake 3.31.6](https://github.com/Kitware/CMake/releases/tag/v3.31.6) |
| Ninja 1.12.1 | `licenses/ninja/COPYING`, `toolchains/licenses/Ninja-COPYING`; Apache-2.0 | [Ninja 1.12.1](https://github.com/ninja-build/ninja/releases/tag/v1.12.1) |

В исходном Windows-архиве C4EV3 отсутствовали рабочие двоичные файлы части assembler/linker. Они заменены нативной Windows-сборкой GNU binutils 2.31.1 с целевой платформой `arm-linux-gnueabi`; параметры сборки, происхождение DLL и ссылки на исходные архивы сохранены в `toolchains/licenses/COMPONENT_SOURCES.txt`. Отладочные секции Windows-инструментов удалены для уменьшения размера; целевые ARM-заголовки и библиотеки сохраняют содержимое upstream.

Тексты лицензий и уведомления должны оставаться рядом с компонентами при переносе полной папки. Qt используется динамически. Указанные лицензии компиляторов, библиотек и прочих компонентов различаются; полные условия находятся в сохранённых файлах, а не заменяются этой таблицей.

Структурная проверка PE/DLL, запуск инструментов на Windows, статическая ARM-сборка и выполнение на настоящем EV3 отмечаются раздельно. `candidate` в manifest не означает успешный запуск Windows или проверку робота. Готовая программа выполняет локальную автоматическую проверку компилятора при первом использовании; результаты сохраняются в пользовательском кэше.

Каталог полей адаптирован из предоставленного пользователем проекта ZMROBO 5.2.5. Python runtime и импорт XML/переносимых проектов сверены с предоставленной версией 5.2.7. Происхождение runtime сохранено в `runtime/zmrobo/SOURCE.json`; сведения каталога находятся в `resources/fields/README.md`.

Готовые учебные программы и демонстрационные проекты в текущую поставку не входят. Проверочные фикстуры исходников предназначены для тестирования самой среды.

Русские подписи стандартных окон Qt обеспечиваются неизменённым каталогом `qtbase_ru.qm` из Qt 6.8.3, встроенным в приложение. Источники, контрольные суммы и исходные лицензии сохранены в `resources/translations/SOURCE.json` и `resources/translations/licenses/`.

Кириллические глифы экранного рендерера заданы вручную в `runtime/screen.cpp` и используются одинаково на ПК и EV3.

Шрифт кода JetBrains Mono NL 2.304 используется без изменений. Лицензия SIL Open Font License 1.1 находится в `resources/blocks/fonts/OFL.txt`. [Исходный выпуск JetBrains Mono 2.304](https://github.com/JetBrains/JetBrainsMono/tree/v2.304)

## Блочный редактор RoboMost 0.5.0

Основное имя приложения — `RoboMost.exe`; дополнительный `EV3Studio.exe` в текущую поставку не входит. Старый ярлык нужно направить на `RoboMost.exe`. Это не меняет версии перечисленных выше компиляторов и средств сборки: их исходные уведомления и идентификатор комплекта сохраняются.

| Новый компонент | Лицензии и сведения в поставке | Происхождение |
|---|---|---|
| Scratch Blocks и локальные справочные файлы Blockly 13.4.0 | `resources/blocks/vendor/LICENSE`: Apache-2.0; `resources/blocks/vendor/SOURCE.json`: SHA-256 конкретных файлов и источник предоставленной копии | Google / Scratch Foundation; предоставленное владельцем проекта расширение ZMROBO Блоки 4.4.3 с движком RoboCode; [Scratch Blocks](https://github.com/scratchfoundation/scratch-blocks), [Blockly](https://github.com/google/blockly). Точный upstream commit варианта Scratch Blocks в исходном архиве не указан. |
| Значки, курсоры и звуки исходного блочного интерфейса | `resources/blocks/THIRD_PARTY_NOTICES.md`, происхождение и сводные контрольные суммы каталогов в `vendor/SOURCE.json` | Предоставленные владельцем проекта каталоги `vendor/media` и `vendor/robocode-media`; файлы сохраняются без изменения. Новая лицензия сторонним материалам этим уведомлением не присваивается. |
| Microsoft WebView2 SDK 1.0.1150.38: заголовок интерфейсов и `WebView2Loader.dll` x64 | BSD-3-Clause: `resources/blocks/native/WebView2-LICENSE.txt`; версия, URL пакета и SHA-256 в `WebView2-SOURCE.json`. Исходники сохраняют те же сведения в `src/blocks/vendor/webview2/` | [Официальный пакет Microsoft.Web.WebView2 1.0.1150.38](https://www.nuget.org/packages/Microsoft.Web.WebView2/1.0.1150.38). В заголовке добавлен совместимый с MinGW выбор регистра имени `eventtoken.h`; загрузчик не изменён. |

В Windows загрузчик SDK обращается к локальной папке `web-runtime`, если она включена в поставку, либо к установленному Evergreen WebView2 Runtime. Упаковщик принимает готовый автономный Runtime через `-WebRuntimeRoot` и сохраняет все входящие в него файлы, лицензии и уведомления. Сам упаковщик ничего не скачивает и не обновляет установленные компоненты. Инструкция по необязательному дополнению находится в `resources/blocks/WEB_RUNTIME_RU.md` и рядом с готовой программой.

Microsoft WebView2 Runtime распространяется отдельно от SDK. Лицензия BSD заголовка и загрузчика не заменяет условия Microsoft для браузерного Runtime; сведения конкретного автономного дополнения, его версия и контрольные суммы сохраняются внутри `web-runtime`. Дополнительные сведения: [распространение WebView2](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution), [страница Microsoft WebView2](https://developer.microsoft.com/microsoft-edge/webview2/).

## Инструменты и Python runtime RoboMost 0.6

Версии ниже проверены по включённым файлам `SOURCE.json`, `runtime.json` и метаданным установленных пакетов. Это дополнительные компоненты к сохранённым инструментам EV3 и блочному редактору из таблиц выше.

| Компонент | Лицензия и сохранённые файлы | Происхождение |
|---|---|---|
| NBC/NXC 1.2.1.r4, `nbc.exe` | MPL-1.1: `runtime/nxt/nbc/LICENSE-MPL-1.1.txt`. Полный исходный архив `nbc-1.2.1.r4.src.tgz` находится рядом с компилятором; URL и SHA-256 обоих файлов — в `runtime/nxt/nbc/SOURCE.json` | Оригинальный неизменённый компилятор [NBC/NXC](https://bricxcc.sourceforge.net/nbc/release/index.html), выпуск 1.2.1 r4. Компилирует NXC в `.rxe`; наличие компилятора не означает реализованную передачу на NXT |
| CPython 3.13.13, Windows x64 embedded | `runtime/zmrobo/python/LICENSE.txt`: PSF License и исторические условия Python, условия Windows-сборки и уведомления включённых библиотек. Полный файл сохранён без сокращения; состав и SHA-256 — в `runtime/zmrobo/python/runtime.json` | Переносимый Python из предоставленного ZMROBO 5.2.7; [Python Software Foundation](https://www.python.org/). Этот интерпретатор также используется отдельным worker SPIKE |
| bleak 3.0.2 | MIT, Henrik Blidh: `runtime/zmrobo/python/site-packages/bleak-3.0.2.dist-info/licenses/LICENSE`; версия и License-Expression сохранены в `METADATA` | [bleak](https://github.com/hbldh/bleak), пакет в предоставленном Python-комплекте |
| pyserial 3.5 | BSD-3-Clause, Chris Liechti: `runtime/zmrobo/python/licenses/pyserial-3.5-LICENSE.txt`. SPDX-обозначение также сохранено в `site-packages/serial/__init__.py` | Полный текст взят из [тега v3.5](https://github.com/pyserial/pyserial/blob/v3.5/LICENSE.txt); URL и SHA-256 в `runtime/zmrobo/python/licenses/SOURCE.json` |
| typing_extensions 4.16.0 | PSF-2.0: `runtime/zmrobo/python/site-packages/typing_extensions-4.16.0.dist-info/licenses/LICENSE`; License-Expression в `METADATA` | [typing_extensions](https://github.com/python/typing_extensions), пакет в предоставленном Python-комплекте |
| PyWinRT 3.2.1: `winrt-runtime` и проекции Windows Runtime | MIT, Microsoft Corporation и David Lechner: `runtime/zmrobo/python/licenses/pywinrt-3.2.1-LICENSE.txt`; все входящие `winrt_*.dist-info/METADATA` сохраняют версию и License-Expression | Полный текст взят из [тега v3.2.1](https://github.com/pywinrt/pywinrt/blob/v3.2.1/LICENSE); URL и SHA-256 в `runtime/zmrobo/python/licenses/SOURCE.json` |
| Исходный Python runtime, транспорт и данные ZMROBO 5.2.7 | MIT, Copyright (c) 2024 Iofe Kirill: неизменённый исходный `runtime/zmrobo/LICENSE.md`. Происхождение файлов и список адаптаций — в `runtime/zmrobo/SOURCE.json` | Предоставленное владельцем проекта расширение ZMROBO 5.2.7. Его MIT-лицензия не заменяет отдельные лицензии включённых сторонних компонентов |

В состав PyWinRT входят `winrt-runtime`, Windows.Devices.Bluetooth, Windows.Devices.Bluetooth.Advertisement, Windows.Devices.Bluetooth.GenericAttributeProfile, Windows.Devices.Enumeration, Windows.Devices.Radios, Windows.Foundation, Windows.Foundation.Collections и Windows.Storage.Streams версии 3.2.1. Полные тексты лицензий pyserial и PyWinRT добавлены рядом с runtime, поскольку предоставленные wheel-пакеты содержали обозначения лицензий, но не отдельные полные тексты. Лицензии bleak и typing_extensions сохранены в исходных каталогах пакетов.

`runtime/spike/api.py` и worker SPIKE — собственный адаптер RoboMost для общей 2D-модели. Он не является дистрибутивом прошивки LEGO или MicroPython; ссылки на использованную документацию и границы API находятся в `runtime/spike/SOURCE.json`. Изображения контроллеров, датчиков и конструкций происходят из предоставленных владельцем проекта изображений и моделей Studio; эта сводка не присваивает им новую стороннюю лицензию.
В `runtime/spike/compiler` входят части Pybricks Dev Tools 2.3.2 (MIT), MicroPython mpy-cross и его обёртки из пакетов mpy-cross-v5/v6 1.1.2 для Windows x64 и Linux x64. Лицензия и авторы Pybricks сохранены в `common/pybricksdev-2.3.2.dist-info/licenses/`, лицензия MicroPython — в `MICROPYTHON-LICENSE.txt`. `compile.py` адаптирован для переносимого запуска из RoboMost и имён файлов с пробелами и точками. [Pybricks Dev Tools](https://pypi.org/project/pybricksdev/2.3.2/), [MicroPython](https://github.com/micropython/micropython).

Тексты лицензий, сведения об источниках и исходный архив NBC сохраняются вместе с полной распространяемой папкой. Обозначения торговых марок относятся к их владельцам; RoboMost не заявляет официальное одобрение изготовителей конструкторов.


## NXT USB preparation additions

NeXTTool, copyright John Hansen, is included unmodified from https://bricxcc.sourceforge.net/nexttool.zip . Documentation: https://bricxcc.sourceforge.net/nexttool_docs.html . BricxCC source: https://sourceforge.net/p/bricxcc/code/HEAD/tree/ .

Enhanced NBC/NXC firmware 1.32 and legacy 1.07 are included unmodified from https://bricxcc.sourceforge.net/lms_arm_nbcnxc.zip . Authors include John Hansen, Nicolas Schodet and Mindsensors contributors; upstream firmware and source information: https://bricxcc.sourceforge.net/firmware.html , https://sourceforge.net/p/mindboards/code/HEAD/tree/ .

LEGO NXT USB Driver x64 installer and its original CAB files are preserved from the driver download offered by https://www.robotc.net/ . This remains third-party LEGO software with its original installer and license acceptance; it is not a RoboMost-authored driver. Exact source URLs and SHA256 are recorded in runtime/nxt/PROVENANCE.json.

## 3D-модель ZMROBO

Код, модели и поля из предоставленных исходников расширения ZMROBO 6.1.3. Three.js 0.180.0 и cannon-es 0.20.0 входят в готовый локальный JS-комплект. Уведомления о лицензиях — в `docs/ZMROBO_3D_THIRD_PARTY.md`, `runtime/zmrobo3d/ZMROBO-LICENSE.md` и `resources/simulator3d/compiler/vendor/LICENSE`. Node.js 24.11.1 x64 для Windows находится в `runtime/zmrobo3d/node` вместе с лицензией.

Физические модели LEGO построены из предоставленных Studio-файлов. Для недостающих деталей использована стандартная библиотека LDraw. Лицензии библиотеки и сведения об источниках находятся в resources/simulator3d/lego-ev3/licenses. Превью получены отрисовкой моделей RoboMost.

## Виртуальные ИИ-камеры

Симуляция камер BE-1743 и BE-1756 перенесена из ZMROBO 6.1.6. Исходный код доступен на условиях MIT, текст лицензии находится в `runtime/zmrobo3d/ZMROBO-LICENSE.md`.

Карточки QR создаёт QR Code Generator for JavaScript 2.0.4, Copyright (c) 2009 Kazuhiko Arase. Текст лицензии MIT находится в `licenses/qrcode-generator/LICENSE.txt`. QR Code является товарным знаком DENSO WAVE INCORPORATED. Рисунки AprilTag 36h11 получены из словаря OpenCV `DICT_APRILTAG_36h11`. Для работы симулятора OpenCV не требуется. [Исходники QR Code Generator](https://github.com/kazuhikoarase/qrcode-generator)
