"""Persistent controller BLE backend. JSON lines on stdin/stdout; no interactive prompts."""
import asyncio
import ast
import base64
import json
import os
import re
import secrets
import sys
from importlib.metadata import version as package_version
from bluetooth_protocol import SERVICE, NOTIFY, WRITE, Replies, command, firmware_version, file_header, pages
from controller_policy import unsupported_h_device, reject_unsupported_h_device
from remembered_bluetooth import directory, remember_device, remembered_devices


E6_BUFFERED_SOURCE_THRESHOLD = 2048
E6_PLAY_HEADER = '# RoboMost E6 Play\n'
E6_SOURCE_CHUNK = 192
SOURCE_BUFFER = b'__robomost_repl_source'
TRACEBACK = b'Traceback (most recent call last):'
MEMORY_ADDRESS_LIMIT = 156
MEMORY_VALUE_LIMIT = 4095
MEMORY_BATCH_SIZE = 8
WINDOWS = sys.platform == 'win32'

POWERED_OFF = (
    'Bluetooth на компьютере выключен. Включите Bluetooth в настройках системы и нажмите «Найти снова».',
    'Bluetooth is turned off on this computer. Turn it on in system settings, then click Find again.',
)
SAVED_NOT_FOUND = (
    'Сохранённый робот не ответил по Bluetooth. Включите его и нажмите «Найти снова».',
    'The saved robot did not respond over Bluetooth. Turn it on, then click Find again.',
)
MISSING_FFE0 = (
    'Устройство найдено, но отсутствует сервис Bluetooth FFE0. Отключите другие приложения от робота и повторите подключение.',
    'The device was found, but its Bluetooth FFE0 service is missing. Disconnect other apps from the robot and try again.',
)
SAVED_MODEL_MISMATCH = (
    'Устройство по сохранённому адресу не подтвердило модель E6. Нажмите «Найти снова» и выберите нужный робот.',
    'The device at the saved address did not identify itself as an E6. Click Find again and select the correct robot.',
)


class BluetoothConnectionError(ValueError):
    def __init__(self, messages):
        super().__init__(messages[0])
        self.messages = messages


def connection_error_text(error, language):
    if getattr(getattr(error, 'reason', None), 'name', None) == 'POWERED_OFF':
        return POWERED_OFF[int(language.startswith('en'))]
    if isinstance(error, BluetoothConnectionError):
        return error.messages[int(language.startswith('en'))]
    return str(error) or type(error).__name__


async def windows_paired_device(address, name):
    # WinRT can use the exact address of a paired peripheral even if it did not
    # advertise during this scan. Do not select by name or initiate pairing.
    if not re.fullmatch(r'(?:[\da-f]{2}:){5}[\da-f]{2}', address, re.I | re.ASCII):
        return None
    # Bleak 3's WinRT client can initialize from BLEDevice.address alone.
    # External older runtimes normally require low-level advertisement details.
    if not package_version('bleak').startswith('3.'):
        return None
    from bleak.backends.device import BLEDevice
    from winrt.windows.devices.bluetooth import BluetoothLEDevice

    numeric_address = int(address.replace(':', ''), 16)
    device = await BluetoothLEDevice.from_bluetooth_address_async(numeric_address)
    if device is None:
        return None
    try:
        if device.bluetooth_address == numeric_address and device.device_information.pairing.is_paired:
            return BLEDevice(address.upper(), device.name or name, None)
    finally:
        device.close()
    return None


def emit(message):
    print(json.dumps(message, ensure_ascii=True), flush=True)


def event(event_name, **fields):
    emit({'event': event_name, **fields})


def python_error(payload, source=None):
    text = payload.decode('gbk', errors='backslashreplace').replace('\r\n', '\n')
    text = text.strip('\x04\r\n ')
    text = re.sub(r'(?:\x04+>|\n>{1,3})$', '', text).strip('\x04\r\n ')
    if source and 'SyntaxError:' in text:
        frames = re.findall(r'File "<(?:stdin|string)>", line (\d+)', text)
        lines = source.splitlines()
        if frames and 0 < (line := int(frames[-1])) <= len(lines):
            text += f'\nСтрока {line} отправленного кода: {lines[line - 1].strip()}'
    return 'Ошибка Python на контроллере:\n' + text


def raw_prompt_received(buffer):
    # Current MicroPython sends Ctrl-D before the prompt. Older E6 replies can omit it.
    return buffer.endswith((b'\x04>', b'\r\n>'))


def normal_prompt_received(buffer):
    return buffer == b'>>> ' or buffer.endswith(b'\n>>> ')


def memory_address(address):
    if type(address) is not int or not 1 <= address <= MEMORY_ADDRESS_LIMIT:
        raise ValueError(f'Адрес ячейки памяти должен быть целым числом от 1 до {MEMORY_ADDRESS_LIMIT}.')
    return address


