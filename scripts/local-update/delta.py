"""Generate a small, compiled-in allowlist from the last trusted full ComponentPlan.
A package may omit the prior plan. Unsupported changes keep the cumulative route.
Usage: python3 delta.py STAGE [OLD_COMPONENT_PLAN]
"""
from pathlib import Path
import hashlib, json, sys

def compact(v):
    return json.dumps(v,ensure_ascii=False,separators=(',',':'))

def describe(stage, source):
    old=json.loads(source.read_bytes())
    files=old.pop('files')
    old.pop('packages',None)
    lines=(stage/'install.tsv').read_text(encoding='utf-8').splitlines()
    current=json.loads(lines[0]+'}')
    timing='--timing' in sys.argv
    added='runtime/zmrobo/simulator/control_scan.py'
    if timing and len(lines)==2+len(files):
        position=next(i for i,row in enumerate(lines[1:]) if row.split('\t')[3]==added)
        files.insert(position,{'path':added,'module':'zmrobo','sha256':''})
    if old!=current or len(lines)!=1+len(files):
        return None
    diff=[]
    for a,line in zip(files,lines[1:]):
        b=json.loads(line.split('\t',4)[-1])
        if a['path']!=b['path'] or a['module']!=b['module']: return None
        if a==b: continue
        path=b['path']
        # Only app/UI updates qualify for skipping compiler preparation.
        allowed=(b['module']=='core' and (path=='RoboMost.exe' or path.startswith('resources/i18n/')))
        if '--simulation-only' in sys.argv:
            allowed=allowed or (path,b['module']) in [('RoboMost.exe','core'),('resources/simulator3d/app.js','spatial'),
                                         ('runtime/zmrobo/simulator/robot_worker.py','zmrobo'),
                                         ('runtime/zmrobo3d/simulator3d/media/physics.cjs', 'node'),
                                         ('resources/simulator3d/maze-central/robot.json', 'models_e6'),
                                         ('runtime/zmrobo3d/simulator/catalog/assembly-profiles/maze-central.json', 'spatial')]
        if timing:
            allowed=allowed or (path,b['module'])==('runtime/zmrobo/e6c/simulator.py','e6_c')
            allowed=allowed or (path,b['module']) in {
                ('resources/simulator3d/big-travel-e6/robot.glb','models_e6'),
                ('resources/simulator3d/robot-previews/big-travel-e6.png','models_e6'),
                ('runtime/zmrobo3d/simulator/multi_runner.py','spatial'),
                ('resources/simulator3d/app.js','spatial'),
                ('runtime/zmrobo3d/simulator3d/media/physics.cjs','node'),
                ('runtime/zmrobo/simulator/runner.py','zmrobo'),
                ('runtime/zmrobo/simulator/robot_worker.py','zmrobo'),
                ('runtime/zmrobo3d/simulator/runner.py','spatial'),
                ('runtime/zmrobo3d/simulator/robot_worker.py','spatial'),
                (added,'zmrobo')}
        if not allowed:
            return None
        for row in (a,b):
            if timing and row is a and path==added and not row['sha256']: continue
            if len(bytes.fromhex(row['sha256']))!=32: raise ValueError('Bad SHA-256')
        data=(stage/'payload/core'/path).read_bytes()
        if len(data)!=b['size'] or hashlib.sha256(data).hexdigest()!=b['sha256']:
            raise ValueError('Stage does not match index for '+path)
        diff.append([path,a['sha256'],b['sha256'],compact(a) if a['sha256'] else '',compact(b),
                     current['modules'].get(b['module'],0),current['requires'].get(b['module'],0)])
    if not any(row[0]=='RoboMost.exe' for row in diff): return None
    # PowerShell and the local updater serialize the same metadata in two orders.
    ps={'schema':old['schema'],'selectedMask':0}
    for key in ['selectionMask','modules','requires','version','installerRevision','platform']:
        ps[key]=old[key]
    prefix,tail=compact(ps)[:-1].split('"selectedMask":0,')
    return diff,prefix+'"selectedMask":',','+tail+',"files":['

def main():
    stage=Path(sys.argv[1])
    spec=describe(stage,Path(sys.argv[2])) if len(sys.argv)>2 else None
    changes,start,end=spec if spec else ([], '', '')
    with (stage/'delta.h').open('w',encoding='utf-8',newline='\n') as f:
        print('// Generated from trusted build inputs. Do not edit.',file=f)
        print('inline const std::string psStart='+compact(start)+', psEnd='+compact(end)+';',file=f)
        print('inline const std::vector<Change> delta={',file=f)
        for row in changes:
            print('    {'+','.join(map(compact,row))+'},',file=f)
        print('};',file=f)
    print('Eligible changes:',len(changes))
if __name__=='__main__': main()
