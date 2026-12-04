// Real MainWindow integration: menu preferences, persistent commands and a
// discovery-only connection dialog. Device results are injected synchronously;
// the queued automatic scan is cancelled when its dialog is rejected.
#include <QtWidgets>
#include <QtNetwork>
#include <functional>
#include <stdexcept>
#include <iostream>
#define private public
#include "app/MainWindow.h"
#include "device/ZMROBOConnection.h"
#undef private
#include "app/ProjectBundle.h"
#include "app/ControllerProfile.h"
#include "app/Localization.h"
#include "device/ZMROBOConnection.h"
#include "blocks/BlocksEditor.h"
#include "editor/CodeEditor.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include "ui/CommandFavorites.h"

namespace {
int checks = 0;
QStringList metadataWarnings;
void captureMetadataWarning(QtMsgType, const QMessageLogContext &, const QString &message) {
    if (message.contains("QIODevice::read") || message.contains("resources/examples/commands.json"))
        metadataWarnings.append(message);
}
void check(bool ok, const char *message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
void write(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "view fixture source writes");
}
QTreeWidgetItem *command(QTreeWidget *tree, const QString &id) {
    for (QTreeWidgetItemIterator it(tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == id &&
            !(*it)->data(0, studio::CommandFavorites::CopyRole).toBool()) return *it;
    return nullptr;
}
void inspectDevicePolicy() {
    using Device = studio::ZMROBOConnection;
    const QJsonArray removed{
        QJsonObject{{"controller", "H"}}, QJsonObject{{"model", " h-rcu "}},
        QJsonObject{{"name", "ZMROBO H-RCU USB"}}, QJsonObject{{"name", "h_rcu"}},
        QJsonObject{{"name", "RCU H"}}, QJsonObject{{"address", "HRCU"}},
        QJsonObject{{"address", "/media/RCU-H/controller"}}};
    for (const auto &value : removed)
        check(!Device::isSupportedDevice(value.toObject()), "explicit removed-controller metadata is rejected");
    const QJsonArray supported{
        QJsonObject{{"controller", "E6"}}, QJsonObject{{"model", "M6"}},
        QJsonObject{{"controller", "E7"}, {"name", "E7 motor H"}},
        QJsonObject{{"name", "H USB disk"}}, QJsonObject{{"name", "Opaque device"}},
        QJsonObject{{"address", "S9f34a1c"}}, QJsonObject{{"address", "AA:BB:CC:DD:EE:FF"}},
        QJsonObject{{"name", "SHRCU2"}}, QJsonObject{{"name", "RCU-HOME"}}};
    for (const auto &value : supported)
        check(Device::isSupportedDevice(value.toObject()), "opaque devices and supported controllers retain H motor names");
    Device device;
    int rejected = 0;
    QObject::connect(&device, &Device::errorOccurred, [&] (const QString &error) {
        if (error.contains("H-RCU")) ++rejected;
    });
    for (const auto transport : {Device::USBSerial, Device::Bluetooth, Device::USBStorage}) {
        device.connectDevice(transport, "H-RCU");
        check(!device.isConnected() && !device.busy(), "explicit H address is refused before opening a transport");
    }
    device.m_rejectedAddresses[int(Device::USBSerial)].insert("opaque-known-H-port");
    device.connectDevice(Device::USBSerial, "opaque-known-H-port");
    check(rejected == 4 && !device.isConnected() && !device.busy(),
          "a native cached H discovery also blocks its opaque address before connecting");
}

void inspectDiscovery(studio::MainWindow &window) {
    QString callbackFailure;
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = window.findChild<QDialog *>("zmConnectionDialog");
        try {
            check(dialog && dialog->isVisible(), "real ZMROBO discovery dialog opens");
            auto *disk = dialog->findChild<QPushButton *>("zmStorageMethod");
            auto *debug = dialog->findChild<QPushButton *>("zmDebugMethod");
            auto *bluetooth = dialog->findChild<QPushButton *>("zmBluetoothMethod");
            auto *back = dialog->findChild<QPushButton *>("zmConnectionMethods");
            auto *devices = dialog->findChild<QComboBox *>("zmDevicePicker");
            auto *scan = dialog->findChild<QPushButton *>("zmScanDevices");
            auto *connect = dialog->findChild<QPushButton *>("connectZmDevice");
            auto *status = dialog->findChild<QLabel *>("zmDiscoveryStatus");
            check(disk && debug && bluetooth && back && devices && scan && connect && status, "real discovery controls are present");
            check(disk->text() == QStringLiteral("Загрузка программы") && debug->text() == QStringLiteral("Отладка по USB"),
                  "USB storage and COM debugging have distinct labels");
            check(!devices->isEditable() && dialog->findChildren<QLineEdit *>().isEmpty(),
                  "connection choices offer no manual text entry");
            using Device = studio::ZMROBOConnection;
            debug->click();
            check(devices->isVisible() && devices->count() == 0 && !connect->isEnabled() &&
                      connect->text() == QStringLiteral("Отладка по USB"),
                  "USB debug waits for a discovered COM port");
            window.m_zmDevice->devicesFound(QJsonArray{QJsonObject{{"address", "wrong-transport"}}}, Device::Bluetooth);
            check(devices->count() == 0 && !connect->isEnabled(), "late results for a different transport are ignored");
            window.m_zmDevice->devicesFound({}, Device::USBSerial);
            check(!connect->isEnabled() && scan->isEnabled() && status->text().contains(QStringLiteral("Роботы не найдены")),
                  "empty COM search offers retry");
            window.m_zmDevice->devicesFound(QJsonArray{QJsonObject{{"name", "Missing address"}},
                                                         QJsonObject{{"address", "   "}}}, Device::USBSerial);
            check(devices->count() == 0 && !connect->isEnabled(), "malformed discoveries cannot enable Connect");
            window.m_zmDevice->devicesFound(QJsonArray{
                QJsonObject{{"address", "COM_REMOVED_H"}, {"name", "H-RCU USB"}},
                QJsonObject{{"address", "COM_OPAQUE_H"}, {"controller", "H"}},
                QJsonObject{{"port", "COM_TEST_1"}, {"controller", "E6"}},
                QJsonObject{{"address", "COM_TEST_2"}, {"identifying", true}}}, Device::USBSerial);
            check(devices->count() == 2 && devices->currentData().toString() == "COM_TEST_1" && connect->isEnabled(),
                  "COM discovery hides unsupported models and preserves discovered ports");
            check(devices->itemText(1).contains(QStringLiteral("определяем модель")), "delayed model detection is visible");
            back->click();
            bluetooth->click();
            window.m_zmDevice->devicesFound(QJsonArray{
                QJsonObject{{"address", "00:00:00:00:00:01"}, {"model", "H-RCU"}},
                QJsonObject{{"address", "AA:BB:CC:DD:EE:FF"}, {"name", "E7 Bluetooth motor H"}}}, Device::Bluetooth);
            check(devices->count() == 1 && connect->isEnabled() &&
                      devices->currentData().toString() == "AA:BB:CC:DD:EE:FF" &&
                      connect->text() == QStringLiteral("Подключить по Bluetooth"),
                  "explicit Bluetooth uses its own discovery and confirmation");
            back->click();
            disk->click();
            window.m_zmDevice->devicesFound(QJsonArray{}, Device::USBStorage);
            const auto storage = [&](const QString &identity) {
                window.m_zmDevice->devicesFound(QJsonArray{
                    QJsonObject{{"path", "/media/OPAQUE_REMOVED"}, {"name", "ZMROBO HRCU"}},
                    QJsonObject{{"path", "/media/ROBOT_TEST"}, {"name", "E7-RCU"}, {"volumeId", identity}}}, Device::USBStorage);
            };
            storage("original-volume");
            check(devices->count() == 1 && connect->isEnabled() &&
                      devices->currentData().toString() == "/media/ROBOT_TEST" &&
                      devices->currentData(Qt::UserRole + 1).toString() == "original-volume",
                  "USB storage remembers the identity of its discovered path");
            storage("replacement-volume");
            check(devices->count() == 1 && !connect->isEnabled(), "replacement disk at the same path requires a new selection");
            window.m_zmDevice->devicesFound({}, Device::USBStorage);
            check(!connect->isEnabled() && scan->isEnabled() && devices->count() == 0,
                  "disappearing USB storage disables Connect and leaves retry available");
            check(!window.m_zmDevice->isConnected(), "injected discoveries never connect to hardware");
            inspected = true;
        } catch (const std::exception &error) {
            callbackFailure = QString::fromUtf8(error.what());
        }
        if (dialog) dialog->reject();
    });
    window.connectZMROBO();
    check(callbackFailure.isEmpty(), qPrintable(callbackFailure));
    check(inspected && !window.m_zmDevice->isConnected(), "rejecting the inspected dialog leaves hardware disconnected");
}

