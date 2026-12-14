#include "../app/Localization.h"
#include "../app/ApplicationPaths.h"
#include "BrickWidget.h"

#include <QCoreApplication>
#include <QDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QVBoxLayout>
#include <QFocusEvent>
#include "../../runtime/screen.h"
#include <QHideEvent>
#include <QJsonArray>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <cmath>
#include <algorithm>

namespace studio {
namespace {

constexpr int Up = 1;
constexpr int Enter = 2;
constexpr int Down = 4;
constexpr int Right = 8;
constexpr int Left = 16;
constexpr int Back = 32;
const QSize ImageSize(960, 1280);
const QRectF ScreenRect(282, 193, 447, 285);

QPainterPath polygon(std::initializer_list<QPointF> points) {
    QPainterPath path;
    bool first = true;
    for (const auto &point : points) {
        if (first)
            path.moveTo(point);
        else
            path.lineTo(point);
        first = false;
    }
    path.closeSubpath();
    return path;
}

QPainterPath buttonPath(int bit) {
    QPainterPath path;
    switch (bit) {
    case Up:
        return polygon({{428, 758},
                        {405, 735},
                        {463, 670},
                        {548, 670},
                        {606, 735},
                        {581, 759},
                        {581, 805},
                        {562, 805},
                        {562, 788},
                        {549, 767},
                        {463, 767},
                        {448, 786},
                        {448, 805},
                        {428, 805}});
    case Down:
        return polygon({{428, 827},
                        {448, 827},
                        {448, 846},
                        {465, 869},
                        {548, 869},
                        {563, 848},
                        {563, 827},
                        {581, 827},
                        {581, 874},
                        {606, 900},
                        {549, 961},
                        {464, 961},
                        {405, 900},
                        {428, 875}});
    case Left:
        path.addRoundedRect(QRectF(303, 775, 109, 81), 40, 40);
        return path;
    case Right:
        path.addRoundedRect(QRectF(599, 775, 109, 81), 40, 40);
        return path;
    case Enter:
        path.addRoundedRect(QRectF(465, 776, 81, 79), 5, 5);
        return path;
    case Back:
        return polygon({{228, 619}, {379, 619}, {379, 655}, {344, 691}, {241, 691}, {229, 681}});
    }
    return path;
}

int keyButton(int key) {
    switch (key) {
    case Qt::Key_Up:
        return Up;
    case Qt::Key_Down:
        return Down;
    case Qt::Key_Left:
        return Left;
    case Qt::Key_Right:
        return Right;
    case Qt::Key_Enter:
    case Qt::Key_Return:
    case Qt::Key_Space:
        return Enter;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        return Back;
    default:
        return 0;
    }
}

QPointF mousePosition(const QMouseEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->position();
#else
    return event->localPos();
#endif
}

class ScreenZoomView final : public QWidget {
  public:
    explicit ScreenZoomView(QWidget *parent = nullptr) : QWidget(parent) {
        setObjectName("ev3ScreenZoomView");
        setAccessibleName(studio::Localization::text("Увеличенный экран EV3"));
        setMinimumSize(178 * 2 + 32, 128 * 2 + 32);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    QSize sizeHint() const override {
        return {178 * 3 + 32, 128 * 3 + 32};
    }

    void setPixels(const QImage &pixels) {
        m_pixels = pixels;
        update();
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), palette().window());
        const double dpr = devicePixelRatioF();
        const int scale =
            std::max(2, int(std::floor(std::min((width() - 32) * dpr / 178, (height() - 32) * dpr / 128))));
        const QSize physical(178 * scale, 128 * scale);
        const QPointF origin(std::round((width() * dpr - physical.width()) / 2) / dpr,
                             std::round((height() * dpr - physical.height()) / 2) / dpr);
        const QRectF screen(origin, QSizeF(physical) / dpr);
        painter.setPen(QPen(QColor("#354a37"), 1 / dpr));
        painter.setBrush(QColor("#7d916e"));
        painter.drawRect(screen.adjusted(-1 / dpr, -1 / dpr, 0, 0));
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
        painter.drawImage(screen, m_pixels);
    }

