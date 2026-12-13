# WhisperLive: master handover

Status date: 2026-12-13. HEAD: `0a06af2` "Prefill per language, display settings dialog, Polish/English only" (2026-11-29 12:56 UTC).
Previous published build: `c369346`. Repo has 12 commits, all on `master`, never pushed anywhere (no remote).

---

## 1. Mission and scope

### 1.1 The user's words (verbatim, chronological; full list in `docs/TIMELINE.md`)

> "a Win32 application that shows an always on top window with the whisper.cpp live transcript of text coming in through a particular microphone input (from tray icon selector). No IPC - single EXE. Assume whisper model is provided by user and given via Open file dialog."

> "Font Candara white with black outline."

> "This is meant to run on an AV desk for roughly subtitling and optionally to-English translating a live speaker."

> "Add configurable prefill, configurable output display, constrain the languages to Polish and English. Then, continue working."

### 1.2 Derived requirements (my reading; none contradicted by the user so far)

| # | Requirement | Source | Status |
|---|---|---|---|
| R1 | Native Win32, single EXE, no IPC, no helper processes | user | Done (static EXE, imports only system DLLs) |
| R2 | Always-on-top window showing a live transcript | user | Done |
| R3 | Input chosen from a tray icon menu: a "particular microphone input" | user | Done: device + per-channel (1..64) or mix |
| R4 | Model provided by user via Open File dialog | user | Done; also `--model` CLI and registry persistence |
| R5 | Candara, white, black outline | user | Done as default; now user-configurable (font/colours/outline) |
| R6 | AV-desk suitability: projector or keyer output, robust during a show | user (context) | Done in software: backgrounds (dark/black/chroma green/transparent), clean output, roll-up lines, final-text-only, snap-to-bottom, show-safety rules. **Never verified on real Windows / real keyers.** |
| R7 | Optional translation to English | user | Done (whisper `translate`); quality depends heavily on the model (see README model table) |
| R8 | Configurable prefill | user | Done: separate EN and PL texts → whisper `initial_prompt` |
| R9 | Configurable output display | user | Done: dialog with live preview |
| R10 | Languages constrained to Polish and English | user | Done: menu + registry validation + `DetectPlEn` |
| R11 | Periodic screenshots shown to user while working | user (process) | Standing practice: send PNGs with `SendUserFile` |
| R12 | Use Sonnet subagents in parallel | user (process) | Standing practice (see `context/USER-PROFILE-AND-RULES.md`) |
| R13 | Test EXE published as a (public) artifact page | user (process) | Done for `c369346`; `0a06af2` not yet uploaded to the page |

### 1.3 Explicit non-goals / out of scope (so far)

- Bundled models or model download: the user said to assume the model is provided.
- Installer, auto-start, code signing. Not requested. Unsigned EXEs trigger SmartScreen.
- Diarisation, speaker labels, SRT/WebVTT output, network output (NDI, SRT, HTTP). Not requested. Candidates for the backlog, but ask first.
- Languages other than PL/EN: explicitly removed on 2026-11-29.
- The original request, "Create an Audacity add on for whisper.cpp", was **abandoned** by the user ("Never mind"). Leftovers: `/home/claude/aud` (Audacity source checkout), `dl/aud37.AppImage`, `dl/aud40.AppImage`, `harness/pipe.py` (mod-script-pipe client). Not part of this project. Running the AppImage was blocked by the permission guard and was never worked around.

---

## 2. Current state (as of `0a06af2`)

### 2.1 Feature inventory

**Window / display**
- Borderless `WS_POPUP`, `WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED`. Drag anywhere to move; 7 px DPI-scaled edges to resize; rect persisted.
- Backgrounds: Dark grey RGB(18,18,22) (only one where Opacity 50–100 % applies), Black, Chroma green #00B140 = RGB(0,177,64), Transparent. Transparent uses a colour key RGB(0,0,1) and reveals the dark background while the pointer is over visible pixels, so the window can be moved.
- Keyed backgrounds are forced to 100 % alpha, so a downstream keyer never sees blended key colour.
- Caption text:
  - The default is Candara Bold 18 pt, white final text, light-grey (175,175,182) draft text, black outline at 8 % of line height. Greyscale AA.
  - As of `0a06af2` font, size, bold, all three colours, outline %, alignment (L/C/R) and extra line gap are configurable in "Display → Font, colours, outline, alignment…", with Apply/Reset/OK/Cancel and live preview.