def memory_value(value):
    if type(value) is not int or not 0 <= value <= MEMORY_VALUE_LIMIT:
        raise ValueError(f'Значение ячейки памяти должно быть целым числом от 0 до {MEMORY_VALUE_LIMIT}.')
    return value


def encode_source(value):
    if not isinstance(value, str) or not value:
        raise ValueError('Откройте непустой Python-файл.')
    try:
        result = value.encode('gbk')
    except UnicodeEncodeError:
        raise ValueError('В коде есть символы, не поддерживаемые кодировкой GBK Робокода. Уберите их для этого теста.')
    if len(result) > 12 * 1024:
        raise ValueError('Bluetooth: пока поддерживается код до 12 KiB. Загрузка больших .mpy будет добавлена отдельно.')
    return result


def validate_filename(name, extension=".py"):
    if not isinstance(name, str) or not name.lower().endswith(extension) or re.search(r'[\\/\x00-\x1f]', name):
        raise ValueError('Нужно имя '+extension+' без пути и управляющих символов.')
    try:
        encoded = name.encode('gbk')
    except UnicodeEncodeError:
        raise ValueError('Имя файла не поддерживается кодировкой GBK. Используйте другое имя.')
    if len(encoded) > 64 or len(encoded) <= 3:
        raise ValueError('Имя файла должно быть не длиннее 64 байт GBK.')
    return name


