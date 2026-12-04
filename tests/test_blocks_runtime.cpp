#include "blocks_runtime.h"
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>

namespace {
int checks = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}
template<class F> void throws(F function, const char *message) {
    bool caught = false;
    try { function(); } catch (const std::exception &) { caught = true; }
    check(caught, message);
}
}
int main() {
    using namespace RoboMost;
    for (const auto &pair : std::vector<std::pair<Value,double>>{{Value(12),12},{Value(true),1},{Value(false),0},{Value(" 1.25 "),1.25},{Value(""),0},{Value("hello"),0},{Value("-4e2"),-400}})
        check(pair.first.Number() == pair.second,"Scratch scalar numeric conversion");
    for (const auto &value : {Value(false),Value(0),Value("false"),Value("FALSE"),Value("0"),Value("")})
        check(!value.Boolean(),"false condition conversions");
    for (const auto &value : {Value(true),Value(1),Value("hello"),Value(" ")})
        check(value.Boolean(),"true condition conversions");
    check(Value(12.5).Text()=="12.5","numbers display without C++ type suffix");
    check(Value(true).Text()=="true","boolean text");
    check(Compare("10",2)>0,"numeric strings compare as numbers");
    check(Compare("ЯБЛОКО","яблоко")==0,"Russian comparison is case insensitive");
    check(Compare("ЁЖ","ёж")==0,"Russian yo comparison");
    check(Contains("Привет, МИР","мир"),"Russian text contains");
    check(Length("Я🙂!")==3,"UTF-8 codepoint length");
    check(Letter("Я🙂!",2).Text()=="🙂","UTF-8 letter index");
    check(Letter("Я",0).Text().empty(),"letters use indices from one");
    check(Letter("Я",2).Text().empty(),"letter outside text is empty");
    check(Join({"x=",12,true})=="x=12true","mixed text join");
    check(Modulo(-5,3)==1,"Scratch negative dividend modulo");
    check(Modulo(5,-3)==-1,"Scratch negative divisor modulo");
    check(Round(-1.5)==-1,"Scratch half rounds toward positive infinity");
    check(Round(2.5)==3,"Scratch positive half round");
    check(Milliseconds(1.25)==1250,"seconds to milliseconds");
    check(Milliseconds(.0005)==1,"half millisecond rounds");
    throws([]{Milliseconds(-1);},"negative duration rejected");
    throws([]{Milliseconds(1e100);},"oversized duration rejected before narrowing");
    throws([]{Integer(1e100);},"oversized integer rejected before narrowing");
    check(MotorPortValue(3)==D,"motor index validated");
    check(SensorPortValue(4)==S4,"sensor index validated");
    check(MotorPortValue(4)==E && MotorPortValue(5)==F,"SPIKE motor indices preserved");
    check(SensorPortValue(5)==IN5 && SensorPortValue(6)==IN6,"SPIKE shared sensor indices preserved");
    throws([]{MotorPortValue(6);},"invalid motor port rejected");
    throws([]{SensorPortValue(7);},"sensor outside shared six sockets rejected");
    throws([]{MotorPortValue(1.5);},"fractional motor port rejected");
    throws([]{SensorPortValue(0);},"invalid sensor port rejected");
    Value rgb=RGB{1,2,3,4};check(rgb.AsRGB().green==2,"structured RGB preserved");
    Value hsv=HSV{123,45,67};check(hsv.AsHSV().hue==123,"structured HSV preserved");
    Value reflection=RawReflection{10,20};check(reflection.AsReflection().background==20,"raw reflection channels preserved");
    Value gyro=GyroReading{5,6};check(gyro.AsGyro().rate==6,"gyro channels preserved");
    Value beacon=IRBeacon{-1,70,true};check(beacon.AsBeacon().detected,"beacon flag preserved");
    Value screen=ScreenSize{178,128};check(screen.AsScreenSize().height==128,"screen size preserved");
    throws([&]{rgb.Number();},"RGB is not silently converted into one number");
    throws([&]{rgb.AsHSV();},"wrong structured channel type rejected");
    Value numbers=std::vector<double>{1,2,3};
    check(ListItem(numbers,2).Number()==2,"sensor numeric vector becomes list");
    check(ListItem(Value(std::vector<int>{4,5}),2).Number()==5,"integer vector becomes list");
    auto values=Value::MakeList({1,"два",true});
    check(Length(values)==3,"mixed list length");
    check(ListItem(values,2).Text()=="два","mixed list item");
    check(ListItem(values,0).Text().empty(),"list index zero is empty");
    check(ListItem(values,100).Text().empty(),"out of range list item is empty");
    check(Contains(values,"ДВА"),"list membership follows Scratch comparison");
    check(ListFind(values,"ДВА")==2,"list find is one based");
    check(ListFind(values,"missing")==0,"list find returns zero when absent");
    ListInsert(values,2,42);check(ListFind(values,42)==2,"insert before item");
    ListReplace(values,"last","конец");check(ListItem(values,"last").Text()=="конец","replace last item");
    ListDelete(values,2);check(Length(values)==3,"delete one item");
    auto alias=values;ListAppend(alias,"новый");check(Length(values)==4,"list values retain reference semantics");
    auto copy=ListCopy(values);ListClear(copy);check(Length(values)==4,"explicit list copy is independent");
    ListDelete(values,"all");check(Length(values)==0,"delete all list items");
    auto repeated=ListRepeat(Value::MakeList({1,"x"}),3);check(Length(repeated)==6,"list repeat");
    check(ListSum(numbers)==6,"list sum");
    check(ListMinimum(numbers).Number()==1,"list min");
    check(ListMinimum(numbers,true).Number()==3,"list max");
    check(ListItem(ListSorted(Value::MakeList({3,1,2})),1).Number()==1,"list sort");
    throws([&]{ListRepeat(numbers,100001);},"excessive list growth rejected");
    RandomSeed(42);const double a=Random(0,1000000);RandomSeed(42);check(Random(0,1000000)==a,"random seed reproduces sequence");
    check(Random(4,4)==4,"equal random endpoints");
    for(int i=0;i<20;++i){const double n=Random(5,-2);check(n>=-2&&n<=5&&std::floor(n)==n,"inclusive integer random endpoints");}
    Variable variable(0);
    std::vector<std::thread> workers;
    for(int t=0;t<4;++t)workers.emplace_back([&]{for(int i=0;i<5000;++i)variable.Change(1);});
    for(auto &worker:workers)worker.join();
    check(variable.Get().Number()==20000,"parallel changes are synchronized");
    variable.Set("текст");check(variable.Get().Text()=="текст","variables change from number to text");
    auto parallelList=Value::MakeList();workers.clear();
    for(int t=0;t<4;++t)workers.emplace_back([&,t]{for(int i=0;i<500;++i)ListAppend(parallelList,t*500+i);});
    for(auto &worker:workers)worker.join();
    check(Length(parallelList)==2000,"parallel appends are synchronized");
    check(ListSum(parallelList)==1999000,"parallel appends retain every item");
    std::cout<<checks<<" block runtime checks passed\n";
}