- Outline: stamped by drawing the text at offsets on rings (8 or 16 steps per ring), then the fill.
- Since `0a06af2`, own greedy word wrap (`WrapLines`) + `TextOutW` per line segment. It replaces `DrawTextW(DT_WORDBREAK)` so alignment works with the two-tone final/draft split.
- Lines shown: Fill window, or 1–4 roll-up lines (bottom aligned). Clip inset by outline width to stop the hidden line's descender outlines bleeding in.
- Clean output: hides status line + 3 px level meter. Final text only: hides draft.
- Snap to bottom of this monitor: sizes the window to work-area width minus margins, height for N lines.
- Status line (Segoe UI 9 pt): `● <capture state> · <model> · <lang>[→en] · step X s · buffer Y s · <backend>`, plus warnings (`!! TOO SLOW…` for 30 s, model-load failure for 60 s).

**Tray / menu**
- Grey/red/amber microphone icon drawn at run time (`src/icon.cpp`), tooltip with model + capture state, re-added on `TaskbarCreated`.
- Menu items:
  - header, Microphone (system default + device list), Input channel (mix / 1..64, columns of 16), Load model…;
  - Language (Auto (Polish / English), English, Polish (Polski); greyed for `.en` models), Translate to English, Fast mode, Use previous text as context, Prefill (initial prompt)…;
  - Display submenu (Background, Lines shown, Opacity, Clean output, Final text only, Font/colours/outline/alignment…, Larger/Smaller text, Snap to bottom), Hide/Show window;
  - Copy / Save / Clear transcript, Exit.
- Left click on the tray icon only ever **shows** the window. A duplicate-event filter (400 ms) handles Explorer sending both the legacy and the V4 notification.
- Keys: Ctrl+C copy, Ctrl+S save, Ctrl+Wheel font size. **No Esc.**

**Audio**
- WASAPI shared-mode, event-driven capture on its own thread.
  - Preferred path: `AUTOCONVERTPCM | SRC_DEFAULT_QUALITY` to 16 kHz mono float.
  - Fallback path: device mix format → downmix (or single channel) → RBJ biquad low-pass ×2 (4th order) → linear resampler.
  - Single-channel capture always uses the fallback path.
  - Mix-all is scaled by 1/sqrt(N).
- Choosing a channel the device doesn't have fails visibly ("Channel N not on <device> (has M)"); it never silently mixes.
- Stall detection: no packets for 4 s → failure → retry.
- Retry policy: an explicit device is retried every 5 s. "System default" checks every 2 s, follows a default change, and retries a failing default at most every 10 s.
- `--wav <file>` test source replaces the device (honours `Channel`).
- Level meter fed from capture.

**Transcription** (worker thread in `src/transcriber.cpp`; see ADR-0007 and `docs/CODE-REFERENCE.md` for exact numbers)
- Pending-buffer re-transcription about every 0.6 s of new audio → tentative text.
- Commit rules:
  - ≥0.8 s trailing silence after speech → commit everything;
  - >8 s with ≥2 segments → commit all but the last segment;
  - ≥25 s → commit everything.
- Paragraph break (`\n`) when a pause is ≥2 s, measured in audio samples.
- Trailing silence trimmed to ~0.2 s before the final pass, never below 1.2 s total. A lone click (<0.2 s voiced, then ≥0.8 s silence) is discarded without running whisper.
- Adaptive energy gate in 100 ms blocks:
  - floor `nf = rms<nf ? 0.7nf+0.3rms : nf*1.005`, clamped to [1e-5, 0.05];
  - voice threshold `max(3*nf, 0.0025)`.
- Whisper params:
  - greedy, `no_context = true`, `suppress_blank`, `suppress_nst`, `temperature_inc = 0`, `n_threads = clamp(hw-1, 1, 8)`;
  - `audio_ctx` shrunk in Fast mode;
  - `initial_prompt` = prefill for the run language (+ the committed-text tail if "Use previous text as context" is on).
- Language:
  - multilingual model + `pl` → pl; `en` → en; `auto` → run `DetectPlEn` (mel + `whisper_lang_auto_detect`, compare the two probabilities) on every pass until two consecutive detections agree, the later on ≥3 s of audio. The result is locked until the next commit.
  - English-only model → always `en`.
