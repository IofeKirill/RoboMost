#include "app/PythonRunner.h"
#include "sim/World.h"
#include "sim/ZMRobotData.h"
#include "sim/PlanarSimulationTiming.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTimer>
#include <QFile>
#include <cstdio>

using namespace studio;
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    const int interval = argc > 1 ? std::max(1, atoi(argv[1])) : 1;
    const int rate = argc > 2 ? std::max(1, atoi(argv[2])) : 1;
    const int cycles = argc > 3 ? std::max(1, atoi(argv[3])) : 200;
    const int ms = argc > 4 ? std::max(1, atoi(argv[4])) : 1;
    const int busy = argc > 5 ? std::max(0, atoi(argv[5])) : 0;
    const auto model = argc > 6 ? QString::fromUtf8(argv[6]) : QStringLiteral("E6");
    const bool machine = argc > 7;
    const int left=model=="M6"?1:5,right=model=="M6"?2:6,sonar=model=="M6"?3:8;
    World world;
    auto scene = World::defaultScene("empty");
    auto robot = ZMRobotData::defaults(model,"e6-standard",0);
    robot["x"]=400.; robot["y"]=606.;
    robot["sensors"]=QJsonArray{QJsonObject{{"port",7},{"type","light"},{"x",75.},{"y",-17.}},
                               QJsonObject{{"port",5},{"type","light"},{"x",75.},{"y",17.}}};
    if (machine) robot["sensors"]=QJsonArray{
        QJsonObject{{"port",left},{"type","light"},{"x",75.},{"y",-17.}},
        QJsonObject{{"port",right},{"type","light"},{"x",75.},{"y",17.}},
        QJsonObject{{"port",sonar},{"type","sonar"},{"x",80.},{"y",0.}}};
    scene["robots"]=QJsonArray{robot};
    scene["items"]=QJsonArray{QJsonObject{{"type","line"},{"x",100},{"y",600},{"x2",1800},{"y2",600},
                                          {"strokeWidth",30},{"color","#141414"}}};
    QString error;
    if(!world.loadScene(scene,&error)) qFatal("%s",qPrintable(error));
    world.zmCommand(0,"set",{"cells",1,35},&error);
    if(!error.isEmpty()) qFatal("%s",qPrintable(error));
    world.zmCommand(0,"set",{"cells",2,3},&error);
    if(!error.isEmpty()) qFatal("%s",qPrintable(error));
    auto source = QString::fromUtf8(R"PY(import motor
import rcu
import sensor

k = 0
speed = 0
deviation = 0
control = 0

def _diagram_main():
    global k, speed, deviation, control
    k = (rcu.GetData(2) / 10)
    speed = rcu.GetData(1)
    rcu.SetSysTime()
    for i in range(%1):
        deviation = ((sensor.GetLightSensor(7) / 32) - (sensor.GetLightSensor(5) / 32))
        control = (deviation * k)
        motor.SetMotor(1, (speed + control))
        motor.SetMotor(3, (speed - control))
        rcu.SetWaitForTime(%2)
    assert rcu.GetSysTime() == %1 * %3, rcu.GetSysTime()

_diagram_main()
)PY").arg(cycles).arg(ms*.001, 0, 'f', 3).arg(ms);
    if(machine) {
        QFile file(QString::fromUtf8(argv[7]));
        if(!file.open(QFile::ReadOnly))qFatal("missing state machine");
        source=QString::fromUtf8(file.readAll());
        // M6 has fewer sensor ports. Leave scaled memory independent of speed.
        if(model=="M6") source.replace("LEFT_LIGHT = 5","LEFT_LIGHT = 1")
                               .replace("RIGHT_LIGHT = 6","RIGHT_LIGHT = 2")
                               .replace("SONAR = 8","SONAR = 3")
                               .replace("GetData(port)","GetData(port+4)");
        source.replace("while True:",QString("for _n in range(%1):").arg(cycles));
        source.replace("SetWaitForTime(0.001)",QString("SetWaitForTime(%1)").arg(ms*.001,0,'f',3));
        source+=QString("\nassert rcu.GetSysTime()==%1,rcu.GetSysTime()\n").arg(cycles*ms);
        for(int i=1;i<=8;++i) {
            const int v[]={0,40,4,1,130,40,40,15,5};
            world.zmCommand(0,"set",{"cells",i,v[i]},&error);
            if(!error.isEmpty())qFatal("%s",qPrintable(error));
        }
    }
    PythonRunner runner(&world);
    QTemporaryDir directory;
    QTimer tick; tick.setTimerType(Qt::PreciseTimer);
    QElapsedTimer wall,clock;
#ifdef LEGACY_TICK
    double carry=0.;
#else
    double carry=-1.;
#endif
    int steps=0;
    quint64 trace=0;
    QObject::connect(&world, &World::advanced, &app, [&]{
        for(auto port : {machine?left:7,machine?right:5}){
            const auto v=world.zmCommand(0,"read",{port,"light"},&error);
            trace=(trace*31)+quint64(v.toInt());
        }
    });
    auto advance=[&]{
        const auto elapsed=clock.nsecsElapsed(); clock.restart();
        using namespace PlanarSimulationTiming;
#ifdef LEGACY_TICK
        const double budget=std::min(advanceSeconds(elapsed,rate)+carry,maximumStepSeconds);
        double dt=runner.stepBeforeWait(budget,true);
        carry=std::min(budget-dt,.005);
#else
        double dt=synchronizedStep(runner,elapsed,rate,carry);
#endif
        for(int n=0;dt>0 && n<16;++n){
            if(!wall.isValid())wall.start();
            ++steps;
            world.step(dt);
#ifdef LEGACY_TICK
            break;
#else
            if (n==15 || carry<.000999) break;
            dt=synchronizedStep(runner,0,rate,carry);
#endif
        }
    };
    QObject::connect(&tick,&QTimer::timeout,&app,advance);
#ifndef LEGACY_TICK
    QObject::connect(&runner,&PythonRunner::scanReady,&app,advance,Qt::QueuedConnection);
#endif
    QObject::connect(&runner,&PythonRunner::errorOccurred,&app,[](int,const QString& e){qWarning("%s",qPrintable(e));});
    QObject::connect(&runner,&PythonRunner::finished,&app,[&](int,bool ok){
        const double sim=world.simulationTime(), real=wall.isValid()?wall.nsecsElapsed()/1e9:0;
        printf("%s %s ",qPrintable(model),machine?"fsm":"line");
        printf("period=%dms busy=%dms trace=%llx ",ms,busy,static_cast<unsigned long long>(trace));
        printf("timer=%dms rate=%dx cycles=%d steps=%d simulation=%.6fs elapsed=%.6fs ratio=%.3f ok=%d\n",
               interval,rate,cycles,steps,sim,real,real>0?sim/real:0,ok);
        app.exit(ok && std::abs(sim-cycles*ms*.001)<1e-8?0:1);
    });
    if(!runner.start(0,directory.path()+"/regulator.py",source,&error)) qFatal("%s",qPrintable(error));
    QTimer load;
    if (busy) {
        QObject::connect(&load,&QTimer::timeout,&app,[&]{
            QElapsedTimer start; start.start();
            while(start.elapsed()<busy) {}
        });
        load.start(16);
    }
    clock.start(); tick.start(interval);
    QTimer::singleShot(30000,&app,[&]{app.exit(2);});
    return app.exec();
}
