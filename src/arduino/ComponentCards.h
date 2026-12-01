#pragma once

#include <QDrag>
#include <QListWidget>
#include <QMimeData>
#include <QPixmap>
#include <QPointer>
#include <functional>

namespace studio::arduino {

inline constexpr auto componentMime = "application/x-robomost-circuit-component";

class ComponentCards final : public QListWidget {
public:
    explicit ComponentCards(QWidget *parent) : QListWidget(parent) {
        setDragEnabled(true);
        setDragDropMode(DragOnly);
        setDefaultDropAction(Qt::CopyAction);
        setSelectionMode(SingleSelection);
    }

    std::function<void()> dragFinished;

protected:
    void startDrag(Qt::DropActions) override {
        const auto *item = currentItem();
        if (!item) return;
        const auto type = item->data(Qt::UserRole).toString();
        if (type.isEmpty()) return;
        auto *mime = new QMimeData;
        mime->setData(componentMime, type.toUtf8());
        const QPointer<ComponentCards> self(this);
        QPointer<QDrag> drag = new QDrag(this);
        drag->setMimeData(mime);
        // The canvas draws its preview at the current zoom.
        QPixmap transparent(1, 1);
        transparent.fill(Qt::transparent);
        drag->setPixmap(transparent);
        drag->exec(Qt::CopyAction, Qt::CopyAction);
        if (self && self->dragFinished) self->dragFinished();
        if (drag) drag->deleteLater();
    }
};
}
