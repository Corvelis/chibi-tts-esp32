"""Test only in memory. No serial I/O. Pass a local, unpacked bundle and a saved dump."""
import argparse
import contextlib
import io
from pathlib import Path
import tempfile
from types import SimpleNamespace
from unittest.mock import patch

import p4_standalone as fw


class MockDevice:
    def __init__(self, raw):
        self.raw = bytearray(raw)
        self.writes = 0
        self.resets = 0

    def verify_flash(self, esp, ranges):
        assert self is esp
        for pos, data in ranges:
            assert self.raw[pos:pos+len(data)] == data

    def write_flash(self, esp, ranges, **kwargs):
        assert self is esp
        for pos, data in ranges:
            assert pos % fw.SECTOR == len(data) % fw.SECTOR == 0
            self.raw[pos:pos+len(data)] = data
            self.writes += 1

    def hard_reset(self):
        self.resets += 1


def rejected(fn, *args):
    try:
        fn(*args)
    except SystemExit:
        return
    raise AssertionError('invalid input accepted')


def exercise(bundle, raw):
    files = fw.load(bundle)
    before = bytes(raw)
    target = fw.project(raw, files)
    for lo, hi in [(0,0x2000),(0x11000,0x20000),(0x820000,0x830000),(0xa30000,0xe30000)]:
        assert before[lo:hi] == target[lo:hi]
    assert fw.project(target, files) == target
    assert not fw.plan(target,target,files)
    bad = bytearray(raw)
    bad[fw.TABLE] ^= 1
    rejected(fw.project,bytes(bad),files)
    broken = dict(files)
    broken['chibi_yomi_0.bin'] = files['chibi_yomi_1.bin'][:0x200000]
    rejected(fw.validate_images,broken)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        d = MockDevice(before)
        identity = 'test-device'
        args = SimpleNamespace(action='install', backup=root/'cancelled')
        with patch('sys.stdin.isatty',return_value=True), patch('builtins.input',return_value='NO'):
            rejected(fw.transact,d,d,identity,before,files,args)
        assert not d.writes and before == d.raw
        args.backup = root/'first'
        with patch('sys.stdin.isatty',return_value=True), patch('builtins.input',return_value='INSTALL-'+fw.digest(target)[:10]):
            fw.transact(d,d,identity,before,files,args)
        assert d.raw==target and d.resets==1
        rejected(fw.reversal,args.backup,target,'different',files)
        restore = SimpleNamespace(action='restore',original=args.backup,backup=root/'second')
        with patch('sys.stdin.isatty',return_value=True), patch('builtins.input',return_value='RESTORE-'+fw.digest(before)[:10]):
            fw.transact(d,d,identity,target,files,restore)
        assert d.raw==before and d.resets==2
        (args.backup/'flash.bin').write_bytes(b'incomplete')
        rejected(fw.reversal,args.backup,target,identity,files)


if __name__=='__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('bundle',type=Path)
    p.add_argument('dump',type=Path)
    a = p.parse_args()
    if not __debug__:
        p.error('enable Python assertions')
    with contextlib.redirect_stdout(io.StringIO()):
        exercise(a.bundle,a.dump.read_bytes())
    print('PASS offline install, no-op, restore, preserved ranges and rejection tests')
