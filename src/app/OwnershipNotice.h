#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QEvent>
#include <QObject>
#include <QPointer>
#include <array>

class QDialog;
class QWidget;

namespace studio {

// An embedded native window forwards accelerators to the Qt application
// filter. These events do not participate in ordinary shortcut dispatch.
class EmbeddedKeyEvent final : public QEvent {
public:
    static QEvent::Type eventType() {
        static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
        return type;
    }
    EmbeddedKeyEvent(quint32 scanCode, Qt::KeyboardModifiers modifiers, bool released, bool repeat)
        : QEvent(eventType()), scanCode(scanCode), modifiers(modifiers), released(released), repeat(repeat) {}
    const quint32 scanCode;
    const Qt::KeyboardModifiers modifiers;
    const bool released, repeat;
};

class OwnershipNotice final : public QObject {
public:
    OwnershipNotice(QWidget &window, const char *const (&prefixHashes)[3]);

protected:
    bool eventFilter(QObject *target, QEvent *event) override;

private:
    bool key(quint32 scanCode, Qt::KeyboardModifiers modifiers, bool released, bool repeat, bool preview);
    void openNotice();

    QWidget &m_window;
    std::array<QByteArray, 3> m_prefixHashes;
    QByteArray m_entry;
    QElapsedTimer m_lastKey;
    QPointer<QDialog> m_notice;
    bool m_openQueued = false;
};

} // namespace studio
