"""Restage the cumulative Windows update from the Dec 14 desktop baseline.
Arguments: previous extracted payload, prior full ComponentPlan.json,
stable Windows build directory, new stage directory, new ComponentPlan.json.
"""
from pathlib import Path
import hashlib, json, shutil, sys

src = Path(__file__).resolve().parents[2]
previous, prior_plan, build, out, new_plan = [Path(arg).resolve() for arg in sys.argv[1:]]
baseline = 'bf1022fb8ef57f575c4ff25930c69f5bf29ffd64f32fe10d9cc9ae4a0f975c95'
dec14 = '009d0d04dbcdb87e33947b58a23748d6277111ddef4778bea7aaef422a5680c2'

def sha(path):
    with path.open('rb') as handle:
        return hashlib.file_digest(handle, 'sha256').hexdigest()

if sha(previous/'core/RoboMost.exe') != dec14:
    raise ValueError('Incorrect Windows payload')
if any(p.is_symlink() for p in previous.rglob('*')):
    raise ValueError('Unexpected links in payload')
if not (build/'robomost-stable.ready').is_file():
    raise ValueError('Use a stable build with the owner public key')
plan = json.loads(prior_plan.read_bytes())
records = {row['path']: row for row in plan['files']}
if records['RoboMost.exe']['sha256'] != dec14 or plan['version']!='1.0.0':
    raise ValueError('Incorrect Windows plan')
payload = out/'payload'
shutil.copytree(previous, payload)
core = payload/'core'
replacements = {'RoboMost.exe':build/'RoboMost.exe'}
for name in ['en.json','zh-Hans.json','kk.json','be.json','web-catalog.js']:
    path = 'resources/i18n/'+name
    replacements[path] = src/path
for path, source in replacements.items():
    record = records[path]
    if record['module']!='core' or sha(core/path) != record['sha256']:
        raise ValueError('Wrong baseline for '+path)
    shutil.copyfile(source, core/path)
    record.update(size=source.stat().st_size, sha256=sha(core/path))
for group in ['core', 'spatial','zm','legacy']:
    for path in (payload/group).rglob('*'):
        if not path.is_file(): continue
        rel = path.relative_to(payload/group)
        if rel.parts[0] in ('runtime','resources') and (src/rel).is_file() and sha(path) != sha(src/rel):
            raise ValueError('Different source for '+str(rel))
for name in ['RoboMostMaintenance.exe','RoboMostUpdate.exe']:
    if sha(core/name) != records[name]['sha256']:
        raise ValueError('Unexpected service binary '+name)
shutil.copyfile(src/'scripts/prepare-desktop-runtime.ps1',out/'prepare.ps1')
(out/'version.h').write_text('#define BASE_SHA "'+baseline+'"\n#define NEW_SHA "'+sha(core/'RoboMost.exe')+'"\n')
new_plan.write_text(json.dumps(plan,ensure_ascii=False,separators=(',',':')),encoding='utf8')
print(sum(f.is_file() for f in payload.rglob('*')),sha(core/'RoboMost.exe'))
