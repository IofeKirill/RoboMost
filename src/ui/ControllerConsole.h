#pragma once
#include <QImage>
#include <QJsonObject>
#include <QPointer>
#include <QWidget>
class QDialog;
class QLabel;

namespace studio {
// Controller-specific consoles share the scene input channel, not EV3 artwork
// or its six-button/LCD layout. The existing EV3 BrickWidget stays independent.
class ControllerConsole final : public QWidget {
    Q_OBJECT
  public:
    explicit ControllerConsole(QWidget *parent = nullptr);
    void setSnapshot(const QJsonObject &snapshot, const QImage &zmDisplay = {});
    int robotId() const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    QRectF displayRect() const;
    QRectF buttonRect(int bit) const;
    QImage displayPixels() const;
  public slots:
    void showDisplayZoom();
  signals:
    void buttonChanged(int bit, bool pressed);

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    void hideEvent(QHideEvent *) override;
    void focusOutEvent(QFocusEvent *) override;

  private:
    QString controller() const;
    QRectF sourceRect() const;
    QRectF targetRect() const;
    QRectF sourceScreenRect() const;
    QRectF sourceButtonRect(int bit) const;
    QRectF mappedRect(const QRectF &) const;
    int buttonAt(QPointF position) const;
    int keyButton(int key) const;
    void pressedChanged(int before);
    void releaseButtons();
    void updateZoom();
    QJsonObject m_snapshot;
    QImage m_body;
    QImage m_zmDisplay;
    QString m_artwork;
    int m_mouse = 0, m_keys = 0;
    QPointer<QDialog> m_zoom;
    QPointer<QLabel> m_zoomLabel;
};
} // namespace studio
