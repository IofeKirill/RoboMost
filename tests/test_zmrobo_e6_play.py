"""Exercise the complete Play path against a controller with bounded raw input."""
import asyncio
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'runtime' / 'zmrobo' / 'transport'))
import bluetooth_bridge as ble
from usb_bridge import USBController


class CappedRawInput:
    def initialize_wire(self):
        self.client = SimpleNamespace(is_connected=True)
        self.address = 'test-device'
        self.raw_prompt = False
        self.raw_input = bytearray()
        self.executed = None
        self.corrupt_ack = False
        self.deferred_runtime_output = None
        self.runtime_output = None
        self.scope = {'exec': self.execute_source, 'print': self.print_value}
        self.printed = bytearray()

    def print_value(self, *values):
        self.printed.extend((' '.join(map(str, values)) + '\r\n').encode('ascii'))

    def execute_source(self, source):
        self.executed = source

    def reply(self, answer):
        for start in range(0, len(answer), 17):
            self.notify(None, answer[start:start + 17])

    async def request(self, opcode, timeout=5):
        return ble.command(opcode)

    async def write(self, packet):
        if packet.startswith(b'\x86\xab') or packet == b'\x03':
            return
        if packet == b'\x02':
            self.raw_prompt = False
            self.reply(b'>>> ')
        elif packet == b'\x01':
            self.raw_prompt = True
            self.reply(b'\r\nraw REPL; CTRL-B to exit\r\n>')
        elif packet == b'\x04':
            source = bytes(self.raw_input)
            self.raw_input.clear()
            if source.startswith(ble.SOURCE_BUFFER):
                self.printed.clear()
                exec(source, self.scope)
                if self.corrupt_ack and b'.extend(' in source:
                    size, checksum = self.printed.decode('ascii').split()
                    self.printed[:] = f'{size} {int(checksum) + 1}\r\n'.encode('ascii')
                self.reply(b'OK' + self.printed + b'\x04\x04>')
                return
            if source.startswith(b'exec(bytes(globals().pop('):
                exec(source, self.scope)
            else:
                self.execute_source(source)
            self.reply(b'OK')
            if self.deferred_runtime_output is None:
                self.reply(self.runtime_output or b'\x04\x04>')
        elif self.raw_prompt:
            remaining = max(0, 2048 - len(self.raw_input))
            self.raw_input.extend(packet[:remaining])
        else:
            self.printed.clear()
            command = packet.strip()
            if command not in (b'import rcu', b'import rcu; rcu.SetRcuStop()'):
                exec(command, self.scope)
            self.reply(command + b'\r\n' + self.printed + b'>>> ')


class CappedBLE(CappedRawInput, ble.ControllerBLE):
    def __init__(self):
        super().__init__(None, None)
        self.initialize_wire()
        self.controller = 'E6'


class CappedUSB(CappedRawInput, USBController):
    def __init__(self):
        super().__init__()
        self.initialize_wire()
        self.connected_usb = {'controller': 'E6'}

    async def switch_python(self):
        pass


def program_across_2_kib():
    first_lines = '# Учебная программа\n' + '\n' * 54 + 'pReg = 1\ndReg = 2\n'
    # Put the expected truncation just before the right-hand expression.
    comment = '#' + 'x' * (2048 - len(first_lines.encode('gbk')) - len('control = ') - 2) + '\n'
    return comment + first_lines + 'control = pReg + dReg\nprint(control)\n'


class E6PlayTests(unittest.IsolatedAsyncioTestCase):
    async def test_source_crossing_2_kib_is_received_in_full_on_both_connections(self):
        source = program_across_2_kib()
        data = source.encode('gbk')
        self.assertTrue(data[:2048].endswith(b'control = '))
        with self.assertRaises(SyntaxError) as truncated:
            compile(data[:2048].decode('gbk'), '<stdin>', 'exec')
        self.assertEqual(truncated.exception.lineno, 59)
        compile(source, '<stdin>', 'exec')
        for backend_class in (CappedBLE, CappedUSB):
            with self.subTest(backend=backend_class.__name__), patch.object(ble, 'event'), \
                    patch.object(asyncio, 'sleep', new_callable=AsyncMock):
                backend = backend_class()
                result = await backend.play(source)
                self.assertTrue(result['accepted'])
                self.assertFalse(result['running'])
                self.assertEqual(backend.executed, data)
                self.assertNotIn(ble.SOURCE_BUFFER.decode('ascii'), backend.scope)

    async def test_staged_upload_stops_when_acknowledgement_is_wrong(self):
        with patch.object(ble, 'event'), patch.object(asyncio, 'sleep', new_callable=AsyncMock):
            backend = CappedBLE()
            backend.corrupt_ack = True
            with self.assertRaisesRegex(OSError, 'E6 не подтвердил приём кода'):
                await backend.play(program_across_2_kib())
            self.assertIsNone(backend.executed)
            self.assertFalse(backend.running)
            self.assertNotIn(ble.SOURCE_BUFFER.decode('ascii'), backend.scope)

    async def test_syntax_error_is_reported_once_and_shows_sent_source(self):
        with patch.object(ble, 'event') as event, patch.object(asyncio, 'sleep', new_callable=AsyncMock):
            backend = CappedBLE()
            backend.runtime_output = b'\x04' + ble.TRACEBACK + b'\r\n  File "<stdin>", line 2\r\nSyntaxError: invalid syntax\r\n>'
            with self.assertRaises(ValueError) as caught:
                await backend.play('print(1)\ncontrol = \n')
            self.assertIn('SyntaxError: invalid syntax', str(caught.exception))
            self.assertIn('Строка 2 отправленного кода: control =', str(caught.exception))
            self.assertNotIn('\x04', str(caught.exception))
            self.assertNotIn('OK', str(caught.exception))
            self.assertFalse(any(call.args[0] == 'runtimeError' for call in event.call_args_list))
            self.assertFalse(backend.running)
            self.assertFalse(backend.raw)

    async def test_later_runtime_error_awaits_terminating_prompt(self):
        with patch.object(ble, 'event') as event, patch.object(asyncio, 'sleep', new_callable=AsyncMock):
            backend = CappedBLE()
            backend.deferred_runtime_output = True
            result = await backend.play('print(1 / 0)\n')
            self.assertTrue(result['running'])
            backend.reply(b'\x04' + ble.TRACEBACK + b'\r\nZero')
            self.assertFalse(any(call.args[0] == 'runtimeError' for call in event.call_args_list))
            backend.reply(b'DivisionError: division by zero\r\n\x04>')
            errors = [call.kwargs['message'] for call in event.call_args_list if call.args[0] == 'runtimeError']
            self.assertEqual(len(errors), 1)
            self.assertIn('ZeroDivisionError: division by zero', errors[0])
            self.assertNotIn('\x04', errors[0])
            self.assertFalse(backend.running)


if __name__ == '__main__':
    unittest.main()
