#include "../ui/KeyboardShortcuts.h"
#include "Localization.h"
#include "MainWindow.h"
#include "InstalledComponents.h"
#include "UserPaths.h"
#include "arduino/CircuitWorkspace.h"
#include "arduino/SchematicWorkspace.h"
#include "arduino/ArduinoReference.h"
#include "arduino/ComponentReference.h"
#include "editor/CodeEditor.h"
#include "ui/Theme.h"
#include "ui/CommandBrowser.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDockWidget>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

namespace studio {
namespace {
constexpr int ArduinoCommandRole = Qt::UserRole + 2;
constexpr int ArduinoCommandSearchRole = Qt::UserRole + 63;
constexpr int ArduinoCommandCategoryRole = Qt::UserRole + 64;

const QHash<QString, QStringList> &arduinoLibraryCommands() {
    static const QHash<QString, QStringList> commands{
        {"SPI", {"SPI.begin", "SPI.beginTransaction", "SPI.transfer", "SPI.endTransaction"}},
        {"Wire", {"Wire.begin", "Wire.beginTransmission", "Wire.write", "Wire.endTransmission",
                  "Wire.requestFrom", "Wire.available", "Wire.read"}},
        {"EEPROM", {"EEPROM.read", "EEPROM.update", "EEPROM.get", "EEPROM.put"}},
        {"SoftwareSerial", {"SoftwareSerial", "SoftwareSerial.begin", "SoftwareSerial.available",
                            "SoftwareSerial.read", "SoftwareSerial.write"}},
        {"AccelStepper", {"AccelStepper", "AccelStepper.setMaxSpeed", "AccelStepper.setAcceleration",
                          "AccelStepper.setSpeed", "AccelStepper.moveTo", "AccelStepper.run",
                          "AccelStepper.runSpeed", "AccelStepper.stop", "AccelStepper.distanceToGo"}},
        {"Adafruit NeoPixel", {"Adafruit_NeoPixel", "Adafruit_NeoPixel.begin", "Adafruit_NeoPixel.setPixelColor",
                               "Adafruit_NeoPixel.setBrightness", "Adafruit_NeoPixel.clear", "Adafruit_NeoPixel.show"}},
        {"BitPack", {"BitPack", "BitPackBase.set", "BitPackBase.clear", "BitPackBase.read", "BitPackBase.write"}},
        {"EncButton", {"Button", "EncButton", "EncButton.tick", "EncButton.click", "EncButton.hold",
                       "EncButton.left", "EncButton.right"}},
        {"FastAccelStepper", {"FastAccelStepperEngine", "FastAccelStepperEngine.init", "FastAccelStepperEngine.stepperConnectToPin",
                              "FastAccelStepper.setDirectionPin", "FastAccelStepper.setSpeedInHz", "FastAccelStepper.setAcceleration",
                              "FastAccelStepper.move", "FastAccelStepper.moveTo", "FastAccelStepper.isRunning"}},
        {"FastLED", {"CFastLED.addLeds", "CFastLED.show", "CFastLED.setBrightness", "CFastLED.clear"}},
        {"GyverIO", {"SoftWire", "SoftWire.begin", "SoftWire.beginTransmission", "SoftWire.write",
                     "SoftWire.endTransmission", "SoftWire.requestFrom", "SoftWire.read"}},
        {"GyverKey", {"AnalogKey", "AnalogKey.tick", "AnalogKey.key", "MatrixKey", "MatrixKey.tick", "MatrixKey.key"}},
        {"GyverLCD", {"GyverLCD_UTF8", "GyverLCD_CORE_EXT.init", "GyverLCD_UTF8.clear",
                      "GyverLCD_UTF8.setCursor", "GyverLCD_UTF8.print"}},
        {"GyverMotor2", {"GyverMotor2", "GyverMotor2.runSpeed", "GyverMotor2.setAccel", "GyverMotor2.tick",
                         "GyverMotor2.stop", "GyverMotor2.brake"}},
        {"GyverPing", {"GPingSync", "GPingSync.ping", "GPingSync.pingRaw", "GPingSync.pingAverage"}},
        {"GyverSegment", {"Disp1637_4", "Disp1637_4.update", "Disp1637_4.setCursor", "Disp1637_4.print",
                          "Disp1637_4.clear"}},
        {"GyverShift", {"GyverShift", "GyverShift.update", "GyverShift.changed"}},
        {"GyverStepper", {"GStepper", "GStepper.tick", "GStepper.setMaxSpeed", "GStepper.setAcceleration",
                          "GStepper.setTarget", "GStepper.stop", "GStepper2", "GStepper2.tick", "GStepper2.setTarget"}},
        {"IRremote", {"IRrecv.begin", "IRrecv.decode", "IRrecv.resume", "IRsend.begin", "IRsend.sendNEC"}},
        {"Keypad", {"Keypad", "Keypad.getKey", "Keypad.isPressed", "Keypad.setDebounceTime", "Keypad.setHoldTime"}},
        {"LiquidCrystal", {"LiquidCrystal", "LiquidCrystal.begin", "LiquidCrystal.setCursor", "LiquidCrystal.write",
                           "LiquidCrystal.clear"}},
        {"LiquidCrystal I2C", {"LiquidCrystal_I2C", "LiquidCrystal_I2C.init", "LiquidCrystal_I2C.backlight",
                               "LiquidCrystal_I2C.setCursor", "LiquidCrystal_I2C.write", "LiquidCrystal_I2C.clear"}},
        {"NecDecoder", {"NecDecoder", "NecDecoder.tick", "NecDecoder.available", "NecDecoder.readAddress",
                        "NecDecoder.readCommand"}},
        {"PCF8574", {"PCF8574", "PCF8574.begin", "PCF8574.read", "PCF8574.read8", "PCF8574.write", "PCF8574.write8"}},
        {"Servo", {"Servo", "Servo.attach", "Servo.write", "Servo.read", "Servo.detach"}},
        {"ServoSmooth", {"ServoSmooth", "ServoSmooth.attach", "Smooth.setTargetDeg", "Smooth.setSpeed",
                         "Smooth.setAccel", "Smooth.tick"}},
        {"SevSeg", {"SevSeg", "SevSeg.begin", "SevSeg.setNumber", "SevSeg.setChars", "SevSeg.refreshDisplay"}},
        {"Stepper", {"Stepper", "Stepper.setSpeed", "Stepper.step"}},
        {"microLED", {"microLED", "microLED.begin", "microLED.set", "microLED.fill", "microLED.clear",
                      "microLED.setBrightness", "microLED.show"}},
        {"uButton", {"uButton", "uButton.tick", "uButtonVirt.click", "uButtonVirt.hold", "uButtonVirt.press"}}
    };
    return commands;
}

QString commandTitle(const QJsonObject &command) {
    return command.value("title").toString(command.value("name").toString());
}
QString commandInsertion(const QJsonObject &command) {
    QString text = command.value("snippet").toString();
    if (text.isEmpty()) text = command.value("example").toString(command.value("name").toString());
    text.replace(QRegularExpression(QStringLiteral("\\$\\{[0-9]+:([^}]+)\\}")), QStringLiteral("\\1"));
    text.remove(QRegularExpression(QStringLiteral("\\$\\{[0-9]+\\}|\\$[0-9]+")));
    return text;
}
QString treePath(const QTreeWidgetItem *item) {
    QStringList parts;
    for (auto *at = item; at; at = at->parent()) parts.prepend(at->text(0));
    return parts.join(QStringLiteral(" / "));
}
bool filterArduinoBranch(QTreeWidgetItem *item, const QString &needle, bool basicOnly) {
    if (!item->childCount()) {
        const bool visible = basicOnly
            ? item->data(0, ArduinoCommandRole).toJsonObject().value("controlTemplate").toBool() ||
                  CommandBrowser::isBasicTextCommand("Arduino", item->data(0, ArduinoCommandRole).toJsonObject().value("name").toString())
            : needle.isEmpty() || item->data(0, ArduinoCommandSearchRole).toString().contains(needle);
        item->setHidden(!visible);
        return visible;
    }
    bool visible = false;
    for (int n = 0; n < item->childCount(); ++n)
        visible = filterArduinoBranch(item->child(n), needle, basicOnly) || visible;
    item->setHidden(!visible);
    if (!needle.isEmpty()) item->setExpanded(visible);
    return visible;
}
CodeEditor *arduinoEditor(arduino::CircuitWorkspace *workspace) {
    auto *sources = workspace ? workspace->findChild<QTabWidget *>(QStringLiteral("arduinoSources")) : nullptr;
    return sources ? qobject_cast<CodeEditor *>(sources->currentWidget()) : nullptr;
}
bool belongsTo(QObject *object, QObject *ancestor) {
    for (auto *at = object; at; at = at->parent()) if (at == ancestor) return true;
    return false;
}
}

void MainWindow::installArduinoUi() {
    if (!m_arduino || m_arduinoCommandsDock) return;
    m_arduino->setApplicationMenusEnabled(true);
    for (auto *action : menuBar()->actions()) m_arduinoRobotMenus.append(action);
    for (auto *action : findChildren<QAction *>()) {
        if (action->shortcuts().isEmpty() || belongsTo(action, m_arduino) ||
            action->objectName() == QStringLiteral("mainSaveAction") ||
            action->objectName() == QStringLiteral("mainSaveAsAction") ||
            action->objectName() == QStringLiteral("mainQuitAction")) continue;
        m_arduinoRobotShortcuts.append(action);
        connect(action, &QAction::changed, this, [this, action] {
            if (m_arduinoUiActive && action->isEnabled()) {
                // Device completion or theme refresh can update old actions
                // while Arduino is active. Preserve the requested state, while
                // keeping the hidden robot shortcut inactive in this workspace.
                m_arduinoRobotShortcutStates[action] = true;
                QSignalBlocker guard(action); action->setEnabled(false);
            }
        });
        connect(action, &QObject::destroyed, this, [this, action] {
            m_arduinoRobotShortcuts.removeAll(action);
            m_arduinoRobotShortcutStates.remove(action);
        });
    }
    const auto mark = [](QAction *action) { action->setProperty("arduinoUiAction", true); return action; };
    const auto menu = [this, mark](const QString &title, const QString &name) {
        auto *result = menuBar()->addMenu(title); result->setObjectName(name);
        mark(result->menuAction()); m_arduinoMenus.append(result->menuAction()); return result;
    };
    const auto plain = [this, mark](QMenu *owner, const QString &text, const QString &name,
                                  std::function<void()> call, const QKeySequence &shortcut = QKeySequence()) {
        auto *result = mark(owner->addAction(text)); result->setObjectName(name);
        if (!shortcut.isEmpty()) { result->setShortcut(shortcut); addAction(result); }
        connect(result, &QAction::triggered, this, std::move(call)); return result;
    };
    const auto proxy = [this, plain](QMenu *owner, const QString &text, const QString &target,
                                    const QKeySequence &shortcut = QKeySequence(), bool sceneOnly = false) {
        auto *result = plain(owner, text, target + QStringLiteral("Menu"), [this, target] {
            if (auto *action = m_arduino->findChild<QAction *>(target)) action->trigger();
        }, shortcut);
        result->setProperty("arduinoTargetAction", target);
        result->setProperty("arduinoSceneOnly", sceneOnly);
        if (auto *action = m_arduino->findChild<QAction *>(target)) {
            result->setCheckable(action->isCheckable()); result->setChecked(action->isChecked());
            connect(action, &QAction::changed, this, &MainWindow::updateArduinoActionStates);
        }
        return result;
    };
    auto *project = menu(QStringLiteral("Проект"), QStringLiteral("arduinoProjectMenu"));
    proxy(project, Localization::text("Создать проект"), QStringLiteral("circuitNew"), QKeySequence::New);
    proxy(project, QStringLiteral("Открыть…"), QStringLiteral("circuitOpen"), QKeySequence::Open);
    addRecentProjectsMenu(project, QStringLiteral("arduinoRecentProjectsMenu"));
    if (auto *save = findChild<QAction *>(QStringLiteral("mainSaveAction"))) project->addAction(save);
    if (auto *save = findChild<QAction *>(QStringLiteral("mainSaveAsAction"))) project->addAction(save);
    project->addSeparator();
    proxy(project, QStringLiteral("Добавить файл программы…"), QStringLiteral("arduinoAddSourceAction"));
    project->addSeparator();
    plain(project, QStringLiteral("На начальный экран"), QStringLiteral("arduinoHomeMenu"), [this] { emit m_arduino->closeRequested(); });
    if (auto *quit = findChild<QAction *>(QStringLiteral("mainQuitAction"))) project->addAction(quit);

    auto *edit = menu(QStringLiteral("Правка"), QStringLiteral("arduinoEditMenu"));
    proxy(edit, QStringLiteral("Отменить"), QStringLiteral("circuitUndo"), QKeySequence::Undo);
    proxy(edit, QStringLiteral("Повторить"), QStringLiteral("circuitRedo"), QKeySequence::Redo);
    edit->addSeparator();
    auto *cut = plain(edit, QStringLiteral("Вырезать"), QStringLiteral("arduinoCutMenu"), [this] { if (auto *e = arduinoEditor(m_arduino)) e->cut(); }, QKeySequence::Cut);
    cut->setProperty("arduinoCodeOnly", true);
    plain(edit, QStringLiteral("Копировать"), QStringLiteral("arduinoCopyMenu"), [this] {
        if (m_arduino->isCodePage()) { if (auto *e = arduinoEditor(m_arduino)) e->copy(); }
        else m_arduino->copySelectionToClipboard();
    }, QKeySequence::Copy);
    plain(edit, QStringLiteral("Вставить"), QStringLiteral("arduinoPasteMenu"), [this] {
        if (m_arduino->isCodePage()) { if (auto *e = arduinoEditor(m_arduino)) e->paste(); }
        else m_arduino->pasteSelectionFromClipboard();
    }, QKeySequence::Paste);
    auto *find = plain(edit, QStringLiteral("Найти…"), QStringLiteral("arduinoFindMenu"), [this] {
        if (auto *e = arduinoEditor(m_arduino)) e->openSearch();
    }, QKeySequence::Find);
    find->setProperty("arduinoCodeOnly", true);
    auto *replace = plain(edit, QStringLiteral("Заменить…"), QStringLiteral("arduinoReplaceMenu"), [this] {
        if (auto *e = arduinoEditor(m_arduino)) e->openSearch(true);
    });
    replace->setProperty("arduinoCodeOnly", true);
    edit->addSeparator();
    proxy(edit, QStringLiteral("Повернуть компонент"), QStringLiteral("circuitRotate"), {}, true);
    proxy(edit, QStringLiteral("Создать копию выделенного"), QStringLiteral("circuitCopy"), QKeySequence(QStringLiteral("Ctrl+D")), true);
    proxy(edit, QStringLiteral("Удалить выделенное"), QStringLiteral("circuitDelete"), QKeySequence::Delete, true);

    auto *program = menu(QStringLiteral("Программа"), QStringLiteral("arduinoProgramMenu"));
    proxy(program, QStringLiteral("Проверить код"), QStringLiteral("arduinoCompile"), QKeySequence(Qt::Key_F7));
    proxy(program, QStringLiteral("Запустить на виртуальной модели"), QStringLiteral("circuitSimulate"), QKeySequence(Qt::Key_F5));
    proxy(program, QStringLiteral("Остановить модель"), QStringLiteral("circuitStop"), QKeySequence(Qt::SHIFT | Qt::Key_F5));
    auto *ports = plain(program, QStringLiteral("Настроить порты…"), QStringLiteral("arduinoDevicesPortsMenu"),
                        [this] { configureProgramPorts(); });
    ports->setProperty("arduinoCodeOnly", true);
    program->addSeparator();
    proxy(program, QStringLiteral("Загрузить на плату"), QStringLiteral("arduinoUpload"), QKeySequence(Qt::Key_F6));
    proxy(program, QStringLiteral("Подключить плату"), QStringLiteral("arduinoConnect"));
    proxy(program, QStringLiteral("Сообщения платы"), QStringLiteral("arduinoOpenMessages"));
    program->addSeparator();
    proxy(program, QStringLiteral("Библиотеки…"), QStringLiteral("arduinoAddLibrary"));

    auto *view = menu(QStringLiteral("Вид"), QStringLiteral("arduinoViewMenu"));
    plain(view, QStringLiteral("Код"), QStringLiteral("arduinoCodePageMenu"), [this] {
        if (auto *tabs = m_arduino->findChild<QTabWidget *>(QStringLiteral("arduinoSectionTabs"))) tabs->setCurrentIndex(0);
    });
    plain(view, QStringLiteral("Сборка схемы"), QStringLiteral("arduinoAssemblyPageMenu"), [this] {
        if (auto *tabs = m_arduino->findChild<QTabWidget *>(QStringLiteral("arduinoSectionTabs"))) tabs->setCurrentIndex(1);
    });
    proxy(view, QStringLiteral("Вписать схему"), QStringLiteral("circuitFit"), {}, true);
    proxy(view, QStringLiteral("Контактная вставка"), QStringLiteral("physicalBreadboardContacts"), {}, true);
    view->addSeparator();
    proxy(view, QStringLiteral("Нижняя панель"), QStringLiteral("circuitToggleOutput"));
    proxy(view, QStringLiteral("Сборка и ошибки"), QStringLiteral("circuitOutputLog"));
    proxy(view, QStringLiteral("Показания схемы"), QStringLiteral("circuitOutputReadings"));
    proxy(view, QStringLiteral("Осциллограф"), QStringLiteral("circuitOutputScope"));
    proxy(view, QStringLiteral("Сообщения платы"), QStringLiteral("circuitOutputSerial"));
    view->addSeparator();
    addAppearanceMenus(view);

    auto *help = menu(QStringLiteral("Справка"), QStringLiteral("arduinoHelpMenu"));
    plain(help, QStringLiteral("Команды Arduino и библиотек"), QStringLiteral("arduinoShowCommandsMenu"), [this] {
        if (auto *tabs = m_arduino->findChild<QTabWidget *>(QStringLiteral("arduinoSectionTabs"))) tabs->setCurrentIndex(0);
        if (m_arduinoCommandSearch) m_arduinoCommandSearch->setFocus();
    });
    auto *commandHelp = plain(help, QStringLiteral("Информация о выбранной команде"), QStringLiteral("arduinoSelectedCommandHelpMenu"), [this] {
        if (auto *item = m_arduinoCommands->currentItem()) {
            const auto command = item->data(0, ArduinoCommandRole).toJsonObject();
            if (!command.isEmpty()) emit m_arduino->commandHelpRequested(command);
        }
    });
    commandHelp->setProperty("arduinoRequiresCommand", true);
    plain(help, QStringLiteral("Справка RoboMost"), QStringLiteral("arduinoRoboMostHelpMenu"), [this] { showHelp(); });
    plain(help, Localization::text("Горячие клавиши"), QStringLiteral("arduinoKeyboardShortcutsAction"),
          [this] { KeyboardShortcuts::show(this); });
    plain(help, presentationTitle(PresentationDeck::Arduino), QStringLiteral("arduinoPresentationAction"), [this] {
        showPresentation(PresentationDeck::Arduino);
    });
    plain(help, tr("Сообщить об ошибке или предложить улучшение…"), QStringLiteral("arduinoReportFeedbackMenu"), [this] { reportFeedback(); });

    m_arduinoCommandsDock = CommandBrowser::createCommandDock(this, QStringLiteral("Команды Arduino"));
    m_arduinoCommandsDock->setObjectName(QStringLiteral("arduinoCommandsDock"));
    auto *contents = new QWidget(m_arduinoCommandsDock); auto *layout = new QVBoxLayout(contents);
    layout->setContentsMargins(6, 6, 6, 6); layout->setSpacing(5);
    m_arduinoCommandScope = CommandBrowser::createScopeButton(contents);
    m_arduinoCommandScope->setObjectName(QStringLiteral("arduinoCommandScope"));
    layout->addWidget(m_arduinoCommandScope);
    m_arduinoCommandSearch = new QLineEdit(contents); m_arduinoCommandSearch->setObjectName(QStringLiteral("arduinoCommandSearch"));
    m_arduinoCommandSearch->setPlaceholderText(studio::Localization::text("Найти команду или библиотеку…"));
    layout->addWidget(m_arduinoCommandSearch);
    auto *tabs = new QTabBar(contents);
    tabs->setObjectName("arduinoCommandTabs");
    tabs->addTab("Основное");
    tabs->addTab("Библиотеки");
    layout->addWidget(tabs);
    m_arduinoCommands = new QTreeWidget(contents); m_arduinoCommands->setObjectName(QStringLiteral("arduinoCommandsTree"));
    m_arduinoCommands->setHeaderHidden(true); m_arduinoCommands->setMinimumWidth(250);
    m_arduinoCommands->setIndentation(13); m_arduinoCommands->setIconSize(QSize(18, 18));
    m_arduinoCommands->setUniformRowHeights(true); m_arduinoCommands->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(m_arduinoCommands, 1); m_arduinoCommandsDock->setWidget(contents);
    addDockWidget(Qt::RightDockWidgetArea, m_arduinoCommandsDock);
    resizeDocks({m_arduinoCommandsDock}, {300}, Qt::Horizontal);
    connect(m_arduinoCommands, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int column) {
        if (column != 0 || !item) return;
        const auto command = item->data(0, ArduinoCommandRole).toJsonObject();
        if (command.isEmpty()) return;
        if (CommandBrowser::isHelpVisible(this)) emit m_arduino->commandHelpRequested(command);
        else if (command.value("controlTemplate").toBool()) {
            if (auto *code = arduinoEditor(m_arduino)) CommandBrowser::insertControlTemplate(*code, command);
        } else m_arduino->insertCommand(commandInsertion(command));
    });
    connect(m_arduinoCommands, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        updateArduinoActionStates();
        if (!item || !CommandBrowser::isHelpVisible(this)) return;
        const auto command = item->data(0, ArduinoCommandRole).toJsonObject();
        if (!command.isEmpty()) emit m_arduino->commandHelpRequested(command);
    });
    connect(m_arduinoCommands, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        auto *item = m_arduinoCommands->itemAt(position); if (!item) return;
        const auto command = item->data(0, ArduinoCommandRole).toJsonObject(); if (command.isEmpty()) return;
        m_arduinoCommands->setCurrentItem(item);
        QMenu popup(this); auto *information = popup.addAction(studio::Localization::text("Информация о команде…"));
        information->setObjectName(QStringLiteral("arduinoCommandInformation"));
        auto *copy = popup.addAction(studio::Localization::text("Копировать пример"));
        auto *chosen = popup.exec(m_arduinoCommands->viewport()->mapToGlobal(position));
        if (chosen == information) emit m_arduino->commandHelpRequested(command);
        if (chosen == copy) QApplication::clipboard()->setText(command.value("example").toString(commandInsertion(command)));
    });
    auto *searchTimer = new QTimer(contents); searchTimer->setSingleShot(true); searchTimer->setInterval(100);
    connect(m_arduinoCommandSearch, &QLineEdit::textChanged, searchTimer, [searchTimer] { searchTimer->start(); });
    connect(searchTimer, &QTimer::timeout, this, [this, tabs] {
        filterArduinoCommands();
        const auto needle = m_arduinoCommandSearch->text().trimmed().toCaseFolded();
        if (!needle.isEmpty()) {
            bool matches[2]{false, false};
            for (QTreeWidgetItemIterator it(m_arduinoCommands); *it; ++it) {
                const auto *group = (*it)->parent();
                if (group && (*it)->data(0, ArduinoCommandSearchRole).toString().contains(needle))
                    matches[group->data(0, ArduinoCommandCategoryRole).toString() == "Библиотеки"] = true;
            }
            const int current = tabs->currentIndex();
            if (!matches[current] && matches[1 - current])
                tabs->setCurrentIndex(1 - current);
        }
    });
    connect(m_arduinoCommandScope, &QPushButton::toggled, this, &MainWindow::filterArduinoCommands);
    connect(tabs, &QTabBar::currentChanged, this, [this] {
        m_arduinoCommands->setCurrentItem(nullptr);
        filterArduinoCommands();
    });
    connect(m_arduino, &arduino::CircuitWorkspace::commandHelpRequested, this, [this](const QJsonObject &command) {
        if (command.isEmpty()) return;
        CommandBrowser::showHelp(this, commandTitle(command), [command] { return arduino::ArduinoReference::helpHtml(command, Theme::isLight()); });
    });
    connect(m_arduino, &arduino::CircuitWorkspace::componentHelpRequested, this, [this](const QString &type) {
        const auto entry = arduino::ComponentReference::entry(type);
        CommandBrowser::showHelp(this, entry.value("title").toString(entry.value("name").toString(type)),
            [type] { return arduino::ComponentReference::helpHtml(type, Theme::isLight()); });
    });
    connect(m_arduino, &arduino::CircuitWorkspace::codePageChanged, this, [this] { updateWorkspaceVisibility(); });
    connect(m_arduino, &arduino::CircuitWorkspace::commandCatalogChanged, this, &MainWindow::refreshArduinoCommands);
    refreshArduinoCommands();
    updateArduinoActionStates();
}

