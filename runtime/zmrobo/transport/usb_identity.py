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
                         volumeLabels=disk.get('volumeLabels', []),
                         diskDevices=[disk['device']] if disk else []))
    return rows, notes


def windows_usb_interfaces(addresses=None, timeout=WINDOWS_TIMEOUT):
    if (addresses is not None and not addresses) or sys.platform != 'win32':
        return []
    worker = Path(__file__).resolve()
    targets = ','.join(addresses or [])

    def run(arguments, timeout):
        try:
            return subprocess.run(arguments, capture_output=True, timeout=timeout, creationflags=0x08000000)
        except subprocess.TimeoutExpired as error:
            raise RuntimeError(f'Сопоставление USB-интерфейсов заняло больше {timeout} секунд.') from error

    result = run([sys.executable, '-I', '-B', str(worker), targets], timeout)
    if result.returncode == UNAVAILABLE and timeout >= WINDOWS_TIMEOUT:
        # The old PowerShell implementation is only for systems without the native API.
        result = run(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                      '-File', str(worker.with_suffix('.ps1')), '-PortAddresses', targets], WINDOWS_TIMEOUT)
    if result.returncode:
        details = result.stderr.decode('utf-8-sig', errors='replace').strip()[:500]
        raise RuntimeError('Windows не предоставила сведения для сопоставления USB-диска и COM-порта: ' + details)
    data = json.loads(result.stdout.decode('utf-8-sig'))
    if isinstance(data, dict) and isinstance(data.get('ports'), list):
        return data
    if not isinstance(data, list):
        raise ValueError('Некорректный список интерфейсов USB.')
    return data


def enrich_ports(ports, interfaces):
    result = []
    for port in ports:
        row = dict(port)
        match = next((x for x in interfaces if str(x.get('address', '')).upper() == row['address'].upper()), None)
        if match and match.get('physicalId'):
            row.update(physicalId=match['physicalId'], containerId=match.get('containerId'),
                       matchMethod=match.get('matchMethod'), mountpoints=match.get('mountpoints') or [],
                       diskDevices=match.get('diskDevices') or [], volumeLabels=match.get('volumeLabels') or [])
        result.append(row)
    return result


def native_main(addresses):
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    try:
        from windows_usb_devices import WindowsUsbDevices
        devices = WindowsUsbDevices()
    except (AttributeError, ImportError) as error:
        print(str(error), file=sys.stderr)
        return UNAVAILABLE
    start = time.monotonic()
    ports = devices.ports()
    disks = devices.disks()
    devices.volumes(disks)
    rows, notes = match_usb_interfaces(ports, disks, addresses)
    result = dict(strategy='SetupAPI', ports=rows, diskDiagnostics=disks, portDiagnostics=ports, notes=notes,
                  elapsedMs=int((time.monotonic() - start) * 1000))
    print(json.dumps(result, separators=(',', ':')))
    return 0


if __name__ == '__main__':
    try:
        sys.exit(native_main(sys.argv[1].split(',') if len(sys.argv) > 1 else []))
    except OSError as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
