#include "app/BuildManager.h"
#include "app/VexIQ.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTextStream>
#include <QDir>
int main(int argc,char**argv){
 QCoreApplication app(argc,argv);
 app.setOrganizationName("RoboStudio");app.setApplicationName("RoboMost");
 studio::BuildManager build;
 QFile file(app.arguments()[1]);
 if(!file.open(QIODevice::ReadOnly))return 2;
 const auto code=studio::VexIQ::simulatorSource(QString::fromUtf8(file.readAll()));
 QElapsedTimer clock;
 QObject::connect(&build,&studio::BuildManager::output,[](const QString& s){QTextStream(stderr)<<s;});
 QObject::connect(&build,&studio::BuildManager::finished,[&](bool ok,const QString& exe,studio::BuildManager::Target){
 QTextStream(stdout)<<clock.elapsed()<<"\n"<<exe<<"\n";app.exit(ok?0:1);
 });
 QTimer::singleShot(0,[&]{clock.start();build.build(file.fileName(),QFileInfo(file).dir().absoluteFilePath("build"),studio::BuildManager::Desktop,code);});
 return app.exec();
}
