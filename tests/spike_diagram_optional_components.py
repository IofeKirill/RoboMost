from playwright.sync_api import sync_playwright
from pathlib import Path
import json,os,sys
root=Path(__file__).resolve().parents[1]/'resources'
with sync_playwright() as pw:
 b=pw.chromium.launch(executable_path=os.environ.get('CHROMIUM'),args=['--no-sandbox','--disable-dev-shm-usage','--disable-gpu']+sys.argv[1:])
 for minimal in [True,False]:
  for lang in ['ru','en','be','kk','zh-Hans']:
   p=b.new_page(viewport={'width':1330,'height':660})
   failures=[]
   p.on('pageerror',lambda e: failures.append(e.stack))
   if minimal:p.route("**/vex*.js",lambda route:route.abort())
 
   p.add_init_script('window.events=[];window.chrome={webview:{postMessage(m){events.push(m)},addEventListener(t,fn){window.receive=fn;}}};')
   p.goto((root/'blocks/diagram.html').absolute().as_uri()+'?robomostSession=demo&robomostLanguage='+lang)
   for pr in ['lego-prime','pybricks-essential','pybricks-prime']:
    robot={'controller':'SPIKE','platform':'lego','spikeModel':'Essential' if 'essential' in pr else 'Prime','spikeFirmware':'pybricks' if 'pybricks' in pr else 'lego'}
    if pr!='lego-prime':robot['spikeCommands']=json.loads((root/'spike/commands-pybricks.json').read_text())
    project=dict(format='robomost-diagram',version=1,platform='ev3',language='python',controller='SPIKE',spikeProfile=pr,main=dict(nodes=[dict(id=k,kind=k,x=x,y=120,fields={}) for k,x in [('start',96),('end',240)]],edges=[dict(id='entry',**{'from':'start','to':'end'},output='next')]),functions=[],tasks=[])
    p.evaluate('m=>receive({data:m})',dict(type='initialize',robot=robot,project=project,revision='1',dark=False))
    p.wait_for_timeout(120)
    saved=p.evaluate('RoboMostEditor.project()')
    p.evaluate("project=>receive({data:{type:'load',revision:'2',project,dark:true}})",saved)
    p.wait_for_timeout(70)
    states=p.evaluate('events.splice(0).map(e=>[e.type,e.message,e.errors])')
    assert not failures and sum(e[0]=='initialized' for e in states)==2 and not any(e[0]=='error' or e[2] for e in states),(failures,states)
    assert p.evaluate('RoboMostEditor.project().spikeProfile')==pr
    print('PASS',minimal,lang,pr)
    if os.getenv('SNAPSHOTS') and pr=='lego-prime':p.screenshot(path=os.environ['SNAPSHOTS']+'/flow-'+lang+'.png')
   p.close()
 b.close()
