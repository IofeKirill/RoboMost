"""Shared manufacturer/reference data, kept separate from firmware encoder units."""
import json
from pathlib import Path
CATALOG=json.loads((Path(__file__).parent/'catalog/hardware.json').read_text(encoding='utf-8'))
MOTOR_PROFILES={'standard':CATALOG['motors']['be-3570'],'sport':CATALOG['motors']['be-9523'],'be-3582':CATALOG['motors']['be-3582']}
CONTROLLER_PROFILES=CATALOG['controllers']
MEMORY_CELL_COUNT = 156
