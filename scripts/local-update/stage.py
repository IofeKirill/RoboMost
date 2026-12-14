"""Build the payload from the unpacked 0.8.1 Windows setup, the 1.0.0 build and Arm GNU 10.3."""
from pathlib import Path
import sys, shutil, zipfile, json, hashlib, os
base, build, archive, out = [Path(arg).resolve() for arg in sys.argv[1:]]
src = Path(__file__).resolve().parents[2]
plan = json.loads((base/'$PLUGINSDIR/ComponentPlan.json').read_bytes())
assert plan['version'].startswith('0.8.1')
def digest(f):
    return hashlib.sha256(f.read_bytes()).hexdigest()
def put(source, target):
    target.parent.mkdir(parents=True,exist_ok=True)
    if target.exists():
        target.unlink()
    try:
        os.link(source, target)
    except OSError:
        shutil.copyfile(source, target)
def tree(source, target):
    for f in source.rglob('*'):
        if f.is_file() and f.suffix != '.pyc' and '__pycache__' not in f.parts:
            put(f,target/f.relative_to(source))
def changed(path):
    return path.startswith(('resources/blocks/', 'resources/i18n/', 'resources/home/', 'runtime/zmrobo/e6c/',
                            'runtime/zmrobo/transport/', 'runtime/zmrobo3d/simulator3d/', 'runtime/zmrobo3d/simulator/'))
payload = out/'payload'
if payload.exists():
    raise ValueError('Specify a new staging directory')
for row in plan['files']:
    name=row['path']
    if name.startswith(('toolchains/desktop/', 'toolchains/e6/')) or name=='RoboMost.exe':
        assert digest(base/name)==row['sha256'],name
    if changed(name) and (src/name).is_file() and digest(src/name)!=row['sha256']:
        segment={'core':'core','spatial':'spatial','e6_c':'zm','zmrobo':'zm'}[row['module']]
        put(src/name,payload/segment/name)
assert (build/'robomost-stable.ready').is_file()
for name in ['RoboMost.exe','RoboMostUpdate.exe','RoboMostMaintenance.exe']:
    put(build/name,payload/'core'/name)
put(src/'licenses/libsodium.txt',payload/'core/licenses/libsodium.txt')
put(src/'runtime/zmrobo/e6c/play.py',payload/'zm/runtime/zmrobo/e6c/play.py')
tree(src/'runtime/zmrobo/e6c/boards',payload/'zm/runtime/zmrobo/e6c/boards')
tree(src/'runtime/zmrobo/e6c/sdk',payload/'legacy/runtime/zmrobo/e6c/sdk')
put(src/'runtime/zmrobo/e6c/EXTENSION-LICENSE.md',payload/'legacy/runtime/zmrobo/e6c/EXTENSION-LICENSE.md')
tree(base/'toolchains/e6',payload/'arm/toolchains/e6')
tree(base/'toolchains/desktop',payload/'host/toolchains/desktop')
with zipfile.ZipFile(archive) as z:
    for item in z.infolist():
        if item.is_dir() or '/' not in item.filename: continue
        rel=item.filename.split('/',1)[1]
        if '..' in Path(rel).parts or Path(rel).is_absolute(): raise ValueError(rel)
        if rel.startswith(('lib/gcc/arm-none-eabi/10.3.1/cc1plus.exe', 'arm-none-eabi/include/c++/',
                           'arm-none-eabi/lib/thumb/v7e-m+dp/hard/', 'lib/gcc/arm-none-eabi/10.3.1/thumb/v7e-m+dp/hard/')):
            dest=payload/'zm/toolchains/e6'/rel
            dest.parent.mkdir(parents=True,exist_ok=True)
            dest.write_bytes(z.read(item))
for f in ['zm/toolchains/e6/lib/gcc/arm-none-eabi/10.3.1/cc1plus.exe',
          'zm/toolchains/e6/arm-none-eabi/lib/thumb/v7e-m+dp/hard/libc_nano.a',
          'zm/toolchains/e6/lib/gcc/arm-none-eabi/10.3.1/thumb/v7e-m+dp/hard/libgcc.a',
          'core/resources/blocks/ev3-diagram.js','zm/runtime/zmrobo/transport/remembered_bluetooth.py',
          'core/resources/i18n/kk.json','spatial/runtime/zmrobo3d/simulator3d/extension.js']:
    assert (payload/f).is_file(), f
put(src/'scripts/prepare-desktop-runtime.ps1',out/'prepare.ps1')
(out/'version.h').write_text('#define BASE_SHA "' + digest(base/'RoboMost.exe')+'"\n#define NEW_SHA "'+digest(build/'RoboMost.exe')+'"\n')
for segment in payload.iterdir():
    print(segment.name,sum(f.is_file() for f in segment.rglob('*')))
