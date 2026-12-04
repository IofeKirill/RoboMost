"""Check SPIKE BLE/USB message handling and the packaged compiler locally."""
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
from bridge_text import tr
from prime_ble import Prime, frame, unframe
from pybricks_ble import COMMAND, CAPABILITIES, DEVICE_ID, FIRMWARE, Pybricks, compile_program
from source_profile import profile
from usb_transport import serial_devices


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
            def __init__(self, product, status=bytes((0, 0, 0, 0, 0, 0, 3)), revision=0):
                self.product = product
                self.status = status
                self.revision = revision

            async def read_gatt_char(self, uuid):
                return {
                    DEVICE_ID: pack('<BHHH', 1, 0x0397, self.product, self.revision),
                    CAPABILITIES: pack('<HIIB', 20, 0x20, 2000, 5),
                    FIRMWARE: b'4.1.1',
                }[uuid]

            async def start_notify(self, uuid, receive):
                self.uuid = uuid
                receive(uuid, self.status)

        for product, revision, model in ((0x81, 0, 'Prime'), (0x81, 1, 'Prime'), (0x81, 2, 'Prime'),
                                         (0x83, 0, 'Essential')):
            client = Client(product, revision=revision)
            hub = Pybricks(client, lambda *_args, **_kw: None, lambda: None)
            await hub.initialize()
            self.assertEqual((hub.model, hub.abi, hub.slot), (model, (6, 3), 3))
            self.assertEqual(client.uuid, COMMAND)
            if revision == 1:
                self.assertEqual(hub.product_name, 'LEGO MINDSTORMS Robot Inventor')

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

    def test_usb_scan_only_lists_known_hubs_in_program_mode(self):
        ports = [SimpleNamespace(device=f'COM{index}', vid=vendor, pid=product)
                 for index, (vendor, product) in enumerate(((0x0694, 0x0009), (0x0694, 0x0010),
                                                          (0x0694, 0x000d), (0x0694, 0x0008),
                                                          (0x1234, 0x0009), (None, None)), start=1)]
        with patch('serial.tools.list_ports.comports', return_value=ports):
            self.assertEqual(serial_devices(), [('COM1', 'SPIKE Prime'), ('COM2', 'MINDSTORMS Robot Inventor'),
                                                ('COM3', 'SPIKE Essential')])

    async def test_usb_lego_scan_connect_upload_play_stop(self):
        class LegoPort:
            is_open = True

            def __init__(self):
                self.outgoing = bytearray()
                self.incoming = bytearray()
                self.requests = []

            @property
            def in_waiting(self):
                return len(self.incoming)

            def read(self, size):
                size = min(size, 3)  # Exercise USB reads that fragment protocol frames.
                data = self.incoming[:size]
                del self.incoming[:size]
                return bytes(data)

            def write(self, data):
                self.outgoing.extend(data)
                if self.outgoing.endswith(b'\x02'):
                    request = unframe(self.outgoing[:-1])
                    self.outgoing.clear()
                    self.requests.append(request)
                    response = (pack('<BBBHBBHHHHH', 1, 0, 0, 0, 1, 8, 149, 20, 512, 64, 0)
                                if request == b'\x00' else bytes((request[0] + 1, 0)))
                    self.incoming.extend(frame(response))
                return len(data)

            def close(self):
                self.is_open = False

        bridge = Bridge()
        port = LegoPort()
        with (patch('ble_bridge.serial_devices', return_value=[('COM5', 'SPIKE Prime')]),
              patch('serial.Serial', return_value=port) as serial,
              patch('ble_bridge.emit')):
            devices = await bridge.dispatch({'action': 'scan', 'transport': 'usb'})
            self.assertEqual(devices, [dict(address='usb:COM5', name='SPIKE Prime (COM5)', firmware='', transport='usb')])
            with self.assertRaises(ValueError):
                await bridge.dispatch({'action': 'connect', 'transport': 'ble', 'address': 'usb:COM5'})
            await bridge.dispatch({'action': 'connect', 'transport': 'usb', 'address': 'usb:COM5'})
            serial.assert_called_once_with('COM5', baudrate=115200, timeout=0.1, write_timeout=3)
            state = bridge.state()
            self.assertEqual((state['transport'], state['firmware'], state['version']), ('usb', 'lego', '1.8.149'))
            source = 'print("Привет!")\n'
            await bridge.dispatch(dict(action='play', file='Code.py', source=source, slot=2))
            await bridge.dispatch({'action': 'stop'})
            await bridge.close()
        self.assertFalse(port.is_open)
        self.assertEqual(bridge.state(), {})
        self.assertEqual(port.requests[1], b'\x46\x02')
        self.assertEqual(port.requests[3][7:].decode(), source)
        self.assertEqual(port.requests[4:], [b'\x1e\x00\x02', b'\x1e\x01\x02'])

    async def test_usb_pybricks_identifies_inventor_and_uploads(self):
        class PybricksPort:
            is_connected = True

            def __init__(self, device, disconnected_callback):
                self.commands = []
                self.requests = []

            async def connect(self):
                pass

            async def disconnect(self):
                self.is_connected = False

            async def write(self, data):
                request = unframe(data[:-1])
                self.requests.append(request)
                if request == b'\x00':
                    return  # The Pybricks host ignores the SPIKE App 3 information request.
                if request[0] == 3:
                    value = {b'\x01\x50\x2a': pack('<BHHH', 1, 0x0397, 0x81, 1),
                             b'\x01\x26\x2a': b'4.1.3',
                             b'\x02\x03\x00': pack('<HIIB', 9, 0x20, 2000, 5)}[request[1:]]
                    response = frame(request + value)
                elif request == b'\x01\x01':
                    response = frame(bytes((2, 0, 0, 0, 0, 0, 0, 3)))
                else:
                    self.assert_command(request)
                    self.commands.append(request[2:])
                    unrelated = frame(bytes((1, (request[1] + 1) % 256)) + bytes(4))
                    response = unrelated + frame(bytes((1, request[1])) + bytes(4))
                self.receive(None, response[:2])
                self.receive(None, response[2:])

            @staticmethod
            def assert_command(request):
                if request[0] != 2:
                    raise AssertionError(f'Unexpected host message {request!r}')

        bridge = Bridge()
        bridge.devices = {'usb:COM7': ('COM7', 'MINDSTORMS Robot Inventor (COM7)', None)}
        with (patch('ble_bridge.SerialConnection', PybricksPort), patch('ble_bridge.emit'),
              patch('pybricks_ble.compile_program', AsyncMock(return_value=b'123456')),
              tempfile.TemporaryDirectory() as temporary):
            await bridge.dispatch({'action': 'connect', 'transport': 'usb', 'address': 'usb:COM7'})
            state = bridge.state()
            self.assertEqual((state['firmware'], state['version'], state['model'], state['productName'], state['slot']),
                             ('pybricks', '4.1.3', 'Prime', 'LEGO MINDSTORMS Robot Inventor', 3))
            path = Path(temporary) / 'Code.py'
            source = 'from pybricks.hubs import InventorHub\n'
            path.write_text(source, encoding='utf-8')
            await bridge.dispatch(dict(action='play', file=str(path), source=source, slot=3))
            await bridge.dispatch({'action': 'stop'})
            serial = bridge.client
            await bridge.close()
        self.assertEqual(serial.commands, [pack('<BI', 3, 0), pack('<BI', 4, 0) + b'1234',
                                           pack('<BI', 4, 4) + b'56', pack('<BI', 3, 6), b'\x01\x03', b'\x00'])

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
        self.assertEqual(profile('from pybricks.hubs import PrimeHub, InventorHub'), ('pybricks', 'Prime'))
        self.assertEqual(profile('from pybricks import hubs\nrobot = hubs.InventorHub()'), ('pybricks', 'Prime'))
        self.assertEqual(profile('from hub import port\nimport motor'), ('lego', ''))
        with self.assertRaisesRegex(ValueError, 'Pybricks'):
            profile('import runloop\nfrom pybricks.parameters import Port')

    def test_worker_translation_keeps_technical_details(self):
        key = 'Не удалось подключить «%1» (%2).'
        with patch('bridge_text.MESSAGES', {key: '%2 could not connect to hub %1.'}):
            self.assertEqual(tr(key, 'Inventor %2', 'Pybricks'), 'Pybricks could not connect to hub Inventor %2.')


if __name__ == '__main__':
    unittest.main()
