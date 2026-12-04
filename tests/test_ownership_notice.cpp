#include "app/OwnershipNotice.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <algorithm>
#include <cstdlib>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QWidget window;
    QPushButton focus(&window);
    window.show();
    window.activateWindow();
    focus.setFocus();
    app.processEvents();
    constexpr Qt::KeyboardModifiers modifiers = Qt::ControlModifier | Qt::ShiftModifier;
    // Use a fixture sequence so the shipped build input stays private.
    const QByteArray input = QByteArray::fromHex("1e302e");
    const auto hash = [&](int length) {
        return QCryptographicHash::hash(input.left(length), QCryptographicHash::Sha256).toHex();
    };
    const auto first = hash(1), second = hash(2), third = hash(3);
    const char *const fingerprints[] = {first.constData(), second.constData(), third.constData()};
    studio::OwnershipNotice notice(window, fingerprints);
    auto activeModifiers = Qt::KeyboardModifiers{};
    const auto send = [&](int i, bool released = false, bool repeat = false, bool cyrillic = true) {
        const auto modifier = i == 3 ? Qt::ControlModifier : i == 4 ? Qt::ShiftModifier : Qt::NoModifier;
        // Pass the preceding modifier state on the modifier event itself.
        // Qt versions and backends can differ on which state they report.
        QKeyEvent key(released ? QEvent::KeyRelease : QEvent::KeyPress,
                      i == 3 ? int(Qt::Key_Control) : i == 4 ? int(Qt::Key_Shift) : cyrillic ? int(u'а') : int(Qt::Key_A),
                      activeModifiers, i < 3 ? quint8(input.at(i)) : 0, 0, 0, QString{}, repeat);
        if (released) activeModifiers &= ~Qt::KeyboardModifiers(modifier);
        else activeModifiers |= modifier;
        key.ignore();
        app.sendEvent(&focus, &key);
        app.processEvents();
        return key.isAccepted();
    };
    const auto hasNotice = [&] {
        const auto *dialog = window.findChild<QDialog *>();
        const auto *label = dialog ? dialog->findChild<QLabel *>() : nullptr;
        return label && dialog->isVisible() &&
            label->text() == QStringLiteral("Автор программы — Иофе Кирилл Дмитриевич");
    };
    const auto failed = [](const char *description) {
        qCritical() << description;
        return EXIT_FAILURE;
    };
    if (send(0)) return failed("An ordinary letter was intercepted before the chord.");
    send(0, true);
    send(3);
    send(4);
    for (const int index : {0, 1, 2}) {
        send(index);
        send(index, true);
    }
    if (hasNotice()) return failed("Pressing the letters separately triggered the chord.");
    send(3, true);
    send(4, true);

    const auto closeNotice = [&] {
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        app.sendEvent(window.findChild<QDialog *>(), &escape);
        app.processEvents();
        app.sendPostedEvents(nullptr, QEvent::DeferredDelete);
        window.activateWindow();
        app.processEvents();
    };
    int order[] = {0, 1, 2, 3, 4};
    int permutation = 0;
    do {
        const bool cyrillic = permutation++ % 2 == 0;
        for (int i = 0; i < 4; ++i) {
            send(order[i], false, false, cyrillic);
            if (hasNotice()) return failed("An incomplete chord opened the notice.");
        }
        send(order[4], false, false, cyrillic);
        if (!hasNotice()) return failed("A complete chord failed in a different order or layout.");
        closeNotice();
        if (hasNotice()) return failed("Escape did not close the notice.");
        send(0, false, true, cyrillic);
        if (hasNotice()) return failed("The same held chord opened the notice again.");
        for (const int index : order) send(index, true, false, cyrillic);
    } while (std::next_permutation(std::begin(order), std::end(order)));

    const auto embedded = [&](int index, Qt::KeyboardModifiers pressed, bool released = false) {
        studio::EmbeddedKeyEvent key(index < 3 ? quint8(input.at(index)) : 0, pressed, released, false);
        key.ignore();
        app.sendEvent(&focus, &key);
        return key.isAccepted();
    };
    if (embedded(2, Qt::NoModifier) || embedded(0, Qt::ControlModifier))
        return failed("An embedded key was intercepted before the chord.");
    embedded(1, modifiers | Qt::AltModifier);
    app.processEvents();
    if (hasNotice()) return failed("An extra modifier opened the notice.");
    embedded(1, modifiers, true);
    if (!embedded(1, modifiers)) return failed("A complete embedded accelerator was lost.");
    app.processEvents();
    return hasNotice() ? EXIT_SUCCESS : failed("The embedded-view input did not open the notice.");
}
