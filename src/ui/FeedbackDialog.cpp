#include "FeedbackDialog.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QListWidget>
#include <QLockFile>
#include <QMetaEnum>
#include <QMimeData>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSslError>
#include <QSslSocket>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

namespace studio {
namespace {
constexpr int maxAttachments = 3;
constexpr int maxAttachmentBytes = 10 * 1024 * 1024;
constexpr int maxDescriptionLength = 4000;
constexpr int replyTimeoutMs = 45000;
constexpr qint64 sendIntervalMs = 5 * 60 * 1000;
const auto nextSendKey = QStringLiteral("feedback/nextSendUtcMs");

bool wasDefinitelyRejected(int status, QNetworkReply::NetworkError error, const QString &serverError) {
    if (status > 0) {
        return (status >= 400 && status < 500 && status != 429) ||
               (status >= 500 && serverError == QStringLiteral("mail_unavailable"));
    }
    return error == QNetworkReply::HostNotFoundError || error == QNetworkReply::ConnectionRefusedError ||
           error == QNetworkReply::SslHandshakeFailedError || error == QNetworkReply::ProxyNotFoundError ||
           error == QNetworkReply::ProxyConnectionRefusedError || error == QNetworkReply::ProxyAuthenticationRequiredError;
}

bool supportedImageSize(const QSize &size) {
    return size.isValid() && qint64(size.width()) * size.height() <= 24'000'000;
}

QString tlsDetails() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 1, 0)
    const auto active = QSslSocket::activeBackend();
    const auto available = QSslSocket::availableBackends().join(QStringLiteral(", "));
    const auto none = QStringLiteral("—");
    return QCoreApplication::translate("FeedbackDialog", "TLS · %1 · доступные модули %2 · Qt %3")
        .arg(active.isEmpty() ? none : active, available.isEmpty() ? none : available, QString::fromLatin1(qVersion()));
#else
    return QCoreApplication::translate("FeedbackDialog", "TLS · %1 · Qt %2")
        .arg(QSslSocket::sslLibraryVersionString(), QString::fromLatin1(qVersion()));
#endif
}
}

FeedbackDialog::FeedbackDialog(const QUrl &endpoint, const QString &mode, const QString &controller, QWidget *parent)
    : QDialog(parent), m_endpoint(endpoint), m_mode(mode), m_controller(controller),
      m_network(new QNetworkAccessManager(this)), m_contents(new QWidget(this)) {
    setWindowTitle(tr("Сообщить об ошибке или предложить улучшение"));
    setWindowFlag(Qt::WindowMinimizeButtonHint);
    setObjectName("feedbackDialog");
    resize(620, 536);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_contents);
    auto *contents = new QVBoxLayout(m_contents);
    contents->setContentsMargins(0, 0, 0, 0);
    m_description = new QPlainTextEdit(m_contents);
    m_description->setObjectName("feedbackDescription");
    m_description->setMinimumHeight(120);
    m_description->installEventFilter(this);
    auto *descriptionLabel = new QLabel(tr("Опишите ошибку или предложите улучшение"), m_contents);
    descriptionLabel->setBuddy(m_description);
    contents->addWidget(descriptionLabel);
    contents->addWidget(m_description, 1);

    m_email = new QLineEdit(m_contents);
    m_email->setObjectName("feedbackReplyEmail");
    m_email->setPlaceholderText(QStringLiteral("name@example.com"));
    m_email->setInputMethodHints(Qt::ImhEmailCharactersOnly | Qt::ImhNoPredictiveText);
    m_email->setClearButtonEnabled(true);
    auto *emailLabel = new QLabel(tr("Электронная почта для ответа (необязательно)"), m_contents);
    emailLabel->setBuddy(m_email);
    contents->addWidget(emailLabel);
    contents->addWidget(m_email);
    m_attachments = new QListWidget(m_contents);
    m_attachments->setObjectName("feedbackScreenshots");
    m_attachments->setIconSize(QSize(108, 70));
    m_attachments->setMaximumHeight(160);
    m_attachments->installEventFilter(this);
    contents->addWidget(m_attachments);
    auto *actions = new QHBoxLayout;
    contents->addLayout(actions);
    m_attach = new QPushButton(tr("Прикрепить скриншоты…"), m_contents);
    m_paste = new QPushButton(tr("Вставить из буфера"), m_contents);
    m_remove = new QPushButton(tr("Убрать"), m_contents);
    for (auto *button : {m_attach, m_paste, m_remove}) {
        button->installEventFilter(this);
        actions->addWidget(button);
    }
    actions->addStretch();
    contents->addWidget(new QLabel(tr("PNG или JPEG · до 3 файлов · всего до 10 МБ"), m_contents));
    connect(m_attach, &QPushButton::clicked, this, &FeedbackDialog::addFiles);
    connect(m_paste, &QPushButton::clicked, this, &FeedbackDialog::pasteScreenshot);
    connect(m_remove, &QPushButton::clicked, this, [this] {
        const int row = m_attachments->currentRow();
        if (row < 0) return;
        m_screenshots.removeAt(row);
        delete m_attachments->takeItem(row);
        m_status->clear();
        updateAttachmentControls();
    });
    connect(m_attachments, &QListWidget::currentRowChanged, this, [this] { updateAttachmentControls(); });

    m_status = new QLabel(this);
    m_status->setObjectName("feedbackStatus");
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    layout->addWidget(m_status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Закрыть"));
    auto *minimize = buttons->addButton(tr("Свернуть"), QDialogButtonBox::ActionRole);
    minimize->setObjectName("minimizeFeedback");
    minimize->setToolTip(tr("Вернуться к работе и сделать скриншоты. Черновик можно открыть через меню «Справка»."));
    connect(minimize, &QPushButton::clicked, this, &QDialog::hide);
    m_send = buttons->addButton(tr("Отправить"), QDialogButtonBox::ActionRole);
    m_send->setObjectName("sendFeedback");
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_send, &QPushButton::clicked, this, &FeedbackDialog::send);
    layout->addWidget(buttons);
    updateAttachmentControls();
    m_description->setFocus();
}

