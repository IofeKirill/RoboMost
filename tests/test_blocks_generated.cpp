#include "ev3.h"
#include <cmath>
#include <iostream>
#include <map>
#include <string>
#include <vector>
int BlocksGeneratedMain();
namespace {
std::map<int,std::string> lines;
std::vector<int> waits;
int motorPort=-1,motorDuration=-1;
double motorSpeed=0;
bool motorBrake=false;
}
void Wait(int milliseconds){waits.push_back(milliseconds);}
void ScreenTextLine(int line,const std::string &text){lines[line]=text;}
RGB GetColorRGBRaw(SensorPort port){if(port!=S1)throw std::runtime_error("bad sensor port");return {100,200,300,10};}
void SetMotorTime(MotorPort port,double speed,int milliseconds,bool brake){motorPort=int(port);motorSpeed=speed;motorDuration=milliseconds;motorBrake=brake;}
int main(){
    if(BlocksGeneratedMain()!=0||lines[0]!="счёт=49"||lines[1]!="10"||lines[2]!="200"||
       motorPort!=int(A)||motorSpeed!=30||motorDuration!=125||!motorBrake||waits!=std::vector<int>({0,0,0,0,0,500})){
        std::cerr<<"Generated blocks did not preserve expected values, procedure returns, sensor channels or units\n";return 1;
    }
    std::cout<<"Generated C++ executed: variables, loops, lists, procedures, Russian text, RGB and time units passed\n";
}
