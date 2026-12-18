"""Compiler timeouts must never advance either robot model."""
import json
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = """
import time, subprocess, sys
from time import sleep
# Exercise the timeout path used by the host C and C++ compiler.
p = subprocess.Popen([sys.executable, '-I', '-c', 'import time; time.sleep(.04)'])
p.wait(timeout=3)
sleep(.003)
time.sleep(.005)
"""


class ClockIsolation(unittest.TestCase):
    def test_isolation(self):
        for folder in ('zmrobo', 'zmrobo3d'):
            with self.subTest(folder=folder):
                path = ROOT/'runtime'/folder/'simulator'/'robot_worker.py'
                job = dict(program=dict(filename='probe.py',source=SOURCE),
                    robot=dict(model='E6', count=4, sensors={}, wheel_ports=[1,3],
                               reversed=[False,False], left_mount_sign=1, left=1, right=3))
                inputs = json.dumps(job)+'\n'+'{"result":null}\n'*128
                run = subprocess.run([sys.executable,'-I','-B',str(path)],input=inputs,text=True,
                                     capture_output=True, timeout=10, check=True)
                seq = [json.loads(m) for m in run.stdout.splitlines()]
                self.assertFalse([m for m in seq if m['kind']=='error'],seq)
                self.assertEqual([m['args'][0] for m in seq if m.get('op')=='advance'],[.003,.005])


if __name__ == '__main__':
    unittest.main()
