"""Check public SPIKE BLE message handling and the packaged compiler locally."""
from pathlib import Path
from struct import pack
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'runtime' / 'spike'))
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
        self.assertEqual(payloads[1][0], 12)
        self.assertEqual(payloads[1][-5], 5)
        self.assertEqual(payloads[2][7:].decode(), source)
        self.assertEqual(payloads[3:], [b'\x1e\x00\x05', b'\x1e\x01\x05'])

    async def test_pybricks_identifies_hubs(self):
        class Client:
            def __init__(self, product):
                self.product = product

            async def read_gatt_char(self, uuid):
                return {
                    DEVICE_ID: pack('<BHHH', 1, 0x0397, self.product, 0),
                    CAPABILITIES: pack('<HIIB', 20, 0x20, 2000, 5),
                    FIRMWARE: b'4.1.1',
                }[uuid]

            async def start_notify(self, uuid, receive):
                self.uuid = uuid
                receive(uuid, bytes((0, 0, 0, 0, 0, 0, 3)))

        for product, model in ((0x81, 'Prime'), (0x83, 'Essential')):
            client = Client(product)
            hub = Pybricks(client, lambda *_args, **_kw: None, lambda: None)
            await hub.initialize()
            self.assertEqual((hub.model, hub.abi, hub.slot), (model, (6, 3), 3))
            self.assertEqual(client.uuid, COMMAND)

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
