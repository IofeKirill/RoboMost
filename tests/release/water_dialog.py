"""Check the real 3D desktop frontend with the state produced by the water robot chooser."""
from pathlib import Path
import base64, os
from playwright.sync_api import sync_playwright
media = Path(__file__).resolve().parents[2] / "resources/simulator3d"
def asset(name):
    file = (media / name).resolve()
    if not file.is_file() or media not in file.parents:
        raise ValueError(name)
    return base64.b64encode(file.read_bytes()).decode('ascii')
def project(profile, board, active=False):
    slot = dict(id='robot-1', name='Робот 1', cells={}, program=None, options=dict(profile=profile,controller=board))
    options = dict(aqua=dict(active=active))
    if active:
        options.update(participants=[slot], controller=board,profile=profile,activeRobotId='robot-1')
    else:
        options['aqua']['slots']=[slot]
    return dict(options=options)
def wait_until(page, expression, timeout):
    # Poll from the host, leaving the renderer's strict CSP in effect.
    import time
    until = time.monotonic() + timeout / 1000
    while time.monotonic() < until:
        if page.evaluate("!!(" + expression + ")"):
            return
        page.wait_for_timeout(100)
    raise RuntimeError(expression)
def check(page, profile, board):
    wait_until(page, 'window.ZM3D && ZM3D.ready && ZM3D.aqua && ZM3D.aqua.boat !== null',timeout=30000)
    slots=page.evaluate("ZM3D.participants.map(s=>[s.id,s.options.profile,s.options.controller])")
    assert slots==[['robot-1',profile,board]],slots
    assert page.evaluate("document.documentElement.dataset.simulatorSection==='water'")
    print('OK',profile,board,slots,flush=True)
cases = [('aqua-ev3','EV3'),('aqua-zmrobo','E6'),('aqua-uno','UNO')]
with sync_playwright() as pw:
    browser=pw.chromium.launch(executable_path=os.environ.get('CHROMIUM'),
        args=['--disable-dev-shm-usage','--enable-unsafe-swiftshader','--use-angle=swiftshader','--enable-webgl'])
    for n,(profile,board) in enumerate(cases):
        p=browser.new_page(viewport={'width':1024,'height':650})
        errors=[]
        p.on('pageerror',lambda e: errors.append(str(e)))
        p.expose_function('readAsset',asset)
        p.add_init_script("""window.events=[];window.chrome={webview:{
        postMessage(m){
          if(m.type==='asset')readAsset(m.name).then(data=>receive({data:{type:'asset',id:m.id,data}}))
             .catch(e=>receive({data:{type:'asset',id:m.id,error:e.message}}));
          else if(m.type==='scene'||m.type==='error')events.push(m.message);
        },addEventListener(t,fn){window.receive=fn;}}};""")
        p.goto((media/'index.html').as_uri()+'?robomostSession=demo&robomostLanguage=ru')
        state=dict(desktopProject=project(profile,board),desktopWaterOnly=True,
            desktopLibrary={}, desktopComponents=dict(aquarobots=True,ev3=True,e6=True,uno=True,lego=True,zmrobo=True,arduino=True))
        try:
            p.evaluate("state=>receive({data:{type:'boot',state}})",state)
            check(p,profile,board)
            profile,board=cases[(n+1)%3]
            msg=dict(kind="desktopLoadProject",state=project(profile,board,True),waterOnly=True,requestId=42)
            p.evaluate("message=>receive({data:{type:'scene', message}})",msg)
            wait_until(p, "events.some(e=>e.kind==='desktopProjectRestored'&&e.requestId===42&&e.success)",timeout=20000)
            check(p,profile,board)
            assert not errors,errors[:2]
        except Exception:
            print(errors[:3],p.evaluate('JSON.stringify(events.slice(-3)).slice(-600)'),p.locator('#loading').text_content(timeout=1000))
            raise
        p.close()
    browser.close()
