"""CoreS3 StackChan: inspect, migrate, update or restore a verified 16 MiB flash."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT/'boards/cores3/.pio/build/chibi-cores3'
SIZE, SECTOR = 0x1000000, 4096
APP, END = 0x10000, 0xff0000
TABLE = 'db64440bd370f5455d4f8f5c2723f69e487b974f2ebfdac03386b653f4618e36'
DUAL = '48da0866f56d9d8eb1fe786412984d8f1a4a01b3f13f965621fcb916761e1a4b'
ARDUINO = 'bd0f7954aca2ef7d925ee21aaa1f3dc8822d1d6ce5cbbd26a135e5886bfff6ce'
NAMES = {TABLE:'chibi', DUAL:'dual OTA + assets', ARDUINO:'Arduino default_16MB'}
OTA = 'f94c5d786a7a8fab06ac5d10e33bf37711a6697636dc037559ea19cc410a17f0'
BOOT = '2a71d69b471e20c2bac7fb469f3c6a807b3ebee780e348e5889db0da849ca363'


def check(ok, message):
    if not ok:
        raise ValueError(message)


def digest(data):
    return sha256(data).hexdigest()


def layout(raw):
    check(len(raw) == SIZE, 'Expected exactly 16 MiB')
    table = digest(raw[0x8000:0x8c00])
    check(table in NAMES, 'Unrecognized partition table, refusing to install')
    check(raw[:1] == b'\xe9' and raw[12:14] == b'\x09\0', 'Unexpected bootloader')
    if table == DUAL:
        check(raw[0xe10000:] == b'\xff' * (SIZE-0xe10000), 'Data beyond the known partitions')
    return table


def images(build=BUILD, work=ROOT/'work'):
    app = (build/'firmware.bin').read_bytes()
    boot = (build/'bootloader.bin').read_bytes()
    table = (build/'partitions.bin').read_bytes()
    ota = (build/'boot_app0.bin').read_bytes()
    check(digest(boot) == BOOT and digest(table) == TABLE and digest(ota) == OTA,
          'Unexpected bootloader, table or OTA selector. Rebuild with the pinned platform.')
    check(64 < len(app) <= END-APP and app[0] == 233 and app[12:14] == b'\x09\0'
          and app[23] == 1 and sha256(app[:-32]).digest() == app[-32:], 'Invalid S3 application')
    voice = (work/'voice.h').read_text().split('#define CHIBI_VOICE "')[1].split('"')[0]
    check(voice == 'あいろぐ' and ('1.0-dev '+voice).encode() in app
          and b'CHIBI 2 CoreS3 ' in app, 'Expected the CoreS3 ailog release. Prepare ailog and rebuild.')
    for name in ('tts.raw','stage.lzma','yomi-active.raw','decoder.bin'):
        data = (work/name).read_bytes()
        check(data and data in app, f'Stale or incomplete application: {name}')
    specs = json.loads((ROOT/'tools/models.json').read_text())
    key = 'ailog-distill.bin'
    check(digest(data) == specs[key]['sha256'], 'Unknown or mismatched decoder')
    print(f'CoreS3 {voice}: {len(app)} bytes, {END-APP-len(app)} free, SHA-256 {digest(app)}')
    return {APP:app, 0xe000:ota, 0x8000:table, 0:boot}


def spans(mode, limit):
    check(mode in ('install','update') and APP < limit <= END and not limit % SECTOR,
          'Invalid install ranges')
    # Write the application first, then boot metadata. NVS is never in scope.
    return [(APP,limit)] + ([(0xe000,APP),(0x8000,0x9000),(0,0x4000)] if mode=='install' else [])


def project(raw, files, mode):
    kind = layout(raw)
    check(mode == ('update' if kind == TABLE else 'install'), 'Choose the correct install/update action')
    if mode == 'update':
        check(raw[:len(files[0])] == files[0], 'Unexpected bootloader on existing partition layout')
    limit = APP + ((len(files[APP])+SECTOR-1)//SECTOR)*SECTOR
    ranges = spans(mode,limit)
    target = bytearray(raw)
    for start, end in ranges:
        data = files[start]
        check(0 < len(data) <= end-start, 'Outside reserved area')
        target[start:start+len(data)] = data
    check(layout(target) == TABLE and target[0x9000:0xe000] == raw[0x9000:0xe000],
          'Target validation failed')
    return bytes(target), ranges


def save(folder, raw, identity, target, mode, ranges):
    folder.mkdir(mode=0o700, parents=True, exist_ok=False)
    meta = dict(version=1, device=identity, before=digest(raw), after=digest(target),
                mode=mode, limit=ranges[0][1],
                written=[digest(target[a:b]) for a,b in ranges])
    for name, data in [('flash.bin',raw),('receipt.json',json.dumps(meta,indent=2).encode())]:
        path = folder/name
        with path.open('xb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        check(path.read_bytes() == data, 'Backup verification failed')
    print('Verified backup:',folder,meta['before'])


def reversal(folder, raw, identity):
    meta = json.loads((folder/'receipt.json').read_text())
    old = (folder/'flash.bin').read_bytes()
    check(meta['version'] == 1 and identity == meta['device'], 'Wrong device')
    check(len(raw) == SIZE and digest(old) == meta['before'], 'Backup damaged')
    mode = meta['mode']
    check(mode == ('update' if layout(old)==TABLE else 'install'), 'Incorrect backup type')
    ranges = spans(mode,meta['limit'])
    check([digest(raw[a:b]) for a,b in ranges] == meta['written'],
          'Installed data changed. Restore updates in reverse order.')
    target = bytearray(raw)
    for a,b in ranges:
        target[a:b] = old[a:b]
    layout(target)
    return bytes(target),ranges


def describe(raw, target, ranges):
    changes = []
    for a,b in ranges:
        changed = sum(raw[i:i+SECTOR] != target[i:i+SECTOR] for i in range(a,b,SECTOR))
        print(f'0x{a:06x}..0x{b-1:06x}  {changed} changed sectors')
        if changed:
            changes.append((a,b))
    return changes


def hardware(args, files):
    import esptool
    check(esptool.__version__ == '5.7.0', 'Install esptool==5.7.0')
    check(not args.backup.exists(), 'Choose a new private backup directory')
    with esptool.detect_chip(args.port, connect_attempts=3) as chip:
        check(chip.CHIP_NAME == 'ESP32-S3' and not chip.secure_download_mode,
              'Requires an ESP32-S3 StackChan')
        check(not chip.get_secure_boot_enabled() and not chip.get_flash_encryption_enabled(),
              'Protected device')
        mac = bytes(chip.read_mac())
        check(len(mac)==6 and any(mac),'Device identity unavailable')
        identity = digest(mac)
        esp = esptool.run_stub(chip)
        esptool.attach_flash(esp)
        check(esptool.detect_flash_size(esp)=='16MB','Requires 16 MiB flash')
        esp.flash_set_parameters(SIZE)
        writing = False
        try:
            raw = esptool.read_flash(esp,0,SIZE,no_progress=True)
            check(len(raw)==SIZE, 'Incomplete flash read')
            print('Device fingerprint:',identity[:12], 'Current SHA-256:',digest(raw))
            if args.action == 'restore':
                target,ranges = reversal(args.original,raw,identity)
            else:
                print('Layout:',NAMES[layout(raw)])
                target,ranges = project(raw,files,args.action)
            changes = describe(raw,target,ranges)
            if not changes:
                print('Already identical.')
                return
            save(args.backup,raw,identity,target,args.action,ranges)
            esptool.verify_flash(esp,[(0,raw)])
            print('Confirm the physical StackChan and port. Existing apps and assets may be lost.')
            token = args.action.upper()+'-'+digest(target)[:10]
            check(sys.stdin.isatty() and input('Type '+token+' to write: ').strip()==token,'Cancelled')
            esptool.verify_flash(esp,[(0,raw)])
            writing = True
            for a,b in changes:
                esptool.write_flash(esp, [(a,target[a:b])], diff_with=[raw[a:b]],
                                    compress=True, no_progress=True)
                esptool.verify_flash(esp, [(a,target[a:b])])
            esptool.verify_flash(esp,[(0,target)])
            print('Verified all 16 MiB:',digest(target))
            writing = False
        finally:
            if not writing:
                esp.watchdog_reset()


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
        print('Offline only:',NAMES[layout(raw)],mode)
        describe(raw,*project(raw,files,mode))
    elif args.action!='check':
        hardware(args,files)


if __name__=='__main__':
    main()
