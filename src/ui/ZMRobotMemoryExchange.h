#pragma once

#include "../app/Localization.h"
#include "../device/ZMROBOConnection.h"
#include "../sim/ZMRobotData.h"

#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>
#include <functional>
#include <utility>

namespace studio {

class ZMRobotMemoryExchange final : public QWidget {
public:
    ZMRobotMemoryExchange(ZMROBOConnection &device, QString controller,
                          std::function<QJsonObject()> readProject,
                          std::function<void(const QJsonObject &)> applyToProject,
                          std::function<void()> connectRobot, QWidget *parent)
        : QWidget(parent), m_device(device), m_controller(std::move(controller)),
          m_readProject(std::move(readProject)), m_applyToProject(std::move(applyToProject)) {
        auto *layout = new QVBoxLayout(this);
        auto *connection = new QHBoxLayout;
        m_deviceLabel = new QLabel(this);
        m_deviceLabel->setTextFormat(Qt::PlainText);
        m_deviceLabel->setWordWrap(true);
        m_connect = new QPushButton(Localization::text("Подключение ZMROBO…"), this);
        connection->addWidget(m_deviceLabel, 1);
        connection->addWidget(m_connect);
        layout->addLayout(connection);

        m_table = new QTableWidget(ZMRobotData::MemoryCellCount, 3, this);
        m_table->setObjectName(QStringLiteral("zmRobotMemoryTable"));
        m_table->setHorizontalHeaderLabels({Localization::text("Выбор"),
                                           Localization::text("В программе"), Localization::text("На роботе")});
        m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        for (int row = 0; row < m_table->rowCount(); ++row) {
            auto *check = new QTableWidgetItem;
            check->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            check->setCheckState(Qt::Unchecked);
            m_table->setItem(row, 0, check);
            for (int column = 1; column < m_table->columnCount(); ++column) {
                auto *value = new QTableWidgetItem;
                value->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                m_table->setItem(row, column, value);
            }
        }
        layout->addWidget(m_table, 1);

        auto *actions = new QHBoxLayout;
        m_read = new QPushButton(Localization::text("Считать с робота"), this);
        m_select = new QPushButton(Localization::text("Выбрать различия"), this);
        m_apply = new QPushButton(Localization::text("Применить к программе"), this);
        m_write = new QPushButton(Localization::text("Записать в робота"), this);
        m_read->setObjectName(QStringLiteral("readZMRobotMemory"));
        m_write->setObjectName(QStringLiteral("writeZMRobotMemory"));
        for (auto *button : {m_read, m_select, m_apply, m_write}) actions->addWidget(button);
        layout->addLayout(actions);
        m_status = new QLabel(this);
        m_status->setTextFormat(Qt::PlainText);
        m_status->setWordWrap(true);
        layout->addWidget(m_status);

        connect(m_connect, &QPushButton::clicked, this, std::move(connectRobot));
        connect(m_read, &QPushButton::clicked, this, [this] { readRobot(); });
        connect(m_select, &QPushButton::clicked, this, [this] { selectDifferences(); });
        connect(m_apply, &QPushButton::clicked, this, [this] { applySelected(); });
        connect(m_write, &QPushButton::clicked, this, [this] { writeSelected(); });
        connect(m_table, &QTableWidget::itemChanged, this, [this] { refreshControls(); });
        connect(&m_device, &ZMROBOConnection::connectedChanged, this, [this] {
            m_robotCells = {};
            m_pendingAddress.clear();
            m_status->clear();
            refresh();
        });
        connect(&m_device, &ZMROBOConnection::runningChanged, this, [this](bool running) {
            if (running) m_robotCells = {};
            refresh();
        });
        connect(&m_device, &ZMROBOConnection::operationFinished, this, [this] { refreshControls(); });
        connect(&m_device, &ZMROBOConnection::memoryFinished, this,
                [this](const QString &action, const QJsonObject &cells, const QString &error) {
            finish(action, cells, error);
        });
        refresh();
    }

    void refresh() {
        m_projectCells = m_readProject();
        const QSignalBlocker blocked(m_table);
        for (int row = 0; row < m_table->rowCount(); ++row) {
            const auto key = addressAt(row);
            const auto robot = m_robotCells.value(key);
            m_table->item(row, 1)->setText(QString::number(m_projectCells.value(key).toDouble(), 'g', 15));
            m_table->item(row, 2)->setText(robot.isDouble() ? QString::number(robot.toInt()) : QStringLiteral("—"));
            auto *check = m_table->item(row, 0);
            check->setFlags(robot.isDouble() ? Qt::ItemIsEnabled | Qt::ItemIsUserCheckable : Qt::NoItemFlags);
            if (!robot.isDouble()) check->setCheckState(Qt::Unchecked);
        }
        refreshControls();
    }

private:
    ZMROBOConnection &m_device;
    QString m_controller;
    std::function<QJsonObject()> m_readProject;
    std::function<void(const QJsonObject &)> m_applyToProject;
    QJsonObject m_projectCells, m_robotCells, m_pendingWrite;
    QString m_pendingAction, m_pendingAddress;
    ZMROBOConnection::Transport m_pendingTransport = ZMROBOConnection::USBSerial;
    QTableWidget *m_table = nullptr;
    QLabel *m_deviceLabel = nullptr, *m_status = nullptr;
    QPushButton *m_connect = nullptr, *m_read = nullptr, *m_select = nullptr, *m_apply = nullptr, *m_write = nullptr;

