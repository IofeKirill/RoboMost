"""Read Windows USB topology without WMI queries or USB device writes."""
import ctypes as ct
import re
from ctypes import wintypes as wt
from string import ascii_uppercase
from uuid import UUID


class GUID(ct.Structure):
    _fields_ = [('data1', ct.c_uint32), ('data2', ct.c_uint16), ('data3', ct.c_uint16),
                ('data4', ct.c_ubyte * 8)]


class PropertyKey(ct.Structure):
    _fields_ = [('fmtid', GUID), ('pid', wt.DWORD)]


class DeviceInfo(ct.Structure):
    _fields_ = [('cbSize', wt.DWORD), ('classGuid', GUID), ('devInst', wt.DWORD),
                ('reserved', ct.c_size_t)]


class DeviceInterface(ct.Structure):
    _fields_ = [('cbSize', wt.DWORD), ('classGuid', GUID), ('flags', wt.DWORD),
                ('reserved', ct.c_size_t)]


class StorageNumber(ct.Structure):
    _fields_ = [('deviceType', wt.DWORD), ('deviceNumber', wt.DWORD), ('partitionNumber', wt.DWORD)]


class DiskExtent(ct.Structure):
    _fields_ = [('diskNumber', wt.DWORD), ('startingOffset', ct.c_int64), ('extentLength', ct.c_int64)]


class VolumeDiskExtents(ct.Structure):
    _fields_ = [('extentCount', wt.DWORD), ('extent', DiskExtent)]


def guid(value):
    return GUID.from_buffer_copy(UUID(value).bytes_le)


PORTS = guid('4d36e978-e325-11ce-bfc1-08002be10318')
MODEMS = guid('4d36e96d-e325-11ce-bfc1-08002be10318')
COM_INTERFACES = guid('86e0d1e0-8089-11d0-9ce4-08003e301f73')
DISKS = guid('53f56307-b6bf-11d0-94f2-00a0c91efb8b')
CONTAINER = PropertyKey(guid('8c7ed206-3f8a-4827-b3ab-ae9e1faefc6c'), 2)
SERIAL_PORT_NAME = PropertyKey(guid('4c6bf15c-4c03-4aac-91f5-64c0f852bcf4'), 4)
USB_PARENT = re.compile(r'^USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4}([^\\]*)\\', re.I)
COM_NAME = re.compile(r'COM[0-9]+\Z', re.I)
INVALID_HANDLE = ct.c_void_p(-1).value
NO_MORE_ITEMS = 259
MORE_DATA = 234
PRESENT = 0x02
ALL_CLASSES = 0x04
DEVICE_INTERFACE = 0x10
PROPERTY_STRING = 0x12
FILE_DEVICE_DISK = 7
IOCTL_STORAGE_GET_DEVICE_NUMBER = 0x002D1080
IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS = 0x00560000
MULTIPLE_EXTENTS = -1


def api(dll, name, result, *args):
    function = getattr(dll, name)
    function.restype = result
    function.argtypes = args
    return function


