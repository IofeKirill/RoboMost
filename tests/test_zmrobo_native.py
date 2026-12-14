"""Integration with ARM GCC, both native model workers, and a stand-in BLE transport."""
import asyncio
import base64
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import AsyncMock

from test_e6_c import ROOT, PYTHON_PROGRAM, commands, generate
import test_e6_c

RUNTIME = ROOT / 'runtime/zmrobo'
sys.path.insert(0, str(RUNTIME / 'transport'))
from bluetooth_bridge import ControllerBLE
from bluetooth_protocol import pages

class Native(unittest.TestCase):
    def test_native(self):
        for board in ('E6','M6','E7'):
            for language in ('c','cpp'):
                with self.subTest(board=board, language=language), tempfile.TemporaryDirectory() as name:
                    work = Path(name) / 'Школа 255'
                    work.mkdir()
                    program = work / ('Пример.' + language)
                    image = program.with_suffix('.bin')
                    source = generate(PYTHON_PROGRAM, commands(board))
                    if language == 'cpp':
                        source = 'template<class T> T speed(T n){return n;}\n' + source.replace('SetMotor(1,', 'SetMotor(speed(1),')
                    program.write_text(source, encoding='utf8')
                    args = [sys.executable,'-I','-B',str(RUNTIME/'e6c/builder.py'),'brick',program,image,'--board',board]
                    timings = []
                    for _ in range(3):
                        before = time.perf_counter()
                        subprocess.run(args,stdout=subprocess.PIPE,check=True)
                        timings.append(round(1000*(time.perf_counter()-before)))
                    data = image.read_bytes()
                    print(board,language,len(data),timings,flush=True)
                    stack, reset = struct.unpack_from('<II',data)
                    self.assertEqual(stack,0x24080000 if board=='E7' else 0x20020000)
                    self.assertTrue(reset & 1)
                    self.assertEqual(b''.join(p[2] for p in pages(data)),data)
                    device = ControllerBLE(None,None)
                    device.name = board+'-RCU'
                    device.controller = board
                    device.upload_content = AsyncMock()
                    encoded = base64.b64encode(data).decode()
                    asyncio.run(device.upload_binary('lesson.bin',encoded))
                    device.upload_content.assert_awaited_once_with('lesson.bin',data)
                    device.controller = 'E6' if board=='E7' else 'E7'
                    with self.assertRaises(ValueError):
                        asyncio.run(device.upload_binary('lesson.bin',encoded))
                    program.write_text('void task1(void) {\n  BadFunction(1); \n}',encoding='utf8')
                    error = subprocess.run(args,capture_output=True)
                    self.assertNotEqual(error.returncode,0)
                    self.assertIn('Пример.'+language+':2:',error.stderr.decode())
                    self.assertEqual(image.read_bytes(),data)

    def test_models(self):
        for board in ('E6','M6','E7'):
            for lang in ('c','cpp'):
                with self.subTest(board=board,lang=lang):
                    test = test_e6_c.E6C()
                    test.check_workers(board,lang)

if __name__ == '__main__':
    unittest.main()
