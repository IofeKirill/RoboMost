import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'runtime/zmrobo/transport'))
from bluetooth_bridge import raw_prompt_received,normal_prompt_received,memory_address
assert raw_prompt_received(b'OK\x04>') and raw_prompt_received(b'OK\r\n>')
assert not raw_prompt_received(b'angle >') and not normal_prompt_received(b'OK\x04>')
assert normal_prompt_received(b'\n>>> ')
assert memory_address(156) == 156
for bad in (False,0,157,1.1):
    try: memory_address(bad)
    except ValueError: pass
    else: raise AssertionError(bad)
