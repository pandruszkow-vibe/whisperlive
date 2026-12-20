# Testing: harness, history, results, and the real-Windows checklist

> Update 2026-12-20: one real-Windows machine (ThinkPad E595, Vega 8) has now been used for performance and Vulkan device checks; the rest of this file still describes Wine-only results unless stated.

Everything here ran under **Wine 9.0 on Ubuntu 24.04 in a 2-core cloud VM**. Read every result with that in mind.

## 1. Harness

| Item | Path in package | Notes |
|---|---|---|
| Wine env | `harness/wenv.sh` | `XDG_RUNTIME_DIR=/run/user/0 WINEPREFIX=/root/.wine DISPLAY=:99 WINEDEBUG=-all`; `W=/usr/lib/wine/wine64` |
| Dev build | `harness/build.sh` | hard-coded `/home/claude/...` paths |
| Smoke test | `harness/wine_smoke_test.sh` (same as repo `tools/`) | `EXE MODEL WAV LANGUAGE TRANSLATE BUDGET OUTDIR [SHOT_INTERVAL]`; refuses `:99` and `/root/.wine`; exit 0/1/2 |
| Smoke batches used | `harness/smoke-runall.sh`, `harness/smoke-run2.sh` | original batch scripts (paths hard-coded) |
| New matrix script | `scripts/smoke_all.sh` | portable version of the matrix |
| Audacity pipe client | `harness/pipe.py` | **unrelated**: leftover from the abandoned Audacity add-on |

In-app test hooks:
- `--wav <file>` replaces the capture device with a WAV reader. It goes through the same `Push` path and honours `Channel`.
- `--test-exit-after <s>` closes the app after that many seconds.
- `--test-out <file>` writes the full transcript as UTF-8 at `WM_DESTROY`.
- `--test-open-display` / `--test-open-prefill` open the respective dialog at startup.
- `--model` and `--no-prompt` persist to the registry on exit (CODE-REFERENCE gotcha 13), so use a throwaway prefix.

Writing non-ASCII registry values from a test script: `wine reg add` from a UTF-8 shell mangles Polish letters. Write a UTF-16LE `.reg` file (with BOM) and import it with `wine regedit /S file.reg`. Example in `TIMELINE.md` (2026-11-29 12:5x).

Screenshots: `import -window root out.png` on the Xvfb display. Menus were opened with `xdotool` (right-click on the window or the Wine systray). Wine substitutes Candara with another sans face: **no screenshot shows real Candara.**

## 2. Test inventory (what has been exercised at least once)

| Area | How | Result |
|---|---|---|
| Model load (tiny, tiny.en, small.en), multilingual detection | `--model`, Open dialog | OK |
| Bad model file | load a non-model `.bin` while one is loaded | Old model keeps running; status shows error (screenshot 18) |
| JFK sample, EN | `--wav wl/test.wav`, tiny.en / tiny / small.en | Clean transcript (outputs `test-data/outputs/wl/out*.txt`) |
| Real WASAPI path | Pulse virtual mic + `paplay` | Transcript matches the WAV run (`out_wasapi.txt`) |
| Compat EXE | `--wav` | Same transcript (`out_compat.txt`) |
| Vulkan EXE | lavapipe prefix | **Corrected 2026-12-20.** The earlier claim "Status shows GPU label; transcript OK" was wrong. By default ggml-vulkan ignores CPU-type Vulkan devices, so under Wine the EXE runs on CPU ("CPU (no usable Vulkan GPU found)"). With `GGML_VK_VISIBLE_DEVICES=0` lavapipe is selected ("GPU: llvmpipe") but the first encode took 33 s and failed (rc -6) and a longer run segfaulted. Only device selection is testable under Wine; Vulkan inference is not. |
| Channel select | multichannel WAV in `/root/.wine-chan` | Correct channel; out-of-range channel shows the error text |
| PL/DE/EN espeak, auto/explicit/translate | `smoke/runall.sh`, `run2.sh` | See §3 |
| Silence (s3/s15) | `--wav` | No hallucinated text after the gate + filters |
| Hallucination filter, char-loop collapse | Unit cases (scratch, not kept) + `pl_auto` loop output | `7.1.1.1…` loop seen before the filter (`smoke/out/pl_auto`); collapsed after |
| Lag guard | small.en on 2 cores; also temperature-fallback experiment | `!! TOO SLOW` shown; audio dropped as designed |
| Display: backgrounds, line limit, clean output, final-only, hover reveal, snap | screenshots 10–16 | OK under Wine; chroma bleed bug found and fixed |
| Tray menu, device menu, channel menu | screenshots 03, 06, 14, 17 | Renders; Explorer click semantics untested |
| Display dialog, prefill dialog | `--test-open-*` screenshots | Render OK; **colour picker, Esc, Tab order never exercised** |
| Custom wrap + centre alignment | one live run, yellow text, centred | Renders OK; no side-by-side comparison with the old wrap |
| Prefill effect | 2 runs with a PL prefill | Spelling steered ("mieszkam w Łodzi") |

