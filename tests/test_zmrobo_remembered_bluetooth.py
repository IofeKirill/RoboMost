import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'runtime/zmrobo/transport'))
import tempfile
from remembered_bluetooth import remember_device, remembered_devices, directory
assert directory().parents[1].name == 'RoboMost'
with tempfile.TemporaryDirectory() as name:
    root = Path(name)
    remember_device(root,'AA:BB','Робот','M6')
    remember_device(root,'aa:bb','Переименован','M6')
    remember_device(root,'CC:DD','Другой','H')
    (root/'damaged.json').write_bytes(b'{')
    assert remembered_devices(root) == [dict(address='aa:bb',name='Переименован',controller='M6')]
