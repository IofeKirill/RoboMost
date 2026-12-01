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
#include "device/ZMROBOConnection.h"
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
            auto *transport = dialog->findChild<QComboBox *>("zmTransport");
            auto *devices = dialog->findChild<QComboBox *>("zmDevicePicker");
            auto *mounts = dialog->findChild<QComboBox *>("zmMountPicker");
            auto *scan = dialog->findChild<QPushButton *>("zmScanDevices");
            auto *connect = dialog->findChild<QPushButton *>("connectZmDevice");
            auto *status = dialog->findChild<QLabel *>("zmDiscoveryStatus");
            check(transport && devices && mounts && scan && connect && status, "real discovery controls are present");
            check(!transport->isEditable() && !devices->isEditable() && !mounts->isEditable() &&
                      dialog->findChildren<QLineEdit *>().isEmpty(),
                  "connection and mount choices offer no manual text entry");
            check(devices->count() == 0 && !connect->isEnabled(), "Connect starts disabled without a discovered selection");
            using Device = studio::ZMROBOConnection;
            window.m_zmDevice->devicesFound(QJsonArray{QJsonObject{{"address", "wrong-transport"}}}, Device::Bluetooth);
            check(devices->count() == 0 && !connect->isEnabled(), "late results for a different transport are ignored");
            window.m_zmDevice->devicesFound({}, Device::USBSerial);
            check(!connect->isEnabled() && scan->isEnabled() && transport->isEnabled() &&
                      status->text().contains(QString::fromUtf8("Устройства не найдены")) &&
                      !status->text().contains(QString::fromUtf8("вручную")),
                  "empty search offers retry without a manual-address fallback");
            window.m_zmDevice->devicesFound(QJsonArray{QJsonObject{{"name", "Missing address"}},
                                                         QJsonObject{{"address", "   "}}}, Device::USBSerial);
            check(devices->count() == 0 && !connect->isEnabled(), "malformed discoveries cannot enable Connect");
            const QJsonArray usb{
                QJsonObject{{"address", "COM_REMOVED_H"}, {"name", "H-RCU USB"}},
                QJsonObject{{"address", "COM_OPAQUE_H"}, {"controller", "H"}},
                QJsonObject{{"port", "COM_TEST_1"}, {"name", "E6 USB"}, {"mountpoint", "/media/one"},
                            {"mountpoints", QJsonArray{"/media/one", "/media/two", "/media/one"}}},
                QJsonObject{{"address", "COM_TEST_2"}, {"name", "M6 USB"}}};
            window.m_zmDevice->devicesFound(usb, Device::USBSerial);
            check(devices->count() == 2 && devices->currentData().toString() == "COM_TEST_1" && connect->isEnabled(),
                  "USB discovery hides H-labelled and H-metadata rows while preserving supported devices");
            check(mounts->isVisible() && mounts->count() == 2 && !mounts->isEditable() &&
                      mounts->itemData(0).toString() == "/media/one" && mounts->itemData(1).toString() == "/media/two",
                  "USB mount choices contain only deduplicated discovered paths");
            mounts->setCurrentIndex(1);
            check(mounts->currentData().toString() == "/media/two", "user can select a discovered alternate USB mount");
            devices->setCurrentIndex(1);
            check(connect->isEnabled() && devices->currentData().toString() == "COM_TEST_2" &&
                      mounts->count() == 0 && mounts->isHidden(),
                  "changing a discovered device removes the previous device's mount choices");
            // Select the transport under a signal blocker: this tests the real
            // result/filter handlers without invoking system USB/Bluetooth APIs.
            {
                QSignalBlocker block(transport);
                transport->setCurrentIndex(transport->findData(int(Device::Bluetooth)));
            }
            window.m_zmDevice->devicesFound(QJsonArray{
                QJsonObject{{"address", "00:00:00:00:00:01"}, {"model", "H-RCU"}},
                QJsonObject{{"address", "00:00:00:00:00:02"}, {"name", "RCU_H"}},
                QJsonObject{{"address", "AA:BB:CC:DD:EE:FF"}, {"name", "E7 Bluetooth motor H"}}},
                Device::Bluetooth);
            check(devices->count() == 1 && connect->isEnabled() && mounts->isHidden() &&
                      devices->currentData().toString() == "AA:BB:CC:DD:EE:FF",
                  "Bluetooth selects only a discovered address without exposing mount editing");
            {
                QSignalBlocker block(transport);
                transport->setCurrentIndex(transport->findData(int(Device::USBStorage)));
            }
            window.m_zmDevice->devicesFound(QJsonArray{
                QJsonObject{{"path", "/media/OPAQUE_REMOVED"}, {"name", "ZMROBO HRCU"}},
                QJsonObject{{"path", "/media/ROBOT_TEST"},
                                                                   {"name", "H USB disk"},
                                                                   {"mountpoint", "/media/ROBOT_TEST"}}}, Device::USBStorage);
            check(devices->count() == 1 && connect->isEnabled() && mounts->isHidden() &&
                      devices->currentData().toString() == "/media/ROBOT_TEST",
                  "USB storage uses only its discovered path");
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
}

int main(int argc, char **argv) {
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
        inspectDiscovery(window);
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