- Filters (`src/textfilter.h`):
  - drop `[BLANK_AUDIO]`/`(music)`/`*…*`/♪, and segments with no-speech probability ≥0.6;
  - stock hallucination phrases are dropped only when the audio under them is quiet (RMS < 1.5×voiceThr) or no-speech probability >0.3;
  - repetition collapse (1–4-word phrase ×4+);
  - char-loop collapse (2–8-byte unit ×6+, single byte ×12+).
- Lag guard: >8 s queued → keep the last 2 s, clear the working buffer, show `!! TOO SLOW` for 30 s. Audio during model load is discarded and not counted.
- Model load is asynchronous. A failed load keeps the old model (status shows the error for 60 s). The backend label shows `GPU: <desc>` or `CPU`.

**Settings**: registry `HKCU\Software\WhisperLive`, full table in the repo README and `docs/CODE-REFERENCE.md`. Values new in `0a06af2`: `FontName`, `FontBold`, `ColText`, `ColDraft`, `ColOutline`, `OutlinePct`, `Align`, `LineGapPct`, `PrefillEn`, `PrefillPl`; `FontPt` clamp is now 8–160.

**CLI**: `--model`, `--wav`, `--test-exit-after`, `--test-out`, `--no-prompt`, `--test-open-display`, `--test-open-prefill`.

### 2.2 Builds

| Variant | CMake | Size (stripped) | SHA-256 at `0a06af2` |
|---|---|---|---|
| `WhisperLive.exe` | `WL_AVX2=ON` | 3.52 MB | `8200afb7ea9e88c83c373aff3db086f095adc1885d1d92be9251505becf17fbe` |
| `WhisperLive-compat.exe` | `WL_AVX2=OFF` | 3.22 MB | `294682c45a5bc9ff517b53c106f42443705e1d6abf554f604d17a763ee65cc70` |
| `WhisperLive-vulkan.exe` | `WL_AVX2=ON WL_VULKAN=ON` | 36.5 MB raw, 11.7 MB zipped (SPIR-V shaders embedded) | `23fa5b2f47aa0a9484a4700f8ca3a9b4f6805f71cdc683831f7c620eb95398c9` |

All three import only ADVAPI32, comdlg32, GDI32, KERNEL32, msvcrt, ole32, SHELL32, USER32 (checked with objdump at 0a06af2). The zips are what was sent to the user.

### 2.3 Verification status: be honest about it