void MainWindow::updateArduinoActionStates() {
    const bool active = m_arduino && m_stack && m_stack->currentWidget() == m_arduino;
    const bool code = active && m_arduino->isCodePage();
    const auto *selected = m_arduinoCommands ? m_arduinoCommands->currentItem() : nullptr;
    const bool command = selected && !selected->data(0, ArduinoCommandRole).toJsonObject().isEmpty();
    for (auto *action : findChildren<QAction *>()) {
        if (!action->property("arduinoUiAction").toBool()) continue;
        bool enabled = active;
        if (action->property("arduinoCodeOnly").toBool()) enabled = enabled && code;
        if (action->property("arduinoSceneOnly").toBool()) enabled = enabled && !code;
        if (action->property("arduinoRequiresCommand").toBool()) enabled = enabled && command;
        const auto target = action->property("arduinoTargetAction").toString();
        if (!target.isEmpty()) {
            const auto *original = m_arduino ? m_arduino->findChild<QAction *>(target) : nullptr;
            enabled = enabled && original && original->isEnabled();
            if (original && action->isCheckable()) { QSignalBlocker guard(action); action->setChecked(original->isChecked()); }
        }
        action->setEnabled(enabled);
    }
}

void MainWindow::updateArduinoUiVisibility(bool circuits) {
    if (!m_arduinoCommandsDock) return;
    if (circuits != m_arduinoUiActive) {
        if (circuits) {
            m_arduinoRobotMenuVisibility.clear(); m_arduinoRobotShortcutStates.clear();
            for (auto *action : m_arduinoRobotMenus) m_arduinoRobotMenuVisibility[action] = action->isVisible();
            for (auto *action : m_arduinoRobotShortcuts) m_arduinoRobotShortcutStates[action] = action->isEnabled();
            m_arduinoUiActive = true;
            for (auto *action : m_arduinoRobotMenus) action->setVisible(false);
            for (auto *action : m_arduinoRobotShortcuts) action->setEnabled(false);
        } else {
            m_arduinoUiActive = false;
            for (auto it = m_arduinoRobotMenuVisibility.begin(); it != m_arduinoRobotMenuVisibility.end(); ++it) it.key()->setVisible(it.value());
            for (auto it = m_arduinoRobotShortcutStates.begin(); it != m_arduinoRobotShortcutStates.end(); ++it) it.key()->setEnabled(it.value());
            CommandBrowser::clearHelp(this);
        }
    }
    for (auto *action : m_arduinoMenus) action->setVisible(circuits);
    m_arduinoCommandsDock->setVisible(circuits && m_arduino->isCodePage());
    updateArduinoActionStates();
}

