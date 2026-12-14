"""Pybricks' public user-program transfer for SPIKE and Robot Inventor."""
import asyncio
import codecs
from pathlib import Path
import platform
from struct import pack, unpack_from
from subprocess import CalledProcessError
import sys

from bridge_text import tr

SERVICE = 'c5f50001-8280-46da-89f4-6d8051e4aeef'
COMMAND = 'c5f50002-8280-46da-89f4-6d8051e4aeef'
CAPABILITIES = 'c5f50003-8280-46da-89f4-6d8051e4aeef'
DEVICE_ID = '00002a50-0000-1000-8000-00805f9b34fb'
FIRMWARE = '00002a26-0000-1000-8000-00805f9b34fb'
HUB_MODELS = {(0x81, 0): 'Prime', (0x81, 1): 'Prime', (0x81, 2): 'Prime', (0x83, 0): 'Essential'}


def compiler_host():
    if sys.platform == 'darwin':
        architecture = platform.machine().lower()
        if architecture in ('arm64', 'aarch64'):
            return 'macos-arm64'
        if architecture == 'x86_64':
            return 'macos-x64'
        raise ValueError(tr('Архитектура Mac не поддерживается компилятором Pybricks.'))
    return 'windows-x64' if sys.platform == 'win32' else 'linux-x64'


async def compile_program(path, abi):
    root = Path(__file__).resolve().parent / 'compiler'
    compiler = root / compiler_host()
    if not compiler.is_dir():
        raise ValueError(tr('В комплекте RoboMost не найден компилятор MicroPython для Pybricks.'))
    for directory in (compiler, root / 'common'):
        location = str(directory)
        if location not in sys.path:
            sys.path.insert(0, location)
    try:
        from pybricksdev.compile import compile_multi_file
    except ImportError as error:
        raise ValueError(tr('В комплекте RoboMost не найден компилятор MicroPython для Pybricks.')) from error
    try:
        return await compile_multi_file(str(path), abi)
    except CalledProcessError as error:
        details = (error.stderr or b'').decode('utf-8', 'replace').strip()
        message = tr('Компилятор Pybricks не смог подготовить программу.')
        raise ValueError(message + ('\n' + details if details else '')) from error


class Pybricks:
    firmware = 'pybricks'
    slot = 0
    running = False
    version = ''

    def __init__(self, client, emit, state_changed):
        self.client, self.emit, self.state_changed = client, emit, state_changed
        self.stdout = codecs.getincrementaldecoder('utf-8')('replace')
        self.status_received = asyncio.Event()

    async def initialize(self):
        self.connection_phase = tr('определении модели хаба')
        identity = await self.client.read_gatt_char(DEVICE_ID)
        if len(identity) != 7:
            raise ValueError(tr('Ответ с идентификатором хаба содержит %1 байт вместо 7.', len(identity)))
        source, vendor, product, revision = unpack_from('<BHHH', identity)
        model = HUB_MODELS.get((product, revision))
        if source != 1 or vendor != 0x0397 or model is None:
            identifier = f'{source:02x}/{vendor:04x}/{product:04x}/{revision:04x}'
            raise ValueError(tr('Нужен SPIKE Prime, SPIKE Essential или MINDSTORMS Robot Inventor с Pybricks. '
                                'Идентификатор хаба %1.', identifier))
        self.model = model
        self.product_name = 'LEGO MINDSTORMS Robot Inventor' if (product, revision) == (0x81, 1) else ''
        self.connection_phase = tr('чтении версии прошивки')
        self.version = bytes(await self.client.read_gatt_char(FIRMWARE)).rstrip(b'\0').decode('ascii', 'replace')
        if not self.version:
            raise ValueError(tr('Хаб вернул пустой номер версии.'))
        self.connection_phase = tr('чтении параметров загрузки Pybricks')
        data = await self.client.read_gatt_char(CAPABILITIES)
        if len(data) not in (10, 11):
            raise ValueError(tr('Ответ с параметрами загрузки содержит %1 байт вместо 10 или 11.', len(data)))
        self.write_size, flags, self.max_program = unpack_from('<HII', data)
        if self.write_size <= 5 or not flags & 0x26:
            raise ValueError(tr('Хаб не поддерживает загрузку программ ABI 6. Размер пакета %1, возможности 0x%2.',
                                self.write_size, f'{flags:x}'))
        self.abi = (6, 3) if flags & 0x20 else (6, 1) if flags & 4 else 6
        self.slots = data[10] if len(data) > 10 else 0
        self.slot = None if self.slots else 0
        self.connection_phase = tr('подписке на сообщения хаба')
        await self.client.start_notify(COMMAND, self.received)
        self.connection_phase = tr('ожидании состояния хаба')
        await asyncio.wait_for(self.status_received.wait(), 8)

    def received(self, _, data):
        if not data:
            return
        if data[0] == 0 and len(data) >= 5:
            self.running = bool(unpack_from('<I', data, 1)[0] & (1 << 6))
            if self.slots and len(data) >= 7:
                self.slot = data[6] if data[6] < self.slots else None
            self.status_received.set()
            self.state_changed()
        elif data[0] == 1:
            text = self.stdout.decode(bytes(data[1:]))
            if text:
                self.emit('log', text=text)

    async def write(self, data):
        await asyncio.wait_for(self.client.write_gatt_char(COMMAND, data, response=True), 8)

    async def upload(self, path, source, slot):
        if self.running:
            raise ValueError(tr('Останови программу Pybricks перед загрузкой.'))
        if self.slots and self.slot is None:
            raise ValueError(tr('Хаб Pybricks не сообщил выбранную ячейку. Выбери ячейку на хабе и повтори загрузку.'))
        if self.slots and slot != self.slot:
            raise ValueError(tr('Ячейка Pybricks изменилась. Подтверди загрузку в новую ячейку.'))
        # The editor saves files before dispatch. Check the exact main file before
        # compilation, which can also include imported modules from that folder.
        saved = path.read_text(encoding='utf-8-sig').replace('\r\n', '\n')
        if saved != source.replace('\r\n', '\n'):
            raise ValueError(tr('Файл изменился после сохранения. Повтори загрузку.'))
        program = await compile_program(path, self.abi)
        if not program or len(program) > self.max_program:
            raise ValueError(tr('Программа Pybricks не помещается в память хаба (%1 байт).', self.max_program))
        if self.running or (self.slots and slot != self.slot):
            raise ValueError(tr('Состояние Pybricks изменилось. Повтори загрузку.'))
        await self.write(pack('<BI', 3, 0))
        payload_size = self.write_size - 5
        for offset in range(0, len(program), payload_size):
            await self.write(pack('<BI', 4, offset) + program[offset:offset + payload_size])
        await self.write(pack('<BI', 3, len(program)))

    async def start(self, slot):
        await self.write(bytes((1, slot)) if self.slots else b'\x01')

    async def stop(self):
        await self.write(b'\x00')
