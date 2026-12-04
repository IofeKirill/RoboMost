#pragma once

#include <QList>
#include <QPointer>
#include <QWidget>

class QLabel;
class QPushButton;
class QTimer;

namespace studio {

class GuidedTour final : public QWidget {
    Q_OBJECT

  public:
    struct Step {
        QPointer<QWidget> target;
        QString title;
        QString text;
        int targetHeight = 0;
    };

    explicit GuidedTour(QWidget *owner);
    void start(QList<Step> steps);
    void stop();
    bool isActive() const;

  signals:
    void finished();
    void disabled();

  protected:
    void paintEvent(QPaintEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    void showStep();
    void moveForward();
    void finish();
    void updateLayout();
    void updateColors();
    QRectF targetRect() const;

    QPointer<QWidget> owner_;
    QPointer<QWidget> previousFocus_;
    QList<Step> steps_;
    int step_ = 0;
    bool separateWindow_;
    QWidget *panel_;
    QLabel *progress_;
    QLabel *title_;
    QLabel *description_;
    QPushButton *previous_;
    QPushButton *next_;
    QTimer *layoutTimer_;
    QRectF spotlight_;
};

} // namespace studio
