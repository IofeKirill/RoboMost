#include "ui/ControllerConsole.h"
#include <QApplication>
#include <QDebug>
#include <QDialog>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

namespace {
int checks = 0;

void check(bool value, const char *message) {
    ++checks;
    if (!value)
        qFatal("%s", message);
}

void key(QWidget &widget, QEvent::Type type, int key) {
    QKeyEvent e(type, key, Qt::NoModifier);
    QApplication::sendEvent(&widget, &e);
}

void mouse(QWidget &widget, QEvent::Type type, QPointF pos, Qt::MouseButtons held) {
    QMouseEvent e(type, pos, widget.mapToGlobal(pos.toPoint()), Qt::LeftButton, held, Qt::NoModifier);
    QApplication::sendEvent(&widget, &e);
}

struct Event {
    int robot, bit;
    bool pressed;
};
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    studio::ControllerConsole console;
    console.resize(300, 420);
    console.show();
    app.processEvents();
    QVector<Event> events;
    QObject::connect(&console, &studio::ControllerConsole::buttonChanged,
                     [&](int bit, bool pressed) { events.append({console.robotId(), bit, pressed}); });
    QJsonObject nxt{
        {"id", 7}, {"platform", "ev3"}, {"controller", "NXT"}, {"screen", QJsonArray{QString("NXT 100x64")}}};
    console.setSnapshot(nxt);
    auto pixels = console.displayPixels();
    check(pixels.size() == QSize(100, 64),
          "NXT keeps its own 100 by 64 LCD instead of an EV3 framebuffer size");
    int dark = 0;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 100; ++x)
            if (qGray(pixels.pixel(x, y)) < 70)
                ++dark;
    check(dark > 10, "NXT text is rasterized into its actual logical screen");
    QByteArray bytes(13 * 64, 0);
    bytes[0] = 1;
    auto compact = nxt;
    compact["screenFrame"] = QString::fromLatin1(bytes.toHex());
    console.setSnapshot(compact);
    pixels = console.displayPixels();
    check(qGray(pixels.pixel(0, 0)) < 70 && qGray(pixels.pixel(1, 0)) > 100,
          "Native compact NXT pixels keep their positions without rescaling");
    QByteArray pages(800, 0);
    pages[799] = char(0x80);
    compact["screenFrame"] = QString::fromLatin1(pages.toHex());
    compact["screenEncoding"] = "nxt-pages";
    console.setSnapshot(compact);
    pixels = console.displayPixels();
    check(qGray(pixels.pixel(99, 63)) < 70 && qGray(pixels.pixel(99, 62)) > 100,
          "The actual NXT firmware page packing preserves the last LCD pixel");
    console.setSnapshot(nxt);
    for (int bit : {16, 8, 2, 32}) {
        check(!console.buttonRect(bit).isEmpty(), "All four actual NXT buttons are present");
        const auto point = console.buttonRect(bit).center();
        const int before = events.size();
        mouse(console, QEvent::MouseButtonPress, point, Qt::LeftButton);
        mouse(console, QEvent::MouseButtonRelease, point, Qt::NoButton);
        check(events.size() == before + 2 && events[before].bit == bit && events[before].pressed &&
                  !events.last().pressed,
              "NXT buttons send matching press and release events");
    }
    key(console, QEvent::KeyPress, Qt::Key_Left);
    console.hide();
    check(!events.last().pressed && events.last().bit == 16,
          "Hiding the console releases held controller buttons");
    console.show();
    key(console, QEvent::KeyPress, Qt::Key_Right);
    QJsonArray matrix;
    for (int i = 0; i < 25; ++i)
        matrix.append(i % 6 == 0 ? 100 : 0);
    QJsonObject spike{
        {"id", 8},
        {"platform", "ev3"},
        {"controller", "SPIKE"},
        {"spike", QJsonObject{{"display", matrix},
                              {"displayText", "HELLO"},
                              {"statusLight", QJsonObject{{"color", 0x00b7ff}, {"brightness", 80}}}}}};
    console.setSnapshot(spike);
    check(events.last().robot == 7 && events.last().bit == 8 && !events.last().pressed,
          "Changing robots releases buttons on the previous robot before switching context");
    pixels = console.displayPixels();
    check(pixels.size() == QSize(5, 5) && qGray(pixels.pixel(0, 0)) == 255 && qGray(pixels.pixel(0, 1)) == 0,
          "SPIKE displays the 25 native LED intensities");
    check(console.buttonRect(2).isEmpty() && console.buttonRect(32).isEmpty(),
          "SPIKE does not inherit NXT or EV3 enter and back buttons");
    const int before = events.size();
    key(console, QEvent::KeyPress, Qt::Key_Enter);
    key(console, QEvent::KeyRelease, Qt::Key_Enter);
    check(events.size() == before, "An EV3 enter key cannot create a nonexistent SPIKE program button");
    for (int bit : {16, 8}) {
        const auto p = console.buttonRect(bit).center();
        mouse(console, QEvent::MouseButtonPress, p, Qt::LeftButton);
        check(events.last().robot == 8 && events.last().bit == bit && events.last().pressed,
              "SPIKE uses its own left and right buttons");
        mouse(console, QEvent::MouseButtonRelease, p, Qt::NoButton);
    }
    console.showDisplayZoom();
    app.processEvents();
    auto *zoom = console.findChild<QDialog *>("controllerDisplayZoom");
    check(zoom && zoom->windowTitle().contains("SPIKE") && zoom->windowTitle().contains("5 × 5"),
          "The matrix zoom is a SPIKE display instead of an EV3 LCD dialog");
    QJsonObject zm{{"id", 9},
                   {"platform", "zmrobo"},
                   {"controller", "E6"},
                   {"displayRows", QJsonObject{{"0", "ZMROBO"}, {"1", QString::fromUtf8("Привет!")}}}};
    console.setSnapshot(zm);
    app.processEvents();
    check(console.displayPixels().size() == QSize(240, 320),
          "E6 uses the supplied portrait touchscreen layout");
    check(console.buttonRect(32).isEmpty(), "The ZMROBO console exposes only its actual buttons");
    auto rowMessages = zm;
    rowMessages.remove("displayRows");
    rowMessages["screen"] = QJsonArray{QJsonObject{{"y", 1}, {"text", "A previous long message"}},
                                       QJsonObject{{"y", 1}, {"text", "Hi"}}};
    console.setSnapshot(rowMessages);
    const auto replaced = console.displayPixels();
    rowMessages["displayRows"] = QJsonObject{{"1", "Hi"}};
    console.setSnapshot(rowMessages);
    check(replaced == console.displayPixels(), "ZMROBO row updates replace old text and retain line spacing");
    QImage liveLcd(240, 320, QImage::Format_RGB32);
    liveLcd.fill(Qt::blue);
    console.setSnapshot(zm, liveLcd);
    check(console.displayPixels() == liveLcd, "The E6 console renders the native LCD frame");
    liveLcd.setPixelColor(2, 3, Qt::red);
    console.setSnapshot(zm, liveLcd);
    check(console.displayPixels().pixelColor(2, 3) == QColor(Qt::red),
          "An LCD pixel update is visible even if the robot snapshot itself did not change");
    zm["controller"] = "M6";
    console.setSnapshot(zm);
    check(console.displayPixels().size() == QSize(160, 128), "M6 keeps its separate compact display layout");
    if (!qEnvironmentVariable("ROBOMOST_CONTROLLER_SCREENSHOT").isEmpty()) {
        QWidget host;
        auto *layout = new QHBoxLayout(&host);
        auto *a = new studio::ControllerConsole;
        auto *b = new studio::ControllerConsole;
        auto *c = new studio::ControllerConsole;
        auto *d = new studio::ControllerConsole;
        a->setSnapshot(nxt);
        b->setSnapshot(spike);
        c->setSnapshot(zm);
        zm["controller"] = "E6";
        d->setSnapshot(zm);
        for (auto *view : {a, b, c, d})
            layout->addWidget(view);
        host.resize(1120, 440);
        host.show();
        app.processEvents();
        host.grab().save(qEnvironmentVariable("ROBOMOST_CONTROLLER_SCREENSHOT"));
    }
    qInfo() << checks << "native controller console checks passed";
}
