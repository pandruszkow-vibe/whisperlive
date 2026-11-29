# WhisperLive

A single-EXE Windows overlay that shows a live transcript of a microphone, using [whisper.cpp](https://github.com/ggml-org/whisper.cpp) running on the CPU. No installer, no runtime DLLs, no network access, no IPC. Transcription is entirely local.

- Always-on-top, borderless window showing the transcript as white, black-outlined text (Candara Bold). Adjustable opacity; optional transparent "subtitle" mode where only the text is visible.
- Microphone and model are picked from a tray-icon menu (model via the standard Open File dialog).
- Settings are stored in the registry under `HKCU\Software\WhisperLive`.

Author: Opus 5.5. Licence: MIT (see `LICENSE`). whisper.cpp is pinned to v1.9.6 (MIT).

## Screenshots

All screenshots were taken under Wine, so the font shown is Wine's substitute for Candara, not Candara itself. On Windows the glyph shapes differ.

![Outlined text, transparent subtitle mode](shots/10-outline-transparent-subtitle-mode.png)
Transparent background (subtitle style): only the outlined text, status line and level bar are visible.

![Outlined text on the dark background](shots/11-outline-dark-background.png)
Default dark background with the same outlined text.

![Transparent mode, hover reveal](shots/13-transparent-hover-reveal.png)
Transparent mode with the pointer over the text: the dark background is revealed so the window can be moved or resized.

![Live sequence](shots/04-live-sequence.png)
Live sequence: tentative (grey) text turning into committed (white) text.

![Real device menu](shots/06-real-device-menu.png)
Microphone submenu listing real capture devices.

![First-run open dialog](shots/07-first-run-open-dialog.png)
First run with no model configured: the Open File dialog.

![Tray menu, microphones](shots/03-tray-menu-microphones.png)
Tray menu with the Microphone submenu open.

## Requirements

- Windows 10 or 11, x64.
- A ggml-format Whisper model file (`ggml-*.bin`). Get one from <https://huggingface.co/ggerganov/whisper.cpp>.
- A capture device (anything WASAPI lists).

### Choosing a model

Speed depends entirely on your CPU; these are rough guides, not measurements.

| Model | Notes |
|---|---|
| `ggml-tiny*.bin`, `ggml-base*.bin` | Real time on most CPUs. Lowest accuracy. `base.en` is a sensible start for English. |
| `ggml-small*.bin`, `ggml-small-q5_1.bin` | Better accuracy; needs a reasonably modern multi-core CPU to keep up. |
| `ggml-large-v3-turbo-q5_0.bin` | Much better accuracy than small; only viable live on fast CPUs. Try it, fall back if the text lags. |
| `medium`, `large-v3` | Generally too slow for live use on CPU. |

- `.en` variants (English only) are smaller/faster and a bit more accurate for English than the multilingual model of the same size. Use multilingual models for any other language, auto-detect, or Translate.
- `q5_0`/`q5_1`/`q8_0` are quantised: smaller files and less memory, usually similar speed, slight accuracy cost.
- If the text falls behind speech, switch to a smaller model or turn on Fast mode.

### Which EXE

- `WhisperLive.exe`: requires a CPU with AVX2, FMA, F16C and BMI2 (Intel Haswell / AMD Excavator-Zen and newer, roughly 2013-2015 onward). Use this if unsure; it is much faster.
- `WhisperLive-compat.exe`: SSE4.2 only, for older CPUs or VMs that hide AVX. Noticeably slower; stick to tiny/base.

If the AVX2 build crashes at start with an illegal-instruction error, use the compat build.

## Usage

On first run with no model configured, the Open File dialog appears. Afterwards the app lives in the tray.

Tray icon: left click shows/hides the window; right click opens the menu. The tooltip shows the model name (or "loading model" / "no model loaded") and the microphone status. The icon colour shows idle (grey) / live (red) / busy (amber, loading model). Explorer sends both the legacy mouse message and the V4 notification for one click; a repeat of the same kind within 400 ms is ignored. The icon is re-added if Explorer restarts.

Tray menu:

- Microphone: system default or a specific capture device (the list is rebuilt each time the menu opens). "System default" follows Windows: every 2 s the app compares the current default capture device with the one in use and restarts capture if it changed, or if capture is not running (this is also the retry when the device disappeared). An explicitly chosen device is never switched automatically; if it is unplugged the status line says "Microphone disconnected - pick another" and capture stays stopped.
- Load model...: choose a `ggml-*.bin`.
- Language: auto-detect or a fixed language (English, Polish, German, French, Spanish, Italian, Portuguese, Dutch, Ukrainian, Russian, Czech, Swedish, Turkish, Arabic, Hindi, Japanese, Korean, Chinese). Disabled for `.en` models.
- Translate to English (multilingual models only).
- Fast mode: shrinks the encoder context to the audio actually buffered. Lower latency and CPU use, less accurate.
- Opacity: 100 to 50 % (default 90).
- Transparent background (subtitle style): see below.
- Larger text / Smaller text.
- Hide window / Show window.
- Copy transcript, Save transcript..., Clear transcript.
- Exit.

Window and keys:

- Drag anywhere in the window to move it; drag the edges (7 px, DPI-scaled) or corners to resize. Position and size are remembered.
- Ctrl + mouse wheel: font size.
- Esc: hide the window (the app keeps running; use the tray to show it again).
- Ctrl+C: copy the transcript. Ctrl+S: save it as a UTF-8 text file.
- A thin bar at the top of the window shows the input level; a small status line below it shows capture state, model, language, step time and buffer length.

### Text rendering and transparent mode

- Transcript font: Candara Bold, greyscale anti-aliasing (ClearType fringes look wrong next to a black outline). If Candara is missing GDI substitutes a similar face. The status line is Segoe UI 9 pt.
- Committed text is white; tentative text is light grey. Both have a black outline, drawn by stamping the text at offsets on rings around the position (radius about 7.5 % of the line height, at least 2 px) and then drawing the fill on top.
- "Transparent background (subtitle style)" turns the window into a colour-keyed layered window (key colour RGB(0,0,1)). The background becomes fully transparent, so only the outlined text, the status line (outlined in this mode only) and the level bar are visible. Opacity still applies. The choice is saved as `TransparentBg`.
- Hover to reveal: pixels matching the colour key are click-through, so the window can only be entered over visible pixels (text, status line, level bar). When the pointer moves over one of them (`WM_NCMOUSEMOVE`), the window drops the colour key and paints the dark background, so the whole window can be dragged (anywhere) and resized (edges and corners). When the pointer leaves (`WM_NCMOUSELEAVE`), the transparent background returns. It stays revealed during a drag or resize and the cursor position is re-checked when that ends. Toggling the menu option resets the reveal state. Checked under Wine; the same code path is used on Windows.
- Painting: when only the 3 px level bar is dirty (the 10 Hz level timer), the outlined transcript is not redrawn.

## How live text is committed

Source: header comment of `src/transcriber.cpp`.

Incoming audio (16 kHz mono) accumulates in a pending buffer. Roughly every 0.6 s of new audio, the whole pending buffer is re-transcribed and shown as tentative text. Text becomes final when:

- speech is followed by at least 0.8 s of silence: everything is committed and the buffer is cleared (the final pass sees only about 0.2 s of that trailing silence, see below);
- the buffer exceeds 12 s and holds at least 2 segments: all but the last segment are committed;
- the buffer exceeds 25 s (Whisper's window is 30 s): everything is committed.

Extra rules, all in `src/transcriber.cpp`:

- Paragraph break: after a silence commit, if the pause until the next speech (or the continued silence) reaches 2 s, a newline is committed. The pause is measured in audio samples, not wall-clock time.
- Trailing silence is trimmed to about 0.2 s before the final pass of an utterance (never below 1.2 s of audio in total); long silent tails make Whisper invent text such as "Thank you.".
- A lone click or pop (fewer than 0.2 s of voiced frames) followed by at least 0.8 s of silence is discarded without running Whisper.
- Auto language: whisper.cpp runs a separate language-detection encoder pass on every call in auto mode. Instead, the language is taken from the first step that has at least 2 s of audio and reused for the rest of the utterance. It is forgotten at the next commit, on microphone restart, and when language or translate changes. Steps before the 2 s mark still use auto-detect.
- Fast mode limits the encoder context to the buffered audio (plus 128 units of 20 ms), capped at 1500.

A simple adaptive energy gate (noise floor falls fast, rises about 5 % per second) keeps pure silence away from Whisper. Whisper annotations such as `[BLANK_AUDIO]`, `(music)`, `*applause*` and note symbols are dropped, and the tail of the committed text is passed back as a prompt for continuity.

## Settings

Registry key `HKCU\Software\WhisperLive`, written on every change and at exit. Values:

| Value | Type | Meaning / default |
|---|---|---|
| `ModelPath` | REG_SZ | Model file. |
| `DeviceId` | REG_SZ | WASAPI endpoint ID; empty = system default. |
| `Language` | REG_SZ | `auto` or a code from the Language menu (`en`, `pl`, ...). Default `auto`. |
| `Translate` | REG_DWORD | 0/1, default 0. |
| `Fast` | REG_DWORD | 0/1, default 0. |
| `FontPt` | REG_DWORD | Transcript size in points, clamped 8-96, default 18. |
| `Opacity` | REG_DWORD | Percent, clamped 30-100, default 90 (menu offers 100-50). |
| `TransparentBg` | REG_DWORD | 0/1, default 0. |
| `Visible` | REG_DWORD | Window shown at start, default 1. |
| `HasRect`, `Left`, `Top`, `Right`, `Bottom` | REG_DWORD | Saved window rectangle (used only if it intersects a monitor). |

Delete the key to reset. Nothing else is written; no files are created except transcripts you save.

## Command line

| Flag | Purpose |
|---|---|
| `--model <path>` | Use this model file for this run (overrides the saved one). |
| `--wav <file>` | Testing aid: use a WAV file as the audio source instead of a microphone. |
| `--test-exit-after <sec>` | Testing aid: exit after this many seconds. |
| `--test-out <file>` | Testing aid: on exit write the full transcript to this UTF-8 file. |

## Building

Targets: MSVC, MinGW-w64. Needs CMake 3.20+ and Git (unless you point at a whisper.cpp checkout). The app is a static executable that imports only system DLLs.

CMake options:

- `WL_AVX2` (default ON): ON builds with AVX/AVX2/FMA/F16C/BMI2 into `WhisperLive.exe`; OFF builds an SSE4.2-only `WhisperLive-compat.exe`.
- `WHISPER_CPP_DIR`: path to an existing whisper.cpp checkout. If empty, v1.9.6 is fetched from GitHub with FetchContent.

whisper.cpp is built as a static CPU-only library (OpenMP off, native tuning off, examples/tests/server off).

### Linux cross-compile (MinGW-w64)

```sh
sudo apt install cmake ninja-build g++-mingw-w64-x86-64-posix
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
# compat variant
cmake -S . -B build-compat -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release -DWL_AVX2=OFF
cmake --build build-compat -j
```

`cmake/mingw_compat.h` is force-included (`-include`) into every C and C++ file, whisper/ggml included, for MinGW builds only. Ubuntu 24.04's mingw-w64 headers (v11) lack `THREAD_POWER_THROTTLING_STATE`, which ggml-cpu uses on Windows; the shim defines it. It does nothing on newer headers or on MSVC.

### Native Windows

Visual Studio 2022 (x64 Native Tools prompt):

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The static CRT (`/MT`) is selected automatically, so no VC++ redistributable is needed.

MSYS2 UCRT64 (`pacman -S mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}`):

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Testing

`tools/wine_smoke_test.sh` runs the Windows EXE under Wine with a WAV file as the audio source and checks that a transcript comes out.

```sh
tools/wine_smoke_test.sh EXE MODEL WAV LANGUAGE TRANSLATE BUDGET_SECONDS OUTDIR [SHOT_INTERVAL]
```

- `LANGUAGE`: `auto`, `pl`, `de`, `en`, ... (written to `HKCU\Software\WhisperLive\Language`). `TRANSLATE`: 0 or 1 (`Translate`).
- It starts the app with `--model`, `--wav`, `--test-exit-after BUDGET_SECONDS` and `--test-out OUTDIR/transcript.txt`, and takes an X screenshot of the root window every `SHOT_INTERVAL` seconds (default 5) until the app exits; hard cap is budget + 60 s, after which the app is killed.
- Outputs in `OUTDIR`: `transcript.txt`, `wine.log`, `shot_NNN_tT.png`. Old `transcript.txt` and `shot_*.png` there are deleted first.
- Exit status: 0 non-empty transcript (also printed), 1 empty or missing transcript, 2 usage or setup error (missing file, protected display/prefix).
- Environment: `SMOKE_DISPLAY` (default `:98`; a running Xvfb is required there), `SMOKE_PREFIX` (default `/root/.wine-smoke`), `WINE` (default `/usr/lib/wine/wine64`). The script refuses display `:99` and prefix `/root/.wine`. ImageMagick `import` is needed for screenshots.
- It does not test the tray, microphone capture or the transparent mode; Wine's font substitution applies to the screenshots.

## Limitations

- CPU only. This build has no GPU backend (no CUDA/Vulkan/Metal); larger models will not keep up live.
- No speaker diarisation; output is one stream of text.
- Whisper hallucinates on noise, music and near-silence (typically "Thank you." or repeated phrases). The energy gate is simple and adaptive: it can clip very quiet speech or pass loud non-speech. Trailing-silence trimming and the lone-click discard reduce this but do not remove it. There is no neural VAD.
- Re-transcribing the pending buffer repeatedly means tentative text can change until committed, and committed text is not revised.
- Audio capture asks WASAPI for 16 kHz mono through `AUTOCONVERTPCM` so Windows does the conversion. If a device rejects that, the app falls back to the device mix format and downmixes/resamples itself with a simple resampler, which is lower quality.
- Windows 10/11 x64 only. No installer, no auto-start, no portable-settings mode (registry only).
