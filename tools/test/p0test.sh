#!/usr/bin/env bash
# Usage: tools/test/p0test.sh EXE display|prefill OUTDIR  (run inside whisperlive-env:24.04 as the host uid; see handover/docs/TESTING.md). Env: WL_WORK, WL_REPO.
WL_WORK=${WL_WORK:-/cr/whisperlive-work} WL_REPO=${WL_REPO:-/cr/whisperlive}
# P0 regression: open a settings dialog, let --test-exit-after destroy the main window under it,
# and check the process exits (0a06af2 leaves a windowless process). Usage: p0test.sh EXE display|prefill OUTDIR
set -u
EXE=$1 WHICH=$2 OUT=$3
export WINEPREFIX="$WL_WORK/wineprefix" DISPLAY=:98 WINEDEBUG=-all XDG_RUNTIME_DIR=/tmp/xdg-$(id -u); mkdir -p -m 700 /tmp/xdg-$(id -u); export HOME=/tmp/h; mkdir -p $HOME
W=/usr/lib/wine/wine64; mkdir -p "$OUT"
pgrep -f "Xvfb :98" >/dev/null || { Xvfb :98 -screen 0 1280x720x24 >/dev/null 2>&1 & sleep 2; }
[ -f "$WINEPREFIX/system.reg" ] || $W wineboot -u >/dev/null 2>&1
win() { printf 'Z:%s' "$(realpath "$1" | tr / '\\')"; }
t0=$(date +%s)
$W "$EXE" --model "$(win "$WL_WORK/models/ggml-tiny.en.bin")" --wav "$(win "$WL_REPO/handover/test-data/wav/en_test.wav")" \
   --test-open-$WHICH --test-exit-after 12 --test-out "$(win "$OUT/transcript.txt")" >"$OUT/wine.log" 2>&1 &
PID=$!
sleep 8; import -window root "$OUT/dialog_open.png" 2>/dev/null
while kill -0 $PID 2>/dev/null && [ $(( $(date +%s) - t0 )) -lt 60 ]; do sleep 1; done
if kill -0 $PID 2>/dev/null; then
  import -window root "$OUT/after_timeout.png" 2>/dev/null
  echo "RESULT $WHICH: HUNG (still running after 60 s; exit timer was 12 s)"; kill -9 $PID; $W wineserver -k 2>/dev/null; exit 1
fi
echo "RESULT $WHICH: exited after $(( $(date +%s) - t0 )) s; transcript bytes: $(stat -c %s "$OUT/transcript.txt" 2>/dev/null || echo none)"
