#!/usr/bin/env bash
# Smoke test for WhisperLive.exe under Wine + Xvfb.
# Usage: wine_smoke_test.sh EXE MODEL WAV LANGUAGE TRANSLATE BUDGET_SECONDS OUTDIR [SHOT_INTERVAL]
#   LANGUAGE  : auto | pl | de | en ...   (HKCU\Software\WhisperLive\Language)
#   TRANSLATE : 0 | 1                     (HKCU\Software\WhisperLive\Translate)
# Env: SMOKE_DISPLAY (default :98), SMOKE_PREFIX (default /root/.wine-smoke),
#      WINE (default /usr/lib/wine/wine64)
# Exit: 0 = non-empty transcript, 1 = empty/missing transcript, 2 = usage/setup error.
# Requires: wine, a running Xvfb on SMOKE_DISPLAY, ImageMagick `import`, wslpath-free
# path mapping (/x/y -> Z:\x\y).
set -eu
[ $# -ge 7 ] || { sed -n '2,9p' "$0"; exit 2; }
EXE=$1 MODEL=$2 WAV=$3 LANG_=$4 TRANSLATE=$5 BUDGET=$6 OUT=$7 INTERVAL=${8:-5}
export DISPLAY=${SMOKE_DISPLAY:-:98}
export WINEPREFIX=${SMOKE_PREFIX:-/root/.wine-smoke}
export XDG_RUNTIME_DIR=${XDG_RUNTIME_DIR:-/run/user/0} WINEDEBUG=-all
WINE=${WINE:-/usr/lib/wine/wine64}
# Safety: never touch the other process's display/prefix.
case "$DISPLAY:$WINEPREFIX" in :99:*|*:/root/.wine) echo "refusing protected display/prefix" >&2; exit 2;; esac
for f in "$EXE" "$MODEL" "$WAV"; do [ -f "$f" ] || { echo "missing $f" >&2; exit 2; }; done
mkdir -p "$OUT"; rm -f "$OUT"/transcript.txt "$OUT"/shot_*.png
win() { printf 'Z:%s' "$(realpath "$1" | tr / '\\')"; }   # unix -> Wine path

# 1. Registry settings (persisted by the app; read at startup).
K='HKCU\Software\WhisperLive'
"$WINE" reg add "$K" /v Language  /t REG_SZ    /d "$LANG_"    /f >/dev/null
"$WINE" reg add "$K" /v Translate /t REG_DWORD /d "$TRANSLATE" /f >/dev/null

# 2. Run the app in background with test flags.
"$WINE" "$EXE" --model "$(win "$MODEL")" --wav "$(win "$WAV")" \
  --test-exit-after "$BUDGET" --test-out "$(win "$OUT/transcript.txt")" \
  >"$OUT/wine.log" 2>&1 &
PID=$!

# 3. Screenshot every INTERVAL s until the app exits (hard cap: budget + 60 s).
t=0; n=0
while kill -0 "$PID" 2>/dev/null && [ "$t" -lt $((BUDGET + 60)) ]; do
  sleep "$INTERVAL"; t=$((t + INTERVAL)); n=$((n + 1))
  import -window root "$OUT/shot_$(printf %03d "$n")_t${t}.png" 2>/dev/null || true
done
if kill -0 "$PID" 2>/dev/null; then echo "TIMEOUT: killing app" >&2; kill "$PID" 2>/dev/null || true; fi
wait "$PID" 2>/dev/null || true

# 4. Report.
if [ -s "$OUT/transcript.txt" ]; then
  echo "--- transcript ($OUT/transcript.txt) ---"; cat "$OUT/transcript.txt"; echo "--- end ---"
  exit 0
fi
echo "FAIL: transcript empty or missing" >&2; exit 1
