# Rebuilding the development + test environment

## Quickest route (2026-12): Docker

The image mirrors §1 below (Ubuntu 24.04, MinGW-w64 posix, cmake, ninja, glslc, Vulkan headers, lavapipe, wine 9, xvfb, xdotool, imagemagick, pulseaudio, espeak-ng, sox, ffmpeg).

```bash
docker build -t whisperlive-env:24.04 tools/docker
# build (whisper.cpp v1.9.6 checkout in ../whisperlive-work/whisper.cpp; see CMakeLists.txt for the option names)
# variant flags: none = AVX2 (WhisperLive.exe); -DWL_AVX2=OFF = compat; -DWL_VULKAN=ON = Vulkan
docker run --rm -v "$PWD/..:/cr" -w /cr/whisperlive-work whisperlive-env:24.04 bash -c '
  git config --global --add safe.directory "*"
  cmake -S /cr/whisperlive -B cmbuild-vulkan -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=/cr/whisperlive/cmake/mingw-w64-x86_64.cmake \
    -DWHISPER_CPP_DIR=/cr/whisperlive-work/whisper.cpp -DWL_VULKAN=ON
  cmake --build cmbuild-vulkan -j"$(nproc)"
  x86_64-w64-mingw32-strip -o dist/WhisperLive-vulkan.exe cmbuild-vulkan/WhisperLive-vulkan.exe'
# the build runs as root in the container: chown the build dir and dist/ back to your uid afterwards
# run a test under Wine: as the HOST uid, with XDG_RUNTIME_DIR=/tmp/xdg and HOME=/tmp/h
docker run --rm -v "$PWD/..:/cr" --user $(id -u):$(id -g) -e WL_WORK=/cr/whisperlive-work -e WL_REPO=/cr/whisperlive \
  whisperlive-env:24.04 bash /cr/whisperlive/tools/test/p0test.sh /cr/whisperlive-work/cmbuild-avx2/WhisperLive.exe display /cr/whisperlive-work/out-p0
```

Wine refuses a prefix owned by another uid, hence `--user`. The scripts create `XDG_RUNTIME_DIR` and `HOME` themselves; Xvfb is started by the script on `:98`.

The original, from-scratch route follows unchanged.

The originating sandbox was a Claude cloud workspace with these properties:
- Ubuntu 24.04.5 LTS, x86-64, 2 vCPU, no GPU, root.
- Network through an allowlist: apt, pip, npm, GitHub and Hugging Face worked; arbitrary hosts were refused from the shell.

Everything below was read off that machine on 2026-12-13 (`dpkg -l`, `CMakeCache.txt`), not recalled. `scripts/setup_env.sh` automates it.

## 1. Packages (exact versions observed)

| Package | Version | Why |
|---|---|---|
| `g++-mingw-w64-x86-64-posix`, `gcc-mingw-w64-x86-64-posix` | 13.2.0-6ubuntu1+26.1 | Cross compilers (**posix** thread model: whisper/ggml need `std::thread`) |
| `binutils-mingw-w64-x86-64` | 2.41.90.20240122 | windres, strip, objdump |
| `mingw-w64-x86-64-dev`, `mingw-w64-common` | 11.0.1-3build1 | Headers. v11 lacks `THREAD_POWER_THROTTLING_STATE`, hence `cmake/mingw_compat.h` |
| `cmake` | 3.28.3 | ≥3.20 required |
| `ninja-build` | 1.11.1 | optional |
| `glslc` | 2023.8-1build1 | Vulkan shader compiler (too old for coopmat2/int-dot/bf16 shaders; those paths are off) |
| `libvulkan-dev`, `libvulkan1`, `libvulkan-volk-dev` | 1.3.275.0 | Vulkan headers (only `vulkan/`, `vk_video/` and `spirv/` dirs are used) |
| `spirv-headers` | 1.6.1+1.4.309.0 | SPIR-V headers for ggml-vulkan |
| a native `gcc`/`g++` | (Ubuntu default) | builds ggml's host tool `vulkan-shaders-gen` |
| `wine`, `wine64` | 9.0~repack-4build3 | Running the EXEs |
| `xvfb` | 21.1.12 | Headless X for Wine |
| `xdotool` | 1:3.20160805 | Clicking menus/tray in Wine during UI tests |
| `imagemagick` | 6.9.12.98 | `import -window root` screenshots, montage |
| `pulseaudio`, `pulseaudio-utils` | 16.1 | Fake microphone for the real WASAPI path under Wine |
| `mesa-vulkan-drivers` | 25.2.8 | lavapipe (software Vulkan) so the Vulkan EXE finds a "GPU" under Wine |
| `espeak-ng` (+data) | 1.51 | Synthetic PL/DE/EN test speech |
| `sox` | 14.4.2 | WAV conversion, `soxi` |
| `ffmpeg` | 6.1.1 | Misc audio conversion |
| `zip` | 3.0 | Packaging |

