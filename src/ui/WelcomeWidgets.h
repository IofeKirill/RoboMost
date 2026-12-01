#pragma once

#include <QGridLayout>
#include <QLabel>
#include <QList>
#include <QResizeEvent>

namespace studio {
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