## 3. Transcription results (tiny model unless noted; espeak voices are robotic, so accuracy numbers mean nothing)

### 3.1 First smoke matrix (`c369346`-era build; `smoke/out/`)

| Run | Lang setting | Output (first line) | Observation |
|---|---|---|---|
| `en_en` (tiny.en) | en | "Good morning, my name is Peter and I live in Edinburgh, but whenever is very bad today." | fine |
| `pl_pl` | pl | "Jędzobyl, namil Wam się doty i nieszkam w jeden budu. Po dodawień dzisiaj bardzo była." | Polish-ish garble (tiny + espeak) |
| `pl_auto` | auto | "Janie Doppel, amelwam 7.1.1.1.1…" | **auto misdetect + degenerate loop**; motivated `CollapseCharLoops` and the two-vote lock |
| `pl_auto2` | auto (after fixes) | "Jędzobyl, namil Wam się doty…" | OK after fixes |
| `pl_tr` | auto + translate | "Good job, we will meet you in the next video. Goodbye, goodbye, bye." | **translation with tiny is hallucination**: never use tiny for translation |
| `de_auto` | auto | "Good and tag, my name is Peter and I'm born in Edinburg…" | DE detected as EN; now irrelevant (DE removed) |

### 3.2 0a06af2 language matrix (12:5x on 2026-11-29; dev build, tiny)

| WAV | `pl` | `auto` (DetectPlEn) |
|---|---|---|
| `pl_sp` (5.8 s) | "W ten drob, mamy Wam się doty i mieszka mładyn bógu. Po drodach jemt dzisiaj bardzo była." | **"Welcome to www.milvam.com"** (classified EN: wrong + hallucination) |
| `pl_test` (19 s) | "Jan Jdobyl, namil Wam się doty i mieszka mładyn Bógu.pl. …" (2 lines) | same as `pl`: classified PL correctly |
| `en_sp` | "Wszystkie w tym, że nie ma" (forced PL on English audio: garbage, as expected) | "Good morning, my name is Peter, I'm not living here in Europe. …": classified EN correctly |

So 2 of the 3 auto cases were correct. The failure is the shortest Polish clip, where the first detection on about 1.2 s of audio dominates.

Note "Bógu.pl": the hallucination filter doesn't catch URL-ish suffixes. Backlog.

### 3.3 Prompt-conditioning A/B (before `c369346`)

- 24 runs total, with "Use previous text as context" on and off, over the EN/PL/JFK WAVs.
- Repetition loops occurred in **both** arms, so the prompt was not their cause.
- One run with the prompt on dropped the start of an utterance that repeated earlier wording; this never happened with it off.
- Decision: default off (ADR-0011). Sample small; told to the user.
- The raw per-run logs of this A/B were not preserved beyond what's in `test-data/outputs/`.

### 3.4 Temperature fallback experiment (before `68d1a33`)

- Setting: `temperature_inc = 0.4`.
- Step time roughly tripled on hard stretches.
- The backlog triggered the lag guard, and a whole utterance was dropped.
- Reverted to 0.0 (ADR-0010).

### 3.5 Prefill runs (0a06af2, explicit `pl`)

PrefillPl = "Dzień dobry, mamy wam do powiedzenia. Mieszkam w Łodzi, Wrocławiu." (imported as UTF-16 .reg)

| WAV | Output |
|---|---|
| `pl_sp` | "W tym dobry, mamy wam się do tym i mieszkam w Łodzi, Wodobna Jędziś Arzoław." |
| `pl_test` | "Jęd dobry, mamy wam się do tym i mieszka mładem w Łubu. Po dodaję dzisiaj bardzo mła." / "Jęd dobry, mamy wam się do dziennieszka młeden budu. Podoba jęd dzisiaj bardzo była." |

Reading:
- The prefill clearly pulls vocabulary: "Łodzi" appears and "dobry" is restored.
- It also injects words that weren't spoken ("Łodzi" replaced "Edynburgu").
- That is the expected double edge: **prefill must contain only genuinely expected vocabulary.**

## 3a. Test tooling added 2026-12-13..20

