#pragma once

#include <QJsonObject>
#include <QUrl>
#include <QWidget>
#include <memory>

namespace studio {

class BlocksMessageBridge : public QObject {
    Q_OBJECT
public:
    explicit BlocksMessageBridge(QObject *parent = nullptr, int messageLimit = 10 * 1024 * 1024);
    Q_INVOKABLE void postMessage(const QString &json);
signals:
    void messageReceived(const QJsonObject &message);
private:
    int m_messageLimit;
};

// An embedded browser transport. The editor itself remains an offline local
// document; neither backend launches a standalone browser or accepts web URLs.
class BlocksWebView : public QWidget {
    Q_OBJECT
public:
    explicit BlocksWebView(QWidget *parent = nullptr, int messageLimit = 10 * 1024 * 1024);
    ~BlocksWebView() override;

    void load(const QUrl &localDocument);
    void send(const QJsonObject &message);
    bool isAvailable() const;

signals:
    void messageReceived(const QJsonObject &message);
    void documentLoaded();
    void failed(const QString &message);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void moveEvent(QMoveEvent *event) override;

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace studio
