#include "ui/BrickWidget.h"
#include "screen.h"

#include <QApplication>
#include <QDialog>
#include <QEvent>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QVector>
#include <QDebug>
#include <algorithm>

namespace {
int checks = 0;

void check(bool yes, const char *message) {
    ++checks;
    if (!yes)
        qFatal("Brick LCD check failed: %s", message);
}

QJsonObject snapshot(const ev3studio::display::Framebuffer &frame) {
    return {{"screenFrame", QString::fromStdString(frame.hex())}};
}

void mouse(QWidget &widget, QEvent::Type type, const QPointF &point, Qt::MouseButton button,
           Qt::MouseButtons buttons) {
    QMouseEvent event(type, point, widget.mapToGlobal(point.toPoint()), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(&widget, &event);
}

QPointF sourcePoint(const QWidget &widget, double x, double y) {
    QSizeF image(960, 1280);
    image.scale(QSizeF(widget.size()) - QSizeF(8, 8), Qt::KeepAspectRatio);
    return {((widget.width() - image.width()) / 2) + x * image.width() / 960,
            ((widget.height() - image.height()) / 2) + y * image.height() / 1280};
}

QRect pixelRect(const QWidget &widget, const QImage &image, const QRectF &logical) {
    const double dpr = double(image.width()) / widget.width();
    return QRectF(logical.topLeft() * dpr, logical.size() * dpr).toAlignedRect().intersected(image.rect());
}

QRect nativeArea(const QImage &image) {
    const QColor green("#7d916e");
    int left = image.width(), right = -1, top = image.height(), bottom = -1;
    const int midX = image.width() / 2, midY = image.height() / 2;
    for (int x = 0; x < image.width(); ++x)
        if (image.pixelColor(x, midY) == green) {
            left = std::min(left, x);
            right = x;
        }
    for (int y = 0; y < image.height(); ++y)
        if (image.pixelColor(midX, y) == green) {
            top = std::min(top, y);
            bottom = y;
        }
    return right >= left && bottom >= top ? QRect(QPoint(left, top), QPoint(right, bottom)) : QRect();
}

bool cellColor(const QImage &image, const QRect &area, int x, int y, const QColor &color) {
    const int scale = area.width() / 178;
    for (int row = area.top() + y * scale; row < area.top() + (y + 1) * scale; ++row)
        for (int column = area.left() + x * scale; column < area.left() + (x + 1) * scale; ++column)
            if (image.pixelColor(column, row) != color)
                return false;
    return true;
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    auto *brick = new studio::BrickWidget;
    brick->resize(brick->minimumSizeHint());
    brick->show();
    app.processEvents();
    ev3studio::display::Framebuffer frame;
    brick->setSnapshot(snapshot(frame));
    const QImage blank = brick->grab().toImage();
    const QRect display = pixelRect(*brick, blank, brick->displayRect());
    check(display.width() < 178 && display.height() < 128,
          "small brick fixture really downsamples the native LCD");
    for (int column = 40; column < 56; ++column) {
        frame.clear();
        frame.line(column, 0, column, 127);
        brick->setSnapshot(snapshot(frame));
        const auto current = brick->grab().toImage();
        qint64 darkness = 0;
        for (int y = display.top(); y <= display.bottom(); ++y)
            for (int x = display.left(); x <= display.right(); ++x)
                darkness += std::max(0, qGray(blank.pixel(x, y)) - qGray(current.pixel(x, y)));
        check(darkness > 500, "every thin glyph column remains visible while the LCD is downsampled");
    }

    frame.clear();
    frame.pixel(0, 0, ev3studio::display::Ink::Black);
    frame.pixel(177, 127, ev3studio::display::Ink::Black);
    brick->setSnapshot(snapshot(frame));
    QVector<QPair<int, bool>> buttons;
    QObject::connect(brick, &studio::BrickWidget::buttonChanged, brick,
                     [&buttons](int bit, bool pressed) { buttons.append({bit, pressed}); });
    const QPointF lcd = brick->displayRect().center();
    mouse(*brick, QEvent::MouseMove, lcd, Qt::NoButton, Qt::NoButton);
    check(brick->toolTip().contains("Двойной щелчок"), "LCD exposes the enlarged preview gesture");
    QKeyEvent held(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
    QApplication::sendEvent(brick, &held);
    check(buttons.last() == qMakePair(16, true), "original brick keyboard still presses hardware buttons");
    mouse(*brick, QEvent::MouseButtonDblClick, lcd, Qt::LeftButton, Qt::LeftButton);
    app.processEvents();
    auto *popup = brick->findChild<QDialog *>("ev3ScreenZoom");
    check(popup && popup->isVisible() && popup->windowModality() == Qt::NonModal,
          "LCD double click opens a non-modal enlarged preview");
    check(buttons.last() == qMakePair(16, false), "opening preview releases held keys exactly as focus loss");
    auto *view = popup->findChild<QWidget *>("ev3ScreenZoomView");
    check(view && view->minimumWidth() >= 178 * 2 && view->minimumHeight() >= 128 * 2,
          "enlarged preview cannot shrink below two native pixels per displayed pixel");
    const auto enlarged = view->grab().toImage();
    const auto area = nativeArea(enlarged);
    check(!area.isEmpty() && area.width() % 178 == 0 && area.height() % 128 == 0 &&
              area.width() / 178 == area.height() / 128 && area.width() / 178 >= 2,
          "enlarged screen uses one exact integer scale and preserves native aspect ratio");
    check(cellColor(enlarged, area, 0, 0, QColor(23, 35, 20)) &&
              cellColor(enlarged, area, 177, 127, QColor(23, 35, 20)),
          "first and last native pixels are complete crisp blocks without clipping");
    check(cellColor(enlarged, area, 1, 0, QColor("#7d916e")),
          "upscaling does not blur a dark pixel into its white neighbor");

    frame.clear();
    frame.pixel(20, 25, ev3studio::display::Ink::Black);
    brick->setSnapshot(snapshot(frame));
    const auto updated = view->grab().toImage();
    check(cellColor(updated, area, 0, 0, QColor("#7d916e")) &&
              cellColor(updated, area, 20, 25, QColor(23, 35, 20)),
          "program frame changes immediately update the already open enlarged display");
    popup->resize(popup->size() + QSize(91, 73));
    app.processEvents();
    const auto resized = view->grab().toImage();
    const auto resizedArea = nativeArea(resized);
    check(resizedArea.width() % 178 == 0 && resizedArea.height() % 128 == 0 &&
              resizedArea.width() / 178 == resizedArea.height() / 128,
          "manual window resizing keeps whole-pixel scaling");
    mouse(*brick, QEvent::MouseButtonDblClick, lcd, Qt::LeftButton, Qt::LeftButton);
    app.processEvents();
    check(brick->findChildren<QDialog *>("ev3ScreenZoom").size() == 1,
          "repeated double click reuses the visible screen window");

    const QPointF enter = sourcePoint(*brick, 505, 815);
    mouse(*brick, QEvent::MouseButtonPress, enter, Qt::LeftButton, Qt::LeftButton);
    mouse(*brick, QEvent::MouseButtonRelease, enter, Qt::LeftButton, Qt::NoButton);
    check(buttons[buttons.size() - 2] == qMakePair(2, true) && buttons.last() == qMakePair(2, false),
          "realistic brick mouse buttons still work while enlarged screen is open");
    QPointer<QDialog> oldPopup = popup;
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(popup, &escape);
    app.processEvents();
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    check(oldPopup.isNull(), "Escape closes and deletes only the enlarged screen window");
    QVector<QPair<int, bool>> contexts;
    QObject::connect(brick, &studio::BrickWidget::buttonChanged, brick,
                     [brick, &contexts](int, bool pressed) { contexts.append({brick->robotId(), pressed}); });
    auto firstRobot = snapshot(frame); firstRobot["id"] = 71;
    brick->setSnapshot(firstRobot);
    QKeyEvent leftHeld(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
    QApplication::sendEvent(brick, &leftHeld);
    auto secondRobot = firstRobot; secondRobot["id"] = 72;
    brick->setSnapshot(secondRobot);
    check(contexts.size() >= 2 && contexts[contexts.size()-2] == qMakePair(71, true) &&
              contexts.last() == qMakePair(71, false) && brick->robotId() == 72,
          "switching virtual bricks releases held keys on the previous robot before changing context");
    mouse(*brick, QEvent::MouseButtonPress, enter, Qt::LeftButton, Qt::LeftButton);
    brick->hide();
    check(contexts.last() == qMakePair(72, false),
          "hiding the EV3 panel releases a held mouse button on its own robot");
    brick->show(); app.processEvents();
    brick->showScreenZoom();
    app.processEvents();
    QPointer<QDialog> ownedPopup = brick->findChild<QDialog *>("ev3ScreenZoom");
    check(ownedPopup && ownedPopup->isVisible(), "enlarged screen can be opened again after closing");
    delete brick;
    check(ownedPopup.isNull(), "destroying the brick also destroys its enlarged screen window");
    qInfo() << checks << "brick LCD readability checks passed";
}
