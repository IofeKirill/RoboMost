#include "Localization.h"
#include "OwnershipNotice.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace studio {
namespace {
constexpr auto RequiredModifiers = Qt::ControlModifier | Qt::ShiftModifier;
constexpr auto ModifierMask = RequiredModifiers | Qt::AltModifier | Qt::MetaModifier | Qt::GroupSwitchModifier;
constexpr quint8 AllKeys = 0b111;

QByteArray configuredKeys(const char *const (&prefixHashes)[3]) {
    QByteArray keys;
    for (const auto *fingerprint : prefixHashes) {
        const auto digest = QByteArray::fromHex(fingerprint);
        if (digest.size() != 32) return {};
        char matched = 0;
        for (int scan = 1; scan <= 0x7f; ++scan) {
            const auto code = static_cast<char>(scan);
            if (QCryptographicHash::hash(keys + code, QCryptographicHash::Sha256) == digest) {
                matched = code;
                break;
            }
        }
        if (!matched || keys.contains(matched)) return {};
        keys.append(matched);
    }
    return keys;
}

quint32 physicalKey(const QKeyEvent &event) {
    auto scan = event.nativeScanCode();
#if defined(Q_OS_LINUX)
    // XKB key codes use the Linux input codes with an offset of eight.
    if (QApplication::platformName() == "xcb" || QApplication::platformName().startsWith("wayland"))
        scan = scan >= 8 ? scan - 8 : 0;
#endif
    return scan;
}

#ifdef Q_OS_WIN
HWND foregroundFor(QWidget &window) {
    const auto hwnd = reinterpret_cast<HWND>(window.effectiveWinId());
    const auto foreground = GetForegroundWindow();
    return hwnd && foreground && GetAncestor(foreground, GA_ROOTOWNER) == hwnd ? foreground : nullptr;
}
#endif
}

OwnershipNotice::OwnershipNotice(QWidget &window, const char *const (&prefixHashes)[3])
    : QObject(&window), m_window(window), m_scanCodes(configuredKeys(prefixHashes)) {
    if (m_scanCodes.isEmpty()) return;
    qApp->installEventFilter(this);
#ifdef Q_OS_WIN
    // WebView2 omits ordinary text keys and Shift from its accelerator events.
    // Check only this window's chord, without installing a keyboard hook.
    auto *timer = new QTimer(this);
    timer->setInterval(25);
    connect(timer, &QTimer::timeout, this, &OwnershipNotice::samplePhysicalChord);
    timer->start();
#endif
}

bool OwnershipNotice::eventFilter(QObject *target, QEvent *event) {
    const auto type = event->type();
    if (type == QEvent::ApplicationDeactivate ||
        (type == QEvent::WindowDeactivate && target == &m_window && !m_notice && !m_openQueued)) {
        m_pressed = 0;
        if (m_latchedBy == InputSource::Event) m_latchedBy = InputSource::None;
    }
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease && type != QEvent::ShortcutOverride &&
        type != EmbeddedKeyEvent::eventType()) return false;
    const auto *widget = qobject_cast<QWidget *>(target);
    if (!widget || (widget->window() != &m_window && widget->window() != m_notice)) return false;

    bool handled;
    if (type == EmbeddedKeyEvent::eventType()) {
        const auto *embedded = static_cast<EmbeddedKeyEvent *>(event);
        handled = key(embedded->scanCode, embedded->modifiers, embedded->released, embedded->repeat, false);
    } else {
        const auto *input = static_cast<QKeyEvent *>(event);
        auto modifiers = input->modifiers();
        const auto changed = input->key() == Qt::Key_Control ? Qt::ControlModifier
                           : input->key() == Qt::Key_Shift ? Qt::ShiftModifier : Qt::NoModifier;
        if (type == QEvent::KeyRelease) modifiers &= ~Qt::KeyboardModifiers(changed);
        else modifiers |= changed;
        handled = key(physicalKey(*input), modifiers, type == QEvent::KeyRelease,
                      input->isAutoRepeat(), type == QEvent::ShortcutOverride, changed != Qt::NoModifier);
    }
    if (handled) event->accept();
    return handled;
}

