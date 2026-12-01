"""Official firmware manifests and staging on the USB volume of the active controller."""
from contextlib import contextmanager
import ctypes
from dataclasses import dataclass
import errno
import http.client
import json
import os
import plistlib
from pathlib import Path
import re
import secrets
import stat
import sys
import tempfile
from urllib.error import URLError
from urllib.request import HTTPRedirectHandler, Request, build_opener

from usb_identity import windows_usb_interfaces


ORIGIN = 'https://oss.zmrobo.com/firmware/'
MODELS = {'E6', 'M6', 'E7'}
FILENAME = 'UPDATE.DAT'
VERSION = re.compile(r'[0-9]{1,3}(?:\.[0-9]{1,3}){2}\Z')
MAX_MANIFEST = 16 * 1024
MAX_FIRMWARE = 16 * 1024 * 1024
TRANSFER_CHUNK = 64 * 1024


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *_args, **_kwargs):
        return None


def firmware_version_key(version):
    if not isinstance(version, str) or VERSION.fullmatch(version) is None:
        raise ValueError('Сервер ZMROBO вернул некорректный номер прошивки.')
    return tuple(int(part) for part in version.split('.'))


def _read(url, limit, on_progress=None):
    try:
        with build_opener(NoRedirect()).open(
                Request(url, headers={'Cache-Control': 'no-cache', 'Accept-Encoding': 'identity'}),
                timeout=12) as reply:
            size = reply.headers.get('Content-Length')
            if size is not None and (not size.isdecimal() or not 0 < int(size) <= limit):
                raise ValueError('Сервер ZMROBO вернул недопустимый размер файла.')
            if on_progress is None:
                data = reply.read(limit + 1)
            else:
                received = bytearray()
                total = int(size) if size is not None else 0
                on_progress(0, total)
                while len(received) <= limit:
                    chunk = reply.read1(min(TRANSFER_CHUNK, limit + 1 - len(received)))
                    if not chunk:
                        break
                    received.extend(chunk)
                    on_progress(len(received), total)
                data = bytes(received)
            if not 0 < len(data) <= limit or (size is not None and int(size) != len(data)):
                raise ValueError('Не удалось полностью загрузить данные с сервера ZMROBO.')
            if limit == MAX_FIRMWARE and reply.headers.get_content_type() in ('text/html', 'application/json'):
                raise ValueError('Сервер ZMROBO не вернул файл прошивки.')
            return data
    except (URLError, OSError, http.client.HTTPException) as error:
        raise ConnectionError('Не удалось получить обновление с сервера ZMROBO: ' + str(error)) from error


def official_manifest(model):
    if model not in MODELS:
        raise ValueError('Модель контроллера ZMROBO не определена.')
    base = ORIGIN + model + 'RCU/'
    try:
        manifest = json.loads(_read(base + 'config.json', MAX_MANIFEST))
    except (UnicodeError, json.JSONDecodeError) as error:
        raise ValueError('Сервер ZMROBO вернул некорректный список прошивок.') from error
    if not isinstance(manifest, dict) or manifest.get('url') != base + FILENAME:
        raise ValueError('Ссылка на прошивку не соответствует модели ' + model + '-RCU.')
    version = manifest.get('version')
    firmware_version_key(version)
    return version, manifest['url']


def download_confirmed_firmware(model, confirmed, on_progress=None):
    if official_manifest(model) != confirmed:
        raise ValueError('На сервере появилась другая прошивка. Проверь обновления снова.')
    if on_progress is None:
        data = _read(confirmed[1], MAX_FIRMWARE)
    else:
        data = _read(confirmed[1], MAX_FIRMWARE, on_progress)
    # UPDATE.DAT is a mutable filename on the vendor's server.
    if official_manifest(model) != confirmed:
        raise ValueError('На сервере появилась другая прошивка. Проверь обновления снова.')
    return data


@dataclass(frozen=True)
class FirmwareVolume:
    mount: str
    root: str
    hardware_id: str
    disk_id: str
    device_number: int = 0


def _windows_volume_path(mount):
    from ctypes import wintypes

    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    volume_name = kernel.GetVolumeNameForVolumeMountPointW
    volume_name.argtypes = (wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD)
    volume_name.restype = wintypes.BOOL
    name = ctypes.create_unicode_buffer(1024)
    if not volume_name(mount, name, len(name)):
        raise ctypes.WinError(ctypes.get_last_error())
    return name.value


def _windows_volume(address):
    # Include every COM port so a shared ContainerId cannot masquerade as a unique match.
    identities = windows_usb_interfaces()
    rows = identities['ports'] if isinstance(identities, dict) else identities
    matches = [row for row in rows if row.get('address', '').upper() == address.upper()]
    if len(matches) != 1 or not matches[0].get('physicalId'):
        return None
    match = matches[0]
    mounts = sorted(set(match.get('mountpoints') or []))
    disks = sorted(set(match.get('diskDevices') or []))
    if len(mounts) != 1 or len(disks) != 1 or not re.fullmatch(r'[A-Za-z]:\\', mounts[0]):
        return None
    mount = mounts[0].upper()
    return FirmwareVolume(mount, _windows_volume_path(mount),
                          match.get('rootId') or match['physicalId'], disks[0])


