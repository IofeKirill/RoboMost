"""Exercise the E6 C toolchain and the 2D/3D worker protocol."""

import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
E6C = ROOT / 'runtime/zmrobo/e6c'
sys.path.insert(0, str(E6C))
from builder import commands, compile_brick
from simulator import launcher
from visual import generate

PYTHON_PROGRAM = '''import motor
import rcu
import sensor

def task1():
    value = sensor.GetLightSensor(5)
    for i in range(2):
        motor.SetMotor(1, value + i)
        rcu.SetWaitForTime(0.01)
    motor.SetMotorStop(1)

task1()
'''


class E6C(unittest.TestCase):
    def test_examples_are_real_e6_images(self):
        if not (os.environ.get('ROBOMOST_E6_ARM_BIN') or shutil.which('arm-none-eabi-gcc')):
            self.skipTest('GNU Arm Embedded Toolchain required')
        with tempfile.TemporaryDirectory() as work:
            for source in sorted((ROOT / 'resources/zmrobo/e6-c').glob('C_*.c')):
                with self.subTest(source=source.name):
                    image = Path(work) / (source.stem + '.bin')
                    compile_brick(source, image)
                    data = image.read_bytes()
                    stack, reset = struct.unpack_from('<II', data)
                    self.assertEqual(stack, 0x20020000)
                    self.assertTrue(0x080E0000 <= reset < 0x08100000)
                    self.assertTrue(1024 < len(data) <= 128 * 1024)

    def test_workers_execute_compiled_c(self):
        if not (shutil.which('gcc') or shutil.which('cc') or os.environ.get('ROBOMOST_E6_HOST_CC')):
            self.skipTest('Host C compiler required')
        self.check_workers("E6", "c")

    def test_workers_execute_compiled_cpp(self):
        if not (shutil.which('g++') or shutil.which('clang++') or os.environ.get('ROBOMOST_E6_HOST_CXX')):
            self.skipTest('Host C++ compiler required')
        self.check_workers("E6", "cpp")

    def check_workers(self, board, language):
        c_source = generate(PYTHON_PROGRAM, commands(board))
        self.assertIn('SetMotor(1,', c_source)
        for mode, directory in [('2D', ROOT / 'runtime/zmrobo/simulator'),
                                ('3D', ROOT / 'runtime/zmrobo3d/simulator')]:
            with self.subTest(mode=mode), tempfile.TemporaryDirectory() as work:
                path = Path(work) / ("example." + language)
                robot = {'model': board, 'count': 4, 'sensor_count': 8, 'wheel_ports': [1, 3],
                         'left': 1, 'right': 3, 'left_mount_sign': 1, 'reversed': [False, False],
                         'sensors': {'5': ['light', 0, 0, 0]}, 'cells': {}, 'encoders': {}, 'targets': {}}
                request = {'scene': {}, 'program': {'filename': str(path), 'source': launcher(path, c_source, board, language)},
                           'robot': robot, 'rate': 1}
                process = subprocess.Popen([sys.executable, '-I', '-B', '-u', str(directory / 'robot_worker.py')],
                                           stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                           text=True, encoding='utf-8')
                done, errors, motors = False, [], []
                try:
                    process.stdin.write(json.dumps(request) + '\n')
                    process.stdin.flush()
                    for raw in process.stdout:
                        message = json.loads(raw)
                        if message['kind'] == 'done':
                            done = message['success']
                            break
                        if message['kind'] == 'error':
                            errors.append(message['text'])
                        if message['kind'] != 'call':
                            continue
                        op, args = message['op'], message['args']
                        if op == 'motor':
                            motors.append(args)
                        response = 17 if op == 'read' else 0 if op == 'system_time' else None
                        process.stdin.write(json.dumps({'result': response}) + '\n')
                        process.stdin.flush()
                    self.assertEqual(errors, [])
                    self.assertTrue(done if mode == "2D" else process.wait(timeout=5) == 0)
                    self.assertEqual(motors[:3], [[1, 17], [1, 18], [1, 0]])
                finally:
                    if process.poll() is None:
                        process.terminate()
                    process.communicate(timeout=5)


if __name__ == '__main__':
    unittest.main()
