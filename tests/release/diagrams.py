from playwright.sync_api import sync_playwright
from pathlib import Path
import json,os,sys,traceback
import tempfile,shutil
release=Path(__file__).resolve().parent
src=release.parents[1]
stage=tempfile.TemporaryDirectory()
base=Path(stage.name)
for folder,files in json.loads((release/'layout.json').read_text()).items():
 for file in files:
  dest=base/'tests'/folder/file
  dest.parent.mkdir(parents=True,exist_ok=True)
  shutil.copyfile(src/file,dest)
def check(p,folder,controller,profile,language,theme,scene3D):
 root=base/'tests'/folder/'resources'
 vex=controller in ('IQ1','IQ2')
 zm=controller in ('E6','M6','E7')
 spike=controller=='SPIKE'
 robot=dict(controller=controller,platform='zmrobo' if zm else 'vex' if vex else 'lego')
 if spike:
  robot.update(spikeModel='Essential' if 'essential' in profile else 'Prime',spikeFirmware='pybricks' if 'pybricks' in profile else 'lego')
  if profile!='lego-prime':robot['spikeCommands']=json.loads((root/'spike/commands-pybricks.json').read_text())
 project=dict(format='robomost-diagram',version=1,platform='zmrobo' if zm else 'vex' if vex else 'ev3',language='python' if zm or spike else 'cpp',controller=controller,main=dict(nodes=[dict(id=k,kind=k,x=x,y=120,fields={}) for k,x in [('start',96),('end',384)]],edges=[dict(id='entry',**{'from':'start','to':'end'},output='next')]),functions=[],tasks=[])
 if spike:project.update(spikeProfile=profile)
 if vex or zm:project.update(codeLanguage=profile)
 request=dict(type='initialize',robot=robot,project=project,revision='1',dark=theme,scene3D=scene3D)
 p.evaluate('m=>receive({data:m})',request)
 assert p.evaluate('!!globalThis.RoboMostEditor && !!document.querySelector("#canvas svg")'),p.evaluate('events.map(e=>[e.type,e.message])')
 cmd='rcu.SetWaitForTime' if zm else ('runloop.sleep_ms' if profile=='lego-prime' else 'pybricks.wait') if spike else 'vex.wait' if vex else 'Wait'
 p.evaluate("cmd=>RoboMostEditor.addNode('command:'+cmd,240,120,{edgeId:'entry',index:0})",cmd)
 p.evaluate("RoboMostEditor.action('toggleCode'); receive({data:{type:'flush',requestId:'save'}})")
 saved=p.evaluate("events.findLast(e=>e.type==='state')")
 assert len(saved['project']['main']['nodes'])==3 and len(saved['project']['main']['edges'])==2,saved
 assert not saved['errors'] and saved['code'].strip(), saved['errors']
 assert cmd.split('.')[-1].lower() in saved['code'].lower(),saved['code']
 p.evaluate("RoboMostEditor.action('undo')")
 assert p.evaluate('RoboMostEditor.project().main.nodes.length')==2
 p.evaluate("RoboMostEditor.action('redo')")
 assert p.evaluate('RoboMostEditor.project().main.nodes.length')==3
 request.update(type='load',revision='2',project=saved['project'],dark=not theme)
 p.evaluate("m=>{receive({data:m});receive({data:{type:'flush',requestId:'reload'}})}",request)
 data=p.evaluate("events.splice(0).map(e=>[e.type,e.message,e.errors,e.type==='state'?e.code:null])")
 assert sum(e[0]=='initialized' for e in data)==2 and not any(e[0]=='error' or e[2] for e in data),data
 assert [d[3] for d in data if d[0]=='state'][-1]==saved['code']
 assert p.evaluate('RoboMostEditor.project().controller')==controller
 if zm:
  assert p.evaluate('document.querySelector("#e6CodeLanguage").value')==profile
  assert p.evaluate('RoboMostEditor.project().codeLanguage')==profile
  if profile in ('c','cpp'):
   import subprocess
   generated=subprocess.run([sys.executable,'-B',str(src/'runtime/zmrobo/e6c/builder.py'),'visual','--board',controller],input=saved['code'],capture_output=True,text=True)
   assert generated.returncode==0,generated.stderr
   assert 'SetWaitForTime(' in generated.stdout
   p.evaluate('''() => {let e = document.querySelector('#e6CodeLanguage'); e.value='python';e.dispatchEvent(new Event('change'));}''')
   assert p.evaluate('RoboMostEditor.project().codeLanguage')=='python'
 if controller=='EV3':
  p.evaluate('''profile=>{let e=document.querySelector('#ev3CodeLanguage'); e.value=profile;e.dispatchEvent(new Event('change'));}''',profile)
  assert p.evaluate("document.querySelector('#ev3CodeLanguage').value")==profile
def run():
 failures=[];total=0
 with sync_playwright() as pw:
  b=pw.chromium.launch(executable_path=os.environ.get('CHROMIUM'),args=['--disable-dev-shm-usage','--disable-gpu'])
  for lang in ['ru','en','be','kk','zh-Hans']:
   for group in ['lego','ev3','e6','m6','e7','vex','full']:
    page=b.new_page(viewport={'width':1366,'height':660})
    errors=[]
    page.on('pageerror',lambda e: errors.append(e.stack))
    page.add_init_script('window.events=[];window.chrome={webview:{postMessage(m){events.push(structuredClone(m))},addEventListener(t,fn){window.receive=fn;}}};')
    file=base/'tests'/group/'resources/blocks/diagram.html'
    page.goto(file.as_uri()+'?robomostSession=demo&robomostLanguage='+lang)
    for controller,family in [('SPIKE','lego'),('EV3','ev3'),('E6','e6'),('M6','m6'),('E7','e7'),('IQ1','vex'),('IQ2','vex')]:
     if family!=group and group!='full':continue
     for profile in {'EV3':['cpp','basic','python'],'SPIKE':['lego-prime','pybricks-prime','pybricks-essential'],'IQ1':['cpp'],'IQ2':['cpp','python']}.get(controller,['python','c','cpp']):
      name=(group,lang,controller,profile)
      total+=1
      try:
       check(page,group,controller,profile,lang,total%2==0,group=='full')
       assert not errors,errors
       print('OK',name,flush=True)
      except Exception as e:
       print('FAIL',name,str(e)[:470],flush=True);failures.append(name)
       page.evaluate('events.length=0')
    page.close()
  b.close()
 print('TESTS',total,'FAILURES',len(failures))
 return bool(failures)
if __name__=='__main__':sys.exit(run())
