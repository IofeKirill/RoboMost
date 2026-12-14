"""ARM build, E6 debug code, and USB / Bluetooth replay, without physical motion."""
import ast
import asyncio
from contextlib import redirect_stdout
import io
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, patch

ROOT = Path(__file__).resolve().parents[1]
ZM = ROOT / 'runtime/zmrobo'
sys.path[:0] = [str(ZM/'transport'), str(ZM/'e6c')]
import bluetooth_bridge as ble
import usb_bridge as usb
from play import lower
from builder import commands
from bluetooth_protocol import command

MOTORS = """
#define _TASK_1_ 1
#include "zmrobo.h"
void task1(void) {
    SetMotor(1, 30);
    SetMotor(3, 30);
    SetWaitForTime(1);
    SetMotorStop(1);
    SetMotorStop(3);
}
"""
BEEP = MOTORS.replace(MOTORS[MOTORS.index('    SetMotor'):MOTORS.index('}')],
                     '    SetInBeep(1); SetWaitForTime(0.15); SetInBeep(0);\n')


def build(text=MOTORS, lang='cpp', board='E6', success=True):
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp) / 'Школа 255'
        folder.mkdir()
        src = folder / ('Два мотора.' + lang)
        src.write_text(text, encoding='utf-8-sig')
        binary = src.with_suffix('.bin')
        binary.write_bytes(b'unchanged')
        result = subprocess.run([sys.executable, '-I', '-B', '-X', 'utf8',
                                 ZM/'e6c/builder.py', 'play', src, '--board', board,
                                 '--language', lang], capture_output=True, encoding='utf8', timeout=18)
        assert binary.read_bytes() == b'unchanged'
        assert (result.returncode == 0) == success, result.stderr or result.stdout
        if not success:
            assert not result.stdout and result.stderr and 'Traceback' not in result.stderr
            return result.stderr
        assert result.stdout.startswith(ble.E6_PLAY_HEADER)
        return result.stdout


def execute(src, calls, *, fail=False, differential=20, missing=False):
    def record(name):
        def fn(*args):
            calls.append((name,*args))
            if len(calls)>120:
                raise RuntimeError('unbounded loop')
            if name=='wait' and fail:
                raise KeyboardInterrupt
            if name=='data':
                return 30
            if name=='encoder':
                return differential if args[0]==1 else 0
        return fn
    motor=SimpleNamespace(SetMotor=record('motor'),SetMotorStop=record('stop'),GetMotorCode=record('encoder'))
    rcu=SimpleNamespace(SetWaitForTime=record('wait'),SetInBeep=record('beep'),
                        SetRcuStop=record('halt'),GetData=record('data'))
    if missing:
        del motor.SetMotorStop
    buffer=io.StringIO()
    with patch.dict(sys.modules, motor=motor, rcu=rcu), redirect_stdout(buffer):
        exec(src, {})
    return buffer.getvalue()


