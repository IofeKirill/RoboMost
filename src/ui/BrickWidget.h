#pragma once

#include <QImage>
#include <QJsonObject>
#include <QPointer>
#include <QWidget>

class QDialog;

namespace studio {

class BrickWidget : public QWidget {
    Q_OBJECT
  public:
    explicit BrickWidget(QWidget *parent = nullptr);
    void setSnapshot(const QJsonObject &snapshot);
    int robotId() const { return m_snapshot.value("id").toInt(); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    QRectF displayRect() const;

  public slots:
    void showScreenZoom();

  signals:
    void buttonChanged(int bit, bool pressed);

  protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void hideEvent(QHideEvent *event) override;

  private:
    QRectF imageRect() const;
    QRectF activeScreenRect() const;
    bool screenAt(const QPointF &position) const;
    int buttonAt(const QPointF &position) const;
    void updatePressed(int previous);
    void releaseButtons();
    QImage screenPixels() const;

    QImage m_body;
    QJsonObject m_snapshot;
    QPointer<QDialog> m_screenZoom;
    QPointer<QWidget> m_screenZoomView;
    int m_mouseButton = 0;
    int m_keyButtons = 0;
};

} // namespace studio
