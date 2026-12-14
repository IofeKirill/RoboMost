"""Persistent USB serial debug transport. File uploads remain on the USB disk."""
import asyncio
import json
import re
import time
import sys
from types import SimpleNamespace
from bluetooth_bridge import ControllerBLE, E6_PLAY_HEADER, emit, event
from bluetooth_protocol import Replies, command, firmware_version
from usb_identity import windows_usb_interfaces, enrich_ports
from controller_policy import unsupported_h_device, reject_unsupported_h_device
from firmware_update import (VOLUME_MODEL, download_confirmed_firmware, firmware_storage_volume,
                             firmware_version_key, firmware_volume, official_manifest, stage_firmware)


def serial_modules():
    try:
        import serial
        from serial.tools import list_ports
        return serial, list_ports
    except ImportError as error:
        raise ValueError('Не удалось загрузить библиотеку USB: ' + str(error) + '. Проверьте комплектность сборки ZMROBO или выбранный внешний Python.') from error


MODEL = re.compile(r'(?<![A-Z0-9])(E6|E7|M6)(?=V[0-9]|[-_ ]?RCU|[^A-Z0-9]|$)', re.I)
USB_IDS = {(0x1A86, 0x7523), (0x0483, 0x5740), (0xF055, 0x9800),
           (0xF055, 0x5740), (0x303A, 0x4012)}
QUICK_USB_LOOKUP = 1.5


