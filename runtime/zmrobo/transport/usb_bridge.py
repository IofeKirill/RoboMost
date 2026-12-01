"""Persistent USB serial debug transport. File uploads remain on the USB disk."""
import asyncio
import json
import re
import time
import sys
from types import SimpleNamespace
from bluetooth_bridge import ControllerBLE, emit, event
from bluetooth_protocol import Replies, command, firmware_version
from usb_identity import windows_usb_interfaces, enrich_ports
from controller_policy import unsupported_h_device, reject_unsupported_h_device
from firmware_update import (download_confirmed_firmware, firmware_version_key, firmware_volume,
                             official_manifest, stage_firmware)


def serial_modules():
    try:
        import serial
        from serial.tools import list_ports
        return serial, list_ports
    except ImportError as error:
        raise ValueError('Не удалось загрузить библиотеку USB: ' + str(error) + '. Проверьте комплектность сборки ZMROBO или выбранный внешний Python.') from error


MODEL = re.compile(r'(?<![A-Z0-9])(E6|E7|M6)(?=V[0-9]|[-_ ]?RCU|[^A-Z0-9]|$)', re.I)
VOLUME_MODEL = re.compile(r'(E6|E7|M6)[- _]?RCU\Z', re.I)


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
        self.identity_task = None
        self.firmware_offer = None
        self.hidden_addresses = set()
        self.prepare_opcodes = ()  # USB uses SwitchPython 80/10, not Bluetooth-only UI 90.

    async def scan(self):
        serial, ports = serial_modules()
        known = {(0x1A86, 0x7523), (0x0483, 0x5740), (0xF055, 0x9800),
                 (0xF055, 0x5740), (0x303A, 0x4012)}
        if self.identity_task is not None:
            self.identity_task.cancel()
        found = await asyncio.to_thread(ports.comports)
        self.hidden_addresses.clear()
        rows = []
        for port in found:
            description = port.description or ''
            metadata = (description, getattr(port, 'manufacturer', None), getattr(port, 'product', None))
            model = controller_model(*metadata)
            labelled = model or any(word in description.lower() for word in ('zmrobo', 'joinmax'))
            if not labelled and (port.vid, port.pid) not in known:
                continue
            if unsupported_h_device(*metadata):
                self.hidden_addresses.add(port.device)
                continue
            if 'arduino' in description.lower():
                continue
            rows.append(dict(address=port.device, name=description or 'USB COM', controller=model,
                             serialNumber=port.serial_number, vid=port.vid, pid=port.pid,
                             location=getattr(port, 'location', None), present=True))
            if sys.platform == 'win32' and not model:
                rows[-1]['identifying'] = True
        self.scan_results = {row['address']: row for row in rows}
        self.identity_task = asyncio.create_task(self.enrich(rows, serial))
        return rows

    async def enrich(self, rows, serial):
        async def identify(row):
            return (row['controller'] or matched_disk_model(row)
                    or await asyncio.to_thread(probe_model, serial, row['address']))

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
        models = await asyncio.gather(*(identify(row) for row in valid))
        enriched = [dict(row, controller=model) for row, model in zip(valid, models)]
        for row in enriched:
            row.pop('identifying', None)
        self.scan_results = {row['address']: row for row in enriched}
        event('devicesUpdated', devices=enriched)

    async def connect(self, address):
        if not isinstance(address, str) or not address:
            raise ValueError('Выберите COM-порт контроллера.')
        reject_unsupported_h_device(address, self.scan_results.get(address, {}),
                                    self.name if address == self.address else None)
        if self.serial is not None and self.serial.is_open and self.client is not None and self.client.is_connected and address == self.address:
            return self.info()
        await self.disconnect()
        if self.identity_task is not None:
            await asyncio.gather(self.identity_task, return_exceptions=True)
        if address in self.hidden_addresses:
            raise ValueError('Контроллер H-RCU больше не поддерживается в RoboMost.')
        serial, ports = serial_modules()
        available = await asyncio.to_thread(ports.comports)
        found = next((p for p in available if p.device == address), None)
        if found is None:
            raise ValueError('COM-порт больше не доступен. Повторите поиск по USB.')
        reject_unsupported_h_device(found.description, getattr(found, 'manufacturer', None),
                                    getattr(found, 'product', None))
        self.serial = await asyncio.to_thread(serial.Serial, port=address, baudrate=115200, timeout=0.1, write_timeout=2)
        self.address = address
        self.name = found.description or 'USB COM'
        self.replies = Replies()
        self.client = SimpleNamespace(is_connected=True)
        self.reader = asyncio.create_task(self.read_loop())
        try:
            usb = await self.switch_python()
            frame = await self.request(0x81, 6)
            self.version = firmware_version(frame)
            if not self.version:
                raise ValueError('COM-порт открыт, но ответ контроллера не распознан. Проверьте выбранный порт.')
            model = controller_model(frame[6:18], usb[6:18])
            if model:
                self.name = 'ZMROBO ' + model
            row = self.scan_results.get(address, {})
            info = dict(self.info(), controller=model, mountpoints=row.get('mountpoints', []))
            event('state', **info)
            return info
        except BaseException:
            await self.disconnect(stop=False)
            raise

    async def switch_python(self):
        packet = bytearray(command(0x80))
        packet[5] = 0x10
        reply = await self.exchange(bytes(packet), b'\x86\xAB\x14\xE8\x80', 20)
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
            loop = asyncio.get_running_loop()
            last_progress = None

            def progress(stage, done=0, total=0):
                nonlocal last_progress
                percent = min(100, 100 * done // total) if total else -1
                if last_progress != (stage, percent):
                    last_progress = (stage, percent)
                    loop.call_soon_threadsafe(lambda: event('firmwareStatus', stage=stage, percent=percent))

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

    async def play(self, source):
        self.require_connection()
        if self.running or self.raw:
            await self.stop()
        await self.switch_python()
        return await super().play(source)

    async def write(self, data):
        self.require_connection()
        if self.serial is None or not self.serial.is_open:
            raise ConnectionError('USB COM-порт отключён.')
        written = await asyncio.to_thread(self.serial.write, data)
        if written != len(data):
            raise IOError('COM-порт принял не все байты команды.')
        await asyncio.to_thread(self.serial.flush)

    async def read_loop(self):
        try:
            while self.serial is not None and self.serial.is_open:
                data = await asyncio.to_thread(self.serial.read, 256)
                if data:
                    self.notify(None, data)
        except asyncio.CancelledError:
            raise
        except Exception as error:
            if self.client is not None:
                self.client.is_connected = False
            self.running = False
            if self.replies.pending is not None and not self.replies.pending.done():
                self.replies.pending.set_exception(ConnectionError('COM-порт отключён: ' + str(error)))
            if not self.closing:
                event('disconnected', address=self.address, message='USB-отладка отключена: ' + str(error))

    async def disconnect(self, stop=True):
        self.firmware_offer = None
        if self.serial is not None:
            if stop and self.client is not None and self.client.is_connected and (self.running or self.raw):
                await self.stop()
            self.closing = True
            try:
                await asyncio.to_thread(self.serial.close)
                if self.reader is not None:
                    self.reader.cancel()
                    await asyncio.gather(self.reader, return_exceptions=True)
            finally:
                self.serial = self.reader = self.client = None
                self.address = self.name = self.version = None
                self.running = self.raw = False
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
                elif action == 'play':
                    result = await backend.play(request.get('source'))
                elif action == 'stop':
                    result = await backend.stop()
                elif action == 'check_firmware':
                    result = await backend.check_firmware()
                elif action == 'install_firmware':
                    result = await backend.install_firmware()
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
