"""Reconstruct the clean payload using only verified 0.8.1 release files and the cumulative patch."""
from pathlib import Path
import json,re,hashlib,os,sys,shutil
base,stage,tree=map(Path,sys.argv[1:])
src=Path(__file__).resolve().parents[2]
obsolete=set(re.findall(r'\{"(.*?)", "(.*?)"\}',(src/'src/app/ObsoleteInstallationFiles.inc').read_text()))
def put(f,p):
    dest=tree/p
    dest.parent.mkdir(exist_ok=True,parents=True)
    if dest.exists():dest.unlink()
    if p.endswith('.exe') and p.startswith('RoboMost') or p=='licenses/libsodium.txt':
        shutil.copyfile(f,dest)
    else:
        try:os.link(f,dest)
        except OSError:shutil.copyfile(f,dest)
for row in json.loads((base/'$PLUGINSDIR/ComponentPlan.json').read_text()).get('files'):
    p=row['path']
    if (p,row['sha256']) in obsolete:continue
    with open(base/p,'rb') as f:assert hashlib.file_digest(f,'sha256').hexdigest()==row['sha256'],p
    put(base/p,p)
for group in sorted((stage/'payload').iterdir()):
    for f in group.rglob('*'):
        if f.is_file():put(f,f.relative_to(group).as_posix())
