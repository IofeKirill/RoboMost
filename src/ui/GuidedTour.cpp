#include "GuidedTour.h"
#include "../app/Localization.h"

#include <QApplication>
#include <QCloseEvent>
#include <QLabel>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QTimer>
#include <QVBoxLayout>
#include <utility>

namespace studio {
namespace {

constexpr int CardWidth = 420;
constexpr int ScreenInset = 12;
constexpr int TargetGap = 24;
constexpr int HighlightPadding = 5;
constexpr int HighlightRadius = 9;

Qt::WindowFlags overlayFlags() {
    // A native overlay covers the WebView2 child window on Windows. Wayland
    // leaves top-level window placement to the compositor, so use a child.
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) return Qt::Widget;
    return Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint;
}

QPointF closestPoint(const QRectF &rect, const QPointF &point) {
    return {qBound(rect.left(), point.x(), rect.right()), qBound(rect.top(), point.y(), rect.bottom())};
}

QRectF placeCard(const QRectF &area, const QRectF &target, const QSizeF &size) {
    if (target.isEmpty()) return {area.center() - QPointF(size.width() / 2, size.height() / 2), size};

    const qreal left = target.center().x() - size.width() / 2;
    const qreal top = target.center().y() - size.height() / 2;
    const QPointF placements[] = {{target.right() + TargetGap, top},
                                 {target.left() - TargetGap - size.width(), top},
                                 {left, target.bottom() + TargetGap},
                                 {left, target.top() - TargetGap - size.height()}};
    QRectF best;
    qreal leastOverlap = -1;
    for (const auto &placement : placements) {
        const qreal x = qBound(area.left(), placement.x(), qMax(area.left(), area.right() - size.width()));
        const qreal y = qBound(area.top(), placement.y(), qMax(area.top(), area.bottom() - size.height()));
        const QRectF candidate(QPointF(x, y), size);
        const auto intersection = candidate.intersected(target.adjusted(-4, -4, 4, 4));
        const qreal overlap = intersection.width() * intersection.height();
        if (overlap == 0) return candidate;
        if (leastOverlap < 0 || overlap < leastOverlap) {
            leastOverlap = overlap;
            best = candidate;
        }
    }
    return best;
}

} // namespace

GuidedTour::GuidedTour(QWidget *owner)
    : QWidget(owner, overlayFlags()), owner_(owner), separateWindow_(isWindow()), panel_(new QWidget(this)),
      progress_(new QLabel(panel_)), title_(new QLabel(panel_)), description_(new QLabel(panel_)),
      previous_(new QPushButton(Localization::text("Назад"), panel_)), next_(new QPushButton(panel_)),
      layoutTimer_(new QTimer(this)) {
    setObjectName(QStringLiteral("guidedTour"));
    setAccessibleName(Localization::text("Обучение"));
    setWindowTitle(accessibleName());
    if (separateWindow_) setAttribute(Qt::WA_TranslucentBackground);

    panel_->setObjectName(QStringLiteral("guidedTourPanel"));
    panel_->setAttribute(Qt::WA_StyledBackground);
    progress_->setObjectName(QStringLiteral("guidedTourProgress"));
    title_->setObjectName(QStringLiteral("guidedTourTitle"));
    description_->setObjectName(QStringLiteral("guidedTourDescription"));
    for (auto *label : {title_, description_}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
    }
    previous_->setObjectName(QStringLiteral("guidedTourPrevious"));
    next_->setObjectName(QStringLiteral("guidedTourNext"));
    next_->setMinimumWidth(86);
    auto *disable = new QPushButton(Localization::text("Отключить обучение"), panel_);
    disable->setObjectName(QStringLiteral("guidedTourDisable"));

    auto *cardLayout = new QVBoxLayout(panel_);
    cardLayout->setContentsMargins(17, 15, 17, 15);
    cardLayout->setSpacing(9);
    cardLayout->addWidget(progress_);
    cardLayout->addWidget(title_);
    cardLayout->addWidget(description_);
    cardLayout->addSpacing(4);
    auto *actions = new QHBoxLayout;
    actions->addWidget(disable);
    actions->addStretch(1);
    actions->addWidget(previous_);
    actions->addWidget(next_);
    cardLayout->addLayout(actions);

    layoutTimer_->setSingleShot(true);
    connect(layoutTimer_, &QTimer::timeout, this, &GuidedTour::updateLayout);
    connect(previous_, &QPushButton::clicked, this, [this] {
        if (step_ > 0) {
            --step_;
            showStep();
        }
    });
    connect(next_, &QPushButton::clicked, this, &GuidedTour::moveForward);
    connect(disable, &QPushButton::clicked, this, [this] {
        stop();
        emit disabled();
    });

    const auto shortcut = [this](Qt::Key key, auto action) {
        auto *binding = new QShortcut(QKeySequence(key), this);
        binding->setContext(Qt::WidgetWithChildrenShortcut);
        connect(binding, &QShortcut::activated, this, action);
    };
    shortcut(Qt::Key_Escape, [this] { finish(); });
    shortcut(Qt::Key_Left, [this] { previous_->click(); });
    shortcut(Qt::Key_Right, [this] { moveForward(); });
    const auto confirm = [this] {
        if (auto *button = qobject_cast<QPushButton *>(focusWidget()); button && panel_->isAncestorOf(button))
            button->click();
        else moveForward();
    };
    shortcut(Qt::Key_Return, confirm);
    shortcut(Qt::Key_Enter, confirm);
    QWidget::setTabOrder(previous_, next_);
    QWidget::setTabOrder(next_, disable);
    updateColors();
}

