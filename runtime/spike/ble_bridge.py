"""Run SPIKE Bluetooth and USB operations outside the Qt GUI process."""
import asyncio
import json
from pathlib import Path
import sys

root = Path(__file__).resolve().parent
sys.path.insert(0, str(root))
bundled = root.parent / 'zmrobo' / 'python' / 'site-packages'
sys.path.append(str(bundled))

from bridge_text import tr
from prime_ble import SERVICE as LEGO_SERVICE, Prime
from pybricks_ble import SERVICE as PYBRICKS_SERVICE, Pybricks

from source_profile import profile
from usb_transport import SerialConnection, identify_usb_hub, serial_devices


def emit(event=None, **fields):
    if event:
        fields['event'] = event
    print(json.dumps(fields, ensure_ascii=True), flush=True)


def reply_error(request, message):
    action = request.get('action')
    if action == 'scan':
        transport = 'USB' if request.get('transport') == 'usb' else 'Bluetooth'
        message = tr('Не удалось выполнить поиск SPIKE по %1.', transport) + '\n' + message
    logged = action in ('scan', 'connect')
    if logged:
        emit('log', text=message + '\n')
    emit(id=request.get('id'), ok=False, error=message, logged=logged)


class Bridge:
    def __init__(self):
        self.devices = {}
        self.client = None
        self.hub = None
        self.label = ''
        self.transport = 'ble'

    def state(self):
        if self.client is None or self.hub is None or not self.client.is_connected or not self.hub.version:
            return {}
        hub = self.hub
        return dict(name=self.label, model=hub.model, firmware=hub.firmware, version=hub.version,
                    running=hub.running, slot=hub.slot, slots=hub.slots, transport=self.transport,
                    productName=getattr(hub, 'product_name', ''))

    def state_changed(self):
        emit('state', state=self.state())

    def disconnected(self, client):
        if self.client is client:
            hub, self.hub = self.hub, None
            self.client = None
            self.state_changed()
            if hub is not None:
                transport = 'USB' if self.transport == 'usb' else 'Bluetooth'
                emit('log', text=tr('Прервалась связь по %1 с хабом «%2».', transport, self.label) + '\n')

    async def close(self):
        client, self.client = self.client, None
        self.hub = None
        try:
            if client is not None and client.is_connected:
                await asyncio.wait_for(client.disconnect(), 6)
        finally:
            self.state_changed()

    @staticmethod
    def bleak():
        try:
            from bleak import BleakClient, BleakScanner
        except ImportError as error:
            raise ValueError(tr('Не найден компонент Bluetooth LE. Проверь установку RoboMost или выбранный Python.')) from error
        return BleakClient, BleakScanner

    async def scan(self, transport='ble'):
        if transport == 'usb':
            candidates = await asyncio.to_thread(serial_devices)
            self.devices = {f'usb:{port}': (port, f'{model} ({port})', None) for port, model in candidates}
            return [dict(address=address, name=name, firmware='', transport='usb')
                    for address, (_, name, _) in self.devices.items()]
        _, scanner = self.bleak()
        discovered = await scanner.discover(timeout=6, return_adv=True)
        candidates = {}
        for address, (device, advertisement) in discovered.items():
            services = {value.lower() for value in advertisement.service_uuids}
            driver = Prime if LEGO_SERVICE in services else Pybricks if PYBRICKS_SERVICE in services else None
            if driver:
                name = advertisement.local_name or device.name or 'LEGO Hub'
                candidates[address] = (device, name, driver)
        self.devices = candidates
        return [dict(address=address, name=name, firmware=driver.firmware, transport='ble')
                for address, (_, name, driver) in candidates.items()]

    async def connect(self, address):
        device, label, driver = self.devices[address]
        is_usb = address.startswith('usb:')
        transport = 'USB' if is_usb else 'Bluetooth'
        protocol = 'USB' if is_usb else 'Pybricks' if driver is Pybricks else 'SPIKE App 3'
        phase = tr('подготовке %1', transport)
        hub = None
        try:
            await self.close()
            self.label = label
            self.transport = 'usb' if is_usb else 'ble'
            if is_usb:
                client = SerialConnection(device, disconnected_callback=self.disconnected)
            else:
                client_class, _ = self.bleak()
                client = client_class(device, disconnected_callback=self.disconnected, timeout=12)
            self.client = client
            phase = tr('установлении связи %1', transport)
            await asyncio.wait_for(client.connect(), 15)
            if self.client is not client or not client.is_connected:
                raise ConnectionError(tr('Соединение с хабом прервалось.'))
            phase = tr('обмене данными с хабом')
            if is_usb:
                hub = await asyncio.wait_for(identify_usb_hub(client, emit, self.state_changed), 25)
            else:
                hub = driver(client, emit, self.state_changed)
                await asyncio.wait_for(hub.initialize(), 25)
            if self.client is not client or not client.is_connected:
                raise ConnectionError(tr('Соединение с хабом прервалось.'))
            self.hub = hub
            self.state_changed()
        except Exception as error:
            phase = getattr(hub, 'connection_phase', phase)
            hub_info = [protocol]
            if model := getattr(hub, 'model', ''):
                hub_info.append(f'SPIKE {model}')
            if version := getattr(hub, 'version', ''):
                hub_info.append(tr('прошивка %1', version))
            detail = (tr('Истекло время ожидания ответа.') if isinstance(error, (TimeoutError, asyncio.TimeoutError))
                      else str(error).strip() or type(error).__name__)
            message = (tr('Не удалось подключить «%1» (%2).', label, ', '.join(hub_info)) + '\n'
                       + tr('Сбой при %1.', phase) + '\n' + detail)
            try:
                await self.close()
            except Exception:
                pass  # Preserve the connection failure if cleanup also fails.
            raise ConnectionError(message) from error

    async def dispatch(self, request):
        action = request['action']
        if action == 'scan':
            transport = request.get('transport', 'ble')
            if transport not in ('usb', 'ble'):
                raise ValueError(tr('Неизвестный способ подключения SPIKE.'))
            return await self.scan(transport)
        if action == 'connect':
            address = request['address']
            transport = 'usb' if address.startswith('usb:') else 'ble'
            if address not in self.devices or request.get('transport', transport) != transport:
                raise ValueError(tr('Найди хаб и выбери его в списке.'))
            return await self.connect(address)
        if action == 'disconnect':
            return await self.close()
        if not self.state():
            raise ValueError(tr('Сначала подключи хаб SPIKE.'))
        hub = self.hub
        if action == 'stop':
            return await hub.stop()
        if action in ('upload', 'play'):
            path = Path(request['file'])
            source = request['source'].lstrip('\ufeff')
            if not source.strip():
                raise ValueError(tr('Открой непустую программу Python.'))
            try:
                firmware, model = profile(source)
            except ValueError as error:
                raise ValueError(tr(str(error))) from error
            if hub.firmware == 'lego' and firmware == 'pybricks':
                raise ValueError(tr('Эта программа использует Pybricks. Подключи хаб с Pybricks.'))
            if hub.firmware == 'pybricks' and firmware == 'lego':
                raise ValueError(tr('Эта программа использует библиотеки SPIKE App 3. Подключи штатный SPIKE Prime.'))
            if model and hub.model != model:
                raise ValueError(tr('Эта программа рассчитана на SPIKE %1.', model))
            slot = request['slot']
            if type(slot) is not int or not 0 <= slot < max(1, hub.slots):
                raise ValueError(tr('Недопустимая ячейка программы на SPIKE.'))
            destination = tr('ячейка %1', slot) if hub.slots else tr('память хаба')
            emit('log', text=tr('SPIKE: передача «%1» (%2).', path.name, destination) + '\n')
            await hub.upload(path, source, slot)
            emit('log', text=tr('SPIKE: передача подтверждена (%1).', destination) + '\n')
            if action == 'play':
                emit('log', text=tr('SPIKE: запрос запуска (%1).', destination) + '\n')
                await hub.start(slot)
                emit('log', text=tr('SPIKE: команда запуска принята (%1).', destination) + '\n')
            return {'slot': slot if hub.slots else None, 'name': path.name}
        raise ValueError(tr('Неизвестная команда подключения SPIKE.'))


async def main():
    bridge = Bridge()
    emit('ready')
    try:
        while line := await asyncio.to_thread(sys.stdin.buffer.readline):
            request = {}
            try:
                request = json.loads(line)
                result = await bridge.dispatch(request)
                emit(id=request['id'], ok=True, result=result)
            except (TimeoutError, asyncio.TimeoutError):
                try:
                    await bridge.close()
                except Exception:
                    pass
                transport = 'USB' if bridge.transport == 'usb' else 'Bluetooth'
                reply_error(request, tr('Истекло время ожидания ответа по %1.', transport))
            except Exception as error:
                reply_error(request, str(error) or type(error).__name__)
    finally:
        try:
            await bridge.close()
        except Exception:
            pass


if __name__ == '__main__':
    asyncio.run(main())