def firmware_progress():
    loop = asyncio.get_running_loop()
    last_progress = None

    def report(stage, done=0, total=0):
        nonlocal last_progress
        percent = min(100, 100 * done // total) if total else -1
        if last_progress != (stage, percent):
            last_progress = (stage, percent)
            loop.call_soon_threadsafe(lambda: event('firmwareStatus', stage=stage, percent=percent))

    return report


def known_usb_serial(row):
    return bool(row.get('serialNumber') and row.get('vid') is not None and row.get('pid') is not None)


def known_usb_identity(row):
    return bool(row.get('physicalId') or known_usb_serial(row))


def controller_model(*values):
    for value in values:
        if isinstance(value, bytes):
            value = value.decode('ascii', errors='ignore')
        match = MODEL.search(value or '')
        if match:
            return match[1].upper()
    return ''


def matched_disk_model(row):
    # The label supplies a name for the picker. The actual connection still
    # takes its model from the controller's serial response.
    mounts = row.get('mountpoints') or []
    labels = row.get('volumeLabels') or []
    if len(mounts) == len(labels) == 1:
        match = VOLUME_MODEL.fullmatch(labels[0].strip())
        if match:
            return match[1].upper()
    return ''


def usb_candidates(ports, hidden):
    rows = []
    for port in ports:
        description = port.description or ''
        metadata = (description, getattr(port, 'manufacturer', None), getattr(port, 'product', None))
        model = controller_model(*metadata)
        labelled = model or any(word in description.lower() for word in ('zmrobo', 'joinmax'))
        if not labelled and (port.vid, port.pid) not in USB_IDS:
            continue
        if unsupported_h_device(*metadata):
            hidden.add(port.device)
            continue
        if 'arduino' in description.lower():
            continue
        rows.append(dict(address=port.device, name=description or 'USB COM', controller=model,
                         serialNumber=port.serial_number, vid=port.vid, pid=port.pid,
                         location=getattr(port, 'location', None), present=True))
    return rows


def same_usb_device(previous, current):
    physical = previous.get('physicalId')
    # A serial number is stronger evidence than the generated Windows USB
    # instance ID, which can reflect the port where a serial-less unit sits.
    if known_usb_serial(previous):
        return all(previous.get(field) == current.get(field) for field in ('serialNumber', 'vid', 'pid'))
    return bool(physical and physical == current.get('physicalId'))


def probe_model(serial, address):
    # Read-only version enquiry. Opening a generic COM port is not enough
    # evidence to identify a ZMROBO controller.
    try:
        probe = serial.Serial(baudrate=115200, timeout=.075, write_timeout=.12)
        probe.dtr = False
        probe.rts = False
        probe.port = address
        with probe:
            probe.reset_input_buffer()
            probe.write(command(0x81))
            deadline = time.monotonic() + (.6 if sys.platform == 'win32' else .23)
            response = b''
            header = b'\x86\xAB\x14\xE8\x81'
            while time.monotonic() < deadline:
                response += probe.read(20)
                index = response.find(header)
                if index >= 0 and index + 20 <= len(response):
                    frame = response[index:index + 20]
                    if firmware_version(frame):
                        return controller_model(frame[6:18])
                    response = response[index + 1:]
    except (OSError, ValueError):
        pass
    return ''


class USBController(ControllerBLE):
    def __init__(self):
        super().__init__(None, None)
        self.serial = None
        self.reader = None
        self.serial_close = None
        self.identity_task = None
        self.model_probes = {}
        self.firmware_offer = None
        self.storage_firmware_offer = None
        self.hidden_addresses = set()
        self.connected_usb = {}
        self.previous_usb = {}
        self.prepare_opcodes = ()  # USB uses SwitchPython 80/10, not Bluetooth-only UI 90.

    async def scan(self):
        serial, ports = serial_modules()
        await self.cancel_scan()
        found = await asyncio.to_thread(ports.comports)
        self.hidden_addresses.clear()
        rows = usb_candidates(found, self.hidden_addresses)
        if sys.platform == 'win32':
            for row in rows:
                if not row['controller']:
                    row['identifying'] = True
        self.scan_results = {row['address']: row for row in rows}
        self.identity_task = asyncio.create_task(self.enrich(rows, serial))
        return rows

    async def cancel_scan(self):
        if self.identity_task is not None:
            self.identity_task.cancel()
            await asyncio.gather(self.identity_task, return_exceptions=True)
            self.identity_task = None

    async def probe_address(self, serial, address):
        if self.connected_to(address):
            return self.connected_usb.get('controller', '')
        task = self.model_probes.get(address)
        if task is None:
            task = asyncio.create_task(asyncio.to_thread(probe_model, serial, address))
            self.model_probes[address] = task

            def cleanup_probe(completed):
                self.model_probes.pop(address, None)
                if not completed.cancelled():
                    completed.exception()

            task.add_done_callback(cleanup_probe)
        # A cancelled picker refresh must not free a probe while the worker
        # still has that COM port open.
        return await asyncio.shield(task)

    async def enrich(self, rows, serial):
        async def identify(row):
            return (row['controller'] or matched_disk_model(row)
                    or await self.probe_address(serial, row['address']))

        async def volumes():
            try:
                identity = await asyncio.to_thread(windows_usb_interfaces, [row['address'] for row in rows])
                if isinstance(identity, dict):
                    event('log', message='Диагностика USB-сопоставления: ' + json.dumps(identity, ensure_ascii=False))
                    identity = identity['ports']
                return enrich_ports(rows, identity)
            except (OSError, RuntimeError, ValueError, TimeoutError) as error:
                event('log', message='Сопоставление USB-интерфейсов: ' + str(error))
                return rows

        # Disk matching runs after the provisional list was returned. Do not
        # open a generic serial port for probing if its volume identifies H-RCU.
        with_volumes = await volumes()
        self.hidden_addresses.update(row['address'] for row in with_volumes if unsupported_h_device(row))
        valid = [row for row in with_volumes if row['address'] not in self.hidden_addresses]
        self.scan_results = {row['address']: row for row in valid}
        models = await asyncio.gather(*(identify(row) for row in valid))
        enriched = [dict(row, controller=model) for row, model in zip(valid, models)]
        for row in enriched:
            row.pop('identifying', None)
        self.scan_results = {row['address']: row for row in enriched}
        event('devicesUpdated', devices=enriched)

    def info(self):
        state = super().info()
        if self.connected_usb:
            state.update(controller=self.connected_usb['controller'],
                         mountpoints=self.connected_usb.get('mountpoints', []))
        return state

    def connected_to(self, address):
        return (self.serial is not None and self.serial.is_open and self.client is not None
                and self.client.is_connected and self.reader is not None and not self.reader.done()
                and address == self.address)

    async def auto_candidate(self, serial, ports, controller, previous):
        self.hidden_addresses.clear()
        rows = usb_candidates(await asyncio.to_thread(ports.comports), self.hidden_addresses)
        if not rows:
            return None
        try:
            identity = await asyncio.to_thread(windows_usb_interfaces, [row['address'] for row in rows], QUICK_USB_LOOKUP)
            rows = enrich_ports(rows, identity['ports'] if isinstance(identity, dict) else identity)
        except (OSError, RuntimeError, ValueError) as error:
            event('log', message='Автоподключение USB: ' + str(error))
        self.hidden_addresses.update(row['address'] for row in rows if unsupported_h_device(row))
        valid = [(row, row['controller'] or matched_disk_model(row))
                 for row in rows if row['address'] not in self.hidden_addresses]
        if previous:
            matching = [row for row, model in valid if model in ('', controller) and same_usb_device(previous, row)]
        else:
            matching = [row for row, model in valid if model == controller]
        if not matching:
            if previous:
                return None
            generic = [row for row, model in valid if not model]
            detected = await asyncio.gather(*(self.probe_address(serial, row['address']) for row in generic))
            matching = [row for row, model in zip(generic, detected) if model == controller]
        if len(matching) > 1:
            raise ValueError(f'Найдено несколько контроллеров ZMROBO {controller}. Выбери нужный в окне «Подключить».')
        return matching[0] if matching else None

    async def connect_usb(self, controller, preferred_address=None):
        if sys.platform != 'win32' or controller not in ('E6', 'E7', 'M6'):
            raise ValueError('Укажи модель контроллера ZMROBO для автоподключения по USB.')
        if self.connected_to(self.address) and self.connected_usb.get('controller') == controller:
            return self.info()
        await self.cancel_scan()
        await self.disconnect(stop=False, forget=False)
        serial, ports = serial_modules()
        previous = self.previous_usb
        if previous.get('controller') != controller:
            previous = {}
        if (previous and not known_usb_identity(previous)) or (preferred_address and not previous):
            raise ValueError(f'Не удалось подтвердить, какой {controller} был подключён. Выбери его COM-порт вручную.')

        deadline = time.monotonic() + 4
        while True:
            row = await self.auto_candidate(serial, ports, controller, previous)
            if row:
                self.scan_results = {row['address']: row}
                try:
                    return await self.connect(row['address'], expected_model=controller)
                except (OSError, asyncio.TimeoutError) as error:
                    if time.monotonic() >= deadline:
                        raise ConnectionError(f'Контроллер ZMROBO {controller} не ответил по USB.') from error
            if time.monotonic() >= deadline:
                if previous:
                    raise ConnectionError(f'Прежний контроллер ZMROBO {controller} ещё не появился по USB. '
                                          'Подключи блок и повтори команду или выбери COM-порт вручную.')
                raise ConnectionError(f'Контроллер ZMROBO {controller} не найден по USB.')
            await asyncio.sleep(.2)

    async def connect(self, address, expected_model=None):
        if not isinstance(address, str) or not address:
            raise ValueError('Выберите COM-порт контроллера.')
        reject_unsupported_h_device(address, self.scan_results.get(address, {}),
                                    self.name if address == self.address else None)
        if self.connected_to(address):
            return self.info()
        await self.disconnect(forget=expected_model is None)
        await self.cancel_scan()
        # Skip the full discovery pass when the user has already picked a
        # COM port. Finish only the probe that may hold that particular port.
        probe = self.model_probes.get(address)
        if probe is not None:
            await asyncio.shield(probe)
        row = self.scan_results.get(address, {})
        if sys.platform == 'win32' and not expected_model and not row.get('physicalId'):
            try:
                identity = await asyncio.to_thread(windows_usb_interfaces, [address], QUICK_USB_LOOKUP)
                row = enrich_ports([dict(row, address=address)], identity['ports'] if isinstance(identity, dict) else identity)[0]
            except (OSError, RuntimeError, ValueError) as error:
                event('log', message='Подключение USB: ' + str(error))
        reject_unsupported_h_device(row)
        if address in self.hidden_addresses:
            raise ValueError('Контроллер H-RCU больше не поддерживается в RoboMost.')
        serial, ports = serial_modules()
        available = await asyncio.to_thread(ports.comports)
        found = next((p for p in available if p.device == address), None)
        if found is None:
            if expected_model:
                raise ConnectionError('COM-порт контроллера исчез во время USB-подключения.')
            raise ValueError('COM-порт больше не доступен. Повторите поиск по USB.')
        reject_unsupported_h_device(found.description, getattr(found, 'manufacturer', None),
                                    getattr(found, 'product', None))
        serial_identity = dict(serialNumber=getattr(found, 'serial_number', None),
                               vid=getattr(found, 'vid', None), pid=getattr(found, 'pid', None))
        if expected_model and known_usb_serial(row) and not same_usb_device(row, serial_identity):
            raise ConnectionError('Контроллер на выбранном COM-порту изменился.')
        self.serial = await asyncio.to_thread(serial.Serial, port=address, baudrate=115200, timeout=0.1, write_timeout=2)
        self.address = address
        self.name = found.description or 'USB COM'
        self.replies = Replies()
        self.client = SimpleNamespace(is_connected=True)
        self.reader = asyncio.create_task(self.read_loop())
        try:
            usb = await self.switch_python(1.5 if expected_model else 5)
            frame = await self.request(0x81, 1.5 if expected_model else 6)
            self.version = firmware_version(frame)
            if not self.version:
                raise ValueError('COM-порт открыт, но ответ контроллера не распознан. Проверьте выбранный порт.')
            model = controller_model(frame[6:18], usb[6:18])
            if expected_model and model != expected_model:
                raise ValueError(f'Подключённый контроллер не подтвердил модель {expected_model}.')
            if expected_model and row.get('physicalId') and not known_usb_serial(row):
                # With no hardware serial number, check the selected physical
                # port again while this serial session is open.
                try:
                    identity = await asyncio.to_thread(windows_usb_interfaces, [address], QUICK_USB_LOOKUP)
                    fresh = enrich_ports([dict(serial_identity, address=address)],
                                         identity['ports'] if isinstance(identity, dict) else identity)[0]
                except (OSError, RuntimeError, ValueError) as error:
                    raise ConnectionError('Не удалось подтвердить адрес прежнего USB-контроллера.') from error
                if not same_usb_device(row, fresh):
                    raise ConnectionError('Контроллер на выбранном COM-порту изменился.')
                reject_unsupported_h_device(fresh)
                row = fresh
            self.require_connection()
            if model:
                self.name = 'ZMROBO ' + model
            self.connected_usb = dict(row, address=address, controller=model, **serial_identity)
            if model:
                self.previous_usb = self.connected_usb
            info = self.info()
            event('state', **info)
            return info
        except BaseException:
            await self.disconnect(stop=False, forget=False)
            raise

    async def switch_python(self, timeout=5):
        packet = bytearray(command(0x80))
        packet[5] = 0x10
        reply = await self.exchange(bytes(packet), b'\x86\xAB\x14\xE8\x80', 20, timeout)
        if not any(model in reply[6:18] for model in (b'E6', b'E7', b'M6')) or b'USB' not in reply[6:18]:
            raise ValueError('Выбранный COM-порт не подтвердил USB-режим контроллера.')
        return reply

    async def firmware_identity(self):
        if self.client is None or not self.client.is_connected or self.serial is None or not self.serial.is_open:
            raise ConnectionError('Подключи контроллер ZMROBO по USB.')
        if self.running or self.raw:
            raise ValueError('Останови программу на контроллере перед проверкой обновления.')
        frame = await self.request(0x81, 6)
        model = controller_model(frame[6:18])
        version = firmware_version(frame[6:18])
        if not model or not version or model != controller_model(self.name):
            raise ValueError('Контроллер не подтвердил модель и текущую версию прошивки.')
        return self.address, model, version

    async def check_firmware(self):
        self.firmware_offer = None
        identity = await self.firmware_identity()
        address, model, current = identity
        windows = sys.platform == 'win32'
        if windows:
            event('firmwareStatus', stage='server', update=dict(controller=model, currentVersion=current))
        manifest = await asyncio.to_thread(official_manifest, model)
        available = firmware_version_key(manifest[0]) > firmware_version_key(current)
        result = dict(controller=model, currentVersion=current, latestVersion=manifest[0], updateAvailable=available)
        offer = None
        if available:
            if windows:
                event('firmwareStatus', stage='disk', update=result)
            disk_error = None
            try:
                volume = await asyncio.to_thread(firmware_volume, address)
            except (OSError, RuntimeError, ValueError) as error:
                event('log', message='Сопоставление диска для прошивки: ' + str(error))
                disk_error = str(error)
                volume = None
            if volume is None:
                if windows:
                    details = disk_error or 'Не удалось сопоставить USB-диск с COM-портом контроллера.'
                    result['installError'] = (details + '\nПроверь, виден ли диск контроллера в Проводнике, '
                                              'и повтори проверку.')
                else:
                    result['installError'] = ('Не найден USB-диск этого контроллера. Открой режим загрузки на блоке, '
                                              'подключись по USB и проверь снова.')
            else:
                offer = (identity, manifest, volume)
                result['mountpoint'] = volume.mount
        if await self.firmware_identity() != identity:
            raise ValueError('Контроллер изменился. Проверь обновление снова.')
        self.firmware_offer = offer
        return result

    async def install_firmware(self):
        offer = self.firmware_offer
        self.firmware_offer = None
        if offer is None:
            raise ValueError('Сначала проверь обновление для подключённого контроллера.')
        identity, manifest, volume = offer
        address, model, _ = identity
        if await self.firmware_identity() != identity:
            raise ValueError('Контроллер изменился. Проверь обновление снова.')
        windows = sys.platform == 'win32'
        if windows:
            progress = firmware_progress()
            event('firmwareStatus', stage='download')
            data = await asyncio.to_thread(download_confirmed_firmware, model, manifest,
                                           lambda done, total: progress('download', done, total))
        else:
            data = await asyncio.to_thread(download_confirmed_firmware, model, manifest)
        if await self.firmware_identity() != identity:
            raise ValueError('Контроллер изменился. Проверь обновление снова.')
        if windows:
            event('firmwareStatus', stage='verifyDisk')
            await asyncio.to_thread(stage_firmware, volume, data, lambda: firmware_volume(address), progress)
        else:
            await asyncio.to_thread(stage_firmware, volume, data, lambda: firmware_volume(address))
        try:
            await self.disconnect(stop=False)
        except OSError as error:
            event('log', message='После записи прошивки USB-порт не удалось закрыть: ' + str(error))
        return dict(controller=model, version=manifest[0], mountpoint=volume.mount)

    async def check_storage_firmware(self, mount, volume_id, model):
        self.storage_firmware_offer = None
        event('firmwareStatus', stage='disk')
        volume = await asyncio.to_thread(firmware_storage_volume, mount, volume_id, model)
        event('firmwareStatus', stage='server', update=dict(controller=model))
        manifest = await asyncio.to_thread(official_manifest, model)
        self.storage_firmware_offer = (model, manifest, volume)
        return dict(controller=model, latestVersion=manifest[0], mountpoint=volume.mount, updateAvailable=True)

    async def install_storage_firmware(self):
        offer = self.storage_firmware_offer
        self.storage_firmware_offer = None
        if offer is None:
            raise ValueError('Сначала проверь прошивку для выбранного USB-диска.')
        model, manifest, volume = offer

        def verify_volume():
            return firmware_storage_volume(volume.mount, volume.root, model)

        event('firmwareStatus', stage='verifyDisk')
        if await asyncio.to_thread(verify_volume) != volume:
            raise ValueError('USB-диск контроллера изменился. Выбери диск снова.')
        progress = firmware_progress()
        event('firmwareStatus', stage='download')
        data = await asyncio.to_thread(download_confirmed_firmware, model, manifest,
                                       lambda done, total: progress('download', done, total))
        event('firmwareStatus', stage='verifyDisk')
        await asyncio.to_thread(stage_firmware, volume, data, verify_volume, progress)
        return dict(controller=model, version=manifest[0], mountpoint=volume.mount)

    async def play(self, source):
        self.require_connection()
        if self.running or self.raw:
            await self.stop()
        # A memory read leaves the E6 in a live Python session. Verify the
        # prompt before requesting another device mode change on that link.
        if (isinstance(source, str) and source.startswith(E6_PLAY_HEADER)
                and self.info().get('controller') == 'E6'):
            try:
                await self._require_idle_repl()
            except TimeoutError:
                await self.switch_python()
        else:
            await self.switch_python()
        return await super().play(source)

    async def write(self, data):
        self.require_connection()
        serial = self.serial
        if serial is None or not serial.is_open:
            raise ConnectionError('USB COM-порт отключён.')
        try:
            written = await asyncio.to_thread(serial.write, data)
            if written != len(data):
                raise IOError('COM-порт принял не все байты команды.')
            await asyncio.to_thread(serial.flush)
        except OSError as error:
            if sys.platform == 'win32' and serial is self.serial:
                self.usb_lost(error, serial, reject_reply=False)
                raise ConnectionError('Связь USB с контроллером прервалась.') from error
            raise

    async def close_lost_serial(self, serial):
        try:
            await asyncio.to_thread(serial.close)
        except OSError as error:
            event('log', message='Не удалось закрыть отключившийся COM-порт: ' + str(error))

    def usb_lost(self, error, serial, reject_reply=True):
        if serial is not self.serial or not self.client or not self.client.is_connected or self.closing:
            return
        address = self.address
        self.client.is_connected = False
        self.clear_link()
        self.connected_usb = {}
        self.firmware_offer = None
        pending = self.replies.pending
        if reject_reply and pending is not None and not pending.done():
            pending.set_exception(ConnectionError('Связь USB с контроллером прервалась.'))
        event('log', message=f'USB {address}: {error}')
        event('disconnected', address=address, recoverable=known_usb_identity(self.previous_usb),
              message='Связь USB с контроллером прервалась.')
        self.serial_close = asyncio.create_task(self.close_lost_serial(serial))

    async def read_loop(self):
        serial = self.serial
        try:
            while serial is self.serial and serial is not None and serial.is_open:
                data = await asyncio.to_thread(serial.read, 256)
                if data and serial is self.serial and self.address:
                    self.notify(None, data)
        except asyncio.CancelledError:
            raise
        except Exception as error:
            self.usb_lost(error, serial)
        else:
            if serial is not None:
                self.usb_lost(ConnectionError('COM-порт закрылся.'), serial)

    async def disconnect(self, stop=True, forget=True):
        if forget:
            self.previous_usb = {}
        self.firmware_offer = None
        if self.serial is not None:
            try:
                if stop and self.client is not None and self.client.is_connected and (self.running or self.raw):
                    await self.stop()
            finally:
                self.closing = True
                try:
                    if self.serial_close is not None:
                        await self.serial_close
                    else:
                        await asyncio.to_thread(self.serial.close)
                finally:
                    if self.reader is not None:
                        self.reader.cancel()
                        await asyncio.gather(self.reader, return_exceptions=True)
                    self.serial = self.reader = self.client = self.serial_close = None
                    self.clear_link()
                    self.connected_usb = {}
                    self.closing = False
                    event('state', **self.info())
        return self.info()


async def main():
    backend = USBController()
    event('ready')
    try:
        while True:
            line = await asyncio.to_thread(sys.stdin.readline)
            if not line:
                break
            request = {}
            try:
                request = json.loads(line)
                action = request.get('action')
                if action == 'scan':
                    result = await backend.scan()
                elif action == 'connect':
                    result = await backend.connect(request.get('address'))
                elif action == 'connect_usb':
                    result = await backend.connect_usb(request.get('controller'), request.get('address'))
                elif action == 'play':
                    result = await backend.play(request.get('source'))
                elif action == 'stop':
                    result = await backend.stop()
                elif action == 'read_memory':
                    result = await backend.read_memory(request.get('addresses'))
                elif action == 'write_memory':
                    result = await backend.write_memory(request.get('cells'))
                elif action == 'check_firmware':
                    result = await backend.check_firmware()
                elif action == 'install_firmware':
                    result = await backend.install_firmware()
                elif action == 'check_storage_firmware':
                    result = await backend.check_storage_firmware(request.get('mountpoint'), request.get('volumeId'),
                                                                  request.get('controller'))
                elif action == 'install_storage_firmware':
                    result = await backend.install_storage_firmware()
                elif action == 'disconnect':
                    result = await backend.disconnect()
                else:
                    raise ValueError('Неизвестная команда USB-отладки.')
                emit({'id': request.get('id'), 'ok': True, 'result': result})
            except Exception as error:
                emit({'id': request.get('id') if isinstance(request, dict) else None, 'ok': False, 'error': str(error) or type(error).__name__})
    finally:
        if backend.identity_task is not None:
            backend.identity_task.cancel()
        try:
            await backend.disconnect()
        except Exception as error:
            event('log', message='При завершении USB-отладки: ' + str(error))


if __name__ == '__main__':
    asyncio.run(main())
