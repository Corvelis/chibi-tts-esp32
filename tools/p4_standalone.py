"""CoreP4X standalone installer. 'check' and 'plan' never open a serial port."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import sys

from check_p4_layout import inspect, PARTS, check

BASE = Path(__file__).resolve().parent
SIZE = 1 << 24
SECTOR = 4096
TABLE = 0x10000
APP = 0x20000
BOOT = 0x2000
# Only the tested legacy partition map and this exact standalone map.
LEGACY = '4294c3a9a4ee2882eeb99ef3a01bed674130eb8fdacac390ef4c5e4576a3afe7'
CURRENT = '0c0e43f23253a3a26cfcbce549d33fe27a79e2cdf62212176cae885b10ae664e'
EXPECTED = {
    'bootloader.bin': (BOOT, TABLE-BOOT),
    'partitions.bin': (TABLE, SECTOR),
    'app.bin': (APP, 0x500000),
    **{key+'.bin': (at, limit) for key, at, limit in PARTS},
}


def digest(data):
    return sha256(data).hexdigest()


def sector_size(n):
    return (n + SECTOR-1) // SECTOR * SECTOR


def validate_images(files):
    check(set(files) == set(EXPECTED), 'missing or extra firmware files')
    for key, (at, limit) in EXPECTED.items():
        check(at % SECTOR == 0 and 0 < sector_size(len(files[key])) <= limit, key)
    for key in ('bootloader.bin', 'app.bin'):
        image = files[key]
        check(image[:1] == b'\xe9' and image[12:14] == b'\x12\x00', 'not an ESP32-P4 image')
        check(image[23] == 1 and sha256(image[:-32]).digest() == image[-32:], key+' checksum')
    check(b'CHIBI 2 CoreP4X' in files['app.bin'], 'not a chibi CoreP4X build')
    check(digest(files['partitions.bin']) == CURRENT, 'standalone partition revision')
    for key, _, limit in PARTS[:-1]:
        check(len(files[key+'.bin']) == limit, 'incorrect yomi split')
    inspect(files['partitions.bin'], b''.join(files[key+'.bin'] for key,_,_ in PARTS))


def load(folder):
    spec = json.loads((folder/'standalone.json').read_text())
    check(spec['format'] == 1 and spec['chip'] == 'esp32p4', 'package format')
    files = {}
    for key, (at, limit) in EXPECTED.items():
        path = folder/key
        check(path.stat().st_size <= limit, key+' exceeds partition')
        data = path.read_bytes()
        check(spec['files'][key] == dict(offset=at, bytes=len(data), sha256=digest(data)),
              'mismatched file: '+key)
        files[key] = data
    validate_images(files)
    print('CoreP4X Standalone:', spec['voice'], spec['modes'])
    return files


def check_source(raw):
    check(len(raw) == SIZE, 'expected exactly 16 MiB')
    table_hash = digest(raw[TABLE:TABLE+0xc00])
    check(table_hash in (LEGACY, CURRENT), 'unknown partition layout; no migration')
    for at in (BOOT, APP):
        check(raw[at] == 0xe9 and raw[at+12:at+14] == b'\x12\0', 'unexpected boot or app')
    print('Existing map:', 'dual OTA' if table_hash == LEGACY else 'standalone')


def project(raw, files):
    """Preserve every byte outside the six files, even within the last erase sector."""
    check_source(raw)
    target = bytearray(raw)
    for key, (at, _) in EXPECTED.items():
        data = files[key]
        target[at:at+len(data)] = data
    return bytes(target)


def regions(files):
    # Write the boot selection metadata last. This is not an atomic OTA procedure.
    for key in [k+'.bin' for k,_,_ in PARTS] + ['app.bin','bootloader.bin','partitions.bin']:
        at, _ = EXPECTED[key]
        yield key, at, at+sector_size(len(files[key]))


def plan(before, after, files):
    changed = []
    for key, at, end in regions(files):
        different = before[at:end] != after[at:end]
        print(f'{key:20} 0x{at:06x}..0x{end-1:06x}', 'REPLACE' if different else 'unchanged')
        if different:
            changed.append((at, after[at:end]))
    return changed


def save(path, data):
    with path.open('xb') as fp:
        fp.write(data)
        fp.flush()
        os.fsync(fp.fileno())
    check(path.read_bytes() == data, 'could not verify saved file')


def snapshot(folder, raw, identity, target):
    folder.mkdir(mode=0o700, parents=True, exist_ok=False)
    save(folder/'flash.bin', raw)
    receipt = dict(device=identity, before=digest(raw), after=digest(target))
    save(folder/'receipt.json', json.dumps(receipt, indent=2).encode())
    print('Verified private backup:', folder, receipt['before'])


def reversal(folder, current, identity, files):
    receipt = json.loads((folder/'receipt.json').read_text())
    check(identity == receipt['device'], 'wrong device')
    old = (folder/'flash.bin').read_bytes()
    check(digest(old) == receipt['before'], 'backup damaged')
    check(digest(project(old, files)) == receipt['after'], 'use the original install package')
    # No blanket 16 MiB write. Preserve subsequent changes to NVS or user files.
    target = bytearray(current)
    for _, at, end in regions(files):
        target[at:end] = old[at:end]
    return bytes(target)


def transact(esptool, esp, device, raw, files, args):
    if args.action == 'install':
        target = project(raw, files)
    else:
        target = reversal(args.original, raw, device, files)
    changes = plan(raw, target, files)
    if not changes:
        print('No changes.')
        return
    snapshot(args.backup, raw, device, target)
    esptool.verify_flash(esp, [(0, raw)])
    print('This replaces firmware and affected OTA, apps and queue data. Keep USB power on.')
    token = args.action.upper()+'-'+digest(target)[:10]
    check(sys.stdin.isatty() and input('Type '+token+' to proceed: ').strip() == token, 'cancelled')
    esptool.verify_flash(esp, [(0, raw)])
    for at, data in changes:
        esptool.write_flash(esp, [(at, data)], compress=True, no_progress=True)
        esptool.verify_flash(esp, [(at, data)])
    esptool.verify_flash(esp, [(0, target)])
    print('All 16 MiB verified. No other sectors changed.')
    esp.hard_reset()


def hardware(args, files):
    import esptool
    check(esptool.__version__ in ('5.2.0','5.7.0'), 'use esptool 5.2.0 or 5.7.0')
    check(not args.backup.exists(), 'provide a NEW private backup folder')
    with esptool.detect_chip(args.port, connect_attempts=3) as chip:
        check(chip.CHIP_NAME == 'ESP32-P4' and not chip.secure_download_mode, 'unsupported device')
        check(300 <= chip.get_chip_revision() <= 399, 'requires P4 rev. 3.x')
        check(not chip.get_secure_boot_enabled() and not chip.get_flash_encryption_enabled(),
              'protected device')
        address = bytes(chip.read_mac())
        check(len(address) == 6 and any(address), 'no device identity')
        esp = esptool.run_stub(chip)
        esptool.attach_flash(esp)
        check(esptool.detect_flash_size(esp) == '16MB', 'requires 16 MiB flash')
        esp.flash_set_parameters(SIZE)
        raw = esptool.read_flash(esp, 0, SIZE, no_progress=True)
        check(len(raw) == SIZE, 'incomplete backup')
        transact(esptool, esp, digest(address), raw, files, args)


def main():
    os.umask(0o077)
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(dest='action',required=True)
    subs.add_parser('check')
    subs.add_parser('plan').add_argument('dump', type=Path)
    for mode in ('install','restore'):
        p = subs.add_parser(mode)
        p.add_argument('--port', required=True)
        p.add_argument('--backup', required=True, type=Path)
        if mode=='restore':
            p.add_argument('--original', required=True, type=Path)
    args = parser.parse_args()
    files = load(BASE)
    if args.action=='plan':
        raw = args.dump.read_bytes()
        plan(raw, project(raw, files), files)
        print('Offline simulation only. No serial connection.')
    elif args.action!='check':
        hardware(args, files)


if __name__=='__main__':
    main()
