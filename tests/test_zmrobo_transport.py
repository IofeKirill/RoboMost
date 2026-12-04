"""Exercise the actual reused controller protocol without claiming hardware execution."""
import asyncio
from email.message import Message
from io import BytesIO
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, Mock, patch

ROOT = Path(__file__).resolve().parents[1] / 'runtime' / 'zmrobo' / 'transport'
sys.path.insert(0, str(ROOT))
import bluetooth_bridge as ble
from bluetooth_protocol import Replies, command, file_header, pages, firmware_version
from usb_identity import enrich_ports, match_usb_interfaces, windows_usb_interfaces
from usb_bridge import USBController
from controller_policy import unsupported_h_device
import firmware_update as firmware
from transliterate_program import prepare_program


class ProtocolTests(unittest.IsolatedAsyncioTestCase):
    def test_device_program_transliterates_names_without_changing_program_behavior(self):
        source = (
            'skorost = 7\r\n'
            'скорость = 3  # скорость\r\n'
            'def ехать(скорость):\r\n'
            '    def увеличить(значение):\r\n'
            '        nonlocal скорость\r\n'
            '        скорость += значение\r\n'
            '        return скорость\r\n'
            '    return увеличить(2)\r\n'
            'output = ехать(скорость=скорость), skorost, "скорость и ехать"\r\n'
        )
        name, translated = prepare_program('Моя программа.py', source)
        self.assertEqual(name, 'Moya_programma.py')
        self.assertIn('скорость и ехать', translated)
        self.assertIn('# скорость', translated)
        self.assertIn('skorost_2 = 3', translated)
        self.assertEqual(translated.count('\r\n'), source.count('\r\n'))
        namespace = {}
        exec(translated, namespace)
        self.assertEqual(namespace['output'], (5, 7, 'скорость и ехать'))

    def test_device_program_avoids_collisions_with_normalized_latin_names(self):
        _, translated = prepare_program('program.py', 'ｔ = 1\nт = 2\noutput = ｔ, т\n')
        namespace = {}
        exec(translated, namespace)
        self.assertIn('t_2 = 2', translated)
        self.assertEqual(namespace['output'], (1, 2))

    @unittest.skipUnless(sys.version_info >= (3, 12), 'F-string expression tokenization')
    def test_device_program_preserves_fstring_text_and_rewrites_expressions(self):
        source = 'ширина=3\nчисло=2\noutput = f"скорость: {число:>{ширина}}"\n'
        _, translated = prepare_program('program.py', source)
        self.assertIn('f"скорость: {chislo:>{shirina}}"', translated)
        namespace = {}
        exec(translated, namespace)
        self.assertEqual(namespace['output'], 'скорость:   2')

    def test_device_program_preserves_external_names_and_rewrites_local_members(self):
        source = (
            'from внешний import название as внешнее\n'
            'import модуль\n'
            'class Робот:\n'
            '    def ехать(self, число):\n'
            '        self.скорость = число\n'
            '        return self.скорость\n'
            'result = Робот().ехать(число=внешнее())\n'
            'модуль.функция(параметр=result)\n'
        )
        _, translated = prepare_program('program.py', source)
        self.assertIn('from внешний import название as vneshnee', translated)
        self.assertIn('import модуль\n', translated)
        self.assertIn('модуль.функция(параметр=result)', translated)
        self.assertIn('result = Robot().ekhat(chislo=vneshnee())', translated)
        self.assertIn('self.skorost = chislo', translated)

    def test_device_program_names_use_a_plain_latin_base(self):
        self.assertEqual(prepare_program('Новый проект.py', '')[0], 'Novyy_proekt.py')
        self.assertEqual(prepare_program('Сел.py', '')[0], 'Sel.py')
        self.assertEqual(prepare_program('Сель.py', '')[0], 'Sel.py')
        self.assertEqual(prepare_program('ASCII-name.py', 'print(1)'), ('ASCII-name.py', 'print(1)'))
        self.assertLessEqual(len(prepare_program('Программа' * 40 + '.py', '')[0]), 64)
        self.assertTrue(prepare_program('123 программа.py', '')[0].startswith('program_123_'))
        self.assertEqual(prepare_program('маин.py', '')[0], 'program_main.py')
        with self.assertRaisesRegex(ValueError, 'без пути'):
            prepare_program('../выход.py', '')

    def test_device_program_cli_reads_utf8_and_keeps_bom_and_line_endings(self):
        source = '\ufeffсчёт = 1\rprint(счёт)  # счёт\r'
        request = json.dumps({'filename': 'Проверка.py', 'source': source}, ensure_ascii=False)
        process = subprocess.run(
            [sys.executable, '-I', '-B', '-u', str(ROOT / 'transliterate_program.py')],
            input=(request + '\n').encode('utf-8'), capture_output=True, check=True, timeout=5,
        )
        result = json.loads(process.stdout)
        self.assertTrue(result['ok'])
        self.assertEqual(result['filename'], 'Proverka.py')
        self.assertRegex(result['owner'], r'^[a-f0-9]{32}$')
        self.assertEqual(result['source'], '\ufeffschyot = 1\rprint(schyot)  # счёт\r')

    async def test_translated_bluetooth_upload_names_are_numbered_and_reuse_owned_files(self):
        device = ble.ControllerBLE(None, None)
        owner = 'a' * 32
        device._require_idle_repl = AsyncMock()
        device._upload_query = AsyncMock(side_effect=(b"['SEL.PY', 'Sel_2.py']", b'False', b'False',
                                                       b"['Sel_3.py']", b'True'))
        device.upload_content = AsyncMock(side_effect=lambda filename, data: {'fileName': filename})
        self.assertEqual(await device.upload('Sel.py', 'print(1)', owner), {'fileName': 'Sel_3.py', 'translated': True})
        self.assertEqual(await device.upload('Sel.py', 'print(2)', owner), {'fileName': 'Sel_3.py', 'translated': True})
        self.assertEqual(device.upload_content.await_args.args,
                         ('Sel_3.py', b'print(2)\n# RoboMost source: ' + owner.encode('ascii') + b'\n'))

    async def test_translated_bluetooth_upload_requires_a_verifiable_file_list(self):
        device = ble.ControllerBLE(None, None)
        device._require_idle_repl = AsyncMock()
        device._upload_query = AsyncMock(return_value=b'None')
        device.upload_content = AsyncMock()
        with self.assertRaisesRegex(ValueError, 'список файлов'):
            await device.upload('Sel.py', 'print(1)', 'b' * 32)
        device.upload_content.assert_not_awaited()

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

    async def test_usb_scan_names_all_supported_models_from_their_paired_volumes(self):
        models = {'COM12': 'E6', 'COM13': 'M6', 'COM14': 'E7'}
        ports = [SimpleNamespace(device=address, description='USB Serial Device', serial_number=None,
                                 vid=0xF055, pid=0x9800) for address in models]
        identities = [dict(address=address, physicalId=f'USB {address}', mountpoints=[f'{letter}:\\'],
                           volumeLabels=[f'{model}-RCU'])
                      for (address, model), letter in zip(models.items(), 'DEF')]
        with patch('usb_bridge.serial_modules', return_value=(None, SimpleNamespace(comports=lambda: ports))), \
                patch('usb_bridge.windows_usb_interfaces', return_value={'ports': identities}), \
                patch('usb_bridge.probe_model') as probe:
            backend = USBController()
            self.assertTrue(all(not row['controller'] for row in await backend.scan()))
            await backend.identity_task
            self.assertEqual({key: row['controller'] for key, row in backend.scan_results.items()}, models)
            probe.assert_not_called()

    async def test_usb_auto_connect_reuses_the_live_confirmed_session_without_a_scan(self):
        backend = USBController()
        backend.serial = SimpleNamespace(is_open=True)
        backend.client = SimpleNamespace(is_connected=True)
        backend.reader = Mock(done=Mock(return_value=False))
        backend.address = 'COM14'
        backend.connected_usb = {'controller': 'E7', 'mountpoints': ['D:\\']}
        with patch('usb_bridge.sys', SimpleNamespace(platform='win32')), patch('usb_bridge.serial_modules') as modules:
            state = await backend.connect_usb('E7')
        self.assertEqual((state['address'], state['controller'], state['mountpoints']), ('COM14', 'E7', ['D:\\']))
        modules.assert_not_called()

    async def test_usb_auto_connect_reuses_the_confirmed_robot_after_com_number_changes(self):
        backend = USBController()
        backend.previous_usb = {'address': 'COM14', 'controller': 'E7', 'physicalId': 'original'}
        ports = [SimpleNamespace(device=address, description='USB Serial Device', serial_number=None,
                                 vid=0xF055, pid=0x9800) for address in ('COM14', 'COM15')]
        identities = [dict(address=address, physicalId=physical, mountpoints=[f'{letter}:\\'], volumeLabels=['E7-RCU'])
                      for address, physical, letter in [('COM14', 'other', 'D'), ('COM15', 'original', 'E')]]
        with patch('usb_bridge.sys', SimpleNamespace(platform='win32')), \
                patch('usb_bridge.serial_modules', return_value=(None, SimpleNamespace(comports=lambda: ports))), \
                patch('usb_bridge.windows_usb_interfaces', return_value={'ports': identities}), \
                patch.object(backend, 'connect', AsyncMock(return_value={'address': 'COM15'})) as connect:
            self.assertEqual((await backend.connect_usb('E7', 'COM14'))['address'], 'COM15')
            connect.assert_awaited_once_with('COM15', expected_model='E7')
            backend.previous_usb = {}
            with self.assertRaisesRegex(ValueError, 'несколько контроллеров'):
                await backend.connect_usb('E7')
            with self.assertRaisesRegex(ValueError, 'вручную'):
                await backend.connect_usb('E7', 'COM14')
            connect.assert_awaited_once()

    async def test_usb_recovery_cannot_switch_to_a_different_e7_with_old_port_number(self):
        backend = USBController()
        previous = {'address': 'COM14', 'controller': 'E7', 'physicalId': 'original'}
        port = SimpleNamespace(device='COM14', description='ZMROBO E7', serial_number=None, vid=0xF055, pid=0x9800)
        replacement = dict(address='COM14', physicalId='replacement', mountpoints=['D:\\'], volumeLabels=['E7-RCU'])
        with patch('usb_bridge.windows_usb_interfaces', return_value={'ports': [replacement]}), \
                patch('usb_bridge.probe_model') as probe:
            selected = await backend.auto_candidate(None, SimpleNamespace(comports=lambda: [port]), 'E7', previous)
        self.assertIsNone(selected)
        probe.assert_not_called()

    async def test_usb_recovery_rechecks_serial_number_before_using_a_com_port(self):
        backend = USBController()
        backend.scan_results = {'COM14': dict(address='COM14', serialNumber='original', vid=0xF055, pid=0x9800)}
        port = SimpleNamespace(device='COM14', description='ZMROBO E7', serial_number='replacement',
                               vid=0xF055, pid=0x9800)
        serial = Mock(Serial=Mock())
        with patch('usb_bridge.serial_modules', return_value=(serial, SimpleNamespace(comports=lambda: [port]))):
            with self.assertRaisesRegex(ConnectionError, 'изменился'):
                await backend.connect('COM14', expected_model='E7')
        serial.Serial.assert_not_called()

    async def test_usb_recovery_rechecks_physical_port_before_publishing_the_session(self):
        backend = USBController()
        backend.scan_results = {'COM14': dict(address='COM14', physicalId='original')}
        port = SimpleNamespace(device='COM14', description='ZMROBO E7', serial_number=None, vid=0xF055, pid=0x9800)
        serial = Mock(Serial=Mock(return_value=Mock()))
        response = b'\x00' * 6 + b'E7V123\x00' * 2
        with patch('usb_bridge.serial_modules', return_value=(serial, SimpleNamespace(comports=lambda: [port]))), \
                patch('usb_bridge.windows_usb_interfaces', return_value=[dict(address='COM14', physicalId='replacement')]), \
                patch.object(backend, 'switch_python', AsyncMock(return_value=response)), \
                patch.object(backend, 'request', AsyncMock(return_value=response)), \
                patch.object(backend, 'read_loop', AsyncMock()):
            with self.assertRaisesRegex(ConnectionError, 'изменился'):
                await backend.connect('COM14', expected_model='E7')
        self.assertIsNone(backend.address)
        self.assertFalse(backend.previous_usb)

    async def test_usb_read_loss_closes_serial_and_clears_state_without_replaying(self):
        backend = USBController()
        error = OSError(13, 'ClearCommError failed')
        serial = Mock(is_open=True, read=Mock(side_effect=error))
        backend.serial = serial
        backend.address = 'COM14'
        backend.name, backend.version = 'ZMROBO E7', '1.2.3'
        backend.connected_usb = {'controller': 'E7', 'physicalId': 'original'}
        backend.previous_usb = backend.connected_usb.copy()
        backend.client = SimpleNamespace(is_connected=True)
        backend.running = backend.raw = True
        backend.runtime_tail.extend(b'previous data')
        backend.firmware_offer = object()
        pending = backend.replies.expect(0x81)
        with patch('usb_bridge.event') as updates:
            await backend.read_loop()
            await backend.serial_close
            with self.assertRaisesRegex(ConnectionError, 'Связь USB'):
                await pending
            self.assertEqual(updates.call_count, 2)
            self.assertEqual(updates.call_args.kwargs['address'], 'COM14')
            self.assertIs(updates.call_args.kwargs['recoverable'], True)
            await backend.disconnect(stop=False, forget=False)
        serial.close.assert_called_once()
        serial.write.assert_not_called()
        self.assertEqual(backend.info(), dict(address=None, name=None, version=None, running=False))
        self.assertFalse(backend.raw or backend.runtime_tail or backend.connected_usb or backend.firmware_offer)
        self.assertEqual(backend.previous_usb['physicalId'], 'original')

    async def test_usb_manual_connect_cancels_slow_scan_and_checks_only_selected_port(self):
        backend = USBController()
        backend.identity_task = asyncio.create_task(asyncio.sleep(60))
        slow_scan = backend.identity_task
        port = SimpleNamespace(device='COM14', description='generic', serial_number=None, vid=0xF055, pid=0x9800)
        serial = Mock(Serial=Mock(return_value=Mock()))
        response = b'\x00' * 6 + b'E7V123\x00' * 2
        try:
            with patch('usb_bridge.sys', SimpleNamespace(platform='win32')), \
                    patch('usb_bridge.serial_modules', return_value=(serial, SimpleNamespace(comports=lambda: [port]))), \
                    patch('usb_bridge.windows_usb_interfaces', return_value=[dict(address='COM14', physicalId='selected')]) as lookup, \
                    patch.object(backend, 'switch_python', AsyncMock(return_value=response)), \
                    patch.object(backend, 'request', AsyncMock(return_value=response)), \
                    patch.object(backend, 'read_loop', AsyncMock()):
                state = await asyncio.wait_for(backend.connect('COM14'), 2)
            self.assertTrue(slow_scan.cancelled())
            self.assertEqual(state['controller'], 'E7')
            self.assertEqual(backend.previous_usb['physicalId'], 'selected')
            lookup.assert_called_once_with(['COM14'], 1.5)
        finally:
            await backend.disconnect(stop=False)

    async def test_usb_auto_connect_waits_briefly_for_the_serial_port_to_reappear(self):
        backend = USBController()
        e7 = SimpleNamespace(device='COM15', description='ZMROBO E7', serial_number=None, vid=0xF055, pid=0x9800)
        ports = SimpleNamespace(comports=Mock(side_effect=([], [e7])))
        with patch('usb_bridge.sys', SimpleNamespace(platform='win32')), \
                patch('usb_bridge.serial_modules', return_value=(None, ports)), \
                patch('usb_bridge.windows_usb_interfaces', return_value=[]) as identity, \
                patch.object(backend, 'connect', AsyncMock(return_value={'address': 'COM15'})) as connect:
            await backend.connect_usb('E7')
            identity.assert_called_once_with(['COM15'], 1.5)
            connect.assert_awaited_once_with('COM15', expected_model='E7')

    async def test_usb_auto_connect_validates_the_model_reported_by_the_serial_device(self):
        backend = USBController()
        port = SimpleNamespace(device='COM15', description='generic', serial_number=None, vid=0xF055, pid=0x9800)
        serial = Mock(Serial=Mock(return_value=Mock()))
        response = b'\x00' * 6 + b'E6V202\x00' * 2
        with patch('usb_bridge.serial_modules', return_value=(serial, SimpleNamespace(comports=lambda: [port]))), \
                patch.object(backend, 'switch_python', AsyncMock(return_value=response)), \
                patch.object(backend, 'request', AsyncMock(return_value=response)), \
                patch.object(backend, 'read_loop', AsyncMock()):
            with self.assertRaisesRegex(ValueError, 'не подтвердил модель E7'):
                await backend.connect('COM15', expected_model='E7')
        self.assertIsNone(backend.address)
        self.assertFalse(backend.previous_usb)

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
                self.address = 'mock-ble'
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
                self.address = 'mock-ble'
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

    async def test_ble_link_loss_clears_pending_state_and_reconnects_only_confirmed_e7(self):
        address = '01:02:03:04:05:06'
        device = SimpleNamespace(address=address, name='E7-RCU', metadata={})
        finder = AsyncMock(return_value=device)
        notification = SimpleNamespace(uuid=ble.NOTIFY, properties=['notify'])
        writer = SimpleNamespace(uuid=ble.WRITE, properties=['write'])
        service = SimpleNamespace(characteristics=[notification, writer])
        client = SimpleNamespace(is_connected=True, disconnect=AsyncMock(), connect=AsyncMock(), start_notify=AsyncMock(),
                                 services=SimpleNamespace(get_service=Mock(return_value=service)))
        constructor = Mock(return_value=client)
        backend = ble.ControllerBLE(SimpleNamespace(find_device_by_address=finder), constructor)
        backend.address = backend.ble_recovery_address = address
        backend.name, backend.version = 'E7-RCU', '1.2.3'
        backend.client = SimpleNamespace(is_connected=False)
        backend.tx = backend.rx = writer
        backend.running = backend.raw = True
        backend.runtime_tail.extend(b'previous data')
        stale = backend.client
        pending = backend.replies.expect(0x81)
        with patch.object(ble, 'event') as events:
            backend.disconnected(stale, backend.session)
            with self.assertRaisesRegex(ConnectionError, 'Bluetooth-соединение'):
                await pending
            self.assertIs(events.call_args.kwargs['recoverable'], True)
            self.assertEqual(backend.info(), dict(address=None, name=None, version=None, running=False))
            self.assertFalse(backend.raw or backend.runtime_tail or backend.tx or backend.rx)
            with self.assertRaises(ConnectionError):
                await backend.stop()
            approval = bytearray(command(0xA1)); approval[5] = 0x0d
            version = b'\x00' * 6 + b'E7V123\x00' * 2
            with patch.object(backend, 'request', AsyncMock(side_effect=(bytes(approval), version))) as request, \
                    patch.object(backend, 'stop', AsyncMock()) as stop:
                state = await backend.reconnect()
                self.assertEqual((state['address'], state['controller']), (address, 'E7'))
                self.assertEqual([call.args[0] for call in request.await_args_list], [0xA1, 0x81])
                stop.assert_not_awaited()
            finder.assert_awaited_once_with(address, timeout=3)
            backend.disconnected(stale, 0)
            self.assertEqual(backend.address, address)
            await backend.disconnect(stop=False)
            with self.assertRaisesRegex(ValueError, 'подтверждённого адреса'):
                await backend.reconnect()

    async def test_ble_gyro_upload_prevalidates_files_and_keeps_project_selected(self):
        backend = ble.ControllerBLE(None, None)
        operations = []

        async def upload(name, content):
            operations.append((name, content))
            return {'fileName': name, 'bytes': len(content)}

        async def play(source):
            operations.append(('play', source))
            return {'accepted': True}

        with patch.object(backend, 'upload_content', side_effect=upload), patch.object(backend, 'play', side_effect=play):
            with self.assertRaisesRegex(ValueError, 'GBK'):
                await backend.upload_gyro_program('main.py', 'print("😀")', 'import rcu')
            with self.assertRaisesRegex(ValueError, 'gyro_lib.py'):
                await backend.upload_gyro_program('GYRO_LIB.PY', 'print(1)', 'import rcu')
            self.assertFalse(operations)
            self.assertEqual(await backend.upload_gyro_program('main.py', 'print(1)', 'import rcu', play=True), {'accepted': True})
        self.assertEqual(operations, [('gyro_lib.py', b'import rcu'), ('main.py', b'print(1)'), ('play', 'print(1)')])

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

    def test_windows_usb_identity_matches_composite_root_with_a_shared_container(self):
        ports = [dict(address='COM12', rootId='root A', containerId='shared'),
                 dict(address='COM13', rootId='root B', containerId='shared')]
        disk_a = dict(rootId='root A', containerId='shared', device='disk A', mountpoints=['D:\\'],
                      volumeLabels=['E6-RCU'])
        disk_b = dict(rootId='root B', containerId='shared', device='disk B', mountpoints=['E:\\'],
                      volumeLabels=['M6-RCU'])
        matches, _ = match_usb_interfaces(ports, [disk_b, disk_a])
        self.assertEqual([row['mountpoints'] for row in matches], [['D:\\'], ['E:\\']])
        self.assertEqual(matches[1]['volumeLabels'], ['M6-RCU'])
        self.assertEqual(matches[1]['physicalId'], 'root B')
        matches, _ = match_usb_interfaces(ports, [disk_b, dict(disk_a, rootId='root B')])
        self.assertEqual(matches[1]['mountpoints'], [])

    def test_windows_container_fallback_rejects_conflicts_with_unselected_devices(self):
        port = dict(address='COM13', rootId='', containerId='shared')
        disk = dict(rootId='root B', containerId='shared', device='disk B', mountpoints=['D:\\'])
        matches, _ = match_usb_interfaces([port], [disk], ['COM13'])
        self.assertEqual(matches[0]['physicalId'], 'CONTAINER:shared')
        self.assertEqual(matches[0]['mountpoints'], ['D:\\'])
        matches, _ = match_usb_interfaces([port, dict(port, address='COM12')], [disk], ['COM13'])
        self.assertEqual(matches[0]['mountpoints'], [])
        matches, _ = match_usb_interfaces([port], [disk, dict(disk, device='disk C', mountpoints=[])])
        self.assertEqual(matches[0]['mountpoints'], [])
        matches, _ = match_usb_interfaces([dict(port, rootId='root C')], [disk])
        self.assertEqual(matches[0]['mountpoints'], [])

    @unittest.skipUnless(sys.platform == 'win32', 'Native Windows PnP snapshot')
    def test_native_windows_usb_snapshot_starts_without_a_robot(self):
        result = windows_usb_interfaces(['COM0'])
        self.assertEqual(result['strategy'], 'SetupAPI')
        self.assertEqual(result['ports'], [])
        self.assertIsInstance(result['diskDiagnostics'], list)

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

    def test_firmware_download_reports_bytes_and_rejects_truncation(self):
        data = b'a' * firmware.TRANSFER_CHUNK + b'b'
        headers = Message()
        headers['Content-Length'] = str(len(data))
        headers['Content-Type'] = 'application/octet-stream'
        url = firmware.ORIGIN + 'E6RCU/UPDATE.DAT'
        for content in (data, data[:-1]):
            progress = Mock()
            reply = BytesIO(content)
            reply.headers = headers
            opener = Mock()
            opener.open.return_value = reply
            with patch.object(firmware, 'build_opener', return_value=opener):
                if content == data:
                    self.assertEqual(firmware._read(url, firmware.MAX_FIRMWARE, progress), data)
                else:
                    with self.assertRaisesRegex(ValueError, 'полностью загрузить'):
                        firmware._read(url, firmware.MAX_FIRMWARE, progress)
            self.assertEqual(progress.call_args_list[0].args, (0, len(data)))
            self.assertEqual(progress.call_args_list[-1].args, (len(content), len(data)))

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

    def test_selected_firmware_storage_uses_exact_model_and_volume_guid(self):
        root = '\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\'
        for model in ('E6', 'M6', 'E7'):
            with self.subTest(model=model), patch.object(sys, 'platform', 'win32'), \
                    patch.object(firmware, '_windows_volume_path', return_value=root) as volume_path, \
                    patch.object(firmware, '_windows_storage_details', return_value=(model + '-RCU', 123)) as details:
                volume = firmware.firmware_storage_volume('j:/', root.upper().rstrip('\\'), model)
                self.assertEqual((volume.mount, volume.root, volume.device_number), ('J:/', root, 123))
                self.assertEqual([call.args for call in volume_path.call_args_list], [('J:\\',), ('J:\\',)])
                details.assert_called_once_with('J:\\', root)
                details.return_value = ('Other ' + model + '-RCU', 123)
                with self.assertRaisesRegex(ValueError, 'не соответствует модели'):
                    firmware.firmware_storage_volume('J:/', root, model)
                details.return_value = (model + '-RCU', 123)
                volume_path.side_effect = (root, root.replace('12345678', '87654321'))
                with self.assertRaisesRegex(ValueError, 'диск контроллера изменился'):
                    firmware.firmware_storage_volume('J:/', root, model)

    async def test_storage_firmware_has_no_serial_dependency_and_rechecks_at_write(self):
        for model in ('E6', 'M6', 'E7'):
            with self.subTest(model=model):
                backend = USBController()
                root = '\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\'
                volume = firmware.FirmwareVolume('J:/', root, model, 'disk-id', 123)
                manifest = ('2.1.7', firmware.ORIGIN + model + 'RCU/UPDATE.DAT')
                with patch.object(backend, 'firmware_identity', AsyncMock()) as serial, \
                        patch.object(backend, 'disconnect', AsyncMock()) as disconnect, \
                        patch('usb_bridge.official_manifest', return_value=manifest), \
                        patch('usb_bridge.firmware_storage_volume', return_value=volume) as storage, \
                        patch('usb_bridge.download_confirmed_firmware', return_value=b'firmware') as download, \
                        patch('usb_bridge.stage_firmware') as stage, patch('usb_bridge.event'):
                    result = await backend.check_storage_firmware('j:/', root, model)
                    self.assertEqual(result, dict(controller=model, latestVersion='2.1.7',
                                                  mountpoint='J:/', updateAvailable=True))
                    download.assert_not_called()
                    stage.assert_not_called()
                    installed = await backend.install_storage_firmware()
                    self.assertEqual(installed, dict(controller=model, version='2.1.7', mountpoint='J:/'))
                    self.assertEqual(download.call_args.args[:2], (model, manifest))
                    self.assertEqual(stage.call_args.args[:2], (volume, b'firmware'))
                    self.assertEqual(stage.call_args.args[2](), volume)
                    storage.assert_called_with('J:/', root, model)
                    with self.assertRaisesRegex(ValueError, 'Сначала проверь'):
                        await backend.install_storage_firmware()
                    serial.assert_not_awaited()
                    disconnect.assert_not_awaited()

    async def test_storage_firmware_rejects_replaced_disk_before_downloading(self):
        backend = USBController()
        root = '\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\'
        volume = firmware.FirmwareVolume('J:/', root, 'M6', 'disk-id', 123)
        replacement = firmware.FirmwareVolume('J:/', root, 'M6', 'disk-id', 456)
        manifest = ('2.1.7', firmware.ORIGIN + 'M6RCU/UPDATE.DAT')
        with patch('usb_bridge.official_manifest', return_value=manifest), \
                patch('usb_bridge.firmware_storage_volume', side_effect=(volume, replacement)), \
                patch('usb_bridge.download_confirmed_firmware') as download, \
                patch('usb_bridge.stage_firmware') as stage, patch('usb_bridge.event'):
            await backend.check_storage_firmware('J:/', root, 'M6')
            with self.assertRaisesRegex(ValueError, 'диск контроллера изменился'):
                await backend.install_storage_firmware()
            download.assert_not_called()
            stage.assert_not_called()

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
            progress = Mock()
            data = b'confirmed firmware'
            firmware.stage_firmware(volume, data, lambda: volume, progress)
            if sys.platform != 'darwin':
                self.assertEqual([call.args for call in progress.call_args_list],
                                 [('write', 0, len(data)), ('write', len(data), len(data)), ('commit',)])
            with self.assertRaisesRegex(FileExistsError, 'уже есть'):
                firmware.stage_firmware(volume, b'other firmware', lambda: volume)
            self.assertEqual(destination.read_bytes(), data)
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
                patch('usb_bridge.stage_firmware') as stage, patch('usb_bridge.event'), \
                patch.object(backend, 'disconnect', AsyncMock()):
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
            download.assert_called_once()
            self.assertEqual(download.call_args.args[:2], ('E6', manifest))
            self.assertEqual(stage.call_args.args[:2], (volume, b'firmware'))

    async def test_windows_firmware_shows_versions_before_usb_disk_and_retries_safely(self):
        backend = USBController()
        manifest = ('2.1.7', firmware.ORIGIN + 'E7RCU/UPDATE.DAT')
        volume = firmware.FirmwareVolume('G:/', 'G:/', 'controller', 'drive')
        stages = []

        def find_disk(address):
            self.assertEqual(address, 'COM7')
            self.assertEqual(stages[-1]['stage'], 'disk')
            self.assertEqual(stages[-1]['update']['latestVersion'], manifest[0])
            if len(stages) == 2:
                raise TimeoutError('Сопоставление USB-интерфейсов заняло больше 25 секунд.')
            return volume

        def on_event(name, **fields):
            if name == 'firmwareStatus':
                stages.append({**fields, 'update': fields['update'].copy()})

        with patch.object(sys, 'platform', 'win32'), \
                patch.object(backend, 'firmware_identity', AsyncMock(return_value=('COM7', 'E7', '2.1.6'))), \
                patch('usb_bridge.official_manifest', return_value=manifest), \
                patch('usb_bridge.firmware_volume', side_effect=find_disk), \
                patch('usb_bridge.stage_firmware') as stage, patch('usb_bridge.event', side_effect=on_event):
            result = await backend.check_firmware()
            self.assertEqual(stages[0]['update']['currentVersion'], '2.1.6')
            self.assertIn('25 секунд', result['installError'])
            self.assertNotIn('режим загрузки', result['installError'])
            self.assertNotIn('mountpoint', result)
            with self.assertRaisesRegex(ValueError, 'Сначала проверь'):
                await backend.install_firmware()
            result = await backend.check_firmware()
            self.assertEqual(result['mountpoint'], 'G:/')
            stage.assert_not_called()