void inspectProgramUpload(studio::MainWindow &window) {
    QSettings().setValue("zmrobo/preferredConnection", "usb");
    // Force manual disk selection without writing to any real connected disk.
    window.m_zmPendingProgram = {"test.py", "", "UI-TEST", false, {}, {}};
    QString callbackFailure;
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = window.findChild<QDialog *>("zmConnectionDialog");
        try {
            check(dialog && dialog->isVisible(), "ordinary F6 opens storage selection when it cannot upload directly");
            auto *debug = dialog->findChild<QPushButton *>("zmDebugMethod");
            auto *devices = dialog->findChild<QComboBox *>("zmDevicePicker");
            auto *confirm = dialog->findChild<QPushButton *>("connectZmDevice");
            check(debug && debug->isHidden() && devices && devices->isVisible() && confirm &&
                      confirm->text() == QStringLiteral("Загрузить на выбранный диск"),
                  "a remembered USB connection does not send an ordinary upload through COM");
            window.m_zmPendingProgram.controller = "E7";
            using Device = studio::ZMROBOConnection;
            window.m_zmDevice->devicesFound(QJsonArray{
                QJsonObject{{"address", "COM_TEST"}, {"controller", "E7"}}}, Device::USBSerial);
            check(devices->findData("COM_TEST") == -1, "COM results never enter the storage picker");
            window.m_zmDevice->devicesFound(QJsonArray{}, Device::USBStorage);
            window.m_zmDevice->devicesFound(QJsonArray{
                QJsonObject{{"address", "/media/e6"}, {"controller", "E6"}, {"volumeId", "e6"}},
                QJsonObject{{"address", "/media/e7"}, {"controller", "E7"}, {"volumeId", "e7"}}}, Device::USBStorage);
            check(devices->count() == 1 && devices->currentData().toString() == "/media/e7" && confirm->isEnabled(),
                  "ordinary E7 upload filters known mismatching USB disks");
            inspected = true;
        } catch (const std::exception &error) {
            callbackFailure = QString::fromUtf8(error.what());
        }
        if (dialog) dialog->reject();
    });
    window.connectZMROBO();
    check(callbackFailure.isEmpty(), qPrintable(callbackFailure));
    check(inspected && window.m_zmPendingProgram.path.isEmpty(), "rejecting the upload cancels the queued program");
    QSettings().remove("zmrobo/preferredConnection");
}

