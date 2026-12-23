#pragma once
#include "Localization.h"
#include "../ui/Theme.h"
#include <QJsonObject>
#include <QDialog>
#include <QComboBox>
#include <QSignalBlocker>
#include <QDesktopServices>
#include <QNetworkRequest>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkProxy>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <functional>
namespace studio {
// A network failure must never block the project window.
class LocalAccount final: public QObject {
    QNetworkAccessManager net;
    QTimer tick;
    std::function<void()> paint;
    QPointer<QLabel> message, identity, signup;
    QPointer<QPushButton> login, signOut, offline, home, appearance;
    QPointer<QLineEdit> email, password;
    QPointer<QWidget> prefs;
    QPointer<QComboBox> theme, language;
    QPointer<QDialog> dialog;
    QString user, session;
    QJsonObject seen, pending;
    QPointer<QNetworkReply> watcher;
    int revision=0, seconds=0;
    bool refreshNeeded=false;
    void watch(){
        if(session.isEmpty() || watcher || revision<1 || busy)return;
        QNetworkRequest req(QUrl(QStringLiteral("https://iofe-school.ru/robomost/web/account/watch")));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
        req.setRawHeader("X-RM-Client","native");
        req.setRawHeader("Authorization",QByteArray("Bearer ")+session.toLatin1());
        auto *reply=net.post(req,QJsonDocument(QJsonObject{{"owner",user},{"revision",revision}}).toJson(QJsonDocument::Compact));
        watcher=reply;
        QTimer::singleShot(65000,reply,[reply]{if(!reply->isFinished())reply->abort();});
        connect(reply,&QNetworkReply::finished,this,[this,reply]{
            reply->deleteLater();
            if(watcher!=reply)return;
            watcher=nullptr;
            const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if(code==401){clear();display();status("Нужно войти повторно.");return;}
            const int remote=QJsonDocument::fromJson(reply->readAll()).object().value("revision").toInt();
            if(code!=200 || remote<1){seconds=0;return;}
            if(remote>revision){
                if(busy)refreshNeeded=true;
                else request("sync");
            }else watch();
        });
    }
    bool busy=false;
    const QString prefix="RoboMost/passwordAccount/";
    QJsonObject settings() const {
        const auto mode=Theme::mode();
        return {{"theme",mode==Theme::Mode::Light?"light":mode==Theme::Mode::Dark?"dark":"system"},
                {"language",QSettings().value("ui/language",Localization::language()).toString()}};
    }
    void persist() {
        QSettings cfg;
        cfg.setValue(prefix+"email",user);
        cfg.setValue(prefix+"session",session);
        cfg.setValue(prefix+"pending",QJsonDocument(pending).toJson(QJsonDocument::Compact));
        cfg.setValue(prefix+"last",QJsonDocument(seen).toJson(QJsonDocument::Compact));
    }
    void status(const QString &text) { if(message)message->setText(Localization::text(text)); }
    void display(){
        const bool active=!session.isEmpty();
        const auto title=Localization::text(active?"Личный кабинет":"Вход");
        if(home)home->setText(title);
        if(appearance)appearance->setVisible(!active);
        if(!dialog || !identity || !prefs)return;
        dialog->setWindowTitle(title);
        identity->setText(user);
        identity->setVisible(active);
        email->setVisible(!active);email->setReadOnly(busy);
        password->setVisible(!active);password->setReadOnly(busy);
        signup->setVisible(!active);
        login->setVisible(!active);login->setEnabled(!busy);
        login->setText(Localization::text(busy?"Подождите…":"Войти"));
        signOut->setVisible(active);signOut->setEnabled(!busy);
        prefs->setVisible(active);
        const QSignalBlocker lockTheme(theme.data()),lockLanguage(language.data());
        theme->setCurrentIndex(theme->findData(settings().value("theme").toString()));
        language->setCurrentIndex(language->findData(settings().value("language").toString()));
    }
    void detect(){
        const auto now=settings();
        if(now==seen)return;
        if(!session.isEmpty())for(auto k:now.keys())if(now.value(k)!=seen.value(k))pending.insert(k,now.value(k));
        seen=now;
        if(!session.isEmpty())persist();
    }
    void clear(){
        revision=0;refreshNeeded=false;
        if(watcher){auto *old=watcher.data();watcher=nullptr;old->abort();}
        user.clear();session.clear();pending={};seen=settings();
        QSettings().remove(prefix.left(prefix.size()-1));
        if(password){password->clear();email->clear();}
    }
    void request(const QString &method,QJsonObject data={}){
        if(busy)return;
        detect();
        if(method=="sync"&&session.isEmpty())return;
        if(method=="sync")data.insert("settings",pending);
        if(method=="sync")data.insert("owner",user);
        const auto sent=pending;
        busy=true;seconds=0;refreshNeeded=false;
        QNetworkRequest req(QUrl(QStringLiteral("https://iofe-school.ru/robomost/web/account/")+method));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
        req.setRawHeader("X-RM-Client","native");
        if(!session.isEmpty())req.setRawHeader("Authorization",QByteArray("Bearer ")+session.toLatin1());
        if(method=="logout")clear();
        display();
        auto *reply=net.post(req,QJsonDocument(data).toJson(QJsonDocument::Compact));
        QTimer::singleShot(6500,reply,[reply]{if(!reply->isFinished())reply->abort();});
        connect(reply,&QNetworkReply::finished,this,[this,reply,sent,method]{
            reply->deleteLater();
            busy=false;
            const auto code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto data=QJsonDocument::fromJson(reply->readAll()).object();
            if(offline)offline->hide();
            if(method=="logout"){status("Выполнен выход на этом устройстве.");}
            else if(code==401 && method=="sync"){clear();status("Нужно войти повторно.");}
            else if(code!=200 || data.value("email").toString().isEmpty()){
                const auto e=data.value("error").toString();
                if(e=="credentials")status("Проверьте почту и пароль. Если аккаунта нет, зарегистрируйтесь.");
                else if(e=="email")status("Проверь адрес почты.");
                else if(e=="limit")status("Слишком много попыток. Попробуйте позже.");
                else{status("Сервер недоступен. Проверьте подключение.");if(offline)offline->show();}
            }else{
                revision=data.value("revision").toInt();
                detect();
                if(method=="login"){
                    session=data.value("token").toString();user=data.value("email").toString();
                    if(password)password->clear();
                }
                for(auto k:sent.keys())if(pending.value(k)==sent.value(k))pending.remove(k);
                auto theme=data.value("theme").toString(),language=data.value("language").toString();
                const bool changed=!pending.contains("theme")&&theme!=seen.value("theme").toString();
                if(changed)Theme::setMode(theme=="light"?Theme::Mode::Light:theme=="dark"?Theme::Mode::Dark:Theme::Mode::System);
                if(!pending.contains("language")&&QStringList{"ru","en","kk","be","zh-Hans"}.contains(language))
                    QSettings().setValue("ui/language",language);
                seen=settings();persist();
                status(seen.value("language").toString()==Localization::language()?"Настройки синхронизированы.":"Язык изменится при следующем запуске RoboMost.");
                if(method=="login" && dialog && !session.isEmpty())dialog->accept();
                if(changed)paint();
                if(refreshNeeded || !pending.isEmpty())request("sync");
                else watch();
            }
            display();
        });
    }
public:
    LocalAccount(QObject *parent,std::function<void()> apply):QObject(parent),paint(std::move(apply)){
        net.setStrictTransportSecurityEnabled(true);
        QSettings cfg;
        user=cfg.value(prefix+"email").toString();session=cfg.value(prefix+"session").toString();
        pending=QJsonDocument::fromJson(cfg.value(prefix+"pending").toByteArray()).object();
        seen=QJsonDocument::fromJson(cfg.value(prefix+"last").toByteArray()).object();
        if(seen.isEmpty())seen=settings();
        connect(&tick,&QTimer::timeout,this,[this]{
            const auto old=seen;detect();
            if(!session.isEmpty()&&(old!=seen || ((!watcher || !pending.isEmpty()) && ++seconds>=20)))request("sync");
        });
        seconds=20;tick.start(1000);
    }
    void attach(QPushButton *button,QPushButton *style){
        home=button;appearance=style;display();
    }
    void open(QWidget *parent){
        if(dialog){dialog->raise();return;}
        QDialog dlg(parent);dialog=&dlg;dlg.setMinimumWidth(365);
        auto *layout=new QVBoxLayout(&dlg);layout->setSpacing(12);
        identity=new QLabel;identity->setTextFormat(Qt::PlainText);
        identity->setWordWrap(true);layout->addWidget(identity);
        email=new QLineEdit;email->setMaxLength(254);
        email->setPlaceholderText(Localization::text("Электронная почта"));layout->addWidget(email);
        password=new QLineEdit;password->setEchoMode(QLineEdit::Password);password->setMaxLength(256);
        password->setPlaceholderText(Localization::text("Пароль"));layout->addWidget(password);
        login=new QPushButton;login->setDefault(true);layout->addWidget(login);
        signup=new QLabel(Localization::text("Нет аккаунта?").toHtmlEscaped()+
            QStringLiteral(" <a href='https://iofe-school.ru/robomost/web/#register'>")+
            Localization::text("Зарегистрироваться").toHtmlEscaped()+"</a>");
        signup->setOpenExternalLinks(true);layout->addWidget(signup);
        prefs=new QWidget;auto *form=new QFormLayout(prefs);form->setContentsMargins(0,0,0,0);
        theme=new QComboBox;
        theme->addItem(Localization::text("Системная"),"system");
        theme->addItem(Localization::text("Тёмная"),"dark");
        theme->addItem(Localization::text("Светлая"),"light");
        language=new QComboBox;
        for(const auto &item:Localization::availableLanguages())language->addItem(item.second,item.first);
        form->addRow(Localization::text("Тема"),theme.data());
        form->addRow(Localization::text("Язык интерфейса"),language.data());
        auto *accent=new QComboBox;
        accent->addItems({Localization::text("Лаймовый"),Localization::text("Синий")});
        accent->setCurrentIndex(Theme::accentPreference()==Theme::Accent::Blue?1:0);
        form->addRow(Localization::text("Цвет оформления")+" ("+Localization::text("локально")+")",accent);
        layout->addWidget(prefs);
        auto *note=new QLabel(Localization::text("Тема и язык синхронизируются между устройствами. Проекты остаются на устройстве."));
        note->setWordWrap(true);form->addRow(note);
        message=new QLabel;message->setWordWrap(true);layout->addWidget(message);
        offline=new QPushButton(Localization::text("Работать офлайн"));offline->hide();layout->addWidget(offline);
        signOut=new QPushButton(Localization::text("Выйти"));signOut->setAutoDefault(false);layout->addWidget(signOut);
        connect(offline.data(),&QPushButton::clicked,&dlg,&QDialog::reject);
        connect(login.data(),&QPushButton::clicked,&dlg,[this]{
            if(email->text().trimmed().isEmpty()||password->text().isEmpty()){
                status("Укажите почту и пароль.");return;
            }
            request("login",{{"email",email->text().trimmed()},{"password",password->text()}});
        });
        connect(signOut.data(),&QPushButton::clicked,&dlg,[this,&dlg]{request("logout");dlg.accept();});
        connect(theme.data(),qOverload<int>(&QComboBox::activated),&dlg,[this](int){
            const auto v=theme->currentData().toString();
            Theme::setMode(v=="light"?Theme::Mode::Light:v=="dark"?Theme::Mode::Dark:Theme::Mode::System);
            paint();detect();request("sync");
        });
        connect(accent,qOverload<int>(&QComboBox::activated),&dlg,[this](int i){
            Theme::setAccent(i?Theme::Accent::Blue:Theme::Accent::Green);paint();
        });
        connect(language.data(),qOverload<int>(&QComboBox::activated),&dlg,[this](int){
            QSettings().setValue("ui/language",language->currentData().toString());
            detect();request("sync");
        });
        display();request("sync");dlg.exec();dialog=nullptr;
    }
};
}
