#include "GraphWidget.h"
#include <QPainter>
#include <QPainterPath>
#include <QFile>
#include <QTextStream>
#include <algorithm>
#include <cmath>

namespace studio {
GraphWidget::GraphWidget(QWidget *p) : QWidget(p) {
    setMinimumSize(450, 240);
}

void GraphWidget::append(double t, const QMap<QString, double> &v) {
    m_latest = t;
    for (auto it = v.cbegin(); it != v.cend(); ++it) {
        auto &a = m_data[it.key()];
        a.append({t, it.value()});
        if (a.size() > 10000)
            a.remove(0, a.size() - 10000);
    }
    update();
}

void GraphWidget::clear() {
    m_data.clear();
    m_latest = 0;
    m_explicitSelection = false;
    update();
}

QStringList GraphWidget::channels() const {
    return m_data.keys();
}

void GraphWidget::setChannels(const QSet<QString> &c) {
    m_channels = c;
    m_explicitSelection = true;
    update();
}

bool GraphWidget::saveCsv(const QString &path) const {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    QTextStream s(&f);
    s << "time_s,channel,value\n";
    for (auto it = m_data.cbegin(); it != m_data.cend(); ++it)
        if (!m_explicitSelection || m_channels.contains(it.key()))
            for (auto &p : it.value()) {
                auto key = it.key();
                key.replace('"', "\"\"");
                s << QString::number(p.x(), 'g', 12) << ",\"" << key << "\","
                  << QString::number(p.y(), 'g', 12) << '\n';
            }
    return true;
}

void GraphWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.fillRect(rect(), palette().base());
    p.setRenderHint(QPainter::Antialiasing);
    QRectF plot(60, 22, width() - 85, height() - 65);
    if (plot.width() <= 0 || plot.height() <= 0)
        return;
    double lo = 0, hi = 1;
    bool first = true;
    for (auto it = m_data.cbegin(); it != m_data.cend(); ++it)
        if (!m_explicitSelection || m_channels.contains(it.key()))
            for (auto &a : it.value())
                if (a.x() > m_latest - windowSeconds) {
                    if (first) {
                        lo = hi = a.y();
                        first = false;
                    }
                    lo = std::min(lo, a.y());
                    hi = std::max(hi, a.y());
                }
    if (hi - lo < 1) {
        hi += .5;
        lo -= .5;
    }
    double pad = (hi - lo) * .08;
    hi += pad;
    lo -= pad;
    double begin = std::max(0., m_latest - windowSeconds), end = std::max(windowSeconds, m_latest);
    p.setPen(palette().mid().color());
    for (int i = 0; i <= 5; ++i) {
        double y = plot.top() + i * plot.height() / 5;
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(palette().text().color());
        p.drawText(QRectF(0, y - 8, 53, 18), Qt::AlignRight, QString::number(hi - i * (hi - lo) / 5, 'g', 4));
        p.setPen(palette().mid().color());
    }
    const bool light = palette().base().color().lightness() > 128;
    const QStringList colors = light
        ? QStringList{"#0873ba", "#926000", "#187840", "#c23558", "#7942b0", "#a34d1d"}
        : QStringList{"#58bfff", "#f6c85f", "#6fd6a1", "#f58a9c", "#bb9afa", "#eea56c"};
    int c = 0;
    int lx = 65;
    p.setClipRect(plot.adjusted(-1, -1, 1, 1));
    for (auto it = m_data.cbegin(); it != m_data.cend(); ++it) {
        if (m_explicitSelection && !m_channels.contains(it.key()))
            continue;
        QPainterPath path;
        bool started = false;
        for (auto &a : it.value()) {
            if (a.x() < begin)
                continue;
            QPointF q(plot.left() + (a.x() - begin) / (end - begin) * plot.width(),
                      plot.bottom() - (a.y() - lo) / (hi - lo) * plot.height());
            if (!started) {
                path.moveTo(q);
                started = true;
            } else
                path.lineTo(q);
        }
        p.setPen(QPen(QColor(colors[c++ % colors.size()]), 1.8));
        p.drawPath(path);
    }
    p.setClipping(false);
    c = 0;
    for (auto it = m_data.cbegin(); it != m_data.cend(); ++it) {
        if (m_explicitSelection && !m_channels.contains(it.key()))
            continue;
        if (lx > width() - 140)
            break;
        p.setPen(QColor(colors[c++ % colors.size()]));
        p.drawText(lx, height() - 12, it.key());
        lx += p.fontMetrics().horizontalAdvance(it.key()) + 22;
    }
    p.setPen(palette().text().color());
    p.drawText(plot.bottomLeft() + QPointF(0, 20), QString::number(begin, 'f', 1) + " s");
    p.drawText(plot.bottomRight() + QPointF(-40, 20), QString::number(end, 'f', 1) + " s");
    if (first)
        p.drawText(plot, Qt::AlignCenter, tr("Данные появятся после запуска программы"));
}
} // namespace studio