def _usb_parent(path):
    try:
        device = path.resolve(strict=True)
    except FileNotFoundError:
        return None
    for parent in (device, *device.parents):
        if (parent / 'idVendor').is_file() and (parent / 'idProduct').is_file():
            return parent
    return None


def _linux_volume(address):
    serial = os.stat(address)
    if not stat.S_ISCHR(serial.st_mode):
        return None
    usb = _usb_parent(Path('/sys/dev/char') / f'{os.major(serial.st_rdev)}:{os.minor(serial.st_rdev)}')
    if usb is None:
        return None
    volumes = []
    for line in Path('/proc/self/mountinfo').read_text(errors='surrogateescape').splitlines():
        left, right = line.split(' - ', 1)
        mount_id, _, disk, root, mount, options, *_ = left.split()
        filesystem = right.split()[0]
        if (root != '/' or filesystem not in ('vfat', 'msdos', 'exfat')
                or 'rw' not in options.split(',') or _usb_parent(Path('/sys/dev/block') / disk) != usb):
            continue
        mount = re.sub(r'\\([0-7]{3})', lambda match: chr(int(match[1], 8)), mount)
        major, minor = map(int, disk.split(':'))
        volumes.append(FirmwareVolume(mount, mount, str(usb), mount_id + ':' + disk, os.makedev(major, minor)))
    return volumes[0] if len(volumes) == 1 else None


def _darwin_plist(arguments, timeout=5):
    try:
        result = subprocess.run(arguments, capture_output=True, timeout=timeout, check=True)
        return plistlib.loads(result.stdout)
    except (subprocess.SubprocessError, plistlib.InvalidFileException, ValueError) as error:
        raise OSError('macOS не предоставила сведения об USB-диске контроллера.') from error


def _darwin_usb_interfaces(registry, address):
    """Return disks under the unique physical USB device of the serial port."""
    port_devices = set()
    media_devices = {}

    def visit(node, usb):
        if not isinstance(node, dict):
            return
        usb_class = node.get('IOObjectClass')
        if usb_class in ('IOUSBHostDevice', 'IOUSBDevice', 'AppleUSBDevice') or (
                'idVendor' in node and 'idProduct' in node and 'USB Address' in node):
            identifier = node.get('IORegistryEntryID')
            usb = identifier if isinstance(identifier, int) and identifier > 0 else None
        if usb is not None:
            if address in (node.get('IOCalloutDevice'), node.get('IODialinDevice')):
                port_devices.add(usb)
            bsd_name = node.get('BSD Name')
            media_id = node.get('IORegistryEntryID')
            if isinstance(bsd_name, str) and re.fullmatch(r'disk[0-9]+(?:s[0-9]+)*', bsd_name) and (
                    isinstance(media_id, int) and media_id > 0):
                media_devices.setdefault(usb, set()).add((bsd_name, media_id))
        for child in node.get('IORegistryEntryChildren', []):
            visit(child, usb)

    for root in registry:
        visit(root, None)
    if len(port_devices) != 1:
        return None, []
    usb, = port_devices
    disks = sorted(media_devices.get(usb, ()))
    if len(disks) > 4 or len({name for name, _ in disks}) != len(disks):
        return None, []
    return usb, disks


def _darwin_volume(address):
    if Path(address).parent != Path('/dev') or not stat.S_ISCHR(os.stat(address).st_mode):
        return None
    registry = _darwin_plist(['/usr/sbin/ioreg', '-a', '-l', '-w', '0', '-p', 'IOService',
                              '-r', '-c', 'IOUSBHostDevice'])
    if not isinstance(registry, list):
        return None
    usb, disks = _darwin_usb_interfaces(registry, address)
    volumes = []
    for name, media_id in disks:
        info = _darwin_plist(['/usr/sbin/diskutil', 'info', '-plist', '/dev/' + name])
        if not isinstance(info, dict) or info.get('DeviceIdentifier') != name or (
                info.get('BusProtocol') != 'USB' or info.get('Internal') is not False
                or info.get('WritableVolume') is not True or info.get('FilesystemType') not in ('msdos', 'exfat')):
            continue
        mount = info.get('MountPoint')
        if not isinstance(mount, str) or Path(mount).parent != Path('/Volumes') or not os.path.ismount(mount):
            continue
        volume_stat = os.stat(mount, follow_symlinks=False)
        if not stat.S_ISDIR(volume_stat.st_mode):
            continue
        volumes.append(FirmwareVolume(mount, mount, str(usb), f'{name}:{media_id}', volume_stat.st_dev))
    return volumes[0] if len(volumes) == 1 else None


