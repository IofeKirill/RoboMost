#pragma once

#include "../app/Localization.h"

#include <QBoxLayout>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMap>
#include <QPushButton>
#include <QResizeEvent>
#include <QTabWidget>
#include <algorithm>
#include <functional>
#include <utility>

namespace studio {

class PortMapWidget final : public QWidget {
public:
    struct Port {
        QString id;
        QString label;
        QString group;
    };
    struct Device {
        QString label;
        QString port;
        QStringList compatible;
    };
    struct Binding {
        Port port;
        std::function<QJsonObject()> read;
        std::function<void(const QJsonObject &)> write;
        std::function<bool(const QJsonObject &)> accepts;
    };
    using Move = std::function<void(int device, int displaced, const QString &port)>;

    explicit PortMapWidget(QWidget *parent = nullptr) : QWidget(parent) {
        setObjectName("portMap");
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        m_columns = new QHBoxLayout;
        m_map = new QWidget(this);
        m_portsLayout = new QVBoxLayout(m_map);
        m_portsLayout->setContentsMargins(0, 0, 0, 0);
        m_columns->addWidget(m_map, 3);
        m_devicesList = new QListWidget(this);
        m_devicesList->setObjectName("portMapDevices");
        m_devicesList->setAccessibleName(Localization::text("Подключённые устройства"));
        m_devicesList->setMinimumHeight(108);
        m_columns->addWidget(m_devicesList, 2);
        layout->addLayout(m_columns, 1);
        m_status = new QLabel(this);
        m_status->setWordWrap(true);
        layout->addWidget(m_status);
        m_swap = new QPushButton(Localization::text("Поменять местами"), this);
        m_swap->setObjectName("swapPortDevices");
        layout->addWidget(m_swap, 0, Qt::AlignLeft);
        connect(m_devicesList, &QListWidget::currentRowChanged, this, [this] {
            m_pending.clear();
            refresh();
        });
        connect(m_swap, &QPushButton::clicked, this, [this] { moveTo(m_pending); });
    }

