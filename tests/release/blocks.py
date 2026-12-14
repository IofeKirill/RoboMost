"""Exercise the actual Blockly editor and its native code preview with a local WebView2 bridge."""
from diagrams import base,src,os,sys,sync_playwright
import subprocess
xml='<xml xmlns="http://www.w3.org/1999/xhtml"><block type="rc_start" x="45" y="55"><field name="TASK">1</field><next><block type="control_wait"><value name="DURATION"><shadow type="math_number"><field name="NUM">1</field></shadow></value></block></next></block></xml>'
with sync_playwright() as pw:
 b=pw.chromium.launch(executable_path=os.environ.get('CHROMIUM'),args=['--disable-dev-shm-usage','--disable-gpu'])
 n=0
 for lang in ['ru','en','be','kk','zh-Hans']:
  for scene in ['2d','3d']:
   p=b.new_page(viewport={'width':1366,'height':660})
   errors=[]
   p.on('pageerror',lambda e: errors.append(e.stack))
   p.add_init_script('window.events=[];window.chrome={webview:{postMessage(m){events.push(structuredClone(m))},addEventListener(t,fn){window.receive=fn;}}};')
   p.goto((base/'tests/e6/resources/blocks/zmrobo.html').as_uri()+'?robomostSession=demo&robomostLanguage='+lang+'&scene='+scene)
   assert not errors, errors[:2]
   for model in ['E6','M6','E7']:
    for code in ['python','c','cpp']:
     n+=1
     initial=dict(type='initialize',robot=dict(controller=model,platform='zmrobo'),dark=bool(n%2),revision=str(n),project=dict(format='robomost-blocks',version=1,platform='zmrobo',controller=model,language='python',codeLanguage=code,workspace=dict(xml=xml)))
     p.evaluate("m=>{events.length=0;receive({data:m});if(document.querySelector('#codePane').hidden)document.querySelector('#toggleCode').click();receive({data:{type:'flush',requestId:'save'}})}",initial)
     assert not errors, errors[:2]
     assert not p.evaluate("events.filter(e=>e.type==='error')"),p.evaluate("events.filter(e=>e.type==='error')")
     state=p.evaluate("events.findLast(e=>e.type==='state')")
     assert state and not state['errors'] and 'SetWaitForTime' in state['code'],str(state)[:300]
     assert state['project']['codeLanguage']==code and state['project']['controller']==model
     assert p.evaluate("document.querySelector('#e6CodeLanguage').value")==code
     if code!='python':
      p.wait_for_function("events.some(e=>e.type==='e6-preview')",timeout=3500)
      c=subprocess.run([sys.executable,'-I','-B',src/'runtime/zmrobo/e6c/builder.py','visual','--board',model],input=state['code'],capture_output=True,text=True,check=True)
      assert 'SetWaitForTime(' in c.stdout
      p.evaluate("source=>receive({data:{type:'e6-preview',requestId:events.findLast(e=>e.type==='e6-preview').requestId,source}})",c.stdout)
      assert p.evaluate("document.querySelector('#code').textContent")==c.stdout
     initial.update(type='load',project=state['project'])
     p.evaluate("m=>{receive({data:m});receive({data:{type:'flush',requestId:'read'}})}",initial)
     assert p.evaluate("events.findLast(e=>e.type==='state').code")==state['code']
     assert not errors,errors[:2]
     print('OK',lang,scene,model,code,flush=True)
   p.close()
 b.close()
 print(n,'passed')
