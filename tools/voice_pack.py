"""Download an entire, hash-checked voice pack into models/<voice>."""
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PACKS = json.loads((ROOT / 'tools/voices.json').read_text())


def validate(folder, spec):
    if folder.is_symlink() or not folder.is_dir():
        raise ValueError(f'Expected a model directory: {folder}')
    for name, expected in spec['files'].items():
        path = folder / name
        if path.is_symlink() or not path.is_file() or sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError(f'Wrong revision or voice: {path}. Move the folder aside and retry.')


def download(url, dest):
    try:
        subprocess.run(['curl', '-q', '--proto', '=https', '--proto-redir', '=https',
                        '-fsSL', '--connect-timeout', '20', '--max-time', '300',
                        '--retry', '2', '-o', str(dest), url], check=True)
    except subprocess.CalledProcessError as exc:
        raise RuntimeError(f'Unable to fetch {url}. Check the network and model availability.') from exc


def ensure_voice(voice, offline=False, root=ROOT/'models'):
    spec = PACKS[voice]
    folder = root / voice
    if folder.exists() or folder.is_symlink():
        validate(folder, spec)
        return folder
    if offline:
        raise FileNotFoundError(f'{folder} missing. Prepare {voice} online first.')
    root.mkdir(exist_ok=True, parents=True)
    prefix = f"https://huggingface.co/{spec['repo']}/resolve/{spec['revision']}"
    # Keep a failed download out of both the build inputs and the previous installation.
    with tempfile.TemporaryDirectory(dir=root, prefix=f'.{voice}-') as tmp:
        stage = Path(tmp) / 'pack'
        stage.mkdir()
        for name, expected in spec['files'].items():
            path = stage / name
            print(f"Downloading {spec['repo']}/{name}", flush=True)
            download(f'{prefix}/{name}', path)
            if sha256(path.read_bytes()).hexdigest() != expected:
                raise ValueError(f'Wrong revision or voice: {name}. Check the release version.')
        validate(stage, spec)
        if not folder.exists():
            stage.rename(folder)
    validate(folder, spec)
    return folder
