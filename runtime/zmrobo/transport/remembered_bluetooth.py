"""Remember verified ZMROBO BLE controllers for the connection picker."""

import hashlib
import json
import os
import tempfile
from pathlib import Path


CONTROLLERS = ('E6', 'E7', 'M6')


def directory():
    if os.name == 'nt':
        base = os.environ.get('LOCALAPPDATA') or os.environ.get('APPDATA') or Path.home()
    else:
        base = os.environ.get('XDG_CONFIG_HOME') or Path.home() / '.config'
    return Path(base) / 'RoboStudio' / 'RoboMostAlpha' / 'zmrobo' / 'bluetooth'


def remembered_devices(root):
    if root is None:
        return []
    records = []
    try:
        paths = list(root.glob('*.json'))
    except OSError:
        return []
    for path in paths:
        try:
            data = json.loads(path.read_text(encoding='utf-8'))
            if (isinstance(data, dict) and data.get('controller') in CONTROLLERS
                    and isinstance(data.get('address'), str) and data['address']
                    and isinstance(data.get('name'), str) and data['name']):
                records.append((path.stat().st_mtime_ns, data))
        except (OSError, ValueError):
            continue
    records.sort(key=lambda item: (-item[0], item[1]['address']))
    return [data for _, data in records]


def remember_device(root, address, name, controller):
    if root is None or controller not in CONTROLLERS:
        return
    root.mkdir(parents=True, exist_ok=True)
    key = hashlib.sha256(address.casefold().encode('utf-8')).hexdigest()
    record = {'address': address, 'name': name, 'controller': controller}
    temporary_path = None
    try:
        with tempfile.NamedTemporaryFile(mode='w', encoding='utf-8', dir=root, delete=False) as temporary:
            temporary_path = Path(temporary.name)
            json.dump(record, temporary, ensure_ascii=False)
        temporary_path.replace(root / (key + '.json'))
    finally:
        if temporary_path is not None:
            temporary_path.unlink(missing_ok=True)