bool GuidedTour::isActive() const {
    return !steps_.isEmpty();
}

void GuidedTour::start(QList<Step> steps) {
    if (steps.isEmpty()) return;
    stop();
    auto *focus = QApplication::focusWidget();
    if (focus && owner_ && (focus == owner_ || owner_->isAncestorOf(focus))) previousFocus_ = focus;
    steps_ = std::move(steps);
    step_ = 0;
    qApp->installEventFilter(this);
    showStep();
}

void GuidedTour::stop() {
    if (!isActive()) return;
    const bool restoreFocus = isActiveWindow() || (owner_ && owner_->isActiveWindow());
    steps_.clear();
    layoutTimer_->stop();
    qApp->removeEventFilter(this);
    hide();
    if (owner_ && owner_->isVisible() && restoreFocus) {
        if (separateWindow_) owner_->activateWindow();
        if (previousFocus_ && previousFocus_->isVisible() && previousFocus_->isEnabled())
            previousFocus_->setFocus(Qt::OtherFocusReason);
    }
    previousFocus_.clear();
}

void GuidedTour::showStep() {
    const auto &step = steps_.at(step_);
    progress_->setText(Localization::text("Шаг %1 из %2").arg(step_ + 1).arg(steps_.size()));
    title_->setText(step.title);
    description_->setText(step.text);
    previous_->setEnabled(step_ > 0);
    next_->setText(step_ + 1 == steps_.size() ? Localization::text("Готово") : Localization::text("Далее"));
    if (step.target) {
        for (auto *ancestor = step.target->parentWidget(); ancestor && ancestor != owner_;
             ancestor = ancestor->parentWidget()) {
            if (auto *scroll = qobject_cast<QScrollArea *>(ancestor))
                scroll->ensureWidgetVisible(step.target, HighlightPadding, HighlightPadding);
        }
    }
    updateLayout();
}

void GuidedTour::moveForward() {
    if (!isActive()) return;
    if (step_ + 1 >= steps_.size()) {
        finish();
        return;
    }
    ++step_;
    showStep();
}

void GuidedTour::finish() {
    if (!isActive()) return;
    stop();
    emit finished();
}

void GuidedTour::closeEvent(QCloseEvent *event) {
    event->accept();
    finish();
}

QRectF GuidedTour::targetRect() const {
    const auto &step = steps_.at(step_);
    auto *target = step.target.data();
    if (!target || !owner_->isAncestorOf(target) || !target->isVisible()) return {};
    QRect visible = target->rect().translated(mapFromGlobal(target->mapToGlobal(QPoint())));
    if (step.targetHeight > 0) visible.setHeight(qMin(visible.height(), step.targetHeight));
    for (auto *ancestor = target->parentWidget(); ancestor && ancestor != owner_;
         ancestor = ancestor->parentWidget()) {
        visible &= ancestor->rect().translated(mapFromGlobal(ancestor->mapToGlobal(QPoint())));
    }
    visible &= rect();
    if (visible.isEmpty()) return {};
    return QRectF(visible.adjusted(-HighlightPadding, -HighlightPadding, HighlightPadding, HighlightPadding))
        .intersected(QRectF(rect()).adjusted(2, 2, -2, -2));
}