FeedbackDialog::~FeedbackDialog() = default;

bool FeedbackDialog::eventFilter(QObject *object, QEvent *event) {
    if ((event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) &&
        static_cast<QKeyEvent *>(event)->matches(QKeySequence::Paste) &&
        QGuiApplication::clipboard()->mimeData() && QGuiApplication::clipboard()->mimeData()->hasImage()) {
        if (event->type() == QEvent::KeyPress) pasteScreenshot();
        event->accept();
        return true;
    }
    return QDialog::eventFilter(object, event);
}

void FeedbackDialog::updateAttachmentControls() {
    m_attachments->setVisible(!m_screenshots.isEmpty());
    m_remove->setVisible(!m_screenshots.isEmpty());
    const bool hasRoom = m_screenshots.size() < maxAttachments;
    m_attach->setEnabled(hasRoom);
    m_paste->setEnabled(hasRoom);
    m_remove->setEnabled(m_attachments->currentRow() >= 0);
    for (int i = 0; i < m_attachments->count(); ++i)
        m_attachments->item(i)->setText(tr("Скриншот %1").arg(i + 1));
}

void FeedbackDialog::addFiles() {
    const auto paths = QFileDialog::getOpenFileNames(this, tr("Прикрепить скриншоты"), {}, tr("Изображения (*.png *.jpg *.jpeg)"));
    for (const auto &path : paths) {
        if (m_screenshots.size() >= maxAttachments) {
            m_status->setText(tr("К одной заявке можно приложить до трёх скриншотов."));
            break;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > maxAttachmentBytes) {
            m_status->setText(tr("Не удалось прочитать скриншот. Размер файла должен быть не больше 10 МБ."));
            continue;
        }
        QImageReader reader(&file);
        const auto format = reader.format();
        if ((format != "png" && format != "jpeg") || !supportedImageSize(reader.size())) {
            m_status->setText(tr("Выбери читаемый PNG или JPEG размером до 24 мегапикселей."));
            continue;
        }
        const auto image = reader.read();
        if (image.isNull() || !file.seek(0)) {
            m_status->setText(tr("Не удалось открыть изображение."));
            continue;
        }
        addScreenshot(file.read(maxAttachmentBytes + 1), format == "png" ? "image/png" : "image/jpeg", image);
    }
}

void FeedbackDialog::pasteScreenshot() {
    if (!m_contents->isEnabled()) return;
    const auto image = QGuiApplication::clipboard()->image();
    if (image.isNull() || !supportedImageSize(image.size())) {
        m_status->setText(tr("Скопируй скриншот размером до 24 мегапикселей, затем вставь его сюда."));
        return;
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        m_status->setText(tr("Не удалось подготовить скриншот."));
        return;
    }
    addScreenshot(bytes, "image/png", image);
}