bool OwnershipNotice::key(quint32 scanCode, Qt::KeyboardModifiers modifiers, bool released, bool repeat,
                          bool preview, bool modifierKey) {
    const auto index = scanCode && scanCode <= 0x7f ? m_scanCodes.indexOf(static_cast<char>(scanCode)) : -1;
    const bool chordInput = index >= 0 || modifierKey;
    // Closing or interacting with the notice must not rearm a chord that is still held.
    if (m_notice && (!released || !chordInput)) return false;
    auto pressed = m_pressed;
    if (index >= 0 && !repeat) {
        const auto mask = quint8(1u << index);
        if (released) pressed &= quint8(~mask);
        else pressed |= mask;
    }
    if (preview) {
        // Qt can omit the native code on a synthetic ShortcutOverride.
        return chordInput && pressed == AllKeys && (modifiers & ModifierMask) == RequiredModifiers && !m_notice;
    }
    m_pressed = pressed;
    const bool handled = updateChord(modifiers, pressed == AllKeys, InputSource::Event);
    return chordInput && handled;
}

bool OwnershipNotice::updateChord(Qt::KeyboardModifiers modifiers, bool keysHeld, InputSource source) {
    if (!keysHeld || (modifiers & RequiredModifiers) != RequiredModifiers) {
        if (source == InputSource::Physical || m_latchedBy == source) m_latchedBy = InputSource::None;
        return false;
    }
    if ((modifiers & ModifierMask) != RequiredModifiers || m_notice) return false;
    if (m_latchedBy != InputSource::None) return true;
    if (!windowIsActive() || QApplication::activeModalWidget()) return false;
    m_latchedBy = source;
    if (m_openQueued) return true;
    m_openQueued = true;
    // Do not enter a dialog from a synchronous WebView2 callback.
    QTimer::singleShot(0, this, [this] {
        m_openQueued = false;
        if (windowIsActive() && !QApplication::activeModalWidget()) openNotice();
    });
    return true;
}

bool OwnershipNotice::windowIsActive() const {
#ifdef Q_OS_WIN
    if (foregroundFor(m_window)) return true;
#endif
    return m_window.isActiveWindow();
}

#ifdef Q_OS_WIN
void OwnershipNotice::samplePhysicalChord() {
    const auto foreground = foregroundFor(m_window);
    if (!foreground) return;
    const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    Qt::KeyboardModifiers modifiers;
    if (down(VK_CONTROL)) modifiers |= Qt::ControlModifier;
    if (down(VK_SHIFT)) modifiers |= Qt::ShiftModifier;
    if (down(VK_MENU)) modifiers |= Qt::AltModifier;
    if (down(VK_LWIN) || down(VK_RWIN)) modifiers |= Qt::MetaModifier;
    const auto layout = GetKeyboardLayout(GetWindowThreadProcessId(foreground, nullptr));
    // Reconcile key releases that the embedded view may not have forwarded.
    quint8 physicallyPressed = 0;
    for (int i = 0; i < m_scanCodes.size(); ++i) {
        const auto key = MapVirtualKeyExW(static_cast<unsigned char>(m_scanCodes.at(i)), MAPVK_VSC_TO_VK_EX, layout);
        if (key && down(static_cast<int>(key))) physicallyPressed |= quint8(1u << i);
    }
    m_pressed = physicallyPressed;
    updateChord(modifiers, physicallyPressed == AllKeys, InputSource::Physical);
}
#endif

void OwnershipNotice::openNotice() {
    auto *dialog = new QDialog(&m_window);
    m_notice = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QStringLiteral("RoboMost"));
    auto *layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(24, 20, 24, 16);
    layout->addWidget(new QLabel(studio::Localization::text("Автор программы — Иофе Кирилл Дмитриевич"), dialog));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    buttons->button(QDialogButtonBox::Close)->setText(studio::Localization::text("Закрыть"));
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog->open();
}
} // namespace studio
