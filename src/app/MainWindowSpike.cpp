#include "Localization.h"
#include "MainWindow.h"
#include "PythonRunner.h"
#include "../blocks/BlocksEditor.h"
#include "../device/SpikeConnection.h"
#include "../sim/World.h"
#include "../ui/ScrollSafeSpinBox.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QVBoxLayout>

namespace studio {
namespace {
QString spikeName(const QJsonObject &state) {
    const auto firmware = state["firmware"] == "pybricks" ? "Pybricks" : "LEGO";
    const auto productName = state["productName"].toString();
    const auto model = productName.isEmpty() ? QStringLiteral("SPIKE %1").arg(state["model"].toString()) : productName;
    return QStringLiteral("%1 · %2").arg(model, QString::fromLatin1(firmware));
}
}

bool MainWindow::editingSpike() const {
    return editorRobotProfile(editor())["controller"] == "SPIKE";
}

void MainWindow::initializeSpikeConnection() {
    m_spikeDevice = new SpikeConnection(this);
    connect(m_spikeDevice, &SpikeConnection::output, this, &MainWindow::log);
    connect(m_spikeDevice, &SpikeConnection::changed, this, &MainWindow::refreshHardwareControls);
    connect(m_spikeDevice, &SpikeConnection::finished, this,
            [this](const QString &action, const QString &error, const QJsonObject &result) {
        if (!error.isEmpty()) {
            if (action != "scan" && action != "connect") {
                const auto message = Localization::displayText(error);
                log(message);
                statusBar()->showMessage(message, 8500);
            }
        } else if (action == "upload" || action == "play") {
            if (action == "upload") showUploadToast();
            const auto destination = result["slot"].isDouble()
                ? tr("ячейка %1").arg(result["slot"].toInt()) : tr("память хаба");
            const auto status = (action == "play" ? tr("SPIKE принял команду запуска «%1» (%2)")
                                                   : tr("SPIKE подтвердил передачу «%1» (%2)"))
                .arg(result["name"].toString(), destination);
            m_stateLabel->setText(status);
            statusBar()->showMessage(status, 8500);
        } else if (action == "stop") {
            m_stateLabel->setText(studio::Localization::text("SPIKE остановлен"));
        }
    });
}

bool MainWindow::connectSpike() {
    if (m_spikeDevice->busy()) return false;
    QDialog dialog(this);
    dialog.setObjectName("spikeConnectionDialog");
    dialog.setWindowTitle(studio::Localization::text("Подключение SPIKE"));
    dialog.setMinimumWidth(440);
    auto *layout = new QVBoxLayout(&dialog);
    auto *transportForm = new QFormLayout;
    auto *transport = new QComboBox;
    transport->setObjectName("spikeConnectionTransport");
    transport->addItem(QStringLiteral("Bluetooth"), QStringLiteral("ble"));
    transport->addItem(QStringLiteral("USB"), QStringLiteral("usb"));
    const auto previousTransport = m_spikeDevice->connected() ? m_spikeDevice->state()["transport"].toString()
        : QSettings().value("spike/transport", QStringLiteral("ble")).toString();
    transport->setCurrentIndex(previousTransport == "usb" ? 1 : 0);
    transportForm->addRow(Localization::text("Способ подключения"), transport);
    layout->addLayout(transportForm);
    const auto isUsb = [transport] { return transport->currentData().toString() == "usb"; };
    auto *guide = new QLabel;
    guide->setWordWrap(true);
    layout->addWidget(guide);
    const auto updateGuide = [guide, isUsb] {
        guide->setText(isUsb() ? Localization::text("Включи хаб и подключи его USB-кабелем для передачи данных.")
                               : Localization::text("Включи хаб и коротко нажми кнопку Bluetooth на нём."));
    };
    auto *found = new QComboBox;
    found->setObjectName("spikeDevicePicker");
    layout->addWidget(found);
    auto *status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *slotForm = new QFormLayout;
    auto *slot = new ScrollSafeSpinBox<QSpinBox>;
    slot->setObjectName("spikeProgramSlot");
    slot->setRange(0, 19);
    slot->setValue(QSettings().value("spike/primeSlot", 0).toInt());
    slotForm->addRow(studio::Localization::text("Номер программы на хабе"), slot);
    layout->addLayout(slotForm);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    buttons->button(QDialogButtonBox::Close)->setText(studio::Localization::text("Закрыть"));
    auto *scan = buttons->addButton(studio::Localization::text("Найти хабы"), QDialogButtonBox::ActionRole);
    auto *disconnect = buttons->addButton(studio::Localization::text("Отключить"), QDialogButtonBox::ActionRole);
    auto *accept = buttons->addButton(studio::Localization::text("Подключить"), QDialogButtonBox::AcceptRole);
    layout->addWidget(buttons);
    const auto update = [this, transport, found, accept, scan, disconnect, slotForm, slot, status] {
        const bool connected = m_spikeDevice->connected();
        const bool busy = m_spikeDevice->busy();
        transport->setEnabled(!busy && !connected);
        scan->setEnabled(!busy && !connected);
        found->setEnabled(!busy && !connected);
        disconnect->setEnabled(!busy && connected);
        accept->setText(connected ? studio::Localization::text("Готово") : studio::Localization::text("Подключить"));
        accept->setEnabled(!busy && (connected || found->currentIndex() >= 0));
        const auto &state = m_spikeDevice->state();
        const bool showSlot = state["firmware"] == "lego";
        slot->setVisible(showSlot);
        if (auto *label = slotForm->labelForField(slot)) label->setVisible(showSlot);
        if (connected) {
            const auto link = state["transport"] == "usb" ? QStringLiteral("USB") : QStringLiteral("Bluetooth");
            status->setText(QStringLiteral("%1 · %2 · %3\n%4")
                .arg(spikeName(state), state["version"].toString(), link, state["name"].toString()));
        }
    };
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(scan, &QPushButton::clicked, &dialog, [this, transport, found, status, isUsb] {
        found->clear();
        status->setText(isUsb() ? Localization::text("Ищем хабы по USB…")
                               : Localization::text("Ищем хабы по Bluetooth…"));
        m_spikeDevice->request("scan", {{"transport", transport->currentData().toString()}});
    });
    connect(transport, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, [updateGuide, scan] {
        updateGuide();
        scan->click();
    });
    connect(disconnect, &QPushButton::clicked, &dialog, [this] {
        m_spikeDevice->request("disconnect");
    });
    connect(accept, &QPushButton::clicked, &dialog, [this, &dialog, transport, found, status] {
        if (m_spikeDevice->connected()) dialog.accept();
        else if (found->currentIndex() >= 0) {
            status->setText(studio::Localization::text("Подключаем хаб…"));
            m_spikeDevice->request("connect", {{"address", found->currentData().toString()},
                                              {"transport", transport->currentData().toString()}});
        }
    });
    connect(found, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, update);
    connect(m_spikeDevice, &SpikeConnection::changed, &dialog, update);
    connect(m_spikeDevice, &SpikeConnection::devicesFound, &dialog, [transport, found, status, isUsb](const QJsonArray &devices) {
        for (const auto &value : devices) {
            const auto device = value.toObject();
            if (device["transport"].toString(QStringLiteral("ble")) != transport->currentData().toString()) continue;
            const auto address = device["address"].toString(device["id"].toString());
            if (address.isEmpty()) continue;
            auto name = device["name"].toString(address);
            const auto firmware = device["firmware"].toString();
            if (firmware == "pybricks") name += QStringLiteral(" · Pybricks");
            if (firmware == "lego") name += QStringLiteral(" · LEGO");
            found->addItem(name, address);
        }
        if (found->count())
            status->setText(Localization::text("Выбери свой хаб."));
        else
            status->setText(isUsb() ? Localization::text("Хабы не найдены по USB. Проверь кабель и попробуй снова.")
                                   : Localization::text("Хабы не найдены. Проверь Bluetooth и попробуй снова."));
    });
    connect(m_spikeDevice, &SpikeConnection::finished, &dialog,
            [status](const QString &action, const QString &error) {
                if (!error.isEmpty()) status->setText(Localization::displayText(error));
                else if (action == "disconnect") status->setText(Localization::text("Хаб отключён."));
            });
    updateGuide();
    update();
    if (!m_spikeDevice->connected()) QTimer::singleShot(0, scan, &QPushButton::click);
    const auto result = dialog.exec();
    m_spikeDevice->cancelConnectionAttempt();
    if (result != QDialog::Accepted || !m_spikeDevice->connected()) return false;
    QSettings settings;
    settings.setValue("spike/transport", transport->currentData());
    if (m_spikeDevice->state()["firmware"] == "lego") settings.setValue("spike/primeSlot", slot->value());
    return true;
}

void MainWindow::sendSpikeProgram(const QString &file, const QString &source, bool play) {
    if (m_spikeDevice->busy() || (!m_spikeDevice->connected() && !connectSpike())) return;
    const auto &state = m_spikeDevice->state();
    auto profile = editorRobotProfile(editor());
    const auto configured = m_world->robotConfig(m_contextRobot);
    if (!profile.contains("id") && configured["controller"] == "SPIKE") profile = configured;
    const auto model = profile["spikeModel"].toString();
    if (!model.isEmpty() && state["model"] != model) {
        statusBar()->showMessage(studio::Localization::text("В настройках программы выбран SPIKE ") + model + '.', 8500);
        return;
    }
    const auto firmware = profile["spikeFirmware"].toString();
    if (!firmware.isEmpty() && state["firmware"] != firmware) {
        statusBar()->showMessage(studio::Localization::text("Проверь прошивку SPIKE в настройках робота и на подключённом хабе."), 8500);
        return;
    }
    const bool lego = state["firmware"] == "lego";
    const int slot = lego ? QSettings().value("spike/primeSlot", 0).toInt() : state["slot"].toInt();
    m_spikeDevice->request(play ? "play" : "upload",
        {{"file", QFileInfo(file).absoluteFilePath()}, {"source", source}, {"slot", slot}});
}

void MainWindow::runOnSpike() {
    if (!programCompatible(m_contextRobot)) {
        log(studio::Localization::text("Выбери совместимую программу SPIKE."));
        return;
    }
    if (robotBlocksPageActive() && m_kind == "blocks" &&
            !m_blockProgramFiles.contains(m_contextRobot) && !m_dispatchingBlocks) {
        m_pendingBlocksAction = "spikeplay";
        m_blocks->requestCompile();
        return;
    }
    if (!prepareActiveBoundBlocks() || !saveSources()) return;
    auto file = activeProgramPath();
    if (file.endsWith(".zmblocks", Qt::CaseInsensitive)) file = m_programs.value(m_contextRobot, m_entry);
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "SPIKE", input.errorString());
        return;
    }
    const auto source = QString::fromUtf8(input.readAll());
    QString error;
    if (!m_python->check(file, source, &error)) {
        QMessageBox::warning(this, "SPIKE", error);
        return;
    }
    sendSpikeProgram(file, source, true);
}
}
