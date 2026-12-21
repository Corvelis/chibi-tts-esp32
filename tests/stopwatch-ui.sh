#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
src=boards/stopwatch/src
flags=(-O2 -g -fsanitize=address -DCHIBI_MAPPED -DKESHIN2D_HOST_TEST -Icore -Iwork/s3 -Iwork -Iexamples/keshin2d -I"$src")
"${CC:-cc}" "${flags[@]}" -c "$src/lzma.c" -o work/stopwatch-lzma.o
"${CXX:-c++}" -std=c++17 "${flags[@]}" tests/stopwatch_ui.cpp "$src/stage.cpp" "$src/rig.cpp" work/stopwatch-lzma.o -o work/test-stopwatch
work/test-stopwatch