class DebugProgram(unittest.TestCase):
    def test_native_hidden_port_record(self):
        sample = """// <RoboMost:E6 ports>
#define LEFT_MOTOR 1 // M1
#define RIGHT_MOTOR 3 // M3
// </RoboMost:E6 ports>
#define _TASK_1_ 1
#include "zmrobo.h"
void task1(void) {
    SetMotor(LEFT_MOTOR, 30);
    SetMotor(RIGHT_MOTOR, 30);
    SetWaitForTime(1);
    SetMotorStop(LEFT_MOTOR);
    SetMotorStop(RIGHT_MOTOR);
}
// RoboMost devices: {"controller":"E6","leftPort":"A","motorReverse":{},"reverseLeft":false,"reverseRight":false,"rightPort":"C","sensors":[]}
"""
        for language in ("c", "cpp"):
            calls = []
            execute(build(sample, lang=language), calls)
            self.assertEqual(calls, [('motor',1,30),('motor',3,30),('wait',1),('stop',1),('stop',3)])

    def test_exact_c_and_cpp(self):
        for lang in ('cpp','c'):
            calls=[]
            self.assertEqual(execute(build(lang=lang), calls), 'RM:E6:BEGIN\nRM:E6:END\n')
            self.assertEqual(calls, [('motor',1,30),('motor',3,30),('wait',1),('stop',1),('stop',3)])

    def test_edit_no_stale_program(self):
        calls=[]
        execute(build(MOTORS.replace('1, 30','1, 17')), calls)
        self.assertEqual(calls[0], ('motor',1,17))

    def test_emergency_stop(self):
        calls=[]
        with self.assertRaises(KeyboardInterrupt):
            execute(build(), calls, fail=True)
        self.assertEqual(calls[-1],('halt',))

    def test_missing_api_before_first_motor(self):
        calls=[]
        with self.assertRaises(AttributeError):
            execute(build(), calls, missing=True)
        self.assertFalse(calls)

    def test_math_loop_feedback_and_break(self):
        src=build('''void task1(void){
            int u=GetData(1);
            for (int i=0;i<5;i++){
                int dx=GetMotorCode(1)-GetMotorCode(3);
                int up=dx*0.1f;
                SetMotor(1,u-up); SetMotor(3,u+up); SetWaitForTime(0.01);
                if(dx>30)break;
            }
            SetMotorStop(1); SetMotorStop(3);
        }''')
        for d,repeat in ((20,5),(40,1),(-20,5)):
            calls=[]
            execute(src,calls,differential=d)
            self.assertEqual([x for x in calls if x[0]=='motor'],
                             [('motor',1,30-int(d*0.1)),('motor',3,30+int(d*0.1))]*repeat)
            self.assertEqual(calls[-2:],[('stop',1),('stop',3)])

    def test_malformed_unsupported_and_multiple_tasks(self):
        build(MOTORS.replace('30);','30;'),success=False)
        self.assertIn('SetMotorFree',build(MOTORS.replace('SetMotorStop(3)','SetMotorFree(3)'),success=False))
        build('#define _TASK_2_ 1\n'+MOTORS,lang='c',success=False)
        for board in ('E7','M6'):
            build(board=board,success=False)
        with self.assertRaises(ValueError):
            lower(";; Function task1 (task1, x)\n  <bb 2>:\n  gimple_call <SetMotor, NULL, 1, print(2)>\n  gimple_return <NULL>\n}\n",commands())

    def test_beep(self):
        calls=[]
        execute(build(BEEP),calls)
        self.assertEqual([c[0] for c in calls],['beep','wait','beep'])


