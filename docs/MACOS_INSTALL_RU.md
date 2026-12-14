# Сборка RoboMost 1.0.0 для macOS

Собирай из тех же исходников, что и Windows и Linux. Для каждой архитектуры нужен macOS с Xcode Command Line Tools, CMake, Qt 6.8 с WebEngine Widgets и WebChannel и Python 3.12 или новее для упаковки. На Apple Silicon сборка идёт с `arm64`, на Intel — с `x86_64`. Минимальная версия macOS зависит от собранного приложения и вложенных инструментов. Упаковщик переносит максимальное значение из их заголовков в `Info.plist`.

```sh
python3 scripts/restore-resources.py
cmake -S . -B build-macos -DCMAKE_PREFIX_PATH="$qt" \
  -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0
cmake --build build-macos --config Release --target EV3Studio
```

Для упаковки понадобятся распакованные Node.js с `bin/node` и `LICENSE`, переносимый Python со своим стандартным набором модулей и лицензией, пакеты `pyserial` и `bleak` с зависимостями для macOS, оба компилятора SPIKE `mpy_cross_v5` и `mpy_cross_v6` и Arduino SDK подходящей архитектуры. Установленные через `pip --target` пакеты Python и SPIKE передаются отдельными каталогами. Используй проверенные пакеты для выбранного Mac, а не двоичные файлы из сборок Windows или Linux.

```sh
python3 scripts/package-macos.py \
  --build build-macos --qt "$qt" --qt-licenses "$qt_licenses" \
  --node "$node" --python "$python" --python-packages "$python_packages" \
  --spike-compilers "$spike_compilers" --arduino-sdk "$arduino_sdk" \
  --output "$output"
```

Упаковщик включает общие материалы всех контроллеров, полей, схем и редакторов в один образ. Перед выпуском он проверяет архитектуры, развёртывание процесса WebEngine, подпись и запуск приложения, Python, Node.js и Arduino CLI. На Apple Silicon поставляемые Arduino AVR GCC и AVRDUDE используют Rosetta 2. Перед первой раздачей проверь запуск Python, блок-схем и 2D/3D, компиляцию Arduino и подключение реальных роботов. На macOS перепрошивка ZMROBO требует отдельной проверки и реализации обнаружения диска. Для старых программ EV3, которым нужна отдельная сборка ARM Linux, и загрузки NXT через NBC могут потребоваться дополнительные инструменты. Их можно включить через `--toolchains`, если есть проверенная сборка для этой архитектуры.

Для выдачи ученикам укажи `--sign-identity` с сертификатом Developer ID Application и `--notary-profile` с заранее настроенным профилем Apple в связке ключей. Скрипт подпишет образ, отправит его на нотаризацию и прикрепит результат. Без этих параметров образ предназначен для проверки сборки на Mac.
