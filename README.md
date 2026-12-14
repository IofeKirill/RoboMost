# RoboMost 1.0.0

Сборка для локальной проверки от 14 декабря 2026 года. Изменения накопительные. Для установленной версии 0.8.1 и поддерживаемых локальных сборок 1.0.0 используйте пакет обновления. Для чистой Windows x64 предназначен полный установщик. Порядок сборки с открытым ключом, состав комплекта сайта и восстановление описаны в [документации обновлений](docs/WINDOWS_UPDATES_RU.md).

## EV3

В каталоге tests/release/ev3 лежат пример синхронизации моторов B и C и проверка команд в скомпилированных файлах. Описание изменений и границы проверки см. в RoboMost_1.0.0_EV3_RU.md рядом с этим каталогом исходников. Для проверки стандартных программ после сборки запусти из родительского каталога следующие команды.

```sh
mkdir -p ev3-fixtures
lin/ev3_basic_tests --fixtures ev3-fixtures
python3 -B RoboMost/tests/release/ev3/check_motors.py ev3-fixtures
```

Если скомпилировать EV3_BC_Sync.bp в RoboMost, его .rbf можно передать вторым аргументом последней команды. Проверка выполняет только инструкции, нужные для этих примеров.

## Границы проекта

Здесь ведётся разработка настольного RoboMost. Для неё достаточно исходников настольного приложения. Файлы расширения VS Code не нужны. Не запрашивай их повторную загрузку и не включай их в этот проект.

Для переносимого проекта используется расширение .robomost. Программа проверяет расширение, заголовок, контрольную сумму и описание содержимого до распаковки. Отдельно можно сохранить полигон в XML. Он хранит геометрию и начальные позиции. Для переноса роботов с конструкциями и программами сохраняй весь проект.

## Что входит в снимок

Основная программа собирается через CMake. В каталоге runtime/zmrobo/e6c/boards лежат заголовки, каталоги команд, объектные файлы и сценарии компоновщика для трёх контроллеров. Каталог scripts/local-update содержит самостоятельное обновление установленной версии Windows. Инструменты сборки, установленная программа, Qt и отдельные SDK в архив исходников целиком не входят. Для сверки файлов служит SOURCE_MANIFEST.json. Результаты испытаний и список открытых вопросов находятся в каталоге проверки рядом с исходниками.

Исторические документы и сценарии создания полных установщиков относятся к предыдущим выпускам. До их отдельной доработки для 1.0.0 используй только scripts/local-update. Публикация сборки не выполнялась.

## Сборка

В Linux использовались CMake, Ninja, Qt 6, Python 3, Node.js, GCC, GNU Arm Embedded 10.3. Для части проверок нужны Playwright и Chromium. Проверки с Arduino используют переменную ROBOMOST_ARDUINO_SDK, которая указывает на каталог комплекта с инструментами AVR. Для полноценной работы встроенных веб-редакторов на Linux требуется Qt WebEngine с WebChannel. Сценарии Arduino с отдельным SDK требуют подготовленного комплекта AVR.

Команды из каталога, где распакован RoboMost, при настроенных путях поиска Qt и компиляторов

```sh
cmake -S RoboMost -B lin -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build lin
QT_QPA_PLATFORM=offscreen ctest --test-dir lin --output-on-failure
python3 -B RoboMost/tests/test_zmrobo_native.py
python3 -B RoboMost/tests/release/examples.py
QT_QPA_PLATFORM=offscreen TEST_EXE=lin/RoboMost python3 -B RoboMost/tests/release/migrate.py
python3 -B RoboMost/tests/release/diagrams.py
python3 -B RoboMost/tests/release/blocks.py
```

Переменная CHROMIUM позволяет указать путь к локальному исполняемому файлу Chromium. Тест миграции предназначен для изолированного профиля Linux. В Windows он не изолирует реестр и пользовательские документы.

Windows x64 собирался кросс-компилятором MinGW-w64 POSIX с Qt для Windows и соответствующими инструментами Qt на машине сборки. Файл windows-configure.sh рядом с этим снимком содержит команду настройки. Значения путей нужно передать через переменные окружения.

Накопительный пакет и полная установка должны содержать одинаковые файлы программы. После упаковки проверьте их распаковкой.

```sh
7z x -ounpacked RoboMost_1.0.0_Windows_x64_Update_Dec14.exe
python3 RoboMost/tests/release/checkpack.py patch 'unpacked/$PLUGINSDIR'
g++ -std=c++17 -O2 RoboMost/scripts/local-update/test_apply.cpp -o check-update
./check-update 'unpacked/$PLUGINSDIR/payload'
7z x -osetup RoboMost_1.0.0_Windows_x64_Setup.exe
python3 RoboMost/tests/release/verify_windows_payload.py packaging/ComponentPlan.json setup "$ROBOMOST_UPDATE_PUBLIC_KEY_FILE"
```

Файлы board.o уже готовы. Для повторного создания потребуется подготовленная папка Robots из RoboExp 6.1.0 с библиотеками для E7 и M6, а также GNU Arm Embedded 10.3. Команда для разработчика — python3 RoboMost/scripts/prepare-zmrobo.py /path/to/Robots. Для каждой платы собственный файл app.ld. Совместимость с физическими контроллерами ещё проверяется.

Перед внешним распространением остаются проверка условий распространения добавленных библиотек, установка на чистой Windows и поверх разных конфигураций, аппаратные испытания.