    static QString addressAt(int row) { return QString::number(row + 1); }

    bool canExchange() const {
        const auto model = m_device.controllerModel();
        return m_device.transport() != ZMROBOConnection::USBStorage && !model.isEmpty()
            && (m_controller.isEmpty() || m_controller == model);
    }

    bool ready() const {
        return canExchange() && !m_device.running() && !m_device.busy() && m_pendingAction.isEmpty();
    }

    bool differs(const QString &key) const {
        const auto robot = m_robotCells.value(key);
        return robot.isDouble() && robot.toDouble() != m_projectCells.value(key).toDouble();
    }

    QJsonObject selectedValues(bool fromRobot) const {
        QJsonObject selected;
        for (int row = 0; row < m_table->rowCount(); ++row) {
            const auto key = addressAt(row);
            if (m_table->item(row, 0)->checkState() == Qt::Checked && differs(key))
                selected[key] = (fromRobot ? m_robotCells : m_projectCells).value(key).toDouble();
        }
        return selected;
    }

    void refreshControls() {
        const bool available = canExchange();
        const auto model = m_device.controllerModel();
        if (available) {
            m_deviceLabel->setText(m_device.running() ? Localization::text("Останови программу на роботе перед обменом ячейками.")
                : Localization::text("Контроллер %1 · %2").arg(model, m_device.name()));
        } else if (m_device.isConnected() && m_device.transport() != ZMROBOConnection::USBStorage && !model.isEmpty()) {
            m_deviceLabel->setText(Localization::text("Для этой программы нужен контроллер %1.").arg(m_controller));
        } else {
            m_deviceLabel->setText(Localization::text("Подключи контроллер по USB в режиме отладки или по Bluetooth."));
        }
        const bool idle = ready();
        const bool selected = !selectedValues(false).isEmpty();
        m_connect->setVisible(!available);
        m_connect->setEnabled(!m_device.busy() && m_pendingAction.isEmpty());
        m_read->setEnabled(idle);
        m_select->setEnabled(idle && !m_robotCells.isEmpty());
        m_apply->setEnabled(idle && selected);
        m_write->setEnabled(idle && selected);
    }

    void selectDifferences() {
        const QSignalBlocker blocked(m_table);
        for (int row = 0; row < m_table->rowCount(); ++row)
            m_table->item(row, 0)->setCheckState(differs(addressAt(row)) ? Qt::Checked : Qt::Unchecked);
        refreshControls();
    }

    void start(const QString &action, const QString &status) {
        m_pendingAction = action;
        m_pendingAddress = m_device.address();
        m_pendingTransport = m_device.transport();
        m_status->setText(status);
        refreshControls();
    }

    void readRobot() {
        if (!ready()) return;
        QJsonArray addresses;
        for (int address = 1; address <= ZMRobotData::MemoryCellCount; ++address) addresses.append(address);
        start(QStringLiteral("read_memory"), Localization::text("Читаем ячейки робота…"));
        if (!m_device.readMemory(addresses)) m_pendingAction.clear();
        refreshControls();
    }

    void applySelected() {
        if (!ready()) return;
        const auto values = selectedValues(true);
        if (values.isEmpty()) return;
        m_applyToProject(values);
        m_status->setText(Localization::text("Ячеек перенесено в программу — %1.").arg(values.size()));
        refresh();
    }

    void writeSelected() {
        if (!ready()) return;
        const auto values = selectedValues(false);
        if (values.isEmpty()) return;
        for (auto it = values.begin(); it != values.end(); ++it) {
            const double value = it.value().toDouble();
            if (!std::isfinite(value) || value != std::trunc(value) || value < 0 || value > 4095) {
                m_status->setText(Localization::text("Ячейка %1 должна содержать целое число от 0 до 4095.").arg(it.key()));
                return;
            }
        }
        m_pendingWrite = values;
        start(QStringLiteral("write_memory"), Localization::text("Записываем и проверяем ячейки…"));
        if (!m_device.writeMemory(values)) {
            m_pendingAction.clear();
            m_pendingWrite = {};
        }
        refreshControls();
    }

    void finish(const QString &action, const QJsonObject &cells, const QString &error) {
        if (action != m_pendingAction) return;
        m_pendingAction.clear();
        const auto attempted = std::exchange(m_pendingWrite, QJsonObject{});
        if (m_pendingAddress != m_device.address() || m_pendingTransport != m_device.transport() || !canExchange()) {
            refresh();
            return;
        }
        const bool reading = action == "read_memory";
        if (reading) m_robotCells = {};
        else for (auto it = attempted.begin(); it != attempted.end(); ++it) m_robotCells.remove(it.key());
        for (auto it = cells.begin(); it != cells.end(); ++it) m_robotCells[it.key()] = it.value();
        const auto status = reading ? Localization::text("Ячеек считано — %1.")
                                    : Localization::text("Ячеек подтверждено на роботе — %1.");
        auto summary = status.arg(cells.size());
        if (!error.isEmpty()) summary += "\n" + Localization::displayText(error);
        m_status->setText(summary);
        refresh();
    }
};

} // namespace studio
