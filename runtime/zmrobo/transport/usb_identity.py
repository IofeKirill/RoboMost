"""Match Windows disk/COM interfaces by their common physical USB ancestor."""
import json
import subprocess
import sys
import time
from pathlib import Path


WINDOWS_TIMEOUT = 8
UNAVAILABLE = 78


def match_usb_interfaces(ports, disks, addresses=None):
    wanted = {address.upper() for address in addresses or ()}
    rows = []
    notes = []
    for port in ports:
        address = port['address']
        if wanted and address not in wanted:
            continue
        root = port['rootId']
        container = port['containerId']
        matches = [disk for disk in disks if root and disk['rootId'] == root]
        identity = root
        method = 'USB parent'
        if not matches and container:
            # Keep all present COM ports and physical disks in this uniqueness check,
            # even if the caller only asked about one port or a disk has no mount.
            shared_ports = [item for item in ports if item['containerId'] == container]
            shared_disks = [disk for disk in disks if disk['containerId'] == container]
            if len(shared_ports) == len(shared_disks) == 1:
                disk = shared_disks[0]
                # Explicit and different physical USB ancestors are stronger evidence.
                if not root or not disk['rootId']:
                    matches = [disk]
                    method = 'ContainerId'
                    identity = 'CONTAINER:' + container
            elif shared_disks:
                notes.append(f'Ambiguous ContainerId for {address}: {container}')
        if len(matches) != 1:
            notes.append(f'No unique USB disk match for {address}')
            matches = []
        disk = matches[0] if matches else {}
        rows.append(dict(address=address, physicalId=identity, rootId=root, containerId=container,
                         matchMethod=method, mountpoints=disk.get('mountpoints', []),
                         volumeLabels=disk.get('volumeLabels', []), volumePaths=disk.get('volumePaths', {}),
                         diskInstanceId=disk.get('instanceId', ''),
                         diskDevices=[disk['device']] if disk else []))
    return rows, notes


def _read_windows_snapshot(result):
    if result.returncode:
        details = result.stderr.decode('utf-8-sig', errors='replace').strip()[:500]
        raise RuntimeError('Windows не предоставила сведения для сопоставления USB-диска и COM-порта: ' + details)
    data = json.loads(result.stdout.decode('utf-8-sig'))
    if isinstance(data, dict) and isinstance(data.get('ports'), list):
        return data
    if not isinstance(data, list):
        raise ValueError('Некорректный список интерфейсов USB.')
    return data


def _port_rows(snapshot, address):
    rows = snapshot['ports'] if isinstance(snapshot, dict) else snapshot
    return [port for port in rows if port.get('address', '').upper() == address.upper()]


def _unmounted_firmware_port(snapshot, address):
    ports = _port_rows(snapshot, address)
    # A missing mount can be an incomplete inventory, but ambiguity is positive
    # evidence and must not be overridden by a less complete enumeration.
    if len(ports) > 1 or any(port.get('mountpoints') for port in ports):
        return False
    if not isinstance(snapshot, dict):
        return False
    native_ports = [port for port in snapshot.get('portDiagnostics', [])
                    if port.get('address', '').upper() == address.upper()]
    if len(native_ports) > 1:
        return False
    if native_ports:
        port = native_ports[0]
        root, container = port.get('rootId'), port.get('containerId')
        disks = snapshot.get('diskDiagnostics', [])
        rooted = [disk for disk in disks if root and disk.get('rootId') == root]
        if rooted:
            return len(rooted) == 1
        if container:
            peers = [device for device in snapshot.get('portDiagnostics', [])
                     if device.get('containerId') == container]
            same_container = [disk for disk in disks if disk.get('containerId') == container]
            if same_container and (len(peers) > 1 or len(same_container) > 1):
                return False
    return True


