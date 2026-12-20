#include "../app/Localization.h"
#include "../app/ApplicationPaths.h"
#include "ControllerConsole.h"
#include "../app/VexIQ.h"
#include "../../runtime/screen.h"
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFocusEvent>
#include <QHideEvent>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace studio {
namespace {
constexpr int Enter = 2, Right = 8, Left = 16, Back = 32;

QPointF mousePoint(const QMouseEvent *e) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}

QString name(int bit) {
    return bit == Left    ? "Влево · ←"
           : bit == Right ? "Вправо · →"
           : bit == Enter ? "Ввод · Enter"
           : bit == Back  ? "Назад · Esc"
                          : QString();
}
} // namespace

ControllerConsole::ControllerConsole(QWidget *parent) : QWidget(parent) {
    setObjectName("controllerConsole");
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMinimumSize(minimumSizeHint());
}

QString ControllerConsole::controller() const {
    return m_snapshot.value("platform").toString() == "zmrobo"
               ? m_snapshot.value("controller").toString("E6")
               : m_snapshot.value("controller").toString("NXT");
}

int ControllerConsole::robotId() const {
    return m_snapshot.value("id").toInt();
}

QSize ControllerConsole::sizeHint() const {
    return controller() == "M6" ? QSize(280, 280) : QSize(260, 350);
}

QSize ControllerConsole::minimumSizeHint() const {
    return {170, 210};
}

void ControllerConsole::setSnapshot(const QJsonObject &snapshot, const QImage &zmDisplay) {
    if (m_snapshot == snapshot && m_zmDisplay.cacheKey() == zmDisplay.cacheKey())
        return;
    if (snapshot.value("id") != m_snapshot.value("id") ||
        snapshot.value("controller") != m_snapshot.value("controller") ||
        snapshot.value("platform") != m_snapshot.value("platform")) {
        releaseButtons();
        if (m_zoom)
            m_zoom->close();
        m_zoom = nullptr;
        m_zoomLabel = nullptr;
    }
    m_snapshot = snapshot;
    m_zmDisplay = zmDisplay;
    const auto c = controller();
    const QString resource = VexIQ::isController(c) ? QString() :
                             c == "NXT"     ? "nxt_brick.png"
                             : c == "SPIKE" ? "spike_hub.png"
                             : c == "E7"    ? "zm_controller_e7.png"
                             : c == "M6"    ? "zm_robot_m6.png"
                                            : "zm_controller.png";
    if (resource != m_artwork) {
        m_artwork = resource;
        m_body = {};
        QStringList paths{":/images/" + resource,
                          ApplicationPaths::dataDirectory() + "/resources/images/" + resource};
#ifdef STUDIO_SOURCE_DIR
        paths << QStringLiteral(STUDIO_SOURCE_DIR) + "/resources/images/" + resource;
#endif
        for (const auto &path : paths)
            if (m_body.load(path))
                break;
        updateGeometry();
    }
    setAccessibleName(VexIQ::isController(c) ? VexIQ::title(c) :
                      c == "SPIKE" ? studio::Localization::text("Хаб SPIKE · матрица 5 на 5")
                      : c == "NXT" ? studio::Localization::text("Блок NXT · экран 100 на 64")
                                   : studio::Localization::text("Контроллер ZMROBO ") + c);
    setToolTip(c == "SPIKE"
                   ? studio::Localization::text("Кнопки хаба: ← и →. Двойной щелчок по матрице — увеличить.")
                   : studio::Localization::text("Кнопки контроллера — мышь или клавиатура. Двойной щелчок по экрану — увеличить."));
    updateZoom();
    update();
}

QRectF ControllerConsole::sourceRect() const {
    return controller() == "M6" ? QRectF(273, 333, 522, 524) : QRectF(0, 0, 960, 1280);
}

QRectF ControllerConsole::targetRect() const {
    QSizeF fitted = sourceRect().size();
    fitted.scale(QSizeF(std::max(1, width() - 8), std::max(1, height() - 8)), Qt::KeepAspectRatio);
    return {QPointF((width() - fitted.width()) / 2, (height() - fitted.height()) / 2), fitted};
}

QRectF ControllerConsole::mappedRect(const QRectF &source) const {
    const auto src = sourceRect(), target = targetRect();
    const double sx = target.width() / src.width(), sy = target.height() / src.height();
    return {target.x() + (source.x() - src.x()) * sx, target.y() + (source.y() - src.y()) * sy,
            source.width() * sx, source.height() * sy};
}

