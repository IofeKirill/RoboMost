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


def guid(value):
    return GUID.from_buffer_copy(UUID(value).bytes_le)


PORTS = guid('4d36e978-e325-11ce-bfc1-08002be10318')
DISKS = guid('53f56307-b6bf-11d0-94f2-00a0c91efb8b')
CONTAINER = PropertyKey(guid('8c7ed206-3f8a-4827-b3ab-ae9e1faefc6c'), 2)
USB_PARENT = re.compile(r'^USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4}([^\\]*)\\', re.I)
COM_NAME = re.compile(r'COM[0-9]+\Z', re.I)
INVALID_HANDLE = ct.c_void_p(-1).value
NO_MORE_ITEMS = 259
PRESENT = 0x02
DEVICE_INTERFACE = 0x10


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

    def ports(self):
        import winreg

        device_set = self.get_class(ct.byref(PORTS), None, None, PRESENT)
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
                handle = self.open_port_key(device_set, ct.byref(device), 1, 0, 1, winreg.KEY_QUERY_VALUE)
                if handle == INVALID_HANDLE:
                    continue
                try:
                    address, _ = winreg.QueryValueEx(handle, 'PortName')
                except OSError:
                    continue
                finally:
                    winreg.CloseKey(handle)
                if isinstance(address, str) and COM_NAME.fullmatch(address):
                    result.append(dict(self.identity(device.devInst), address=address.upper()))
        finally:
            self.close_class(device_set)
        return result

    def storage_number(self, path):
        # Zero desired access is sufficient for IOCTL_STORAGE_GET_DEVICE_NUMBER.
        handle = self.open_path(path, 0, 7, None, 3, 0, None)
        if handle == INVALID_HANDLE:
            return None
        try:
            storage = StorageNumber()
            size = wt.DWORD()
            if self.device_io(handle, 0x002D1080, None, 0, ct.byref(storage), ct.sizeof(storage),
                              ct.byref(size), None) and size.value == ct.sizeof(storage):
                if storage.deviceNumber != 0xFFFFFFFF:
                    return storage.deviceType, storage.deviceNumber
        finally:
            self.close_path(handle)
        return None

    def disks(self):
        device_set = self.get_class(ct.byref(DISKS), None, None, PRESENT | DEVICE_INTERFACE)
        if device_set == INVALID_HANDLE:
            if ct.get_last_error() == NO_MORE_ITEMS:
                return []
            raise ct.WinError(ct.get_last_error())
        result = []
        try:
            index = 0
            while True:
                interface = DeviceInterface(cbSize=ct.sizeof(DeviceInterface))
                if not self.enum_interface(device_set, None, ct.byref(DISKS), index, ct.byref(interface)):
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
                identity = self.identity(device.devInst)
                if not identity['rootId'] and not any(i.startswith(('USB\\', 'USBSTOR\\'))
                                                     for i in identity['parentChain']):
                    continue
                path = ct.wstring_at(ct.addressof(detail) + ct.sizeof(wt.DWORD))
                number = self.storage_number(path)
                if number is not None:
                    result.append(dict(identity, device=f'{identity["instanceId"]}:{number[1]}',
                                       number=number, mountpoints=[], volumeLabels=[]))
        finally:
            self.close_class(device_set)
        return result

    def volumes(self, physical_disks):
        by_number = {}
        for disk in physical_disks:
            by_number.setdefault(disk['number'], []).append(disk)
        if not by_number:
            return
        available = self.get_disks()
        for index, letter in enumerate(ascii_uppercase):
            if not available & (1 << index):
                continue
            mount = f'{letter}:\\'
            if self.get_disk_type(mount) not in (2, 3):  # removable and fixed local disks
                continue
            matches = by_number.get(self.storage_number('\\\\.\\' + mount[:2]), ())
            if len(matches) != 1:
                continue
            disk = matches[0]
            disk['mountpoints'].append(mount)
            label = ct.create_unicode_buffer(261)
            if self.get_volume_info(mount, label, len(label), None, None, None, None, 0) and label.value:
                disk['volumeLabels'].append(label.value)