| Area | Verified how | Real Windows? |
|---|---|---|
| Window, menus, painting, backgrounds, hover reveal | Wine + Xvfb screenshots | No |
| WASAPI capture | Wine's WASAPI → PulseAudio null sink + virtual mic, fed by `paplay`/espeak | No |
| Channel select | WAV path with multichannel WAV | No (no real multichannel interface ever) |
| Transcription, commit logic, filters | Wine runs with tiny/tiny.en/small.en on espeak and JFK WAVs | n/a (logic is platform-neutral) |
| Vulkan | lavapipe (software) under Wine; status showed GPU label | No real GPU |
| Compat EXE | Ran under Wine; `objdump` showed zero ymm instructions | No old CPU |
| Prefill dialog, display dialog | Screenshots under Wine; the display dialog's colour picker was **never clicked through** | No |
| Custom wrapping / alignment | One screenshot (centred, yellow text) | No; never compared to the old DrawText wrap |
| Candara | Never (Wine substitutes) | No |
| Tray clicks under Explorer | Never (Wine's tray differs) | No |
| DPI change / mixed DPI | Never | No |
| MSVC build | Never compiled | n/a |

### 2.4 What happened in the last working turn (Sonnet 5.5, 2026-11-29 12:44–12:57)

1. Transcriber:
   - added `Options::prefillEn/prefillPl` and `DetectPlEn()`;
   - restricted run language to pl/en; prompt = prefill + optional tail;
   - **fixed a real bug:** missing braces meant `candidateLang.clear()` ran every loop iteration, so the two-vote language lock could never trigger.
2. New `src/dialogs.{h,cpp}`: programmatic modal dialogs (custom window class `WhisperLiveDlg`, nested `GetMessage` loop with `IsDialogMessageW`, owner disabled). The control IDs had to be renamed `WLD_*` because `IDC_*` clashed with `windows.h` cursor macros.
3. `main.cpp`:
   - `DisplayCfg` replaces `fontPt`; `WrapLines` + per-line `TextOutW` rendering;
   - menu entries for both dialogs; test hooks `--test-open-display/--test-open-prefill` (`WM_APP_TESTDLG`);
   - language table cut to 3 entries; registry load/save for the new keys.
4. README updated for prefill, display and the new registry keys. **Some README lines are now stale**; see KNOWN-ISSUES §2.
5. Tests:
   - display/prefill dialogs screenshotted; one live run with centred yellow text;
   - six transcription runs on PL/EN espeak WAVs: auto vs explicit `pl`, plus two runs with a Polish prefill.
   - Result: **auto mis-picked English for the short synthetic Polish clip `pl_sp.wav` and output a hallucination ("Welcome to www.milvam.com")**. Explicit `pl` gave plausible (still garbled, tiny model + robot voice) Polish. The Polish prefill visibly steered spelling ("mieszkam w Łodzi").
6. Built all 3 CMake variants, packaged `release2/`, committed `0a06af2` (no trailers, body prefixed 🖥️), sent the user 3 screenshots + the source zip.

### 2.5 What the user has been told (don't silently contradict)

From the final report of 2026-11-29 (full text in `context/LAST-REPORTS-TO-USER.md`):

- The new builds are built and zipped but were **not** uploaded to the public page. An offer to upload them and republish was made and not taken up yet.
- Auto-detect is unreliable on tiny models; the advice given was to set the language explicitly.
- The colour picker was never clicked through, the prefill dialog fix was only glanced at, and the MSVC build was never compiled.
- On 2026-12-13 the user asked for this package **and** a build in chat. The three `0a06af2` zips were sent in chat.

---

## 3. How to resume work

### 3.1 First actions, in order

1. Read `context/USER-PROFILE-AND-RULES.md`, then reply to the user in their style (long, dense, candid, no follow-up questions unless solicited, the forbidden words list).
2. Recreate the environment (`docs/ENVIRONMENT-REBUILD.md`), clone `repo/whisperlive.bundle`, and build the dev EXE. Confirm the SHA-256 of a CMake AVX2 build is *not* expected to match. Builds aren't reproducible: timestamps, paths. Just confirm it runs.
3. Triage `docs/REVIEW-0a06af2.md`: fix CONFIRMED critical/important findings first, in small commits.
4. Fix the stale README lines (KNOWN-ISSUES §2).
5. If the user's Windows machine is reachable (this session was linked to the user's computer via the Claude desktop app on 2026-12-13; see §5), offer to run the real-Windows checklist (`docs/TESTING.md §6`). **Ask before running unsigned EXEs on their machine.** That is a consequential action on their computer.
6. Then `docs/BACKLOG.md`.

### 3.2 Process conventions established in the originating session

