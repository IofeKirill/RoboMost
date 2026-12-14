import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'runtime/zmrobo/transport'))
from usb_identity import match_usb_interfaces
port = dict(address='COM2',rootId='A',containerId='shared')
disk = dict(device='usb',rootId='A',containerId='shared',mountpoints=['F:'])
rows, _ = match_usb_interfaces([port], [disk])
assert rows[0]['mountpoints'] == ['F:']
rows, notes = match_usb_interfaces([port], [dict(disk,rootId='B')])
assert not rows[0]['mountpoints'] and notes
rows, notes = match_usb_interfaces([port,dict(port,address='COM3')],[dict(disk,rootId='')],['COM2'])
assert not rows[0]['mountpoints'] and notes
