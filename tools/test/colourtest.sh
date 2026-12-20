#!/usr/bin/env bash
# Usage: tools/test/colourtest.sh EXE BG COLTEXT_DWORD OUTPNG  (run inside whisperlive-env:24.04 as the host uid). Env: WL_WORK, WL_REPO.
WL_WORK=${WL_WORK:-/cr/whisperlive-work} WL_REPO=${WL_REPO:-/cr/whisperlive}
# Colour-key check: set Background + ColText in the registry, run on en_test.wav, screenshot mid-run.
# Usage: colourtest.sh EXE BG COLTEXT_DWORD OUTPNG
set -u
export WINEPREFIX="$WL_WORK/wineprefix" DISPLAY=:98 WINEDEBUG=-all
W=/usr/lib/wine/wine64; K='HKCU\Software\WhisperLive'
win() { printf 'Z:%s' "$(realpath "$1" | tr / '\\')"; }
$W reg add "$K" /v Background /t REG_DWORD /d $2 /f >/dev/null; $W reg add "$K" /v ColText /t REG_DWORD /d $3 /f >/dev/null
$W reg add "$K" /v Language /t REG_SZ /d en /f >/dev/null
$W "$1" --model "$(win "$WL_WORK/models/ggml-tiny.en.bin")" --wav "$(win "$WL_REPO/handover/test-data/wav/en_test.wav")" --test-exit-after 16 >/dev/null 2>&1 &
P=$!; sleep 13; import -window root "$4"; wait $P
$W reg delete "$K" /v ColText /f >/dev/null; $W reg add "$K" /v Background /t REG_DWORD /d 0 /f >/dev/null
