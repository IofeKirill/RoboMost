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
            self.hub = None
            self.client = None
            self.state_changed()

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
        device, self.label, driver = self.devices[address]
        await self.close()
        client_class, _ = self.bleak()
        client = client_class(device, disconnected_callback=self.disconnected, timeout=12)
        self.client = client
        try:
            await asyncio.wait_for(client.connect(), 15)
            hub = driver(client, emit, self.state_changed)
            await asyncio.wait_for(hub.initialize(), 25)
            if self.client is not client or not client.is_connected:
                raise ConnectionError('Хаб отключился при подключении.')
            self.hub = hub
            self.state_changed()
        except Exception:
            await self.close()
            raise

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
            await hub.upload(path, source, slot)
            if action == 'play':
                await hub.start(slot)
            return None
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
                emit(id=request.get('id'), ok=False, error='Хаб SPIKE не ответил вовремя. Подключи его снова.')
            except Exception as error:
                emit(id=request.get('id'), ok=False, error=str(error) or type(error).__name__)
    finally:
        try:
            await bridge.close()
        except Exception:
            pass


if __name__ == '__main__':
    asyncio.run(main())