## 2. whisper.cpp

- `git clone https://github.com/ggml-org/whisper.cpp && git -C whisper.cpp checkout v1.9.6`. The pinned commit is `96ec4d9823e9d0211944172da35f9f29134af990` (2026-11-23 +0100).
- **Unmodified.** `git status` was clean.
- Alternative: leave `WHISPER_CPP_DIR` empty and let CMake FetchContent fetch v1.9.6 (needs GitHub access at configure time).

## 3. Build directories (as configured originally)

All three are configured with:

```sh
cmake -S whisperlive -B cmbuild-<v> -DCMAKE_TOOLCHAIN_FILE=whisperlive/cmake/mingw-w64-x86_64.cmake \
      -DCMAKE_BUILD_TYPE=Release -DWHISPER_CPP_DIR=$PWD/whisper.cpp <variant flags>
cmake --build cmbuild-<v> -j2
```

The `<variant flags>` differ per build:

| Dir | Variant flags | Output | Resulting GGML flags (from CMakeCache) |
|---|---|---|---|
| `cmbuild-avx2` | *(none; defaults)* | `WhisperLive.exe` | AVX, AVX2, FMA, F16C, BMI2, SSE42 = ON; VULKAN = OFF |
| `cmbuild-compat` | `-DWL_AVX2=OFF` | `WhisperLive-compat.exe` | AVX…BMI2 = OFF, SSE42 = ON |
| `cmbuild-vulkan` | `-DWL_VULKAN=ON` | `WhisperLive-vulkan.exe` | as avx2 + `GGML_VULKAN=ON`, `WL_VULKAN_HEADERS_SRC=/usr/include` |

In all three, `GGML_NATIVE=OFF` and `BUILD_SHARED_LIBS=OFF`. CMake forces `GGML_OPENMP=OFF`.

A full CMake build from clean takes about 10–15 min on 2 cores for the CPU variants and longer for Vulkan, because of shader generation. Incremental rebuilds after app-source edits take about 1 min.

### Quick dev build (`harness/build.sh`)

This compiles only our sources against prebuilt static libs in `/home/claude/wbuild`. Those libs come from whisper.cpp configured directly, with:
- the same toolchain file;
- `CMAKE_C_FLAGS=-include …/mingw_compat.h` (and the same for CXX);
- `GGML_AVX2=ON`, `GGML_NATIVE=OFF`, `GGML_OPENMP=OFF`, `BUILD_SHARED_LIBS=OFF`, `WHISPER_BUILD_EXAMPLES=OFF`, Release.

Output: `/home/claude/wl/dev/WhisperLive.exe` (unstripped, about 5.7 MB). **When you add a source file, add it to both `CMakeLists.txt` and `harness/build.sh`.** That was done for `src/dialogs.cpp`.

## 4. Wine / X / audio