QRectF ControllerConsole::sourceScreenRect() const {
    const auto c = controller();
    if (VexIQ::isController(c)) return QRectF(122,310,716,570);
    return c == "SPIKE" ? QRectF(340, 490, 300, 300)
           : c == "NXT" ? QRectF(269, 317, 417, 267)
           : c == "M6"  ? QRectF(343, 375, 380, 288)
                        : QRectF(263, 228, 439, 586);
}

QRectF ControllerConsole::displayRect() const {
    return mappedRect(sourceScreenRect());
}

QRectF ControllerConsole::sourceButtonRect(int bit) const {
    const auto c = controller();
    if (VexIQ::isController(c)) {
        if (bit==Left) return {175,1007,128,112};
        if (bit==Right) return {335,1007,128,112};
        if (bit==Enter) return {495,1007,128,112};
        if (bit==Back) return {655,1007,128,112};
        return {};
    }
    if (c == "SPIKE") {
        if (bit == Left)
            return {300, 897, 95, 92};
        if (bit == Right)
            return {580, 897, 95, 92};
        return {};
    }
    if (c == "NXT") {
        if (bit == Left)
            return {274, 719, 128, 124};
        if (bit == Right)
            return {550, 719, 128, 124};
        if (bit == Enter)
            return {419, 720, 119, 121};
        if (bit == Back)
            return {419, 861, 119, 91};
    } else if (c == "M6") {
        if (bit == Left)
            return {357, 709, 84, 53};
        if (bit == Right)
            return {625, 709, 84, 53};
        if (bit == Enter)
            return {484, 684, 96, 80};
    } else {
        if (bit == Left)
            return {307, 976, 117, 75};
        if (bit == Right)
            return {538, 976, 117, 75};
        if (bit == Enter)
            return {421, 952, 120, 117};
    }
    return {};
}

QRectF ControllerConsole::buttonRect(int bit) const {
    const auto r = sourceButtonRect(bit);
    return r.isEmpty() ? QRectF{} : mappedRect(r);
}

QImage ControllerConsole::displayPixels() const {
    if (VexIQ::isController(controller())) {
        if (!m_zmDisplay.isNull()) return m_zmDisplay;
        QImage image(160,128,QImage::Format_RGB32);
        image.fill(Qt::black);
        return image;
    }
    if (m_snapshot.value("platform") == "zmrobo" && !m_zmDisplay.isNull())
        return m_zmDisplay;
    const auto c = controller();
    if (c == "SPIKE") {
        const auto matrix = m_snapshot.value("spike").toObject().value("display").toArray();
        QImage image(5, 5, QImage::Format_RGB32);
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 5; ++x) {
                const auto row =
                    matrix.size() == 5 && matrix[y].isArray() ? matrix[y].toArray() : QJsonArray{};
                const auto v = !row.isEmpty()              ? x < row.size() ? row[x] : QJsonValue()
                                            : y * 5 + x < matrix.size() ? matrix[y * 5 + x]
                                                           : QJsonValue();
                const int b = qBound(0, int(v.toDouble()), 100);
                image.setPixelColor(x, y, QColor::fromRgbF(b / 100., b / 100., b / 100.));
            }
        return image;
    }
    if (c == "NXT") {
        ev3studio::display::Framebuffer frame;
        const auto hex = m_snapshot.value("screenFrame").toString().toLatin1();
        const auto bytes = QByteArray::fromHex(hex);
        const bool pages =
            bytes.size() == 100 * 8 && (m_snapshot.value("screenEncoding").toString().isEmpty() ||
                                        m_snapshot.value("screenEncoding").toString() == "nxt-pages");
        const bool compact = bytes.size() == 13 * 64;
        const bool hasFrame =
            !compact && !pages && frame.fromHex(std::string(hex.constData(), std::size_t(hex.size())));
        if (!hasFrame && !compact && !pages) {
            int line = 0;
            for (const auto &value : m_snapshot.value("screen").toArray()) {
                const auto row = value.toObject();
                const auto text = value.isString() ? value.toString() : row.value("text").toString();
                const auto utf8 = text.toUtf8();
                const int font = qBound(0, row.value("font").toInt(), 3);
                frame.text(row.value("x").toInt(), value.isString() ? line * 8 : row.value("y").toInt(),
                           std::string(utf8.constData(), std::size_t(utf8.size())),
                           static_cast<ScreenFont>(font), row.value("inverse").toBool());
                ++line;
            }
        }
        QImage image(100, 64, QImage::Format_RGB32);
        image.fill(QColor("#adbe8f"));
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 100; ++x) {
                const bool on =
                    pages     ? ((static_cast<unsigned char>(bytes[x + (y / 8) * 100]) >> (y % 8)) & 1)
                    : compact ? ((static_cast<unsigned char>(bytes[y * 13 + x / 8]) >> (x % 8)) & 1)
                              : frame.pixel(x, y);
                if (on)
                    image.setPixelColor(x, y, QColor("#1b2b20"));
            }
        return image;
    }
    QImage image(c == "M6" ? QSize(160, 128) : QSize(240, 320), QImage::Format_RGB32);
    image.fill(QColor("#f1f4f5"));
    QPainter painter(&image);
    painter.setPen(QColor("#15232d"));
    QFont font("DejaVu Sans Mono");
    font.setPixelSize(c == "M6" ? 10 : 14);
    painter.setFont(font);
    const int lineHeight = c == "M6" ? 14 : 20;
    auto rows = m_snapshot.value("displayRows").toObject();
    if (rows.isEmpty()) {
        int line = 0;
        for (const auto &value : m_snapshot.value("screen").toArray()) {
            const auto row = value.toObject();
            const int index = value.isString() ? line : row.value("y").toInt();
            // ZMROBO display messages address text rows, not LCD pixels.
            // Replacing a row also removes the previous, longer message.
            rows[QString::number(index)] = value.isString() ? value.toString() : row.value("text").toString();
            ++line;
        }
    }
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        bool ok = false;
        const int row = it.key().toInt(&ok);
        if (ok && row >= 0 && row < 32)
            painter.drawText(QRect(4, row * lineHeight, image.width() - 8, lineHeight), Qt::AlignVCenter,
                             it.value().toString().left(500));
    }
    return image;
}

