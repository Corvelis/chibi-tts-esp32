"""M5Stack StopWatch. Check a build, plan offline, install, update or undo a write."""
import argparse
import errno
from hashlib import md5, sha256
import json
import os
from pathlib import Path
import struct
import sys

from cores3 import check, describe, digest, save

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'boards/stopwatch/.pio/build/chibi-stopwatch'
SIZE, SECTOR = 16 << 20, 4096
APP, END = 0x20000, 0x5f0000
Y0, PROD, Y1 = 0x600000, 0x7e0000, 0x7f0000
YOMI_BYTES = 10084528
TABLE = '111cfaff57d4d03643d154be16376f7699378c3671bfd6bc86fc643196f7f9c1'
ORIGINAL = 'd01f6cdfbd4a0286bbc033c8829c6f6715cc1f50c7b3fa79ac1a3bc292452d89'
BOOT = '2a71d69b471e20c2bac7fb469f3c6a807b3ebee780e348e5889db0da849ca363'
YOMI = '1aa8d06e5b9c5f5774661e69356f2cf7563d176beac6db534b17990af33846e3'
MARKER = b'CHIBI 2 StopWatch '


def align(n):
    return (n + SECTOR - 1) // SECTOR * SECTOR


def layout(raw):
    check(len(raw) == SIZE, 'Expected exactly 16 MiB')
    check(digest(raw[:15104]) == BOOT, 'Unrecognized StopWatch bootloader')
    table = digest(raw[0x8000:0x8c00])
    check(table in (ORIGINAL, TABLE), 'Unrecognized StopWatch partition table')
    if table == TABLE:
        check(raw[APP] == 0xe9 and MARKER in raw[APP:END], 'Unknown installed application')
        yomi = raw[Y0:PROD] + raw[Y1:Y1+YOMI_BYTES-(PROD-Y0)]
        check(digest(yomi) == YOMI, 'Unexpected installed reading model')
    return table


def images(build=BUILD, work=ROOT/'work'):
    app = (build/'firmware.bin').read_bytes()
    table = (build/'partitions.bin').read_bytes()
    check(digest((build/'bootloader.bin').read_bytes()) == BOOT and digest(table) == TABLE,
          'Rebuild the StopWatch firmware with the pinned platform')
    check(64 < len(app) <= END-APP and app[0] == 0xe9 and app[12:14] == b'\x09\x00'
          and app[23] == 1 and sha256(app[:-32]).digest() == app[-32:]
          and MARKER in app and '1.1-dev あいろぐ'.encode() in app, 'Invalid StopWatch application')
    specs = json.loads((ROOT/'tools/models.json').read_text())
    for name in ('tts.raw', 'stage.lzma', 'decoder.bin'):
        data = (work/name).read_bytes()
        check(data and data in app, f'Stale or missing embedded {name}')
        if name == 'decoder.bin':
            check(digest(data) == specs['ailog-distill.bin']['sha256'], 'Unexpected decoder')
    yomi = (work/'yomi-active.raw').read_bytes()
    check(len(yomi) == YOMI_BYTES and digest(yomi) == YOMI, 'Invalid reading model')
    print(f'StopWatch: {len(app)} bytes, {END-APP-len(app)} free, SHA-256 {digest(app)}')
    return {APP: app, Y0: yomi[:PROD-Y0], Y1: yomi[PROD-Y0:],
            END: b'\xff'*4, 0x8000: table}


def spans(mode, limit):
    check(mode in ('install', 'update') and type(limit) is int and APP < limit <= END
          and limit % SECTOR == 0, 'Invalid write range')
    if mode == 'update':
        return [(APP, limit)]
    # Skip the complete factory page. Invalidate stale crash data and switch tables last.
    return [(APP, limit), (Y0, PROD), (Y1, Y1+align(YOMI_BYTES-(PROD-Y0))),
            (END, END+SECTOR), (0x8000, 0x9000)]


def project(raw, files, mode):
    expected = 'update' if layout(raw) == TABLE else 'install'
    check(mode == expected, f'This layout requires {expected}')
    ranges = spans(mode, APP+align(len(files[APP])))
    target = bytearray(raw)
    for a, b in ranges:
        data = files[a]
        check(0 < len(data) <= b-a, 'Image exceeds partition')
        target[a:a+len(data)] = data
    check(layout(target) == TABLE and target[PROD:Y1] == raw[PROD:Y1]
          and target[:0x8000] == raw[:0x8000] and target[0x9000:APP] == raw[0x9000:APP],
          'Protected region would change')
    return bytes(target), ranges


def reversal(folder, raw, identity):
    meta = json.loads((folder/'receipt.json').read_text())
    old = (folder/'flash.bin').read_bytes()
    check(meta['version'] == 1 and identity == meta['device'], 'Wrong device or backup version')
    check(digest(old) == meta['before'] and layout(raw) == TABLE, 'Damaged backup or unknown layout')
    mode = 'update' if layout(old) == TABLE else 'install'
    check(meta['mode'] == mode, 'Use an install or update backup')
    ranges = spans(mode, meta['limit'])
    check([digest(raw[a:b]) for a,b in ranges] == meta['written'],
          'Installed data changed. Undo updates newest first.')
    target = bytearray(raw)
    for a, b in ranges:
        target[a:b] = old[a:b]
    layout(target)
    return bytes(target), ranges


