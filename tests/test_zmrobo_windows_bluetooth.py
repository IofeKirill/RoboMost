"""Exercise Windows BLE recovery without a physical controller."""
import asyncio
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


ADDRESS = '01:AB:23:CD:45:EF'
NAME = 'E6-RCU-0024'


def mock_client(service):
    return SimpleNamespace(
        is_connected=True,
        services=SimpleNamespace(get_service=Mock(return_value=service)),
        connect=AsyncMock(), start_notify=AsyncMock(), disconnect=AsyncMock(),
    )


class WindowsBluetoothTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        remember_device(self.root, ADDRESS, NAME, 'E6')
        self.pair_lookup = AsyncMock()
        self.find = AsyncMock(return_value=None)
        self.client = mock_client(SimpleNamespace(characteristics=[
            SimpleNamespace(uuid=ble.NOTIFY, properties=['notify', 'write']),
        ]))
        self.factory = Mock(return_value=self.client)
        scanner = SimpleNamespace(find_device_by_address=self.find, discover=AsyncMock())
        self.backend = ble.ControllerBLE(scanner, self.factory, self.root)
        self.backend.request = AsyncMock(return_value=b'E6V234')
        self.enterContext(patch.object(ble, 'WINDOWS', True))
        self.enterContext(patch.object(ble, 'windows_paired_device', self.pair_lookup))
        self.enterContext(patch.object(ble, 'event'))

    async def test_saved_windows_e6_prefers_live_exact_address(self):
        self.find.return_value = SimpleNamespace(address=ADDRESS, name=NAME)
        result = await self.backend.connect(ADDRESS.lower())
        self.assertEqual(result['controller'], 'E6')
        self.find.assert_awaited_once_with(ADDRESS.lower(), timeout=8)
        self.pair_lookup.assert_not_awaited()
        self.assertEqual(self.factory.call_args.kwargs['winrt'], {'use_cached_services': False})
        self.backend.request.assert_awaited_once_with(0x81, 6)

    async def test_paired_fallback_uses_uncached_gatt_and_verifies_model(self):
        self.pair_lookup.return_value = SimpleNamespace(address=ADDRESS, name='Bluetooth LE Device')
        result = await self.backend.connect(ADDRESS)
        self.assertEqual(result['controller'], 'E6')
        self.pair_lookup.assert_awaited_once_with(ADDRESS, NAME)
        self.client.services.get_service.assert_called_once_with(ble.SERVICE)
        self.assertEqual(self.factory.call_args.kwargs['winrt'], {'use_cached_services': False})
        self.backend.request.assert_awaited_once_with(0x81, 6)

    async def test_similar_name_cannot_change_saved_mac_address(self):
        self.pair_lookup.return_value = SimpleNamespace(address='01:AB:23:CD:45:FE', name=NAME)
        with self.assertRaisesRegex(ValueError, 'Сохранённый робот не ответил'):
            await self.backend.connect(ADDRESS)
        self.factory.assert_not_called()
        self.assertEqual(remembered_devices(self.root)[0]['address'], ADDRESS)

    async def test_other_firmware_cannot_overwrite_saved_e6(self):
        self.pair_lookup.return_value = SimpleNamespace(address=ADDRESS, name='E7')
        self.backend.request.return_value = b'E7V234'
        with self.assertRaisesRegex(ValueError, 'не подтвердило модель E6'):
            await self.backend.connect(ADDRESS)
        self.client.disconnect.assert_awaited_once()
        self.backend.request.assert_awaited_once_with(0x81, 6)
        self.assertEqual(remembered_devices(self.root)[0]['controller'], 'E6')

    async def test_found_without_ffe0_has_distinct_localized_message(self):
        self.find.return_value = SimpleNamespace(address=ADDRESS, name=NAME)
        self.client.services.get_service.return_value = None
        with self.assertRaisesRegex(ValueError, 'Устройство найдено.*FFE0') as raised:
            await self.backend.connect(ADDRESS)
        self.assertIn('The device was found', ble.connection_error_text(raised.exception, 'en'))
        self.client.disconnect.assert_awaited_once()
        self.backend.request.assert_not_awaited()

    async def test_paired_fallback_timeout_retains_saved_record(self):
        self.pair_lookup.return_value = SimpleNamespace(address=ADDRESS, name=NAME)
        self.client.connect.side_effect = asyncio.TimeoutError
        with self.assertRaisesRegex(ValueError, 'Сохранённый робот не ответил'):
            await self.backend.connect(ADDRESS)
        self.assertEqual(remembered_devices(self.root)[0]['address'], ADDRESS)

    async def test_powered_off_has_human_message_in_both_languages(self):
        error = RuntimeError('adapter error')
        error.reason = SimpleNamespace(name='POWERED_OFF')
        self.find.side_effect = error
        with self.assertRaises(RuntimeError) as raised:
            await self.backend.connect(ADDRESS)
        self.assertIn('Bluetooth на компьютере выключен', ble.connection_error_text(raised.exception, 'ru'))
        self.assertIn('Bluetooth is turned off', ble.connection_error_text(raised.exception, 'en-US'))
        self.pair_lookup.assert_not_awaited()

    async def test_explicit_scan_uses_fresh_advertisement_and_accepts_address_case(self):
        robot = SimpleNamespace(address=ADDRESS, name=None)
        advertisement = SimpleNamespace(local_name=NAME, service_uuids=[])
        self.backend.scanner.discover.return_value = {ADDRESS: (robot, advertisement)}
        self.assertEqual((await self.backend.scan(refresh=True))[0]['name'], NAME)
        self.assertEqual((await self.backend.connect(ADDRESS.lower()))['controller'], 'E6')
        self.find.assert_not_awaited()


if __name__ == '__main__':
    unittest.main()
