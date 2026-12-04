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
    return QStringLiteral("SPIKE %1 · %2").arg(state["model"].toString(), QString::fromLatin1(firmware));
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
    auto *guide = new QLabel(studio::Localization::text("Включи хаб и коротко нажми кнопку Bluetooth на нём."));
    guide->setWordWrap(true);
    layout->addWidget(guide);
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
    const auto update = [this, found, accept, scan, disconnect, slotForm, slot, status] {
        const bool connected = m_spikeDevice->connected();
        const bool busy = m_spikeDevice->busy();
        scan->setEnabled(!busy && !connected);
        found->setEnabled(!busy && !connected);
        disconnect->setEnabled(!busy && connected);
        accept->setText(connected ? studio::Localization::text("Готово") : studio::Localization::text("Подключить"));
        accept->setEnabled(!busy && (connected || found->currentIndex() >= 0));
        const auto &state = m_spikeDevice->state();
        const bool showSlot = state["firmware"] == "lego";
        slot->setVisible(showSlot);
        if (auto *label = slotForm->labelForField(slot)) label->setVisible(showSlot);
        if (connected) status->setText(QStringLiteral("%1 · %2\n%3")
            .arg(spikeName(state), state["version"].toString(), state["name"].toString()));
    };
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(scan, &QPushButton::clicked, &dialog, [this, found, status] {
        found->clear();
        status->setText(studio::Localization::text("Ищем хабы по Bluetooth…"));
        m_spikeDevice->request("scan");
    });
    connect(disconnect, &QPushButton::clicked, &dialog, [this, status] {
        status->setText(studio::Localization::text("Хаб отключён."));
        m_spikeDevice->request("disconnect");
    });
    connect(accept, &QPushButton::clicked, &dialog, [this, &dialog, found, status] {
        if (m_spikeDevice->connected()) dialog.accept();
        else if (found->currentIndex() >= 0) {
            status->setText(studio::Localization::text("Подключаем хаб…"));
            m_spikeDevice->request("connect", {{"address", found->currentData().toString()}});
        }
    });
    connect(found, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, update);
    connect(m_spikeDevice, &SpikeConnection::changed, &dialog, update);
    connect(m_spikeDevice, &SpikeConnection::devicesFound, &dialog, [found, status](const QJsonArray &devices) {
        for (const auto &value : devices) {
            const auto device = value.toObject();
            const QString firmware = device["firmware"] == "pybricks" ? "Pybricks" : "LEGO";
            found->addItem(device["name"].toString() + " · " + firmware, device["address"].toString());
        }
        status->setText(devices.isEmpty() ? studio::Localization::text("Хабы не найдены. Проверь Bluetooth и попробуй снова.") :
                                            studio::Localization::text("Выбери свой хаб."));
    });
    connect(m_spikeDevice, &SpikeConnection::finished, &dialog,
            [status](const QString &, const QString &error) {
                if (!error.isEmpty()) status->setText(Localization::displayText(error));
            });
    update();
    if (!m_spikeDevice->connected()) QTimer::singleShot(0, scan, &QPushButton::click);
    const auto result = dialog.exec();
    m_spikeDevice->cancelConnectionAttempt();
    if (result == QDialog::Accepted && m_spikeDevice->state()["firmware"] == "lego")
        QSettings().setValue("spike/primeSlot", slot->value());
    return result == QDialog::Accepted && m_spikeDevice->connected();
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
