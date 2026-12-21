"""Recover all S3 character embeddings from the original Q4 blocks exactly."""
import numpy as np,re,zlib
from pathlib import Path
def compact(work):
    path=work/'yomi-active.raw'
    old=path.read_bytes()
    layout=work/'s3/yomi_layout.h'
    h=layout.read_text()
    packed=(work/'yomi.bin').read_bytes()
    assert zlib.crc32(packed)==int(re.search(r'checksum=(0x[0-9a-f]+)',h)[1],16)
    a,b,c,k,n=map(int,re.search(r'charTable=\{(\d+),(\d+),(\d+),(\d+),(\d+)\}',h).groups())
    assert a==715504 and c-b==(4*n+15)//16*16 and k==96 and not any(old[b:c])
    az=int(re.search(r'alphabet=(\d+)',h)[1])
    alpha=np.frombuffer(old,'<u4',n,az)
    assert (alpha[2:]>alpha[1:-1]).all()
    blocks=packed[a:a+n*60]
    codes=np.frombuffer(blocks,dtype=[('mul','<i2'),('off','<i2'),('x','u1',16)])
    x=codes['x']
    q=np.column_stack((x&15,x>>4)).astype('i4')
    dense=((q*codes['mul'][:,None]+codes['off'][:,None]+64)>>7).clip(-127,127).astype('i1')
    assert dense.tobytes()==old[a:a+n*k]
    # Keep the following dense matrices aligned to their original cache lines.
    drop=(n*(k-60)+c-b)//128*128
    out=old[:b]+old[c:a]+blocks+bytes(n*(k-60)+c-b-drop)+old[a+n*k:]
    assert len(out)==len(old)-drop
    def offset(m):
        x=int(m[0])
        if x==b:return '0'
        if c<=x<=a:return str(x-(c-b))
        if a+n*k<=x<=len(old):return str(x-drop)
        return str(x)
    head=h.split('constexpr int packedBegin')[0]
    head=re.sub(r'\b\d{6,}\b',offset,head)
    head+=f'constexpr int expandedSize={len(out)};\n'
    layout.write_text(head)
    path.write_bytes(out)
    print('reconstructed all character rows:',n,'saved',drop)

def pack_p4(p):
    # The on-device flash image and CRC are unchanged. Only its PSRAM copy shrinks.
    layout = p/'p4/yomi_layout.h'
    h = layout.read_text()
    raw = (p/'yomi.bin').read_bytes()
    assert zlib.crc32(raw) == int(re.search(r'checksum=(0x[0-9a-f]+)', h)[1], 16)
    a, _, _, k, n = map(int, re.search(r'charTable=\{([\d,]+)\}', h)[1].split(','))
    alphabet = int(re.search(r'alphabet=(\d+)', h)[1])
    import struct
    ids = struct.unpack_from(f'<{n}I', raw, alphabet)
    assert all(x < y for x, y in zip(ids[1:], ids[2:]))
    assert k == 96 and a == int(re.search(r'packedBegin=(\d+)', h)[1])
    start = a + k*n
    assert int(re.search(r'widen=\{(\d+)', h)[1]) == start
    drop = ((k-60)*n)//128*128
    # Only matrix offsets and expandedSize move. All bias tables precede a.
    def move(m):
        return str(int(m[0])-drop) if int(m[0]) >= start else m[0]
    head, tail = h.split('constexpr int packedBegin=')
    head = re.sub(r'\b\d{6,}\b', move, head)
    tail = re.sub(r'expandedSize=(\d+)',lambda m:'expandedSize='+str(int(m[1])-drop), tail)
    layout.write_text(head+'constexpr int packedBegin='+tail)

def layouts(work):
    src=out=work
    def number(code,key):
        return int(re.search(r'\b'+key+r'\s*=\s*(\d+)',code)[1])
    layout=(src/'yomi_layout.h').read_text()
    data=(src/'yomi.bin').read_bytes()
    assert len(data)==number(layout,'packedSize')
    assert zlib.crc32(data)==int(re.search(r'checksum=(0x[0-9a-f]+)',layout)[1],16)
    pos=number(layout,'packedBegin')
    blocks=np.frombuffer(data,dtype=[('mul','<i2'),('bias','<i2'),('q','u1',16)],offset=pos)
    q=blocks['q']
    x=np.concatenate([q&15,q>>4],1).astype('i4')
    x=(x*blocks['mul'][:,None]+blocks['bias'][:,None]+64)>>7
    yomi=data[:pos]+np.clip(x,-127,127).astype('i1').tobytes()
    assert len(yomi)==number(layout,'expandedSize')
    # ReLU projections are streamed by active input. Keep slot matrices dense.
    yomi=bytearray(yomi)
    for layer,count in [('encoder',6),('accent',2)]:
        desc=layout.split('constexpr Layer '+layer+'[]=')[1].split('};')[0]
        offsets=re.findall(r'\{(\d+),\d+,\d+,1024,256\}',desc)
        assert len(offsets)==count
        for offset in offsets:
            a=np.frombuffer(yomi,dtype='i1',offset=int(offset),count=256*1024)
            a[:]=a.reshape(256,1024).T.copy().ravel()
    (out/'yomi-active.raw').write_bytes(yomi)

    for board in ['s3','p4']:
        (work/board).mkdir(exist_ok=True)
        (work/board/'yomi_layout.h').write_text(layout)
    pack_p4(work)
    compact(work)
    (work/'yomi_layout.h').unlink()
