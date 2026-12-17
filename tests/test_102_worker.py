"""Integration with the same JSON worker used by the desktop 3D simulator."""
from pathlib import Path
import json, sys, subprocess, unittest, time

ROOT=Path(__file__).resolve().parents[1]
PROGRAM="""import rcu, sensor, motor
speed = 40
def readlight(p):
    light = 0
    light = sensor.GetLightSensor(p) / 32
    return light
for n in range(1000):
    dev = readlight(1) - readlight(2)
    u = dev * 2
    motor.SetMotor(1, speed + u)
    motor.SetMotor(3, speed - u)
    rcu.SetWaitForTime(0.001)
"""

def run(src, ports=(), accept=True):
    robot=dict(model='E6', count=4, sensors={'1':['light'],'2':['light']},
        wheel_ports=ports, reversed=[False]*len(ports),left_mount_sign=1)
    if ports: robot.update(left=ports[0],right=ports[1])
    path=ROOT/'runtime/zmrobo3d/simulator/robot_worker.py'
    commands=[]; batches=[]; elapsed=0; errors=[]
    def light(p):
        return 370+(int(round(elapsed*1000))*p%189)
    with subprocess.Popen([sys.executable,'-I',str(path)],stdin=subprocess.PIPE,stdout=subprocess.PIPE,
            text=True,encoding='utf8') as proc:
        def reply(data):
            proc.stdin.write(json.dumps(data)+'\n');proc.stdin.flush()
        reply(dict(program=dict(filename='line.py',source=src),robot=robot))
        for row in proc.stdout:
            m=json.loads(row)
            if m['kind']=='error': errors.append(m['text'])
            if m['kind']!='call': continue
            op,args=m['op'],m['args'];res=None
            if op=='read': res=light(args[0])
            elif op=='motor': commands.append(tuple(args))
            elif op=='advance': elapsed+=args[0]
            elif op=='control_scan' and accept:
                dt,count,code,inputs,outputs=args
                batches.append(count)
                for _ in range(count):
                    reg=[]
                    for key,a,*more in code:
                        value=0
                        if key=='in':value=inputs[a]
                        elif key=='num':value=a
                        elif key=='light':value=light(a)
                        elif key=='motor':commands.append((a,reg[more[0]]))
                        else:
                            x,y=reg[a],reg[more[0]]
                            value={'+':x+y,'-':x-y,'*':x*y,'/':x/y if y else None}[key]
                        reg.append(value)
                    elapsed+=dt
                res=[reg[i] for i in outputs]
            reply({'result':res})
        assert not errors,errors
    return commands,batches,elapsed

class Test102(unittest.TestCase):
    def test_walker(self):
        src=PROGRAM.replace('readlight(1) - readlight(2)','sensor.GetLightSensor(1)/32 - sensor.GetLightSensor(2)/32').replace('1000','2').replace('for n in range(2):','def task1():\n  for n in range(2):')+'\ntask1()'
        cmds,_,t=run(src)
        self.assertEqual(cmds[:2],[(1,40),(3,40)])
        self.assertAlmostEqual(t,.002)
    def test_chassis(self):
        self.assertEqual(run('import move\nmove.SetMoveSpeed(20,30)',[3,1])[0][:2],[(3,20),(1,30)])
        self.assertEqual(run('import move\nmove.SetMoveInitialize(1,3)\nmove.SetMoveSpeed(20,30)')[0][:2],[(1,20),(3,30)])
    def test_subprogram(self):
        global_variant=PROGRAM.replace('def readlight(p):\n    light = 0\n    light = sensor.GetLightSensor(p) / 32\n    return light','def readlight():\n    global left,right\n    left = sensor.GetLightSensor(1) / 32\n    right = sensor.GetLightSensor(2) / 32\n    return').replace('dev = readlight(1) - readlight(2)','readlight()\n    dev = left - right')
        for src in [PROGRAM,global_variant]:
            cmds,b,t=run(src,[1,3])
            self.assertEqual(sum(b),999)
            self.assertLessEqual(max(b),16)
            self.assertAlmostEqual(t,1)
            self.assertEqual(cmds,run(src,[1,3],False)[0])
    def test_fallback(self):
        for extra in ['if p==1: return 0','rcu.SetWaitForTime(.002)','motor.SetMotor(2,5)']:
            src=PROGRAM.replace('light = 0',extra).replace('1000','12')
            self.assertFalse(run(src)[1])
if __name__=='__main__':unittest.main()
