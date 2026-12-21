"""Run after tools/test-host.sh, using the same example and current voice."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
work = root/'work'
distill = (work/'decoder.bin').stat().st_size != 0
for mode in ['full','fast'] + (['distill'] if distill else []):
    p4, s3 = [(work/f'{board}-{mode}.pcm').read_bytes() for board in ('p4','s3')]
    if p4 != s3 or not any(p4) or not 48000 < len(p4) <= 480*256*2 or len(p4)%512:
        raise SystemExit('Unexpected PCM: '+mode)
    print(mode,len(p4)//2,'samples, matching host outputs')
if not distill:
    test = subprocess.run([work/'say-p4','distill','こんにちは。',work/'invalid.pcm'],cwd=root)
    if test.returncode <= 0:
        raise SystemExit('Expected missing-decoder rejection')
