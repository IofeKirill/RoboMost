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

namespace studio {
namespace {
constexpr auto RequiredModifiers = Qt::ControlModifier | Qt::ShiftModifier;
constexpr auto ModifierMask = RequiredModifiers | Qt::AltModifier | Qt::MetaModifier | Qt::GroupSwitchModifier;
constexpr int KeyTimeoutMs = 3000;

quint32 physicalKey(const QKeyEvent &event) {
    auto scan = event.nativeScanCode();
#if defined(Q_OS_LINUX)
    // XKB key codes use the Linux input codes with an offset of eight.
    if (QApplication::platformName() == "xcb" || QApplication::platformName().startsWith("wayland"))
        scan = scan >= 8 ? scan - 8 : 0;
#endif
    return scan;
}
}

OwnershipNotice::OwnershipNotice(QWidget &window, const char *const (&prefixHashes)[3])
    : QObject(&window), m_window(window) {
    for (std::size_t i = 0; i < m_prefixHashes.size(); ++i)
        m_prefixHashes[i] = QByteArray::fromHex(prefixHashes[i]);
    if (!m_prefixHashes.back().isEmpty())
        qApp->installEventFilter(this);
}

bool OwnershipNotice::eventFilter(QObject *target, QEvent *event) {
    const auto type = event->type();
    if (type == QEvent::ApplicationDeactivate || type == QEvent::WindowDeactivate) m_entry.clear();
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease && type != QEvent::ShortcutOverride &&
        type != EmbeddedKeyEvent::eventType()) return false;
    const auto *widget = qobject_cast<QWidget *>(target);
    if (!widget || widget->window() != &m_window || m_notice || m_openQueued) return false;

    bool handled;
    if (type == EmbeddedKeyEvent::eventType()) {
        const auto *embedded = static_cast<EmbeddedKeyEvent *>(event);
        handled = key(embedded->scanCode, embedded->modifiers, embedded->released, embedded->repeat, false);
    } else {
        const auto *input = static_cast<QKeyEvent *>(event);
        auto modifiers = input->modifiers();
        if (type == QEvent::KeyRelease && (input->key() == Qt::Key_Control || input->key() == Qt::Key_Shift))
            modifiers = Qt::NoModifier;
        handled = key(physicalKey(*input), modifiers, type == QEvent::KeyRelease,
                      input->isAutoRepeat(), type == QEvent::ShortcutOverride);
    }
    if (handled) event->accept();
    return handled;
}

bool OwnershipNotice::key(quint32 scanCode, Qt::KeyboardModifiers modifiers, bool released, bool repeat, bool preview) {
    // Qt can synthesize ShortcutOverride without copying native scan codes.
    // Leave the in-progress sequence for the corresponding key press.
    if (preview && (scanCode == 0 || scanCode > 0x7f)) return false;
    if ((modifiers & ModifierMask) != RequiredModifiers ||
        (!m_entry.isEmpty() && m_lastKey.hasExpired(KeyTimeoutMs))) m_entry.clear();
    if ((modifiers & ModifierMask) != RequiredModifiers || released || repeat) return false;
    if (scanCode == 0 || scanCode > 0x7f) {
        m_entry.clear();
        return false;
    }
    const char code = static_cast<char>(scanCode);
    const auto matches = [this](const QByteArray &candidate) {
        return QCryptographicHash::hash(candidate, QCryptographicHash::Sha256) ==
               m_prefixHashes[std::size_t(candidate.size() - 1)];
    };
    QByteArray next = m_entry + code;
    if (!matches(next)) {
        m_entry.clear();
        next = QByteArray(1, code);
        if (!matches(next)) return false;
    }
    if (preview) return true;
    m_entry = next;
    m_lastKey.start();
    if (std::size_t(m_entry.size()) == m_prefixHashes.size()) {
        m_entry.clear();
        m_openQueued = true;
        // Do not enter a dialog from a synchronous WebView2 callback.
        QTimer::singleShot(0, this, [this] {
            m_openQueued = false;
            if (m_window.isActiveWindow() && !QApplication::activeModalWidget()) openNotice();
        });
    }
    return true;
}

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
