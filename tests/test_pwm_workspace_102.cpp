#include "arduino/CircuitWorkspace.h"
#include "arduino/ComponentCatalog.h"
#include <QApplication>
#include <QAction>
#include <QPlainTextEdit>
#include <QLabel>
#include <QTimer>
#include <QTabWidget>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <iostream>

using namespace studio::arduino;
int main(int argc,char **argv){
    QApplication app(argc,argv);
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    CircuitDocument d;
    auto add=[&](QString id,QString type,QPointF xy,QJsonObject p={}){
        CircuitComponent c;c.id=id;c.typeId=type;c.position=xy;c.parameters=ComponentCatalog::find(type)->defaults;
        for(auto it=p.begin();it!=p.end();++it)c.parameters.insert(it.key(),it.value());
        d.components.append(c);
    };
    auto wire=[&](QString a,QString pin,QString b,QString terminal,QColor color){
        CircuitWire w;w.id=CircuitDocument::newId();w.from={a,pin};w.to={b,terminal};w.color=color;d.wires.append(w);
    };
    add("uno","arduino-uno",{-270,-20});
    add("q","transistor-npn",{80,40});
    add("r","resistor",{-35,-80},{{"resistance",1000}});
    add("lamp","lamp",{160,-135},{{"nominalVoltage",5},{"power",.25}});
    if(argc>2)add("bb","breadboard-full",{-275,300});
    wire("uno","D9","r","a","#009970");wire("r","b","q","B","#009970");
    wire("q","E","uno","GND","#38435e");wire("q","C","lamp","n","#3d75d4");wire("lamp","p","uno","5V","#de4646");
    d.wires[0].route={{-230,-80}};
    d.wires[1].route={{25,-80},{25,115},{93,115}};
    d.wires[2].route={{103,205},{d.pinPosition({"uno","GND"}).x(),205}};
    const auto lp=d.pinPosition({"lamp","p"}),ln=d.pinPosition({"lamp","n"});
    d.wires[3].route={{83,96},{55,96},{55,10},{ln.x(),10}};
    d.wires[4].route={{lp.x(),26},{275,26},{275,228},{d.pinPosition({"uno","5V"}).x(),228}};
    d.sources["sketch.ino"]=R"sketch(// UNO • D9 • ШИМ через NPN-транзистор
void setBrightness(int level) {
    analogWrite(9, level);
    delay(250);
}

void setup() {
    pinMode(9, OUTPUT);
}

void loop() {
    setBrightness(32);
    setBrightness(96);
    setBrightness(160);
    setBrightness(224);
}
)sketch";
    CircuitWorkspace window;window.resize(1280,800);window.show();
    QString error;
    if(!window.setDocument(d,&error)){std::cerr<<error.toStdString();return 1;}
    if(argc>1&&!window.saveProject(QString::fromLocal8Bit(argv[1]),&error)){std::cerr<<error.toStdString();return 2;}
    auto *run=window.findChild<QAction*>("circuitSimulate");
    auto *stop=window.findChild<QAction*>("circuitStop");
    auto *clock=window.findChild<QLabel*>("circuitSimulationTime");
    auto *log=window.findChild<QPlainTextEdit*>("arduinoLog");
    window.findChild<QTabWidget*>("arduinoSectionTabs")->setCurrentIndex(1);
    QElapsedTimer elapsed;
    QObject::connect(&window,&CircuitWorkspace::simulationRequested,[&](const CircuitDocument&){elapsed.start();});
    bool started=false;QTimer poll;
    QObject::connect(&poll,&QTimer::timeout,[&]{
        if(!started&&run->isEnabled()){started=true;run->trigger();return;}
        if(!elapsed.isValid())return;
        double model=QRegularExpression("[0-9]+[.][0-9]+").match(clock->text()).captured().toDouble();
        if(model>=5.0||elapsed.elapsed()>18000){
            std::cout<<"UNO D9 PWM simulation "<<model<<" s, real "<<elapsed.elapsed()/1000.<<" s"<<std::endl;
            stop->trigger();app.exit(model>=5?0:1);
        }
    });
    poll.start(20);
    QTimer::singleShot(45000,&app,[&]{
        std::cerr<<log->toPlainText().right(500).toStdString()<<std::endl;app.exit(3);
    });
    return app.exec();
}