void GuidedTour::updateLayout() {
    if (!isActive() || !owner_) return;
    if (!owner_->isVisible() || owner_->isMinimized()) {
        hide();
        return;
    }
    const auto origin = separateWindow_ ? owner_->mapToGlobal(QPoint()) : QPoint();
    setGeometry(QRect(origin, owner_->size()));
    spotlight_ = targetRect();
    const QRectF available = QRectF(rect()).adjusted(ScreenInset, ScreenInset, -ScreenInset, -ScreenInset);
    const int cardWidth = qMax(1, qMin(CardWidth, int(available.width())));
    auto *layout = panel_->layout();
    const int cardHeight = qMax(layout->sizeHint().height(), layout->totalHeightForWidth(cardWidth));
    panel_->setGeometry(placeCard(available, spotlight_, QSizeF(cardWidth, cardHeight)).toAlignedRect());
    if (!isVisible()) {
        show();
        raise();
        if (separateWindow_) activateWindow();
        next_->setFocus(Qt::OtherFocusReason);
    }
    update();
}

bool GuidedTour::eventFilter(QObject *watched, QEvent *event) {
    if (!isActive() || !owner_) return false;
    if (watched == owner_ && event->type() == QEvent::PaletteChange) updateColors();
    switch (event->type()) {
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::Hide:
    case QEvent::WindowStateChange:
    case QEvent::LayoutRequest: {
        auto *widget = qobject_cast<QWidget *>(watched);
        auto *target = steps_.at(step_).target.data();
        if (widget && (widget == owner_ || (target && (widget == target || widget->isAncestorOf(target)))))
            layoutTimer_->start();
        break;
    }
    default:
        break;
    }
    return false;
}

void GuidedTour::updateColors() {
    const auto colors = QApplication::palette();
    const QColor accent = colors.color(QPalette::Link);
    const QColor onAccent = qGray(accent.rgb()) > 135 ? QColor("#162229") : QColor("#ffffff");
    panel_->setStyleSheet(QStringLiteral(
        "QWidget#guidedTourPanel { background: %1; border: 1px solid %2; border-radius: 12px; }"
        "QLabel#guidedTourProgress { color: %3; }"
        "QLabel#guidedTourTitle { font-size: 17px; font-weight: 600; }"
        "QPushButton#guidedTourNext { color: %4; background: %2; border: 1px solid %2; }"
        "QPushButton#guidedTourNext:focus { border: 2px solid %4; }"
        "QPushButton#guidedTourNext:hover { background: %5; }")
        .arg(colors.color(QPalette::Base).name(), accent.name(),
             colors.color(QPalette::Disabled, QPalette::WindowText).name(), onAccent.name(),
             accent.lighter(112).name()));
    update();
}

void GuidedTour::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    // Windows hit tests the alpha of a layered window. A nearly transparent
    // base keeps the highlight from passing clicks to the underlying surface.
    if (separateWindow_) painter.fillRect(rect(), QColor(0, 0, 0, 1));
    QPainterPath shade;
    shade.addRect(QRectF(rect()));
    if (!spotlight_.isEmpty()) shade.addRoundedRect(spotlight_, HighlightRadius, HighlightRadius);
    painter.fillPath(shade, QColor(11, 14, 20, 179));
    if (spotlight_.isEmpty()) return;

    const QColor accent = QApplication::palette().color(QPalette::Link);
    painter.setPen(QPen(accent, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawRoundedRect(spotlight_, HighlightRadius, HighlightRadius);
    const QRectF card(panel_->geometry());
    const QPointF tip = closestPoint(spotlight_, card.center());
    const QPointF start = closestPoint(card, tip);
    const qreal distance = QLineF(start, tip).length();
    if (distance < 12) return;
    const QPointF direction = (tip - start) / distance;
    const QPointF across(-direction.y(), direction.x());
    painter.drawLine(start, tip);
    painter.drawLine(tip, tip - direction * 9 + across * 4.5);
    painter.drawLine(tip, tip - direction * 9 - across * 4.5);
}

} // namespace studio
