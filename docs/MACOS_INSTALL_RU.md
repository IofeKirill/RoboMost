# Сборка RoboMost 0.5.0 Beta для macOS

Собирай из тех же исходников, что и Windows и Linux. Для каждой архитектуры нужен macOS с Xcode Command Line Tools, CMake, Qt 6.8 с WebEngine Widgets и WebChannel и Python 3.12 или новее для упаковки. На Apple Silicon сборка идёт с `arm64`, на Intel — с `x86_64`. Минимальная версия macOS зависит от собранного приложения и вложенных инструментов. Упаковщик переносит максимальное значение из их заголовков в `Info.plist`.

```sh
cmake -S . -B build-macos -DCMAKE_PREFIX_PATH="$qt" \
  -DROBOMOST_BETA=ON -DROBOMOST_ALPHA=OFF -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0
cmake --build build-macos --config Release --target EV3Studio
```

Для упаковки понадобятся распакованные Node.js с `bin/node` и `LICENSE`, переносимый Python со своим стандартным набором модулей и лицензией, пакеты `pyserial` и `bleak` с зависимостями для macOS, оба компилятора SPIKE `mpy_cross_v5` и `mpy_cross_v6` и Arduino SDK подходящей архитектуры. Установленные через `pip --target` пакеты Python и SPIKE передаются отдельными каталогами. Используй проверенные пакеты для выбранного Mac, а не двоичные файлы из сборок Windows или Linux.

```sh
python3 scripts/package-macos.py \
  --build build-macos --channel beta --qt "$qt" --qt-licenses "$qt_licenses" \
  --node "$node" --python "$python" --python-packages "$python_packages" \
  --spike-compilers "$spike_compilers" --arduino-sdk "$arduino_sdk" \
  --output "$output"
```

В GitHub Actions открой RoboMost macOS и выбери архитектуру `arm64` для Apple Silicon, `x86_64` для Intel или `both` для двух образов. Параметр `timeout_minutes` ограничивает время на каждый образ. Готовый DMG появится в артефактах запуска.

Сценарий добавляет офлайн-комплект Arduino со всеми 26 библиотеками и компиляторы SPIKE, EV3 и NXT. Компилятор C++ для 2D входит в образ вместе с библиотеками Zig. Отдельная установка Qt, Python, Node.js и Xcode для запуска этого образа не требуется. На Apple Silicon для AVR GCC, AVRDUDE и старого ARM-компилятора EV3 нужна Rosetta 2.

Сценарий проверяет образы, подпись, запуск приложения, компиляцию Arduino для Uno/Nano/Mega, создание NXT RXE и EV3 ELF и сборку C++ для 2D. Перед раздачей проверь загрузку программ на физических контроллерах и перепрошивку NXT и ZMROBO на реальном Mac.

Для выдачи ученикам укажи `--sign-identity` с сертификатом Developer ID Application и `--notary-profile` с заранее настроенным профилем Apple в связке ключей. Скрипт подпишет образ, отправит его на нотаризацию и прикрепит результат. Без этих параметров образ предназначен для проверки сборки на Mac.