int runMemoryBridge() {
    auto send = [](const QJsonObject &message) {
        std::cout << QJsonDocument(message).toJson(QJsonDocument::Compact).constData() << std::endl;
    };
    send({{"event", "ready"}});
    QJsonObject memory{{"1", 8}, {"156", 21}};
    for (std::string line; std::getline(std::cin, line);) {
        const auto request = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
        const auto action = request.value("action").toString();
        QJsonObject cells;
        if (action == "read_memory") {
            const auto addresses = request.value("addresses").toArray();
            if (addresses.size() != 156) return 2;
            for (int i = 0; i < addresses.size(); ++i) {
                if (addresses[i].toInt() != i + 1) return 3;
                const auto key = QString::number(i + 1);
                cells[key] = memory.value(key).toInt();
            }
        } else if (action == "write_memory") {
            cells = request.value("cells").toObject();
            if (cells != QJsonObject{{"1", 0}}) return 4;
            memory["1"] = 0;
        } else {
            return 5;
        }
        send({{"id", request.value("id")}, {"ok", true}, {"result", QJsonObject{{"cells", cells}}}});
    }
    return 0;
}

bool waitForUi(const std::function<bool()> &condition) {
    QDeadlineTimer deadline(4000);
    while (!condition() && !deadline.hasExpired()) {
        QApplication::processEvents();
        QThread::msleep(1);
    }
    return condition();
}

