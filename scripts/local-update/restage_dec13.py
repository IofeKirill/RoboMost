"""Re-use the verified E6 Play cumulative payload, with the current binary and resources.

Usage: python restage_dec13.py previous-payload-dir windows-build-dir new-stage-dir
Use 7-Zip to extract the payload from the E6 Play update.
Check the original update SHA-256 before extraction:
55233e087286184695322f636f29de27b76081fd9d64a1dbc19ec997c13e477f.
For a build from a full Windows distribution and ARM toolchains use stage.py.
"""
from pathlib import Path
import hashlib, shutil, sys
src = Path(__file__).resolve().parents[2]
previous, build, out = [Path(arg).resolve() for arg in sys.argv[1:]]
def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
original = 'bf1022fb8ef57f575c4ff25930c69f5bf29ffd64f32fe10d9cc9ae4a0f975c95'
if sha(previous/'core/RoboMost.exe') != '9de9c03df3b718d892c22485ff1c697b7c94277d1baa6ce106862b8921371533':
    raise ValueError('Incorrect Windows payload')
if any(p.is_symlink() for p in previous.rglob('*')):
    raise ValueError('Unexpected links in payload')
payload = out/'payload'
shutil.copytree(previous, payload)
core = payload/'core'
shutil.copyfile(build/'RoboMost.exe',core/'RoboMost.exe')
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