void FeedbackDialog::addScreenshot(const QByteArray &bytes, const QString &mime, const QImage &image) {
    if (m_screenshots.size() >= maxAttachments) {
        m_status->setText(tr("К одной заявке можно приложить до трёх скриншотов."));
        return;
    }
    qint64 total = bytes.size();
    for (const auto &attachment : m_screenshots) total += attachment.bytes.size();
    if (bytes.isEmpty() || total > maxAttachmentBytes) {
        m_status->setText(tr("Общий размер скриншотов должен быть не больше 10 МБ."));
        return;
    }
    m_screenshots.append({bytes, mime});
    auto *item = new QListWidgetItem(QIcon(QPixmap::fromImage(image.scaled(m_attachments->iconSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation))), {}, m_attachments);
    m_attachments->setCurrentItem(item);
    m_status->clear();
    updateAttachmentControls();
}

bool FeedbackDialog::reserveSend() {
    const auto unavailable = tr("Не удалось проверить время последней отправки. Попробуйте ещё раз.");
    const auto directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        m_status->setText(unavailable);
        return false;
    }
    auto lock = std::make_unique<QLockFile>(QDir(directory).filePath(QStringLiteral("feedback-send.lock")));
    lock->setStaleLockTime(0);
    if (!lock->tryLock()) {
        m_status->setText(lock->error() == QLockFile::LockFailedError
            ? tr("Другое сообщение уже отправляется. Дождитесь ответа сайта.")
            : unavailable);
        return false;
    }

    QSettings settings;
    settings.sync();
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto nextSend = settings.value(nextSendKey).toLongLong();
    if (nextSend > now) {
        const auto seconds = (nextSend - now + 999) / 1000;
        m_status->setText(tr("Следующее сообщение можно отправить через %1:%2.")
            .arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0')));
        return false;
    }

    // Reserve the interval before the request so closing the dialog cannot duplicate an accepted report.
    settings.setValue(nextSendKey, now + sendIntervalMs);
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        m_status->setText(unavailable);
        return false;
    }
    m_sendLock = std::move(lock);
    return true;
}

void FeedbackDialog::send() {
    if (!m_send->isEnabled()) return;
    auto description = m_description->toPlainText().trimmed();
    if (description.isEmpty()) {
        m_status->setText(tr("Добавьте описание перед отправкой."));
        return;
    }
    const auto email = m_email->text().trimmed();
    if (!email.isEmpty()) {
        static const QRegularExpression address(QStringLiteral(R"email(^[^\s@<>(),;:\x00-\x1f]+@[^.\s@<>(),;:\x00-\x1f]+(?:\.[^.\s@<>(),;:\x00-\x1f]+)+$)email"));
        if (email.size() > 254 || !address.match(email).hasMatch() || email.startsWith('.') ||
            email.contains("..") || email.contains(".@")) {
            m_status->setText(tr("Проверьте адрес электронной почты или оставьте поле пустым."));
            m_email->setFocus();
            return;
        }
        // Keep the current server's schema. The address travels in the report
        // body only, and is never persisted as a setting or put in a mail header.
        const auto contact = QStringLiteral("\n\nEmail: ") + email;
        if (description.size() + contact.size() > maxDescriptionLength) {
            m_status->setText(tr("Сократите описание на %1 симв., чтобы добавить адрес.").arg(
                description.size() + contact.size() - maxDescriptionLength));
            m_description->setFocus();
            return;
        }
        description += contact;
    }
    if (description.size() > maxDescriptionLength) {
        m_status->setText(tr("В описании должно быть не больше 4000 символов."));
        return;
    }
    if (m_endpoint.scheme() == "https" && !QSslSocket::supportsSsl()) {
        m_status->setText(tr("Не удалось загрузить модуль защищённого соединения.\n%1").arg(tlsDetails()));
        return;
    }
    QJsonArray screenshots;
    for (const auto &attachment : m_screenshots)
        screenshots.append(QJsonObject{{"mime", attachment.mime}, {"data", QString::fromLatin1(attachment.bytes.toBase64())}});
    // Schema 1 requires the two previous fields even for a report with one description.
    const auto notSpecified = QStringLiteral("Не указано");
    const QJsonObject report{{"schema", 1}, {"version", QCoreApplication::applicationVersion()},
                             {"mode", m_mode}, {"controller", m_controller},
                             {"steps", notSpecified}, {"actual", description}, {"expected", notSpecified},
                             {"screenshots", screenshots}};
    QNetworkRequest request(m_endpoint);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json; charset=utf-8");
    request.setRawHeader("Accept", "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    if (m_endpoint.scheme() == "https") {
        // Schannel uses this name for SNI as well as for checking the certificate.
        const auto host = QUrl::toAce(m_endpoint.host());
        if (!host.isEmpty()) request.setPeerVerifyName(QString::fromLatin1(host));
    }
    if (!reserveSend()) return;
    m_send->setEnabled(false);
    m_contents->setEnabled(false);
    m_status->setText(tr("Отправляю сообщение…"));
    auto *reply = m_network->post(request, QJsonDocument(report).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::sslErrors, this, [reply](const QList<QSslError> &errors) {
        QStringList details;
        for (const auto &error : errors)
            details << QStringLiteral("%1 (%2)").arg(error.errorString()).arg(int(error.error()));
        details.removeDuplicates();
        reply->setProperty("feedbackTlsErrors", details);
    });
    QTimer::singleShot(replyTimeoutMs, reply, [reply] {
        if (!reply->isRunning()) return;
        reply->setProperty("feedbackTimedOut", true);
        reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        finishReply(reply);
        reply->deleteLater();
    });
}

