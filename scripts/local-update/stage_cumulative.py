"""Combine the last cumulative installer payload and the desktop simulation fixes.
Run with: PREVIOUS_STAGE PHYSICS_STAGE PHYSICS_PLAN OUTPUT_STAGE
The output shares immutable build artifacts with inputs on the same volume.
"""
from pathlib import Path
import hashlib, json, os, shutil, sys

def sha(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()

def link_or_copy(a,b):
    b.parent.mkdir(parents=True,exist_ok=True)
    try: os.link(a,b)
    except OSError: shutil.copyfile(a,b)

previous,fix,plan,stage=map(Path,sys.argv[1:])
meta=json.loads(plan.read_bytes())
records={r['path']:r for r in meta['files']}
base='bf1022fb8ef57f575c4ff25930c69f5bf29ffd64f32fe10d9cc9ae4a0f975c95'
prior='13f52d21aa2caa9221b3aafbe774321b9788be2cf42c37ed2f173ee135becb34'
if meta['version']!='1.0.0' or meta['platform']!='windows-x86_64' or sha(previous/'payload/core/RoboMost.exe')!=prior:
    raise ValueError('Unexpected input')
if any(p.is_symlink() for root in (previous,fix) for p in root.rglob('*')):
    raise ValueError('Symbolic link in build input')
parts={'core','zm','host','legacy','arm','spatial'}
if {p.name for p in (previous/'payload').iterdir()}!=parts:
    raise ValueError('Missing cumulative payload groups')
files={}
for root in (previous,fix):
    for group in (root/'payload').iterdir():
        for path in group.rglob('*'):
            if not path.is_file(): continue
            name=path.relative_to(group).as_posix()
            if name in files and (root!=fix or group.name!='core' or files[name][0]!='core'):
                raise ValueError('Duplicate payload path '+name)
            files[name]=(group.name,path)
stage.mkdir(exist_ok=False)
for name,(group,path) in sorted(files.items()):
    row=records[name]
    if path.stat().st_size!=row['size'] or sha(path)!=row['sha256']:
        raise ValueError('Incorrect payload file '+name)
    link_or_copy(path,stage/'payload'/group/name)
shutil.copyfile(previous/'prepare.ps1',stage/'prepare.ps1')
(stage/'version.h').write_text('#define BASE_SHA "'+base+'"\n#define NEW_SHA "'+records["RoboMost.exe"]["sha256"]+'"\n')
print(len(files),'validated files')