def firmware_volume(address):
    if sys.platform == 'win32':
        return _windows_volume(address)
    if sys.platform == 'linux':
        return _linux_volume(address)
    if sys.platform == 'darwin':
        return _darwin_volume(address)
    return None


@contextmanager
def _volume_root(volume):
    if sys.platform == 'win32':
        # Use the volume GUID for I/O. A drive letter can be reassigned after unplugging.
        yield Path(volume.root)
        return
    directory = os.open(volume.root, os.O_RDONLY | os.O_DIRECTORY)
    try:
        if os.fstat(directory).st_dev != volume.device_number:
            raise OSError('USB-диск контроллера изменился. Подключи его заново.')
        # Keep the mounted directory open even if its path becomes stale.
        yield Path(f'/proc/self/fd/{directory}')
    finally:
        os.close(directory)


def _publish_new_file(source, destination):
    if sys.platform == 'win32':
        from ctypes import wintypes

        move = ctypes.WinDLL('kernel32', use_last_error=True).MoveFileExW
        move.argtypes = (wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD)
        move.restype = wintypes.BOOL
        if move(str(source), str(destination), 0x8):  # MOVEFILE_WRITE_THROUGH, without REPLACE_EXISTING
            return
        code = ctypes.get_last_error()
        if code in (80, 183):
            raise FileExistsError()
        raise ctypes.WinError(code)
    rename = getattr(ctypes.CDLL(None, use_errno=True), 'renameat2', None)
    if rename is None:
        raise OSError('Система не поддерживает безопасную запись файла прошивки на этот диск.')
    rename.argtypes = (ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint)
    rename.restype = ctypes.c_int
    if rename(-100, os.fsencode(source), -100, os.fsencode(destination), 1):  # AT_FDCWD, RENAME_NOREPLACE
        code = ctypes.get_errno()
        if code == errno.EEXIST:
            raise FileExistsError()
        raise OSError(code, os.strerror(code))


def _stage_darwin_firmware(volume, data, verify):
    # Keep every operation relative to a single open mount directory. A detached
    # device cannot redirect the staged update onto another volume at the same path.
    directory = os.open(volume.root, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        if os.fstat(directory).st_dev != volume.device_number:
            raise OSError('USB-диск контроллера изменился. Подключи его заново.')
        try:
            os.stat(FILENAME, dir_fd=directory, follow_symlinks=False)
        except FileNotFoundError:
            pass
        else:
            raise FileExistsError('На диске уже есть UPDATE.DAT. Проверь предыдущее обновление на контроллере.')
        temporary = 'rmfw-' + secrets.token_hex(8) + '.part'
        descriptor = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600, dir_fd=directory)
        try:
            with os.fdopen(descriptor, 'wb') as output:
                output.write(data)
                output.flush()
                os.fsync(output.fileno())
            verify()
            rename = ctypes.CDLL(None, use_errno=True).renameatx_np
            rename.argtypes = (ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint)
            rename.restype = ctypes.c_int
            if rename(directory, os.fsencode(temporary), directory, os.fsencode(FILENAME), 0x4):  # RENAME_EXCL
                code = ctypes.get_errno()
                if code == errno.EEXIST:
                    raise FileExistsError('На диске уже есть UPDATE.DAT. Проверь предыдущее обновление на контроллере.')
                raise OSError(code, os.strerror(code))
        finally:
            try:
                os.unlink(temporary, dir_fd=directory)
            except OSError:
                pass
    finally:
        os.close(directory)


def stage_firmware(volume, data, verify_volume, on_progress=None):
    def verify():
        if verify_volume() != volume:
            raise OSError('USB-диск контроллера изменился. Подключи его заново и проверь обновление.')

    verify()
    if sys.platform == 'darwin':
        _stage_darwin_firmware(volume, data, verify)
        return
    with _volume_root(volume) as root:
        destination = root / FILENAME
        if os.path.lexists(destination):
            raise FileExistsError('На диске уже есть UPDATE.DAT. Проверь предыдущее обновление на контроллере.')
        descriptor, temporary = tempfile.mkstemp(prefix='rmfw-', suffix='.part', dir=root)
        try:
            with os.fdopen(descriptor, 'wb') as output:
                if on_progress is None:
                    output.write(data)
                else:
                    on_progress('write', 0, len(data))
                    for offset in range(0, len(data), TRANSFER_CHUNK):
                        chunk = data[offset:offset + TRANSFER_CHUNK]
                        written = output.write(chunk)
                        if written != len(chunk):
                            raise OSError('Не удалось полностью записать файл прошивки.')
                        on_progress('write', offset + written, len(data))
                output.flush()
                os.fsync(output.fileno())
            if on_progress is not None:
                on_progress('commit')
            verify()
            try:
                _publish_new_file(temporary, destination)
            except FileExistsError as error:
                raise FileExistsError('На диске уже есть UPDATE.DAT. Проверь предыдущее обновление на контроллере.') from error
        finally:
            try:
                os.unlink(temporary)
            except OSError:
                # A removed/read-only volume may leave a .part file, which the controller does not install.
                pass
