# chibi-tts for ESP32

**日本語** / [English](README.en.md)

**CoreP4X、CoreS3 版ｽﾀｯｸﾁｬﾝ、StopWatch で、入力した日本語をその場で読み上げられます。** 読みとアクセントの推定、24 kHz の音声合成、Keshin2D の口パクまで端末内で動きます。画面からの入力と再生には PC・ネット接続・microSD が不要です。

デフォルトの[声](https://huggingface.co/AILogDev/chibi-tts-ailog)は、chibi-tts を追加学習して作成しました。

## 動作デモ

### CoreS3 と CoreP4X の発話を聴き比べる（39秒）

左が CoreS3、右が CoreP4X です。例文、入力済みの文章、3文連続の順で再生します。

https://github.com/user-attachments/assets/6cff9da8-2af9-446d-a6d9-b4223695422b

[MP4 を開く](docs/demo/ailog-boards.mp4)

### StopWatch で例文と好きな文章を読み上げる（10秒）

蒸留モードで「こんにちは、あいろぐだよ。」を再生し、続いて「かな入力」に用意した「きょうもおつかれさまでした」を読み上げます。画面右上には音声の長さ、生成時間、RTF が表示されます。

<video controls playsinline preload="metadata" width="360" poster="docs/demo/ailog-stopwatch.jpg" src="docs/demo/ailog-stopwatch.mp4"></video>

[MP4 を開く](docs/demo/ailog-stopwatch.mp4) ・ [StopWatch の導入と操作](boards/stopwatch/README.md)

### CoreP4X の蒸留と Full を聴き比べる（24秒）

前半は蒸留、約9秒からは Full です。同じ声と文章で、発話までの待ち時間と抑揚を比べられます。

https://github.com/user-attachments/assets/bc457f6b-6a79-40b6-80fd-ae40350fe43a

[MP4 を開く](docs/demo/ailog-modes.mp4) ・ [発話内容と再生位置](docs/demo/README.md)

### Full と比べた音声の違い

CoreP4X と CoreS3 で同じ15文を合成し、各機種の Full と比べました。蒸留では両機種とも、声の高さのずれは平均 **1.01 半音** でした。読み・音素列・音声の長さは、全15文で Full と一致しました。

| 機種・モード | 抑揚の相関 ↑ | 音高差 ↓ | 音色の差（MCD）↓ | 高域の音量差 ↓ | 有声・無声の判定差 ↓ |
|---|---:|---:|---:|---:|---:|
| CoreP4X・蒸留 | 0.958 | 1.01 半音 | 1.81 dB | 2.10 dB | 6.46% |
| CoreS3・蒸留 | 0.958 | 1.01 半音 | 1.81 dB | 2.09 dB | 6.38% |
| CoreP4X・Fast | 0.995 | 0.14 半音 | 1.29 dB | 2.12 dB | 7.65% |

抑揚の相関は1に近いほど、ほかの値は0に近いほど Full に近いことを示します。聴きやすさや自然さは上の動画でお確かめください。[文ごとの結果と測定方法](docs/demo/quality.md)

## はじめに

| やりたいこと | 手順 |
|---|---|
| PC で日本語を読み上げる | [PC で試す](docs/setup.md) |
| CoreP4X に入れる | [対応機器・バックアップ・導入と復元](boards/corep4x/README.md) |
| CoreS3 版ｽﾀｯｸﾁｬﾝに入れる | [初回導入・更新・復元](boards/cores3/README.md) |
| StopWatch に入れる | [対応機器・導入・丸画面の操作・復元](boards/stopwatch/README.md) |
| 手元の文章で蒸留する | [学習データの作り方と学習手順](training/README.md) |

**書き込み前に機種別の注意事項を確認してください。** CoreP4X は対応する区画構成からの導入、CoreS3 と StopWatch はそれぞれの対応構成からの初回導入と専用区画での更新に対応します。既存のデータが上書きされるため、必ず先にバックアップを取り、復元方法を確認してください。

## chibi-tts で話す

[PC の準備](docs/setup.md) を済ませて `python tools/prepare.py` を実行すると、必要なモデルと辞書を自動で取得し、3機種用に変換します。

端末に書き込んだら、画面の「こんにちは、あいろぐだよ。」をタップしてください。好きな文章を読ませるには、「かな入力」で文章を入力し、「話す」をタップします。「連続」では再生中に次の文を準備します。[Keshin2D 連携デモと USB コマンド](examples/keshin2d/README.md)

### 合成モードと速度

| モード | 特徴 | CoreP4X RTF | CoreS3 RTF | StopWatch RTF |
|---|---|---:|---:|---:|
| **蒸留**（初期設定） | 小型の音声デコーダーと音高補正で待ち時間を短縮 | **0.097** | **0.498** | **0.392** |
| Fast | Full と同じ重みで、計算するフレームを間引く | 0.271 | 1.022 | 0.815 |
| Full | 端末向けの量子化モデルで全フレームを計算 | 0.424 | 1.392 | 1.139 |

数値はデフォルトの話者モデルで日本語14文を合成したときの RTF（読み推定と合成の時間 ÷ 音声の長さ）です。小さいほど速く、0.1 なら10秒分の音声を計1秒で作れます。[実測値と測定条件](docs/benchmarks/README.md)

## ライセンス

逆瀬川さんの [chibi-tts](https://github.com/simulacra-inc/chibi-tts) を ESP32 向けに移植した非公式プロジェクトです。

音声合成のコードは [Apache-2.0](LICENSE)、Keshin2D とキャラクター素材は [MIT](examples/keshin2d/LICENSE)、TouchSansJP は [OFL-1.1](examples/keshin2d/TouchSansJP-OFL.txt) です。各作者のクレジットと変更点は [NOTICE](NOTICE) にまとめています。
