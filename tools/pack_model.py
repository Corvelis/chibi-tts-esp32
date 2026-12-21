"""Losslessly pack the P4 inference matrices in independently decodable blocks."""
import lzma
from pathlib import Path
import re
import struct

def expand(folder):
    layout = (folder/'layout.h').read_text()
    raw = (folder/'model.bin').read_bytes()
    assert len(raw) == int(re.search(r'packedBytes = (\d+)', layout)[1])
    dense = bytearray()
    pos = 0
    for off, size in re.findall(r'\{(\d+),(\d+)\}', layout.split('compressed[][2]')[1]):
        gap = int(off) - len(dense)
        assert gap >= 0 and int(size) % 8 == 0
        dense.extend(raw[pos:pos+gap])
        pos += gap
        for _ in range(int(size)//8):
            bits = int.from_bytes(raw[pos:pos+5], 'little')
            dense.extend((((bits >> j) & 31) - 15) & 255 for j in range(0,40,5))
            pos += 5
    dense.extend(raw[pos:])
    assert len(dense) == int(re.search(r'modelBytes = (\d+)', layout)[1])
    return dense

def compress(work):
    model = expand(work)
    (work/'tts.raw').write_bytes(model)
    packed = bytearray()
    for i in range(0,len(model),262144):
        block = model[i:i+262144]
        data = lzma.compress(block, format=lzma.FORMAT_ALONE, preset=6)
        assert lzma.decompress(data) == block
        packed.extend(struct.pack('<I',len(data)))
        packed.extend(data)
    (work/'model.lzma').write_bytes(packed)
    print('P4 model', len(model), '->', len(packed))