void inspectMemory(studio::MainWindow &window) {
    auto &device = *window.m_zmDevice;
    using Device = studio::ZMROBOConnection;
    const auto path = window.activeProgramPath();
    check(!path.isEmpty(), "memory dialog has an active program");
    window.setProgramCells(path, QJsonObject{{"2", 28}});
    device.closeBridge();
    device.m_transport = Device::USBStorage;
    device.setState({{"address", "/mock/ROBOT"}, {"name", "Test USB storage"}, {"controller", "E6"}});
    QString callbackFailure;
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        try {
            auto *tabs = dialog ? dialog->findChild<QTabWidget *>() : nullptr;
            auto *table = dialog ? dialog->findChild<QTableWidget *>("zmRobotMemoryTable") : nullptr;
            auto *read = dialog ? dialog->findChild<QPushButton *>("readZMRobotMemory") : nullptr;
            auto *writeRobot = dialog ? dialog->findChild<QPushButton *>("writeZMRobotMemory") : nullptr;
            QPushButton *apply = nullptr;
            if (dialog) for (auto *button : dialog->findChildren<QPushButton *>()) {
                if (button->text() == studio::Localization::text("Применить к программе")) apply = button;
            }
            check(tabs && table && read && writeRobot && apply, "the real robot memory tab exposes comparison and transfer buttons");
            tabs->setCurrentWidget(table->parentWidget());
            check(table->rowCount() == 156 && !read->isEnabled() && !writeRobot->isEnabled(),
                  "the grid shows all 156 addresses and USB storage cannot exchange memory");

            device.m_transport = Device::USBSerial;
            QJsonObject state{{"address", "COM_MEMORY_TEST"}, {"name", "Test robot"}, {"controller", "E6"}, {"running", true}};
            device.setState(state);
            check(!read->isEnabled() && !writeRobot->isEnabled(), "memory exchange stays disabled during a robot run");
            state["running"] = false;
            device.setState(state);
            device.m_process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--mock-zm-memory")});
            check(waitForUi([&] { return device.m_ready; }) && read->isEnabled(), "an idle debug connection can read the robot memory");
            read->click();
            check(waitForUi([&] { return table->item(155, 2)->text() == "21"; }),
                  "address 156 travels from the real bridge request into the robot column");
            check(window.programCells(path).value("156").isUndefined() && !writeRobot->isEnabled(),
                  "reading robot memory requires selection and does not change program memory");

            table->item(155, 0)->setCheckState(Qt::Checked);
            check(apply->isEnabled(), "a differing checked cell can be imported");
            apply->click();
            const auto merged = window.programCells(path);
            check(merged.value("156").toInt() == 21 && merged.value("2").toInt() == 28 &&
                      window.m_world->robotConfig(0).value("cells").toObject().value("156").toInt() == 21,
                  "import of address 156 persists and reaches the bound 2D robot while keeping other program cells");

            table->item(155, 0)->setCheckState(Qt::Unchecked);
            table->item(0, 0)->setCheckState(Qt::Checked);
            check(table->item(0, 1)->text() == "0" && table->item(0, 2)->text() == "8" && writeRobot->isEnabled(),
                  "an explicitly selected zero can replace the robot's nonzero value");
            writeRobot->click();
            check(waitForUi([&] { return table->item(0, 2)->text() == "0"; }) && !writeRobot->isEnabled(),
                  "the bridge confirms just the selected zero and the comparison resolves");
            inspected = true;
        } catch (const std::exception &error) {
            callbackFailure = QString::fromUtf8(error.what());
        }
        if (dialog) dialog->reject();
    });
    window.configureProgramMemory();
    device.closeBridge();
    check(callbackFailure.isEmpty(), qPrintable(callbackFailure));
    check(inspected && !device.isConnected(), "memory transfer is verified on a mock connection");
}

