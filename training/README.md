# Full から組み込み用デコーダーを蒸留する

この手順では、端末向けに量子化した Full を教師にします。日本語の読みや長さの予測を共有し、韻律・音響スタックの計算を小型の全結合ネットワークで置き換えます。主デコーダーと音高補正器は別々に学習します。学習中も実行時も1話者を選びます。

## まず小規模な学習を試す

[PC での準備](../docs/setup.md) を済ませてからリポジトリ直下で実行します。CPU 用 PyTorch、NumPy、C++17 と `_Float16` 対応の Clang、zlib を使います。Mac のリトルエンディアン環境で確認しました。出力先には `work/` の下に毎回新しいフォルダ名を指定します。開始時の空きが11 GiB未満、教師抽出や学習の確認時に10 GiB未満なら停止します。

```sh
python -m pip install -r training/requirements.txt
python tools/prepare.py
python training/run.py --smoke --out work/quick
```

少量の入力で主デコーダーと音高補正器を各3ステップだけ学習します。`smoke-only.bin` は形式の確認専用です。配布や音質の評価には使いません。

## 学習データを用意する

**同梱の学習文を使う場合**は、同梱した `training/inputs/` をそのまま利用できます。公式 [chibi-tts corpus](https://github.com/simulacra-inc/chibi-tts/tree/862e58717ac5bc9373e6dd9b2f7b6172d6d095bf/src/chibi_tts/corpus) の文（CC0）を基にした一般文と、独自の挨拶を音素列にしたものです。評価文を除き、一般文の検証、挨拶の検証、一般文の学習、挨拶の学習の順で重複を除きました。各バイトは音素 ID × 4 ＋ アクセント値を16進数で表します。これはテキストから作る教師入力であり、話者の録音や教師波形は含みません。

| グループ | 学習 | 検証 |
|---|---:|---:|
| 一般文 | train.txt 5,239件 | valid.txt 95件 |
| 挨拶 | greeting.train 640件 | greeting.val 8件 |

**任意の文を使う場合**は、利用条件を確認した短い日本語を UTF-8 で1行に1文ずつ用意します。下記は例文を使って短時間で学習を試すコマンドです。

```sh
python training/make_inputs.py training/example.txt --out work/inputs
python training/run.py --inputs work/inputs --smoke --out work/custom-test
```

`--greetings FILE` で挨拶、`--exclude FILE` で別に保管した評価文を指定できます。端末と同じ読み実装で音素化し、評価文と同じ並びや重複を除きます。シード5401で並べ替え、各グループの約1割を検証用にします（下限2件、一般文最大95件、挨拶最大8件）。除外数、読み、特殊な固有名詞は学習前に確認してください。

## 本学習

```sh
python training/run.py --out work/ailog
python tools/prepare.py --voice ailog --student work/ailog/student.bin
bash tools/test-host.sh
```

1. `extract.cpp` が Full から発音長、192次元の符号化結果、基本周波数、調波98値、ノイズ36値を取り出します。最大7点、特殊記号は4点を音素区間の両端を含めて選択します。音素数やフレーム数の上限を超えた文などをスキップし、成功・除外件数を標準エラーに出します。一般文は500件ごとに分割します。
2. `features.py` と `train.py` が現在・前・次の符号化結果を128・64・64次元に投影し、位置・長さ・音素種別など16値を加えます。272→288→288→256→135、隠れ層は GELU、全体で319,943パラメータです。訓練集合のみで標準化し、重み付きの二乗誤差と絶対誤差を AdamW で20,000ステップ最適化します。検証損失が最小の重みを出力ごとに INT8 化し、スケールとバイアスは FP32 で保存します。
3. `pitch.cpp` が主デコーダーの予測と Full の差を半音単位で求めます。`train_pitch.py` が前後の文脈を使う補正器を学習します。一般文24ブロックと挨拶5ブロックを混ぜ、7,800ステップから一般文の検証誤差＋0.23×挨拶の検証誤差で選びます。
4. 主デコーダー328,512バイトに補正器46,592バイトを連結した375,104バイトが `student.bin` です。教師の SHA-256 と入力のハッシュは `run.json`、採用ステップは `decoder-step.txt` と `pitch-step.txt` に残ります。`--student` は手元で学習した重み専用で、配布モデルのハッシュ確認を省略します。教師と同じ話者を指定してください。学習結果は PC で試せます。端末用には `python tools/prepare.py` で配布版に戻してください。

## 公式 mio で波形調整を試す（任意）

波形を使って話者の音色を調整できます。通常の推論や主デコーダーの学習には不要です。[上流ソース](https://github.com/simulacra-inc/chibi-tts/tree/862e58717ac5bc9373e6dd9b2f7b6172d6d095bf) と依存パッケージ、[教師の config.json](https://huggingface.co/simulacra-inc/chibi-tts/blob/f1d97065f3bd87586e2af41aef24e9acc8569c95/config.json)、CAM++ の `3dspeaker_speech_campplus_sv_zh_en_16k-common_advanced.onnx` を各配布元の条件に従い別途用意します。Python 3.11 以上を推奨します。以下の例では上流ソースを `models/chibi-tts`、教師設定を `models/official`、ONNX ファイルを `models` に置きます。

```sh
python -m pip install -r training/requirements-refine.txt
export PYTHONPATH="$PWD/models/chibi-tts/src"
export TTS_CONFIG_DIR="$PWD/models/official"
export CAMP_ONNX="$PWD/models/3dspeaker_speech_campplus_sv_zh_en_16k-common_advanced.onnx"
python tools/prepare.py --voice mio
python training/run.py --refine --out work/mio-refined
python tools/prepare.py  # あいろぐに戻す
```

`--smoke --refine` では追加2ステップを試します。本学習では `refine.py` が教師と生徒の同じ位置で波形を合成し、係数損失＋1.5×CAM++ コサイン距離＋0.45×log-mel 絶対誤差で主デコーダーを更新します。補正器は追加調整前の主デコーダーに対して学習します。スクリプトは150ステップの結果を採用し、350ステップの重みも保存します。

## あいろぐの違い

[あいろぐの学習記録](ailog.md) に独自音声の準備と蒸留後の調整を記載しました。話者モデルを読み込んだ後に基本手順を使えます。元の教師音声に合わせる追加調整は含みません。

## 評価

学習・検証と重ならない文で音素列を固定し、Fullとの音高差、log-mel DTW、話者特徴のコサイン類似度、音素誤り率を併記します。読み推定込みの速度と読み誤りは別に測定します。CAM++ は学習にも使うため、類似度だけでは自然さや聞き取りやすさを判断できません。挨拶や疑問文、高域の歪みを聞き比べてください。処理系、丸め、入力の分割や乱数状態によって重みは変わります。
