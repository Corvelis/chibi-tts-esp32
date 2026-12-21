# chibi-tts を PC で試す

必要なものは Python 3.10 以降、curl、Bash、C++17 と `_Float16` に対応するコンパイラ、zlib です。ここでは macOS の例を示します。すべてリポジトリのルートで実行してください。

## 1. モデルの準備

初回はインターネット接続が必要です。次のコマンドで、[話者モデル「あいろぐ」と蒸留デコーダー](https://huggingface.co/AILogDev/chibi-tts-ailog)、chibi-yomi、英単語辞書を取得し、3機種用に変換します。

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt
python tools/prepare.py
```

[話者モデルと蒸留デコーダー](../tools/voices.json) は `models/ailog`、[読みモデルと辞書](../tools/models.json) は `.cache` に保存します。ファイルごとに SHA-256 を照合します。2回目以降は取得済みのファイルを使います。`python tools/prepare.py --offline` で通信せずに再変換できます。

端末に入れる場合は [CoreP4X](../boards/corep4x/README.md)、[CoreS3 版ｽﾀｯｸﾁｬﾝ](../boards/cores3/README.md)、[StopWatch](../boards/stopwatch/README.md) のいずれかに進みます。

## 2. PC で声を聴く（任意）

```sh
bash tools/test-host.sh
work/say-s3 distill 'こんにちは、あいろぐだよ。' work/hello.pcm
ffplay -nodisp -autoexit -f s16le -ar 24000 -ac 1 work/hello.pcm
```

`distill`（蒸留）、`fast`、`full` を選べます。`work/say-p4` も同じ引数で試せます。再生には FFmpeg の ffplay を使います。出力はヘッダーのない 24 kHz、16ビット符号付きリトルエンディアン、モノラルの PCM です。表示される処理時間は PC での値です。

**公式の mio も PC で試せます。** `python tools/prepare.py --voice mio` で[公式モデル](https://huggingface.co/simulacra-inc/chibi-tts)を取得し、上の手順で `distill` を `full` または `fast` に変えてください。端末用のビルドに戻るときは `python tools/prepare.py` を再実行します。

## うまくいかないとき

- `Wrong revision or voice` が出たら、表示されたファイルを確認してください。該当の話者フォルダまたは公式キャッシュの該当ファイルを別の場所に移し、同じコマンドをもう一度実行します。
- `Unable to fetch` が出たら、ネット接続とモデル配布ページを確認します。失敗したダウンロードが途中のまま使われることはありません。
- 長い文は句読点の位置で短く分けてください。1回の上限は96トークン、480フレーム（5.12秒）です。
