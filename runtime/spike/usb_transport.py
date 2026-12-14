"""Program transfer through a LEGO hub's normal USB serial interface."""
import asyncio
from contextlib import suppress
from struct import pack, unpack

from bridge_text import tr
from prime_ble import Prime, frame, unframe
from pybricks_ble import CAPABILITIES, DEVICE_ID, FIRMWARE, Pybricks

LEGO_VID = 0x0694
USB_HUBS = {0x0009: 'SPIKE Prime', 0x000D: 'SPIKE Essential', 0x0010: 'MINDSTORMS Robot Inventor'}
USB_CHARACTERISTICS = {DEVICE_ID: (1, 0x2A50), FIRMWARE: (1, 0x2A26), CAPABILITIES: (2, 0x0003)}


def serial_devices():
    try:
        from serial.tools.list_ports import comports
    except ImportError as error:
        raise ValueError(tr('Не найден модуль для USB. Проверь установку RoboMost или выбранный Python.')) from error
    return [(port.device, USB_HUBS[port.pid]) for port in comports()
            if port.vid == LEGO_VID and port.pid in USB_HUBS]


class SerialConnection:
    def __init__(self, device, disconnected_callback):
        self.device = device
        self.disconnected_callback = disconnected_callback
        self.port = None
        self.reader = None
        self.receive = None

    @property
    def is_connected(self):
        return self.port is not None and self.port.is_open

    async def connect(self):
        from serial import Serial

        self.port = await asyncio.to_thread(Serial, self.device, baudrate=115200, timeout=0.1, write_timeout=3)
        self.reader = asyncio.create_task(self.read(self.port))

    async def read(self, port):
        def read_chunk():
            return port.read(min(port.in_waiting or 1, 4096))

        try:
            while self.port is port:
                data = await asyncio.to_thread(read_chunk)
                if data and self.receive is not None:
                    self.receive(None, data)
        except OSError:
            if self.port is port:
                self.port = None
                self.disconnected_callback(self)
                with suppress(OSError):
                    await asyncio.to_thread(port.close)

    async def write(self, data):
        port = self.port
        if port is None:
            raise ConnectionError(tr('Соединение с хабом по USB прервалось.'))
        if await asyncio.to_thread(port.write, data) != len(data):
            raise OSError(tr('Команда передалась по USB не полностью.'))

    async def disconnect(self):
        port, self.port = self.port, None
        reader, self.reader = self.reader, None
        self.receive = None
        if port is not None:
            try:
                if reader is not None:
                    await reader  # The serial read has a short timeout.
            finally:
                await asyncio.to_thread(port.close)


class PrimeUsb(Prime):
    async def open_channel(self):
        self.client.receive = self.received

    def packet_limit(self):
        return None  # The hub advertises its own serial packet size.

    async def write_packet(self, data):
        await self.client.write(data)
        await asyncio.sleep(0.025)  # Match the LEGO SPIKE app's pacing over USB.


class PybricksUsbClient:
    """Expose Pybricks' characteristic-style API through its serial protocol."""
    def __init__(self, serial):
        self.serial = serial
        serial.receive = self.receive
        self.buffer = bytearray()
        self.discard_frame = False
        self.pending = None
        self.notify = None
        self.tag = 0

    async def read_gatt_char(self, uuid):
        selector = pack('<BH', *USB_CHARACTERISTICS[uuid])
        header = b'\x03' + selector
        return await self.exchange(header, header)

    async def start_notify(self, uuid, callback):
        self.notify = lambda message: callback(uuid, message)
        await self.serial.write(frame(b'\x01\x01'))

    async def write_gatt_char(self, _uuid, command, *, response):
        self.tag = (self.tag + 1) % 256
        tag = bytes((self.tag,))
        status = await self.exchange(b'\x02' + tag + command, b'\x01' + tag)
        if len(status) != 4:
            raise ValueError(tr('Неверный формат ответа Pybricks по USB.'))
        code, = unpack('<I', status)
        if code:
            raise ValueError(tr('Хаб Pybricks отклонил команду по USB (код 0x%1).', f'{code:x}'))

    async def exchange(self, message, prefix):
        result = asyncio.get_running_loop().create_future()
        self.pending = prefix, result
        try:
            await self.serial.write(frame(message))
            return await asyncio.wait_for(result, 5)
        finally:
            self.pending = None
            result.cancel()

    def receive(self, _, data):
        for value in data:
            if value != 2:
                if not self.discard_frame:
                    self.buffer.append(value)
                    if len(self.buffer) > 66_400:
                        self.buffer.clear()
                        self.discard_frame = True
                continue
            if self.discard_frame:
                self.discard_frame = False
                continue
            try:
                message = unframe(self.buffer)
            except ValueError:
                continue
            finally:
                self.buffer.clear()
            if message[:1] == b'\x02' and self.notify is not None:
                self.notify(message[1:])
            elif self.pending:
                prefix, result = self.pending
                if message.startswith(prefix) and not result.done():
                    result.set_result(message[len(prefix):])


async def identify_usb_hub(serial, emit, state_changed):
    # 0x00 requests hub information on LEGO firmware and is ignored by Pybricks.
    hub = PrimeUsb(serial, emit, state_changed)
    try:
        await hub.initialize(timeout=2)
    except TimeoutError:
        hub = Pybricks(PybricksUsbClient(serial), emit, state_changed)
        try:
            await hub.initialize()
        except TimeoutError as error:
            raise ValueError(tr('Хаб не ответил по USB. Для Pybricks нужна прошивка версии 4.1 или новее.')) from error
    return hub
