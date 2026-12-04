#include "ui/SensorProperties.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QJsonArray>
#include <QDebug>
namespace { int checks=0; void check(bool value,const char *message) { ++checks; if(!value) qFatal("%s",message); } }
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    QJsonObject out;QString error;
    {
        studio::SensorPropertiesEditor editor(QJsonObject{{"platform","zmrobo"},{"type","line"},{"port",8},{"heightModules",3}});
        check(editor.findChild<QLabel *>("sensorHeightMillimetres")->text()=="30 мм","ZMROBO optical height uses its own ten-millimetre module");
        check(editor.findChildren<QComboBox *>().size()>=7,"The line module exposes every physical element");
        for(int n=1;n<=7;++n) editor.findChild<QComboBox *>(QString("lineColor%1").arg(n))->setCurrentIndex(n);
        editor.findChild<QDoubleSpinBox *>("lineThreshold")->setValue(37);
        check(editor.configuration(&out,&error),"The configured line module is valid");
        check(out["type"]=="line" && out["port"]==8 && out["platform"]=="zmrobo","Saving preserves the sensor platform, kind and high-numbered port");
        const auto settings=out["settings"].toObject();
        check(settings["lineColors"].toArray()==QJsonArray({1,2,3,4,5,6,7}) && settings["lineThreshold"]==37,"Per-element colours and calibration survive configuration");
        studio::SensorPropertiesEditor restored(out);
        check(restored.findChild<QComboBox *>("lineColor7")->currentIndex()==7 && restored.findChild<QDoubleSpinBox *>("lineThreshold")->value()==37,"The original line controls restore saved values");
    }
    {
        studio::SensorPropertiesEditor editor(QJsonObject{{"platform","zmrobo"},{"type","eye"},{"port",7}});
        auto *mode=editor.findChild<QComboBox *>("eyeMode");
        check(mode && mode->count()==10,"The smart eye exposes all ten original display modes");
        mode->setCurrentIndex(9);
        editor.findChild<QPushButton *>("eyeColor8")->setProperty("rgb",0x123456);
        editor.findChild<QPushButton *>("eyeEffectColor")->setProperty("rgb",0xabcdef);
        check(editor.configuration(&out,&error),"The smart-eye configuration is valid");
        const auto settings=out["settings"].toObject();
        check(settings["eyeColors"].toArray().size()==8 && settings["eyeColors"].toArray()[7]==0x123456 && settings["eyeMode"]==9 && settings["eyeColor"]==0xabcdef,"All eight LED colours and the source animation mode are stored");
    }
    for(const auto &type:{"light","sonar","ir","gyro","nfc","rf","iot","sound","led"}) {
        studio::SensorPropertiesEditor editor(QJsonObject{{"platform","zmrobo"},{"type",type},{"port",5}});
        check(editor.configuration(&out,&error) && out["type"]==type,"ZMROBO sensor kinds never become EV3 or NXT aliases");
        check(!out["settings"].toObject().contains("simulationRemoteAdvanced"),"ZMROBO distance modules do not expose the EV3 remote protocol");
    }
    {
        studio::SensorPropertiesEditor editor(QJsonObject{{"platform","zmrobo"},{"type","color"}});
        editor.findChild<QDoubleSpinBox *>("blackLevel")->setValue(2000);
        check(!editor.configuration(&out,&error) && !error.isEmpty(),"Reversed colour calibration is rejected");
    }
    {
        studio::SensorPropertiesEditor editor(QJsonObject{{"platform","zmrobo"},{"type","ai_camera"}});
        auto *answer=editor.findChild<QLineEdit *>("simulationValue");
        answer->setText("{\"code\":17,\"items\":[1,2]}");
        check(editor.configuration(&out,&error) && out["settings"].toObject()["simulationValue"].toObject()["code"]==17,"Structured AI-camera responses preserve their JSON types");
        answer->setText("{broken");
        check(!editor.configuration(&out,&error) && !error.isEmpty(),"Malformed camera responses are rejected before changing the scene");
    }
    {
        const QJsonObject sensor{{"platform","ev3"},{"controller","SPIKE"},{"type","color"},{"port",6},
                                  {"heightModules",2}};
        studio::SensorPropertiesEditor editor(sensor);
        const auto *mode=editor.findChild<QComboBox *>("sensorInitialMode");
        check(mode->count()==3 && mode->findData("reflection")>=0 && mode->findData("color")>=0 &&
                  mode->findData("rgbi")>=0 && mode->findData("ambient")==-1 && mode->findData("reflectedRaw")==-1,
              "SPIKE colour properties expose reflection, color and RGBI without EV3-only modes");
        check(editor.findChild<QLabel *>("sensorHeightMillimetres")->text()=="16 мм",
              "SPIKE geometry retains the eight-millimetre LEGO module");
        check(editor.configuration(&out,&error) && out["controller"]=="SPIKE" && out["port"]==6,
              "SPIKE properties retain their own controller and shared port F");
        studio::SensorPropertiesDialog dialog(sensor);
        check(dialog.windowTitle().startsWith("F ·") && dialog.windowTitle().contains("SPIKE"),
              "SPIKE sensor properties use their actual connector label and family title");
    }
    {
        studio::SensorPropertiesEditor editor(QJsonObject{{"controller","SPIKE"},{"type","touch"},{"port",6}});
        check(editor.configuration(&out,&error) && !out["settings"].toObject().contains("simulationForce"),
              "Opening SPIKE force properties preserves physical contact sensing by default");
        editor.findChild<QCheckBox *>("manualSimulationForce")->setChecked(true);
        editor.findChild<QDoubleSpinBox *>("simulationForce")->setValue(63);
        check(editor.configuration(&out,&error) && out["settings"].toObject()["simulationForce"]==63,
              "A deliberate manual force value is serialized in the native SPIKE schema");
    }
    qInfo()<<checks<<"ZMROBO sensor UI checks passed";
}
