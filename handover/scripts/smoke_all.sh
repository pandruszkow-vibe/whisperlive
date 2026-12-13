#!/usr/bin/env bash
# Run the standard smoke matrix used in the originating session. Edit paths at the top.
# Usage: smoke_all.sh EXE MODELDIR OUTDIR   (needs Xvfb on $SMOKE_DISPLAY, default :98)
set -u
EXE=$1 M=$2 OUT=$3
HERE=$(cd "$(dirname "$0")" && pwd); S="$HERE/../harness/wine_smoke_test.sh"; WAV="$HERE/../test-data/wav"
mkdir -p "$OUT"
run() { echo "== $5"; "$S" "$EXE" "$M/$1" "$WAV/$2" "$3" "$4" 45 "$OUT/$5" 5 >"$OUT/$5.log" 2>&1; echo "exit $?"; cat "$OUT/$5/transcript.txt" 2>/dev/null; }
run ggml-tiny.en.bin en_test.wav en   0 en_en
run ggml-tiny.bin    pl_test.wav pl   0 pl_pl
run ggml-tiny.bin    pl_test.wav auto 0 pl_auto
run ggml-tiny.bin    pl_test.wav pl   1 pl_translate
run ggml-tiny.bin    en_test.wav auto 0 en_auto
run ggml-tiny.bin    s3.wav      auto 0 silence_auto     # expect empty transcript (exit 1 is GOOD here)
