#pragma once

#include <QAbstractScrollArea>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPainter>
#include <QSlider>
#include <QSpinBox>
#include <QStyleOptionSpinBox>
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
class ScrollSafeSpinBox : public SpinBox {
public:
    using SpinBox::SpinBox;

protected:
    void wheelEvent(QWheelEvent *event) override { event->ignore(); }
};

class SensorHeightSpinBox final : public ScrollSafeSpinBox<QSpinBox> {
public:
    using ScrollSafeSpinBox::ScrollSafeSpinBox;

protected:
    void paintEvent(QPaintEvent *event) override {
        QSpinBox::paintEvent(event);
        QStyleOptionSpinBox option;
        initStyleOption(&option);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        for (const bool up : {true, false}) {
            const auto part = up ? QStyle::SC_SpinBoxUp : QStyle::SC_SpinBoxDown;
            const auto button = style()->subControlRect(QStyle::CC_SpinBox, &option, part, this);
            if (button.isEmpty()) continue;
            const bool enabled = isEnabled() && option.stepEnabled.testFlag(up ? StepUpEnabled : StepDownEnabled);
            const auto foreground = palette().color(enabled ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText);
            painter.setPen(QPen(foreground, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF center = QRectF(button).center();
            const qreal halfWidth = qMin(3.0, button.width() / 4.0);
            const qreal halfHeight = (up ? 1.0 : -1.0) * qMin(1.7, button.height() / 4.0);
            const QPointF arrow[] = {center + QPointF(-halfWidth, halfHeight),
                                     center - QPointF(0, halfHeight),
                                     center + QPointF(halfWidth, halfHeight)};
            painter.drawPolyline(arrow, 3);
        }
    }
};
}
