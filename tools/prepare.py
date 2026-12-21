"""Prepare both layouts from pinned upstream inputs and one optional local voice pack."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import tempfile
import subprocess
import sys

from voice_pack import ensure_voice, download
from layouts import layouts
from pack_model import compress
from phase import phase
from quantize import pack

ROOT = Path(__file__).resolve().parents[1]
FILES = json.loads((ROOT/'tools/models.json').read_text())


def checked(path, key):
    if hashlib.sha256(path.read_bytes()).hexdigest() != FILES[key]['sha256']:
        raise ValueError(f'Wrong revision or voice: {path}')
    return path


def fetch(cache, key, offline):
    path = cache/key
    if not path.exists():
        if offline:
            raise FileNotFoundError(path)
        cache.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=cache) as tmp:
            staged = Path(tmp) / key
            download(FILES[key]['url'], staged)
            checked(staged, key).replace(path)
    return checked(path, key)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--voice', choices=['mio', 'ailog'], help='Default: ailog with decoder. Use mio for the official Full / Fast model.')
    parser.add_argument('--models', type=Path, help='Local ailog model directory')
    parser.add_argument('--cache', type=Path, default=ROOT/'.cache')
    parser.add_argument('--offline', action='store_true')
    parser.add_argument('--student', type=Path, help='Explicitly use a locally trained decoder')
    parser.add_argument('--base-only', action='store_true', help='Prepare the official mio without a decoder')
    args = parser.parse_args()
    args.voice = args.voice or ('mio' if args.base_only else 'ailog')
    if args.base_only and (args.voice != 'mio' or args.models or args.student):
        parser.error('--base-only is for the official mio only')
    cache = args.cache.resolve()
    models = args.models.resolve() if args.models else None
    custom = args.voice == 'ailog'
    if not custom and models:
        parser.error('--models requires ailog. Official mio uses --cache.')
    if custom and not models:
        models = ensure_voice(args.voice, args.offline)
    raw = (checked(models/'model.safetensors', 'ailog.safetensors') if custom
           else fetch(cache, 'model.safetensors', args.offline))
    decoder = b''
    if args.student:
        decoder = args.student.read_bytes()
    elif models:
        key = 'ailog-distill.bin'
        decoder = checked(models/key, key).read_bytes()
    if (models or args.student) and len(decoder) != 375104:
        parser.error('Expected a 328512 byte decoder plus a 46592 byte pitch head')
    os.chdir(ROOT)
    work = ROOT/'work'
    work.mkdir(exist_ok=True)
    (work/'voice.h').unlink(missing_ok=True)
    for name in ['words.tsv', 'yomi.gguf']:
        shutil.copyfile(fetch(cache, name, args.offline), work/name)
    pack(raw.read_bytes(), work)
    compress(work)
    for name in ['pack_stage', 'pack_yomi']:
        subprocess.run([sys.executable, f'tools/{name}.py'], check=True)
    layouts(work)
    (work/'decoder.bin').write_bytes(decoder)
    (work/'phase.inc').write_text(phase(.85) if custom else '')
    label = 'あいろぐ' if custom else 'mio'
    (work/'voice.h').write_text(
        f'#pragma once\n#define CHIBI_VOICE "{label}"\n#define CHIBI_PHASE {int(custom)}\n'
        f'#ifndef CHIBI_DISTILL\n#define CHIBI_DISTILL {int(bool(decoder))}\n#endif\n')
    print(label, 'Full / Fast' + (' / Distill' if decoder else ''))


if __name__ == '__main__':
    try:
        main()
    except (OSError, RuntimeError, ValueError) as exc:
        sys.exit(str(exc))
