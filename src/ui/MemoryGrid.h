#pragma once

#include "../sim/ZMRobotData.h"
#include <QGridLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <array>
#include <cmath>
#include <functional>
#include <utility>

namespace studio {
class MemoryGrid final : public QWidget {
public:
    explicit MemoryGrid(std::function<void(const QJsonObject &)> changed, QWidget *parent = nullptr)
        : QWidget(parent), m_changed(std::move(changed)) {
        auto *layout = new QVBoxLayout(this);
        auto *paging = new QHBoxLayout;
        m_previous = new QPushButton(QStringLiteral("←"), this);
        m_next = new QPushButton(QStringLiteral("→"), this);
        m_previous->setToolTip(QStringLiteral("Предыдущие ячейки"));
        m_next->setToolTip(QStringLiteral("Следующие ячейки"));
        m_range = new QLabel(this);
        m_range->setAlignment(Qt::AlignCenter);
        paging->addWidget(m_previous);
        paging->addWidget(m_range, 1);
        paging->addWidget(m_next);
        layout->addLayout(paging);
        auto *scroll = new QScrollArea(this);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        auto *body = new QWidget(scroll);
        auto *fields = new QGridLayout(body);
        fields->setContentsMargins(0, 0, 0, 0);
        fields->setVerticalSpacing(5);
        for (int i = 0; i < PageSize; ++i) {
            auto *label = new QLabel(body);
            auto *input = new QLineEdit(body);
            input->setMinimumWidth(36);
            input->setMaximumWidth(115);
            input->setAlignment(Qt::AlignRight);
            fields->addWidget(label, i / 4, 2 * (i % 4), Qt::AlignRight);
            fields->addWidget(input, i / 4, 2 * (i % 4) + 1);
            m_labels[i] = label;
            m_inputs[i] = input;
            connect(input, &QLineEdit::editingFinished, this, [this, i] { commit(i); });
        }
        fields->setRowStretch(PageSize / 4, 1);
        scroll->setWidget(body);
        layout->addWidget(scroll, 1);
        connect(m_previous, &QPushButton::clicked, this, [this] { --m_page; refresh(); });
        connect(m_next, &QPushButton::clicked, this, [this] { ++m_page; refresh(); });
        refresh();
    }

    void setValues(const QJsonObject &values) {
        if (m_values == values) return;
        m_values = values;
        refresh();
    }

private:
    static constexpr int PageSize = 64;
    static constexpr int CellCount = ZMRobotData::MemoryCellCount;
    int m_page = 0;
    QJsonObject m_values;
    std::array<QLabel *, PageSize> m_labels{};
    std::array<QLineEdit *, PageSize> m_inputs{};
    QPushButton *m_previous, *m_next;
    QLabel *m_range;
    std::function<void(const QJsonObject &)> m_changed;

    void refresh() {
        const int start = m_page * PageSize + 1;
        m_range->setText(QStringLiteral("%1–%2 / %3").arg(start).arg(qMin(start + PageSize - 1, CellCount)).arg(CellCount));
        m_previous->setEnabled(m_page > 0);
        m_next->setEnabled(start + PageSize <= CellCount);
        for (int i = 0; i < PageSize; ++i) {
            const int number = start + i;
            auto *input = m_inputs[i];
            m_labels[i]->setVisible(number <= CellCount);
            input->setVisible(number <= CellCount);
            m_labels[i]->setNum(number);
            input->setAccessibleName(QStringLiteral("Ячейка %1").arg(number));
            input->setText(QString::number(m_values.value(QString::number(number)).toDouble(), 'g', 15));
        }
    }

    void commit(int index) {
        const auto key = QString::number(m_page * PageSize + index + 1);
        auto *input = m_inputs[index];
        if (m_page * PageSize + index >= CellCount) return;
        const double previous = m_values.value(key).toDouble();
        bool valid = false;
        const double value = input->text().trimmed().replace(',', '.').toDouble(&valid);
        if (!valid || !std::isfinite(value) || std::abs(value) > 1e9) {
            input->setText(QString::number(previous, 'g', 15));
            return;
        }
        if (previous == value) return;
        if (value == 0) m_values.remove(key);
        else m_values[key] = value;
        if (m_changed) m_changed(m_values);
    }
};
}
