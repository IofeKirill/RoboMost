"""Check public SPIKE BLE message handling and the packaged compiler locally."""
import asyncio
from pathlib import Path
from struct import pack
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'runtime' / 'spike'))
from ble_bridge import Bridge, reply_error
from prime_ble import Prime, frame, unframe
from pybricks_ble import COMMAND, CAPABILITIES, DEVICE_ID, FIRMWARE, Pybricks, compile_program
from source_profile import profile


class TransportTests(unittest.IsolatedAsyncioTestCase):
    def test_prime_frames(self):
        self.assertEqual(frame(b'\x00'), b'\x00\x00\x02')
        for size in (0, 1, 83, 84, 85, 513, 1024):
            message = (bytes(range(256)) * 5)[:size]
            packet = frame(message)
            self.assertNotIn(2, packet[:-1])
            self.assertEqual(unframe(packet[:-1]), message)

    async def test_prime_send_program(self):
        hub = Prime(None, lambda *_args, **_kw: None, lambda: None)
        hub.message_size, hub.chunk_size = 512, 64
        payloads = []

        async def acknowledge(payload, response_id, action, allow_empty=False):
            payloads.append(payload)

        hub.acknowledged = acknowledge
        source = 'print("Hello")\n'
        await hub.upload(Path('Проверка.py'), source, 5)
        await hub.start(5)
        await hub.stop()
        self.assertEqual(payloads[0], b'\x46\x05')
        self.assertEqual(payloads[1][:-5], b'\x0cprogram.py\0')
        self.assertEqual(payloads[1][-5], 5)
        self.assertEqual(payloads[2][7:].decode(), source)
        self.assertEqual(payloads[3:], [b'\x1e\x00\x05', b'\x1e\x01\x05'])

    async def test_reports_upload_and_start_separately(self):
        bridge = Bridge()
        bridge.state = lambda: {'version': '1.8.149'}
        bridge.hub = SimpleNamespace(firmware='lego', model='Prime', slots=20,
                                     upload=AsyncMock(), start=AsyncMock())
        request = {'file': 'Lesson.py', 'source': 'print("ok")', 'slot': 4}
        with patch('ble_bridge.emit') as emit:
            result = await bridge.dispatch(dict(request, action='upload'))
            self.assertEqual(result, {'slot': 4, 'name': 'Lesson.py'})
            bridge.hub.start.assert_not_awaited()
            emit.assert_any_call('log', text='SPIKE: передача подтверждена (ячейка 4).\n')
            self.assertFalse(any('команда запуска принята' in call.kwargs.get('text', '')
                                 for call in emit.call_args_list))
            bridge.hub.start.side_effect = ValueError('Хаб отклонил запуск')
            emit.reset_mock()
            with self.assertRaisesRegex(ValueError, 'отклонил запуск'):
                await bridge.dispatch(dict(request, action='play'))
            bridge.hub.start.assert_awaited_once_with(4)
            emit.assert_any_call('log', text='SPIKE: запрос запуска (ячейка 4).\n')
            self.assertFalse(any('команда запуска принята' in call.kwargs.get('text', '')
                                 for call in emit.call_args_list))

    async def test_pybricks_identifies_hubs(self):
        class Client:
            def __init__(self, product, status=bytes((0, 0, 0, 0, 0, 0, 3))):
                self.product = product
                self.status = status

            async def read_gatt_char(self, uuid):
                return {
                    DEVICE_ID: pack('<BHHH', 1, 0x0397, self.product, 0),
                    CAPABILITIES: pack('<HIIB', 20, 0x20, 2000, 5),
                    FIRMWARE: b'4.1.1',
                }[uuid]

            async def start_notify(self, uuid, receive):
                self.uuid = uuid
                receive(uuid, self.status)

        for product, model in ((0x81, 'Prime'), (0x83, 'Essential')):
            client = Client(product)
            hub = Pybricks(client, lambda *_args, **_kw: None, lambda: None)
            await hub.initialize()
            self.assertEqual((hub.model, hub.abi, hub.slot), (model, (6, 3), 3))
            self.assertEqual(client.uuid, COMMAND)

        for size in (5, 6):
            hub = Pybricks(Client(0x81, bytes(size)), lambda *_args, **_kw: None, lambda: None)
            await asyncio.wait_for(hub.initialize(), 1)
            self.assertIsNone(hub.slot)
            with self.assertRaisesRegex(ValueError, 'не сообщил выбранную ячейку'):
                await hub.upload(Path('program.py'), 'pass', 0)
            hub.received(COMMAND, bytes((0, 0, 0, 0, 0, 0, 2)))
            self.assertEqual(hub.slot, 2)

    async def test_connection_reports_ble_and_gatt_failures_and_preserves_cause(self):
        class Client:
            is_connected = False

            def __init__(self, device, **_):
                self.device = device

            async def connect(self):
                if self.device == 'timeout':
                    raise asyncio.TimeoutError
                self.is_connected = True

            async def read_gatt_char(self, uuid):
                if uuid == DEVICE_ID:
                    return pack('<BHHH', 1, 0x0397, 0x83, 0)
                if uuid == FIRMWARE:
                    return b'4.1.1'
                raise OSError('GATT unavailable')

            async def disconnect(self):
                raise OSError('Cleanup failed')

        for device, phase, cause in (
                ('timeout', 'установлении связи Bluetooth', 'Истекло время ожидания'),
                ('gatt', 'чтении параметров загрузки Pybricks', 'GATT unavailable')):
            with self.subTest(device=device), patch('ble_bridge.emit') as emit:
                bridge = Bridge()
                bridge.bleak = lambda: (Client, None)
                bridge.devices = {device: (device, 'Test hub', Pybricks)}
                with self.assertRaisesRegex(ConnectionError, phase) as failed:
                    await bridge.connect(device)
                message = str(failed.exception)
                self.assertIn(cause, message)
                self.assertIn('Test hub', message)
                self.assertNotIn('Cleanup failed', message)
                if device == 'gatt':
                    self.assertIn('SPIKE Essential', message)
                    self.assertIn('прошивка 4.1.1', message)
                self.assertEqual(bridge.state(), {})
                reply_error({'action': 'connect', 'id': 42}, message)
                emit.assert_any_call('log', text=message + '\n')
                emit.assert_called_with(id=42, ok=False, error=message, logged=True)

    async def test_packaged_compiler(self):
        with tempfile.TemporaryDirectory() as temporary:
            program = Path(temporary) / 'Код 1.2.py'
            program.write_text('from pybricks.hubs import PrimeHub\nimport helper\nprint(helper.value)\n', encoding='utf-8')
            (program.parent / 'helper.py').write_text('value = 3\n', encoding='utf-8')
            compiled = await compile_program(program, (6, 3))
            self.assertIn(b'__main__\0M\x06', compiled)
            self.assertIn(b'helper\0M\x06', compiled)

    def test_mixed_profiles(self):
        self.assertEqual(profile('from pybricks.hubs import EssentialHub'), ('pybricks', 'Essential'))
        self.assertEqual(profile('from hub import port\nimport motor'), ('lego', ''))
        with self.assertRaisesRegex(ValueError, 'Pybricks'):
            profile('import runloop\nfrom pybricks.parameters import Port')


if __name__ == '__main__':
    unittest.main()
