"""Install the shared v7 generator in the existing offline WebView and worker bundles."""
from pathlib import Path
import re
root=Path(__file__).resolve().parents[2]
here=Path(__file__).parent
def section(label,s):return '// Begin rally7 '+label+'\n'+s.rstrip()+'\n// End rally7 '+label+'\n'
for js in (root/'resources/simulator3d/app.js',root/'runtime/zmrobo3d/simulator3d/media/physics.cjs'):
    web=js.suffix=='.js'
    s=js.read_text()
    if '// Begin rally7 core' not in s:
        def before(p,text):
            global s
            assert p in s,p
            s=s.replace(p,text+p,1)
        before('function terrainHull(spec) {',section('core',''))
        before('if (spec.kind === "platform") return { vertices:', 'if(spec.kind==="hill" && spec.bump)return rallyBumpHull(x,y,z);\n    ')
        before('return base + (spec.kind === "platform"', 'if(spec.kind==="hill" && spec.bump)return base + height*(1-(2*u/length)**2);\n    ')
        arg='scene2' if web else 'scene'
        before('const presetId = '+arg+'.id || '+arg+'.fieldProfile?.id, family =', '''if (/^rally(Circle|Eight|Hard|Extreme)$/.test(SC.id) && (SC.rallyV7 || SC.rallySource === 7))
      return validateField(rallyV7(SC.id,SC.seed??1,SC.rallyV7 || {}));
    '''.replace('SC',arg))
        if web:
            before('    const cameraFields = document.createElement("optgroup");',section('controls',''))
            s=s.replace('new Set(["mazeBeginner", "mazeReturn", "ringMacro",','new Set(["rallyCircle","rallyEight","rallyHard","rallyExtreme","mazeBeginner", "mazeReturn", "ringMacro",',1)
            before('      if (variant.hidden !== !mutable)', '      syncRally(getData(),disabled);\n')
            before('      void commit(fieldFrom2D(generateCourse(d.presetId, seed2)));','''      if(d.presetId.startsWith("rally")){
        void commit(validateField(rallyV7(d.presetId,seed2,rallySelection())));
        return;
      }
''')
            s=s.replace('const data = preset ? fieldFrom2D(preset) : value === "vision-practice"', '''const data = preset?.family==="rally" ? validateField(rallyV7(value,Math.floor(Math.random()*4294967296),rallySelection())) : preset ? fieldFrom2D(preset) : value === "vision-practice"''')
            s=s.replace('if (alreadySelected || await commit(data)) {','if (alreadySelected && preset?.family!=="rally" || await commit(data)) {')
            s=s.replace('back = projection + (rally ? lineClearance(field2, start) : 0)','back = projection + (rally && field2.rally?.stage!=="final" ? lineClearance(field2, start) : 0)')
            s=s.replace('const start = freeStart(definition, obstacles, { x: desired[0], z: desired[1] }, desired[2]);','''const finalGrid = data.rally?.stage==="final" && next.length<6;
        if(data.rally?.stage==="final" && !finalGrid)return false;
        const start = finalGrid ? [-data.rally.sign*next.length*.5,data.rally.sign*(next.length%2?1:-1)*data.rally.width*.24,data.start[2]] : freeStart(definition, obstacles, { x: desired[0], z: desired[1] }, desired[2]);''')
            s=s.replace('data.starts.push(start);\n        data.manualStarts.push(true);','data.starts.push(start);\n        data.manualStarts.push(!finalGrid);')
    source=(here/'course.js').read_text().split('if(typeof module')[0]+'\n'+(here/'bump.js').read_text()
    for label,content in [('core',source)]+([('controls',(here/'controls.js').read_text())] if web else []):
        s,count=re.subn(r'// Begin rally7 '+label+r'\n.*?// End rally7 '+label+r'\n',lambda _:section(label,content),s,flags=re.S)
        assert count==1
    js.write_text(s)
import json,subprocess
fields=root/'resources/fields'
generator=fields/'rally-v7.cjs'
generator.write_text(source+'\n'+(here/'native.js').read_text())
subprocess.run(['node',str(here/'variants.cjs')],check=True)
