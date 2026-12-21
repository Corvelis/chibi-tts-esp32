# chibi-tts for ESP32

**CoreP4X と CoreS3 版ｽﾀｯｸﾁｬﾝが、入力した日本語をその場で読み上げます。** 読みとアクセントの推定、24 kHz の音声合成、Keshin2D の口パクまで端末内で動きます。画面からの入力と再生には PC・ネット接続・microSD が不要です。

## 実機で聴く

再生ボタンを押し、プレーヤーのスピーカーアイコンでミュートを解除してください。

### CoreS3 と CoreP4X の発話を聴き比べる（39秒）

左が CoreS3、右が CoreP4X です。例文、入力済みの文章、3文連続の順で再生します。

<video controls src="https://github.com/user-attachments/assets/6cff9da8-2af9-446d-a6d9-b4223695422b"></video>

[MP4 を開く](docs/demo/ailog-boards.mp4)

### CoreP4X の蒸留と Full を聴き比べる（24秒）

前半は蒸留、約9秒からは Full です。同じ声と文章で、発話までの待ち時間と抑揚を比べられます。

<video controls src="https://github.com/user-attachments/assets/bc457f6b-6a79-40b6-80fd-ae40350fe43a"></video>

[MP4 を開く](docs/demo/ailog-modes.mp4) ・ [発話内容と再生位置](docs/demo/README.md)

## はじめに

| やりたいこと | 手順 |
|---|---|
| PC で日本語を読み上げる | [あいろぐを試す](docs/setup.md) |
| CoreP4X に入れる | [対応機器・バックアップ・導入と復元](boards/corep4x/README.md) |
| CoreS3 版ｽﾀｯｸﾁｬﾝに入れる | [初回導入・更新・復元](boards/cores3/README.md) |
| 手元の文章で蒸留する | [学習データの作り方と学習手順](training/README.md) |

**書き込み前に機種別の注意事項を確認してください。** CoreP4X は対応する区画構成からの導入、CoreS3 は対応するデュアル OTA 構成からの初回導入と専用区画での更新に対応します。既存のデータが上書きされるため、必ず先にバックアップを取り、復元方法を確認してください。

## あいろぐで話す

[PC の準備](docs/setup.md) を済ませて `python tools/prepare.py` を実行すると、あいろぐの話者モデルと蒸留デコーダー、読みモデル、辞書を自動で取得し、両機種用に変換します。端末に書き込んだら「こんにちは、あいろぐだよ。」をタップしてください。

| モード | 特徴 | CoreP4X | CoreS3 |
|---|---|---:|---:|
| **蒸留**（初期設定） | 小型の音声デコーダーと音高補正で待ち時間を短縮 | **0.097** | **0.498** |
| Fast | Full と同じ重みで、計算するフレームを間引く | 0.271 | 1.022 |
| Full | 端末向けの量子化モデルで全フレームを計算 | 0.424 | 1.392 |

数値は「あいろぐ」で日本語14文を合成したときの RTF（読み推定と合成の時間 ÷ 音声の長さ）です。小さいほど速く、0.1 なら10秒分の音声を計1秒で作れます。[実測値と測定条件](docs/benchmarks/README.md)

「かな入力」で文章を入力し、「話す」をタップします。「連続」では再生中に次の文を準備します。[操作と USB コマンド](examples/keshin2d/README.md)

## 謝辞とライセンス

逆瀬川さんの [chibi-tts](https://github.com/simulacra-inc/chibi-tts)、[chibi-yomi](https://huggingface.co/simulacra-inc/chibi-yomi)、[chibi-runtime](https://github.com/simulacra-inc/chibi-runtime) をもとに、ailog が ESP32 向けに移植した非公式プロジェクトです。原型となった [tiny-voca](https://github.com/n4ze3m/tiny-voca) は Muhammed Nazeem さんの作品です。あいろぐの学習用音声は Aratako さんの [Irodori-TTS](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-MF) で生成しました。

キャラクターの表示には、ろてじんさんの [Keshin2D](https://github.com/rotejin/Keshin2D) を使用し、動きの実装には [Keshin2D Lab](https://github.com/rotejin/Keshin2D-lab) を参考にしました。

音声合成のコードは [Apache-2.0](LICENSE)、Keshin2D とキャラクター素材は [MIT](examples/keshin2d/LICENSE)、TouchSansJP は [OFL-1.1](examples/keshin2d/TouchSansJP-OFL.txt) です。再配布する場合は [帰属と変更点](NOTICE) と各素材の利用条件をご確認ください。
