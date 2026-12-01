"""Update RoboMost additions to the shipped, readable 3D simulator bundles.

The mechanical and CAD descriptions remain in resources/simulator3d/<id>.
Run this after rebuilding a model, or when replacing the upstream bundles.
"""

import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
MEDIA = ROOT / 'resources/simulator3d'
MODELS = {
    'klann-e6': 'Шагающие',
    'mecanum-camera': 'Меканум',
    'camera-e6-forward': 'С камерой',
    'camera-e6-down': 'С камерой',
    'camera-m6-forward': 'С камерой',
    'camera-m6-down': 'С камерой',
    'camera-e7-1743-forward': 'С камерой',
    'camera-e7-1743-down': 'С камерой',
    'camera-e7-1756-forward': 'С камерой',
    'camera-e7-1756-down': 'С камерой',
}
DESCRIPTORS = 'RoboMost custom robot descriptors'
ENTRIES = 'RoboMost custom robot registry'


def section(label, lines, indent):
    return '\n'.join([f'{indent}// BEGIN {label}', *[indent + line for line in lines], f'{indent}// END {label}', ''])


def update(path, assets):
    source = path.read_text(encoding='utf-8')
    for label in (DESCRIPTORS, ENTRIES):
        pattern = r'(?m)^[ \t]*// BEGIN ' + label + r'\n.*?^[ \t]*// END ' + label + r'\n'
        source = re.sub(pattern, '', source, flags=re.S)
    registry = re.search(r'(?m)^([ \t]*)var PROFILES = \{\n', source)
    if registry is None:
        raise ValueError(f'Cannot locate profiles registry in {path}')
    indent = registry[1]
    descriptions, entries = [], []
    for model, group in MODELS.items():
        definition = json.loads((MEDIA / model / 'robot.json').read_text(encoding='utf-8'))
        compact = json.dumps(definition, ensure_ascii=False, separators=(',', ':'))
        var = model.replace('-', '_') + '_robomost'
        descriptions.append(f'var {var} = {compact};')
        asset = f', asset: "{model}/robot.glb"' if assets else ''
        entries.append(f'"{model}": {{ ...{var}, group: "{group}", geometry: {var}, '
                       f'bodySize: {var}.footprintMm[0]{asset} }},')
    source = (source[:registry.start()] + section(DESCRIPTORS, descriptions, indent) + registry[0]
              + section(ENTRIES, entries, indent + '  ') + source[registry.end():])
    path.write_text(source, encoding='utf-8')


if __name__ == '__main__':
    update(MEDIA / 'app.js', assets=True)
    update(ROOT / 'runtime/zmrobo3d/simulator3d/media/physics.cjs', assets=True)
