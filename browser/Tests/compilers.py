"""Host-only checks. No serial, network, USB or motor access."""
import runpy,sys
from pathlib import Path
if hasattr(sys.stdout,'reconfigure'):sys.stdout.reconfigure(encoding='utf-8')
here=Path(__file__).resolve().parents[1]
make=runpy.run_path(str(here/'compile.py'))['make']
zm='#define _TASK_1_ 1\n#include "zmrobo.h"\nvoid task1(void){ SetMoveInitialize(1,3,(char*)"no_reversal");SetMotorConstSpeedValue(1,2048,1.5,1,0.001);SetMoveStop(); }'
m6=zm.replace('SetMoveInitialize(1,3,(char*)"no_reversal");','').replace('SetMoveStop();','SetMotorStop(1);')
vex='#include "vex.h"\nusing namespace vex;\nbrain Brain;\nint main(){return 0;}'
sketch='#include <Wire.h>\n#include <SPI.h>\nvoid setup(){Wire.begin();SPI.begin();pinMode(LED_BUILTIN,OUTPUT);}\nvoid loop(){ digitalWrite(LED_BUILTIN,HIGH);delay(50);digitalWrite(LED_BUILTIN,LOW);delay(50); }'
programs=[
 ('EV3','python','from ev3 import *\nWait(500)\n','rbf'),
 ('EV3','basic','Program.Delay(500)\n','rbf'),
 ('EV3','cpp','#include "ev3.h"\nint main(){Wait(500);return 0;}\n','rbf'),
 ('EV3','cpp','#include "ev3.h"\n#include <vector>\nint main(){ std::vector<int> v{2,3};Wait(v[0]);return 0;}','elf'),
 ('SPIKE','mpy','from pybricks.hubs import PrimeHub\nhub=PrimeHub()\n','mpy'),
 ('NXT','nxc','#include "RoboMostNXT.h"\ntask main(){ Wait(200); }','rxe'),
 ('IQ1 IQ2','cpp',vex,'vex'),
 ('E7','cpp',m6,'bin'), ('E7','c',m6,'bin'),
 ('E6','cpp',zm,'bin'), ('M6','cpp',m6,'bin'),
 ('E6','c',zm,'bin'), ('M6','c',m6,'bin'),
 ('UNO MEGA NANO','arduino',sketch,'avr')]
success=0
fail=0
for boards,lang,source,expected in programs:
 for b in boards.split():
  try:
   kind,data=make(dict(controller=b,language=lang,source=source))
   if expected!=kind or not data:raise ValueError('Ожидался файл '+expected)
   print('OK',b,lang,kind,len(data),flush=True)
   success+=1
  except Exception as e:
   print('ERROR',b,lang,str(e)[:800],flush=True);fail+=1
print('Готово. Успешных проверок',success,'  Ошибок',fail,flush=True)
sys.exit(int(fail>0))
