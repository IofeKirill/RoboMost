#pragma once

#include <QBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QList>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <functional>
#include <utility>

namespace studio {
class WelcomeScrollArea final : public QScrollArea {
  public:
    void setViewportLayout(std::function<void(QSize)> layout) {
        m_layout = std::move(layout);
        m_layout(maximumViewportSize());
    }

  protected:
    void resizeEvent(QResizeEvent *event) override {
        QScrollArea::resizeEvent(event);
        if (m_layout) m_layout(maximumViewportSize());
    }

  private:
    std::function<void(QSize)> m_layout;
};

class WelcomeHeader final : public QWidget {
  public:
    WelcomeHeader(QWidget *brand, QWidget *controls)
        : m_brand(brand), m_controls(controls), m_layout(new QBoxLayout(QBoxLayout::TopToBottom, this)) {
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(14);
        m_layout->addWidget(m_brand);
        m_layout->addWidget(m_controls, 0, Qt::AlignRight | Qt::AlignTop);
    }

    int heightAtWidth(int width) const {
        const int brand = m_brand->sizeHint().height();
        const int controls = m_controls->sizeHint().height();
        return fitsInRow(width) ? qMax(brand, controls) : brand + controls + m_layout->spacing();
    }

    QSize minimumSizeHint() const override {
        return {qMax(m_brand->minimumSizeHint().width(), m_controls->minimumSizeHint().width()),
                m_layout->minimumSize().height()};
    }

  protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        const bool fits = fitsInRow(event->size().width());
        m_layout->setDirection(fits ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom);
        m_layout->setStretch(0, fits ? 1 : 0);
    }

  private:
    bool fitsInRow(int width) const {
        return width >= m_brand->minimumSizeHint().width() + m_controls->minimumSizeHint().width() + m_layout->spacing();
    }

    QWidget *m_brand;
    QWidget *m_controls;
    QBoxLayout *m_layout;
};

class WelcomeArtworkButton final : public QPushButton {
  public:
    WelcomeArtworkButton(const QString &name, const QColor &tint, bool light)
        : m_art(QStringLiteral(":/home/card-layers-2x/") + name + QStringLiteral(".png")),
          m_tint(tint), m_light(light) {}

    void setContent(QWidget *area, QLabel *caption, QLabel *description, QLabel *icon, const QIcon &art) {
        m_textArea = area;
        m_caption = caption;
        m_description = description;
        m_icon = icon;
        m_iconArt = art;
    }

  protected:
    void resizeEvent(QResizeEvent *event) override {
        QPushButton::resizeEvent(event);
        if (m_textArea) {
            const int padding = qBound(7, height() / 8, 16);
            const int iconSize = qBound(26, height() / 2, 46);
            layout()->setContentsMargins(padding, 4, padding, 4);
            layout()->setSpacing(qBound(6, width() / 26, 16));
            m_icon->setFixedSize(iconSize, iconSize);
            m_icon->setPixmap(m_iconArt.pixmap(iconSize - 10));
            // The word-wrapped labels need their actual line heights after each resize.
            const int available = qMax(1, width() - iconSize - 2*padding - 2*layout()->spacing() - 4);
            const int preferred = qMax(144, width() * 56 / 100 - iconSize - padding - layout()->spacing());
            const int textWidth = hasRoomForArtwork() ? qMin(available, preferred) : available;
            m_textArea->setFixedWidth(textWidth);
            // QLabel::heightForWidth respects the old minimum from setFixedHeight.
            // Recompute from the font and the new width when the window expands.
            for (auto *label : {m_caption, m_description}) {
                label->setMinimumHeight(0);
                label->setMaximumHeight(QWIDGETSIZE_MAX);
            }
            const int titleHeight = m_caption->heightForWidth(textWidth);
            const int detailHeight = m_description->heightForWidth(textWidth);
            const int lines = titleHeight + m_textArea->layout()->spacing() + detailHeight;
            const bool showDetails = height() >= (hasRoomForArtwork() ? 94 : 74) && lines <= height() - 10;
            m_description->setVisible(showDetails);
            m_caption->setFixedHeight(titleHeight);
            m_description->setFixedHeight(detailHeight);
            m_textArea->setFixedHeight(showDetails ? lines : titleHeight);
        }
    }

    void paintEvent(QPaintEvent *event) override {
        QPushButton::paintEvent(event);
        if (!hasRoomForArtwork()) return;

        const QRectF frame = QRectF(rect()).adjusted(1, 1, -1, -1);
        QRectF artworkArea = frame.adjusted(0, 10, -12, -10);
        const qreal textRight = m_textArea ? m_textArea->geometry().right() : frame.center().x();
        artworkArea.setLeft(textRight + 12);
        if (artworkArea.isEmpty()) return;

        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath clip;
        clip.addRoundedRect(frame, 8, 8);
        painter.setClipPath(clip);
        painter.setOpacity(isEnabled() ? 1.0 : 0.32);

        if (m_tint.isValid()) {
            QRadialGradient gradient(QPointF(0.89, 0.59), 0.62);
            gradient.setCoordinateMode(QGradient::ObjectBoundingMode);
            QColor color = m_tint;
            color.setAlphaF(m_light ? 0.23 : 0.48);
            gradient.setColorAt(0, color);
            color.setAlpha(0);
            gradient.setColorAt(1, color);
            painter.fillRect(frame, gradient);
        }

        // The source canvas reserves the first 338 px for text at 2x. The
        // actual labels determine the available space on each card.
        QRectF source(m_art.rect());
        source.setLeft(338);
        const QSizeF size = source.size().scaled(artworkArea.size(), Qt::KeepAspectRatio);
        QRectF target(QPointF(), size);
        target.moveCenter(artworkArea.center());
        painter.drawPixmap(target, m_art, source);
    }

