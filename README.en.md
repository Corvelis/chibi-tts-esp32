# chibi-tts for ESP32

[日本語](README.md) / **English**

**Give a CoreP4X, CoreS3-based Stack-chan, or M5Stack StopWatch a Japanese voice.** The device predicts how to read Japanese text and where to place pitch accents, synthesizes speech at 24 kHz, and animates the character’s mouth with Keshin2D. Once set up, you can type and play speech on the device without a computer, network connection, or microSD card.

We fine-tuned chibi-tts to create the default [voice](https://huggingface.co/AILogDev/chibi-tts-ailog).

## Demos

### CoreS3 and CoreP4X side by side (39 seconds)

The CoreS3 is on the left and the CoreP4X is on the right. Each device reads a preset phrase, a sentence entered before filming, and three sentences in a row.

https://github.com/user-attachments/assets/6cff9da8-2af9-446d-a6d9-b4223695422b

[Open MP4](docs/demo/ailog-boards.mp4)

### Play a preset and a custom sentence on StopWatch (10 seconds)

In Distilled mode, StopWatch says “Hello, I’m ailog,” then reads “Thanks for your hard work today” from the kana input screen. The upper right shows the audio duration, generation time, and real-time factor (RTF).

<video controls playsinline preload="metadata" width="360" poster="docs/demo/ailog-stopwatch.jpg" src="docs/demo/ailog-stopwatch.mp4"></video>

[Open MP4](docs/demo/ailog-stopwatch.mp4) · [StopWatch setup and controls (Japanese)](boards/stopwatch/README.md)

### Distilled vs. Full on CoreP4X (24 seconds)

Distilled (蒸留) plays first. Full starts about 9 seconds in. Listen for how long each mode takes to start speaking and how the pitch changes as it reads the same sentences in the same voice.

https://github.com/user-attachments/assets/bc457f6b-6a79-40b6-80fd-ae40350fe43a

[Open MP4](docs/demo/ailog-modes.mp4) · [Transcript and timestamps in Japanese](docs/demo/README.md)

### How closely do the modes match Full?

We synthesized the same 15 sentences on CoreP4X and CoreS3 and compared each mode with Full on that board. In Distilled mode, the mean absolute pitch difference was **1.01 semitones** on both boards. The predicted readings, phoneme sequences, and audio durations matched Full for all 15 sentences.

| Board and mode | Pitch correlation ↑ | Pitch error ↓ | Mel-cepstral distortion (MCD) ↓ | Level difference at 4–10 kHz ↓ | Voicing disagreement ↓ |
|---|---:|---:|---:|---:|---:|
| CoreP4X · Distilled | 0.958 | 1.01 semitones | 1.81 dB | 2.10 dB | 6.46% |
| CoreS3 · Distilled | 0.958 | 1.01 semitones | 1.81 dB | 2.09 dB | 6.38% |
| CoreP4X · Fast | 0.995 | 0.14 semitones | 1.29 dB | 2.12 dB | 7.65% |

A closer match to Full means a pitch correlation closer to 1 and smaller differences on the other four measures. Use the videos above to judge clarity and naturalness. [Results by sentence and measurement method (Japanese)](docs/demo/quality.md)

## Getting started

The detailed guides are in Japanese.

| Goal | Guide |
|---|---|
| Synthesize Japanese speech on a computer | [Set up and try chibi-tts](docs/setup.md) |
| Install on CoreP4X | [Compatibility, backup, installation, and recovery](boards/corep4x/README.md) |
| Install on a CoreS3-based Stack-chan | [First install, updates, and recovery](boards/cores3/README.md) |
| Install on M5Stack StopWatch | [Setup, round display controls, and recovery (Japanese)](boards/stopwatch/README.md) |
| Distill a model using your own sentences | [Prepare training data and train the decoder](training/README.md) |

**Read the guide for your board before flashing.** CoreP4X installation requires a supported flash partition layout. CoreS3 and StopWatch each require a supported initial layout and a board-specific installer. Subsequent updates use the dedicated layout installed by this project. Flashing overwrites existing data. Make a backup and review the recovery steps first.

## Speaking with chibi-tts

Follow the [computer setup guide](docs/setup.md) and run `python tools/prepare.py`. The script downloads the required models and dictionaries and converts them for all three boards.

After flashing, tap **こんにちは、あいろぐだよ。** (“Hello, I’m ailog.”) on the screen. To enter your own Japanese text, tap **かな入力** (kana input), enter a sentence, and tap **話す** (speak). In **連続** (continuous playback), the device prepares the next sentence as the current one plays. [Keshin2D demo and USB commands (Japanese)](examples/keshin2d/README.md)

### Synthesis modes and speed

| Mode | How it works | CoreP4X RTF | CoreS3 RTF | StopWatch RTF |
|---|---|---:|---:|---:|
| **Distilled** (蒸留, default) | Uses a smaller speech decoder and pitch correction to reduce latency | **0.097** | **0.498** | **0.392** |
| Fast | Uses the same weights as Full and processes fewer frames | 0.271 | 1.022 | 0.815 |
| Full | Processes every frame with the quantized on-device model | 0.424 | 1.392 | 1.139 |

We measured real-time factor (RTF) over 14 Japanese sentences with the default voice. RTF is the total time spent predicting readings and synthesizing speech divided by the duration of the generated audio. Lower is faster. At an RTF of 0.1, generating 10 seconds of audio takes 1 second. [Benchmarks and test conditions (Japanese)](docs/benchmarks/README.md)

## Licenses

This project is an unofficial ESP32 port of [chibi-tts](https://github.com/simulacra-inc/chibi-tts) by Sakasegawa-san (逆瀬川さん).

The speech synthesis code uses [Apache-2.0](LICENSE). Keshin2D and the character assets use the [MIT License](examples/keshin2d/LICENSE). The TouchSansJP font uses [OFL-1.1](examples/keshin2d/TouchSansJP-OFL.txt). See [NOTICE](NOTICE) for credits and a summary of changes.