- **Docker image `whisperlive-env:24.04`**, built from `tools/docker/Dockerfile` (Ubuntu 24.04, MinGW-w64 posix, cmake, ninja, glslc, Vulkan headers, mesa lavapipe, wine 9, xvfb, xdotool, imagemagick, pulseaudio, espeak-ng, sox, ffmpeg). See ENVIRONMENT-REBUILD.md "Quickest route".
- **Wine must run as the host uid** (`docker run --user $(id -u):$(id -g)`, `XDG_RUNTIME_DIR=/tmp/xdg`, `HOME=/tmp/h`), otherwise Wine refuses a prefix owned by another uid. whisper.cpp v1.9.6 and the models sit outside the repo (the `whisperlive-work` directory in the lead's setup).
- **`tools/test/p0test.sh EXE display|prefill OUTDIR`**: dialog-exit regression. Opens a settings dialog, lets `--test-exit-after` destroy the window under it, and fails (exit 1, screenshot) if the process is still alive after 60 s. Paths overridable with `WL_WORK` and `WL_REPO`.
- **`tools/test/colourtest.sh EXE BG COLTEXT_DWORD OUTPNG`**: sets Background and ColText in the registry, runs `en_test.wav`, screenshots mid-run (colour-key check for 4d3b80c).
- **`--bench`** (890989f, 8d5bd85): `WhisperLive[-vulkan].exe --bench <wav> --model <ggml.bin> [--lang pl|en] [--cpu] [--no-flash-attn] [--threads N] [--out path]` times whisper passes per buffer length with Fast mode on and off; **`tools/run-bench.bat`** runs the thread-count, flash-attention and CPU-only series per medium/large model beside it. Runs before any UI or registry access.
- **Diagnostic logs** (e6546be): `%TEMP%\WhisperLive.log` (backend devices, status label, one line per decode pass, lag-guard drops; 4 MB cap) and `%TEMP%\WhisperLive-stderr.log` (ggml-vulkan device lines); tray menu "Open diagnostic log" (a21f800).
- **First real-Windows data (2026-12-20)** is summarised in KNOWN-ISSUES-AND-RISKS §3 risk 1.

## 4. Known test gaps (ordered by risk)

1. Anything on real Windows (see §6).
2. Real human speech, real Polish, real venue noise; models ≥ base.
3. Long sessions (hours): memory (`committed_` grows unbounded), GDI handle count, CPU drift, the 2000-char tail reflow (REVIEW #7).
4. Dialog interaction: colour picker, Esc/Enter/Tab, opening a dialog while the window is hidden, Exit while a dialog is open (REVIEW #1, #2, #9).
5. Device hot-plug on real hardware; Dante; default-device switching.
6. Keyers: vMix/OBS window capture of the layered window on green/black/transparent.
7. Vulkan on NVIDIA/AMD/Intel and hybrid laptops; first-run shader compile time.
8. MSVC compile.

## 5. Suggested automated tests to add (none exist in-repo)

- `tests/textfilter_test.cpp`: host-compiled (`g++`), no Windows needed. Covers `CollapseCharLoops` ("1000000" survives; "7.1-1-1-1-1-1" collapses; Polish multibyte units), `CollapseRepetition`, `IsHallucinationPhrase`.
- `WrapLines` is Windows-GDI-bound. Factor the wrap into a pure function taking a width callback, then host-test it: prefix stability, long words, `\n\n`, empty.
- A golden-transcript smoke under Wine with `tiny.en` + `jfk_test.wav`, asserting key words.
- A GitHub Actions `windows-latest` job: MSVC + MinGW build, then `--wav jfk_test.wav --test-exit-after 60 --test-out out.txt` with tiny.en, asserting non-empty output. That gives real Windows execution for the non-interactive path. The user has a GitHub org for agent use, but pushing needs his OK.

## 6. Real-Windows validation checklist (do this before any show)

On a Windows 10/11 x64 machine, with the `0a06af2` zips and a `ggml-base.bin` or `ggml-small.bin` (multilingual):

1. **Start:** run the EXE; SmartScreen → More info → Run anyway. Expect the Open dialog on first run → pick the model. Check the status shows `<model> · multilingual · CPU`.
2. **Font:** confirm the text is Candara Bold with an even black outline at 18 pt and at 48 pt. Look for gaps in the outline at large sizes (REVIEW #12).
3. **Tray:** one left click shows a hidden window and never hides it. Right click opens the menu once (not twice). Kill and restart `explorer.exe` → the icon comes back.
4. **Devices:** the Microphone menu lists real devices. Speak → the level bar moves → grey text, then white. Unplug a USB interface → "disconnected - retrying" → replug → it resumes within about 5 s. Change the Windows default mic → it follows within about 2 s while on "System default".
5. **Channel:** on a multichannel interface, choose Channel N carrying the voice → only that channel is transcribed. Choose a channel beyond the count → the error text appears.
6. **Languages:** Polish set explicitly → Polish text with correct diacritics. Auto with a real Polish speaker → status shows `pl` after a few seconds. English likewise.
7. **Prefill:** add speaker names in PL prefill → names spelled right. Then 30 s of silence → check the prefill is not echoed.
8. **Display dialog:** change font, colour (click through the picker), outline, alignment, line gap → Apply previews, Cancel reverts, OK persists across restart. Press Esc in the dialog → closes as Cancel.
9. **Dialog robustness:** with the Display dialog open, right-click the tray → choose Exit. With REVIEW #1 unfixed, expect a zombie process; check Task Manager.
10. **Backgrounds:** green and black → capture in OBS/vMix with a key → clean edges. Transparent → hover reveal → drag/resize.
11. **Snap to bottom:** on a projector at a different DPI scale than the laptop panel → snap → window fits; move it between monitors → text rescales (`WM_DPICHANGED`).
12. **Unplug the projector** → the window comes back on the remaining monitor.
13. **Performance:** note the "step" time for base/small on the target CPU; Vulkan EXE on the target GPU → status `GPU: …`, step time lower.
14. **Long run:** 1–2 h with speech → memory and GDI objects (Task Manager columns) stable; no freeze.
