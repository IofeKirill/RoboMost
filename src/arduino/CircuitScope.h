#pragma once

#include "../app/Localization.h"
#include "ScopeCapture.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <utility>

namespace studio::arduino {

inline QString scopeProbeLabel(int index) {
    return Localization::text("Осциллограф %1").arg(index + 1);
}

inline QColor scopeProbeColor(int index, bool light) {
    static const QList<QColor> dark{"#58bfff", "#6fd6a1", "#f58a9c", "#bb9afa", "#f6bb62", "#7ee3e5"};
    static const QList<QColor> bright{"#0873ba", "#187840", "#bd2753", "#7942b0", "#995315", "#007a83"};
    const auto &palette = light ? bright : dark;
    return palette.at(index % palette.size());
}

inline QString circuitModelTime(double seconds) {
    return Localization::text("Время модели %1 с").arg(QString::number(seconds, 'f', 3));
}

class ScopePlot final : public QWidget {
public:
    ScopePlot(const ScopeCapture &capture, const bool &light, QWidget *parent, QString probe = {})
        : QWidget(parent), capture_(capture), light_(light), probe_(std::move(probe)) {
        setMinimumHeight(124);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto base = palette().base().color();
        const auto text = palette().text().color();
        p.fillRect(rect(), base);
        const QRectF plot(51, 24, width() - 70, height() - 47);
        if (plot.width() < 10 || plot.height() < 10) return;

        const double left = capture_.left(), right = capture_.right();
        double lo = 0, hi = 5;
        for (auto it = capture_.traces().cbegin(); it != capture_.traces().cend(); ++it) {
            if (!probe_.isEmpty() && it.key() != probe_) continue;
            for (const auto &point : it.value()) {
                if (point.x() < left || point.x() > right) continue;
                lo = std::min(lo, point.y());
                hi = std::max(hi, point.y());
            }
        }

        p.setPen(text);
        p.drawText(QPointF(9, 15), Localization::text("В"));
        p.drawText(QPointF(width() - 13, height() - 3), Localization::text("с"));
        for (int i = 0; i <= 4; ++i) {
            const double y = plot.top() + plot.height() * i / 4;
            const double x = plot.left() + plot.width() * i / 4;
            p.setPen(palette().mid().color());
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
            p.setPen(text);
            p.drawText(QRectF(0, y - 8, 45, 16), Qt::AlignRight, QString::number(hi - (hi - lo) * i / 4, 'g', 4));
            p.drawText(QRectF(x - 35, plot.bottom() + 3, 70, 17), Qt::AlignHCenter,
                       QString::number(left + (right - left) * i / 4, 'f', right - left < .01 ? 5 : 3));
        }

        int x = 50;
        bool hasSignal = false;
        const auto &ids = capture_.probes();
        for (int i = 0; i < ids.size(); ++i) {
            const auto &id = ids.at(i);
            if (!probe_.isEmpty() && id != probe_) continue;
            const auto color = scopeProbeColor(i, light_);
            const auto label = scopeProbeLabel(i);
            if (x + p.fontMetrics().horizontalAdvance(label) < width() - 10) {
                p.setPen(color);
                p.drawText(QPointF(x, 15), label);
                x += p.fontMetrics().horizontalAdvance(label) + 18;
            }
            const auto found = capture_.traces().constFind(id);
            if (found == capture_.traces().cend() || found->empty()) continue;
            hasSignal = true;
            QPainterPath signal;
            bool first = true;
            for (const auto &sample : found.value()) {
                const QPointF draw(plot.left() + (sample.x() - left) / (right - left) * plot.width(),
                                   plot.bottom() - (sample.y() - lo) / (hi - lo) * plot.height());
                if (first) signal.moveTo(draw);
                else signal.lineTo(draw);
                first = false;
            }
            p.save();
            p.setClipRect(plot.adjusted(-1, -1, 1, 1));
            p.setPen(QPen(color, 1.6));
            p.drawPath(signal);
            p.restore();
        }
        if (!hasSignal) {
            p.setPen(text);
            const auto hint = capture_.waiting() && !ids.isEmpty()
                ? Localization::text("Ожидание фронта сигнала")
                : Localization::text("Подключи щуп осциллографа к схеме и запусти модель");
            p.drawText(plot.adjusted(6, 0, -6, 0), Qt::AlignCenter | Qt::TextWordWrap, hint);
        }
    }

private:
    const ScopeCapture &capture_;
    const bool &light_;
    QString probe_;
};

class CircuitScope final : public QWidget {
public:
    explicit CircuitScope(QWidget *parent) : QWidget(parent) {
        setObjectName("circuitOscilloscope");
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(5, 2, 5, 0);
        layout->setSpacing(1);
        auto *controls = new QHBoxLayout;
        timeLabel_ = new QLabel(this);
        timeLabel_->setObjectName("scopeModelTime");
        controls->addWidget(timeLabel_);
        controls->addStretch();
        auto *arm = new QPushButton(Localization::text("Новый захват"), this);
        arm->setObjectName("scopeRearm");
        auto *settings = new QPushButton(Localization::text("Настройки…"), this);
        settings->setObjectName("scopeSettings");
        controls->addWidget(arm);
        controls->addWidget(settings);
        layout->addLayout(controls);
        plot_ = new ScopePlot(capture_, light_, this);
        layout->addWidget(plot_, 1);
        connect(arm, &QPushButton::clicked, this, [this] { capture_.arm(); refresh(); });
        connect(settings, &QPushButton::clicked, this, [this] { configure(); });
        refresh();
    }

