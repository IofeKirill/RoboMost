"""Run SPIKE Bluetooth operations outside the Qt GUI process."""
import asyncio
import json
from pathlib import Path
import sys

root = Path(__file__).resolve().parent
sys.path.insert(0, str(root))
bundled = root.parent / 'zmrobo' / 'python' / 'site-packages'
sys.path.append(str(bundled))

from prime_ble import SERVICE as LEGO_SERVICE, Prime
from pybricks_ble import SERVICE as PYBRICKS_SERVICE, Pybricks

from source_profile import profile


def emit(event=None, **fields):
    if event:
        fields['event'] = event
    print(json.dumps(fields, ensure_ascii=True), flush=True)


def reply_error(request, message):
    action = request.get('action')
    if action == 'scan':
        message = 'Не удалось выполнить поиск SPIKE по Bluetooth.\n' + message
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

    def state(self):
        if self.client is None or self.hub is None or not self.client.is_connected or not self.hub.version:
            return {}
        hub = self.hub
        return dict(name=self.label, model=hub.model, firmware=hub.firmware, version=hub.version,
                    running=hub.running, slot=hub.slot, slots=hub.slots)

    def state_changed(self):
        emit('state', state=self.state())

    def disconnected(self, client):
        if self.client is client:
            hub, self.hub = self.hub, None
            self.client = None
            self.state_changed()
            if hub is not None:
                emit('log', text=f'Прервалась связь по Bluetooth с хабом «{self.label}».\n')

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
            raise ValueError('Не найден компонент Bluetooth LE. Проверь установку RoboMost или выбранный Python.') from error
        return BleakClient, BleakScanner

    async def scan(self):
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
        return [dict(address=address, name=name, firmware=driver.firmware)
                for address, (_, name, driver) in candidates.items()]

    async def connect(self, address):
        device, label, driver = self.devices[address]
        protocol = 'Pybricks' if driver is Pybricks else 'SPIKE App 3'
        phase = 'подготовке Bluetooth'
        hub = None
        try:
            await self.close()
            self.label = label
            client_class, _ = self.bleak()
            client = client_class(device, disconnected_callback=self.disconnected, timeout=12)
            self.client = client
            phase = 'установлении связи Bluetooth'
            await asyncio.wait_for(client.connect(), 15)
            if self.client is not client or not client.is_connected:
                raise ConnectionError('Соединение с хабом прервалось.')
            phase = 'обмене данными с хабом'
            hub = driver(client, emit, self.state_changed)
            await asyncio.wait_for(hub.initialize(), 25)
            if self.client is not client or not client.is_connected:
                raise ConnectionError('Соединение с хабом прервалось.')
            self.hub = hub
            self.state_changed()
        except Exception as error:
            phase = getattr(hub, 'connection_phase', phase)
            hub_info = [protocol]
            if model := getattr(hub, 'model', ''):
                hub_info.append(f'SPIKE {model}')
            if version := getattr(hub, 'version', ''):
                hub_info.append(f'прошивка {version}')
            detail = ('Истекло время ожидания ответа.' if isinstance(error, (TimeoutError, asyncio.TimeoutError))
                      else str(error).strip() or type(error).__name__)
            message = (f'Не удалось подключить «{label}» ({", ".join(hub_info)}).\n'
                       f'Сбой при {phase}.\n{detail}')
            try:
                await self.close()
            except Exception:
                pass  # Preserve the connection failure if cleanup also fails.
            raise ConnectionError(message) from error

    async def dispatch(self, request):
        action = request['action']
        if action == 'scan':
            return await self.scan()
        if action == 'connect':
            address = request['address']
            if address not in self.devices:
                raise ValueError('Найди хаб и выбери его в списке.')
            return await self.connect(address)
        if action == 'disconnect':
            return await self.close()
        if not self.state():
            raise ValueError('Сначала подключи хаб SPIKE.')
        hub = self.hub
        if action == 'stop':
            return await hub.stop()
        if action in ('upload', 'play'):
            path = Path(request['file'])
            source = request['source'].lstrip('\ufeff')
            if not source.strip():
                raise ValueError('Открой непустую программу Python.')
            firmware, model = profile(source)
            if hub.firmware == 'lego' and firmware == 'pybricks':
                raise ValueError('Эта программа использует Pybricks. Подключи хаб с Pybricks.')
            if hub.firmware == 'pybricks' and firmware == 'lego':
                raise ValueError('Эта программа использует библиотеки SPIKE App 3. Подключи штатный SPIKE Prime.')
            if model and hub.model != model:
                raise ValueError(f'Эта программа рассчитана на SPIKE {model}.')
            slot = request['slot']
            if type(slot) is not int or not 0 <= slot < max(1, hub.slots):
                raise ValueError('Недопустимая ячейка программы на SPIKE.')
            destination = f'ячейка {slot}' if hub.slots else 'память хаба'
            emit('log', text=f'SPIKE: передача «{path.name}» ({destination}).\n')
            await hub.upload(path, source, slot)
            emit('log', text=f'SPIKE: передача подтверждена ({destination}).\n')
            if action == 'play':
                emit('log', text=f'SPIKE: запрос запуска ({destination}).\n')
                await hub.start(slot)
                emit('log', text=f'SPIKE: команда запуска принята ({destination}).\n')
            return {'slot': slot if hub.slots else None, 'name': path.name}
        raise ValueError('Неизвестная команда подключения SPIKE.')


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
                reply_error(request, 'Истекло время ожидания ответа по Bluetooth.')
            except Exception as error:
                reply_error(request, str(error) or type(error).__name__)
    finally:
        try:
            await bridge.close()
        except Exception:
            pass


if __name__ == '__main__':
    asyncio.run(main())