def verify(esp, data):
    check(len(data) == SIZE, 'Incomplete image')
    for a in range(0, SIZE, 1 << 20):
        part = data[a:a+(1 << 20)]
        check(esp.flash_md5sum(a, len(part)) == md5(part).hexdigest(), f'Flash mismatch at {a:#x}')


def read_device(esp):
    # Bound USB CDC traffic to one outstanding 512-byte stub packet.
    raw = bytearray()
    for a in range(0, SIZE, 1 << 17):
        size = 1 << 17
        esp.check_command('read flash', esp.ESP_CMDS['READ_FLASH'],
                          struct.pack('<IIII', a, size, 512, 1))
        part = bytearray()
        while len(part) < size:
            packet = esp.read()
            check(len(packet) == 512, 'Incomplete flash packet')
            part.extend(packet)
            esp.write(struct.pack('<I', len(part)))
        check(esp.read() == md5(part).digest(), 'Invalid flash packet digest')
        raw.extend(part)
        if len(raw) % (1 << 20) == 0:
            print(f'Read {len(raw) >> 20}/16 MiB', flush=True)
    return bytes(raw)


def hardware(args, files):
    import esptool
    check(esptool.__version__ == '5.2.0', 'Install esptool==5.2.0')
    check(not args.backup.exists(), 'Choose a new private backup directory')
    verified = False
    try:
        with esptool.detect_chip(args.port, connect_attempts=3) as dev:
            check(dev.CHIP_NAME == 'ESP32-S3' and not dev.secure_download_mode,
                  'Requires a StopWatch with ESP32-S3')
            check(not dev.get_secure_boot_enabled() and not dev.get_flash_encryption_enabled(),
                  'Protected device')
            mac = bytes(dev.read_mac())
            check(len(mac) == 6 and any(mac), 'Unknown device')
            identity = digest(mac)
            esp = esptool.run_stub(dev)
            writing = False
            try:
                esp.change_baud(2000000)
                esptool.attach_flash(esp)
                check(esptool.detect_flash_size(esp) == '16MB', 'Requires 16 MiB flash')
                esp.flash_set_parameters(SIZE)
                raw = read_device(esp)
                if args.action == 'restore':
                    target, ranges = reversal(args.original, raw, identity)
                else:
                    target, ranges = project(raw, files, args.action)
                changes = describe(raw, target, ranges)
                if not changes:
                    print('Already identical.')
                    return
                save(args.backup, raw, identity, target, args.action, ranges)
                verify(esp, raw)
                print(f'Confirm StopWatch on {args.port}, fingerprint {identity[:12]}.')
                print('Writing these ranges replaces existing applications and data.')
                token = args.action.upper()+'-'+digest(target)[:10]
                check(sys.stdin.isatty() and input('Type '+token+' to write: ').strip() == token, 'Cancelled')
                verify(esp, raw)
                writing = True
                for start, end in changes:
                    for a in range(start, end, 1 << 20):
                        b = min(end, a+(1 << 20))
                        if target[a:b] != raw[a:b]:
                            esptool.write_flash(esp, [(a, target[a:b])], compress=True, no_progress=True)
                verify(esp, target)
                writing = False
                print('Verified all 16 MiB:', digest(target), flush=True)
                verified = True
            finally:
                if not writing:
                    esp.watchdog_reset()
                else:
                    print('Write incomplete. Keep the backup and do not erase the device.', file=sys.stderr)
    except OSError as exc:
        # The USB device can disappear during watchdog_reset or port close.
        # EDEVERR is macOS errno 83. Numeric values differ across platforms.
        disconnected = {errno.ENODEV, errno.ENXIO, errno.EIO, getattr(errno, 'EDEVERR', -1)}
        if not verified or exc.errno not in disconnected:
            raise
        print(f'Warning: Flash verified. USB disconnected during reset or close ({exc}). '
              'Check the screen or reconnect USB to confirm startup before retrying.',
              file=sys.stderr)


def main():
    os.umask(0o077)
    p = argparse.ArgumentParser(description=__doc__)
    commands = p.add_subparsers(dest='action', required=True)
    commands.add_parser('check')
    commands.add_parser('plan').add_argument('dump',type=Path)
    for name in ('install','update','restore'):
        sub = commands.add_parser(name)
        sub.add_argument('--port',required=True)
        sub.add_argument('--backup',required=True,type=Path)
        if name=='restore':
            sub.add_argument('--original',required=True,type=Path)
    args = p.parse_args()
    files = None if args.action=='restore' else images()
    if args.action=='plan':
        raw = args.dump.read_bytes()
        mode = 'update' if layout(raw)==TABLE else 'install'
        print('Offline only:', mode)
        describe(raw,*project(raw,files,mode))
    elif args.action!='check':
        hardware(args,files)


if __name__=='__main__':
    try:
        main()
    except (ValueError, OSError, KeyError, TypeError) as exc:
        sys.exit(str(exc))
