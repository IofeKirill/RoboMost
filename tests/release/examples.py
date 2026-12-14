from pathlib import Path
import tempfile,subprocess,sys,os,json,time
src=Path(__file__).resolve().parents[2]
runtime=src/'runtime'
out=Path(__file__).parent/'examples'
out.mkdir(exist_ok=True)
sys.path.insert(0,str(runtime/'zmrobo/e6c'))
from simulator import launcher
for board in ('E6','M6','E7'):
 for language in ('c','cpp'):
  title=board+(' C++' if language=='cpp' else ' C')
  path=out/(board+'_Display.'+language)
  source=path.read_text()
  with tempfile.TemporaryDirectory() as tmp:
   before=time.perf_counter()
   subprocess.run([sys.executable,'-I','-B',runtime/'zmrobo/e6c/builder.py','brick',path,Path(tmp,'sample.bin'),'--board',board],check=True)
   print(board,language,'ms',round(1000*(time.perf_counter()-before)),flush=True)
   for app in ('zmrobo','zmrobo3d'):
    robot = {'model': board,'controller':board, 'count': 4, 'sensor_count': 8, 'wheel_ports': [1, 3],'left': 1, 'right': 3, 'left_mount_sign': 1, 'reversed': [False, False],'sensors': {}, 'cells': {}, 'encoders': {}, 'targets': {}}
    request = {'scene': {}, 'program': {'filename': str(path), 'source': launcher(path, source, board, language)},'robot': robot, 'rate': 1}
    with subprocess.Popen([sys.executable,'-I','-B','-u',runtime/app/'simulator/robot_worker.py'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,encoding='utf-8') as proc:
     proc.stdin.write(json.dumps(request)+'\n');proc.stdin.flush()
     calls=[];display=[]
     for x in proc.stdout:
      d=json.loads(x)
      if d['kind']=='display' and 'text' in d['command']:display.append(d['command']['text'].strip())
      if d['kind']=='error':raise RuntimeError(d)
      if d['kind']=='done':assert d['success'];break
      if d['kind']=='call':
       calls.append((d['op'],d['args']))
       proc.stdin.write('{"result":null}\n');proc.stdin.flush()
     if proc.poll() is None:proc.terminate()
     print(app,display,flush=True)
     assert display==[title,'1','4','9'] and [a[0] for op,a in calls if op=='advance']==[1,1,1,2]
