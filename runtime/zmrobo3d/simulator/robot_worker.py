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
    if kind in ('log', 'buttonWait') and request and request.get('_drain_frames'):
        request['_drain_frames']()
    with protocol_lock:
        out.write(json.dumps(dict(kind=kind,**data))+'\n')
        out.flush()

def call(op,*args):
    with protocol_lock:
        send('call',op=op,args=args)
        line = inp.readline()
    if not line:
        raise SystemExit()
    reply = json.loads(line)
    if 'error' in reply:
        raise ValueError(reply['error'])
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
    try:
        request = json.loads(inp.readline())
        if request.get('timedFrames'):
            from timed_frames import TimedFrames
            queue = TimedFrames(call)
            call = queue
            request['_drain_frames'] = queue.flush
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
            send('error',text=str(exc.code))
    except Exception as exc:
        if type(exc).__name__ == 'ModelError' and type(exc).__module__ == 'simulator':
            send('error', text='C/C++', native=exc.report)
        else:
            send('error',text=traceback.format_exc(limit=8),details=explain(exc,(request or {}).get('program',{}).get('filename')))
