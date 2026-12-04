#pragma once

#include <QAbstractScrollArea>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QSlider>
#include <QSpinBox>
#include <QWheelEvent>

namespace studio {
class SettingsWheelFilter final : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *target, QEvent *event) override {
        if (event->type() != QEvent::Wheel)
            return false;
        if (!qobject_cast<QComboBox *>(target) && !qobject_cast<QAbstractSpinBox *>(target) &&
            !qobject_cast<QSlider *>(target))
            return false;
        // Qt can stop a filtered wheel event at this widget. Forward it to the
        // enclosing scroll area so the form keeps scrolling over its controls.
        const auto *wheel = static_cast<QWheelEvent *>(event);
        auto *widget = static_cast<QWidget *>(target);
        for (auto *parent = widget->parentWidget(); parent; parent = parent->parentWidget()) {
            auto *scroll = qobject_cast<QAbstractScrollArea *>(parent);
            if (!scroll)
                continue;
            auto *viewport = scroll->viewport();
            const auto global = wheel->globalPosition();
            QWheelEvent forwarded(viewport->mapFromGlobal(global.toPoint()), global,
                                  wheel->pixelDelta(), wheel->angleDelta(), wheel->buttons(), wheel->modifiers(),
                                  wheel->phase(), wheel->inverted(), wheel->source());
            forwarded.ignore();
            QApplication::sendEvent(viewport, &forwarded);
            if (forwarded.isAccepted())
                break;
        }
        event->accept();
        return true;
    }
};

template <typename SpinBox>
class ScrollSafeSpinBox final : public SpinBox {
public:
    using SpinBox::SpinBox;

protected:
    void wheelEvent(QWheelEvent *event) override { event->ignore(); }
};
}
