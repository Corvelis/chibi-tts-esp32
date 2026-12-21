"""Rebuild the timing tables from two sets of on-device USB measurements."""
import csv
from pathlib import Path

ROOT = Path(__file__).resolve().parent
VOICES = {'ailog': 'あいろぐ'}
MODES = {'DISTILL': '蒸留', 'FAST': 'Fast', 'FULL': 'Full'}
BOARDS = {'CoreP4X': ROOT.parent / 'corep4x/results.csv', 'CoreS3': ROOT / 'cores3.csv'}


def load(path):
    with path.open(encoding='utf-8-sig', newline='') as stream:
        rows = list(csv.DictReader(stream))
    data = {}
    for row in rows:
        key = row['voice'], row['mode'], row['text'], int(row['round'])
        item = tuple(int(row[k]) for k in ('samples', 'total_us', 'yomi_us', 'synthesis_us'))
        if key in data or min(item) <= 0 or item[1] != item[2] + item[3]:
            raise ValueError((path, key, item))
        data[key] = item
    return data


def summarize(data, texts, voice, mode):
    selected = []
    for text in texts:
        tries = 3 if mode == 'DISTILL' else 1
        runs = [data[voice, mode, text, i+1] for i in range(tries)]
        if len({row[0] for row in runs}) != 1:
            raise ValueError((voice, mode, text, 'unstable duration'))
        selected.append(sorted(runs, key=lambda row: row[1])[tries//2])
    samples, total, reading, synth = map(sum, zip(*selected))
    seconds = samples / 24000
    elapsed = total / 1e6
    below = sum(us / 1e6 < .1 * n / 24000 for n, us, _, _ in selected)
    return seconds, elapsed, reading / 1e6, synth / 1e6, elapsed / seconds, below


def tables():
    measurements = {board: load(path) for board, path in BOARDS.items()}
    p4, s3 = measurements.values()
    texts = list(dict.fromkeys(key[2] for key in p4))
    if len(texts) != 14 or len(p4) != 70 or p4.keys() != s3.keys():
        raise ValueError('Expected 14 matching texts and 70 measurements on each board')
    primary = ['| 話者 | モード | CoreP4X RTF | CoreS3 RTF | 合成速度比¹ |',
               '|---|---|---:|---:|---:|']
    details = ['| 話者 | モード | 機種 | 音声秒 | 処理秒 | 読み秒 | 合成秒 | RTF < 0.1 の文数 |',
               '|---|---|---|---:|---:|---:|---:|---:|']
    for voice, label in VOICES.items():
        for mode, name in MODES.items():
            rtfs = []
            for board, data in measurements.items():
                seconds, elapsed, reading, synth, rtf, below = summarize(data, texts, voice, mode)
                rtfs.append(rtf)
                details.append(f'| {label} | {name} | {board} | {seconds:.3f} | {elapsed:.3f} | '
                               f'{reading:.3f} | {synth:.3f} | {below}/14 |')
            a, b = rtfs
            primary.append(f'| {label} | {name} | {a:.4f} | {b:.4f} | {b/a:.2f}倍 |')
    primary.append('\n¹ 同じ長さの音声を生成する場合の CoreP4X の速度を CoreS3 基準で示します。CoreS3 の RTF を CoreP4X の RTF で割りました。')
    return '\n'.join(primary) + '\n\n## 読み推定と音声合成の内訳\n\n' + '\n'.join(details)


if __name__ == '__main__':
    print(tables())
