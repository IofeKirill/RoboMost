"""Execute one robot's program in a dedicated interpreter."""
import json
import sys
import threading
import traceback
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parent))
from runner import run,explain

# The parent writes UTF-8 JSON. Windows redirected stdin can otherwise use the
# ANSI codepage and turn valid Cyrillic into surrogateescape characters.
# -I ignores PYTHONIOENCODING; enforce the wire encoding explicitly here too.
if hasattr(sys.stdin, 'reconfigure'):
    sys.stdin.reconfigure(encoding='utf-8', errors='strict')

inp,out = sys.stdin,sys.stdout
protocol_lock = threading.RLock()

def send(kind, **data):
    with protocol_lock:
        out.write(json.dumps(dict(kind=kind,**data))+'\n')
        out.flush()

# The native side advertises a fresh scan only during synchronized simulation.
# Every other mode uses the original synchronous request protocol.
sampled_lights = set()
next_lights = {}
known_motors = set()
write_budget = 0

def call(op,*args):
    global write_budget
    with protocol_lock:
        # A negotiated frame replaces the earlier light-only cache.
        single = threading.active_count() == 1 and not (request or {}).get('controllerFrames')
        if not single:
            next_lights.clear()
            write_budget = 0
        if op == 'read' and len(args) >= 2 and args[1] == 'light' and type(args[0]) is int:
            p = args[0]
            sampled_lights.add(p)
            if str(p) in next_lights:
                return next_lights.pop(str(p))
        elif op == 'motor' and len(args) == 2:
            p, speed = args
            if (write_budget and type(p) is int and p in known_motors
                    and type(speed) in (float,int) and -1e300 <= speed <= 1e300):
                # The pipe preserves ordering before the next request. Limit the
                # window so a busy motor loop cannot flood the native reader.
                send('drive', args=args)
                write_budget -= 1
                return None
        elif op not in ('system_time','contains','get','get_default'):
            next_lights.clear()
        if op == 'advance' and sampled_lights and single:
            send('call',op=op,args=args,lights=sorted(sampled_lights))
        else:
            send('call',op=op,args=args)
        if op == 'advance':
            sampled_lights.clear()
            write_budget = 0
        line = inp.readline()
    if not line:
        raise SystemExit()
    reply = json.loads(line)
    if 'error' in reply:
        raise ValueError(reply['error'])
    if op == 'advance' and single and reply.get('lights'):
        next_lights.update(reply['lights'])
        write_budget = 2
    elif op == 'motor' and len(args) == 2 and type(args[0]) is int and args[1]:
        known_motors.add(args[0])
    return reply.get('result')

class Slots:
    def __init__(self,name):
        self.name=name
    def __contains__(self,key):
        return call('contains',self.name,key)
    def __getitem__(self,key):
        return call('get',self.name,key)
    def __setitem__(self,key,value):
        call('set',self.name,key,value)
    def get(self,key,default=None):
        return call('get_default',self.name,key,default)

class Robot:
    def __init__(self,metadata):
        if metadata.get('model') == 'H' or metadata.get('controller') == 'H':
            raise ValueError('Контроллер H-RCU больше не поддерживается в RoboMost.')
        vars(self).update(metadata)
        self.sensors = {int(k):v for k,v in self.sensors.items()}
        for name in ('cells','encoders','targets'):
            setattr(self,name,Slots(name))
    def initial_cells(self):
        return call('initial_cells')

    def system_time(self):
        return call('system_time')

    def set_bluetooth(self,data):
        return call('set_bluetooth',data)
    def get_bluetooth(self):
        return call('get_bluetooth')

    def device(self,*args):
        return call('device',*args)

    def motor(self,*args):
        return call('motor',*args)
    def read(self,*args):
        return call('read',*args)

    def set_lamp(self,*args):
        return call('set_lamp',*args)
    def set_light_led(self,*args):
        return call('set_light_led',*args)
    def light_threshold(self,*args):
        return call('light_threshold',*args)

if __name__ == '__main__':
    request=None
    success=True
    try:
        request = json.loads(inp.readline())
        # The 3D environment can also be installed without ZMROBO.
        if request.get('robot',{}).get('model') in ('E6','E7','M6'):
            helper=Path(__file__).resolve().parents[2]/'zmrobo'/'simulator'/'control_scan.py'
            if helper.is_file():
                import runpy
                frames=helper.with_name('scan_frames.py')
                if request.get('controllerFrames') and frames.is_file():
                    call=runpy.run_path(str(frames))['transport'](call)
                request['_scan']=(runpy.run_path(str(helper))['prepare'],call)
        run(request,send,Robot(request['robot']),lambda d: call('advance',d))
    except SystemExit as exc:
        if exc.code not in (None,0):
            success=False
            send('error',text=str(exc.code))
    except Exception as exc:
        success=False
        if type(exc).__name__ == 'ModelError' and type(exc).__module__ == 'simulator':
            send('error', text='C/C++', native=exc.report)
        else:
            send('error',text=traceback.format_exc(limit=8),details=explain(exc,(request or {}).get('program',{}).get('filename')))
    send('done',success=success)
    sys.exit(0 if success else 1)
