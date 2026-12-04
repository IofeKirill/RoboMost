#pragma once

#include <QByteArray>
#include <QEvent>
#include <QObject>
#include <QPointer>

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
    enum class InputSource { None, Event, Physical };

    bool key(quint32 scanCode, Qt::KeyboardModifiers modifiers, bool released, bool repeat, bool preview,
             bool modifierKey = false);
    bool updateChord(Qt::KeyboardModifiers modifiers, bool keysHeld, InputSource source);
    bool windowIsActive() const;
#ifdef Q_OS_WIN
    void samplePhysicalChord();
#endif
    void openNotice();

    QWidget &m_window;
    QByteArray m_scanCodes;
    quint8 m_pressed = 0;
    InputSource m_latchedBy = InputSource::None;
    QPointer<QDialog> m_notice;
    bool m_openQueued = false;
};

} // namespace studio
