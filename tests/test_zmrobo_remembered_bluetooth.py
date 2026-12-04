"""Verify the stored BLE picker entries and the targeted reconnect request."""

import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import AsyncMock, Mock, patch


ROOT = Path(__file__).resolve().parents[1] / 'runtime' / 'zmrobo' / 'transport'
sys.path.insert(0, str(ROOT))
import bluetooth_bridge as ble
from remembered_bluetooth import remember_device, remembered_devices


class RememberedBluetoothTests(unittest.IsolatedAsyncioTestCase):
    async def test_saved_devices_appear_without_scan_and_refresh_finds_new_devices(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            remember_device(root, 'known', 'Школьный E6', 'E6')
            (root / 'damaged.json').write_text('{', encoding='utf-8')
            robot = SimpleNamespace(address='new', name='E6-RCU')
            advertisement = SimpleNamespace(local_name=robot.name, service_uuids=[ble.SERVICE])
            scan = AsyncMock(return_value={robot.address: (robot, advertisement)})
            backend = ble.ControllerBLE(SimpleNamespace(discover=scan), None, root)
            self.assertEqual(await backend.scan(), [
                {'address': 'known', 'name': 'Школьный E6 · сохранён', 'controller': 'E6'}])
            scan.assert_not_awaited()
            self.assertEqual([device['address'] for device in await backend.scan()], ['new'])
            scan.assert_awaited_once_with(timeout=8, return_adv=True)
            self.assertEqual([device['address'] for device in await backend.scan(refresh=False)], ['known'])
            self.assertEqual([device['address'] for device in await backend.scan(refresh=True)], ['new'])

    async def test_saved_device_uses_short_targeted_discovery(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            remember_device(root, 'AA:BB', 'E6-RCU', 'E6')
            find = AsyncMock(return_value=None)
            scan = AsyncMock()
            backend = ble.ControllerBLE(
                SimpleNamespace(discover=scan, find_device_by_address=find), Mock(), root)
            with self.assertRaisesRegex(ValueError, 'Сохранённый робот не ответил'):
                await backend.connect('aa:bb')
            find.assert_awaited_once_with('aa:bb', timeout=3)
            scan.assert_not_awaited()

    async def test_cache_is_written_after_controller_confirms_model(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            robot = SimpleNamespace(address='known', name='E6-RCU')
            characteristic = SimpleNamespace(uuid=ble.NOTIFY, properties=['notify', 'write'])
            service = SimpleNamespace(characteristics=[characteristic])
            client = SimpleNamespace(is_connected=True, services=SimpleNamespace(get_service=lambda _: service),
                                     connect=AsyncMock(), start_notify=AsyncMock(), disconnect=AsyncMock())
            backend = ble.ControllerBLE(SimpleNamespace(find_device_by_address=AsyncMock(return_value=robot)),
                                        Mock(return_value=client), root)
            with patch.object(ble, 'event'), patch.object(backend, 'request', AsyncMock(return_value=b'E6V234')):
                await backend.connect(robot.address)
            self.assertEqual(remembered_devices(root), [
                {'address': 'known', 'name': 'E6-RCU', 'controller': 'E6'}])
            other_session = ble.ControllerBLE(SimpleNamespace(discover=AsyncMock()), None, root)
            self.assertEqual((await other_session.scan())[0]['address'], robot.address)


if __name__ == '__main__':
    unittest.main()
