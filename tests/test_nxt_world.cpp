#include "sim/World.h"
#include <QGuiApplication>
#include <QJsonArray>
#include <iostream>
using namespace studio;
int main(int argc,char **argv){QGuiApplication app(argc,argv);int checks=0;auto check=[&](bool b,const char*m){++checks;if(!b)qFatal("%s",m);};World w;QString error;
 auto scene=World::defaultScene("empty");QJsonArray sensors{QJsonObject{{"port",1},{"type","nxt_i2c"},{"settings",QJsonObject{{"i2cAddress7bit",1},{"i2cRegister",66},{"simulationValues",QJsonArray{23,45}}}}},QJsonObject{{"port",2},{"type","nxt_servo"}}};
 scene["robots"]=QJsonArray{QJsonObject{{"id",0},{"platform","ev3"},{"controller","NXT"},{"name","first"},{"sensors",sensors}},QJsonObject{{"id",1},{"platform","ev3"},{"controller","NXT"},{"name","second"}}};check(w.loadScene(scene,&error),qPrintable(error));
 auto call=[&](QString op,QStringList args=QStringList()){error.clear();auto v=w.command(0,op,args,&error);check(error.isEmpty(),qPrintable(error));return v;};
 check(call("nxt_sensor_kind",{"1"}).toString()=="nxt_i2c","sensor kind");
 check(call("nxt_i2c",{"1","2","0242"}).toString()=="0|172d","configured device registers");
 check(call("nxt_i2c",{"1","0","024263"}).toString()=="0|","register write");
 check(call("nxt_i2c",{"1","1","0242"}).toString()=="0|63","write persists");
 check(call("nxt_i2c",{"1","1","0442"}).toString()=="-32|","wrong address fails");
 check(call("nxt_i2c",{"3","1","0242"}).toString()=="-32|","absent device fails");
 check(call("nxt_i2c",{"1","17","0242"}).toString()=="-19|","oversize bounded");
 check(call("nxt_i2c",{"2","2","b042"}).toString()=="0|dc05","servo defaults 1500us");
 check(call("nxt_i2c",{"2","0","b042d007"}).toString()=="0|","servo full position");
 check(call("nxt_i2c",{"2","2","b042"}).toString()=="0|d007","servo reads 2000us");
 check(call("nxt_i2c",{"2","0","b05a96"}).toString()=="0|","servo quick position");
 check(call("nxt_i2c",{"2","2","b042"}).toString()=="0|dc05","servo quick converts units");
 call("nxt_power",{"off"});check(!w.snapshot(0)["powerOn"].toBool(),"power off state");call("nxt_power",{"on"});check(w.snapshot(0)["powerOn"].toBool(),"power on state");
 check(call("nxt_mail_write",{"0","410042"}).toString()=="0","local byte-safe mailbox write");check(call("nxt_mail_read",{"0","0"}).toString()=="0|410042","mail peek preserves embedded zero");check(call("nxt_mail_read",{"0","1"}).toString()=="0|410042","mail remove");check(call("nxt_mail_read",{"0","1"}).toString()=="64|","empty mailbox status");
 call("mail_connect",{"second"});call("mail_send",{"nxt/0","text","hello"});check(w.command(1,"mail_available",{"nxt/0"},&error).toBool(),"remote delivery");check(w.command(1,"mail_read",{"nxt/0"},&error).toString()=="hello","remote payload");
 call("mail_send",{"nxt/1","text","2a000000"});check(w.command(1,"nxt_mail_read",{"1","0"},&error).toString()=="0|2a000000","remote numeric payload shares native inbox");
 for(int i=0;i<6;++i)call("nxt_mail_write",{"2",QString::number(i).rightJustified(2,'0')});check(call("nxt_mail_read",{"2","1"}).toString()=="0|01","native mailbox retains five newest messages");
 call("nxt_disconnect",{"second"});error.clear();w.command(1,"mail_send",{"nxt/0","text","again"},&error);check(!error.isEmpty(),"disconnect stops reverse peer delivery");
 std::cout<<checks<<" NXT world checks passed\n";}
