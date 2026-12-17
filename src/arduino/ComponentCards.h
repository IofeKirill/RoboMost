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

    // Leave the schematic palette in its original list mode.
    void setColumns(int count) {
        columns_ = qBound(2, count, 5);
        setSpacing(0);
        fitCards();
    }

private:
    int columns_ = 0;
    void fitCards() {
        if (!columns_) return;
        const int width = qMax(1, viewport()->width() / columns_);
        const int icon = qBound(16, width - 8, 208 / columns_);
        const int height = icon * 3 / 4 + 2 * fontMetrics().lineSpacing() + 10;
        if (gridSize() != QSize(width, height)) setGridSize({width, height});
        if (iconSize() != QSize(icon,icon*3/4)) setIconSize({icon,icon*3/4});
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QListWidget::resizeEvent(event);
        fitCards();
    }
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