void ControllerConsole::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const auto target = targetRect();
    if (VexIQ::isController(controller())) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#586770"),2));
        p.setBrush(QColor("#28353e"));
        p.drawRoundedRect(target.adjusted(6,5,-6,-5),18,18);
        p.setPen(QColor("#eef3ee"));
        p.drawText(mappedRect(QRectF(122,115,716,130)),Qt::AlignCenter,VexIQ::title(controller()));
        for (const auto &key : QList<QPair<int,QString>>{{Left,"←"},{Right,"→"},{Enter,"↑"},{Back,"↓"}}) {
            p.setBrush(QColor("#394d57"));
            p.drawRoundedRect(buttonRect(key.first),6,6);
            p.drawText(buttonRect(key.first),Qt::AlignCenter,key.second);
        }
    } else if (!m_body.isNull())
        p.drawImage(target, m_body, sourceRect());
    else {
        p.setPen(palette().text().color());
        p.drawText(rect(), Qt::AlignCenter, "Изображение контроллера недоступно");
    }
    const auto c = controller();
    if (c == "SPIKE") {
        const auto pixels = displayPixels();
        const auto display = displayRect();
        const double pitch = display.width() / 5;
        p.setRenderHint(QPainter::Antialiasing);
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 5; ++x) {
                const double level = qGray(pixels.pixel(x, y)) / 255.;
                const QRectF dot(display.x() + x * pitch + pitch * .2, display.y() + y * pitch + pitch * .2,
                                 pitch * .6, pitch * .6);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor("#d6d9d8"));
                p.drawRoundedRect(dot, pitch * .14, pitch * .14);
                if (level > 0) {
                    QColor color("#fff1b1");
                    color.setAlphaF(level);
                    p.setBrush(color);
                    p.drawRoundedRect(dot, pitch * .14, pitch * .14);
                }
            }
        const auto status = m_snapshot.value("spike").toObject().value("statusLight").toObject();
        if (status.value("brightness").toDouble() > 0) {
            auto color = QColor::fromRgb(status.value("color").toInt(0xffffff));
            color.setAlphaF(qBound(0., status.value("brightness").toDouble() / 100., 1.));
            const auto ring = mappedRect(QRectF(416, 877, 144, 144));
            p.setPen(QPen(color, std::max(1., ring.width() * .07)));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(ring);
        }
    } else {
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(displayRect(), displayPixels());
    }
    const int pressed = m_mouse | m_keys | m_snapshot.value("buttons").toInt();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(39, 142, 212, 110));
    for (int bit : {Left, Right, Enter, Back})
        if ((pressed & bit) && !buttonRect(bit).isEmpty())
            p.drawRoundedRect(buttonRect(bit), 4, 4);
}

int ControllerConsole::buttonAt(QPointF position) const {
    for (int bit : {Left, Right, Enter, Back})
        if (buttonRect(bit).contains(position))
            return bit;
    return 0;
}

