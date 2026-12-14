#pragma once

#include <QComboBox>
#include <QList>
#include <QSet>
#include <QSignalBlocker>
#include <QStandardItemModel>

namespace studio::MotorRoles {
inline void update(const QList<QComboBox *> &rows, const QSet<QString> &exclusive,
                   const QString &other = QStringLiteral("aux")) {
    QSet<QString> assigned;
    for (auto *row : rows) {
        const auto role = row->currentData().toString();
        if (!row->isEnabled() || (exclusive.contains(role) && assigned.contains(role))) {
            const QSignalBlocker blocker(row);
            row->setCurrentIndex(row->findData(other));
        } else if (exclusive.contains(role)) {
            assigned.insert(role);
        }
    }
    for (auto *row : rows) {
        auto *model = qobject_cast<QStandardItemModel *>(row->model());
        for (const auto &role : exclusive) {
            auto *item = model ? model->item(row->findData(role)) : nullptr;
            if (item) item->setEnabled(!assigned.contains(role) || row->currentData() == role);
        }
    }
}
}