void MainWindow::filterArduinoCommands() {
    auto *tabs = m_arduinoCommandsDock->findChild<QTabBar *>("arduinoCommandTabs");
    const auto needle = m_arduinoCommandSearch->text().trimmed().toCaseFolded();
    const bool basicOnly = !m_arduinoCommandScope->isChecked() && needle.isEmpty();
    if (basicOnly && tabs->currentIndex() == 1) tabs->setCurrentIndex(0);
    tabs->setTabEnabled(1, !basicOnly);
    for (int i = 0; i < m_arduinoCommands->topLevelItemCount(); ++i) {
        auto *group = m_arduinoCommands->topLevelItem(i);
        const bool library = group->data(0, ArduinoCommandCategoryRole).toString() == "Библиотеки";
        if (library != (tabs->currentIndex() == 1)) group->setHidden(true);
        else filterArduinoBranch(group, needle, basicOnly);
    }
    if (auto *selected = m_arduinoCommands->currentItem(); selected &&
        (selected->isHidden() || (!needle.isEmpty() && !selected->data(0, ArduinoCommandSearchRole).toString().contains(needle))))
        m_arduinoCommands->setCurrentItem(nullptr);
    updateArduinoActionStates();
}

void MainWindow::refreshArduinoCommands() {
    if (!m_arduino || !m_arduinoCommands) return;
    QSet<QString> expanded;
    const auto selected = m_arduinoCommands->currentItem() ? m_arduinoCommands->currentItem()->data(0, Qt::UserRole).toString() : QString();
    const int scroll = m_arduinoCommands->verticalScrollBar()->value();
    const bool initial = m_arduinoCommands->topLevelItemCount() == 0;
    for (QTreeWidgetItemIterator it(m_arduinoCommands); *it; ++it)
        if ((*it)->childCount() && (*it)->isExpanded()) expanded.insert(treePath(*it));

    QHash<QString, QJsonObject> basic;
    QMap<QString, QHash<QString, QJsonObject>> libraries;
    for (const auto &entry : m_arduino->commandCatalog()) {
        const auto command = entry.toObject();
        const auto name = command.value("name").toString();
        const auto path = command.value("category").toString();
        if (!command.value("availableOnAvr").toBool(true)) continue;
        if (path.startsWith("Arduino /")) {
            basic.insert(name, command);
            continue;
        }
        const bool bundledCore = path.startsWith("Базовые библиотеки /");
        const auto library = bundledCore ? path.section(" / ", 1, 1) : command.value("library").toString();
        const auto curated = arduinoLibraryCommands().constFind(library);
        if (curated == arduinoLibraryCommands().cend()) continue;
        auto &choices = libraries[library];
        const auto kind = command.value("kind").toString();
        if (kind == "library") choices.insert(QString(), command);
        else if (curated->contains(name) && (kind == "function" || kind == "method" || kind == "constructor") &&
                 !choices.contains(name))
            choices.insert(name, command);
    }
    const auto addCommand = [this, &selected](QTreeWidgetItem *parent, const QString &path, const QJsonObject &command) {
        const auto id = command.value("id").toString();
        if (id.isEmpty()) return;
        auto label = command.value("kind") == "library" ? QString("Подключить %1").arg(command.value("library").toString())
                                                        : command.value("name").toString(commandTitle(command));
        const auto signature = command.value("signature").toString();
        if (signature.contains('(') && !label.contains('(')) label += "()";
        auto *item = new QTreeWidgetItem(parent, {label});
        item->setData(0, Qt::UserRole, id);
        item->setData(0, ArduinoCommandRole, command);
        item->setData(0, ArduinoCommandCategoryRole, path);
        item->setData(0, ArduinoCommandSearchRole, (label + ' ' + signature + ' ' + path + ' ' + command.value("description").toString()).toCaseFolded());
        item->setToolTip(0, signature + '\n' + command.value("description").toString());
        if (id == selected) m_arduinoCommands->setCurrentItem(item);
    };
    m_arduinoCommands->setUpdatesEnabled(false);
    m_arduinoCommands->clear();
    for (const auto &group : arduino::ArduinoReference::basicGroups()) {
        auto *parent = CommandBrowser::category(m_arduinoCommands, group.first);
        for (const auto &name : group.second) addCommand(parent, group.first, basic.value(name));
        parent->setExpanded(initial || expanded.contains(group.first));
    }
    const auto templates = CommandBrowser::controlTemplates("cpp");
    const auto flowPath = templates.first().toObject().value("category").toString();
    auto *flow = CommandBrowser::category(m_arduinoCommands, flowPath);
    for (const auto &value : templates) addCommand(flow, flowPath, value.toObject());
    flow->setExpanded(expanded.contains(flowPath));
    for (auto it = libraries.cbegin(); it != libraries.cend(); ++it) {
        auto *parent = CommandBrowser::category(m_arduinoCommands, it.key());
        parent->setData(0, ArduinoCommandCategoryRole, "Библиотеки");
        addCommand(parent, it.key(), it->value(QString()));
        for (const auto &name : arduinoLibraryCommands().value(it.key())) addCommand(parent, it.key(), it->value(name));
        parent->setExpanded(expanded.contains(it.key()));
    }
    refreshArduinoCommandTheme();
    filterArduinoCommands();
    m_arduinoCommands->setUpdatesEnabled(true);
    m_arduinoCommands->verticalScrollBar()->setValue(scroll);
}