    void setProbes(const QStringList &ids) {
        if (!capture_.setProbes(ids)) return;
        for (auto it = dialogs_.begin(); it != dialogs_.end();) {
            if (ids.contains(it.key()) && it.value()) {
                it.value()->setWindowTitle(scopeProbeLabel(ids.indexOf(it.key())));
                ++it;
            } else {
                if (it.value()) it.value()->close();
                it = dialogs_.erase(it);
            }
        }
        refresh();
    }

    void openProbe(const QString &id) {
        const int index = capture_.probes().indexOf(id);
        if (index < 0) return;
        if (auto dialog = dialogs_.value(id)) {
            dialog->showNormal();
            dialog->raise();
            dialog->activateWindow();
            return;
        }
        auto *dialog = new QDialog(this);
        dialog->setObjectName("circuitProbeGraph");
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(scopeProbeLabel(index));
        auto *layout = new QVBoxLayout(dialog);
        auto *time = new QLabel(dialog);
        time->setObjectName("probeModelTime");
        layout->addWidget(time);
        auto *plot = new ScopePlot(capture_, light_, dialog, id);
        plot->setObjectName("scopeProbePlot");
        layout->addWidget(plot, 1);
        dialog->resize(630, 330);
        dialogs_.insert(id, dialog);
        dialog->show();
        refresh();
    }

    void setLight(bool light) { light_ = light; refresh(); }
    void clear() { capture_.reset(); refresh(); }
    void append(double time, const QMap<QString, double> &values, bool edge) { capture_.append(time, values, edge); }
    void refresh() {
        const auto time = circuitModelTime(capture_.clock());
        timeLabel_->setText(capture_.complete() ? time + " · " + Localization::text("Захват завершён") : time);
        plot_->update();
        for (const auto &dialog : std::as_const(dialogs_)) if (dialog) {
            dialog->findChild<QLabel *>("probeModelTime")->setText(time);
            dialog->findChild<QWidget *>("scopeProbePlot")->update();
        }
    }

private:
    ScopeCapture capture_;
    bool light_ = false;
    QLabel *timeLabel_ = nullptr;
    ScopePlot *plot_ = nullptr;
    QMap<QString, QPointer<QDialog>> dialogs_;

    void configure() {
        using Trigger = ScopeCapture::Trigger;
        const auto &current = capture_.settings();
        QDialog dialog(this);
        dialog.setObjectName("scopeSettingsDialog");
        dialog.setWindowTitle(Localization::text("Настройки осциллографа"));
        auto *form = new QFormLayout(&dialog);
        auto *duration = new QDoubleSpinBox(&dialog);
        duration->setObjectName("scopeCaptureDuration");
        duration->setRange(1, 20000);
        duration->setDecimals(1);
        duration->setSuffix(Localization::text(" мс"));
        duration->setValue(current.seconds * 1000);
        form->addRow(Localization::text("Длительность захвата"), duration);

        auto *rate = new QSpinBox(&dialog);
        rate->setObjectName("scopeSampleRate");
        rate->setSuffix(Localization::text(" Гц"));
        const auto limitRate = [rate, duration] {
            rate->setRange(100, std::min(100000, int((ScopeCapture::MaximumSamples - 2) * 1000.0 / duration->value())));
        };
        limitRate();
        rate->setValue(current.samplesPerSecond);
        connect(duration, QOverload<double>::of(&QDoubleSpinBox::valueChanged), &dialog, limitRate);
        form->addRow(Localization::text("Частота выборки"), rate);

        auto *trigger = new QComboBox(&dialog);
        trigger->setObjectName("scopeTriggerEdge");
        trigger->addItem(Localization::text("Свободный захват"), int(Trigger::Free));
        trigger->addItem(Localization::text("Нарастающий фронт"), int(Trigger::Rising));
        trigger->addItem(Localization::text("Спадающий фронт"), int(Trigger::Falling));
        trigger->setCurrentIndex(trigger->findData(int(current.trigger)));
        form->addRow(Localization::text("Запуск захвата"), trigger);
        auto *probe = new QComboBox(&dialog);
        probe->setObjectName("scopeTriggerProbe");
        const auto &ids = capture_.probes();
        for (int i = 0; i < ids.size(); ++i) probe->addItem(scopeProbeLabel(i), ids.at(i));
        probe->setCurrentIndex(std::max(0, probe->findData(current.triggerProbe)));
        form->addRow(Localization::text("Источник запуска"), probe);
        auto *threshold = new QDoubleSpinBox(&dialog);
        threshold->setObjectName("scopeTriggerThreshold");
        threshold->setRange(-1000, 1000);
        threshold->setDecimals(3);
        threshold->setSuffix(Localization::text(" В"));
        threshold->setValue(current.threshold);
        form->addRow(Localization::text("Порог запуска"), threshold);
        const auto showTrigger = [trigger, probe, threshold] {
            const bool enabled = trigger->currentData().toInt() != int(Trigger::Free);
            probe->setEnabled(enabled);
            threshold->setEnabled(enabled);
        };
        connect(trigger, QOverload<int>::of(&QComboBox::currentIndexChanged), &dialog, showTrigger);
        showTrigger();

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        form->addRow(buttons);
        if (dialog.exec() != QDialog::Accepted) return;
        capture_.configure({duration->value() / 1000, rate->value(), threshold->value(),
                            Trigger(trigger->currentData().toInt()), probe->currentData().toString()});
        refresh();
    }
};

} // namespace studio::arduino
