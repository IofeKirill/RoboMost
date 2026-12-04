#include "sim/RobotGeometry.h"
#include "sim/ZMRobotData.h"
#include "sim/ZMSensorArtwork.h"
#include "device/SensorGeometry.h"
#include "device/SensorCatalog.h"
#include <QCoreApplication>
#include <QDebug>
#include <cmath>

namespace {
int checks=0;
void check(bool value,const char *message) { ++checks; if(!value) qFatal("%s",message); }
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace studio;
    for(const auto &name:{"short","medium","long","extraLong"}) {
        const auto points=RobotGeometry::kickerPoints(QJsonObject{{"lengthPreset",name}});
        check(points.first()==QPointF(0,0),"Every LEGO beam rotates around its base hole");
        const auto spec=LegoModelData::beamArtwork(name);
        check(spec.pivotPixels.x()<150,"Joining pins in the middle of a LEGO beam are not shafts");
        QJsonObject r{{"mechanism",QJsonObject{{"type","kicker"},{"x",200},{"y",50},{"lengthPreset",name}}}};
        const auto parts0=RobotGeometry::mechanismParts(r,0), parts90=RobotGeometry::mechanismParts(r,90);
        check(parts0.first()==parts90.first(),"The motor housing stays fixed while the shaft turns");
        const auto bounds=RobotGeometry::path(parts0).boundingRect();
        check(bounds.left()>=176-.001,"A forward beam has no spurious rear tail behind the motor");
        const auto local=RobotGeometry::placed(parts0[1],-200,-50,0);
        const auto turned=RobotGeometry::placed(local,200,50,90);
        check(turned==parts90[1],"Collision segments rotate about the same mounting shaft as the artwork");
    }
    auto zm=ZMRobotData::defaults();
    zm["mechanism"]=QJsonObject{{"type","gripper"},{"platform","zmrobo"},{"x",0},{"y",0},{"maxOpening",50}};
    const auto m=zm["mechanism"].toObject();
    check(RobotGeometry::mechanismLimit(m)==90,"ZMROBO gripper keeps the original ninety-degree motor range");
    check(RobotGeometry::gripperHalfAngle(m,0)==25 && RobotGeometry::gripperHalfAngle(m,90)==-35,
          "ZMROBO jaw motion keeps the original gear ratio and end stops");
    const auto jaws=RobotGeometry::mechanismParts(zm,0);
    check(jaws.size()==4,"ZMROBO gripper has a motor, mounting bar and two independent jaws");
    for(const auto &shape:{"small","large","narrow","straight"}) {
        zm["mechanism"]=QJsonObject{{"type","fixed"},{"shape",shape},{"x",0},{"y",0}};
        const auto b=RobotGeometry::path(RobotGeometry::mechanismParts(zm,0)).boundingRect();
        check(b.width()>15 && b.height()>100,"Original fixed ZMROBO claws retain the complete source outline");
    }
    for(const auto &shape:{"small","large","narrow","straight"}) {
        QJsonObject preset{{"type","fixed"},{"shape",shape},{"x",0},{"y",0},
                            {"artworkPreset","static-claw-v1"},{"width",400},{"length",400}};
        QJsonObject ev3{{"mechanism",preset}};
        auto fixed=RobotGeometry::mechanismParts(ev3,0);
        preset["width"]=12; preset["length"]=12; ev3["mechanism"]=preset;
        check(fixed==RobotGeometry::mechanismParts(ev3,90),
              "Static preset dimensions ignore old numeric controls and motor joint rotation");
        zm["mechanism"]=preset;
        check(fixed==RobotGeometry::mechanismParts(zm,0),
              "Preset contact geometry has identical artwork anchors on EV3 and ZMROBO");
        preset.remove("artworkPreset"); preset["shape"]="medium"; ev3["mechanism"]=preset;
        check(!RobotGeometry::usesStaticClawArtwork(ev3),
              "Legacy numerical and custom fixed claws preserve their original geometry model");
    }
    for(const auto &chassis:{"e6-standard","e6-sport","m6","car"}) {
        const auto robot=ZMRobotData::defaults("E6",chassis);
        const auto b=RobotGeometry::path(RobotGeometry::chassisParts(robot,0)).boundingRect();
        check(!b.isEmpty(),"Every ZMROBO chassis uses the original nonempty part geometry");
        if(QString(chassis)=="car") {
            const auto straight=RobotGeometry::carParts(robot,0), turned=RobotGeometry::carParts(robot,30);
            check(straight.size()==11 && straight[0]==turned[0] && straight[9]!=turned[9],
                  "ZMROBO car keeps its body and rear axle fixed while turning its front tyres");
        }
    }
    for(const auto &kind:{"light","laser","sonar","led","touch","ir","gyro","line","eye"}) {
        QJsonObject sensor{{"platform","zmrobo"},{"type",kind},{"heightModules",3}};
        const auto art=SensorGeometry::sprite(sensor);
        check(art.resourcePath.startsWith(":/images/zm_") && art.sourceRect.isValid(),
              "ZMROBO sensors use their own original artwork and transparent-padding crop");
        check(SensorGeometry::bodyPath(sensor)==ZMSensorArtwork::bodyPath(sensor),
              "ZMROBO sensor artwork, picking and physical collision share one frame");
        check(SensorGeometry::heightMm(sensor)==30,"ZMROBO sensor height uses ten-millimetre modules");
    }
    for(const auto &type:{"nxt_color","nxt_light","nxt_sound","nxt_touch","nxt_ultrasonic"})
        check(SensorGeometry::sprite(QJsonObject{{"type",type}}).resourcePath.startsWith(":/images/nxt_"),
              "NXT electronics do not borrow EV3 artwork");
    const auto nxt=SensorCatalog::forRobot(QJsonObject{{"controller","NXT"}});
    for(const auto &type:nxt)
        check(type.id!="color" && type.id!="gyro", "NXT picker contains compatible sensor families");
    for (const auto &controller : {"NXT", "SPIKE"}) {
        auto robot = QString(controller) == "NXT" ? LegoModelData::nxtGeometryDefaults()
                                                 : LegoModelData::spikeGeometryDefaults();
        const auto chassis = RobotGeometry::path(RobotGeometry::chassisParts(robot, 0));
        const double halfTrack = robot["track"].toDouble() / 2;
        check(chassis.contains({0,-halfTrack}) && chassis.contains({0,halfTrack}),
              "The supplied LEGO cart is registered to the driving axle, with both wheels at zero forward offset");
        check(robot["geometrySource"] == "artwork-estimate" && robot["geometryMeasured"] == false,
              "PNG-only LEGO cart dimensions remain explicit editable estimates");
    }
    const auto spikeTypes=SensorCatalog::forRobot(QJsonObject{{"controller","SPIKE"}});
    check(spikeTypes.size()==4,"SPIKE exposes only its colour, distance and force modules");
    QJsonObject spike{{"platform","ev3"},{"controller","SPIKE"},
        {"motorNames",QJsonObject{{"E","AuxMotor"}}},{"sensorNames",QJsonObject{{"6","Front"}}}};
    const auto aliases=SensorCatalog::portAliases(spike);
    check(aliases["AuxMotor"]=="E" && aliases["Front"]=="S6" && SensorCatalog::validatePortNames(spike).isEmpty(),
          "SPIKE aliases include the two extra shared connectors");
    spike["sensorNames"]=QJsonObject{{"6","AuxMotor"}};
    check(!SensorCatalog::validatePortNames(spike).isEmpty(),"Alias collisions on SPIKE port F are validated");
    spike["sensorNames"]=QJsonObject{};
    spike["motorNames"]=QJsonObject{{"E"," F "}};
    check(!SensorCatalog::validatePortNames(spike).isEmpty(),"Whitespace cannot hide a reserved SPIKE connector alias");
    for(const auto &type:{"color","ultrasonic"}) {
        QJsonObject sensor{{"controller","SPIKE"},{"type",type},{"direction","forward"}};
        check(SensorGeometry::sprite(sensor).resourcePath.startsWith(":/images/spike_"),
              "SPIKE electronics use their own supplied artwork");
        check(std::abs(SensorGeometry::bodyRect(sensor).right())<1e-8,
              "SPIKE forward sensors retain their optical origin at the front of the case");
    }
    qInfo()<<checks<<"mechanism, chassis and sensor registration checks passed";
}