void MainWindow::refreshArduinoCommandTheme() {
    if (!m_arduinoCommands) return;
    for (QTreeWidgetItemIterator it(m_arduinoCommands); *it; ++it) {
        const auto path = (*it)->childCount() ? treePath(*it) : (*it)->data(0, ArduinoCommandCategoryRole).toString();
        CommandBrowser::applyAppearance(*it, path);
    }
}

bool MainWindow::maybeSaveArduino() {
    if (!m_arduino || !m_arduino->isModified()) return true;
    QMessageBox box(QMessageBox::Question, Localization::text("Проект Arduino"), Localization::text("Сохранить изменения схемы и программы?"),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Save)->setText(studio::Localization::text("Сохранить"));
    box.button(QMessageBox::Discard)->setText(studio::Localization::text("Не сохранять"));
    box.button(QMessageBox::Cancel)->setText(studio::Localization::text("Отмена"));
    const auto answer = box.exec();
    if (answer == QMessageBox::Cancel) return false;
    if (answer == QMessageBox::Discard) return true;
    return m_arduino->saveProjectInteractive();
}

void MainWindow::configureCircuitConnection() {
    m_arduino->configureConnection();
}

void MainWindow::showArduinoCircuits(const QString &path, bool waterProgram) {
    openArduinoWorkspace(path, waterProgram, std::nullopt);
}

