#include "app/PythonRunner.h"
#include "app/VexIQ.h"
#include "sim/World.h"
#include "sim/PlanarSimulationTiming.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

using namespace studio;
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    bool vex = argc>1 && QString(argv[1])=="vex";
    bool poll = argc>2;
    World world;
    auto scene=World::defaultScene("empty");
    auto robot=vex ? VexIQ::baseBot("IQ2",0) : QJsonObject{{"platform","ev3"},{"id",0},{"controller","SPIKE"}};
    robot["id"]=0; robot["x"]=500; robot["y"]=500;
    scene["robots"]=QJsonArray{robot};
    QString error;
    if(!world.loadScene(scene,&error)) qFatal("%s",qPrintable(error));
    QString code=vex ? "from vex import *\nb=Brain()\nnow=b.timer.time\ndef nap():wait(1,MSEC)\n":
                             "import time\nnow=time.ticks_ms\ndef nap():time.sleep(.001)\n";
    code+="t=now()\n";
    code+=poll?"while now()-t<200: pass\n":"for i in range(1000):nap()\n";
    code+="print('clock',now()-t)\n";
    PythonRunner runner(&world);
    QTemporaryDir directory;
    QTimer tick; tick.setTimerType(Qt::PreciseTimer);
    QElapsedTimer wall,clock;
    double credit=-1.;
    auto advance=[&]{
        const auto elapsed=clock.nsecsElapsed(); clock.restart();
        using namespace PlanarSimulationTiming;
        double dt=synchronizedStep(runner,elapsed,1,credit,runner.synchronizedTiming());
        if(dt>0) world.step(dt);
    };
    QObject::connect(&tick,&QTimer::timeout,&app,advance);
    QObject::connect(&runner,&PythonRunner::scanReady,&app,advance,Qt::QueuedConnection);
    QString output;
    QObject::connect(&runner,&PythonRunner::output,&app,[&](int,const QString& v){output+=v;});
    QObject::connect(&runner,&PythonRunner::errorOccurred,&app,[](int,const QString& e){qWarning("%s",qPrintable(e));});
    QObject::connect(&runner,&PythonRunner::finished,&app,[&](int,bool ok){
        printf("%s %s wall=%.6f world=%.6f reported=%s\n",vex?"VEX":"SPIKE",poll?"poll":"wait",wall.nsecsElapsed()/1e9,world.simulationTime(),qPrintable(output.trimmed()));
        double ms=output.simplified().section(' ',-1).toDouble();
        app.exit(ok && ms>=(poll?199.999:999.999) && ms<=(poll?225:1010) ? 0 : 1);
    });
    if(!runner.start(0,directory.path()+"/timecase.py",code,&error)) qFatal("%s",qPrintable(error));
    clock.start();wall.start();tick.start(1);
    QTimer::singleShot(6000,&app,[&]{app.exit(2);});
    return app.exec();
}
