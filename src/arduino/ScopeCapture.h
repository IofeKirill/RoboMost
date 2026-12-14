#pragma once

#include <QList>
#include <QMap>
#include <QPointF>
#include <QStringList>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>

namespace studio::arduino {

class ScopeCapture {
public:
    enum class Trigger { Free, Rising, Falling };
    struct Settings {
        double seconds = 0.02;
        int samplesPerSecond = 20000;
        double threshold = 2.5;
        Trigger trigger = Trigger::Free;
        QString triggerProbe;
    };
    static constexpr int MaximumSamples = 50000;

    const Settings &settings() const { return settings_; }
    const QStringList &probes() const { return probes_; }
    const QMap<QString, std::deque<QPointF>> &traces() const { return traces_; }
    double clock() const { return time_; }
    bool waiting() const { return settings_.trigger != Trigger::Free && !triggered_; }
    bool complete() const { return triggered_ && time_ >= triggerTime_ + settings_.seconds; }
    double left() const {
        return triggered_ ? triggerTime_ : settings_.trigger == Trigger::Free ? std::max(0.0, time_ - settings_.seconds) : 0.;
    }
    double right() const { return left() + settings_.seconds; }

    bool setProbes(const QStringList &ids) {
        if (probes_ == ids) return false;
        probes_ = ids;
        if (!ids.contains(settings_.triggerProbe)) settings_.triggerProbe = ids.value(0);
        arm();
        return true;
    }

    void configure(const Settings &settings) {
        settings_ = settings;
        arm();
    }

    void reset() {
        time_ = 0;
        arm();
    }

    void arm() {
        traces_.clear();
        triggered_ = false;
        triggerTime_ = 0;
        previous_.clear();
        nextSample_ = firstSampleAfter(time_);
    }

    // Ordinary network results are interpolated at the requested sample rate.
    // In addition, independently observed GPIO transitions retain both levels
    // at their exact simulated instant so narrow PWM pulses stay visible.
    void append(double time, const QMap<QString, double> &values, bool edge = false) {
        if (time < time_) reset();
        const double before = time_;
        time_ = time;
        if (probes_.isEmpty() || values.isEmpty()) return;
        if (settings_.trigger != Trigger::Free && !triggered_) {
            if (previous_.contains(settings_.triggerProbe) && values.contains(settings_.triggerProbe)) {
                const double a = previous_.value(settings_.triggerProbe), b = values.value(settings_.triggerProbe);
                const double level = settings_.threshold;
                const bool crossed = settings_.trigger == Trigger::Rising ? a < level && b >= level : a > level && b <= level;
                if (crossed) {
                    const double ratio = (level - a) / (b - a);
                    triggerTime_ = edge ? time : before + (time - before) * ratio;
                    triggered_ = true;
                    nextSample_ = firstSampleAfter(triggerTime_);
                    for (auto it = values.cbegin(); it != values.cend(); ++it) {
                        const double original = previous_.value(it.key(), it.value());
                        add(it.key(), triggerTime_, edge ? original : original + (it.value() - original) * ratio);
                    }
                }
            }
            if (!triggered_) {
                previous_ = values;
                return;
            }
        }

        const double end = triggered_ ? std::min(time, right()) : time;
        if (previous_.isEmpty())
            for (auto it = values.cbegin(); it != values.cend(); ++it) add(it.key(), time, it.value());

        const double leftBound = left();
        if (nextSample_ / double(settings_.samplesPerSecond) < leftBound)
            nextSample_ = firstSampleAfter(leftBound);
        const auto lastSample = qint64(std::floor(end * settings_.samplesPerSecond + 1e-8));
        for (; nextSample_ <= lastSample; ++nextSample_) {
            const double sample = nextSample_ / double(settings_.samplesPerSecond);
            const double ratio = !edge && time > before ? std::clamp((sample - before) / (time - before), 0.0, 1.0) : 0.0;
            for (auto it = values.cbegin(); it != values.cend(); ++it) {
                const double original = previous_.value(it.key(), it.value());
                add(it.key(), sample, original + (it.value() - original) * ratio);
            }
        }
        if (edge && time <= end) {
            for (auto it = values.cbegin(); it != values.cend(); ++it) {
                const double original = previous_.value(it.key(), it.value());
                if (original == it.value()) continue;
                add(it.key(), time, original);
                add(it.key(), time, it.value());
            }
        }
        if (!triggered_)
            for (auto &trace : traces_)
                while (trace.size() > 2 && trace[1].x() < leftBound) trace.pop_front();
        previous_ = values;
    }

private:
    Settings settings_;
    QStringList probes_;
    QMap<QString, std::deque<QPointF>> traces_;
    QMap<QString, double> previous_;
    double time_ = 0, triggerTime_ = 0;
    qint64 nextSample_ = 1;
    bool triggered_ = false;

    qint64 firstSampleAfter(double time) const { return qint64(std::floor(time * settings_.samplesPerSecond)) + 1; }

    void add(const QString &id, double time, double voltage) {
        auto &trace = traces_[id];
        const QPointF point(time, voltage);
        if (!trace.empty() && (trace.back().x() > time || trace.back() == point)) return;
        trace.push_back(point);
        if (trace.size() > MaximumSamples) compact(trace);
    }

    static void compact(std::deque<QPointF> &trace) {
        // A long capture can contain more hardware edges than regular samples.
        // Keep both voltage extrema per group without shortening the capture.
        std::deque<QPointF> reduced;
        const auto voltageLess = [](const QPointF &a, const QPointF &b) { return a.y() < b.y(); };
        for (auto first = trace.cbegin(); first != trace.cend();) {
            const auto groupSize = std::min<std::ptrdiff_t>(8, trace.cend() - first);
            const auto after = first + groupSize;
            const auto [low, high] = std::minmax_element(first, after, voltageLess);
            const auto last = after - 1;
            const auto leftEdge = first < last && first->x() == (first + 1)->x() ? first + 1 : first;
            const auto rightEdge = first < last && last->x() == (last - 1)->x() ? last - 1 : last;
            std::array keep{first, leftEdge, low, high, rightEdge, last};
            std::sort(keep.begin(), keep.end());
            const auto end = std::unique(keep.begin(), keep.end());
            for (auto point = keep.begin(); point != end; ++point) reduced.push_back(**point);
            first = after;
        }
        trace.swap(reduced);
    }
};

} // namespace studio::arduino
