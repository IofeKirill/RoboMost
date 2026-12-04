#include "app/NXCCompiler.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <iostream>
namespace {
int checks=0,failures=0;
void check(bool v,const char*s){++checks;if(!v){++failures;std::cerr<<"FAIL "<<s<<'\n';}}
QString read(const QString&p){QFile f(p);f.open(QIODevice::ReadOnly);return QString::fromUtf8(f.readAll());}
void write(const QString&p,const QString&s){QFile f(p);f.open(QIODevice::WriteOnly);f.write(s.toUtf8());}
}
int main(int argc,char**argv){
 QCoreApplication app(argc,argv);QTemporaryDir dir;QJsonObject robot{{"controller","NXT"}};QString error;
 if(argc==4&&QString::fromUtf8(argv[1])=="--prepare") {const auto result=studio::NXCCompiler::prepareSource(QString::fromUtf8(argv[2]),QString::fromUtf8(argv[3]),robot,&error);if(result.isEmpty()){std::cerr<<error.toStdString()<<'\n';return 1;}std::cout<<result.toStdString()<<'\n';return 0;}
 auto prepare=[&](const QString&s){error.clear();return studio::NXCCompiler::prepareText(s,"student.nxc",dir.path(),robot,&error);};
 const auto cpp=prepare(studio::NXCCompiler::starter());check(!cpp.isEmpty(),qPrintable(error));const auto text=read(cpp);
 check(text.contains("void rm_nxc_task_main()"),"NXC task main has a separate runtime entry");
 check(!studio::NXCCompiler::starter().contains("OnFwd"),"New NXC projects contain an empty entry point instead of a ready movement program");
 const auto movement=prepare("task main(){OnFwd(OUT_BC,35);Wait(1500);Off(OUT_BC);}");
 check(!movement.isEmpty()&&read(movement).contains("::robomost::nxc::OnFwd(::robomost::nxc::OUT_BC"),"NXC output groups retain firmware enumerations");
 const auto loops=prepare("task worker(){while(true){Wait(1);}}\ntask main(){StartTask(worker);for(int i=0;i<3;i++){Wait(1);}StopTask(worker);}");
 check(!loops.isEmpty(),qPrintable(error));check(read(loops).contains("::robomost::nxc::Condition(true)"),"Polling loops have cooperative cancellation");
 check(!prepare("task main(){int a[]={1,2};repeat(ArrayLen(a)){Wait(1);}}").isEmpty(),qPrintable(error));
 check(read(cpp).contains("::robomost::nxc::ArrayLen(a)"),"repeat preserves qualified API calls inside its count");
 check(!prepare("task main(){int a[3];int b[ArrayLen(a)];}").isEmpty(),qPrintable(error));
 check(read(cpp).contains("b(::robomost::nxc::ArrayLen(a))"),"Array allocation preserves API expressions");
 check(!prepare("task worker(){} task main(){start worker;stop worker;}").isEmpty(),qPrintable(error));
 check(read(cpp).contains("StartTask( rm_nxc_task_worker)"),"NXC start statement is translated");
 check(!prepare("task main(){SetSensorTouch(S1);NumOut(0,LCD_LINE1,Sensor(S1));}").isEmpty(),qPrintable(error));
 check(read(cpp).contains("::robomost::nxc::S1"),"NXC zero-based S1 cannot resolve to EV3 one-based S1");
 check(!prepare("task main(){unsigned int a=65535;long b=2147483647;}").isEmpty(),qPrintable(error));
 check(read(cpp).contains("::robomost::nxc::uint_t a")&&read(cpp).contains("::robomost::nxc::long_t b"),"NXC 16/32-bit variable widths are preserved");
 write(dir.filePath("helpers.nxc"),"int answer(){return 42;} task helper(){Wait(1);}");
 const auto include=studio::NXCCompiler::prepareText("#include \"helpers.nxc\"\ntask main(){StartTask(helper);NumOut(0,0,answer());}",dir.filePath("included.nxc"),dir.path(),robot,&error);
 check(!include.isEmpty(),qPrintable(error));check(read(include).contains("void rm_nxc_task_helper();"),"Included NXC tasks are forward declared");
 robot["motorNames"]=QJsonObject{{"B","LEFT"},{"C","RIGHT"}};robot["sensors"]=QJsonArray{QJsonObject{{"port",4},{"name","DIST"}}};
 const auto alias=studio::NXCCompiler::synchronizeAliases("task main(){OnFwd(LEFT,20);}",robot);
 check(alias.error.isEmpty()&&alias.text.contains("#define LEFT OUT_B")&&alias.text.contains("#define DIST IN_4"),"Port aliases use real NXC defines");
 check(!studio::NXCCompiler::synchronizeAliases(alias.text,robot).changed,"Port alias synchronization is idempotent");
 check(!prepare("task main(){OnFwd(LEFT,20);}").isEmpty(),qPrintable(error));
 check(read(cpp).contains("#line 1 \"student.nxc\"\ntask")==false&&read(cpp).contains("#line 1 \"student.nxc\"\nvoid rm_nxc_task_main"),"Inserted aliases restore student source line numbers");
 check(!studio::NXCCompiler::synchronizeAliases("#define LEFT OUT_A\ntask main(){}",robot).error.isEmpty(),"Manual conflicting macro is diagnosed");
 check(!studio::NXCCompiler::synchronizeAliases("int LEFT=1;task main(){}",robot).error.isEmpty(),"Conflicting variable is diagnosed");
 check(!studio::NXCCompiler::synchronizeAliases("// <RoboMost:NXT ports>\nint x=1;\n// </RoboMost:NXT ports>\ntask main(){}",robot).error.isEmpty(),"Managed alias block never discards student code");
 check(prepare("int main(){return 0;}").isEmpty(),"C++ main is not silently accepted as NXC");
 check(prepare("task main(){asm {mov x,y}}").isEmpty()&&error.contains("asm"),"Unsupported NBC assembly is explicit");
 check(prepare("task main(){int a[3][4];}").isEmpty()&&error.contains("Многомерные"),"Multidimensional array limit is explicit");
 check(prepare("task main(){SetMotorPower(OUT_B,30);}").isEmpty()&&error.contains("SetMotorPower"),"Foreign EV3 API is rejected");
 check(prepare("#include <iostream>\ntask main(){}").isEmpty(),"Host C++ headers are rejected");
 check(prepare("task main(){string s=\"namespace :: SetMotorPower(\";TextOut(0,0,s);}").size()>0,"Keywords inside strings remain text");
 check(studio::NXCCompiler::prepareText("task main(){}","wrong.nxc",dir.path(),QJsonObject{{"controller","EV3"}},&error).isEmpty(),"NXC belongs only to NXT");
 check(prepare("task main(){\nSetMotorPower(OUT_B,20);\n}").isEmpty()&&error.contains("student.nxc:2:1:"),"Frontend diagnostics retain student lines when aliases are injected");
 check(prepare("task main(){int value=(int)1.2;}").isEmpty(),"C casts not in NXC are rejected explicitly");
 check(prepare("int again(){return again();}task main(){again();}").isEmpty()&&error.contains("Рекурсивные"),"Recursive functions do not acquire accidental C++ semantics");
 check(prepare("task other(){}task main(){other();}").isEmpty()&&error.contains("StartTask"),"NXC task cannot be called as an ordinary function");
 check(studio::NXCCompiler::brickArguments("x.nxc","x.rxe").join(" ").contains("x.rxe"),"Native target remains RXE");
 std::cout<<checks<<" NXC compiler checks, "<<failures<<" failures\n";return failures?1:0;
}