    void setConnections(QList<Port> ports, QList<Device> devices, Move onMove, const QString &selected = {}) {
        m_ports = std::move(ports);
        m_devices = std::move(devices);
        m_move = std::move(onMove);
        m_pending.clear();
        while (auto *item = m_portsLayout->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        m_buttons.clear();
        QMap<QString, QGridLayout *> groups;
        QMap<QString, int> counts;
        for (const auto &port : m_ports) {
            auto *&grid = groups[port.group];
            if (!grid) {
                auto *group = new QGroupBox(Localization::displayText(port.group), m_map);
                grid = new QGridLayout(group);
                m_portsLayout->addWidget(group);
            }
            const int index = counts[port.group]++;
            auto *button = new QPushButton(m_map);
            button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            button->setMinimumSize(48, 36);
            button->setCheckable(true);
            button->setAutoDefault(false);
            button->setProperty("portId", port.id);
            grid->addWidget(button, index / 4, index % 4);
            grid->setColumnStretch(index % 4, 1);
            m_buttons.append(button);
            connect(button, &QPushButton::clicked, this, [this, id = port.id] { pickPort(id); });
        }
        m_portsLayout->addStretch();
        m_devicesList->clear();
        for (const auto &device : m_devices) m_devicesList->addItem(device.label);
        m_devicesList->setCurrentRow(selected.isEmpty() ? (m_devices.size() == 1 ? 0 : -1) : deviceAt(selected));
        refresh();
    }

    static void addTab(QVBoxLayout &layout, QWidget *details, QList<Binding> bindings, const QString &selected = {}) {
        auto *tabs = new QTabWidget(layout.parentWidget());
        auto *map = new PortMapWidget(tabs);
        tabs->addTab(map, Localization::text("Подключения"));
        tabs->addTab(details, Localization::text("Типы и имена"));
        layout.insertWidget(0, tabs, 1);
        const auto load = [map, bindings, selected] {
            QList<Port> ports;
            QList<Device> devices;
            for (const auto &binding : bindings) {
                ports.append(binding.port);
                const auto state = binding.read();
                const auto title = state.value("title").toString();
                if (title.isEmpty()) continue;
                Device device{title, binding.port.id, {}};
                for (const auto &target : bindings)
                    if (target.accepts(state)) device.compatible.append(target.port.id);
                devices.append(device);
            }
            map->setConnections(ports, devices, [bindings, map](int device, int, const QString &to) {
                const auto from = map->m_devices.at(device).port;
                const auto match = [&](const QString &id) {
                    return std::find_if(bindings.cbegin(), bindings.cend(), [&](const Binding &row) { return row.port.id == id; });
                };
                const auto one = match(from), two = match(to);
                if (one == bindings.cend() || two == bindings.cend()) return;
                const auto first = one->read(), second = two->read();
                one->write(second);
                two->write(first);
            }, selected);
        };
        connect(tabs, &QTabWidget::currentChanged, map, [load](int index) { if (index == 0) load(); });
        load();
    }

    void loadPins(const QList<QPair<QString, QComboBox *>> &pinRows) {
        QMap<QString, Port> byPin;
        QList<Device> devices;
        for (const auto &[label, control] : pinRows) {
            Device device{label, control->currentData().toString(), {}};
            for (int i = 0; i < control->count(); ++i) {
                const auto pin = control->itemData(i).toString();
                device.compatible.append(pin);
                if (!pin.isEmpty()) byPin[pin] = {pin, pin, pin.startsWith('A') ? QStringLiteral("Аналоговые контакты")
                                                                                 : QStringLiteral("Цифровые контакты")};
            }
            devices.append(device);
        }
        auto ports = byPin.values();
        std::sort(ports.begin(), ports.end(), [](const Port &a, const Port &b) {
            if (a.id.front() != b.id.front()) return a.id.front() < b.id.front();
            return a.id.mid(1).toInt() < b.id.mid(1).toInt();
        });
        setConnections(ports, devices, [pinRows](int device, int displaced, const QString &pin) {
            auto *source = pinRows.at(device).second;
            const auto previous = source->currentData().toString();
            if (displaced >= 0) {
                auto *other = pinRows.at(displaced).second;
                other->setCurrentIndex(other->findData(previous));
            }
            source->setCurrentIndex(source->findData(pin));
        });
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        m_columns->setDirection(event->size().width() < 535 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    }

private:
    QBoxLayout *m_columns;
    QWidget *m_map;
    QVBoxLayout *m_portsLayout;
    QListWidget *m_devicesList;
    QLabel *m_status;
    QPushButton *m_swap;
    QList<Port> m_ports;
    QList<Device> m_devices;
    QList<QPushButton *> m_buttons;
    QString m_pending;
    Move m_move;

    int deviceAt(const QString &port) const {
        if (port.isEmpty()) return -1;
        for (int i = 0; i < m_devices.size(); ++i)
            if (m_devices[i].port == port) return i;
        return -1;
    }

    QString portLabel(const QString &id) const {
        for (const auto &port : m_ports)
            if (port.id == id) return port.label;
        return Localization::text("Не подключён");
    }

    void pickPort(const QString &port) {
        const int selected = m_devicesList->currentRow();
        const int occupant = deviceAt(port);
        if (selected < 0 || occupant == selected) {
            m_devicesList->setCurrentRow(occupant);
        } else if (occupant < 0) {
            moveTo(port);
        } else {
            m_pending = m_devices[occupant].compatible.contains(m_devices[selected].port) ? port : QString();
        }
        refresh();
    }

    void moveTo(const QString &port) {
        const int selected = m_devicesList->currentRow();
        if (selected < 0 || !m_devices[selected].compatible.contains(port)) return;
        const auto previous = m_devices[selected].port;
        const int displaced = deviceAt(port);
        if (displaced >= 0 && !m_devices[displaced].compatible.contains(previous)) return;
        if (m_move) m_move(selected, displaced, port);
        m_devices[selected].port = port;
        if (displaced >= 0) m_devices[displaced].port = previous;
        m_pending.clear();
        refresh();
    }

    void refresh() {
        const int selected = m_devicesList->currentRow();
        for (int i = 0; i < m_devices.size() && i < m_devicesList->count(); ++i) {
            const auto &device = m_devices.at(i);
            const auto caption = device.label + " · " + portLabel(device.port);
            m_devicesList->item(i)->setText(caption);
            m_devicesList->item(i)->setToolTip(caption);
        }
        for (int i = 0; i < m_buttons.size(); ++i) {
            const auto &port = m_ports[i];
            auto *button = m_buttons[i];
            const int at = deviceAt(port.id);
            const auto caption = at >= 0 ? m_devices[at].label : Localization::text("Свободен");
            const int textWidth = m_ports.size() <= 4 ? 106 : 76;
            button->setText(port.label + '\n' + button->fontMetrics().elidedText(caption, Qt::ElideRight, textWidth));
            button->setToolTip(port.label + " · " + caption);
            button->setAccessibleName(button->toolTip());
            button->setChecked(at >= 0 && at == selected);
            const bool exchange = at < 0 || selected < 0 || at == selected ||
                                  m_devices[at].compatible.contains(m_devices[selected].port);
            button->setEnabled(selected < 0 ? at >= 0 : exchange && m_devices[selected].compatible.contains(port.id));
        }
        const int displaced = deviceAt(m_pending);
        m_swap->setVisible(displaced >= 0 && selected >= 0);
        if (displaced >= 0 && selected >= 0) {
            const auto one = portLabel(m_devices[selected].port), two = portLabel(m_pending);
            m_status->setText(QStringLiteral("%1 · %2 → %3\n%4 · %3 → %2")
                .arg(m_devices[selected].label, one, two, m_devices[displaced].label));
        } else if (m_devices.isEmpty()) {
            m_status->setText(Localization::text("Добавь устройство во вкладке «Типы и имена»."));
        } else {
            m_status->setText(Localization::text(selected < 0 ? "Выбери устройство." : "Выбери порт для устройства."));
        }
    }
};

} // namespace studio