class MemoryProtocolTests(unittest.IsolatedAsyncioTestCase):
    def controller(self, model, usb=False):
        backend = USBController() if usb else ble.ControllerBLE(None, None)
        backend.address = 'COM5' if usb else 'robot'
        backend.controller = model
        backend.client = SimpleNamespace(is_connected=True)
        backend.connected_usb = {'controller': model} if usb else {}
        return backend

    def fake_repl(self, backend, cells, failed_address=None):
        writes, packets = [], []

        def set_cell(address, value):
            if address == failed_address:
                raise OSError('EEPROM write failed')
            writes.append((address, value))
            cells[address] = value

        rcu = SimpleNamespace(GetData=cells.__getitem__, SetData=set_cell)
        reply_lines = []
        scope = {'__builtins__': {'print': lambda *parts: reply_lines.append(' '.join(map(str, parts))),
                                  '__import__': lambda name, *args, **kwargs: rcu}}

        async def write(packet):
            packets.append(packet)
            if packet in (b'\r\n', b'\x02'):
                response = b'\r\n>>> '
            else:
                reply_lines.clear()
                try:
                    exec(packet, scope)
                except OSError as error:
                    reply_lines.extend(['Traceback (most recent call last):', str(error)])
                response = packet + b''.join(line.encode() + b'\r\n' for line in reply_lines) + b'>>> '
            for start in range(0, len(response), 13):
                backend.notify(None, response[start:start + 13])

        backend.write = write
        return writes, packets

    @patch('bluetooth_bridge.event')
    async def test_memory_round_trip_on_each_model_for_usb_and_ble(self, _):
        for usb in (False, True):
            for model in ('E6', 'M6', 'E7'):
                with self.subTest(model=model, usb=usb):
                    backend = self.controller(model, usb=usb)
                    cells = dict.fromkeys(range(1, 157), 5)
                    writes, packets = self.fake_repl(backend, cells)
                    self.assertEqual(await backend.read_memory(list(range(1, 157))),
                                     {'cells': {str(i): 5 for i in range(1, 157)}})
                    self.assertEqual(await backend.write_memory({'1': 5, '128': 4095, '156': 0}),
                                     {'cells': {'1': 5, '128': 4095, '156': 0}})
                    self.assertEqual(writes, [(128, 4095), (156, 0)])
                    self.assertNotIn(b'\x03', packets)

    @patch('bluetooth_bridge.event')
    async def test_failed_write_preserves_only_verified_cells(self, _):
        backend = self.controller('E7')
        cells = {1: 5, 2: 5, 3: 5}
        writes, _ = self.fake_repl(backend, cells, failed_address=2)
        result = await backend.write_memory({'1': 0, '2': 0, '3': 0})
        self.assertEqual(result['cells'], {'1': 0})
        self.assertIn('EEPROM write failed', result['failed'])
        self.assertEqual(writes, [(1, 0)])
        self.assertEqual(cells, {1: 0, 2: 5, 3: 5})

    @patch('bluetooth_bridge.event')
    async def test_memory_validates_transaction_and_never_implicitly_stops(self, _):
        backend = self.controller('E6')
        _, packets = self.fake_repl(backend, {1: 17})
        with self.assertRaisesRegex(ValueError, 'адрес|Адрес'):
            await backend.read_memory([1, 157])
        for invalid in (-1, 4096, 8.5, True):
            with self.assertRaisesRegex(ValueError, 'Значение ячейки'):
                await backend.write_memory({'1': 4, '2': invalid})
        backend.running = True
        with self.assertRaisesRegex(ValueError, 'останови программу'):
            await backend.write_memory({'1': 0})
        backend.running, backend.raw = False, True
        with self.assertRaisesRegex(ValueError, 'останови программу'):
            await backend.read_memory([1])
        self.assertFalse(packets)
        backend.raw_idle = True
        self.assertEqual(await backend.read_memory([1]), {'cells': {'1': 17}})
        self.assertEqual(packets[0], b'\x02')


if __name__ == '__main__':
    unittest.main()
