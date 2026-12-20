// Standalone RoboMost brick compiler, no UI or hardware access.
#include "EV3BasicCompiler.h"
#include "EV3VmCompiler.h"
#include "EV3PythonCompiler.h"
#include "ProgramDevices.h"
#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <cstdio>
int main(int argc,char **argv){
 QCoreApplication app(argc,argv);
 auto args=app.arguments();
 if(args.size()!=3)return 2;
 const auto lang=args[1];
 QFile fi("entry.txt");
 if(!fi.open(QIODevice::ReadOnly)||fi.size()>262144)return 3;
 auto source=QString::fromUtf8(fi.readAll());fi.close();
 QJsonObject robot{{"controller","EV3"},{"platform","ev3"},{"leftPort","B"},{"rightPort","C"}};
 auto devices=studio::ProgramDevices::readText(source,lang=="python");
 if(!devices.isEmpty())robot=studio::ProgramDevices::apply(robot,devices);
 QByteArray rbf;QString cpp,error;
 if(lang=="python"){
   auto r=EV3PythonCompiler::compile(source,robot,args[2]);
   if(r.program.isEmpty()&&r.nativeSource.isEmpty()&&!r.error.isEmpty()){
     auto native=EV3PythonCompiler::compile(source,robot,args[2],EV3PythonCompiler::Target::Simulation);
     if(!native.nativeSource.isEmpty())r=native;
   }
   rbf=r.program;cpp=EV3PythonCompiler::sourceForPath(r.nativeSource,"program.py");
   if(cpp.isEmpty()&&rbf.isEmpty())error=QString("%1: %2").arg(r.line).arg(r.error);
 }else if(lang=="basic"){
   auto r=studio::EV3BasicCompiler::prepareBrick("entry.txt",QDir::currentPath(),robot,true,&error);
   rbf=r.bytecode;
   if(!r.nativePath.isEmpty()){QFile f(r.nativePath);if(!f.open(QIODevice::ReadOnly))return 4;cpp=QString::fromUtf8(f.readAll());}
 }else if(lang=="cpp"){
   auto r=EV3VmCompiler::compile(source,robot);
   rbf=r.program;
   if(rbf.isEmpty())cpp=source;
 }else return 5;
 if(!error.isEmpty()||(cpp.isEmpty()&&rbf.isEmpty())){auto m=error.toUtf8();fwrite(m.constData(),1,m.size(),stderr);return 6;}
 QFile out(rbf.isEmpty()?"native.cpp":"program.rbf");
 auto bytes=rbf.isEmpty()?cpp.toUtf8():rbf;
 return out.open(QIODevice::WriteOnly)&&out.write(bytes)==bytes.size()?0:7;
}
