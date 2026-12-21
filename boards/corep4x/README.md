# CoreP4X に入れる

**対象は ESP32-P4 rev.3.x、16 MiB フラッシュの CoreP4X です。** 内蔵フラッシュの区画を変更するため、他のアプリやデータを残したい端末への導入には注意してください。microSD は不要です。

- CoreP4X 用の導入 ZIP がある場合は [導入と復元](STANDALONE.md) に進みます。
- ソースから作る場合は [PC でモデルを準備](../../docs/setup.md)してから、以下の手順で ZIP を作ります。

## 1. ファームウェアのビルド

ESP-IDF 6.0.0 の環境を有効にしてリポジトリのルートで実行します。Python でモデルを変換したフォルダをそのまま使ってください。初回は M5Unified と M5GFX を取得します。

```sh
idf.py -C boards/corep4x build
python3 tools/check_p4_layout.py
```

区画表と読みモデルのサイズを確認します。ここでは実機に書き込みません。

## 2. 導入用 ZIP の作成

モデルは自動配置済みのフォルダから読み込みます。出力先に同じ名前の ZIP がある場合は、新しい名前を指定してください。

```sh
python3 tools/pack_p4.py --out CoreP4X-ailog.zip
```

ZIP にはアプリ、読みモデル、ブートローダー、区画表、導入・復元用ツールとライセンスが入ります。[導入手順](STANDALONE.md) に従ってください。**通常の `idf.py flash` では読みモデルが書き込まれません。**

## フラッシュの使用範囲

アプリは 0x20000 から始まる 5 MiB の単一区画です。読みモデルは次の順で読み込みます。起動時に配置、サイズと CRC を検査します。

| 区画 | 開始位置 | モデルのバイト数 | デュアル OTA 構成で上書きする領域 |
|---|---|---:|---|
| chibi_yomi_0 | 0x830000 | 2,097,152 | apps |
| chibi_yomi_1 | 0x520000 | 3,145,728 | ota_1 の一部 |
| chibi_yomi_2 | 0xe30000 | 1,579,384 | mg_queue の一部 |

[対応する区画表](partitions.csv) では NVS、製造情報、files を変更しません。以前のアプリだけを書き戻しても、上記の領域は元に戻りません。[実機で確認した導入・復元範囲](../../docs/corep4x/README.md)

## 開発用の検査

以下は PC 上で読みモデルの分割位置を検査します。

```sh
c++ -std=c++17 -O2 tools/test_p4_parts.cpp -o work/test_p4_parts
work/test_p4_parts
```

既存の16 MiB バックアップがある場合、`python3 tools/check_p4_layout.py --backup BACKUP_FILE` で区画表とモデルの一致を確認できます。`python3 tools/test_p4_standalone.py UNPACKED_FOLDER BACKUP_FILE` は、展開済み ZIP とバックアップを使って導入・復元をメモリ上で検査します。
