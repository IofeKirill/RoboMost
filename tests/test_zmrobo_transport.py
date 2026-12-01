"""Exercise the actual reused controller protocol without claiming hardware execution."""
import asyncio
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, Mock, patch

ROOT = Path(__file__).resolve().parents[1] / 'runtime' / 'zmrobo' / 'transport'
sys.path.insert(0, str(ROOT))
import bluetooth_bridge as ble
from bluetooth_protocol import Replies, command, file_header, pages, firmware_version
from usb_identity import enrich_ports
from usb_bridge import USBController
from controller_policy import unsupported_h_device
import firmware_update as firmware


class ProtocolTests(unittest.IsolatedAsyncioTestCase):
    def test_removed_controller_identity_is_bounded(self):
        for value in ('H-RCU', 'h_rcu', 'RCU H', 'Device HRCU #1', {'controller':'H'}, {'model':'H-RCU'}):
            self.assertTrue(unsupported_h_device(value), value)
        for value in ('E6-RCU', 'M6-RCU', 'E7-RCU', 'H', 'COM8', 'A1:B2:C3:D4:E5:F6', 'HRCUX', {'controller':'E7','motor':'H'}):
            self.assertFalse(unsupported_h_device(value), value)

    async def test_ble_discovery_and_direct_connection_reject_removed_controller(self):
        devices = [SimpleNamespace(address='ble-'+str(i), name=name, metadata=metadata)
                   for i, (name, metadata) in enumerate([('H-RCU', {}), ('E7-RCU', {}),
                       ('opaque', {'controller':'H'}), ('opaque', {})])]
        async def discover(**kwargs):
            return {d.address:(d, SimpleNamespace(local_name=d.name,service_uuids=[ble.SERVICE])) for d in devices}
        async def find(address, **kwargs):
            return devices[0]
        constructed = []
        backend = ble.ControllerBLE(SimpleNamespace(discover=discover,find_device_by_address=find),
                                    lambda *a, **kw: constructed.append(a))
        self.assertEqual([row['address'] for row in await backend.scan()], ['ble-1','ble-3'])
        with self.assertRaisesRegex(ValueError, 'H-RCU'):
            await backend.connect('ble-0')
        self.assertFalse(constructed, 'removed device is rejected before opening Bluetooth')

    async def test_usb_discovery_rejects_controller_name_and_disk_identity(self):
        ports = [SimpleNamespace(device='COM'+str(i),description=name,serial_number=str(i),vid=0x1A86,pid=0x7523)
                 for i,name in [(6,'H-RCU'),(7,'USB COM'),(8,'E7-RCU')]]
        identity = [{'address':'COM7','physicalId':'removed','mountpoints':['F:/H-RCU']},
                    {'address':'COM8','physicalId':'supported','mountpoints':['G:/E7-RCU']}]
        opened = []
        with patch('usb_bridge.serial_modules', return_value=(SimpleNamespace(Serial=lambda **kw:opened.append(kw)),
                SimpleNamespace(comports=lambda:ports))), patch('usb_bridge.windows_usb_interfaces', return_value=identity):
            backend = USBController()
            provisional = await backend.scan()
            self.assertEqual([row['address'] for row in provisional], ['COM7', 'COM8'])
            self.assertEqual(provisional[1]['controller'], 'E7')
            await backend.identity_task
            self.assertEqual(list(backend.scan_results), ['COM8'])
            for address in ('COM6','COM7'):
                with self.assertRaisesRegex(ValueError, 'H-RCU'):
                    await backend.connect(address)
        self.assertFalse(opened, 'removed USB identities are rejected before opening serial')

    async def test_split_and_noise_frames(self):
        replies = Replies()
        wait = replies.expect(0x81)
        frame = command(0x81)
        replies.feed(b'noise' + frame[:7])
        self.assertFalse(wait.done())
        replies.feed(frame[7:])
        self.assertEqual(await wait, frame)

    async def test_frame_predicate_rejects_wrong_page(self):
        replies = Replies()
        wait = replies.expect_frame(b'\x56\xab\x0a\xe1', 10, lambda f: f[6:8] == b'\0\x02')
        wrong = bytes.fromhex('56ab0ae1001b000101cf')
        good = bytes.fromhex('56ab0ae1001b000201cf')
        replies.feed(wrong + good)
        self.assertEqual(await wait, good)

    async def test_repl_requires_echo_before_prompt(self):
        replies = Replies()
        wait = replies.expect_text(b'>>> ', b'rcu.SetRcuStop()')
        replies.feed(b'old >>> ')
        self.assertFalse(wait.done())
        replies.feed(b'import rcu; rcu.SetRcuStop()\r\n>>> ')
        self.assertTrue(wait.done())

    async def test_page_checksum_and_offsets(self):
        data = bytes(range(256)) * 35
        result = list(pages(data))
        self.assertEqual([len(x[2]) for x in result], [4096, 4096, 768])
        self.assertEqual(b''.join(x[2] for x in result), data)
        for index, header, chunk in result:
            self.assertEqual(int.from_bytes(header[6:8], 'big'), index)
            self.assertEqual(header[8], sum(chunk) % 256)

    async def test_upload_no_autorun_and_page_ack(self):
        class Device(ble.ControllerBLE):
            def __init__(self):
                super().__init__(None, None)
                self.client = SimpleNamespace(is_connected=True)
                self.operations = []
            async def write(self, data):
                self.operations.append(('write', data))
            async def request(self, opcode, *args):
                self.operations.append(('request', opcode))
                frame = bytearray(command(opcode)); frame[5] = 0x0d
                return bytes(frame)
            async def exchange(self, packet, header, size, predicate=None):
                self.operations.append(('exchange', packet))
                if packet[5] == 0x1a:
                    return bytes.fromhex('56ab0ae1001a000001cf')
                if len(packet) == 10 and packet[5] == 0x1b:
                    self.page = packet[6:8]
                    ack = b'\x56\xab\x0a\xe1\0\x1b' + self.page + b'\x01\xcf'
                else:
                    ack = b'\x56\xab\x0a\xe1\0\x1c' + self.page + b'\x01\xcf'
                self.assert_predicate = predicate is None or predicate(ack)
                return ack
        device = Device()
        content = 'print(123)\n' + '#' * 9000
        with patch.object(ble, 'event'):
            result = await device.upload('main.py', content)
        self.assertEqual(result['bytes'], len(content))
        self.assertTrue(device.assert_predicate)
        self.assertEqual([x[1] for x in device.operations if x[0] == 'request'], [0x80, 0x87])
        self.assertFalse(device.running)
        self.assertFalse(any(x == ('write', b'\x04') for x in device.operations))

    async def test_failed_upload_restores_python_mode(self):
        class Device(ble.ControllerBLE):
            def __init__(self):
                super().__init__(None, None)
                self.client = SimpleNamespace(is_connected=True)
                self.commands = []
            async def write(self, data): pass
            async def request(self, opcode, *args):
                self.commands.append(opcode)
                result = bytearray(command(opcode)); result[5] = 0x0d
                return result
            async def exchange(self, *args, **kwargs):
                return bytes.fromhex('56ab0ae1001a000000cf')
        device = Device()
        with self.assertRaisesRegex(ValueError, 'заголовок'):
            await device.upload('main.py', 'print(1)')
        self.assertEqual(device.commands[-1], 0x87)

    async def test_filename_and_encoding_guards(self):
        self.assertEqual(ble.validate_filename('main.py'), 'main.py')
        for filename in ('../main.py', 'file.txt', 'bad\0.py'):
            with self.assertRaises(ValueError): ble.validate_filename(filename)
        with self.assertRaises(ValueError): ble.encode_source('x' * (12 * 1024 + 1))
        with self.assertRaises(ValueError): ble.encode_source("print('😀')")

    async def test_identity_never_matches_by_enumeration_order(self):
        result = enrich_ports([{'address': 'COM5'}, {'address': 'COM6'}], [
            {'address': 'COM6', 'physicalId': 'USB_B', 'mountpoints': ['G:']},
            {'address': 'COM5', 'physicalId': 'USB_A', 'mountpoints': ['F:']}])
        self.assertEqual(result[0]['mountpoints'], ['F:'])
        self.assertEqual(result[1]['physicalId'], 'USB_B')
        self.assertNotIn('mountpoints', enrich_ports([{'address': 'COM7'}], [])[0])

    async def test_real_firmware_version_shape(self):
        self.assertEqual(firmware_version(b'xxxxE6V123xxxx'), '1.2.3')
        self.assertEqual(firmware_version(b'E7V210'), '2.1.0')
        self.assertIsNone(firmware_version(b'not a version'))

    def test_firmware_manifest_validates_model_and_numeric_version(self):
        for model in ('E6', 'M6', 'E7'):
            url = f'{firmware.ORIGIN}{model}RCU/UPDATE.DAT'
            with patch.object(firmware, '_read', return_value=json.dumps(dict(url=url, version='2.10.0')).encode()):
                self.assertEqual(firmware.official_manifest(model), ('2.10.0', url))
                with self.assertRaisesRegex(ValueError, 'не соответствует модели'):
                    firmware.official_manifest('E7' if model != 'E7' else 'M6')
        self.assertGreater(firmware.firmware_version_key('2.10.0'), firmware.firmware_version_key('2.9.9'))
        with self.assertRaisesRegex(ValueError, 'некорректный номер'):
            firmware.firmware_version_key('latest')

    def test_firmware_rejects_manifest_change_during_download(self):
        confirmed = ('2.1.7', firmware.ORIGIN + 'E6RCU/UPDATE.DAT')
        changed = ('2.1.8', confirmed[1])
        with patch.object(firmware, 'official_manifest', side_effect=(confirmed, changed)), \
                patch.object(firmware, '_read', return_value=b'fake bytes') as read:
            with self.assertRaisesRegex(ValueError, 'другая прошивка'):
                firmware.download_confirmed_firmware('E6', confirmed)
        read.assert_called_once_with(confirmed[1], firmware.MAX_FIRMWARE)

    def test_firmware_volume_does_not_use_ambiguous_drive_mapping(self):
        row = {'address':'COM7', 'physicalId':'USB device', 'mountpoints':['D:\\', 'E:\\'],
               'diskDevices':['controller disk']}
        with patch.object(firmware, 'windows_usb_interfaces', return_value={'ports':[row]}), \
                patch.object(firmware, '_windows_volume_path', return_value='stable-volume-id') as volume_name:
            self.assertIsNone(firmware._windows_volume('COM7'))
            volume_name.assert_not_called()
            row['mountpoints'].pop()
            self.assertEqual(firmware._windows_volume('COM7').root, 'stable-volume-id')
            volume_name.assert_called_once_with('D:\\')

    def test_darwin_firmware_requires_the_same_physical_usb_ancestor(self):
        def usb(identifier, *children):
            return {'IOObjectClass': 'IOUSBHostDevice', 'IORegistryEntryID': identifier,
                    'IORegistryEntryChildren': list(children)}

        port = {'IOCalloutDevice': '/dev/cu.usbmodem123'}
        wrong_disk = {'BSD Name': 'disk7s1', 'IORegistryEntryID': 700}
        own_disk = {'BSD Name': 'disk9s1', 'IORegistryEntryID': 900}
        devices = [usb(10, usb(11, port, own_disk), usb(12, wrong_disk)), usb(11, port, own_disk)]
        self.assertEqual(firmware._darwin_usb_interfaces(devices, '/dev/cu.usbmodem123'), (11, [('disk9s1', 900)]))
        devices.append(usb(30, port))
        self.assertEqual(firmware._darwin_usb_interfaces(devices, '/dev/cu.usbmodem123'), (None, []))

    @unittest.skipUnless(sys.platform in ('win32', 'linux', 'darwin'), 'Supported firmware write platforms')
    def test_firmware_stage_preserves_existing_update_and_aborts_if_usb_changes(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            volume = firmware.FirmwareVolume(directory, directory, 'controller', 'drive', path.stat().st_dev)
            destination = path / firmware.FILENAME
            with self.assertRaisesRegex(OSError, 'изменился'):
                firmware.stage_firmware(volume, b'firmware', Mock(side_effect=(volume, None)))
            self.assertEqual(list(path.iterdir()), [])
            firmware.stage_firmware(volume, b'confirmed firmware', lambda: volume)
            with self.assertRaisesRegex(FileExistsError, 'уже есть'):
                firmware.stage_firmware(volume, b'other firmware', lambda: volume)
            self.assertEqual(destination.read_bytes(), b'confirmed firmware')
            self.assertEqual(list(path.iterdir()), [destination])

    @unittest.skipUnless(sys.platform in ('win32', 'linux', 'darwin'), 'Supported firmware write platforms')
    def test_publish_does_not_overwrite_update_created_while_staging(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            volume = firmware.FirmwareVolume(directory, directory, 'controller', 'drive', path.stat().st_dev)
            destination = path / firmware.FILENAME

            def insert_other_firmware():
                destination.write_bytes(b'other firmware')
                return volume

            verify = Mock()
            verify.side_effect = lambda: insert_other_firmware() if verify.call_count == 2 else volume
            with self.assertRaisesRegex(FileExistsError, 'уже есть'):
                firmware.stage_firmware(volume, b'firmware', verify)
            self.assertEqual(destination.read_bytes(), b'other firmware')
            self.assertEqual(list(path.iterdir()), [destination])

    async def test_firmware_check_has_no_disk_write_and_install_rechecks_the_controller(self):
        backend = USBController()
        identity = ('COM7', 'E6', '2.1.6')
        manifest = ('2.1.7', firmware.ORIGIN + 'E6RCU/UPDATE.DAT')
        volume = firmware.FirmwareVolume('G:/', 'G:/', 'controller', 'drive')
        with patch.object(backend, 'firmware_identity', AsyncMock(return_value=identity)) as probe, \
                patch('usb_bridge.official_manifest', return_value=manifest), \
                patch('usb_bridge.firmware_volume', return_value=volume), \
                patch('usb_bridge.download_confirmed_firmware', return_value=b'firmware') as download, \
                patch('usb_bridge.stage_firmware') as stage, patch.object(backend, 'disconnect', AsyncMock()):
            with self.assertRaisesRegex(ValueError, 'Сначала проверь'):
                await backend.install_firmware()
            result = await backend.check_firmware()
            self.assertTrue(result['updateAvailable'])
            self.assertEqual(result['currentVersion'], '2.1.6')
            self.assertEqual(result['mountpoint'], 'G:/')
            download.assert_not_called()
            stage.assert_not_called()
            probe.return_value = ('COM7', 'E7', '1.2.3')
            with self.assertRaisesRegex(ValueError, 'Контроллер изменился'):
                await backend.install_firmware()
            download.assert_not_called()
            stage.assert_not_called()
            probe.return_value = identity
            await backend.check_firmware()
            self.assertEqual((await backend.install_firmware())['version'], manifest[0])
            download.assert_called_once_with('E6', manifest)
            self.assertEqual(stage.call_args.args[:2], (volume, b'firmware'))

if __name__ == '__main__':
    unittest.main()