- **Screenshots:** send PNGs to the user (`SendUserFile`) as code changes land. The user said: "And show me the screenshots. I thought that's obvious." Don't just save them.
- **Subagents:** "Spin off tasks to Sonnet subagents. … Remember subagents from now on. As many in parallel as is helpful." Use `model: sonnet` agents for parallelisable chunks (reviews, docs, isolated features). Tell them the git trailer rule and not to commit unless asked. Review their diffs: they have introduced trailers and occasional bugs.
- **Commits:** small, descriptive headline, body starts `🖥️ `, no trailers, author attribution in code/README as "Opus 5.5" (or your own model family/version per the user's rule: "attribute yourself as <Family> <version>"). The LICENSE currently says Opus 5.5.
- **Releases:** stripped EXEs, one zip per variant named `<Exe>-win64-testbuild-<shorthash>.zip`, `SHA256SUMS.txt`, and `TEST-BUILD-NOTES.txt` beside them. See `docs/BUILD-AND-RELEASE.md`.
- **Honesty about verification:** every report to the user has listed what was *not* verified. Keep doing that; the user values candour over polish.

### 3.3 Where the files lived in the originating sandbox (paths referenced throughout docs)

| Path | Content |
|---|---|
| `/home/claude/whisperlive` | the repo |
| `/home/claude/whisper.cpp` | whisper.cpp v1.9.6 checkout (`96ec4d98…`), unmodified |
| `/home/claude/cmbuild-{avx2,compat,vulkan}` | CMake build dirs (`WHISPER_CPP_DIR=/home/claude/whisper.cpp`) |
| `/home/claude/wbuild` | static whisper/ggml libs for the quick dev build script |
| `/home/claude/harness/{build.sh,wenv.sh,pipe.py}` | dev build → `/home/claude/wl/dev/WhisperLive.exe`; Wine env vars |
| `/home/claude/models` | ggml-tiny, tiny.en, small.en, silero-v5.1.2 (VAD, downloaded but **unused**) |
| `/home/claude/smoke/` | smoke scripts, WAVs, outputs, screenshots |
| `/home/claude/wl/` | older test EXEs, `test.wav` (JFK), output transcripts |
| `/home/claude/release/` | c369346 release staging + page HTML |
| `/home/claude/release2/` | 0a06af2 release staging |
| `/home/claude/release-page/index.html` | the published download page source |
| `/home/claude/shots2/` | 0a06af2 screenshots |
| `/home/claude/preview/{preview.exe,stubs.cpp}` | early UI preview with stubbed transcriber (screenshots before whisper was wired); obsolete |

These paths are gone in your environment unless you recreate them. The scripts in this package use them as defaults; override with env vars where offered.

---

## 4. Risk register (top 8; full list in KNOWN-ISSUES)

1. **Never run on real Windows.** Wine hides real-Explorer tray behaviour, real WASAPI devices and drivers, Candara metrics, DPI and SmartScreen.
2. **`DetectPlEn` cost.** In Auto it runs a full extra mel + encoder + 1-token decode **on every pass** until the language locks, roughly doubling step time at the start of every utterance. The lock clears after every commit, so this recurs at the start of each utterance.
   - The reviewer notes that the pre-0a06af2 auto path (whisper's internal detection) cost about the same, so this is not a regression; it's still the obvious optimisation target.
   - Side effects: `whisper_full` rebuilds the mel and clears the KV cache, so `DetectPlEn` doesn't corrupt it (reviewer traced it).
   - It runs **without** an abort callback and under the previous call's `audio_ctx` (REVIEW-0a06af2).
3. **Auto still misdetects short Polish as English on tiny.** The two-vote lock only helps after ≥3 s. Recommend explicit language for shows.
4. **Prefill echo:** small models can emit the prompt text on near-silence. Unmeasured.
5. **Custom wrap differs from DrawText:**
   - no hyphenation;
   - a single word longer than the line overflows (clipped), where DrawText would have broken it with `DT_EDITCONTROL`;
   - tabs and `\r` aren't handled specially.
6. **The modal dialogs run a nested message loop.** The tray menu, timers and WM_APP messages still dispatch through it, so re-entrancy (e.g. opening the display dialog twice from the tray while one is open) needs checking; the owner is disabled, but the tray icon is not. See the review.
7. **Unsigned binaries.** SmartScreen on the AV PC; some venues' policies forbid unsigned EXEs.
8. **Vulkan variant:** 36.5 MB EXE, untested on real GPUs, first-run shader compilation time unknown, picks the first GPU-type device with no chooser.

---

## 5. Environment notes for the successor

- The originating environment was a Claude cloud workspace: a 2-core Linux box with no GPU and a network allowlist (package registries + GitHub + Hugging Face worked; arbitrary sites did not via shell).
- Speed numbers in any doc come from that contended 2-core box under Wine. Do not quote them as real-hardware performance.
- On 2026-12-13 the session got linked to the user's computer through the Claude desktop app (`mcp__remote-devices__*` tools appeared). The device was not inspected; the OS of the linked computer is unknown. If it's Windows and has a connected folder, it's the fastest route to real-Windows validation. Ask first, and use the user's convention for persisted files: `~/Common Room/<subdirectory>`.
- The user owns infrastructure he has offered for agent use:
  - GitHub org `pandruszkow-vibe` "for your exclusive use to store code";
  - an S3-compatible bucket connector;
  - a mailbox.

  The repo has **not** been pushed anywhere. Pushing it to `pandruszkow-vibe` is a sensible step, but ask the user first; it publishes code under his org. Never embed tokens in remotes committed to files.
