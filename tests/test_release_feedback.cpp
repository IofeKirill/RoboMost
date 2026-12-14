#include "ui/FeedbackDialog.h"
#include "app/Localization.h"
#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QStyleFactory>
#include <QDebug>
#include <cstdlib>

struct Capture final : QNetworkAccessManager {
    QByteArray sent;
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &, QIODevice *body) override {
        if (op == PostOperation && body) sent = body->readAll();
        return QNetworkAccessManager::createRequest(GetOperation, QNetworkRequest(QUrl("data:text/plain,ok")));
    }
};
namespace studio {
struct FeedbackDialogTest {
    static bool run(const QString &address, bool valid, bool dark) {
        QSettings().clear();
        Capture capture;
        FeedbackDialog dialog(QUrl("http://test.invalid"), "diagram", "SPIKE", nullptr);
        dialog.m_network = &capture;
        dialog.m_description->setPlainText("test report");
        dialog.m_email->setText(address);
        dialog.show();
        qApp->processEvents();
        bool labelOk = false;
        for (auto *label : dialog.findChildren<QLabel *>())
            if (label->buddy()==dialog.m_email) {
                labelOk = label->text() == Localization::text("Электронная почта для ответа (необязательно)") &&
                          label->sizeHint().width() <= label->width();
            }
        if (!labelOk || !dialog.m_email->isVisible() || !dialog.m_send->isVisible()) return false;
        if (address.isEmpty() && qEnvironmentVariableIsSet("RM_SCREENSHOTS"))
            dialog.grab().save(qEnvironmentVariable("RM_SCREENSHOTS") + "/" + Localization::language() +
                               (dark ? "-dark.png" : "-light.png"));
        dialog.m_send->click();
        if (!valid) return capture.sent.isEmpty() && dialog.m_email->hasFocus() && dialog.m_send->isEnabled();
        auto report = QJsonDocument::fromJson(capture.sent).object();
        return report["schema"] == 1 && report["controller"] == "SPIKE" &&
               report["actual"].toString() == (address.trimmed().isEmpty() ? QString("test report") :
                    QString("test report\n\nEmail: ") + address.trimmed());
    }
};
}
int main(int argc, char **argv) {
    QApplication app(argc,argv);
    app.setOrganizationName("RoboMostTests");
    app.setApplicationName("FeedbackUnit-" + QString::number(app.applicationPid()));
    QTemporaryDir tmp;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,tmp.path());
    const QString lang = argc > 1 ? argv[1] : "ru";
    QSettings().setValue("ui/language",lang);
    studio::Localization::install(app);
    if (studio::Localization::language()!=lang) return 2;
    for (bool dark : {false,true}) {
        if (dark) app.setStyleSheet("QWidget {background: #21262a; color: white;} QLineEdit,QPlainTextEdit {background:#151719;}");
        for (const auto &address : QStringList{"", "test@", "  teacher+class@example.com  "})
            if (!studio::FeedbackDialogTest::run(address,address!="test@",dark)) {
                qWarning()<<lang<<dark<<address;
                return 1;
            }
    }
    qInfo()<<lang<<"OK";
}
