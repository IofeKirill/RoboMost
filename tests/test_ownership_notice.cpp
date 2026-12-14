#include "app/OwnershipNotice.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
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
    const auto press = [&](int i, Qt::KeyboardModifiers pressed, bool repeat = false) {
        QKeyEvent key(QEvent::KeyPress, int(u'а'), pressed,
                      quint8(input.at(i)), 0, 0, QString{}, repeat);
        app.sendEvent(&focus, &key);
        app.processEvents();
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
    const auto releaseAll = [&] {
        for (const quint8 code : input) {
            QKeyEvent key(QEvent::KeyRelease, int(u'а'), modifiers, code, 0, 0);
            app.sendEvent(&focus, &key);
        }
        app.processEvents();
    };
    press(0, modifiers);
    press(2, modifiers);
    press(1, modifiers, true);
    if (hasNotice()) return failed("Auto-repeat completed an incomplete chord.");
    releaseAll();
    for (int i=0; i<3; ++i) press(i, modifiers | Qt::AltModifier);
    if (hasNotice()) return failed("An extra modifier opened the notice.");
    releaseAll();
    press(0, modifiers);
    press(2, modifiers);
    if (hasNotice()) return failed("An incomplete chord opened the notice.");
    press(1, modifiers);
    if (!hasNotice()) return failed("The completed physical input did not open the notice.");
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    app.sendEvent(window.findChild<QDialog *>(), &escape);
    app.processEvents();
    app.sendPostedEvents(nullptr, QEvent::DeferredDelete);
    if (hasNotice()) return failed("Escape did not close the notice.");

    releaseAll();
    window.activateWindow();
    app.processEvents();
    for (const quint8 code : input) {
        studio::EmbeddedKeyEvent key(code, modifiers, false, false);
        key.ignore();
        app.sendEvent(&focus, &key);
        if (code == quint8(input.back()) && !key.isAccepted()) return failed("The completing accelerator was lost.");
    }
    app.processEvents();
    return hasNotice() ? EXIT_SUCCESS : failed("The embedded-view input did not open the notice.");
}
