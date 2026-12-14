"""Upgrade a verified Update_Complete stage and its ComponentPlan.
Arguments: previous stage, previous plan, Windows build directory, new stage.
"""
from pathlib import Path
import hashlib,json,os,shutil,sys

previous,baseline,build,stage=map(Path,sys.argv[1:])
src=Path(__file__).resolve().parents[2]
def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
prior='36d38ed8bb354e8de24f07c1bf18ea8c97291b8436f5f1dca1f86da202ccc8b2'
first='bf1022fb8ef57f575c4ff25930c69f5bf29ffd64f32fe10d9cc9ae4a0f975c95'
plan=json.loads(baseline.read_bytes())
records={r['path']:r for r in plan['files']}
if records['RoboMost.exe']['sha256']!=prior or sha(previous/'payload/core/RoboMost.exe')!=prior:
    raise ValueError('Expected the Update_Complete baseline')
paths=['RoboMost.exe','resources/simulator3d/app.js','runtime/zmrobo3d/simulator3d/media/physics.cjs']
paths+=['runtime/'+kind+'/simulator/'+file for kind in ('zmrobo','zmrobo3d') for file in ('robot_worker.py','runner.py')]
helper='runtime/zmrobo/simulator/control_scan.py'
records[helper]={'path':helper,'size':0,'sha256':'','module':'zmrobo'}
pos=next(i for i,r in enumerate(plan['files']) if r['path']=='runtime/zmrobo/simulator/controller_display.py')
plan['files'].insert(pos,records[helper])
paths.append(helper)
stage.mkdir(exist_ok=False)
for group in (previous/'payload').iterdir():
    for srcfile in group.rglob('*'):
        if srcfile.is_symlink():raise ValueError(srcfile)
        if not srcfile.is_file():continue
        rel=srcfile.relative_to(group).as_posix()
        if sha(srcfile)!=records[rel]['sha256']:raise ValueError(rel)
        if rel in paths:continue
        dest=stage/'payload'/group.name/rel
        dest.parent.mkdir(parents=True,exist_ok=True)
        try:os.link(srcfile,dest)
        except OSError:shutil.copyfile(srcfile,dest)
for name in paths:
    origin=(build if name=='RoboMost.exe' else src)/name
    dest=stage/'payload/core'/name
    dest.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(origin,dest)
    if sha(dest)==records[name]['sha256']:raise ValueError('Expected changed '+name)
    records[name].update(size=dest.stat().st_size,sha256=sha(dest))
shutil.copyfile(previous/'prepare.ps1',stage/'prepare.ps1')
(stage.parent/'ComponentPlan.json').write_text(json.dumps(plan,ensure_ascii=False,separators=(',',':'))+'\n')
(stage/'version.h').write_text('#define BASE_SHA "'+first+'"\n#define NEW_SHA "'+records["RoboMost.exe"]["sha256"]+'"\n')
print(len(plan['files']),'files in target plan,',len(paths),'changes')
