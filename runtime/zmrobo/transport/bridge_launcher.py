"""Start the unchanged extension transport in isolated desktop Python."""
import runpy
import sys
from pathlib import Path

root = Path(__file__).resolve().parent
if sys.platform in ('linux', 'darwin'):
    sys.path.insert(0, str(root.parent / 'python' / 'site-packages'))
sys.path.insert(0, str(root))
if len(sys.argv) != 2 or sys.argv[1] not in ('usb_bridge.py', 'bluetooth_bridge.py'):
    raise SystemExit('Unknown transport')
if hasattr(sys.stdin, 'reconfigure'):
    sys.stdin.reconfigure(encoding='utf-8', errors='strict')
runpy.run_path(str(root / sys.argv[1]), run_name='__main__')