  private:
    bool hasRoomForArtwork() const { return width() >= 306 && height() >= 68 && !m_art.isNull(); }
    QPixmap m_art;
    QColor m_tint;
    bool m_light;
    QWidget *m_textArea = nullptr;
    QLabel *m_caption = nullptr;
    QLabel *m_description = nullptr;
    QLabel *m_icon = nullptr;
    QIcon m_iconArt;
};

class WelcomeSurface final : public QWidget {
  public:
    explicit WelcomeSurface(bool light)
        : m_left(light ? QStringLiteral(":/home/side-pattern/left-light.svg")
                       : QStringLiteral(":/home/side-pattern/left-dark.svg")),
          m_right(light ? QStringLiteral(":/home/side-pattern/right-light.svg")
                        : QStringLiteral(":/home/side-pattern/right-dark.svg")) {}

    void setContent(QWidget *content) { m_content = content; }

  protected:
    void paintEvent(QPaintEvent *event) override {
        QWidget::paintEvent(event);
        if (!m_content) return;
        const int contentLeft = m_content->mapTo(this, QPoint()).x();
        const int contentRight = contentLeft + m_content->width();
        QPainter painter(this);
        if (contentLeft >= m_left.width() + 12) painter.drawPixmap(0, 0, m_left);
        if (width() - contentRight >= m_right.width() + 12)
            painter.drawPixmap(width() - m_right.width(), 0, m_right);
    }

  private:
    QPixmap m_left;
    QPixmap m_right;
    QWidget *m_content = nullptr;
};

class WelcomeCardGrid final : public QWidget {
  public:
    explicit WelcomeCardGrid(int maxColumns, int cardWidth)
        : m_grid(new QGridLayout(this)), m_maxColumns(maxColumns), m_cardWidth(cardWidth) {
        m_grid->setContentsMargins(0, 0, 0, 0);
        m_grid->setSpacing(12);
        m_grid->setColumnStretch(0, 1);
    }

    int rowsAtWidth(int width, int count = -1) const {
        const int columns = columnsAtWidth(width);
        return ((count < 0 ? int(m_cards.size()) : count) + columns - 1) / columns;
    }

    int heightAtWidth(int width, int cardHeight, int count = -1) const {
        const int rows = rowsAtWidth(width, count);
        return rows * cardHeight + qMax(0, rows - 1) * m_grid->verticalSpacing();
    }

    int heightForSpace(int width, int space, int minimum, int maximum) const {
        const int rows = qMax(1, rowsAtWidth(width));
        return qBound(minimum, (space - (rows - 1) * m_grid->verticalSpacing()) / rows, maximum);
    }

    void setSpacing(int spacing) { m_grid->setSpacing(spacing); }

    void setCardHeight(int height) {
        for (auto *card : m_cards) card->setFixedHeight(height);
    }

    void setVisibleCount(int count) {
        for (int i = 0; i < m_cards.size(); ++i) m_cards.at(i)->setVisible(i < count);
    }

    const QList<QWidget *> &cards() const { return m_cards; }

    void addCard(QWidget *card) {
        const int index = m_cards.size();
        m_cards.append(card);
        m_grid->addWidget(card, index / m_columns, index % m_columns);
    }

  protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        const int columns = columnsAtWidth(event->size().width());
        if (columns == m_columns) return;
        m_columns = columns;
        for (int column = 0; column < m_maxColumns; ++column)
            m_grid->setColumnStretch(column, column < columns ? 1 : 0);
        for (int index = 0; index < m_cards.size(); ++index) {
            auto *card = m_cards.at(index);
            m_grid->removeWidget(card);
            m_grid->addWidget(card, index / columns, index % columns);
        }
        updateGeometry();
    }

  private:
    int columnsAtWidth(int width) const {
        const int gap = m_grid->horizontalSpacing();
        if (!m_cards.isEmpty() && m_cards.first()->property("homeCommand").toBool()) {
            int widest = m_cardWidth;
            for (const auto *button : m_cards)
                widest = qMax(widest, button->sizeHint().width());
            return width >= widest * m_maxColumns + gap * (m_maxColumns - 1) ? m_maxColumns : 1;
        }
        return qBound(1, (width + gap) / (m_cardWidth + gap), m_maxColumns);
    }

    QGridLayout *m_grid;
    QList<QWidget *> m_cards;
    int m_maxColumns;
    int m_cardWidth;
    int m_columns = 1;
};

class WelcomePathLabel final : public QLabel {
  public:
    explicit WelcomePathLabel(const QString &path, QWidget *parent = nullptr)
        : QLabel(parent), m_path(path) {
        setMinimumWidth(0);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setToolTip(path);
        setProperty("role", "homeDetail");
        setText(path);
    }
  protected:
    void resizeEvent(QResizeEvent *event) override {
        setText(fontMetrics().elidedText(m_path, Qt::ElideMiddle, qMax(0, event->size().width())));
        QLabel::resizeEvent(event);
    }
  private:
    QString m_path;
};
}
