#pragma once

#include <QGridLayout>
#include <QLabel>
#include <QList>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>

namespace studio {
class WelcomeArtworkButton final : public QPushButton {
  public:
    WelcomeArtworkButton(const QString &name, const QString &guide, const QColor &tint, bool light)
        : m_art(QStringLiteral(":/home/card-layers-2x/") + name + QStringLiteral(".png")),
          m_guide(guide), m_tint(tint), m_light(light) {}

    void setTextArea(QWidget *area) { m_textArea = area; }

  protected:
    void resizeEvent(QResizeEvent *event) override {
        QPushButton::resizeEvent(event);
        if (m_textArea) {
            const int textWidth = qMax(140, width() * 56 / 100 - 78);
            m_textArea->setMaximumWidth(hasRoomForArtwork() ? textWidth : QWIDGETSIZE_MAX);
        }
    }

    void paintEvent(QPaintEvent *event) override {
        QPushButton::paintEvent(event);
        if (!hasRoomForArtwork()) return;

        const QRectF frame = QRectF(rect()).adjusted(1, 1, -1, -1);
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

        // The supplied layer is 2x artwork with a transparent left fade.
        // Keep its aspect ratio and right alignment as the grid reflows.
        const QSizeF size = QSizeF(444, 117).scaled(frame.size(), Qt::KeepAspectRatio);
        const QRectF target(frame.right() - size.width(), frame.center().y() - size.height() / 2,
                            size.width(), size.height());
        if (!m_guide.isNull()) painter.drawPixmap(target, m_guide, QRectF(m_guide.rect()));
        painter.drawPixmap(target, m_art, QRectF(m_art.rect()));
    }

  private:
    bool hasRoomForArtwork() const { return width() >= 330 && !m_art.isNull(); }
    QPixmap m_art;
    QPixmap m_guide;
    QColor m_tint;
    bool m_light;
    QWidget *m_textArea = nullptr;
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

    void addCard(QWidget *card) {
        const int index = m_cards.size();
        m_cards.append(card);
        m_grid->addWidget(card, index / m_columns, index % m_columns);
    }

  protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        const int gap = m_grid->horizontalSpacing();
        const int columns = qBound(1, (event->size().width() + gap) / (m_cardWidth + gap), m_maxColumns);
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
