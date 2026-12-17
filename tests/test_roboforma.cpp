#include "app/ProjectBundle.h"
#include "app/RoboFormaStore.h"
#include "app/InstalledComponents.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QSettings>
#include <QDebug>
using namespace studio;
namespace RF=RoboFormaStore;
#define VERIFY(condition) do { if(!(condition)){ qCritical()<<__LINE__<<#condition<<error;return 1;} } while(false)
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    app.setApplicationName("RoboMostFormaTest");
    QTemporaryDir tmp;
    QString error;
    VERIFY(tmp.isValid());
    qputenv("XDG_DATA_HOME",tmp.path().toUtf8());
    const QDir root(tmp.path());
    VERIFY(RF::isAssemblyAsset(RF::relative(QString(64, 'a'))));
    VERIFY(RF::isAssemblyAsset("assets/roboforma/robot-1.rforma"));
    VERIFY(!RF::isAssemblyAsset("assets/roboforma/user.rforma"));
    VERIFY(!RF::isAssemblyAsset("assets/roboforma/../robot-1.rforma"));
    using namespace InstalledComponents;
    VERIFY(RF::write(root.filePath("resources/roboforma/index.html"),"test"));
    VERIFY(RF::write(root.filePath("resources/roboforma/forma-host.js"),"test"));
    VERIFY(RF::write(root.filePath("resources/simulator3d/index.html"),"test"));
    for(int mask:{8,32768,32776,32760,65528,0}){
        QSettings cfg(ApplicationPaths::installMarker(root),QSettings::IniFormat);
        cfg.setValue("Components/Schema",2);
        cfg.setValue("Components/Selected",mask);
        cfg.sync();
        VERIFY(available(Component::RoboForma,root)==bool(mask&32768));
        VERIFY(available(Component::Simulation3D,root)==bool(mask&8));
    }
    VERIFY(RF::write(root.filePath("distribution-manifest.json"),"{}"));
    for (int mask : {8, 2048, 16, 32760}) {
        QSettings cfg(ApplicationPaths::installMarker(root), QSettings::IniFormat);
        cfg.setValue("Components/Selected",mask);
        cfg.remove("Components/FormaOption"); cfg.sync();
        VERIFY(available(Component::RoboForma,root)==bool(mask & 2056));
        cfg.setValue("Components/FormaOption",1); cfg.sync();
        VERIFY(!available(Component::RoboForma,root));
    }
    const auto source=QByteArray(R"({"format":"RoboForma","version":1,"items":[{"id":"one"}]})");
    const auto key=RF::hash(source);
    VERIFY(RF::remember(key,source));
    VERIFY(!RF::remember(key,"bad")&&!RF::validId("../"+key));
    const auto path=RF::relative(key);
    QJsonObject studio{{"formaId",key},{"glbRef","robot-asset-1"}};
    QJsonObject slot{{"options",QJsonObject{{"studio",studio}}},{"program",QJsonObject{{"assigned",true}}}};
    QJsonObject scene{{"options",QJsonObject{{"participants",QJsonArray{slot,slot}},{"participantBanks",QJsonObject{{"normal",QJsonArray{slot}}}}}}};
    QJsonObject manifest{{"scene3D",scene},{"format","ev3-studio-project"},{"version",2},{"files",QJsonArray{}},{"programs",QJsonArray{}}};
    QMap<QString,QString> copies;
    VERIFY(RF::attach(manifest,root,copies));
    VERIFY(copies.size()==1&&copies.contains(path)&&manifest["assets"].toArray().size()==1);
    VERIFY(RF::write(root.filePath(path),source));
    const auto file=root.filePath("test.robomost");
    VERIFY(ProjectBundle::save(file,manifest,root.absolutePath(),{path},&error));
    QJsonObject opened;
    const auto extracted=root.filePath("extracted");
    VERIFY(ProjectBundle::open(file,extracted,&opened,&error));
    VERIFY(QFile::remove(RF::revision(key)));
    VERIFY(RF::restore(opened,QDir(extracted)));
    VERIFY(RF::read(RF::revision(key))==source&&opened["scene3D"].toObject()==scene);
    VERIFY(QFile::remove(RF::revision(key)));
    VERIFY(RF::restore(manifest,QDir(root.filePath("no-sidecars"))));
    auto broken=opened;
    broken["roboFormaSources"]=QJsonObject{{key,"{}"}};
    VERIFY(!RF::restore(broken,QDir(extracted)));
    int checked=0;
    for(int n=1;n<argc;++n){
        const auto input=QString::fromLocal8Bit(argv[n]);
        if(input.endsWith(".robomost")){
            const auto draft=root.filePath("kit-example");
            QJsonObject example;
            VERIFY(ProjectBundle::open(input,draft,&example,&error));
            QSet<QString> keys;
            RF::collect(example["scene3D"],keys);
            VERIFY(keys.size()==1);
            VERIFY(RF::restore(example,QDir(draft)));
            const auto raw=RF::read(RF::revision(*keys.begin()));
            VERIFY(QJsonDocument::fromJson(raw).object()["items"].toArray().size()==31);
            continue;
        }
        ++checked;
        const auto model=QJsonDocument::fromJson(RF::read(QString::fromLocal8Bit(argv[n]))).object();
        VERIFY(RF::checkModel(model));
        auto changed=model;
        changed["glb"]=model["glb"].toString().left(99);
        VERIFY(!RF::checkModel(changed));
    }
    qInfo()<<"OK: components, editable source, portable bundle, duplicates, damaged data and"<<checked<<"real models";
}
