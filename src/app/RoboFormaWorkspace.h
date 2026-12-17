#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QPointer>
#include <QSaveFile>
#include <memory>
class QLabel;
class QPushButton;
namespace studio {
class RoboFormaPage;
class RoboFormaWorkspace final : public QWidget {
    Q_OBJECT
public:
    explicit RoboFormaWorkspace(QWidget *parent=nullptr);
    void open(const QJsonObject &intent, const QString &path, const QString &project);
    bool confirmClose();
    bool save(bool separate=false);
    void applied(bool success, const QString &error);
signals:
    void leave();
    void apply(const QJsonObject &model);
private:
    RoboFormaPage *page=nullptr;
    QLabel *label=nullptr;
    QPushButton *use=nullptr;
    QWidget *bar=nullptr;
    QJsonObject context;
    QString current, projectDir;
    bool started=false, inCall=false, waiting=false, failed=false;
    bool confirmReplace();
    bool load(const QString &path,bool reset=false);
    bool pick(bool local);
    bool selectDocument();
    bool call(const QString &op,QJsonObject payload={}, QJsonObject *result=nullptr);
    bool remember(const QString &source);
    void submit();
    void eventFromPage(const QString &,const QJsonObject &);
    void problem(const QString &);
    std::unique_ptr<QSaveFile> download;
    int chunkIndex=0;
    qint64 remaining=0;
};
}
