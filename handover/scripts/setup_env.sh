#!/usr/bin/env bash
# Rebuild the WhisperLive cross-build + Wine test environment on Ubuntu 24.04 (x86-64).
# Usage: bash setup_env.sh [WORKDIR]   (default WORKDIR=$HOME/wl-work)
# Expects to be run from the unpacked handover package (uses ../repo/whisperlive.bundle).
# Author: Opus 5.5. Idempotent-ish: re-running skips finished steps.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
PKG=$(cd "$HERE/.." && pwd)
WORK=${1:-$HOME/wl-work}
SUDO=; [ "$(id -u)" -ne 0 ] && SUDO=sudo
mkdir -p "$WORK"; cd "$WORK"

echo "== apt packages"
$SUDO apt-get update -qq
$SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y -qq \
  build-essential git cmake ninja-build zip unzip \
  g++-mingw-w64-x86-64-posix gcc-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 mingw-w64-x86-64-dev \
  glslc libvulkan-dev spirv-headers mesa-vulkan-drivers \
  wine wine64 xvfb xdotool imagemagick pulseaudio pulseaudio-utils espeak-ng sox ffmpeg

echo "== repo"
[ -d whisperlive ] || git clone "$PKG/repo/whisperlive.bundle" whisperlive
git -C whisperlive log --oneline | head -3

echo "== whisper.cpp v1.9.6"
if [ ! -d whisper.cpp ]; then
  git clone --branch v1.9.6 --depth 1 https://github.com/ggml-org/whisper.cpp whisper.cpp
fi
git -C whisper.cpp rev-parse HEAD   # expect 96ec4d9823e9d0211944172da35f9f29134af990

TC="$WORK/whisperlive/cmake/mingw-w64-x86_64.cmake"
build() { # dir, extra flags...
  local d=$1; shift
  [ -f "$d/CMakeCache.txt" ] || cmake -S whisperlive -B "$d" -DCMAKE_TOOLCHAIN_FILE="$TC" \
      -DCMAKE_BUILD_TYPE=Release -DWHISPER_CPP_DIR="$WORK/whisper.cpp" "$@"
  cmake --build "$d" -j"$(nproc)"
}
echo "== builds (AVX2, compat, Vulkan) - Vulkan takes longest"
build cmbuild-avx2
build cmbuild-compat -DWL_AVX2=OFF
if [ "${SKIP_VULKAN:-0}" != 1 ]; then build cmbuild-vulkan -DWL_VULKAN=ON; fi
ls -la cmbuild-*/WhisperLive*.exe

echo "== Wine prefix"
$SUDO mkdir -p /run/user/$(id -u); $SUDO chown "$(id -u)" /run/user/$(id -u) || true
export XDG_RUNTIME_DIR=/run/user/$(id -u) WINEDEBUG=-all WINEPREFIX=${WINEPREFIX:-$HOME/.wine-smoke}
pgrep -f "Xvfb :98" >/dev/null || (Xvfb :98 -screen 0 1280x720x24 >/dev/null 2>&1 &)
sleep 2; DISPLAY=:98 wineboot -u >/dev/null 2>&1 || true

echo "== models (tiny + tiny.en, ~155 MB)"
mkdir -p models
for m in tiny tiny.en; do
  [ -f models/ggml-$m.bin ] || curl -fL -o models/ggml-$m.bin \
    "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-$m.bin"
done
sha256sum models/*.bin

cat <<EOF

Done. Smoke test example:
  SMOKE_DISPLAY=:98 SMOKE_PREFIX=$WINEPREFIX $PKG/harness/wine_smoke_test.sh \\
    $WORK/cmbuild-avx2/WhisperLive.exe $WORK/models/ggml-tiny.en.bin $PKG/test-data/wav/en_test.wav en 0 40 $WORK/out/en 5
EOF