class ControllerBLE:
    def __init__(self, scanner, client_class, remembered_directory=None):
        self.scanner = scanner
        self.client_class = client_class
        self.client = None
        self.tx = None
        self.rx = None
        self.response = False
        self.replies = Replies()
        self.address = None
        self.name = None
        self.running = False
        self.raw = False
        self.raw_idle = False
        self.closing = False
        self.session = 0
        self.scan_results = {}
        self.remembered_directory = remembered_directory
        self.offer_remembered = True
        self.version = None
        self.controller = None
        self.ble_recovery_address = None
        self.prepare_opcodes = (0x90, 0x87)
        self.runtime_tail = bytearray()
        self.e6_phase = None
        self.runtime_source = None
        self.runtime_starting = False
        self.runtime_error = None

    def info(self):
        state = {'address': self.address, 'name': self.name, 'version': self.version, 'running': self.running}
        if self.controller:
            state['controller'] = self.controller
        return state

    async def scan(self, refresh=None):
        if self.running:
            raise ValueError('Остановите программу перед новым поиском Bluetooth-устройств.')
        show_remembered = refresh is False or (refresh is None and self.offer_remembered)
        self.offer_remembered = False
        if show_remembered:
            known = [device for device in remembered_devices(self.remembered_directory)
                     if not unsupported_h_device(device['address'], device['name'])]
            if known:
                # The desktop's next scan is the explicit «Найти снова» action.
                self.scan_results.clear()
                return [{**device, 'name': device['name'] + ' · сохранён'} for device in known]
        found = await self.scanner.discover(timeout=8, return_adv=True)
        self.scan_results = {device.address.casefold(): (device, adv) for device, adv in found.values()
                             if not unsupported_h_device(device.address, device.name, adv.local_name,
                                                         getattr(device, 'metadata', {}))
                             and (SERVICE in [value.lower() for value in adv.service_uuids]
                                  or re.search(r'e[67]', (adv.local_name or device.name or '').lower()))}
        return [{'address': device.address, 'name': adv.local_name or device.name or 'контроллер', 'services': adv.service_uuids}
                for device, adv in self.scan_results.values()]

    def notify(self, _sender, data):
        event('log', message='RX: ' + bytes(data).hex(' '))
        self.replies.feed(data)
        if not self.running:
            return
        # A traceback and its final prompt can span several BLE notifications.
        self.runtime_tail.extend(data)
        # REPL may deliver a marker split across two USB reads, or both at once.
        if self.e6_phase == 'ready' and b'RM:E6:BEGIN' in self.runtime_tail:
            self.e6_phase = 'begin'
            event('e6Play', stage='begin')
        if self.e6_phase == 'begin' and b'RM:E6:END' in self.runtime_tail:
            self.e6_phase = 'end'
            event('e6Play', stage='end')
        trace = self.runtime_tail.find(b'\x04' + TRACEBACK)
        completed = self.runtime_tail.endswith(b'\x04>') or (
            (trace >= 0 or self.e6_phase == 'end') and raw_prompt_received(self.runtime_tail))
        if not completed:
            if len(self.runtime_tail) > 16384:
                del self.runtime_tail[:-8192]
            return
        if trace >= 0:
            self.runtime_error = python_error(bytes(self.runtime_tail[trace + 1:]), self.runtime_source)
        self.finish_e6_play()
        self.runtime_tail.clear()
        self.runtime_source = None
        self.raw_idle = self.raw
        self.running = False
        if not self.runtime_starting:
            if self.runtime_error:
                event('runtimeError', message=self.runtime_error)
            event('state', **self.info())

    def disconnected(self, client, session):
        if session != self.session or client is not self.client or not self.address:
            return
        address = self.address
        self.clear_link()
        if self.replies.pending is not None and not self.replies.pending.done():
            self.replies.pending.set_exception(ConnectionError('Bluetooth-соединение с контроллером потеряно.'))
        if not self.closing:
            recoverable = bool(self.ble_recovery_address and address == self.ble_recovery_address)
            message = ('Связь Bluetooth с E7 прервалась. Можно восстановить подключение к тому же блоку.' if recoverable
                       else 'Соединение Bluetooth с контроллером потеряно. Подключись заново.')
            event('disconnected', address=address, recoverable=recoverable, message=message)

    def finish_e6_play(self):
        if self.e6_phase in ('ready', 'begin'):
            event('e6Play', stage='missing')
        self.e6_phase = None

    def clear_link(self):
        self.finish_e6_play()
        self.address = self.name = self.version = self.controller = None
        self.tx = self.rx = None
        self.response = False
        self.running = False
        self.raw = False
        self.raw_idle = False
        self.runtime_tail.clear()
        self.runtime_source = None
        self.runtime_starting = False
        self.runtime_error = None

    def require_connection(self):
        if not self.address or self.client is None or not self.client.is_connected:
            raise ConnectionError('Нет соединения с контроллером.')

    async def reconnect(self):
        address = self.ble_recovery_address
        if address is None:
            raise ValueError('Нет подтверждённого адреса E7. Выбери контроллер в списке Bluetooth.')
        return await self.connect(address, recovering=True)

    async def connect(self, address, *, recovering=False):
        reject_unsupported_h_device(address, self.name if address == self.address else None)
        if not isinstance(address, str) or not address:
            raise ValueError('Не указан адрес контроллера.')
        if self.client is not None and self.client.is_connected and address == self.address:
            return self.info()
        await self.disconnect(stop=not recovering, forget=not recovering)
        pair = None if recovering else self.scan_results.get(address.casefold())
        saved = None if recovering or pair else next(
            (entry for entry in remembered_devices(self.remembered_directory)
             if entry['address'].casefold() == address.casefold()), None)
        saved_windows_e6 = WINDOWS and saved is not None and saved['controller'] == 'E6'
        short_scan = recovering or (saved is not None and not saved_windows_e6)
        device = pair[0] if pair else await self.scanner.find_device_by_address(
            address, timeout=3 if short_scan else 8)
        used_paired_address = False
        if device is None and saved_windows_e6:
            try:
                device = await asyncio.wait_for(windows_paired_device(address, saved['name']), 4)
            except (OSError, ImportError, asyncio.TimeoutError) as error:
                event('log', message='Bluetooth: Windows paired device lookup: ' + (str(error) or type(error).__name__))
            used_paired_address = device is not None
            if used_paired_address:
                event('log', message='Bluetooth: нет свежего объявления; проверяем точный адрес сопряжённого E6.')
        if device is None or device.address.casefold() != address.casefold():
            if saved:
                raise BluetoothConnectionError(SAVED_NOT_FOUND)
            raise ValueError('Контроллер не найден. Повторите поиск.')
        reject_unsupported_h_device(address, device.name, pair[1].local_name if pair else None,
                                    getattr(device, 'metadata', {}))
        self.session += 1
        session = self.session
        options = {'winrt': {'use_cached_services': False}} if WINDOWS else {}
        client = self.client_class(
            device, timeout=8 if recovering else 20,
            disconnected_callback=lambda current: self.disconnected(current, session), **options)
        self.client = client
        self.address = address
        self.name = (pair[1].local_name if pair else None) or device.name or (saved and saved['name']) or 'контроллер'
        names = ' '.join(filter(None, [pair[1].local_name if pair else None, device.name]))
        event('log', message='Bluetooth: имя объявления=' + repr(pair[1].local_name if pair else None) +
              ', системное имя=' + repr(device.name))
        self.replies = Replies()
        try:
            connect_timeout = 12 if used_paired_address else 25
            if recovering:
                connect_timeout = 10
            try:
                await asyncio.wait_for(client.connect(), connect_timeout)
            except asyncio.TimeoutError:
                if used_paired_address:
                    raise BluetoothConnectionError(SAVED_NOT_FOUND) from None
                raise
            service = client.services.get_service(SERVICE)
            if service is None:
                raise BluetoothConnectionError(MISSING_FFE0)
            self.rx = next((c for c in service.characteristics if c.uuid.lower() == NOTIFY), None)
            dedicated_writer = next((c for c in service.characteristics if c.uuid.lower() == WRITE), None)
            self.tx = dedicated_writer or self.rx
            if self.rx is None or self.tx is None:
                raise ValueError('Не найдены характеристики Bluetooth для записи и уведомлений.')
            if not {'notify', 'indicate'}.intersection(self.rx.properties):
                raise ValueError('FFE1 не поддерживает уведомления.')
            self.response = 'write-without-response' not in self.tx.properties
            if self.response and 'write' not in self.tx.properties:
                raise ValueError('FFE3 не поддерживает запись.')
            def notify_current(sender, data):
                if session == self.session and client is self.client and self.address:
                    self.notify(sender, data)

            await client.start_notify(self.rx, notify_current)
            for characteristic in service.characteristics:
                event('log', message='GATT: ' + characteristic.uuid + ' properties=' + ','.join(characteristic.properties))
            # Windows may return a generic/cached name. FFE1 write support is a reason
            # to query firmware first, not proof of a controller model.
            is_e6 = bool(re.search(r'(?:^|[^A-Z0-9])E6(?:[^0-9]|$)', names.upper()))
            is_e7 = bool(re.search(r'(?:^|[^A-Z0-9])E7(?:[^0-9]|$)', names.upper()))
            if saved_windows_e6:
                is_e6, is_e7 = True, False
            rx_writable = bool({'write', 'write-without-response'}.intersection(self.rx.properties))
            frame = None
            if not is_e7 and (is_e6 or rx_writable):
                event('log', message='Определяем модель контроллера запросом версии, без подтверждения на экране.')
                try:
                    frame = await self.request(0x81, 6)
                except asyncio.TimeoutError:
                    if self.tx is self.rx or not rx_writable:
                        raise ConnectionError('Контроллер не ответил на запрос версии. Повторите подключение и пришлите журнал Bluetooth.')
                    event('log', message='FFE3 не ответил. Проверяем запрос версии через FFE1.')
                    self.tx = self.rx
                    self.response = 'write-without-response' not in self.tx.properties
                    try:
                        frame = await self.request(0x81, 6)
                    except asyncio.TimeoutError:
                        raise ConnectionError('Контроллер не ответил на запрос версии через FFE3 и FFE1. Пришлите журнал Bluetooth.')
                model = re.search(rb'(E[67]|M6)V[0-9]{3}', frame)
                if not model:
                    raise ValueError('Модель в ответе версии не распознана; смотрите журнал Bluetooth.')
                if saved_windows_e6 and model[1] != b'E6':
                    raise BluetoothConnectionError(SAVED_MODEL_MISMATCH)
                is_e6 = model[1] == b'E6'
                is_e7 = model[1] == b'E7'
                if is_e6 and not re.search(r'E6', self.name, re.IGNORECASE):
                    self.name = 'E6-RCU (' + self.name + ')'
                event('log', message='Модель по ответу контроллера: ' + model[1].decode('ascii'))
            if dedicated_writer is not None and (is_e7 or (frame is None and not is_e6)):
                event('pairing', message='Подтвердите подключение на экране контроллера, если появится запрос.')
                approval = await self.request(0xA1, 20)
                if approval[5] != 0x0D:
                    raise ValueError(f'Контроллер отклонил подключение: 0x{approval[5]:02X}.')
            elif is_e6:
                event('log', message='Подключение E6: подтверждение на экране не требуется. Проверяем ответ контроллера.')
            if frame is None:
                frame = await self.request(0x81, 6)
            version = firmware_version(frame)
            if not version:
                raise ValueError('Ответ версии контроллера не распознан; смотрите журнал Bluetooth.')
            model = re.search(rb'(E[67]|M6)V[0-9]{3}', frame)[1].decode('ascii')
            if recovering and model != 'E7':
                self.ble_recovery_address = None
                raise ValueError('Устройство не подтвердило модель E7. Выбери контроллер в списке Bluetooth.')
            self.require_connection()
            self.version = version
            self.controller = model
            self.ble_recovery_address = address if model == 'E7' else None
            try:
                remember_device(self.remembered_directory, address, self.name, model)
            except OSError as error:
                event('log', message='Не удалось сохранить подключение Bluetooth: ' + str(error))
            self.offer_remembered = True
            event('state', **self.info())
            return self.info()
        except BaseException:
            try:
                await self.disconnect(stop=False, forget=not recovering)
            except Exception as error:
                event('log', message='Bluetooth: отключение после ошибки: ' + str(error))
            raise

    async def write(self, data):
        self.require_connection()
        limit = min(197, self.tx.max_write_without_response_size) if not self.response else 197
        for offset in range(0, len(data), limit):
            self.require_connection()
            await asyncio.wait_for(self.client.write_gatt_char(self.tx, data[offset:offset + limit], response=self.response), 6)
            await asyncio.sleep(0.005)

    async def exchange(self, packet, header, size, timeout=5, predicate=None):
        future = self.replies.expect_frame(header, size, predicate)
        event('log', message='TX: ' + (packet.hex(' ') if len(packet) <= 100 else f'{len(packet)} bytes'))
        try:
            await self.write(packet)
            return await asyncio.wait_for(future, timeout)
        finally:
            if not future.done():
                future.cancel()
            elif not future.cancelled():
                future.exception()

    async def request(self, opcode, timeout=5):
        return await self.exchange(command(opcode), bytes([0x86, 0xAB, 0x14, 0xE8, opcode]), 20, timeout)

    async def text_request(self, packet, marker, echo=None, timeout=5, *, check_traceback=True, predicate=None):
        future = self.replies.expect_text(marker, echo, predicate)
        event('log', message=f'TX REPL: {len(packet)} bytes')
        try:
            await self.write(packet)
            result = await asyncio.wait_for(future, timeout)
            # A delayed raw-REPL KeyboardInterrupt belongs to the Stop we requested.
            expected_interrupt = packet == b'\x02' and b'KeyboardInterrupt' in result
            after_echo = result.find(echo) + len(echo) if echo else 0
            trace = result.find(TRACEBACK, after_echo)
            if check_traceback and trace >= 0 and not expected_interrupt:
                raise ValueError(python_error(result[trace:]))
            return result
        finally:
            if not future.done():
                future.cancel()
            elif not future.cancelled():
                future.exception()

    async def _require_idle_repl(self):
        self.require_connection()
        if self.info().get('controller') not in ('E6', 'M6', 'E7'):
            raise ValueError('Не удалось определить модель контроллера для обмена ячейками памяти.')
        if self.running or (self.raw and not self.raw_idle):
            raise ValueError('Сначала останови программу ZMROBO, чтобы обменяться ячейками памяти.')
        # A normal prompt confirms that the interpreter is available without
        # interrupting programs started on the controller itself. Ctrl-B exits
        # raw mode only after we have already seen the end-of-program prompt.
        probe = b'\x02' if self.raw else b'\r\n'
        try:
            await self.text_request(probe, b'>>> ', timeout=2, predicate=normal_prompt_received)
        except asyncio.TimeoutError:
            raise TimeoutError('Контроллер не подтвердил готовность. Нажми «Остановить ZMROBO» и повтори обмен.') from None
        self.raw = self.raw_idle = False

    async def _memory_batch(self, addresses, updates=None):
        token = f'__robomost_memory_{secrets.token_hex(6)}'
        prefix = token.encode('ascii') + b' '
        code = 'import rcu; '
        if updates is not None:
            pairs = tuple((address, updates[address]) for address in addresses)
            code += f'[rcu.SetData(i,v) for i,v in {pairs!r}]; '
        code += f"print('{token}', [rcu.GetData(i) for i in {tuple(addresses)!r}])\r\n"
        try:
            reply = await self.text_request(
                code.encode('ascii'), b'>>> ', timeout=3,
                predicate=lambda data: normal_prompt_received(data) and (prefix in data or TRACEBACK in data),
            )
        except asyncio.TimeoutError:
            raise TimeoutError('Контроллер не подтвердил обмен ячейками памяти.') from None
        results = [line[len(prefix):] for line in reply.splitlines() if line.startswith(prefix)]
        if len(results) != 1:
            raise ValueError('Контроллер вернул некорректный ответ ячеек памяти.')
        try:
            cells = json.loads(results[0])
            if not isinstance(cells, list) or len(cells) != len(addresses):
                raise ValueError
            return {str(address): memory_value(cell) for address, cell in zip(addresses, cells)}
        except ValueError:
            raise ValueError('Контроллер вернул некорректные значения ячеек памяти.') from None

    async def _read_memory_batches(self, addresses):
        values = {}
        for offset in range(0, len(addresses), MEMORY_BATCH_SIZE):
            values.update(await self._memory_batch(addresses[offset:offset + MEMORY_BATCH_SIZE]))
        return values

    async def read_memory(self, addresses):
        if not isinstance(addresses, list) or len(addresses) > MEMORY_ADDRESS_LIMIT:
            raise ValueError('Нужен список адресов ячеек памяти.')
        addresses = list(dict.fromkeys(memory_address(address) for address in addresses))
        if not addresses:
            return {'cells': {}}
        await self._require_idle_repl()
        return {'cells': await self._read_memory_batches(addresses)}

    async def write_memory(self, cells):
        if not isinstance(cells, dict) or len(cells) > MEMORY_ADDRESS_LIMIT:
            raise ValueError('Нужен список ячеек памяти и их значений.')
        updates = {}
        for key, value in cells.items():
            if not isinstance(key, str) or not re.fullmatch(r'[1-9][0-9]{0,2}', key):
                raise ValueError('Некорректный адрес ячейки памяти.')
            updates[memory_address(int(key))] = memory_value(value)
        if not updates:
            return {'cells': {}}
        await self._require_idle_repl()
        before = await self._read_memory_batches(list(updates))
        verified = {key: value for key, value in before.items() if value == updates[int(key)]}
        pending = [address for address in updates if str(address) not in verified]
        for offset in range(0, len(pending), MEMORY_BATCH_SIZE):
            batch = pending[offset:offset + MEMORY_BATCH_SIZE]
            try:
                read_back = await self._memory_batch(batch, updates)
            except Exception as error:
                # The last batch may have been partly applied before the failure.
                # Recover only verifiable values and leave the rest for the next read.
                try:
                    await self._require_idle_repl()
                    read_back = await self._memory_batch(batch)
                    verified.update({key: value for key, value in read_back.items() if value == updates[int(key)]})
                except Exception:
                    pass
                return {'cells': verified, 'failed': str(error) or type(error).__name__}
            verified.update({key: value for key, value in read_back.items() if value == updates[int(key)]})
            if any(str(address) not in verified for address in batch):
                return {'cells': verified, 'failed': 'Не удалось подтвердить запись некоторых ячеек.'}
        return {'cells': verified}

    async def stop(self):
        self.require_connection()
        self.e6_phase = None
        self.running = False  # KeyboardInterrupt is expected for the stop we requested.
        self.raw_idle = False
        self.runtime_tail.clear()
        self.runtime_source = None
        self.runtime_error = None
        await self.write(b'\x03')
        await asyncio.sleep(0.05)
        await self.write(b'\x03')
        await asyncio.sleep(0.1)
        await self.text_request(b'\x02', b'>>> ')
        self.raw = False
        await self.text_request(b'import rcu; rcu.SetRcuStop()\r\n', b'>>> ', echo=b'rcu.SetRcuStop()')
        event('state', **self.info())
        return self.info()

    async def stage_long_source(self, content):
        # Separate short REPL commands avoid a single large, unacknowledged raw input.
        initialize = SOURCE_BUFFER + b' = bytearray(); print(0)\n'
        await self.write(initialize)
        await self.text_request(b'\x04', b'OK', predicate=raw_prompt_received)
        checksum = 0
        for offset in range(0, len(content), E6_SOURCE_CHUNK):
            chunk = content[offset:offset + E6_SOURCE_CHUNK]
            size = offset + len(chunk)
            checksum += sum(chunk)
            packet = (SOURCE_BUFFER + b'.extend(' + repr(chunk).encode('ascii')
                      + b'); print(len(' + SOURCE_BUFFER + b'), sum(' + SOURCE_BUFFER + b'))\n')
            await self.write(packet)
            result = await self.text_request(b'\x04', b'OK', predicate=raw_prompt_received)
            expected = f'{size} {checksum}'.encode('ascii')
            if not re.fullmatch(rb'OK' + expected + rb'\r?\n\x04{0,2}>', result):
                raise IOError(f'E6 не подтвердил приём кода до байта {size} из {len(content)}.')
        return b"exec(bytes(globals().pop('" + SOURCE_BUFFER + b"')))\n"

    async def play(self, source):
        content = encode_source(source)
        self.require_connection()
        if self.running or self.raw:
            await self.stop()
        stage = 'подготовка режима Python'
        staged = False
        try:
            for opcode in self.prepare_opcodes:
                stage = f'команда {opcode:02X}'
                try:
                    await self.request(opcode)
                except asyncio.TimeoutError:
                    if opcode != 0x90:
                        raise
                    event('log', message='На команду 90 нет ответа. Продолжаем через 87; готовность Python проверим по REPL.')
                await asyncio.sleep(0.05)
            stage = 'приглашение Python REPL'
            await self.write(b'\x03')
            await asyncio.sleep(0.2)
            await self.text_request(b'import rcu\r\n', b'>>> ', echo=b'import rcu')
            stage = 'вход в raw REPL'
            await self.write(bytes([0x86, 0xAB, 0x14, 0xEE, 0xEF] + [0] * 14 + [0xCF]))
            await asyncio.sleep(0.05)
            await self.text_request(b'\x01', b'\r\n>', echo=b'raw REPL')
            self.raw = True
            self.raw_idle = False
            if source.startswith(E6_PLAY_HEADER):
                event('e6Play', stage='ready')
            if self.info().get('controller') == 'E6' and len(content) > E6_BUFFERED_SOURCE_THRESHOLD:
                stage = 'передача кода с подтверждением E6'
                staged = True
                event('log', message=f'E6: передаём {len(content)} байт кода короткими командами с подтверждением.')
                content = await self.stage_long_source(content)
            stage = 'передача кода'
            for offset in range(0, len(content), 512):
                await self.write(content[offset:offset + 512])
                await asyncio.sleep(0.02)
            self.runtime_tail.clear()
            self.runtime_source = source
            self.e6_phase = 'ready' if source.startswith(E6_PLAY_HEADER) else None
            self.runtime_error = None
            self.running = True
            stage = 'подтверждение запуска кода'
            self.runtime_starting = True
            try:
                await self.text_request(b'\x04', b'OK', check_traceback=False)
            finally:
                self.runtime_starting = False
            if self.runtime_error:
                raise ValueError(self.runtime_error)
            event('state', **self.info())
            return {'accepted': True, **self.info()}
        except BaseException as error:
            self.finish_e6_play()
            event('log', message='Play: сбой на этапе «' + stage + '»: ' + (str(error) or type(error).__name__))
            try:
                await self.stop()
                if staged:
                    cleanup = b"globals().pop('" + SOURCE_BUFFER + b"', None); pass"
                    await self.text_request(cleanup + b'\r\n', b'>>> ', echo=cleanup)
            except Exception:
                event('log', message='После ошибки Play остановку подтвердить не удалось. Остановите программу на контроллере.')
            if isinstance(error, asyncio.TimeoutError):
                raise TimeoutError('Play: контроллер не ответил на этапе «' + stage + '». Смотрите журнал Bluetooth/USB.') from error
            raise

    async def _upload_query(self, command, prefix):
        output = await self.text_request(
            command + b'\r\n', b'>>> ',
            predicate=lambda reply: normal_prompt_received(reply) and (prefix in reply or TRACEBACK in reply),
        )
        result = [line[len(prefix):].strip() for line in output.splitlines() if line.startswith(prefix)]
        if len(result) != 1:
            raise ValueError('Контроллер не подтвердил имя программы. Повтори загрузку или подключись по USB.')
        return result[0]

    async def _upload_destination(self, name, owner):
        if owner is None:
            return name, b''
        if not isinstance(owner, str) or not re.fullmatch(r'[a-f0-9]{32}', owner) or not name.isascii():
            raise ValueError('Некорректный идентификатор программы.')
        marker = f'\n# RoboMost source: {owner}\n'.encode('ascii')
        try:
            await self._require_idle_repl()
            # The MicroPython REPL sees the drive that holds uploaded programs.
            raw = await self._upload_query(b"import os; print('RM files:', os.listdir())", b'RM files:')
            files = ast.literal_eval(raw.decode('utf-8', errors='backslashreplace'))
        except (asyncio.TimeoutError, SyntaxError, ValueError) as error:
            raise ValueError('Не удалось проверить имена на контроллере. Останови программу или используй USB-диск.') from error
        if not isinstance(files, list) or not all(isinstance(item, str) for item in files):
            raise ValueError('Контроллер не вернул список файлов. Используй загрузку через USB-диск.')
        stem, suffix = name[:-3], name[-3:]
        related = re.compile(re.escape(stem) + r'(?:_([0-9]+))?' + re.escape(suffix), re.ASCII | re.IGNORECASE)
        used = {}
        for item in files:
            match = related.fullmatch(item)
            if not match:
                continue
            number = int(match[1]) if match[1] else 1
            if match[1] and number < 2:
                continue
            used[number] = item
        for item in (used[number] for number in sorted(used)):
            # Match the ownership marker at EOF without reading the whole program.
            query = (f"n={item!r}; m={marker!r}; s=os.stat(n); "
                     "f=open(n,'rb') if not s[0]&16384 else None; "
                     "f and f.seek(max(0,s[6]-len(m))); "
                     "print('RM owner:',f is not None and f.read()==m); f and f.close()")
            result = await self._upload_query(query.encode('ascii'), b'RM owner:')
            if result == b'True':
                return item, marker
            if result != b'False':
                raise ValueError('Не удалось проверить принадлежность файла на контроллере.')
        number = 1
        while number in used:
            number += 1
        return (name if number == 1 else f'{stem}_{number}{suffix}'), marker

    async def upload(self, name, source, owner=None):
        name, marker = await self._upload_destination(validate_filename(name), owner)
        result = await self.upload_content(name, encode_source(source) + marker)
        if marker:
            result['translated'] = True
        return result

    async def upload_gyro_program(self, name, source, gyro_source, play=False, owner=None):
        name = validate_filename(name)
        if name.casefold() == 'gyro_lib.py':
            raise ValueError('Выбери другое имя программы. gyro_lib.py используется для библиотеки гироскопа.')
        name, marker = await self._upload_destination(name, owner)
        content = encode_source(source) + marker
        gyro = encode_source(gyro_source)
        await self.upload_content('gyro_lib.py', gyro)
        result = await self.upload_content(name, content)
        if marker:
            result['translated'] = True
        return await self.play(source) if play else result

    async def upload_binary(self, name, encoded):
        name = validate_filename(name, ".bin")
        reject_unsupported_h_device(self.name)
        model = (self.controller or '').encode('ascii')
        try:
            content = base64.b64decode(encoded, validate=True)
        except (ValueError, TypeError):
            raise ValueError("Некорректные двоичные данные программы C.")
        e7 = model == b'E7'
        stack, base = (0x24080000, 0x081A0000) if e7 else (0x20020000, 0x080E0000)
        reset = int.from_bytes(content[4:8], 'little')
        if (model not in (b'E6', b'E7', b'M6') or not 8 <= len(content) <= (256 if e7 else 128) * 1024
                or int.from_bytes(content[:4], 'little') != stack or not reset & 1
                or not base <= reset < base + len(content)):
            raise ValueError("Проверь модель контроллера и файл программы C/C++.")
        return await self.upload_content(name, content)

    async def upload_content(self, name, content):
        self.require_connection()
        if self.running or self.raw:
            await self.stop()
        else:
            await self.write(b'\x03')
            await asyncio.sleep(0.02)
            await self.write(b'\x03')
            await asyncio.sleep(0.05)
        reply = await self.request(0x80)
        if reply[5] not in (0x0D, 0x01):
            raise ValueError('Контроллер не подтвердил режим загрузки.')
        try:
            ack = await self.exchange(file_header(name, content), b'\x56\xAB\x0A\xE1', 10)
            if ack[5] != 0x1A or ack[8] != 1:
                raise ValueError('Контроллер не подтвердил заголовок файла.')
            for index, header, chunk in pages(content):
                for opcode, packet in ((0x1B, header), (0x1C, chunk)):
                    ack = await self.exchange(packet, b'\x56\xAB\x0A\xE1', 10,
                        predicate=lambda frame, op=opcode, page=index: frame[5] == op and int.from_bytes(frame[6:8], 'big') == page)
                    if ack[8] != 1:
                        raise ValueError(f'Контроллер не принял страницу {index + 1}: статус {ack[8]:02X}.')
                event('progress', percent=round(min((index + 1) * 4096, len(content)) * 100 / len(content)))
            reply = await self.request(0x87)
            if reply[5] != 0x0D:
                raise ValueError('Файл передан, но Контроллер не подтвердил восстановление Python.')
            return {'fileName': name, 'bytes': len(content)}
        except BaseException:
            try:
                await self.request(0x87)
            except Exception:
                event('log', message='После ошибки загрузки режим Python не восстановлен.')
            raise

    async def disconnect(self, stop=True, forget=True):
        if forget:
            self.ble_recovery_address = None
        client = self.client
        if client is not None:
            try:
                if stop and self.address and client.is_connected and (self.running or self.raw):
                    await self.stop()
            finally:
                self.closing = True
                try:
                    if client.is_connected:
                        await asyncio.wait_for(client.disconnect(), 6)
                finally:
                    self.closing = False
                    self.client = None
                    self.clear_link()
                    event('state', **self.info())
        return self.info()


