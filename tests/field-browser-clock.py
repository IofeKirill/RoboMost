from pathlib import Path
import os,base64,json,sys,time,subprocess
from playwright.sync_api import sync_playwright
ROOT=Path(__file__).resolve().parents[1]
media=ROOT/'resources/simulator3d'
init="""() => {
 window.outbound=[];
 window.chrome=window.chrome||{};
 const transport=new EventTarget();
 transport.postMessage=message=>outbound.push(message);
 window.chrome.webview=transport;
 window.deliverNative=message=>transport.dispatchEvent(new MessageEvent('message',{data:message}));
}"""
with sync_playwright() as pw:
 br=pw.chromium.launch(executable_path=os.environ.get('CHROMIUM'),headless=True,args=['--disable-background-networking','--use-angle=swiftshader','--enable-unsafe-swiftshader'])
 p=br.new_page(viewport={'width':960,'height':650})
 p.add_init_script('('+init+')()')
 p.on('pageerror',lambda e: print('Page error',str(e)[:165],flush=True))
 p.set_default_timeout(10000)
 p.route('https://**/*',lambda r:r.abort())
 p.route('http://**/*',lambda r:r.abort())
 p.goto((media/'index.html').as_uri())
 p.wait_for_function("outbound.some(x=>x.type==='boot')")
 desc=json.load(open(media/'slalom/robot.json'))
 d=desc['devices']
 opts=dict(profile='slalomRobot',controller='E6',ports=[1,3],reversed=[False,False],sensorPorts=[5,6],realistic=False,devices={5:d['1'],6:d['2'],8:d['3']})
 if '--vex' in sys.argv:
    opts=dict(profile='vex-sprint',controller='IQ2',ports=[1,6],reversed=[False,False],sensorPorts=[2,3],realistic=False)
 cells={1:40,2:4,3:1,4:130,5:40,6:40,7:15,8:5}
 opts=json.loads(json.dumps(opts));cells=json.loads(json.dumps(cells))
 slot=dict(id='robot-1',name='Slalom',options=opts,cells=cells)
 p.evaluate('m=>deliverNative(m)',dict(type='boot',state=dict(desktopProject=dict(options=dict(participants=[slot],activeRobotId='robot-1')),desktopLibrary=[],desktopWaterOnly=False,desktopComponents={'e6':True,'zmrobo':True,'lego':True,'vex':True})))
 def until(kind):
    for i in range(600):
        events=p.evaluate("outbound.splice(0).map(x=>x.type==='state'?{type:x.type}:x)")
        for e in events:
            if e['type']=='asset':
                f=(media/e['name']).resolve()
                assert f.is_relative_to(media)
                r={'type':'asset','id':e['id']}
                if f.is_file():r['data']=base64.b64encode(f.read_bytes()).decode()
                else:r['error']='Missing '+e['name']
                p.evaluate('m=>deliverNative(m)',r)
            if e['type']=='error':raise RuntimeError(str(e)[:195])
            if e.get('message',{}).get('kind')==kind:return e['message']
        p.wait_for_timeout(30)
    raise RuntimeError(p.evaluate("document.body.innerText.slice(-250)"))
 until('ready')
 print('ready',p.evaluate('[ZM3D.robots.length,ZM3D.world?.options.controller, Object.keys(ZM3D.world?.devices||{}), ZM3D.world?.cells]'),flush=True)
 p.evaluate("""() => {
  window.marks=[];
  const old=chrome.webview.postMessage;
  chrome.webview.postMessage=m=>{
    if(m.type==='scene' && m.message.kind==='reply'){
      const yes=window.promiseResolve;window.promiseResolve=null;yes(m.message);
    }else if(m.type==='error')console.log(m.message);
  };
  window.rx=m=>deliverNative({type:'scene',message:m});
  window.call=m=>new Promise(resolve=>{window.promiseResolve=resolve;rx(m)});
  rx({kind:'started'});
 }""")
 if '--vex' in sys.argv:
    assert p.evaluate('ZM3D.world.options.controller')=='IQ2'
    probe=p.evaluate("""async()=>{
      const values=[];
      let id=0;
      const ask=async(op,...args)=>{
        const m=await window.call({kind:'call',id:++id,op,args});
        if(m.error)throw new Error(m.error);
        return m.result;
      };
      for(let j=0;j<20;j++){
        values.push(await ask('vex_time'));
        await ask('advance',.001);
      }
      for(let j=0;j<6;j++)values.push(await ask('vex_time'));
      return values;
    }""")
    print('VEX IQ2 (20 waits, then repeated queries)',probe,flush=True)
    assert all(abs(n-t)<1e-5 for n,t in enumerate(probe))
    br.close()
    sys.exit(0)
 robot=dict(model='E6',count=4,sensors={'5':['light'],'6':['light'],'8':['sonar']},wheel_ports=[1,3],reversed=[False,False],left_mount_sign=1,left=1,right=3)
 path=ROOT/'runtime/zmrobo3d/simulator/robot_worker.py'
 with subprocess.Popen([sys.executable,'-I','-B',str(path)],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True,encoding='utf8') as proc:
    def reply(data):proc.stdin.write(json.dumps(data)+'\n');proc.stdin.flush()
    reply(dict(timedFrames=True,controllerFrames=True,program=dict(filename='line.py',source=(ROOT/'tests/fixtures/slalom-state-e6.py').read_text(encoding='utf-8')),robot=robot))
    n=0;i=0
    for row in proc.stdout:
        m=json.loads(row)
        if m['kind']=='error':raise RuntimeError(m['text'][:290])
        if m['kind']!='call':continue
        i+=1
        if not n and m['op']=='advance':t=time.perf_counter()
        m['id']=i
        answer=p.evaluate('m=>window.call(m)',m)
        if 'error' in answer:raise RuntimeError(answer['error'][:140])
        if m['op']=='advance':n+=len(m['args'][3]) if len(m['args'])==4 else 1
        if m['op']=='state_scan':n+=answer['result'][0]
        if n>=3001:
            print('browser',n,time.perf_counter()-t,i,p.evaluate("[ZM3D.world.time,ZM3D.running]"),flush=True)
            break
        reply(answer)
    proc.kill()
    assert n>=3001
 br.close()
