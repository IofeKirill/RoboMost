"""Pybricks' public BLE user-program transfer for Prime and Essential."""
import asyncio
import codecs
from pathlib import Path
import platform
from struct import pack, unpack_from
from subprocess import CalledProcessError
import sys

SERVICE = 'c5f50001-8280-46da-89f4-6d8051e4aeef'
COMMAND = 'c5f50002-8280-46da-89f4-6d8051e4aeef'
CAPABILITIES = 'c5f50003-8280-46da-89f4-6d8051e4aeef'
DEVICE_ID = '00002a50-0000-1000-8000-00805f9b34fb'
FIRMWARE = '00002a26-0000-1000-8000-00805f9b34fb'


def compiler_host():
    if sys.platform == 'darwin':
        architecture = platform.machine().lower()
        if architecture in ('arm64', 'aarch64'):
            return 'macos-arm64'
        if architecture == 'x86_64':
            return 'macos-x64'
        raise ValueError('Архитектура Mac не поддерживается компилятором Pybricks.')
    return 'windows-x64' if sys.platform == 'win32' else 'linux-x64'


async def compile_program(path, abi):
    root = Path(__file__).resolve().parent / 'compiler'
    compiler = root / compiler_host()
    if not compiler.is_dir():
        raise ValueError('В комплекте RoboMost не найден компилятор MicroPython для Pybricks.')
    for directory in (compiler, root / 'common'):
        location = str(directory)
        if location not in sys.path:
            sys.path.insert(0, location)
    try:
        from pybricksdev.compile import compile_multi_file
    except ImportError as error:
        raise ValueError('В комплекте RoboMost не найден компилятор MicroPython для Pybricks.') from error
    try:
        return await compile_multi_file(str(path), abi)
    except CalledProcessError as error:
        details = (error.stderr or b'').decode('utf-8', 'replace').strip()
        message = 'Компилятор Pybricks не смог подготовить программу.'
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
        self.connection_phase = 'определении модели хаба'
        identity = await self.client.read_gatt_char(DEVICE_ID)
        if len(identity) != 7:
            raise ValueError(f'Ответ с идентификатором хаба содержит {len(identity)} байт вместо 7.')
        source, vendor, product, revision = unpack_from('<BHHH', identity)
        if source != 1 or vendor != 0x0397 or product not in (0x81, 0x83) or revision != 0:
            raise ValueError(
                'Нужен SPIKE Prime или SPIKE Essential с Pybricks. '
                f'Идентификатор хаба {source:02x}/{vendor:04x}/{product:04x}/{revision:04x}.'
            )
        self.model = 'Prime' if product == 0x81 else 'Essential'
        self.connection_phase = 'чтении версии прошивки'
        self.version = bytes(await self.client.read_gatt_char(FIRMWARE)).rstrip(b'\0').decode('ascii', 'replace')
        if not self.version:
            raise ValueError('Хаб вернул пустой номер версии.')
        self.connection_phase = 'чтении параметров загрузки Pybricks'
        data = await self.client.read_gatt_char(CAPABILITIES)
        if len(data) not in (10, 11):
            raise ValueError(f'Ответ с параметрами загрузки содержит {len(data)} байт вместо 10 или 11.')
        self.write_size, flags, self.max_program = unpack_from('<HII', data)
        if self.write_size <= 5 or not flags & 0x26:
            raise ValueError(f'Хаб не поддерживает загрузку программ ABI 6. Размер пакета {self.write_size}, возможности 0x{flags:x}.')
        self.abi = (6, 3) if flags & 0x20 else (6, 1) if flags & 4 else 6
        self.slots = data[10] if len(data) > 10 else 0
        self.slot = None if self.slots else 0
        self.connection_phase = 'подписке на сообщения хаба'
        await self.client.start_notify(COMMAND, self.received)
        self.connection_phase = 'ожидании состояния хаба'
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
            raise ValueError('Останови программу Pybricks перед загрузкой.')
        if self.slots and self.slot is None:
            raise ValueError('Хаб Pybricks не сообщил выбранную ячейку. Выбери ячейку на хабе и повтори загрузку.')
        if self.slots and slot != self.slot:
            raise ValueError('Ячейка Pybricks изменилась. Подтверди загрузку в новую ячейку.')
        # The editor saves files before dispatch. Check the exact main file before
        # compilation, which can also include imported modules from that folder.
        saved = path.read_text(encoding='utf-8-sig').replace('\r\n', '\n')
        if saved != source.replace('\r\n', '\n'):
            raise ValueError('Файл изменился после сохранения. Повтори загрузку.')
        program = await compile_program(path, self.abi)
        if not program or len(program) > self.max_program:
            raise ValueError(f'Программа Pybricks не помещается в память хаба ({self.max_program} байт).')
        if self.running or (self.slots and slot != self.slot):
            raise ValueError('Состояние Pybricks изменилось. Повтори загрузку.')
        await self.write(pack('<BI', 3, 0))
        payload_size = self.write_size - 5
        for offset in range(0, len(program), payload_size):
            await self.write(pack('<BI', 4, offset) + program[offset:offset + payload_size])
        await self.write(pack('<BI', 3, len(program)))

    async def start(self, slot):
        await self.write(bytes((1, slot)) if self.slots else b'\x01')

    async def stop(self):
        await self.write(b'\x00')
