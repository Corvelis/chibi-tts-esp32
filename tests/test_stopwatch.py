"""Exercise the flash planner without USB, board identifiers or firmware dumps."""
from contextlib import redirect_stderr, redirect_stdout
import errno
from hashlib import md5
from io import StringIO
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import MagicMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import stopwatch as sw


class StopWatchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        initial = bytearray(b'\xff'*sw.SIZE)
        initial[0x9000:0x9006] = b'config'
        initial[sw.PROD:sw.Y1] = b'P'*(sw.Y1-sw.PROD)
        initial[sw.END:sw.END+4] = b'old!'
        cls.raw = bytes(initial)
        table = b'T'*3072
        a = b'A'*(sw.PROD-sw.Y0)
        b = b'B'*(sw.YOMI_BYTES-len(a))
        cls.files = {sw.APP:b'\xe9'+sw.MARKER+b'x'*4096, sw.END:b'\xff'*4,
                     0x8000:table, sw.Y0:a, sw.Y1:b}
        constants = patch.multiple(sw, BOOT=sw.digest(initial[:15104]),
                                   ORIGINAL=sw.digest(initial[0x8000:0x8c00]),
                                   TABLE=sw.digest(table), YOMI=sw.digest(a+b))
        constants.start()
        cls.addClassCleanup(constants.stop)
        cls.installed, cls.ranges = sw.project(cls.raw, cls.files, 'install')

    def test_protected_pages_and_round_trip(self):
        for a,b in [(0,0x8000),(0x9000,sw.APP),(sw.PROD,sw.Y1),(0xfb0000,sw.SIZE)]:
            self.assertTrue(self.raw[a:b] == self.installed[a:b])
        self.assertEqual(self.ranges[-1], (0x8000,0x9000))
        newer = dict(self.files)
        newer[sw.APP] += b'y'*4096
        target,ranges = sw.project(self.installed,newer,'update')
        self.assertEqual(ranges, [(sw.APP,sw.APP+3*4096)])
        with TemporaryDirectory() as td:
            first,second = Path(td)/'first',Path(td)/'second'
            sw.save(first,self.raw,'watch',self.installed,'install',self.ranges)
            sw.save(second,self.installed,'watch',target,'update',ranges)
            self.assertRaises(ValueError,sw.reversal,second,target,'other')
            damaged = bytearray(target)
            damaged[sw.APP+100] ^= 1
            self.assertRaises(ValueError,sw.reversal,second,damaged,'watch')
            back,_ = sw.reversal(second,target,'watch')
            self.assertTrue(back == self.installed)
            before,_ = sw.reversal(first,back,'watch')
            self.assertTrue(before == self.raw)
            (first/'flash.bin').write_bytes(b'broken')
            self.assertRaises(ValueError,sw.reversal,first,back,'watch')

    def test_incompatible_images(self):
        self.assertRaises(ValueError,sw.project,self.raw,self.files,'update')
        self.assertRaises(ValueError,sw.project,self.installed,self.files,'install')
        self.assertRaises(ValueError,sw.layout,self.raw[:sw.SIZE//2])
        for location in (0,0x8000,sw.APP,sw.Y0,sw.Y1):
            bad = bytearray(self.installed)
            bad[location] ^= 1
            self.assertRaises(ValueError,sw.layout,bad)
        for end in (sw.APP,sw.APP+1,sw.END+4096):
            self.assertRaises(ValueError,sw.spans,'install',end)
        files = dict(self.files)
        files[sw.Y0] += b'overflow'
        self.assertRaises(ValueError,sw.project,self.raw,files,'install')

    def run_flash(self, *, reset=None, close=None, write=None, verify=None, confirm=True):
        # Exercise the real control flow with no dependency on a USB driver.
        tool = MagicMock(__version__='5.2.0')
        session = tool.detect_chip.return_value
        session.__exit__.side_effect = close
        dev = session.__enter__.return_value
        dev.CHIP_NAME = 'ESP32-S3'
        dev.secure_download_mode = False
        dev.get_secure_boot_enabled.return_value = False
        dev.get_flash_encryption_enabled.return_value = False
        dev.read_mac.return_value = bytes(range(6))
        tool.detect_flash_size.return_value = '16MB'
        tool.run_stub.return_value.watchdog_reset.side_effect = reset
        tool.write_flash.side_effect = write
        stdout, stderr = StringIO(), StringIO()
        with TemporaryDirectory() as temp:
            args = SimpleNamespace(port='test', backup=Path(temp)/'backup', action='install')
            with (patch.dict(sys.modules, {'esptool': tool}),
                  patch.object(sw, 'read_device', return_value=self.raw),
                  patch.object(sw, 'save'),
                  patch.object(sw, 'verify', side_effect=[None, None, verify]),
                  patch.object(sys.stdin, 'isatty', return_value=True),
                  patch('builtins.input', return_value='INSTALL-'+sw.digest(self.installed)[:10]
                        if confirm else ''),
                  redirect_stdout(stdout), redirect_stderr(stderr)):
                sw.hardware(args, self.files)
        return stdout.getvalue(), stderr.getvalue()

    def test_verified_reset_and_close_disconnect(self):
        with patch.object(errno, 'EDEVERR', 83, create=True):
            for phase in ('reset', 'close'):
                with self.subTest(phase=phase):
                    out, err = self.run_flash(**{phase: OSError(83, 'Device error')})
                    self.assertIn('Verified all 16 MiB', out)
                    self.assertIn('USB disconnected', err)
                    self.assertIn('confirm startup', err)
        _, err = self.run_flash()
        self.assertEqual(err, '')

    def test_early_disconnect_and_unrelated_errors_still_fail(self):
        for phase in ('write', 'verify'):
            with self.subTest(phase=phase), self.assertRaises(OSError):
                self.run_flash(**{phase: OSError(errno.EIO, 'Device error')})
        with self.assertRaisesRegex(ValueError, 'Flash mismatch'):
            self.run_flash(verify=ValueError('Flash mismatch'))
        with self.assertRaises(OSError):
            self.run_flash(reset=OSError(errno.EACCES, 'Permission denied'))
        with self.assertRaises(OSError):
            self.run_flash(confirm=False, close=OSError(errno.ENODEV, 'No device'))

    def test_read_protocol(self):
        class Stub:
            ESP_CMDS = {'READ_FLASH': 1}

            def check_command(self, name, cmd, args):
                self.offset, self.size, self.packet, window = struct.unpack('<IIII',args)
                self.sent = 0
                if (self.packet,window) != (512,1):
                    raise AssertionError(args)

            def read(self):
                if self.sent == self.size:
                    return md5(raw[self.offset:self.offset+self.size]).digest()
                start = self.offset+self.sent
                self.sent += self.packet
                return raw[start:start+self.packet]

            def write(self, msg):
                if struct.unpack('<I',msg)[0] != self.sent:
                    raise AssertionError(msg)

        raw = self.installed
        self.assertTrue(sw.read_device(Stub()) == raw)
        with patch.object(Stub,'read',return_value=b'bad'):
            self.assertRaises(ValueError,sw.read_device,Stub())


if __name__ == '__main__':
    unittest.main()
