"""Stage the installed 1.0.0 desktop patch. Arguments are plan, build dir, new stage and output plan."""
from pathlib import Path
import hashlib,json,shutil,sys
plan,build,stage,out=map(Path,sys.argv[1:])
src=Path(__file__).resolve().parents[2]
current=json.loads(plan.read_bytes())
def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
prior='13f52d21aa2caa9221b3aafbe774321b9788be2cf42c37ed2f173ee135becb34'
rows={r['path']:r for r in current['files']}
assert rows['RoboMost.exe']['sha256']==prior
stage.mkdir(exist_ok=False)
names=['RoboMost.exe','resources/simulator3d/app.js','runtime/zmrobo/simulator/robot_worker.py']
names+=['resources/simulator3d/maze-central/robot.json', 'runtime/zmrobo3d/simulator/catalog/assembly-profiles/maze-central.json']
names+=['runtime/zmrobo3d/simulator3d/media/physics.cjs']
names+=['resources/i18n/'+i for i in ['en.json','be.json','kk.json','zh-Hans.json','web-catalog.js']]
for name in names:
    origin=build/name if name=='RoboMost.exe' else src/name
    dest=stage/'payload/core'/name
    dest.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(origin,dest)
    digest=sha(dest)
    assert digest!=rows[name]['sha256'],name
    rows[name].update(sha256=digest,size=dest.stat().st_size)
out.write_text(json.dumps(current,ensure_ascii=False,separators=(',',':'))+'\n')
(stage/'version.h').write_text('#define BASE_SHA "'+prior+'"\n#define NEW_SHA "'+sha(build/'RoboMost.exe')+'"\n')
