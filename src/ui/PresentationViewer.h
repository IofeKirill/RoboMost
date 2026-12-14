#pragma once

#include "../app/Localization.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QVBoxLayout>

namespace studio {

class PresentationSlide final : public QWidget {
  public:
    explicit PresentationSlide(QWidget *parent) : QWidget(parent) {
        setObjectName(QStringLiteral("presentationSlide"));
        setMinimumSize(320, 180);
    }

    void load(const QString &path, bool cover) {
        m_image = QImage(path);
        m_cover = cover;
        update();
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), palette().base());
        if (m_image.isNull()) {
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(rect(), Qt::AlignCenter, Localization::text("Не удалось открыть слайд."));
            return;
        }
        QRect frame(QPoint(), m_image.size().scaled(size(), Qt::KeepAspectRatio));
        frame.moveCenter(rect().center());
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(frame, m_image);
        if (m_cover && m_image.size() == QSize(1920, 1080)) drawCoverVersion(painter, frame);
    }

  private:
    void drawCoverVersion(QPainter &painter, const QRect &frame) const {
        const auto version = QCoreApplication::applicationVersion();
        if (version.isEmpty()) return;

        // The five built-in covers reserve this band beside the logo for the release badge.
        const QRect badge(184, 127, 254, 61);
        QLinearGradient background(badge.left(), 0, badge.right(), 0);
        background.setColorAt(0, m_image.pixelColor(badge.left(), badge.center().y()));
        background.setColorAt(1, m_image.pixelColor(badge.right(), badge.center().y()));
        QColor ink;
        for (int y = 142; y <= 172; ++y) {
            for (int x = 197; x <= 389; ++x) {
                const auto color = m_image.pixelColor(x, y);
                if (!ink.isValid() || color.lightness() > ink.lightness()) ink = color;
            }
        }

        painter.save();
        painter.translate(frame.topLeft());
        painter.scale(qreal(frame.width()) / m_image.width(), qreal(frame.height()) / m_image.height());
        painter.fillRect(badge, background);
        auto font = painter.font();
        font.setPixelSize(40);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(ink);
        painter.drawText(badge.adjusted(12, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, version);
        painter.restore();
    }

    QImage m_image;
    bool m_cover = false;
};

class PresentationViewer final : public QDialog {
  public:
    PresentationViewer(const QString &title, const QDir &directory, const QStringList &slides, QWidget *parent)
        : QDialog(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::WindowMinMaxButtonsHint |
                          Qt::WindowCloseButtonHint),
          m_directory(directory), m_slides(slides), m_slide(new PresentationSlide(this)),
          m_previous(new QPushButton(Localization::text("Предыдущий слайд"), this)),
          m_next(new QPushButton(Localization::text("Следующий слайд"), this)), m_pageNumber(new QLabel(this)),
          m_fullscreen(new QPushButton(Localization::text("Во весь экран"), this)) {
        setObjectName(QStringLiteral("presentationViewer"));
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowTitle(title);

        auto *layout = new QVBoxLayout(this);
        layout->addWidget(m_slide, 1);
        auto *controls = new QHBoxLayout;
        m_previous->setObjectName(QStringLiteral("presentationPrevious"));
        m_next->setObjectName(QStringLiteral("presentationNext"));
        m_fullscreen->setObjectName(QStringLiteral("presentationFullscreen"));
        m_fullscreen->setToolTip(QStringLiteral("F11"));
        m_pageNumber->setObjectName(QStringLiteral("presentationPageNumber"));
        m_pageNumber->setAlignment(Qt::AlignCenter);
        auto *close = new QPushButton(Localization::text("Закрыть"), this);
        close->setObjectName(QStringLiteral("presentationClose"));
        for (auto *button : {m_previous, m_next, m_fullscreen, close}) button->setAutoDefault(false);
        controls->addWidget(m_previous);
        controls->addWidget(m_next);
        controls->addWidget(m_pageNumber, 1);
        controls->addWidget(m_fullscreen);
        controls->addWidget(close);
        layout->addLayout(controls);

        connect(m_previous, &QPushButton::clicked, this, [this] { showPage(m_page - 1); });
        connect(m_next, &QPushButton::clicked, this, [this] { showPage(m_page + 1); });
        connect(m_fullscreen, &QPushButton::clicked, this, &PresentationViewer::toggleFullscreen);
        connect(close, &QPushButton::clicked, this, &QDialog::close);
        const auto shortcut = [this](const QKeySequence &keys, auto action) {
            auto *key = new QShortcut(keys, this);
            key->setContext(Qt::WidgetWithChildrenShortcut);
            connect(key, &QShortcut::activated, this, action);
        };
        shortcut(QKeySequence(Qt::Key_Left), [this] { showPage(m_page - 1); });
        shortcut(QKeySequence(Qt::Key_PageUp), [this] { showPage(m_page - 1); });
        shortcut(QKeySequence(Qt::Key_Right), [this] { showPage(m_page + 1); });
        shortcut(QKeySequence(Qt::Key_PageDown), [this] { showPage(m_page + 1); });
        shortcut(QKeySequence(Qt::Key_Home), [this] { showPage(0); });
        shortcut(QKeySequence(Qt::Key_End), [this] { showPage(m_slides.size() - 1); });
        shortcut(QKeySequence(Qt::Key_F11), [this] { toggleFullscreen(); });

        const auto area = parent->screen()->availableGeometry().size();
        resize(qMin(1160, area.width() * 9 / 10), qMin(740, area.height() * 9 / 10));
        showPage(0);
    }

  protected:
    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Escape && isFullScreen()) {
            toggleFullscreen();
            event->accept();
            return;
        }
        QDialog::keyPressEvent(event);
    }

    void changeEvent(QEvent *event) override {
        QDialog::changeEvent(event);
        if (event->type() == QEvent::WindowStateChange)
            m_fullscreen->setText(Localization::text(isFullScreen() ? "Выйти из полноэкранного режима" : "Во весь экран"));
    }

  private:
    void toggleFullscreen() {
        if (isFullScreen()) {
            if (m_wasMaximized) showMaximized();
            else showNormal();
        } else {
            m_wasMaximized = isMaximized();
            showFullScreen();
        }
    }

    void showPage(int page) {
        if (page < 0 || page >= m_slides.size() || page == m_page) return;
        m_page = page;
        m_slide->load(m_directory.filePath(m_slides.at(page)), page == 0);
        m_pageNumber->setText(QStringLiteral("%1 / %2").arg(page + 1).arg(m_slides.size()));
        m_previous->setEnabled(page > 0);
        m_next->setEnabled(page < m_slides.size() - 1);
    }

    const QDir m_directory;
    const QStringList m_slides;
    PresentationSlide *m_slide;
    QPushButton *m_previous;
    QPushButton *m_next;
    QLabel *m_pageNumber;
    QPushButton *m_fullscreen;
    bool m_wasMaximized = false;
    int m_page = -1;
};

} // namespace studio