class WindowsUsbDevices:
    def __init__(self):
        setup = ct.WinDLL('setupapi', use_last_error=True)
        cm = ct.WinDLL('cfgmgr32', use_last_error=True)
        kernel = ct.WinDLL('kernel32', use_last_error=True)
        # A removable drive can vanish during the snapshot. Keep the helper noninteractive.
        api(kernel, 'SetErrorMode', wt.UINT, wt.UINT)(0x1 | 0x8000)
        dword_ptr = ct.POINTER(wt.DWORD)
        self.get_class = api(setup, 'SetupDiGetClassDevsW', wt.HANDLE, ct.POINTER(GUID), wt.LPCWSTR,
                             wt.HWND, wt.DWORD)
        self.close_class = api(setup, 'SetupDiDestroyDeviceInfoList', wt.BOOL, wt.HANDLE)
        self.enum_device = api(setup, 'SetupDiEnumDeviceInfo', wt.BOOL, wt.HANDLE, wt.DWORD,
                               ct.POINTER(DeviceInfo))
        self.enum_interface = api(setup, 'SetupDiEnumDeviceInterfaces', wt.BOOL, wt.HANDLE,
                                  ct.POINTER(DeviceInfo), ct.POINTER(GUID), wt.DWORD,
                                  ct.POINTER(DeviceInterface))
        self.get_interface = api(setup, 'SetupDiGetDeviceInterfaceDetailW', wt.BOOL, wt.HANDLE,
                                 ct.POINTER(DeviceInterface), ct.c_void_p, wt.DWORD, dword_ptr,
                                 ct.POINTER(DeviceInfo))
        self.get_interface_property = api(setup, 'SetupDiGetDeviceInterfacePropertyW', wt.BOOL, wt.HANDLE,
                                          ct.POINTER(DeviceInterface), ct.POINTER(PropertyKey), dword_ptr,
                                          ct.c_void_p, wt.DWORD, dword_ptr, wt.DWORD)
        self.open_port_key = api(setup, 'SetupDiOpenDevRegKey', wt.HKEY, wt.HANDLE,
                                 ct.POINTER(DeviceInfo), wt.DWORD, wt.DWORD, wt.DWORD, wt.DWORD)
        self.get_parent = api(cm, 'CM_Get_Parent', wt.DWORD, dword_ptr, wt.DWORD, wt.ULONG)
        self.get_id = api(cm, 'CM_Get_Device_IDW', wt.DWORD, wt.DWORD, wt.LPWSTR, wt.ULONG, wt.ULONG)
        self.get_property = api(cm, 'CM_Get_DevNode_PropertyW', wt.DWORD, wt.DWORD,
                                ct.POINTER(PropertyKey), dword_ptr, ct.c_void_p, dword_ptr, wt.ULONG)
        self.get_disks = api(kernel, 'GetLogicalDrives', wt.DWORD)
        self.get_disk_type = api(kernel, 'GetDriveTypeW', wt.UINT, wt.LPCWSTR)
        self.get_volume_info = api(kernel, 'GetVolumeInformationW', wt.BOOL, wt.LPCWSTR, wt.LPWSTR,
                                   wt.DWORD, dword_ptr, dword_ptr, dword_ptr, wt.LPWSTR, wt.DWORD)
        self.get_volume_path = api(kernel, 'GetVolumeNameForVolumeMountPointW', wt.BOOL, wt.LPCWSTR,
                                   wt.LPWSTR, wt.DWORD)
        self.open_path = api(kernel, 'CreateFileW', wt.HANDLE, wt.LPCWSTR, wt.DWORD, wt.DWORD,
                             ct.c_void_p, wt.DWORD, wt.DWORD, wt.HANDLE)
        self.close_path = api(kernel, 'CloseHandle', wt.BOOL, wt.HANDLE)
        self.device_io = api(kernel, 'DeviceIoControl', wt.BOOL, wt.HANDLE, wt.DWORD, ct.c_void_p,
                             wt.DWORD, ct.c_void_p, wt.DWORD, dword_ptr, ct.c_void_p)

    def identity(self, devinst):
        chain = []
        container_id = ''
        root_id = ''
        seen = set()
        for _ in range(16):
            if devinst in seen:
                break
            seen.add(devinst)
            instance = ct.create_unicode_buffer(256)
            if self.get_id(devinst, instance, len(instance), 0):
                break
            instance_id = instance.value.upper()
            chain.append(instance_id)
            if not container_id:
                container = GUID()
                size = wt.DWORD(ct.sizeof(container))
                kind = wt.DWORD()
                if not self.get_property(devinst, ct.byref(CONTAINER), ct.byref(kind), ct.byref(container),
                                         ct.byref(size), 0) and kind.value == 0x0D:
                    value = str(UUID(bytes_le=bytes(container))).upper()
                    if value not in ('00000000-0000-0000-0000-000000000000',
                                     '00000000-0000-0000-FFFF-FFFFFFFFFFFF'):
                        container_id = value
            usb = USB_PARENT.match(instance_id)
            if usb and not re.search(r'&MI_[0-9A-F]{2}', usb[1]):
                root_id = instance_id
                break
            parent = wt.DWORD()
            if self.get_parent(ct.byref(parent), devinst, 0):
                break
            devinst = parent.value
        return dict(rootId=root_id, containerId=container_id,
                    instanceId=chain[0] if chain else '', parentChain=chain)

    def ports(self, addresses=()):
        result = []
        wanted = {name.upper() for name in addresses if isinstance(name, str) and COM_NAME.fullmatch(name)}

        def append_unique(ports):
            for port in ports:
                # The same devnode can appear in both discovery paths. Keep
                # differing identities so firmware lookup can reject ambiguity.
                if port not in result:
                    result.append(port)

        for class_guid in (PORTS, MODEMS):
            append_unique(self.ports_in_class(class_guid))
        append_unique(self.ports_by_interface())
        if wanted.difference(port['address'] for port in result):
            # Some vendor drivers use a custom setup class. Query the actual
            # registered PortName on its devnode, keeping other COM peers.
            append_unique(self.ports_in_class(None))
        return result

    def registry_port_name(self, device_set, device):
        import winreg

        handle = self.open_port_key(device_set, ct.byref(device), 1, 0, 1, winreg.KEY_QUERY_VALUE)
        if handle == INVALID_HANDLE:
            return None
        try:
            address, _ = winreg.QueryValueEx(handle, 'PortName')
            return address if isinstance(address, str) and COM_NAME.fullmatch(address) else None
        except OSError:
            return None
        finally:
            winreg.CloseKey(handle)

    def ports_in_class(self, class_guid):
        if class_guid is None:
            device_set = self.get_class(None, None, None, PRESENT | ALL_CLASSES)
        else:
            device_set = self.get_class(ct.byref(class_guid), None, None, PRESENT)
        if device_set == INVALID_HANDLE:
            if ct.get_last_error() == NO_MORE_ITEMS:
                return []
            raise ct.WinError(ct.get_last_error())
        result = []
        try:
            index = 0
            while True:
                device = DeviceInfo(cbSize=ct.sizeof(DeviceInfo))
                if not self.enum_device(device_set, index, ct.byref(device)):
                    if ct.get_last_error() == NO_MORE_ITEMS:
                        break
                    raise ct.WinError(ct.get_last_error())
                index += 1
                address = self.registry_port_name(device_set, device)
                if address:
                    result.append(dict(self.identity(device.devInst), address=address.upper()))
        finally:
            self.close_class(device_set)
        return result

    def ports_by_interface(self):
        result = []
        for device_set, interface, device, _ in self.interface_devices(COM_INTERFACES):
            name = ct.create_unicode_buffer(64)
            kind = wt.DWORD()
            address = None
            if self.get_interface_property(device_set, ct.byref(interface), ct.byref(SERIAL_PORT_NAME),
                                           ct.byref(kind), name, ct.sizeof(name), None, 0):
                if kind.value == PROPERTY_STRING and COM_NAME.fullmatch(name.value):
                    address = name.value
            if not address:
                address = self.registry_port_name(device_set, device)
            if address:
                result.append(dict(self.identity(device.devInst), address=address.upper()))
        return result

    def storage_number(self, handle):
        storage = StorageNumber()
        size = wt.DWORD()
        if self.device_io(handle, IOCTL_STORAGE_GET_DEVICE_NUMBER, None, 0, ct.byref(storage), ct.sizeof(storage),
                          ct.byref(size), None) and size.value == ct.sizeof(storage):
            if storage.deviceType == FILE_DEVICE_DISK and storage.deviceNumber != 0xFFFFFFFF:
                return storage.deviceNumber
        return None

    def disk_number(self, path, *, volume=False):
        # Both queries work with zero desired access. On a volume the extents
        # report the physical disk even if the driver exposes a different volume type.
        handle = self.open_path(path, 0, 7, None, 3, 0, None)
        if handle == INVALID_HANDLE:
            return None
        try:
            if volume:
                extents = VolumeDiskExtents()
                size = wt.DWORD()
                if self.device_io(handle, IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, None, 0, ct.byref(extents),
                                  ct.sizeof(extents), ct.byref(size), None):
                    if extents.extentCount > 1:
                        return MULTIPLE_EXTENTS
                    if (size.value == ct.sizeof(extents) and extents.extentCount == 1
                            and extents.extent.diskNumber != 0xFFFFFFFF):
                        return extents.extent.diskNumber
                    return None
                if ct.get_last_error() == MORE_DATA:
                    return MULTIPLE_EXTENTS
            return self.storage_number(handle)
        finally:
            self.close_path(handle)

    def interface_devices(self, class_guid):
        device_set = self.get_class(ct.byref(class_guid), None, None, PRESENT | DEVICE_INTERFACE)
        if device_set == INVALID_HANDLE:
            if ct.get_last_error() == NO_MORE_ITEMS:
                return
            raise ct.WinError(ct.get_last_error())
        try:
            index = 0
            while True:
                interface = DeviceInterface(cbSize=ct.sizeof(DeviceInterface))
                if not self.enum_interface(device_set, None, ct.byref(class_guid), index, ct.byref(interface)):
                    if ct.get_last_error() == NO_MORE_ITEMS:
                        break
                    raise ct.WinError(ct.get_last_error())
                index += 1
                required = wt.DWORD()
                self.get_interface(device_set, ct.byref(interface), None, 0, ct.byref(required), None)
                if required.value < 8:
                    continue
                detail = ct.create_string_buffer(required.value)
                # SetupAPI expects the native Unicode cbSize (x64: 8, x86: 6).
                # DevicePath follows the DWORD in both layouts.
                ct.cast(detail, ct.POINTER(wt.DWORD)).contents.value = 8 if ct.sizeof(ct.c_void_p) == 8 else 6
                device = DeviceInfo(cbSize=ct.sizeof(DeviceInfo))
                if not self.get_interface(device_set, ct.byref(interface), detail, required, None, ct.byref(device)):
                    continue
                yield device_set, interface, device, detail
        finally:
            self.close_class(device_set)

    def disks(self):
        result = []
        for _, _, device, detail in self.interface_devices(DISKS):
            identity = self.identity(device.devInst)
            if not identity['rootId'] and not any(i.startswith(('USB\\', 'USBSTOR\\'))
                                                 for i in identity['parentChain']):
                continue
            path = ct.wstring_at(ct.addressof(detail) + ct.sizeof(wt.DWORD))
            number = self.disk_number(path)
            # Keep disks whose driver did not expose a number in the topology
            # so they cannot make a different matching disk appear unique.
            result.append(dict(identity, device=f'{identity["instanceId"]}:{number}',
                               number=number, mountpoints=[], volumeLabels=[], volumePaths={}))
        return result

    def volumes(self, physical_disks):
        by_number = {}
        for disk in physical_disks:
            if disk['number'] is not None:
                by_number.setdefault(disk['number'], []).append(disk)
        if not physical_disks:
            return []
        ambiguous_mounts = []
        available = self.get_disks()
        for index, letter in enumerate(ascii_uppercase):
            if not available & (1 << index):
                continue
            mount = f'{letter}:\\'
            if self.get_disk_type(mount) not in (2, 3):  # removable and fixed local disks
                continue
            path = ct.create_unicode_buffer(50)
            if not self.get_volume_path(mount, path, len(path)):
                continue
            volume_path = path.value
            disk_number = self.disk_number('\\\\.\\' + mount[:2], volume=True)
            if disk_number == MULTIPLE_EXTENTS:
                ambiguous_mounts.append(mount)
                continue
            matches = by_number.get(disk_number, ())
            if len(matches) > 1:
                ambiguous_mounts.append(mount)
            if len(matches) != 1:
                continue
            if not self.get_volume_path(mount, path, len(path)) or path.value != volume_path:
                continue
            disk = matches[0]
            disk['mountpoints'].append(mount)
            disk['volumePaths'][mount] = volume_path
            label = ct.create_unicode_buffer(261)
            if self.get_volume_info(mount, label, len(label), None, None, None, None, 0) and label.value:
                disk['volumeLabels'].append(label.value)
        return ambiguous_mounts
