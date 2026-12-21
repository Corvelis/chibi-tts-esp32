"""Generate fresh phone splits from UTF-8 text using the board's reading frontend."""
import argparse
import os
from pathlib import Path
import random
import subprocess
from run import HERE, ROOT, WORK, read_inputs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('sentences', type=Path, help='one short Japanese sentence per line')
    parser.add_argument('--greetings', type=Path, default=HERE/'greetings.txt')
    parser.add_argument('--exclude', type=Path, help='evaluation sentences')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--seed', type=int, default=5401)
    args = parser.parse_args()
    out = args.out.resolve()
    if WORK.resolve() not in out.parents or out.exists():
        parser.error('Choose a new subdirectory under work/')
    tool = WORK/'phones'
    subprocess.run([os.getenv('CXX','c++'),'-O3','-std=c++17','-DCHIBI_YOMI',
                    '-Icore','-Iwork/p4','-Iwork','training/phones.cpp','core/tts.cpp',
                    'core/synth.cpp','-lz','-o',tool],cwd=ROOT,check=True)
    rng = random.Random(args.seed)
    seen = set()

    def encode(path):
        lines = [t.strip() for t in path.read_text(encoding='utf-8-sig').splitlines() if t.strip()]
        if not lines or any('\0' in t for t in lines):
            raise ValueError(f'Empty input or NUL in {path}')
        res = subprocess.run([tool],cwd=ROOT,input='\n'.join(lines)+'\n',capture_output=True,
                             encoding='utf-8',check=True)
        rows = [s for s in res.stdout.splitlines() if not s.startswith("model=")]
        if len(rows)!=len(lines):
            raise ValueError('Unexpected frontend result')
        unique = list(dict.fromkeys(s for s in rows if s and s not in seen))
        seen.update(unique)
        print(path.name, 'kept',len(unique),'of',len(lines),'unreadable',rows.count(''))
        if path == args.exclude and '' in rows:
            raise ValueError('Cannot exclude unreadable evaluation text')
        rng.shuffle(unique)
        return unique

    if args.exclude:
        encode(args.exclude)
    greet = encode(args.greetings)
    general = encode(args.sentences)
    if min(len(greet),len(general)) < 8:
        parser.error('Provide at least 8 distinct readable sentences per group')
    out.mkdir(parents=True)
    for rows, train, valid, cap in [(general,'train.txt','valid.txt',95),
                                     (greet,'greeting.train','greeting.val',8)]:
        n = min(cap, max(2,len(rows)//10))
        for name, group in [(valid,rows[:n]),(train,rows[n:])]:
            (out/name).write_text(''.join(s+'\n' for s in group))
    read_inputs(out)


if __name__ == '__main__':
    main()
