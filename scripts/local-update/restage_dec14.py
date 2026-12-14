"""Use the extracted Dec 13 payload, stable x64 build and a new stage folder."""
from pathlib import Path
import hashlib, shutil, sys
src = Path(__file__).resolve().parents[2]
previous, build, out = [Path(arg).resolve() for arg in sys.argv[1:]]
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
original = 'bf1022fb8ef57f575c4ff25930c69f5bf29ffd64f32fe10d9cc9ae4a0f975c95'
if sha(previous/'core/RoboMost.exe') != 'a5a220ab16ccc80ebddc5b8e85367ec02c51ceb2b06f162add900cae6ccb3837':
    raise ValueError('Incorrect Windows payload')
if any(p.is_symlink() for p in previous.rglob('*')):
    raise ValueError('Unexpected links in payload')
payload = out/'payload'
shutil.copytree(previous, payload)
core = payload/'core'
assert (build/'robomost-stable.ready').exists()
for name in ['RoboMost.exe','RoboMostUpdate.exe','RoboMostMaintenance.exe']:
    shutil.copyfile(build/name,core/name)
(core/'licenses').mkdir(exist_ok=True)
shutil.copyfile(src/'licenses/libsodium.txt',core/'licenses/libsodium.txt')
for name in ['en.json','zh-Hans.json','kk.json','be.json','web-catalog.js']:
    path = Path('resources/i18n')/name
    shutil.copyfile(src/path, core/path)
for group in ['core', 'spatial','zm','legacy']:
    for path in (payload/group).rglob('*'):
        if not path.is_file(): continue
        rel = path.relative_to(payload/group)
        if rel.parts[0] in ('runtime','resources') and (src/rel).is_file() and sha(path) != sha(src/rel):
            raise ValueError('Different source for '+str(rel))
shutil.copyfile(src/'scripts/prepare-desktop-runtime.ps1',out/'prepare.ps1')
(out/'version.h').write_text('#define BASE_SHA "'+original+'"\n#define NEW_SHA "'+sha(core/'RoboMost.exe')+'"\n')
print(sum(f.is_file() for f in payload.rglob('*')),sha(core/'RoboMost.exe'))