void inspectProgramTabs(const QTemporaryDir &temporary) {
    studio::MainWindow window;
    window.show();
    const auto first = temporary.filePath("One.rmdiagram");
    const auto second = temporary.filePath("Two.rmdiagram");
    const auto project = QJsonDocument(studio::BlocksEditor::emptyDiagram("E7")).toJson();
    write(first, project);
    write(second, project);
    window.openVisualProgram(first, "E7", false);
    check(window.m_editors->count() == 1 && window.m_editors->tabBar()->isHidden(),
          "the filename row is hidden for one diagram");
    window.openVisualProgram(second, "E7", false);
    check(window.m_editors->count() == 2 && window.m_editors->tabBar()->isVisible(),
          "two diagrams show their filename navigation row");
    window.m_editors->setCurrentIndex(0);
    check(window.m_editors->currentWidget()->property("path").toString() == first && window.m_editors->tabsClosable(),
          "switching and closing tabs are available with two diagrams");
    window.m_editors->tabCloseRequested(1);
    check(window.m_editors->count() == 1 && window.m_editors->tabBar()->isHidden() &&
              window.m_editors->currentWidget()->property("path").toString() == first,
          "closing the second diagram hides the row while leaving the first editor open");
}

}

int main(int argc, char **argv) {
    if (argc == 2 && QByteArray(argv[1]) == "--mock-zm-memory") return runMemoryBridge();
#ifdef ROBOMOST_WEBENGINE
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#endif
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    QCoreApplication::setOrganizationName("RoboMostViewConnectionTests");
    QCoreApplication::setApplicationName("ViewConnection");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    QSettings().setValue("commands/coloured", true);
    QSettings().setValue("ui/theme", "dark");
    try {
        write(temporary.filePath("main.py"), "import rcu\nrcu.SetDisplayString(1, 'View test')\n");
        auto scene = studio::World::defaultScene("empty");
        scene["robots"] = QJsonArray{studio::ZMRobotData::defaults("E6", "e6-standard", 0)};
        const QJsonObject manifest{{"format", "ev3-studio-project"}, {"version", 2}, {"activeRobot", 0},
            {"language", "python"}, {"entry", "main.py"}, {"files", QJsonArray{"main.py"}},
            {"programs", QJsonArray{QJsonObject{{"robot", 0}, {"file", "main.py"}, {"kind", "python"}}}},
            {"scene", scene}};
        const auto path = temporary.filePath("View.robomost"); QString error;
        check(studio::ProjectBundle::save(path, manifest, temporary.path(), {"main.py"}, &error), qPrintable(error));
        studio::MainWindow window;
        window.resize(1300, 850); window.show(); window.openProject(path);
        QApplication::processEvents();
        check(window.m_contextRobot == 0 && window.activePlatform() == "zmrobo" && window.editor(),
              "actual text workspace opens the ZMROBO fixture");
        const auto originalSource = window.editor()->source();
        const QString id = QStringLiteral("zm:control.if");
        auto *coloured = window.findChild<QAction *>("colouredCommandsAction");
        check(coloured && coloured->isCheckable() && coloured->isChecked() && coloured->text() == QString::fromUtf8("Цветные команды"),
              "View exposes a checked direct Color Commands action");
        bool inView = false;
        for (auto *menu : window.findChildren<QMenu *>())
            if (menu->title() == QString::fromUtf8("Вид") && menu->actions().contains(coloured)) inView = true;
        check(inView, "Color Commands lives directly in the View menu");
        auto assertStyle = [&](bool enabled) {
            auto *item = command(window.m_commands, id);
            check(item && QSettings().value("commands/coloured").toBool() == enabled && coloured->isChecked() == enabled,
                  "direct action and stored command appearance stay synchronized");
            if (enabled) check(item->foreground(0).color() != window.m_commands->palette().color(QPalette::Text),
                               "enabled colors are immediately visible on real commands");
            else check(item->foreground(0).color() == window.m_commands->palette().color(QPalette::Text) &&
                           item->foreground(1).color() == window.m_commands->palette().color(QPalette::Text),
                       "disabled colors immediately give real command text and stars neutral ink");
        };
        assertStyle(true);
        coloured->trigger();
        check(!QApplication::activeModalWidget(), "direct color toggle opens no settings or save dialog");
        assertStyle(false);
        coloured->trigger(); assertStyle(true);
        auto preferences = [&](bool enabled) {
            QString failure; bool inspected = false;
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = window.findChild<QDialog *>("applicationSettingsDialog");
                try {
                    auto *checkbox = dialog ? dialog->findChild<QCheckBox *>("colouredCommands") : nullptr;
                    auto *buttons = dialog ? dialog->findChild<QDialogButtonBox *>() : nullptr;
                    check(dialog && dialog->isVisible() && checkbox && buttons,
                          "appearance preferences expose the same command setting");
                    check(checkbox->isChecked() == coloured->isChecked(), "preferences initially mirror the View action");
                    checkbox->setChecked(enabled); inspected = true;
                    buttons->button(QDialogButtonBox::Save)->click();
                } catch (const std::exception &error) {
                    failure = QString::fromUtf8(error.what()); if (dialog) dialog->reject();
                }
            });
            auto *action = window.findChild<QAction *>("applicationSettings");
            check(action, "settings action is available"); action->trigger();
            check(failure.isEmpty(), qPrintable(failure));
            check(inspected, "preferences were inspected synchronously"); assertStyle(enabled);
        };
        preferences(false); preferences(true);
        check(window.editor()->source() == originalSource, "appearance changes preserve the student's program");
        auto *dock = window.findChild<QDockWidget *>("commandsDock");
        check(dock && dock->isVisible() && !dock->features().testFlag(QDockWidget::DockWidgetClosable),
              "actual command dock is visible without a close feature");
        check(!dock->close() && dock->isVisible(), "actual command dock rejects close events");
        check(!dock->toggleViewAction()->isVisible() && !dock->toggleViewAction()->isEnabled(),
              "actual command dock exposes no context-menu hide action");
        dock->hide(); window.updateWorkspaceVisibility();
        check(dock->isVisible(), "text workspace restores an accidentally hidden command dock");
        window.m_workspace->setCurrentIndex(1); QApplication::processEvents();
        check(!dock->isVisible(), "2D workspace hides the text catalogue");
        window.m_workspace->setCurrentIndex(0); QApplication::processEvents();
        check(dock->isVisible(), "returning to text restores the command catalogue");
        inspectDevicePolicy();
        QSettings().setValue("tools/python", temporary.filePath("unavailable-test-python"));
        inspectDiscovery(window);
        inspectProgramUpload(window);
        QSettings().remove("tools/python");
        inspectMemory(window);
        inspectProgramTabs(temporary);
        check(window.m_zmDevice->isConnected() == false, "the complete UI test never establishes a hardware connection");
        {
            studio::MainWindow ev3;
            ev3.m_world->loadScene(studio::World::defaultScene("empty"));
            ev3.m_contextRobot = 0;
            check(studio::ControllerProfile::resourceGroup(ev3.m_world->robotConfig(0)).isEmpty(),
                  "Native EV3 commands have no JSON catalogue in the removed examples directory");
            const auto helper = temporary.filePath("unassigned-helper.py");
            write(helper, "# A general helper with no assigned Python controller\nvalue = 1\n");
            metadataWarnings.clear();
            const auto previous = qInstallMessageHandler(captureMetadataWarning);
            ev3.openSource(helper);
            ev3.refreshPortAliases();
            qInstallMessageHandler(previous);
            check(metadataWarnings.isEmpty(), "An unassigned Python helper never reads a missing EV3 JSON catalogue");
            auto *editor = ev3.editor();
            auto *completion = editor ? editor->findChild<QCompleter *>() : nullptr;
            check(editor && editor->language() == "python" && completion,
                  "The unassigned helper still opens in an ordinary Python editor");
            bool foreignApi = false;
            for (int row = 0; row < completion->model()->rowCount(); ++row)
                foreignApi |= completion->model()->index(row, 0).data(Qt::UserRole).toString().startsWith("rcu.");
            check(!foreignApi, "An EV3 helper does not receive unrelated ZMROBO API completions");
            ev3.m_dirty = false;
            editor->document()->setModified(false);
        }
        window.m_dirty = false;
        for (auto *editor : window.findChildren<studio::CodeEditor *>()) editor->document()->setModified(false);
        std::cout << checks << " real View/command/connection UI checks passed\n";
    } catch (const std::exception &error) {
        std::cerr << "FAIL after " << checks << " checks: " << error.what() << '\n'; return 1;
    }
}
