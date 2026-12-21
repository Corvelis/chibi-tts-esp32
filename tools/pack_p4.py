"""Bundle one local, verified CoreP4X build. The ZIP contains only named files."""
import argparse
from pathlib import Path
import json
import zipfile

from p4_standalone import EXPECTED, validate_images, digest
from check_p4_layout import BOARD, ROOT, PARTS, check

HERE = Path(__file__).resolve().parent


def bundle(build, work, source, model_folder):
    app = (build/'chibi_corep4x.bin').read_bytes()
    label = app.split(b'CHIBI 2 CoreP4X %s ', 1)[-1].split(b'\n', 1)[0].split(b' ')[-1]
    check(label == 'あいろぐ'.encode(), 'Expected the CoreP4X ailog release. Prepare ailog and rebuild.')
    voice = 'ailog'
    specs = json.loads((HERE/'models.json').read_text())
    for name in ['model.lzma', 'stage.lzma']:
        payload = (work/name).read_bytes()
        check(payload and payload in app, 'stale firmware: '+name)
    decoder = (work/'decoder.bin').read_bytes()
    check(decoder and decoder in app and digest(decoder)==specs['ailog-distill.bin']['sha256'],
          'expected matching ailog release decoder')
    for name in ('voice.h','decoder.bin','model.lzma','stage.lzma'):
        check((work/name).stat().st_mtime_ns <= (build/'chibi_corep4x.bin').stat().st_mtime_ns,
              'rebuild after model preparation: '+name)
    data = {'app.bin': app, 'bootloader.bin': (build/'bootloader/bootloader.bin').read_bytes(),
            'partitions.bin': (build/'partition_table/partition-table.bin').read_bytes()}
    raw = source.read_bytes()
    pos = 0
    for key, _, limit in PARTS:
        block = raw[pos:pos+limit]
        data[key+'.bin'] = block
        pos += len(block)
    check(pos==len(raw), 'oversized model')
    validate_images(data)
    for blob in data.values():
        check(all(tag not in blob for tag in (b'/' + key for key in (b'Users/', b'home/', b'private/', b'dev/cu.'))),
              'local path embedded in firmware')
    spec = dict(format=1, chip='esp32p4', voice=voice,
                modes=['Full','Fast','Distill'],
                files={name:dict(offset=EXPECTED[name][0], bytes=len(blob), sha256=digest(blob))
                       for name,blob in data.items()})
    data['standalone.json'] = (json.dumps(spec,indent=2)+'\n').encode()
    for name in ['check_p4_layout.py','p4_standalone.py']:
        data[name] = (HERE/name).read_bytes()
    data['README.md'] = (BOARD/'STANDALONE.md').read_bytes()
    for name in ['LICENSE','NOTICE','examples/keshin2d/LICENSE','examples/keshin2d/TouchSansJP-OFL.txt']:
        data[name] = (ROOT/name).read_bytes()
    for dep in ('m5stack__m5gfx','m5stack__m5unified'):
        data['licenses/'+dep+'.txt'] = (BOARD/'managed_components'/dep/'LICENSE').read_bytes()
    if model_folder is None:
        from voice_pack import ensure_voice
        model_folder = ensure_voice(voice, offline=True)
    check(digest(decoder)==digest((model_folder/'ailog-distill.bin').read_bytes()),'wrong decoder')
    check(digest((model_folder/'model.safetensors').read_bytes())==specs['ailog.safetensors']['sha256'],
          'wrong speaker')
    for name in ['README.md','NOTICE','LICENSE','ailog-distill.json','config.json']:
        data['voice/'+name]=(model_folder/name).read_bytes()
    data['SHA256SUMS'] = ''.join(f'{digest(data[k])}  {k}\n' for k in sorted(data)).encode()
    return data


def pack(output, data):
    output.parent.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(output, 'x', compression=zipfile.ZIP_DEFLATED, compresslevel=4) as z:
        for name in sorted(data):
            z.writestr(name,data[name])
    with zipfile.ZipFile(output) as z:
        check(all(z.read(n)==buf for n,buf in data.items()), 'zip verification failed')
    print(output.name, output.stat().st_size, digest(output.read_bytes()))


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--models',type=Path,help='same model folder as prepare.py')
    parser.add_argument('--out',type=Path,required=True,help='new ZIP outside source tree')
    args = parser.parse_args()
    pack(args.out,bundle(BOARD/'build',ROOT/'work',ROOT/'work/yomi.bin',args.models))
