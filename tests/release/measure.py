from pathlib import Path
import tempfile,subprocess,os,time,socket
program=(Path(__file__).parent/'examples/VEX_IQ2_Clawbot.cpp').read_text()
with tempfile.TemporaryDirectory() as name:
 root=Path(name)
 env={**os.environ,'HOME':name,'XDG_CONFIG_HOME':name+'/cfg','XDG_CACHE_HOME':name+'/cache'}
 source=root/'claw.cpp'
 source.write_text(program)
 for attempt in range(3):
  if attempt==0:
   p=subprocess.run(['lin/RoboMost','--prepare-desktop'],env=env,capture_output=True,text=True,timeout=60)
   print('Warmup',p.returncode,p.stderr.splitlines()[-1],flush=True)
  result=subprocess.run(['lin/measure',source],env=env,capture_output=True,text=True,timeout=60)
  print(result.stdout.strip(),result.stderr[-440:],flush=True)
  assert result.returncode==0
  with socket.socket() as sock:
   sock.bind(('127.0.0.1',0));sock.listen(1);sock.settimeout(4)
   start=time.perf_counter()
   process=subprocess.Popen([result.stdout.splitlines()[1]],env={**env,'EV3STUDIO_PORT':str(sock.getsockname()[1]),'EV3STUDIO_TOKEN':'measure','EV3STUDIO_ROBOT':'0'})
   conn,_=sock.accept()
   connected=time.perf_counter()
   conn.settimeout(2)
   motors=[]
   with conn,conn.makefile('rb') as lines:
    for ii,line in enumerate(lines):
     assert ii<20000
     if line.startswith(b'vex_motor\t'):
      motors.append(line)
      if len(motors)==1:
       print('ms handshake',round(1000*(connected-start),2),'first motor',round(1000*(time.perf_counter()-start),2),line,flush=True)
     conn.sendall(b'OK\n' if ii==0 else b'OK\t'+(str(ii*10).encode() if line.startswith((b'time',b'vex_time')) else b'0')+b'\n')
   assert process.wait(timeout=5)==0 and motors and int(float(motors[0].split()[1]))==10