  private:
    QImage m_pixels;
};

QString buttonName(int bit) {
    switch (bit) {
    case Up:
        return "Вверх · ↑";
    case Enter:
        return "Ввод · Enter";
    case Down:
        return "Вниз · ↓";
    case Right:
        return "Вправо · →";
    case Left:
        return "Влево · ←";
    case Back:
        return "Назад · Esc";
    default:
        return "Кнопки EV3 — мышь или клавиатура. Двойной щелчок по экрану — увеличить экран.";
    }
}

} // namespace

BrickWidget::BrickWidget(QWidget *parent) : QWidget(parent) {
    setObjectName("ev3Brick");
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(minimumSizeHint());
    setAccessibleName(studio::Localization::text("Кирпич EV3"));
    setAccessibleDescription(
        studio::Localization::text("Экран 178 на 128 точек и шесть кнопок. Стрелки, Enter и Esc управляют кирпичом. "
        "Двойной щелчок по экрану открывает увеличенный просмотр."));
    setToolTip(buttonName(0));
    QStringList paths{
        ":/images/ev3_brick.png", ":/studio/images/ev3_brick.png",
        QDir(ApplicationPaths::dataDirectory()).filePath("resources/images/ev3_brick.png")};
#ifdef STUDIO_SOURCE_DIR
    paths.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/images/ev3_brick.png");
#endif
    for (const auto &path : paths) {
        if (m_body.load(path))
            break;
    }
}

QSize BrickWidget::sizeHint() const {
    return {300, 400};
}

QSize BrickWidget::minimumSizeHint() const {
    return {180, 240};
}

void BrickWidget::setSnapshot(const QJsonObject &snapshot) {
    if (m_snapshot == snapshot)
        return;
    if (snapshot.value("id") != m_snapshot.value("id") ||
        snapshot.value("controller") != m_snapshot.value("controller") ||
        snapshot.value("platform") != m_snapshot.value("platform"))
        releaseButtons();
    m_snapshot = snapshot;
    if (m_screenZoomView)
        static_cast<ScreenZoomView *>(m_screenZoomView.data())->setPixels(screenPixels());
    update();
}

QRectF BrickWidget::imageRect() const {
    const QSizeF available = QSizeF(size()) - QSizeF(8, 8);
    QSizeF fitted(ImageSize);
    fitted.scale(available, Qt::KeepAspectRatio);
    return {QPointF((width() - fitted.width()) / 2, (height() - fitted.height()) / 2), fitted};
}

QRectF BrickWidget::activeScreenRect() const {
    const QRectF available = ScreenRect.adjusted(18, 12, -18, -12);
    QSizeF dimensions(178, 128);
    dimensions.scale(available.size(), Qt::KeepAspectRatio);
    return {available.center() - QPointF(dimensions.width() / 2, dimensions.height() / 2), dimensions};
}

QRectF BrickWidget::displayRect() const {
    const auto target = imageRect(), active = activeScreenRect();
    const double sx = target.width() / ImageSize.width(), sy = target.height() / ImageSize.height();
    return {target.x() + active.x() * sx, target.y() + active.y() * sy, active.width() * sx,
            active.height() * sy};
}

bool BrickWidget::screenAt(const QPointF &position) const {
    const auto target = imageRect();
    if (!target.contains(position) || target.isEmpty())
        return false;
    const QPointF source((position.x() - target.x()) * ImageSize.width() / target.width(),
                         (position.y() - target.y()) * ImageSize.height() / target.height());
    return ScreenRect.contains(source);
}