void FeedbackDialog::finishReply(QNetworkReply *reply) {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto bytes = reply->isReadable() ? reply->read(4096) : QByteArray();
    const auto response = QJsonDocument::fromJson(bytes).object();
    const auto serverError = response.value("error").toString().simplified().left(120);
    const auto networkError = reply->error();
    const bool sent = networkError == QNetworkReply::NoError && status == 200 && response.value("ok").toBool();
    if (sent) {
        QSettings settings;
        settings.setValue(nextSendKey, QDateTime::currentMSecsSinceEpoch() + sendIntervalMs);
        settings.sync();
    }
    if (wasDefinitelyRejected(status, networkError, serverError)) {
        QSettings settings;
        settings.remove(nextSendKey);
        settings.sync();
    }
    m_sendLock.reset();
    if (sent) {
        m_email->clear();
        accept();
        return;
    }

    m_send->setEnabled(true);
    m_contents->setEnabled(true);
    const auto certificateErrors = reply->property("feedbackTlsErrors").toStringList();
    const bool tlsError = !certificateErrors.isEmpty() || networkError == QNetworkReply::SslHandshakeFailedError;
    QString summary;
    if (status >= 300) {
        switch (status) {
        case 404: case 405:
            summary = tr("Сайт не принял запрос на отправку отчёта по этому адресу.");
            break;
        case 407:
            summary = tr("Прокси-сервер запросил авторизацию.");
            break;
        case 413:
            summary = tr("Отчёт слишком большой. Уберите один из скриншотов и повторите отправку.");
            break;
        case 415:
            summary = tr("Сайт отклонил формат запроса или скриншота.");
            break;
        case 429:
            summary = tr("Слишком много сообщений. Повторите отправку позже.");
            break;
        default:
            if (serverError == "mail_unavailable") summary = tr("Сайт получил отчёт, но не смог передать его в почту.");
            else if (status >= 500) summary = tr("Сайт не смог обработать отчёт.");
            else if (status < 400) summary = tr("Сайт перенаправил запрос на другой адрес.");
            else summary = tr("Сайт отклонил отчёт.");
        }
    } else if (tlsError) {
        summary = certificateErrors.isEmpty() ? tr("Не удалось установить защищённое соединение с сайтом.")
                                              : tr("Не удалось проверить сертификат сайта.");
    } else if (reply->property("feedbackTimedOut").toBool() || networkError == QNetworkReply::TimeoutError) {
        summary = tr("Истекло время ожидания ответа от сайта.");
    } else if (networkError == QNetworkReply::HostNotFoundError) {
        summary = tr("Не удалось найти адрес сайта.");
    } else if (networkError >= QNetworkReply::ProxyConnectionRefusedError && networkError <= QNetworkReply::UnknownProxyError) {
        summary = tr("Прокси-сервер не смог соединиться с сайтом.");
    } else if (networkError != QNetworkReply::NoError) {
        summary = tr("Соединение с сайтом прервалось.");
    } else {
        summary = tr("Сайт не подтвердил отправку отчёта.");
    }

    QStringList details{summary};
    if (status > 0) {
        auto http = QStringLiteral("HTTP %1").arg(status);
        if (!serverError.isEmpty()) http += QStringLiteral(" · error: %1").arg(serverError);
        details << http;
    }
    if (networkError != QNetworkReply::NoError) {
        const auto name = QMetaEnum::fromType<QNetworkReply::NetworkError>().valueToKey(networkError);
        details << QStringLiteral("Qt %1 (%2) · %3").arg(QString::fromLatin1(name)).arg(int(networkError))
                       .arg(reply->errorString().simplified().left(280));
    }
    if (tlsError || (status == 0 && m_endpoint.scheme() == "https")) details << tlsDetails() << certificateErrors;
    m_status->setText(details.join('\n'));
}

} // namespace studio