async def main():
    try:
        from bleak import BleakScanner, BleakClient
    except ImportError as error:
        event('fatal', message='Не удалось загрузить библиотеку Bluetooth: ' + str(error) + '. Проверьте комплектность сборки ZMROBO или выбранный внешний Python.')
        return
    backend = ControllerBLE(BleakScanner, BleakClient, remembered_directory=directory())
    language = os.environ.get('ROBOMOST_UI_LANGUAGE', 'ru')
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
                    result = await backend.scan(refresh=request.get('refresh'))
                elif action == 'connect':
                    result = await backend.connect(request.get('address'))
                elif action == 'reconnect':
                    result = await backend.reconnect()
                elif action == 'upload':
                    result = await backend.upload(request.get('name'), request.get('source'), request.get('owner'))
                elif action in ('upload_gyro_program', 'play_gyro_program'):
                    result = await backend.upload_gyro_program(request.get('name'), request.get('source'),
                                                               request.get('gyroSource'), action == 'play_gyro_program',
                                                               request.get('owner'))
                elif action == 'uploadBinary':
                    result = await backend.upload_binary(request.get('name'), request.get('base64'))
                elif action == 'play':
                    result = await backend.play(request.get('source'))
                elif action == 'stop':
                    result = await backend.stop()
                elif action == 'read_memory':
                    result = await backend.read_memory(request.get('addresses'))
                elif action == 'write_memory':
                    result = await backend.write_memory(request.get('cells'))
                elif action == 'disconnect':
                    result = await backend.disconnect()
                else:
                    raise ValueError('Неизвестная Bluetooth-команда.')
                emit({'id': request.get('id'), 'ok': True, 'result': result})
            except Exception as error:
                emit({'id': request.get('id') if isinstance(request, dict) else None, 'ok': False,
                      'error': connection_error_text(error, language)})
    finally:
        try:
            await backend.disconnect()
        except Exception as error:
            event('log', message='При завершении Bluetooth: ' + str(error))


if __name__ == '__main__':
    asyncio.run(main())
