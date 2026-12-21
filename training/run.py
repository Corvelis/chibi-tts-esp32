"""Create Full targets, train an int8 student and learn a separate pitch head."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
WORK = ROOT/'work'
NAMES = ['train.txt', 'valid.txt', 'greeting.train', 'greeting.val']


def run(*cmd, **kwargs):
    subprocess.run(cmd, check=True, **kwargs)


def read_inputs(folder):
    seen = set()
    groups = {}
    for name in NAMES:
        lines = (folder/name).read_text().splitlines()
        if not lines:
            raise ValueError(f'No inputs in {name}')
        for line in lines:
            seq = bytes.fromhex(line)
            if line != seq.hex() or not 3 <= len(seq) <= 96 or seq[0]//4 != 1 or seq[-1]//4 != 2:
                raise ValueError(f'Invalid sequence in {name}')
            if not all(3 <= x//4 < 53 for x in seq[1:-1]) or not any(x//4 >= 8 for x in seq):
                raise ValueError(f'Invalid phone ID in {name}')
            if line in seen:
                raise ValueError(f'Duplicate sequence in {name}')
            seen.add(line)
        groups[name] = lines
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--smoke', action='store_true')
    parser.add_argument('--inputs', type=Path, default=HERE/'inputs')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--refine', action='store_true', help='Optional mio waveform training')
    args = parser.parse_args()
    if sys.byteorder != 'little' or not __debug__:
        parser.error('Use a little-endian host and enable Python assertions')
    groups = read_inputs(args.inputs)
    out = args.out.resolve()
    if WORK.resolve() not in out.parents or out.exists():
        parser.error('Choose a new subdirectory under work/')
    if args.refine:
        if 'CHIBI_PHASE 0' not in (WORK/'voice.h').read_text():
            parser.error('Waveform example requires mio')
        for key in ['CAMP_ONNX','TTS_CONFIG_DIR']:
            os.environ[key] = str(Path(os.environ[key]).resolve(strict=True))
    if shutil.disk_usage(WORK).free < (11 << 30):
        parser.error('Reserve 11 GiB free before training')
    out.mkdir(parents=True)
    os.chdir(out)
    model = WORK/'model.bin'
    info = {'smoke': args.smoke, 'refine': args.refine,
            'teacher': hashlib.sha256(model.read_bytes()).hexdigest(),
            'inputs': {k: hashlib.sha256(('\n'.join(v)+'\n').encode()).hexdigest()
                       for k,v in groups.items()}}
    Path('run.json').write_text(json.dumps(info, indent=2)+'\n')
    for key, lines in groups.items():
        if args.smoke:
            lines = lines[:12 if key.endswith('train') or key=='train.txt' else 3]
        Path(key).write_text(''.join(s+'\n' for s in lines))
        if key == 'train.txt':
            for idx, start in enumerate(range(0,len(lines),500)):
                name = 'shard' + chr(97+idx//26) + chr(97+idx%26)
                Path(name).write_text(''.join(s+'\n' for s in lines[start:start+500]))
    for tool in ['extract','pitch']:
        run(os.getenv('CXX','c++'), '-std=c++17','-O3','-DCHIBI_DISTILL=1',
            '-I'+str(ROOT/'core'), '-I'+str(WORK), HERE/(tool+'.cpp'),
            ROOT/'core/synth.cpp','-lz','-o',out/tool)
    names = ['valid.txt',*sorted(p.name for p in Path('.').glob('shard??')),
             'greeting.train','greeting.val']
    targets = {k: 'val.bin' if k=='valid.txt' else k+'.bin' for k in names}
    for key, dest in targets.items():
        with open(key) as stream:
            run(out/'extract', model, dest, stdin=stream)
        if not Path(dest).stat().st_size:
            raise ValueError(f'All rows skipped in {key}')
    flags = ['--smoke'] if args.smoke else []
    run(sys.executable,HERE/'train.py',*flags)
    Path('work').mkdir()
    Path('work/decoder.bin').write_bytes(Path('base.bin').read_bytes() + bytes(46592))
    for key, dest in targets.items():
        run(out/'pitch', model, dest, key+'.dat')
    run(sys.executable,HERE/'train_pitch.py',*flags)
    base = Path('base.bin')
    if args.refine:
        run(sys.executable,HERE/'refine.py',*flags)
        base = Path('wave2.bin' if args.smoke else 'wave150.bin')
    data = base.read_bytes() + Path('pitch.bin').read_bytes()
    if len(data) != 375104:
        raise ValueError('Invalid student size')
    result = 'smoke-only.bin' if args.smoke else 'student.bin'
    Path(result).write_bytes(data)
    print(result,hashlib.sha256(data).hexdigest())


if __name__ == '__main__':
    main()
