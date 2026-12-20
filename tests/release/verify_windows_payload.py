"""Reconcile extracted NSIS files with the release plan and pinned Ed25519 key."""
import base64,hashlib,json,sys
from pathlib import Path
plan,tree,public=map(Path,sys.argv[1:])
def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
raw=json.loads(plan.read_bytes())
assert raw['schema']==1 and raw['version']=='1.1.1' and raw['platform']=='windows-x86_64'
assert raw['selectionMask']==65528 and raw['modules']['roboforma']==32768
pk=public.read_bytes().strip()
assert len(base64.b64decode(pk,validate=True))==32
print('Ed25519 public key SHA-256',hashlib.sha256(base64.b64decode(pk)).hexdigest())
index={}
seen=set()
for entry in raw['files']:
    module,path=entry['module'],entry['path']
    assert module=='core' or module in raw['modules']
    assert path.casefold() not in seen and '..' not in Path(path).parts and not Path(path).is_absolute()
    seen.add(path.casefold())
    assert Path(path).name.casefold() not in {'public.key','private.key','distribution-manifest.json'}
    if (tree/'modules').is_dir():
        f=tree/'modules'/module/path
    else:f=tree/path
    assert f.is_file() and not f.is_symlink() and f.stat().st_size==entry['size'] and sha(f)==entry['sha256'],path
    index[path]=f
if not (tree/'modules').is_dir():
    assert (tree/'$PLUGINSDIR/ComponentPlan.json').read_bytes()==plan.read_bytes()
    remaining={p.relative_to(tree).as_posix() for p in tree.rglob('*') if p.is_file() and '$PLUGINSDIR' not in p.parts}-set(index)
    assert remaining.issubset({'Uninstall.exe','uninstall.exe'}),remaining
for name in ['RoboMost.exe','RoboMostUpdate.exe','RoboMostMaintenance.exe']:
    b=index[name].read_bytes()
    off=int.from_bytes(b[60:64],'little')
    assert b[:2]==b'MZ' and b[off:off+6]==b'PE\x00\x00\x64\x86'
    if name!='RoboMostMaintenance.exe':assert pk in b
    print(name,sha(index[name]))
exe=index["RoboMost.exe"].read_bytes()
assert raw["version"].encode("utf-16le") in exe
assert b"IRVmetzfcKGCKg" not in exe and "IRVmetzfcKGCKg".encode("utf-16le") not in exe
assert "RoboMost разработан с помощью искусственного интеллекта".encode() in exe
for k in ["runtime/zmrobo/simulator/scan_frames.py","runtime/zmrobo3d/simulator/timed_frames.py","runtime/zmrobo3d/simulator/state_scan.py"]:
    assert k in index
changes=json.loads(index["resources/home/changelog.json"].read_bytes())
assert [r['version'] for r in changes[:2]]==['1.1.1','1.1.0']
assert "телефоне" in changes[1]["ru"][4]
print('Files verified',len(index),'bytes',sum(t['size'] for t in raw['files']))
