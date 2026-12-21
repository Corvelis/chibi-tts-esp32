#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
for board in p4 s3; do
    flags=()
    if [ "$board" = s3 ]; then flags+=(-DCHIBI_MAPPED); fi
    "${CXX:-c++}" -std=c++17 -O3 -DCHIBI_YOMI ${flags[@]+"${flags[@]}"} -Icore -Iwork/"$board" -Iwork \
        examples/say.cpp core/tts.cpp core/synth.cpp -lz -o work/say-"$board"
    for mode in full fast distill; do
        if [ "$mode" = distill ] && [ ! -s work/decoder.bin ]; then continue; fi
        work/say-"$board" "$mode" 'こんにちは、あいろぐだよ。' "work/$board-$mode.pcm"
    done
done