class DebugTransport(unittest.IsolatedAsyncioTestCase):
    @classmethod
    def setUpClass(cls):
        cls.src=build()

    async def asyncSetUp(self):
        self.events=[]
        self.packets=[]
        self.script=bytearray()
        self.response=b'OKRM:E6:BEGIN\r\nRM:E6:END\r\n\x04\x04>'
        self.u=usb.USBController()
        self.u.client=SimpleNamespace(is_connected=True)
        self.u.address='COM5'
        self.u.connected_usb={'controller':'E6'}
        self.u.write=self.write
        for mod in (ble,usb):
            p=patch.object(mod,'event',self.event)
            p.start()
            self.addCleanup(p.stop)

    def event(self,event_name,**fields):
        if event_name=='e6Play':
            self.events.append(fields['stage'])

    async def write(self, packet):
        self.packets.append(packet)
        if b'__robomost_memory_' in packet:
            data=packet.decode()
            token=re.search(r"print\('(\w+)'",data)[1]
            cells=ast.literal_eval(re.search(r'for i in (\(.*?\))',data)[1])
            reply=(token+' '+str(list(cells))+'\r\n>>> ').encode()
        elif packet==b'\x01':
            reply=b'raw REPL; CTRL-B to exit\r\n>'
        elif packet==b'\x04':
            reply=self.response
        elif packet in (b'\r\n',b'\x02') or packet.startswith(b'import rcu'):
            reply=packet+b'\r\n>>> '
        elif packet.startswith(b'\x86\xab\x14\xe8'):
            reply=bytearray(command(packet[4]))
            reply[6:11]=b'E6USB'
        elif packet==b'\x03' or packet.startswith(b'\x86\xab\x14\xee'):
            return
        else:
            self.script.extend(packet)
            return
        for i in range(0,len(reply),3):
            self.u.notify(None,reply[i:i+3])

    async def test_memory_156_play_repeat_memory(self):
        addresses=list(range(1,157))
        before=await self.u.read_memory(addresses)
        self.assertEqual(len(before['cells']),156)
        for _ in range(2):
            self.script.clear()
            result=await self.u.play(self.src)
            self.assertTrue(result['accepted'])
            self.assertFalse(self.u.running)
            self.assertEqual(bytes(self.script),self.src.encode('ascii'))
            self.assertEqual(await self.u.read_memory(addresses),before)
        self.assertEqual(self.events,['ready','begin','end']*2)
        self.assertFalse(any(p.startswith(command(0x80)[:5]) for p in self.packets))

    async def test_stop_and_restart(self):
        self.response=b'OKRM:E6:BEGIN\r\n'
        await self.u.play(self.src)
        self.assertTrue(self.u.running)
        await self.u.stop()
        self.assertFalse(self.u.running)
        self.assertTrue(any(b'rcu.SetRcuStop()' in p for p in self.packets))
        self.response=b'OKRM:E6:BEGIN\r\nRM:E6:END\r\n\x04\x04>'
        await self.u.play(self.src)
        self.assertEqual(self.events,['ready','begin','ready','begin','end'])

    async def test_link_loss_after_start_no_restart(self):
        self.response=b'OKRM:E6:BEGIN\r\n'
        await self.u.play(self.src)
        self.u.serial=SimpleNamespace(close=lambda:None)
        self.u.usb_lost(OSError('loss'),self.u.serial)
        await self.u.serial_close
        self.assertEqual(self.events,['ready','begin','missing'])
        self.assertFalse(self.u.running)
        self.assertEqual(self.packets.count(b'\x04'),1)
        with self.assertRaises(ConnectionError):
            await self.u.play(self.src)

    async def test_older_e6_prompt(self):
        self.response=b'OKRM:E6:BEGIN\r\nRM:E6:END\r\n>'
        await self.u.play(self.src)
        self.assertFalse(self.u.running)
        self.assertTrue(self.u.raw_idle)
        self.assertEqual(self.events,['ready','begin','end'])

    async def test_no_false_success(self):
        self.response=b'OK\x04\x04>'
        await self.u.play(self.src)
        self.assertEqual(self.events,['ready','missing'])

    async def test_native_fallback_mode_switch(self):
        self.u._require_idle_repl=AsyncMock(side_effect=TimeoutError)
        await self.u.play(self.src)
        self.assertEqual(sum(p.startswith(command(0x80)[:5]) for p in self.packets),1)
        self.assertEqual(self.events,['ready','begin','end'])

    async def test_normal_python_uses_old_path(self):
        self.response=b'OKRM:E6:BEGIN\r\nRM:E6:END\r\n\x04\x04>'
        await self.u.play("print('hello')")
        self.assertEqual(sum(p.startswith(command(0x80)[:5]) for p in self.packets),1)
        self.assertEqual(self.events,[])

    async def test_bluetooth(self):
        self.u=ble.ControllerBLE(None,None)
        self.u.client=SimpleNamespace(is_connected=True)
        self.u.address='bluetooth'
        self.u.controller='E6'
        self.u.write=self.write
        await self.u.play(self.src)
        self.assertEqual(self.events,['ready','begin','end'])
        self.assertEqual(bytes(self.script),self.src.encode('ascii'))


if __name__=='__main__':
    unittest.main(verbosity=2)
