"""Offline regression tests. No USB device or unpublished models needed."""
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'tools'))
import cores3 as s3
import voice_pack as voice
from prepare import FILES, checked


class ModelTests(unittest.TestCase):
    def test_consistent_releases(self):
        for name, spec in voice.PACKS.items():
            self.assertEqual(spec['files'][name+'-distill.bin'], FILES[name+'-distill.bin']['sha256'])
            self.assertTrue({'README.md','LICENSE','NOTICE','SHA256SUMS'} <= set(spec['files']))
        self.assertEqual(voice.PACKS['ailog']['files']['model.safetensors'],FILES['ailog.safetensors']['sha256'])
        self.assertEqual(set(voice.PACKS), {'ailog'})
        self.assertEqual({k for k in FILES if k.endswith('-distill.bin')}, {'ailog-distill.bin'})

    def test_default_and_official_model(self):
        import prepare
        for args in ([], ['--voice', 'ailog']):
            with patch.object(sys, 'argv', ['prepare.py', *args]), \
                 patch.object(prepare, 'ensure_voice', side_effect=FileNotFoundError) as get:
                with self.assertRaises(FileNotFoundError):
                    prepare.main()
                get.assert_called_once_with('ailog', False)
        for args in (['--voice', 'mio'], ['--base-only']):
            with patch.object(sys, 'argv', ['prepare.py', *args]), \
                 patch.object(prepare, 'ensure_voice') as get, \
                 patch.object(prepare, 'fetch', side_effect=FileNotFoundError) as fetch:
                with self.assertRaises(FileNotFoundError):
                    prepare.main()
                get.assert_not_called()
                self.assertEqual(fetch.call_args.args[1], 'model.safetensors')

    def test_wrong_voice(self):
        with TemporaryDirectory() as temp:
            wrong = Path(temp)/'ailog-distill.bin'
            wrong.write_bytes(bytes(375104))
            with self.assertRaisesRegex(ValueError,'Wrong revision'):
                checked(wrong,wrong.name)

    def test_atomic_cache(self):
        data = {'file.bin':b'contents','LICENSE':b'license'}
        fixture = {'repo':'owner/test','revision':'main',
                   'files':{k:sha256(v).hexdigest() for k,v in data.items()}}
        def fetch(url, dest):
            self.assertEqual(url,'https://huggingface.co/owner/test/resolve/main/'+dest.name)
            dest.write_bytes(data[dest.name])
        with TemporaryDirectory() as temp, patch.dict(voice.PACKS, {'voice':fixture}):
            root = Path(temp)
            def prepare(offline=False):
                return voice.ensure_voice('voice',offline,root)
            with self.assertRaises(FileNotFoundError):
                prepare(True)
            with patch.object(voice,'download',side_effect=[OSError('network')]):
                with self.assertRaises(OSError):
                    prepare()
            with patch.object(voice,'download',side_effect=lambda u,d:d.write_bytes(b'wrong')):
                with self.assertRaises(ValueError):
                    prepare()
            self.assertEqual(list(root.iterdir()),[])
            with patch.object(voice,'download',side_effect=fetch) as mock:
                installed = prepare()
                self.assertEqual(prepare(True),installed)
                self.assertEqual(prepare(),installed)
                self.assertEqual(mock.call_count,2)
                (installed/'LICENSE').write_bytes(b'user change')
                with self.assertRaises(ValueError):
                    prepare()
                self.assertEqual((installed/'LICENSE').read_bytes(),b'user change')


class FlashTests(unittest.TestCase):
    def test_unknown_board(self):
        for size in (0,s3.SIZE):
            with self.assertRaises(ValueError):
                s3.layout(bytes(size))

    def test_roundtrip(self):
        # Synthetic table fingerprints are local to this test only.
        stock = b'S'*0xc00
        current = b'C'*0xc00
        old = bytearray(b'\xff'*s3.SIZE)
        old[0],old[12:14] = 233,b'\x09\0'
        old[0x8000:0x8c00] = stock
        old[0x9000:0xe000] = b'N'*0x5000
        old = bytes(old)
        parts = {s3.APP:b'firmware'*600,0x8000:current,0:old[:1024],0xe000:b'O'*8192}
        names = {s3.digest(stock):'previous',s3.digest(current):'chibi'}
        with patch.object(s3,'TABLE',s3.digest(current)), patch.dict(s3.NAMES,names), TemporaryDirectory() as t:
            with self.assertRaises(ValueError):
                s3.project(old,parts,'update')
            new,ranges = s3.project(old,parts,'install')
            self.assertEqual(new[0x9000:0xe000],old[0x9000:0xe000])
            self.assertEqual(new[s3.APP+4800:],old[s3.APP+4800:])
            self.assertEqual(s3.project(new,parts,'update')[0],new)
            folder = Path(t)/'first'
            s3.save(folder,old,'device',new,'install',ranges)
            with self.assertRaises(FileExistsError):
                s3.save(folder,old,'device',new,'install',ranges)
            self.assertEqual(s3.reversal(folder,new,'device')[0],old)
            with self.assertRaises(ValueError):
                s3.reversal(folder,new,'other')
            updated,changes = s3.project(new,{**parts,s3.APP:b'v2'},'update')
            with self.assertRaises(ValueError):
                s3.reversal(folder,updated,'device')
            second = Path(t)/'second'
            s3.save(second,new,'device',updated,'update',changes)
            self.assertEqual(s3.reversal(second,updated,'device')[0],new)
            (folder/'flash.bin').write_bytes(b'bad')
            with self.assertRaises(ValueError):
                s3.reversal(folder,new,'device')


if __name__ == '__main__':
    unittest.main()
