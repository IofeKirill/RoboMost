"""Restage Update_54-64. Usage: stage_local65.py previousStage Local9ComponentPlan.json win newStage"""
from pathlib import Path
import hashlib,json,sys,shutil
previous,baseline,build,stage=map(Path,sys.argv[1:])
src=Path(__file__).resolve().parents[2]
def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
prior='22a9ecf3af1c3c51f02e5c411c5128731156e50c7ef6f413cef2abae76b7f01d'
first='bf1022fb8ef57f575c4ff25930c69f5bf29ffd64f32fe10d9cc9ae4a0f975c95'
plan=json.loads(baseline.read_bytes())
records={r['path']:r for r in plan['files']}
assert records['RoboMost.exe']['sha256']==prior
paths=['resources/simulator3d/big-travel-e6/robot.glb','resources/simulator3d/robot-previews/big-travel-e6.png',
       'runtime/zmrobo/simulator/runner.py','runtime/zmrobo3d/simulator/runner.py','runtime/zmrobo3d/simulator/multi_runner.py',
       'RoboMost.exe','resources/simulator3d/app.js','runtime/zmrobo3d/simulator3d/media/physics.cjs',
       'runtime/zmrobo/e6c/simulator.py','runtime/zmrobo/simulator/robot_worker.py','runtime/zmrobo3d/simulator/robot_worker.py']
stage.mkdir(exist_ok=False)
found=set()
for group in (previous/'payload').iterdir():
    for item in group.rglob('*'):
        if item.is_symlink():raise ValueError(item)
        if not item.is_file():continue
        rel=item.relative_to(group).as_posix()
        if sha(item)!=records[rel]['sha256'] or rel in found:raise ValueError(rel)
        found.add(rel)
        if rel in paths:continue
        dest=stage/'payload'/group.name/rel
        dest.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(item,dest)
# New cumulative payloads may also replace assets originally installed by the full installer.
assert set(paths)<=set(records) and (set(paths)-found)<={
    'resources/simulator3d/big-travel-e6/robot.glb','resources/simulator3d/robot-previews/big-travel-e6.png',
    'runtime/zmrobo3d/simulator/multi_runner.py'}
shutil.copyfile(previous/'prepare.ps1',stage/'prepare.ps1')
for name in paths:
    origin=(build if name=='RoboMost.exe' else src)/name
    dest=stage/'payload/core'/name
    dest.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(origin,dest)
    if sha(dest)==records[name]['sha256']:raise ValueError('Expected changed '+name)
    records[name].update(size=dest.stat().st_size,sha256=sha(dest))
(stage.parent/'ComponentPlan.json').write_text(json.dumps(plan,ensure_ascii=False,separators=(',',':'))+'\n')
(stage/'version.h').write_text('#define BASE_SHA "'+first+'"\n#define NEW_SHA "'+records["RoboMost.exe"]["sha256"]+'"\n')
print(len(plan['files']),'files in target plan,',len(paths),'changes')
