# M5Stack StopWatch で chibi-tts を使う

丸い画面の例文をタップすると、キャラクターが口を動かしながら話します。日本語の読み推定と 24 kHz の音声合成を本体で行います。導入後は PC、ネット接続、microSD がなくても使えます。

https://github.com/user-attachments/assets/b6b18b5b-6dad-4b7f-8ab1-d320a9a20725

[例文とかな入力の音声を聴く（10秒）](../../docs/demo/ailog-stopwatch.mp4)

## 書き込み前に

対象は ESP32-S3、16 MiB フラッシュ、8 MiB PSRAM を搭載した M5Stack StopWatch です。初回導入では区画表を変更し、元のアプリ、辞書、保存データの一部を上書きします。**元の状態に戻すには、この端末で導入時に作成したバックアップが必要です。**

| 今の状態 | 使用するコマンド |
|---|---|
| 対応する既存の区画表（dict、prod_data、prod_bak、spiffs、app0 を含む） | `install` |
| このデモの[専用区画](partitions.csv)と対応する読みモデルが入っている | `update` |
| その他の区画表、未対応のブートローダー、空のフラッシュ、セキュアブートやフラッシュ暗号化が有効 | 対象外 |

ツールは区画表とブートローダーの一致を確認します。機種名や容量が同じでも構成が異なる場合は中止します。通常の PlatformIO Upload や全消去は行わないでください。読みモデルを分割して配置し、製造情報の領域を保持するため、専用ツールを使います。

## 1. モデルを取得してビルドする

Python 3.11 を使う macOS の例です。リポジトリのルートで実行します。初回はインターネット接続が必要です。

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements.txt platformio==6.1.19 esptool==5.2.0
python tools/prepare.py
pio run -d boards/stopwatch
python tools/stopwatch.py check
```

`check` は USB を使わず、ファームウェアのサイズと対象機種、区画表、音声モデル、読みモデル、描画素材を検査します。アプリ領域の上限は 6,094,848 バイトです。

## 2. USB で接続して導入する

シリアルモニターを閉じ、対象の StopWatch だけをデータ通信対応の USB ケーブルで接続します。次のコマンドでポートを調べ、以降の `PORT` を置き換えてください。

```sh
python -m serial.tools.list_ports -v
```

初回は次のコマンドを実行します。

```sh
python tools/stopwatch.py install --port PORT --backup backup-first
```

導入済みの端末でアプリだけを更新するときは、代わりに次を実行します。

```sh
python tools/stopwatch.py update --port PORT --backup backup-update
```

1. ツールが 16 MiB 全体を読み、書き換える範囲を表示します。
2. 新しいフォルダにバックアップを保存し、実機との一致を確認します。毎回別のフォルダ名を指定してください。
3. 対象ポートと表示内容を確認し、続行する場合だけ画面の確認文字列を入力します。何も入力せずに Enter を押すと中止できます。
4. `Verified all 16 MiB` と表示され、再起動が完了するまで USB を抜かないでください。

**再起動時に USB が切れたら**、まずツールの最後の表示を確認してください。初回導入、更新、復元のいずれでも同じ手順です。

- `Verified all 16 MiB` の後に `Warning: Flash verified` が出た場合、書き込み内容は照合済みです。すぐに書き直さず、本体の画面で起動を確認してください。USB で操作する場合は、再接続後のポートを確認します。
- `Write incomplete` や `Flash mismatch` が出た場合は作業を止めてください。全消去せず、バックアップとエラー内容を保管してください。

バックアップには端末固有の情報が含まれます。`flash.bin` と `receipt.json` をフォルダごと非公開の場所に保管してください。

## 3. 画面で話してみる

- 画面上部のボタンをタップすると、蒸留、Fast、Full の順に切り替わります。
- 例文をタップすると、左上のキャラクターが話します。右上に音声の長さ、読み推定と合成にかかった時間、RTF が表示されます。
- 音量は「−」「＋」または本体のボタンで調節できます。
- 「かな入力」でひらがなを最大31文字まで入力して「話す」をタップします。漢字を含む文章は [USB から送信](../../examples/keshin2d/README.md)できます。
- 「連続」で例文を順に再生します。「停止」で中断できます。

## 以前の状態に戻す

更新した場合は、新しいバックアップから順に1回ずつ戻します。次は初回導入の後に1回更新した例です。更新していなければ2行目だけ実行してください。

```sh
python tools/stopwatch.py restore --port PORT --original backup-update --backup backup-undo-update
python tools/stopwatch.py restore --port PORT --original backup-first --backup backup-undo-first
```

`--original` は戻したい操作のバックアップ、`--backup` は復元直前の状態を退避する新しいフォルダです。端末、バックアップ、書き換え対象のデータを照合し、対象範囲だけを戻します。書き込みが途中で止まった場合や照合に失敗した場合は、全消去せず、バックアップとエラー内容を保管してください。