def _firmware_cim_match(native, fallback, address):
    """Use CIM only when it independently establishes the USB parent and volume."""
    rows = _port_rows(fallback, address)
    if len(rows) != 1:
        return False
    row = rows[0]
    mounts = set(row.get('mountpoints') or ())
    root = row.get('rootId')
    if (row.get('matchMethod') != 'USB parent' or not root or len(mounts) != 1
            or len(set(row.get('diskDevices') or ())) != 1
            or mounts.intersection(native.get('ambiguousMounts', []))
            or not (row.get('volumePaths') or {}).get(next(iter(mounts)))):
        return False
    ports = _port_rows(native, address)
    if ports and ports[0].get('rootId') not in ('', None, root):
        return False
    native_disk = ports[0].get('diskInstanceId') if ports else None
    if native_disk and row.get('diskInstanceId', '').upper() != native_disk.upper():
        return False
    for disk in native.get('diskDiagnostics', []):
        if not mounts.intersection(disk.get('mountpoints') or ()):
            continue
        if (disk.get('rootId') not in ('', None, root)
                or disk.get('instanceId', '').upper() not in ('', row.get('diskInstanceId', '').upper())):
            return False
    return True


def windows_usb_interfaces(addresses=None, timeout=WINDOWS_TIMEOUT, *, firmware_address=None):
    if (addresses is not None and not addresses) or sys.platform != 'win32':
        return []
    worker = Path(__file__).resolve()
    targets = ','.join(addresses or [])

    def run(arguments, timeout):
        try:
            return subprocess.run(arguments, capture_output=True, timeout=timeout, creationflags=0x08000000)
        except subprocess.TimeoutExpired as error:
            raise RuntimeError(f'Сопоставление USB-интерфейсов заняло больше {timeout} секунд.') from error

    def legacy_snapshot():
        args = ['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                '-File', str(worker.with_suffix('.ps1')), '-PortAddresses', targets]
        return _read_windows_snapshot(run(args, WINDOWS_TIMEOUT))

    arguments = [sys.executable, '-I', '-B', str(worker), targets]
    if firmware_address:
        arguments.append(firmware_address)
    result = run(arguments, timeout)
    if result.returncode == UNAVAILABLE and timeout >= WINDOWS_TIMEOUT:
        return legacy_snapshot()
    data = _read_windows_snapshot(result)
    if firmware_address and _unmounted_firmware_port(data, firmware_address):
        # Some Windows storage drivers omit the logical volume from the native
        # inventory. The independent CIM association can recover it for firmware.
        try:
            fallback = legacy_snapshot()
        except (OSError, RuntimeError, ValueError):
            return data
        if _firmware_cim_match(data, fallback, firmware_address):
            return fallback
    return data


def enrich_ports(ports, interfaces):
    result = []
    for port in ports:
        row = dict(port)
        matches = [item for item in interfaces if str(item.get('address', '')).upper() == row['address'].upper()]
        if len(matches) == 1 and matches[0].get('physicalId'):
            match = matches[0]
            row.update(physicalId=match['physicalId'], containerId=match.get('containerId'),
                       matchMethod=match.get('matchMethod'), mountpoints=match.get('mountpoints') or [],
                       diskDevices=match.get('diskDevices') or [], volumeLabels=match.get('volumeLabels') or [])
        result.append(row)
    return result


def native_main(addresses, discovery_address=''):
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    try:
        from windows_usb_devices import WindowsUsbDevices
        devices = WindowsUsbDevices()
    except (AttributeError, ImportError) as error:
        print(str(error), file=sys.stderr)
        return UNAVAILABLE
    start = time.monotonic()
    ports = devices.ports([*addresses, discovery_address])
    disks = devices.disks()
    ambiguous_mounts = devices.volumes(disks)
    rows, notes = match_usb_interfaces(ports, disks, addresses)
    result = dict(strategy='SetupAPI', ports=rows, diskDiagnostics=disks, portDiagnostics=ports, notes=notes,
                  ambiguousMounts=ambiguous_mounts,
                  elapsedMs=int((time.monotonic() - start) * 1000))
    print(json.dumps(result, separators=(',', ':')))
    return 0


if __name__ == '__main__':
    try:
        addresses = sys.argv[1].split(',') if len(sys.argv) > 1 else []
        discovery_address = sys.argv[2] if len(sys.argv) > 2 else ''
        sys.exit(native_main(addresses, discovery_address))
    except OSError as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
