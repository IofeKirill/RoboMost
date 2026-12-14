"""Insert a speed variable in a real SPIKE editor and verify generated Python after reloading."""
from pathlib import Path
import os
from playwright.sync_api import sync_playwright

url = (Path(__file__).resolve().parents[2] / "resources/blocks/spike.html").as_uri()
with sync_playwright() as pw:
    browser = pw.chromium.launch(executable_path=os.environ.get("CHROMIUM"),
                                 args=["--disable-dev-shm-usage","--disable-gpu"])
    for lang in ["ru","en","be","kk","zh-Hans"]:
        for dark in [True,False]:
            p = browser.new_page(viewport={"width":1366,"height":768})
            p.set_default_timeout(5000)
            errors = []
            p.on("pageerror", lambda e: errors.append(e.stack))
            p.add_init_script('window.events=[];window.chrome={webview:{postMessage(m){events.push(structuredClone(m))},addEventListener(t,fn){window.receive=fn;}}};')
            p.goto(url + '?robomostSession=demo&robomostLanguage=' + lang)
            assert not errors, errors[:2]
            p.evaluate("""dark=>receive({data:{type:'initialize', robot:{controller:'SPIKE',platform:'ev3'},
              project:RoboMostEditor.project(),revision:'1',dark}})""",dark)
            p.evaluate("newVariable('')")
            p.fill("#promptValue","lm")
            p.press("#promptValue","Enter")
            p.wait_for_function("workspace.getAllVariables().some(v=>v.name==='lm')")
            result=p.evaluate("""() => {
              const ws=RoboMostEditor.workspace;
              const start=ws.getAllBlocks().find(b=>b.type==='rc_start');
              const motor=ws.newBlock('spike_motor_run');
              motor.initSvg();motor.render();motor.setFieldValue('port.B','PORT');
              const id=ws.getAllVariables().find(v=>v.name==='lm').getId();
              const xml=Blockly.Xml.textToDom('<xml><block type="data_variable"><field name="VARIABLE">lm</field></block></xml>');
              xml.querySelector('field').setAttribute('id',id);
              const v=Blockly.Xml.domToBlock(xml.firstChild,ws);
              start.nextConnection.connect(motor.previousConnection);
              const socket=motor.getInput('VELOCITY').connection;
              socket.connect(v.outputConnection);
              if(socket.targetBlock()!==v)throw Error('Variable not accepted');
              const first=RoboMostEditor.compile();
              RoboMostEditor.load(RoboMostEditor.project());
              return [first,RoboMostEditor.compile()];
            }""")
            assert not errors,errors[:2]
            for generated in result:
                assert not generated["errors"] and "motor.run(port.B, int(lm))" in generated["code"],str(generated)[:480]
            print(lang, 'dark' if dark else 'light', 'OK',flush=True)
            p.close()
    browser.close()