void MainWindow::newArduinoProject(const QString &board) {
    if (m_stack->currentWidget() == m_workspace && !maybeSave()) return;
    openArduinoWorkspace({}, false, board);
}

void MainWindow::openArduinoWorkspace(const QString &path, bool waterProgram, const std::optional<QString> &draftBoard) {
    const auto component = InstalledComponents::Component::Arduino;
    const bool waterAccess = waterProgram && InstalledComponents::available(InstalledComponents::Component::Aquarobots);
    if (!waterAccess && !InstalledComponents::available(component)) {
        QMessageBox::information(this, studio::Localization::text("Arduino — схемы"), InstalledComponents::unavailableReason(component));
        return;
    }
    if ((!path.isEmpty() || draftBoard) && !maybeSaveArduino()) return;
    if (!m_arduino) {
        m_arduino = new arduino::CircuitWorkspace;
        m_arduino->setObjectName("arduinoCircuitsWorkspace");
        m_stack->addWidget(m_arduino);
        installArduinoUi();
        connect(m_arduino, &arduino::CircuitWorkspace::schematicRequested, this, [this] {
            showLinkedSchematic(arduino::SchematicDocument::fromCircuit(m_arduino->document()), "circuit");
        });
        connect(m_arduino, &arduino::CircuitWorkspace::circuitChanged, this, [this] {
            if (m_linkedSchematic && m_schematicOrigin == "circuit")
                updateLinkedSchematic(arduino::SchematicDocument::fromCircuit(m_arduino->document()), "circuit");
        });
        connect(m_arduino, &arduino::CircuitWorkspace::circuitDocumentReplaced, this, [this] {
            m_arduinoDraft.clear();
            m_arduinoCodePins = {};
            m_arduinoSceneProgram.clear();
            m_arduinoSceneRobotId.clear();
            m_arduinoSceneWater = false;
        });
        connect(m_arduino, &arduino::CircuitWorkspace::projectFileAccessed, this, &MainWindow::rememberArduinoProject);
        connect(m_arduino, &arduino::CircuitWorkspace::robotModelRequested, this, &MainWindow::openCircuitRobotModel);
        connect(m_arduino, &arduino::CircuitWorkspace::themeToggleRequested, this, [this] {
            setTheme(!Theme::isLight());
        });
        connect(m_arduino, &arduino::CircuitWorkspace::closeRequested, this, [this] {
            // Keep the Arduino editor and all its unsaved buffers alive while on Home.
            m_arduino->setSimulationRunning(false);
            m_stack->setCurrentIndex(0);
            setWindowTitle("RoboMost");
        });
    }
    const bool previousWaterAccess = m_arduinoSceneWater &&
        InstalledComponents::available(InstalledComponents::Component::Aquarobots);
    m_arduino->setWaterProgramAccess(waterAccess);
    if (draftBoard) {
        m_arduino->newProject(*draftBoard);
    } else if (!path.isEmpty()) {
        QString error;
        if (!m_arduino->loadProject(path, &error)) {
            m_arduino->setWaterProgramAccess(previousWaterAccess);
            QMessageBox::warning(this, Localization::text("Открытие проекта Arduino"), error); return;
        }
        UserPaths::rememberOpenedFile(path);
    }
    const auto uno = InstalledComponents::Component::Uno;
    const bool hasUno = InstalledComponents::available(uno);
    const auto simulation3D = InstalledComponents::for3DSection(waterAccess);
    const bool has3D = InstalledComponents::available(simulation3D);
    if (auto *button = m_arduino->findChild<QPushButton *>("arduinoCodeTo2D")) {
        button->setVisible(!waterAccess);
        button->setEnabled(hasUno);
        button->setToolTip(hasUno ? QString{} : InstalledComponents::unavailableReason(uno));
    }
    if (auto *button = m_arduino->findChild<QPushButton *>("arduinoCodeTo3D")) {
        button->setEnabled(has3D && (hasUno || waterAccess));
        button->setToolTip(!has3D ? InstalledComponents::unavailableReason(simulation3D) :
                          (!hasUno && !waterAccess) ? InstalledComponents::unavailableReason(uno) : QString{});
    }
    if (m_stack->currentIndex() == 1 && (m_running || !m_unoProcesses.isEmpty())) stop();
    m_arduino->setLightTheme(Theme::isLight());
    CommandBrowser::clearHelp(this);
    m_stack->setCurrentWidget(m_arduino);
    setWindowTitle(studio::Localization::text("Arduino — схемы · RoboMost"));
}
}