```sh
mkdir -p /run/user/0                       # REQUIRED: without it Wine aborts with "free(): invalid pointer"
export XDG_RUNTIME_DIR=/run/user/0 WINEDEBUG=-all
export WINEPREFIX=/root/.wine DISPLAY=:99  # dev session (harness/wenv.sh)
Xvfb :99 -screen 0 1280x720x24 &           # smoke script uses :98 + /root/.wine-smoke
W=/usr/lib/wine/wine64                     # call wine64 directly
wineboot -u                                # first time per prefix
```

Prefixes that existed originally:
- `/root/.wine`: dev;
- `/root/.wine-smoke`: smoke script;
- `/root/.wine-chan`: channel-select tests;
- `/root/.wine-vk`: Vulkan/lavapipe tests.

Fake microphone for the real WASAPI path. These commands are reconstructed; the exact originals were not preserved.

```sh
pulseaudio --start --exit-idle-time=-1
pactl load-module module-null-sink sink_name=vspk sink_properties=device.description=VirtualSpeaker
pactl load-module module-virtual-source source_name=vmic master=vspk.monitor source_properties=device.description=VirtualMic
pactl set-default-source vmic
paplay -d vspk test-data/wav/en_test.wav   # while WhisperLive is capturing "System default"
```

Wine's `winepulse.drv` exposes the Pulse sources as WASAPI capture endpoints. The Microphone menu then lists them (screenshot `06-real-device-menu.png`).

Vulkan under Wine uses the host Vulkan ICD, and with `mesa-vulkan-drivers` that is lavapipe. `vulkaninfo` (from `vulkan-tools`, if installed) confirms it.

## 5. Models (not in the package: 600+ MB)

Source: <https://huggingface.co/ggerganov/whisper.cpp/tree/main> (`resolve/main/<file>`).

| File | Bytes | SHA-256 (as downloaded 2026-11-29) | Used for |
|---|---|---|---|
| `ggml-tiny.bin` | 77,691,713 | `be07e048e1e599ad46341c8d2a135645097a538221678b7acdd1b1919c6e1b21` | Multilingual tests (PL/DE/EN, auto, translate) |
| `ggml-tiny.en.bin` | 77,704,715 | `921e4cf8686fdd993dcd081a5da5b6c365bfde1162e72b08d75ac75289920b1f` | English tests |
| `ggml-small.en.bin` | 487,614,201 | `c6138d6d58ecc8322097e0f987c32f1be8bb0a18532a3f88f734d1bbf9c41e5d` | Slow-model / lag-guard tests |
| `ggml-silero-v5.1.2.bin` | 885,098 | `29940d98d42b91fbd05ce489f3ecf7c72f0a42f027e4875919a28fb4c04ea2cf` | Downloaded for VAD; **unused** (from `ggml-org/whisper-vad`) |

For meaningful Polish quality you need at least `ggml-base.bin` and realistically `ggml-small.bin`/`ggml-medium.bin`. **Every Polish result in this package used tiny + espeak robot voice** and says nothing about real-world Polish accuracy.

## 6. Test audio

All in `test-data/wav/`:
- `*_raw.wav`: espeak-ng output, 22.05 kHz mono.
- `*_sp.wav`: the same converted to 16 kHz mono.
- `*_test.wav`: about 17–19 s, 16 kHz, the sentence repeated with silences between (exercises silence commits and paragraph breaks).
- `s15.wav`, `s3.wav`: 1.5 s and 3 s of silence (hallucination tests).
- `jfk_test.wav`: 28 s; the whisper.cpp JFK sample twice (originally `/home/claude/wl/test.wav`).

The espeak source sentences were not saved. Judging from the transcripts, they were:
- PL: "Dzień dobry, nazywam się Piotr i mieszkam w Edynburgu. Pogoda jest dzisiaj bardzo ładna."
- EN: "Good morning, my name is Peter and I live in Edinburgh. The weather is very nice today."
- DE: the German equivalent.

`scripts/make_test_wavs.sh` regenerates similar files. Use the shipped WAVs for comparability.