void BrickWidget::showScreenZoom() {
    releaseButtons();
    if (m_screenZoom && m_screenZoom->isVisible()) {
        m_screenZoom->raise();
        m_screenZoom->activateWindow();
        return;
    }
    auto *dialog = new QDialog(this, Qt::Window);
    dialog->setObjectName("ev3ScreenZoom");
    dialog->setWindowTitle(studio::Localization::text("Экран EV3 · 178 × 128"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(Qt::NonModal);
    auto *layout = new QVBoxLayout(dialog);
    auto *view = new ScreenZoomView(dialog);
    view->setPixels(screenPixels());
    layout->addWidget(view, 1);
    auto *hint = new QLabel(
        studio::Localization::text("Изображение обновляется во время программы. Кнопки кирпича доступны в основном окне."), dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    buttons->button(QDialogButtonBox::Close)->setText(studio::Localization::text("Закрыть"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(dialog, &QDialog::finished, this, [this] { releaseButtons(); });
    m_screenZoom = dialog;
    m_screenZoomView = view;
    dialog->resize(view->sizeHint() + QSize(24, 140));
    dialog->show();
}

QImage BrickWidget::screenPixels() const {
    ev3studio::display::Framebuffer frame;
    const auto encoded = m_snapshot.value("screenFrame").toString().toLatin1();
    const bool hasFrame =
        frame.fromHex(std::string(encoded.constData(), static_cast<std::size_t>(encoded.size())));
    if (!hasFrame) {
        int line = 0;
        for (const auto &value : m_snapshot.value("screen").toArray()) {
            const auto row = value.toObject();
            const auto text = value.isString() ? value.toString() : row.value("text").toString();
            const auto utf8 = text.toUtf8();
            const int x = row.value("x").toInt();
            const int y = value.isString() ? line * 10 : row.value("y").toInt();
            int font = row.value("font").toInt();
            if (font < 0 || font > 3)
                font = 0;
            // Old project snapshots use the same bitmap glyphs as new programs.
            frame.text(x, y, std::string(utf8.constData(), static_cast<std::size_t>(utf8.size())),
                       static_cast<ScreenFont>(font), row.value("inverse").toBool());
            ++line;
        }
    }
    QImage pixels(ev3studio::display::Width, ev3studio::display::Height, QImage::Format_ARGB32_Premultiplied);
    pixels.fill(Qt::transparent);
    for (int y = 0; y < pixels.height(); ++y)
        for (int x = 0; x < pixels.width(); ++x)
            if (frame.pixel(x, y))
                pixels.setPixelColor(x, y, QColor(23, 35, 20));
    return pixels;
}

void BrickWidget::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF target = imageRect();
    if (m_body.isNull()) {
        painter.setPen(palette().text().color());
        painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                         "Не найден resources/images/ev3_brick.png");
        return;
    }
    painter.drawImage(target, m_body);
    painter.translate(target.topLeft());
    painter.scale(target.width() / ImageSize.width(), target.height() / ImageSize.height());
    const int led = m_snapshot.value("led").toInt();
    if (led > 0) {
        const int colorIndex = (led - 1) % 3;
        QColor color = colorIndex == 0   ? QColor(61, 236, 89)
                       : colorIndex == 1 ? QColor(250, 53, 43)
                                         : QColor(255, 154, 30);
        const double phase = m_snapshot.value("time").toDouble();
        const bool lit = led <= 3 || led >= 7 || int(phase / 250) % 2 == 0;
        const double brightness =
            led >= 7 ? .12 + .88 * (.5 - .5 * std::cos(phase * 6.283185307179586 / 1500.)) : 1.;
        if (lit) {
            painter.setRenderHint(QPainter::Antialiasing);
            static const auto outline = polygon({{461, 661},
                                                 {551, 661},
                                                 {640, 750},
                                                 {640, 881},
                                                 {551, 971},
                                                 {461, 971},
                                                 {370, 881},
                                                 {370, 750}});
            color.setAlpha(int(45 * brightness));
            painter.fillPath(outline, color);
            color.setAlpha(int(65 * brightness));
            painter.strokePath(outline, QPen(color, 22, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            color.setAlpha(int(245 * brightness));
            painter.setPen(QPen(color, 11, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(outline);
        }
    }
    const int pressed = m_mouseButton | m_keyButtons | m_snapshot.value("buttons").toInt();
    painter.setPen(Qt::NoPen);
    for (int bit : {Up, Enter, Down, Right, Left, Back}) {
        if (pressed & bit)
            painter.fillPath(buttonPath(bit), QColor(42, 124, 166, 125));
    }
    painter.save();
    QPainterPath clip;
    clip.addRoundedRect(ScreenRect, 19, 19);
    painter.setClipPath(clip);
    // Keep the native aspect ratio inside the artwork. Only downsampling uses
    // filtering: otherwise a one-pixel glyph stroke can disappear completely.
    const QRectF active = activeScreenRect();
    const auto transform = painter.deviceTransform();
    const QPointF origin = transform.map(active.topLeft());
    const QPointF right = transform.map(active.topRight());
    const QPointF bottom = transform.map(active.bottomLeft());
    const double sx = std::hypot(right.x() - origin.x(), right.y() - origin.y()) / 178;
    const double sy = std::hypot(bottom.x() - origin.x(), bottom.y() - origin.y()) / 128;
    const bool downsample = std::min(sx, sy) < 1.0;
    painter.setRenderHint(QPainter::SmoothPixmapTransform, downsample);
    auto pixels = screenPixels();
    if (downsample) {
        // Area filtering also preserves one-pixel strokes when more than two
        // native pixels map to one desktop pixel (the smallest brick preview).
        const QSize reduced(std::max(1, int(std::lround(178 * sx))), std::max(1, int(std::lround(128 * sy))));
        pixels = pixels.scaled(reduced, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    painter.drawImage(active, pixels);
    painter.restore();
}

int BrickWidget::buttonAt(const QPointF &position) const {
    const auto target = imageRect();
    if (!target.contains(position) || target.isEmpty())
        return 0;
    const QPointF local((position.x() - target.x()) * ImageSize.width() / target.width(),
                        (position.y() - target.y()) * ImageSize.height() / target.height());
    for (int bit : {Up, Enter, Down, Right, Left, Back})
        if (buttonPath(bit).contains(local))
            return bit;
    return 0;
}

void BrickWidget::updatePressed(int previous) {
    const int current = m_mouseButton | m_keyButtons;
    for (int bit : {Up, Enter, Down, Right, Left, Back})
        if ((previous & bit) != (current & bit))
            emit buttonChanged(bit, (current & bit) != 0);
    update();
}

void BrickWidget::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    const int previous = m_mouseButton | m_keyButtons;
    m_mouseButton = buttonAt(mousePosition(event));
    updatePressed(previous);
    event->accept();
}

void BrickWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && screenAt(mousePosition(event))) {
        showScreenZoom();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void BrickWidget::mouseMoveEvent(QMouseEvent *event) {
    const int bit = buttonAt(mousePosition(event));
    const bool screen = screenAt(mousePosition(event));
    setCursor(bit || screen ? Qt::PointingHandCursor : Qt::ArrowCursor);
    setToolTip(screen ? studio::Localization::text("Двойной щелчок — увеличить экран") : buttonName(bit));
    if (m_mouseButton && bit != m_mouseButton) {
        const int previous = m_mouseButton | m_keyButtons;
        m_mouseButton = 0;
        updatePressed(previous);
    }
    QWidget::mouseMoveEvent(event);
}

void BrickWidget::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        const int previous = m_mouseButton | m_keyButtons;
        m_mouseButton = 0;
        updatePressed(previous);
        event->accept();
    } else
        QWidget::mouseReleaseEvent(event);
}

void BrickWidget::keyPressEvent(QKeyEvent *event) {
    const int bit = keyButton(event->key());
    if (!bit) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (!event->isAutoRepeat()) {
        const int previous = m_mouseButton | m_keyButtons;
        m_keyButtons |= bit;
        updatePressed(previous);
    }
    event->accept();
}

void BrickWidget::keyReleaseEvent(QKeyEvent *event) {
    const int bit = keyButton(event->key());
    if (!bit) {
        QWidget::keyReleaseEvent(event);
        return;
    }
    if (!event->isAutoRepeat()) {
        const int previous = m_mouseButton | m_keyButtons;
        m_keyButtons &= ~bit;
        updatePressed(previous);
    }
    event->accept();
}

void BrickWidget::releaseButtons() {
    const int previous = m_mouseButton | m_keyButtons;
    m_mouseButton = 0;
    m_keyButtons = 0;
    updatePressed(previous);
}

void BrickWidget::focusOutEvent(QFocusEvent *event) {
    releaseButtons();
    QWidget::focusOutEvent(event);
}

void BrickWidget::hideEvent(QHideEvent *event) {
    releaseButtons();
    QWidget::hideEvent(event);
}

} // namespace studio