int ControllerConsole::keyButton(int key) const {
    if (VexIQ::isController(controller())) {
        if (key==Qt::Key_Up) return Enter;
        if (key==Qt::Key_Down) return Back;
    }
    if (key == Qt::Key_Left)
        return Left;
    if (key == Qt::Key_Right)
        return Right;
    if (controller() == "SPIKE")
        return 0;
    if (key == Qt::Key_Enter || key == Qt::Key_Return || key == Qt::Key_Space)
        return Enter;
    if (controller() == "NXT" && (key == Qt::Key_Escape || key == Qt::Key_Backspace))
        return Back;
    return 0;
}

void ControllerConsole::pressedChanged(int before) {
    const int current = m_mouse | m_keys;
    for (int bit : {Left, Right, Enter, Back})
        if ((before & bit) != (current & bit))
            emit buttonChanged(bit, (current & bit) != 0);
    update();
}

void ControllerConsole::releaseButtons() {
    const int before = m_mouse | m_keys;
    m_mouse = m_keys = 0;
    pressedChanged(before);
}

void ControllerConsole::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(e);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    const int before = m_mouse | m_keys;
    m_mouse = buttonAt(mousePoint(e));
    pressedChanged(before);
    e->accept();
}

void ControllerConsole::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(e);
        return;
    }
    const int before = m_mouse | m_keys;
    m_mouse = 0;
    pressedChanged(before);
    e->accept();
}

void ControllerConsole::mouseMoveEvent(QMouseEvent *e) {
    const int bit = buttonAt(mousePoint(e));
    setCursor(bit || displayRect().contains(mousePoint(e)) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (bit)
        setToolTip(name(bit));
    if (m_mouse && bit != m_mouse) {
        const int before = m_mouse | m_keys;
        m_mouse = 0;
        pressedChanged(before);
    }
    QWidget::mouseMoveEvent(e);
}

void ControllerConsole::mouseDoubleClickEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && displayRect().contains(mousePoint(e))) {
        showDisplayZoom();
        e->accept();
    } else
        QWidget::mouseDoubleClickEvent(e);
}

void ControllerConsole::keyPressEvent(QKeyEvent *e) {
    const int bit = keyButton(e->key());
    if (!bit) {
        QWidget::keyPressEvent(e);
        return;
    }
    if (!e->isAutoRepeat()) {
        const int before = m_mouse | m_keys;
        m_keys |= bit;
        pressedChanged(before);
    }
    e->accept();
}

void ControllerConsole::keyReleaseEvent(QKeyEvent *e) {
    const int bit = keyButton(e->key());
    if (!bit) {
        QWidget::keyReleaseEvent(e);
        return;
    }
    if (!e->isAutoRepeat()) {
        const int before = m_mouse | m_keys;
        m_keys &= ~bit;
        pressedChanged(before);
    }
    e->accept();
}

void ControllerConsole::hideEvent(QHideEvent *e) {
    releaseButtons();
    QWidget::hideEvent(e);
}

void ControllerConsole::focusOutEvent(QFocusEvent *e) {
    releaseButtons();
    QWidget::focusOutEvent(e);
}

void ControllerConsole::updateZoom() {
    if (!m_zoomLabel)
        return;
    const auto pixels = displayPixels();
    m_zoomLabel->setPixmap(
        QPixmap::fromImage(pixels).scaled(controller() == "SPIKE" ? QSize(350, 350) : QSize(400, 320),
                                          Qt::KeepAspectRatio, Qt::FastTransformation));
}

void ControllerConsole::showDisplayZoom() {
    releaseButtons();
    if (m_zoom) {
        m_zoom->show();
        m_zoom->raise();
        return;
    }
    auto *dialog = new QDialog(this, Qt::Window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("controllerDisplayZoom");
    dialog->setWindowTitle(controller() == "SPIKE" ? studio::Localization::text("Матрица SPIKE · 5 × 5")
                           : controller() == "NXT" ? studio::Localization::text("Экран NXT · 100 × 64")
                                                   : studio::Localization::text("Экран ZMROBO ") + controller());
    auto *layout = new QVBoxLayout(dialog);
    auto *label = new QLabel;
    label->setAlignment(Qt::AlignCenter);
    label->setObjectName("controllerDisplayZoomImage");
    layout->addWidget(label, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    buttons->button(QDialogButtonBox::Close)->setText(studio::Localization::text("Закрыть"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    m_zoom = dialog;
    m_zoomLabel = label;
    updateZoom();
    dialog->show();
}
} // namespace studio
