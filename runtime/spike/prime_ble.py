"""LEGO SPIKE App 3 Prime program transfer and Bluetooth transport."""
import asyncio
from binascii import crc32
from struct import error as StructError, pack, unpack

from bridge_text import tr

SERVICE = '0000fd02-0000-1000-8000-00805f9b34fb'
WRITE = '0000fd02-0001-1000-8000-00805f9b34fb'
NOTIFY = '0000fd02-0002-1000-8000-00805f9b34fb'

_BLOCK = 84
_FRAME_LIMIT = 66_400
_TIMEOUT = 8
_ESCAPE = bytes(value ^ 3 for value in range(256))


def frame(message):
    encoded = bytearray()
    start = 0
    for index, value in enumerate(message):
        count = index - start
        if value <= 2:
            encoded.append(value * _BLOCK + count + 3)
            encoded.extend(message[start:index])
            start = index + 1
        elif count == _BLOCK - 1:
            encoded.append(255)
            encoded.extend(message[start:index + 1])
            start = index + 1
    encoded.append(len(message) - start + 3)
    encoded.extend(message[start:])
    return encoded.translate(_ESCAPE) + b'\x02'


def unframe(encoded):
    data = encoded.translate(_ESCAPE)
    decoded = bytearray()
    offset = 0
    while offset < len(data):
        code = data[offset]
        if code <= 2:
            raise ValueError(tr('Некорректный кадр от SPIKE.'))
        delimiter, count = divmod(code - 3, _BLOCK) if code != 255 else (None, _BLOCK)
        end = offset + 1 + count
        if end > len(data):
            raise ValueError(tr('Неполный кадр от SPIKE.'))
        decoded.extend(data[offset + 1:end])
        if delimiter is not None and end < len(data):
            decoded.append(delimiter)
        offset = end
    return bytes(decoded)


def checksum(data, seed=0):
    return crc32(data + bytes(-len(data) % 4), seed)


class Prime:
    firmware = 'lego'
    model = 'Prime'
    slots = 20
    slot = 0
    running = False
    version = ''

    def __init__(self, client, emit, state_changed):
        self.client, self.emit, self.state_changed = client, emit, state_changed
        self.packet_size = 20
        self.message_size = 20
        self.chunk_size = 0
        self.pending = None
        self.normal = bytearray()
        self.urgent = bytearray()
        self.high_priority = False

    async def open_channel(self):
        service = self.client.services.get_service(SERVICE)
        if service is None:
            raise ValueError(tr('На хабе не найден сервис SPIKE App 3.'))
        self.write_char = service.get_characteristic(WRITE)
        notify_char = service.get_characteristic(NOTIFY)
        if self.write_char is None or notify_char is None:
            raise ValueError(tr('Хаб не предоставляет канал SPIKE App 3.'))
        await self.client.start_notify(notify_char, self.received)

    def packet_limit(self):
        return self.write_char.max_write_without_response_size

    async def initialize(self, timeout=_TIMEOUT):
        await self.open_channel()
        response = await self.request(b'\x00', 0x01, timeout)
        try:
            _, _, _, _, major, minor, build, packet, message, chunk, model = unpack('<BBBHBBHHHHH', response)
        except StructError as error:
            raise ValueError(tr('Хаб вернул неизвестный формат версии SPIKE App 3.')) from error
        if model != 0:
            raise ValueError(tr('Для загрузки через SPIKE App 3 нужен хаб SPIKE Prime.'))
        self.version = f'{major}.{minor}.{build}'
        packet_limit = self.packet_limit()
        self.packet_size = min(packet, packet_limit) if packet_limit is not None else packet
        self.message_size = message
        # Only the final partial word may be padded when calculating a running CRC.
        self.chunk_size = min(chunk, message - 7) // 4 * 4
        if self.packet_size < 1 or self.message_size < 20 or self.chunk_size < 4:
            raise ValueError(tr('Хаб сообщил несовместимые размеры пакетов SPIKE.'))

    def received(self, _, data):
        for value in data:
            if value == 1:
                if self.high_priority:
                    self.normal.clear()
                    self.urgent.clear()
                self.high_priority = True
                continue
            target = self.urgent if self.high_priority else self.normal
            if value == 2:
                self.high_priority = False
                try:
                    message = unframe(target)
                    if message:
                        self.handle(message)
                except ValueError as error:
                    self.emit('log', text=str(error) + '\n')
                finally:
                    target.clear()
                continue
            target.append(value)
            if len(target) > _FRAME_LIMIT:
                target.clear()

    def handle(self, message):
        kind = message[0]
        if self.pending and kind == self.pending[0] and not self.pending[1].done():
            self.pending[1].set_result(message)
        elif kind == 0x20 and len(message) == 2 and message[1] in (0, 1):
            self.running = message[1] == 0
            self.state_changed()
        elif kind == 0x21:
            self.emit('log', text=message[1:].rstrip(b'\0').decode('utf-8', 'replace'))

    async def write_packet(self, data):
        await self.client.write_gatt_char(self.write_char, data, response=False)

    async def request(self, payload, response_id, timeout=_TIMEOUT):
        response = asyncio.get_running_loop().create_future()
        self.pending = response_id, response
        encoded = frame(payload)

        async def exchange():
            for start in range(0, len(encoded), self.packet_size):
                await self.write_packet(encoded[start:start + self.packet_size])
            return await response

        try:
            return await asyncio.wait_for(exchange(), timeout)
        finally:
            self.pending = None
            response.cancel()

    async def acknowledged(self, payload, response_id, action, allow_empty=False):
        response = await self.request(payload, response_id)
        if response != bytes((response_id, 0)) and not (allow_empty and response == bytes((response_id, 1))):
            raise ValueError(tr('SPIKE Prime отклонил команду «%1».', tr(action)))

    async def upload(self, path, source, slot):
        if not 0 <= slot < self.slots:
            raise ValueError(tr('Выбери ячейку SPIKE Prime от 0 до 19.'))
        if self.running:
            raise ValueError(tr('Останови программу на SPIKE Prime перед загрузкой.'))
        program = source.encode('utf-8')
        # SPIKE App 3 loads this entry point from the selected slot.
        name = b'program.py'
        await self.acknowledged(pack('<BB', 0x46, slot), 0x47, 'очистка ячейки', allow_empty=True)
        await self.acknowledged(b'\x0c' + name + b'\0' + pack('<BI', slot, checksum(program)),
                                0x0D, 'начало загрузки')
        running_crc = 0
        for offset in range(0, len(program), self.chunk_size):
            chunk = program[offset:offset + self.chunk_size]
            running_crc = checksum(chunk, running_crc)
            await self.acknowledged(pack('<BIH', 0x10, running_crc, len(chunk)) + chunk,
                                    0x11, 'передача программы')
        self.slot = slot
        self.state_changed()

    async def start(self, slot):
        await self.acknowledged(pack('<BBB', 0x1E, 0, slot), 0x1F, 'запуск программы')

    async def stop(self):
        await self.acknowledged(pack('<BBB', 0x1E, 1, self.slot), 0x1F, 'остановка программы')
