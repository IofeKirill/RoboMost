import ctypes as ct
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import patch


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'runtime' / 'zmrobo' / 'transport'))
import windows_usb_devices as usb
import firmware_update as firmware
import usb_identity


class PortDiscoveryTests(unittest.TestCase):
    def setUp(self):
        self.setup_classes = {bytes(usb.PORTS): [], bytes(usb.MODEMS): [], None: []}
        self.interfaces = []
        self.registry = {}
        self.class_queries = []
        self.closed = []
        self.devices = object.__new__(usb.WindowsUsbDevices)
        self.devices.get_class = self.get_class
        self.devices.close_class = self.closed.append
        self.devices.enum_device = self.enum_device
        self.devices.enum_interface = self.enum_interface
        self.devices.get_interface = self.get_interface
        self.devices.get_interface_property = self.get_interface_property
        self.devices.registry_port_name = lambda _, device: self.registry.get(device.devInst)
        self.devices.identity = lambda devinst: {'instanceId': f'node-{devinst}', 'rootId': f'usb-{devinst}'}
        last_error = patch.object(ct, 'get_last_error', return_value=usb.NO_MORE_ITEMS, create=True)
        last_error.start()
        self.addCleanup(last_error.stop)

    def get_class(self, guid, _enumerator, _parent, flags):
        key = bytes(guid._obj) if guid is not None else None
        self.class_queries.append((key, flags))
        return key

    def enum_device(self, device_set, index, info):
        nodes = self.setup_classes[device_set]
        if index >= len(nodes):
            return False
        info._obj.devInst = nodes[index]
        return True

    def enum_interface(self, device_set, _device, guid, index, info):
        self.assertEqual(bytes(usb.COM_INTERFACES), device_set)
        self.assertEqual(device_set, bytes(guid._obj))
        if index >= len(self.interfaces):
            return False
        info._obj.reserved = index
        return True

    def get_interface(self, _device_set, interface, detail, _size, needed, info):
        if detail is None:
            needed._obj.value = 64
            return False
        self.assertEqual(8 if ct.sizeof(ct.c_void_p) == 8 else 6,
                         ct.cast(detail, ct.POINTER(usb.wt.DWORD)).contents.value)
        info._obj.devInst = self.interfaces[interface._obj.reserved][0]
        return True

    def get_interface_property(self, _device_set, interface, key, kind, value, size, _needed, _flags):
        self.assertEqual(bytes(key._obj.fmtid), bytes(usb.SERIAL_PORT_NAME.fmtid))
        self.assertEqual(key._obj.pid, 4)
        self.assertEqual(size, ct.sizeof(value))
        name = self.interfaces[interface._obj.reserved][1]
        if name is None:
            return False
        kind._obj.value = usb.PROPERTY_STRING
        value.value = name
        return True

    def test_interface_recovers_port_missing_from_setup_classes(self):
        self.interfaces.append((41, 'com4'))
        self.assertEqual(self.devices.ports(['COM4']), [
            {'address': 'COM4', 'instanceId': 'node-41', 'rootId': 'usb-41'},
        ])
        self.assertIn((bytes(usb.COM_INTERFACES), usb.PRESENT | usb.DEVICE_INTERFACE), self.class_queries)
        self.assertNotIn((None, usb.PRESENT | usb.ALL_CLASSES), self.class_queries)
        self.assertEqual(len(self.closed), len(self.class_queries))

    def test_interface_can_use_port_name_on_its_owning_devnode(self):
        self.interfaces.append((41, None))
        self.registry[41] = 'COM4'
        result, = self.devices.ports()
        self.assertEqual((result['address'], result['instanceId']), ('COM4', 'node-41'))

    def test_duplicate_devnode_is_merged_but_conflicting_com4_is_kept(self):
        self.setup_classes[bytes(usb.PORTS)].append(41)
        self.registry[41] = 'COM4'
        self.interfaces.extend([(41, 'COM4'), (73, 'COM4')])
        self.assertEqual([(p['address'], p['instanceId']) for p in self.devices.ports(['COM4'])],
                         [('COM4', 'node-41'), ('COM4', 'node-73')])

    def test_targeted_fallback_keeps_port_peers_from_vendor_setup_classes(self):
        self.setup_classes[None].extend([41, 73])
        self.registry.update({41: 'COM4', 73: 'COM7'})
        self.assertEqual(self.devices.ports(), [])
        self.assertNotIn((None, usb.PRESENT | usb.ALL_CLASSES), self.class_queries)
        self.assertEqual([port['address'] for port in self.devices.ports(['COM4', ''])], ['COM4', 'COM7'])
        self.assertIn((None, usb.PRESENT | usb.ALL_CLASSES), self.class_queries)

    def test_firmware_recovers_missing_setup_class_port_for_each_controller(self):
        for controller, address, mount in (('E6', 'COM3', 'E:\\'), ('M6', 'COM4', 'J:\\'), ('E7', 'COM5', 'H:\\')):
            with self.subTest(controller=controller):
                self.interfaces = [(41, address)]
                self.devices.identity = lambda _: {'instanceId': 'node-41', 'rootId': 'robo-port', 'containerId': ''}
                volume_id = '\\\\?\\Volume{' + controller + '}\\'
                safe_disk = {'rootId': 'robo-port', 'containerId': '', 'device': 'disk-41', 'instanceId': 'disk-node-41',
                             'mountpoints': [mount], 'volumeLabels': [controller + '-RCU'], 'volumePaths': {mount: volume_id}}
                decoy = dict(safe_disk, rootId='another-port', device='disk-73', instanceId='disk-node-73',
                             mountpoints=['X:\\'], volumePaths={'X:\\': 'different-guid'})
                self.devices.disks = lambda: [safe_disk, decoy]
                self.devices.volumes = lambda _: []

                def worker(arguments, **_):
                    self.assertEqual(arguments[-2:], ['', address])
                    output = StringIO()
                    with redirect_stdout(output):
                        code = usb_identity.native_main([], address)
                    return subprocess.CompletedProcess(arguments, code, output.getvalue().encode(), b'')

                with patch.object(usb, 'WindowsUsbDevices', return_value=self.devices), patch.object(sys, 'platform', 'win32'), \
                        patch.object(subprocess, 'run', side_effect=worker), patch.object(firmware, '_windows_volume_path', return_value=volume_id):
                    target = firmware._windows_volume(address)
                self.assertEqual((target.mount, target.root, target.disk_id), (mount, volume_id, 'disk-41'))

    def test_conflicting_com_interfaces_are_not_used_as_reconnect_identity(self):
        first = {'address': 'COM4', 'physicalId': 'device-1'}
        other = {'address': 'com4', 'physicalId': 'device-2'}
        port = {'address': 'COM4'}
        self.assertEqual(usb_identity.enrich_ports([port], [first, other]), [port])


if __name__ == '__main__':
    unittest.main()
