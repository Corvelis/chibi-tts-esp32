"""Exercise the flash planner without USB, board identifiers or firmware dumps."""
from hashlib import md5
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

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
