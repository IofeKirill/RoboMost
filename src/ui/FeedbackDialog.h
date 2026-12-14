#pragma once

#include <QByteArray>
#include <QDialog>
#include <QList>
#include <QUrl>
#include <memory>

class QImage;
class QLabel;
class QListWidget;
class QLockFile;
class QNetworkAccessManager;
class QNetworkReply;
class QPlainTextEdit;
class QLineEdit;
class QPushButton;

namespace studio {

class FeedbackDialog final : public QDialog {
public:
    FeedbackDialog(const QUrl &endpoint, const QString &mode, const QString &controller, QWidget *parent);
    ~FeedbackDialog() override;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    friend struct FeedbackDialogTest;
    struct Screenshot { QByteArray bytes; QString mime; };
    void addFiles();
    void pasteScreenshot();
    void addScreenshot(const QByteArray &bytes, const QString &mime, const QImage &image);
    void updateAttachmentControls();
    bool reserveSend();
    void send();
    void finishReply(QNetworkReply *reply);

    QUrl m_endpoint;
    QString m_mode, m_controller;
    QList<Screenshot> m_screenshots;
    std::unique_ptr<QLockFile> m_sendLock;
    QNetworkAccessManager *m_network;
    QWidget *m_contents;
    QPlainTextEdit *m_description;
    QLineEdit *m_email;
    QLabel *m_status;
    QListWidget *m_attachments;
    QPushButton *m_attach, *m_paste, *m_remove, *m_send;
};

} // namespace studio
