"""Offline inspection only. Never connects to devices or modifies images."""
import argparse
import hashlib
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
BOARD = ROOT/'boards/corep4x'
MODEL_SHA = '4a59dfa926d68f93e37e16774fcfe73ba6d28f86ff7af3b426eaf2d0c39645ed'
PARTS = [('chibi_yomi_0', 0x830000, 0x200000),
         ('chibi_yomi_1', 0x520000, 0x300000),
         ('chibi_yomi_2', 0xe30000, 0x1d0000)]
PROTECTED = {'prod_data': (0x820000, 0x1000), 'prod_bak': (0x821000, 0x1000),
             'files': (0xa30000, 0x400000)}


def check(condition, detail):
    if not condition:
        raise SystemExit('STOP: ' + detail)


def inspect(table, model):
    check(hashlib.sha256(model).hexdigest() == MODEL_SHA, 'unexpected yomi.bin')
    check(0xc00 <= len(table) <= 0x1000, 'invalid partition table size')
    entries = {}
    for off in range(0, 0xc00, 32):
        magic, kind, sub, pos, n, name, flags = struct.unpack_from('<HBBII16sI', table, off)
        if magic == 0xebeb:
            check(table[off+16:off+32] == hashlib.md5(table[:off]).digest(), 'table checksum')
            break
        label = name.rstrip(b'\0').decode('ascii')
        check(magic == 0x50aa and label not in entries and flags == 0, 'unknown entry')
        check(pos >= 0x11000 and n > 0 and pos+n <= 0x1000000, 'out of range')
        check(all(pos+n <= start or pos >= start+length for _,_,start,length in entries.values()),
              'overlapping partitions')
        entries[label] = (kind, sub, pos, n)
    else:
        raise SystemExit('STOP: no checksum')
    for name, region in PROTECTED.items():
        check(name in entries and entries[name][2:] == region, 'protected range ' + name)
    check(entries.get('factory') == (0, 0, 0x20000, 0x500000), 'factory app')
    offset = 0
    for label, pos, limit in PARTS:
        check(entries.get(label) == (1, 0x42, pos, limit), 'misplaced ' + label)
        n = min(len(model)-offset, limit)
        check(n > 0 and (n+4095)//4096*4096 <= limit, 'length ' + label)
        print(f'{label} model[{offset}:{offset+n}] at 0x{pos:06x}, {n} bytes')
        offset += n
    check(offset == len(model), 'truncated model')
    print('Build layout matches the standalone design. Device compatibility is unknown.')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--table', type=Path, default=BOARD/'build/partition_table/partition-table.bin')
    p.add_argument('--model', type=Path, default=ROOT/'work/yomi.bin')
    p.add_argument('--backup', type=Path, help='Optional local 16 MiB dump. Do not share it.')
    args = p.parse_args()
    table, model = args.table.read_bytes(), args.model.read_bytes()
    inspect(table, model)
    if args.backup:
        check(args.backup.stat().st_size == 0x1000000, 'expected exactly 16 MiB')
        raw = args.backup.read_bytes()
        same = raw[0x10000:0x10000+len(table)] == table
        print('Identical partition table:', same)
        offset = 0
        match = True
        for label, pos, limit in PARTS:
            block = model[offset:offset+limit]
            actual = raw[pos:pos+len(block)]
            matched = actual == block
            print(label, 'matches model' if matched else 'different content')
            match &= matched
            offset += len(block)
        check(same and match, 'not a matching installation; do not overwrite')
        print('Only table and model content checked. No flash authorization.')


if __name__ == '__main__':
    main()
