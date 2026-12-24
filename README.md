# WhisperLive

A single-EXE Windows overlay that shows a live transcript of an audio input, using [whisper.cpp](https://github.com/ggml-org/whisper.cpp) on the CPU (or, in the Vulkan variant, on a GPU). Intended use: live subtitles for a speaker at an AV desk, optionally translated to English. No installer, no runtime DLLs, no network access, no IPC. Transcription is entirely local.

- Always-on-top, borderless window showing the transcript as outlined text (by default white with a black outline, Candara Bold; font, colours and outline are set in Display), with a selectable background (dark grey, black, chroma green, transparent), roll-up line limit and a clean-output mode for capture by a projector, vMix or OBS.
- Input device, input channel and model are picked from a tray-icon menu (model via the standard Open File dialog).
- Settings are stored in the registry under `HKCU\Software\WhisperLive`.

Author: Opus 5.5. Licence: MIT (see `LICENSE`). whisper.cpp is pinned to v1.9.6 (MIT).

## AV desk quick setup

Target: subtitles from a speaker's audio feed onto a projector, or into vMix/OBS as a keyed layer.

1. Plug the feed into the PC as a Windows capture device (USB interface, Dante Virtual Soundcard, sound-card line in). Use the PC's shared-mode device; the app uses WASAPI shared mode.
2. Start the EXE (see "Which EXE"). With no model configured, the Open File dialog appears: pick a `ggml-*.bin` (see "Choosing a model"). The app then lives in the tray.
3. Right-click the tray icon (or right-click the window) and choose Microphone, then the interface. Choosing an explicit device is what enables the 5 s auto-retry after a dropout; "System default" follows whatever Windows calls default.
4. Input channel: if the interface has several channels, choose the one carrying the speaker (Channel 1..64). "Mix all channels" asks Windows for a mono 16 kHz stream, so Windows' own downmix applies (if the device rejects that, the app's fallback converter sums the channels scaled by 1/sqrt(N), so one live channel is not attenuated by N). Check the green level bar at the top of the window moves with the speaker.
5. Language: set the speaker's language explicitly if it is known (auto-detect works but can pick wrongly on short phrases). Tick "Translate to English" only for a multilingual model (see the model table).
6. Display > Background, per target:
   - Projector or confidence monitor: "Black (luma key / projector)" or "Dark grey". Dark grey is the only background where Opacity applies.
   - vMix / OBS with window capture and a chroma key: "Chroma green #00B140", then key out that colour in the mixer.
   - vMix / OBS with a luma key: "Black (luma key / projector)". The text is white with a black outline on a black field.
   - vMix / OBS with alpha: "Transparent (text only)" colour-keys the window, but whether your capture method picks up per-pixel transparency of a layered window was not tested (see Limitations). Green or black is the safer path.
7. Display > Lines shown: 2 (or 1..4) for roll-up captions, which show only the last N lines of text at the bottom of the window; "Fill window" shows as much as fits.
8. Display > Final text only: hide the grey draft, so the audience never sees text being rewritten. Cost: text appears only when committed (see "How live text is committed"), i.e. later.
9. Display > Larger text / Smaller text (or Ctrl+Wheel), then Display > Position and size… (see "Over a projector application" below) or Display > Snap to bottom of this monitor: window spans the width of that monitor's work area at the bottom, tall enough for the line limit (3 lines if "Fill window"). Move the window to the output monitor first.
10. Display > Clean output: hides the status line and the level meter. Do this last, once the level and status look right; reverse it to diagnose. The clean feed is blank while idle once a model is loaded.
11. Point the capture at the window: vMix "Window Capture" / OBS "Window Capture" on the WhisperLive window, or just full-screen the output monitor for a projector.

### Over a projector application (VideoPsalm and similar)

For a projector set up as a Windows "extend" second screen with another program full screen on it, WhisperLive acts as an add-on subtitle strip:

- Stays on top: once a second the window puts itself back above other windows, including other "topmost" ones, without activating. This pauses while a WhisperLive menu or dialog is open, during a drag, and while the window is hidden. A program that keeps re-raising itself can cover the captions for up to about a second (longer while a menu or dialog of ours is open). Exclusive full-screen (Direct3D) output cannot be overlaid.
- Never takes the keyboard from the projector application: clicking, dragging or resizing the captions does not activate them. Opening the menu has to take the focus for as long as it (and any dialog opened from it) is up; it is handed back afterwards unless you clicked somewhere else or chose "Open diagnostic log".
- Display > Position and size…: screen (with its resolution), dock Bottom / Top (centred, with a margin in pixels from that edge) or Custom (X, Y from the screen's top-left corner), width in % of the screen, height in pixels or %. Apply previews, Cancel restores the previous place. Measurements refer to the whole screen, not the work area, and the window is kept inside the screen (minimum 220 × 80, DPI-scaled). Only the resulting rectangle is saved, so after changing the projector's resolution open the dialog and press OK again; the dialog reads its values back from the current window (height always comes back in pixels).
- Lock position (click-through): no dragging or resizing, and mouse clicks go through to the program underneath. Remembered across restarts. Unlock from the tray icon menu (the window itself can no longer be right-clicked).
- WhisperLive's own settings dialogs open on the screen where the mouse pointer is, so they normally stay off the projector.

### During the show

The status line (hidden by Clean output) reads: `<capture state> · <model> · <language>[→en] · step <s> s · buffer <s> s`. The dot before the capture state is filled when capture is running.

- Step time vs real time: "step" is how long the last Whisper pass took; "buffer" is how much audio is waiting to be finalised. Passes run about every 0.6 s of new audio, so step times near or above 0.6 s mean the model is at the limit; if it keeps climbing, change model or turn on Fast mode.
- `!! TOO SLOW: skipped N s of audio - use a smaller model or Fast mode`: more than 8 s of audio had queued, so the app dropped everything but the last 2 s and cleared its working buffer. The warning stays on the status line for 30 s. Subtitles missed that audio; switch model/Fast mode.
- Capture trouble is shown in the capture-state part, and the app retries on its own: "Selected microphone not found - retrying", "Microphone disconnected - retrying", "No audio from device (stalled) - retrying" (no packets for 4 s). An explicitly chosen device is retried every 5 s; with "System default" it follows default-device changes (checked every 2 s) and retries a failing default at most every 10 s.
- `Channel N not on <device> (has M)`: the chosen channel does not exist on this device. Capture fails visibly instead of mixing; fix it in Input channel.
- `!! Inference error N (K in a row) · <model>`: whisper failed on a pass. The app backs off 1-5 s between retries; after 3 in a row it drops the stuck audio (the line then adds ", audio dropped") and carries on. A successful pass clears it.
- `Model load failed: <reason> - still using <old model>`: a failed model load (bad file, out of memory) keeps the previous model running. The message stays on the status line until the next transcription step overwrites it.
- Right after a model loads, the status shows `<model> · multilingual|English-only · ` followed by `CPU`, `GPU: <device name>` or `iGPU: <device name>` (integrated graphics such as Radeon Vega). On the Vulkan build a CPU fallback reads `CPU (no usable Vulkan GPU found)`. It is replaced by the step line after the first pass.
- Diagnostic log: every start rewrites `%TEMP%\WhisperLive.log` (system info, every compute device ggml found with its type and memory, the backend chosen, one line per Whisper pass with buffer length, audio context, threads, result and time, lag-guard drops; capped at 4 MB) and `%TEMP%\WhisperLive-stderr.log` (ggml-vulkan's own device list with its fp16 / int dot / matrix-core flags, or "No devices found"). Tray menu → "Open diagnostic log" opens the first. Send both when reporting slowness or a GPU that is not used.
- A tray left click only ever shows a hidden window; hiding is the tray-menu item "Hide window" only. Esc does nothing. If the output monitor is unplugged or its resolution changes (`WM_DISPLAYCHANGE`), a window left mostly off-screen is moved back to the default position.

## Screenshots

All screenshots were taken under Wine, so the font shown is Wine's substitute for Candara, not Candara itself. On Windows the glyph shapes differ.

![Outlined text, transparent subtitle mode](shots/10-outline-transparent-subtitle-mode.png)
Transparent background (subtitle style): only the outlined text, status line and level bar are visible.

![Outlined text on the dark background](shots/11-outline-dark-background.png)
Default dark background with the same outlined text.

![Transparent mode, hover reveal](shots/13-transparent-hover-reveal.png)
Transparent mode with the pointer over the text: the dark background is revealed so the window can be moved or resized.

![Display submenu](shots/14-display-menu.png)
Display submenu: Background, Lines shown, Opacity, Clean output, Final text only, text size, snap to bottom.

![Clean feed, black and green](shots/15-clean-feed-black-and-green.png)
Clean output on the black and chroma green backgrounds.

![Chroma-green clean feed, 2-line roll-up](shots/16-green-fixed.png)
Chroma-green clean feed, 2-line roll-up.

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
- A ggml-format Whisper model file (`ggml-*.bin`).
- A capture device (anything WASAPI lists).

### Choosing a model

Files: <https://huggingface.co/ggerganov/whisper.cpp> (`ggml-<name>.bin`). The guidance below is approximate: it is not a measurement, and speed depends on CPU/GPU. Judge by the "step" time in the status line on the actual machine.

| Model | Live on CPU (AVX2 build) | Live on GPU (Vulkan build) | Translate to English |
|---|---|---|---|
| `tiny`, `tiny.en` | Yes, on most CPUs. Lowest accuracy. | Yes | `tiny` only; poor |
| `base`, `base.en` | Yes. `base.en` is a sensible English start. | Yes | `base` only; weak |
| `small`, `small.en` | Realistic on a recent multi-core CPU; check step time. | Yes | `small`; so-so |
| `medium`, `medium.en` | Generally not live on CPU. | Wants a real GPU | `medium` (multilingual): a good choice |
| `large-v3` | Not live on CPU. | Wants a real GPU | Yes: best choice when the GPU can keep up |
| `large-v3-turbo` | Not live on CPU (faster than large-v3, still heavy). | Wants a real GPU | Do not use: widely reported to translate poorly, because it was fine-tuned without translation data |

- `.en` models are English only: the Language menu is disabled for them and they cannot translate. They are slightly better for English than the multilingual model of the same size. Use multilingual models for any other language, for auto-detect, and for Translate.
- For translation to English use a multilingual, non-turbo model (medium or large-v3).
- Quantised files (`q5_0`, `q5_1`, `q8_0`, e.g. `ggml-small-q5_1.bin`, `ggml-large-v3-turbo-q5_0.bin`) are smaller and use less memory, with a slight accuracy cost. Speed is usually similar, not much better. Which quantised variants exist is whatever the Hugging Face repository lists.
- If the text falls behind speech, use a smaller model or turn on Fast mode.
- The GPU is only used if you run `WhisperLive-vulkan.exe` and a Vulkan driver is present; otherwise it runs on CPU (see below).

### Which EXE

- `WhisperLive.exe`: requires a CPU with AVX2, FMA, F16C and BMI2 (Intel Haswell / AMD Excavator-Zen and newer, roughly 2013-2015 onward). Use this if unsure; it is much faster than compat.
- `WhisperLive-compat.exe`: SSE4.2 only, for older CPUs or VMs that hide AVX. Noticeably slower; stick to tiny/base.
- `WhisperLive-vulkan.exe`: built with ggml's Vulkan backend (`WL_VULKAN=ON`). `vulkan-1.dll` is loaded lazily at first use through a small shim (`cmake/vk_loader_shim.c`, `LoadLibraryEx` from System32), so the EXE still starts on a PC with no Vulkan driver; in that case no GPU backend is found and it runs on CPU. After a model loads the status line shows `GPU: <device name>`, `iGPU: <device name>` or `CPU (no usable Vulkan GPU found)`. The model is requested with `use_gpu = true`; whisper.cpp uses the first discrete or integrated GPU that ggml registers, with no menu to choose another. ggml-vulkan ignores CPU-type Vulkan devices (lavapipe/llvmpipe, SwiftShader) and GPUs without 16-bit storage-buffer support. The environment variable `GGML_VK_VISIBLE_DEVICES` (comma-separated Vulkan device indices, e.g. `0`) overrides its choice; set it in a `cmd` window and start the EXE from there.

If the AVX2 build crashes at start with an illegal-instruction error, use the compat build.

## Usage

On first run with no model configured, the Open File dialog appears. Afterwards the app lives in the tray.

Tray icon: left click only shows a hidden window (it never hides it); right click opens the menu. The tooltip shows the model name (or "loading model" / "no model loaded") and the microphone status. The icon colour shows idle (grey) / live (red) / busy (amber, loading model). Explorer sends both the legacy mouse message and the V4 notification for one click; a repeat of the same kind within 400 ms is ignored. The icon is re-added if Explorer restarts.

Tray menu (right-click the tray icon or the window):

- Microphone: system default or a specific capture device (the list is rebuilt each time the menu opens). "System default" follows Windows: every 2 s the app compares the current default capture device with the one in use and restarts capture if it changed, or if capture is not running (a failing default is retried at most every 10 s). An explicitly chosen device is never replaced by another one; if it drops out, capture is retried every 5 s with the status "Selected microphone not found - retrying" or "Microphone disconnected - retrying". Choosing a different device resets the input channel to mix.
- Input channel: "Mix all channels" or Channel 1..64 of the device (the list uses the device's channel count once known; it is up to 64, split in columns of 16). The mix is normally Windows' own downmix (`AUTOCONVERTPCM`); only on the fallback converter path (device rejected that) is it summed and scaled by 1/sqrt(channels), power-preserving. A single channel is read with the device's mix format and resampled to 16 kHz. If the saved channel is higher than the device has, capture fails with "Channel N not on <device> (has M)" rather than falling back to the mix. A working single-channel capture shows "<device> · ch N" in the status.
- Load model...: choose a `ggml-*.bin`. If loading fails, the previous model stays active.
- Language: only Polish and English are offered. "Auto" chooses between exactly those two: `DetectPlEn` scores the Polish and English language logits itself on every pass until the language locks, so a small model can no longer call Polish German or Korean. English must beat Polish by a factor of 10 (`kEnOverPl`): on Polish the tiny model put English only 0.5-2.7x ahead, on English it led by 40x or more on every pass. The cost: quiet, accented or very short English that scores under 10x is labelled Polish. Set the language explicitly if that happens. Disabled for `.en` models. Any other value in the registry is treated as Auto.
- Prefill (initial prompt)…: two texts, one for English and one for Polish, given to Whisper as its initial prompt on every decode in that language. If "Use previous text as context" is on, the transcript tail comes first and the prefill last, because Whisper keeps only the last ~223 prompt tokens: on overflow the old tail is cut, not the prefill. Use for names, jargon and spelling you expect. About 400 characters max; line breaks and runs of blanks become one space. In Auto mode the matching text is used for the language chosen on each pass. Caveat: with small models Whisper occasionally echoes the prefill when the audio is quiet, so keep it to real vocabulary. Stored as `PrefillEn` / `PrefillPl`. While this or any other settings or file dialog is open, the tray and menu only bring that dialog forward; nothing else runs until it is closed.
- Display → Font, colours, outline, alignment…: font face (any installed TrueType font; default Candara Bold), size, bold, final-text colour, draft colour, outline colour, outline width (% of line height), left/centre/right alignment, extra line gap. Apply previews live on the caption window; Cancel restores the old look.
- Translate to English (multilingual models only).
- Fast mode: shrinks the encoder context to the audio actually buffered. Lower latency and CPU use, less accurate.
- Use previous text as context (default off): passes the tail (about 200 characters) of the committed text to Whisper as its initial prompt. It can make spelling of names more consistent, but in A/B testing (24 runs) it once dropped the start of an utterance that repeated earlier wording, so it is off by default for live use. Command line `--no-prompt` starts with it off for that run.
- Display:
  - Background: Dark grey, Black (luma key / projector), Chroma green #00B140, Transparent (text only).
  - Lines shown: Fill window, or 1, 2, 3, 4 lines (roll-up: only the last N lines are drawn, bottom-aligned).
  - Opacity: 100 to 50 % (default 90). Greyed out unless the background is Dark grey: the keyed backgrounds are always drawn 100 % opaque so a keyer downstream does not see the key colour blended with what is behind the window.
  - Clean output (hide status line and meter).
  - Final text only (hide grey draft).
  - Larger text / Smaller text: 2 pt steps, 8-160 pt.
  - Snap to bottom of this monitor: the work area width minus a 16 px (DPI-scaled) margin on each side, at the bottom, tall for the line limit (3 lines when filling).
- Hide window / Show window.
- Copy transcript, Save transcript..., Clear transcript.
- Exit.

Window and keys:

- Drag anywhere in the window to move it; drag the edges (7 px, DPI-scaled) or corners to resize (not while locked). Position and size are remembered.
- Ctrl + mouse wheel over the window: font size. Since the window is never focused this relies on Windows' "scroll inactive windows" setting (on by default); Display > Larger / Smaller text always works.
- There is no Esc-to-hide: a stray keypress must not drop the subtitles from a program feed.
- No keyboard shortcuts: the window never takes the keyboard focus, so the former Ctrl+C / Ctrl+S are gone. Use the menu: Copy transcript, Save transcript… (UTF-8 text file).
- A thin bar at the top of the window shows the input level; a small status line below it shows capture state, model, language, step time and buffer length. Clean output hides both.

### Text rendering and transparent mode

- Transcript font: Candara Bold, greyscale anti-aliasing (ClearType fringes look wrong next to a black outline). If Candara is missing GDI substitutes a similar face. The status line is Segoe UI 9 pt.
- By default committed text is white and tentative text light grey RGB(175,175,182), both with a black outline; text, draft and outline colours are configurable in Display → Font, colours, outline, alignment…. The outline is drawn by stamping the text at offsets on rings around the position and then drawing the fill on top. Its radius is the outline width (default 8 % of the line height, 0-25 %, at least 2 px; 0 % turns it off).
- Backgrounds: Dark grey RGB(18,18,22), Black RGB(0,0,0), Chroma green RGB(0,177,64) (#00B140), Transparent. The window is a layered window; Opacity applies only to Dark grey (the others use alpha 255).
- "Transparent (text only)" is a colour-keyed layered window (key colour RGB(0,0,1)). The background becomes fully transparent, so only the outlined text, the status line (outlined in this mode only) and the level bar are visible. Saved as `Background` = 3.
- With a line limit, the clip top is inset by the outline width so the descender outlines of the hidden line above do not show.
- Hover to reveal: pixels matching the colour key are click-through, so the window can only be entered over visible pixels (text, status line, level bar). When the pointer moves over one of them (`WM_NCMOUSEMOVE`), the window drops the colour key and paints the dark background, so the whole window can be dragged (anywhere) and resized (edges and corners). When the pointer leaves (`WM_NCMOUSELEAVE`), the transparent background returns. It stays revealed during a drag or resize and the cursor position is re-checked when that ends. Changing the background resets the reveal state. Checked under Wine; the same code path is used on Windows.
- Painting: when only the 3 px level bar is dirty (the 10 Hz level timer), the outlined transcript is not redrawn.

## How live text is committed

Source: header comment of `src/transcriber.cpp`.

Incoming audio (16 kHz mono) accumulates in a pending buffer. Roughly every 0.6 s of new audio, the whole pending buffer is re-transcribed and shown as tentative text. Text becomes final when:

- speech is followed by at least 0.8 s of silence: everything is committed and the buffer is cleared (the final pass sees only about 0.2 s of that trailing silence, see below);
- the buffer exceeds 8 s and holds at least 2 segments: all but the last segment are committed (partial commit);
- the buffer exceeds 25 s (Whisper's window is 30 s): everything is committed.
- (slow hardware) the next pass is predicted to take longer than the 2.5 s latency target, the buffer holds at least 3 s and at least 2 segments, and the cut would be at least 1 s into the buffer: all but the last segment are committed, earlier than 8 s (adaptive partial commit, below).
- the buffer is one single segment (no partial cut possible) and exceeds 10 s (6 s when the adaptive rule is due): everything is committed, accepting that a word at the very end may be cut (single-segment commit).

Extra rules, all in `src/transcriber.cpp`:

- Capitals and full stops at cuts: each chunk is a separate Whisper pass, so it tends to start with a capital even mid-sentence. If the committed text does not end a sentence (`.`, `!`, `?`, `…` or newline), the first letter of the next committed chunk, and of the draft text, is lower-cased, but only if its first word is on a list of common Polish words (conjunctions, prepositions, pronouns, particles, common adverbs and verb forms), or a short English list for English output. All other words, including names and places, keep their capital. A final `.` is removed from a single-segment or 25 s commit unless the last 0.3 s of the buffer are quiet, and from a partial commit only if the segment left behind starts in lower case. A silence commit keeps its punctuation.
- No new pass starts while the buffer ends in 0.3-0.8 s of quiet (below 25 s of buffer): it would still be running when the silence commit becomes due and delay it by its whole duration.
- Paragraph break: after a silence commit, if the pause until the next speech (or the continued silence) reaches 2 s, a newline is committed. The pause is measured in audio samples, not wall-clock time.
- Trailing silence is trimmed to about 0.2 s before the final pass of an utterance (never below 1.2 s of audio in total); long silent tails make Whisper invent text such as "Thank you.".
- A lone click or pop (fewer than 0.2 s of voiced frames) followed by at least 0.8 s of silence is discarded without running Whisper.
- Auto language: whisper.cpp cannot restrict auto-detect to a language subset, so until the language is locked every pass calls `DetectPlEn`, which compares the Polish and English language logits and picks one of the two. The language locks once two consecutive detections agree (the later one on at least 3 s of audio) and is reused for the rest of the utterance. A failed detection falls back to the last candidate (or English) and does not count as a vote. The lock is forgotten at the next commit, on microphone restart, and when language or translate changes.
- Fast mode limits the encoder context to the buffered audio (plus 128 units of 20 ms), capped at 1500.

A simple adaptive energy gate (noise floor falls fast, rises about 5 % per second) keeps pure silence away from Whisper. Whisper annotations such as `[BLANK_AUDIO]`, `(music)`, `*applause*` and note symbols are dropped, segments with no-speech probability of 0.6 or more are dropped, and (only if "Use previous text as context" is on) the tail of the committed text is passed back as a prompt for continuity. Degenerate loops such as `7.1-1-1-1…` are collapsed (units of 2–8 bytes repeated 6+ times, single characters 12+ times). Auto-detected language is locked for an utterance only after two consecutive detections agree; with small models, set the language explicitly for live use. Auto only ever picks Polish or English.

Filters (`src/textfilter.h`, applied in `src/transcriber.cpp`):

- Hallucination filter: a segment whose whole text (lower-cased, edge punctuation stripped) equals a stock phrase from a built-in list ("thank you", "thanks for watching", "please subscribe", "bye", "you", Amara.org subtitle credits, and some Polish, German, French, Russian, Spanish and Japanese equivalents) is dropped only if the audio under that segment is quiet (RMS under 1.5 x the voice threshold) or its no-speech probability is above 0.3. The same words spoken loudly are kept.
- Repetition collapse: if a segment is one phrase of 1-4 words repeated 4 or more times back to back, it is replaced by one copy.
- Repeat filter across segments (`DedupeSegments`): whisper emits each repeat of a decode loop as its own segment. Within a pass, and against the end of the committed text, a segment is dropped if it repeats the previous kept one (exact after lower-casing and stripping punctuation, including the first repeat: aimed at speech, not songs), if it is a near duplicate (one contains the other, shorter at least 80 % of the longer), or if the last segment is a truncated prefix of the previous one ("I do pobo"). A leading word of 5+ bytes equal to the previous segment's last word is removed ("czasami czasami"). Inside one segment, repeated blocks of words are cut to one copy (`CollapsePhraseRuns`). If a pass still yields more than 25 characters per second of fed audio while the token cap was hit (or over 40 chars/s), text beyond that budget is discarded and `LOOP:` is logged. A silence commit resets the repeat memory.

Decode scheduling on slow hardware (`src/transcriber.cpp`, `CostModel`):

- Every successful pass feeds an exponentially weighted least-squares fit `pass_time ~ a + b * fed_seconds`, reset when a model is loaded or Fast mode is toggled. In Fast mode the cost is roughly proportional to the buffer (measured on a Vega 8 iGPU with medium Q5_0: about 0.9 s + 0.24 s per second of buffer); with Fast off it is flat (about 5-6 s) because the full 30 s window is always encoded.
- Adaptive commit: once the fit is valid (4 passes) and the slope is at least 0.05 s/s, the buffer is committed as soon as the predicted cost of the next pass (buffer plus the audio arriving during it) exceeds the latency target. The classic 8 s rule remains the upper bound, so fast machines behave as before. With a flat cost nothing is gained by committing early, so the adaptive rule is off.
- Throughput guard: after a pass that took more than twice the target (or after the lag guard fired) tentative-only passes are skipped, and a pass runs only when a commit is due (silence, 8 s, or the adaptive length), until a pass completes within the target. Skipped passes are counted in the diagnostic log.
- If the predicted cost of a 3 s buffer exceeds the target, the status line appends `slow: X s/pass` (with `(Fast off)` when Fast mode is off), and the log says why.
- Decode bound: `max_tokens` is set to 20 tokens per second of buffer plus 16, so a character loop on noise or music cannot run for the full ~220 tokens; the log notes `TOKEN CAP hit`.
- Diagnostic log lines for evaluation: `lag:` (time from capture of a pass's last sample to the end of the pass), `commit:` (commit kind, audio position of the committed span's end, wall-clock commit latency, skipped passes so far) and `sched:` (fit and counters every 10 passes). Setting the environment variable `WL_SCHED_TARGET` overrides the target in seconds; 0 turns the scheduler off.

Lag guard: if more than 8 s of audio is queued because inference cannot keep up, everything but the last 2 s is dropped, the working buffer is cleared and the status line shows `!! TOO SLOW` for 30 s. Audio that arrives while a model is loading is discarded and does not count as lag.

## Settings

Registry key `HKCU\Software\WhisperLive`, written on every change and at exit. Values:

| Value | Type | Meaning / default |
|---|---|---|
| `ModelPath` | REG_SZ | Model file. |
| `DeviceId` | REG_SZ | WASAPI endpoint ID; empty = system default. |
| `Language` | REG_SZ | `auto` or a code from the Language menu (`en`, `pl`, ...). Default `auto`. |
| `Translate` | REG_DWORD | 0/1, default 0. |
| `Fast` | REG_DWORD | 0/1, default 0. |
| `UsePrompt` | REG_DWORD | 0/1, default 0 ("Use previous text as context"). Placed before the prefill text in the prompt. |
| `PrefillEn`, `PrefillPl` | REG_SZ | Prefill text per language (see above). |
| `FontName`, `FontPt`, `FontBold` | REG_SZ / DWORD | Caption font (default `Candara`, 18, 1). `FontPt` is clamped 8-160. |
| `ColText`, `ColDraft`, `ColOutline` | REG_DWORD | COLORREF (0x00BBGGRR). Defaults white, light grey, black. |
| `OutlinePct`, `Align`, `LineGapPct` | REG_DWORD | Outline width % of line height (default 8), 0/1/2 = left/centre/right, extra line gap %. |
| `Opacity` | REG_DWORD | Percent, clamped 30-100, default 90 (menu offers 100-50; only applied on Dark grey). |
| `Background` | REG_DWORD | 0 Dark grey (default), 1 Black, 2 Chroma green, 3 Transparent. |
| `CleanOutput` | REG_DWORD | 0/1, default 0. |
| `HideTentative` | REG_DWORD | 0/1, default 0 (1 = "Final text only"). |
| `MaxLines` | REG_DWORD | 0 = fill window (default), 1-4 = roll-up lines. |
| `Channel` | REG_DWORD | Input channel stored as number + 1: 0 = mix (default), 1..64 = channel 1..64. |
| `Visible` | REG_DWORD | Window shown at start, default 1. |
| `Locked` | REG_DWORD | 1 = position locked and click-through, default 0. |
| `HasRect`, `Left`, `Top`, `Right`, `Bottom` | REG_DWORD | Saved window rectangle (used only if it intersects a monitor). |

The old `TransparentBg` value is no longer read; transparent mode is `Background` = 3. Delete the key to reset. Nothing else is written; no files are created except transcripts you save.

## Command line

| Flag | Purpose |
|---|---|
| `--model <path>` | Use this model file for this run (overrides the saved one). |
| `--wav <file>` | Testing aid: use a WAV file as the audio source instead of a microphone (honours the saved `Channel`). |
| `--test-open-display`, `--test-open-prefill`, `--test-open-position` | Open that settings dialog at startup (screenshot testing). |
| `--no-prompt` | Force "Use previous text as context" off for this run (testing aid). |
| `--test-exit-after <sec>` | Testing aid: exit after this many seconds. |
| `--test-out <file>` | Testing aid: on exit write the full transcript to this UTF-8 file. |
| `--bench <file.wav>` | Benchmark mode, see below. |

### Benchmark

```
WhisperLive-vulkan.exe --bench clip.wav --model ggml-medium-q5_0.bin [--lang pl|en] [--cpu] [--no-flash-attn] [--threads N] [--out <path>]
```

Headless: no window, no tray icon, no registry access. The WAV must be 16 kHz, mono, 16-bit PCM (anything else is rejected with a message). The benchmark creates its own whisper context (`--cpu` turns GPU use off, `--no-flash-attn` turns flash attention off; both are on by default) and runs `whisper_full` with the same parameters as the live app (greedy, language fixed to `--lang`, default `pl`). After one warm-up pass on 2 s (reported separately: first-use Vulkan pipeline compile) it times 3 repetitions for each buffer length of 2, 4, 6, 8, 12, 16 and 24 s (the first seconds of the WAV; lengths beyond the WAV are dropped) with Fast mode on and off. The text table has min/median/max seconds, tokens decoded, and encode/decode milliseconds from `whisper_get_timings` (per-call averages: per encoder run and per decoder token step). A header records model, device list, flash attention, threads and system info. Rows are flushed as they finish. Output goes to `--out` (default `%TEMP%\WhisperLive-bench.txt`); a message box then shows the path (or the error) and the exit code is 0 or 1. `--bench-no-msgbox` suppresses the message box (test hook).

`--threads N` (1 to 16) sets the CPU thread count; the default is the live app's value (logical cores minus one, clamped to 1..8). It is for checking whether CPU threads spinning during GPU work take power from an iGPU in a shared power budget. `tools/run-bench.bat` runs the whole series on a PC (GPU with flash attention at 7, 4 and 2 threads, GPU without flash attention, and one CPU-only run) for every `ggml-medium*.bin` / `ggml-large*.bin` next to it, writing `bench-<model>-<variant>.txt`.

## Building

Targets: MSVC, MinGW-w64. Needs CMake 3.20+ and Git (unless you point at a whisper.cpp checkout). The app is a static executable that imports only system DLLs.

CMake options:

- `WL_AVX2` (default ON): ON builds with AVX/AVX2/FMA/F16C/BMI2 into `WhisperLive.exe`; OFF builds an SSE4.2-only `WhisperLive-compat.exe`.
- `WL_VULKAN` (default OFF): ON builds `WhisperLive-vulkan.exe` with ggml's Vulkan backend (`GGML_VULKAN=ON`). The CPU instruction-set flags still follow `WL_AVX2`.
- `WL_VULKAN_HEADERS_SRC` (default `/usr/include`): host directory containing `vulkan/`, `vk_video/` and `spirv/` headers. Only these three directories are linked into `<build>/vk_inc`, because putting the host `/usr/include` on a MinGW include path breaks the libc headers.
- `WHISPER_CPP_DIR`: path to an existing whisper.cpp checkout. If empty, v1.9.6 is fetched from GitHub with FetchContent.

whisper.cpp is built as a static library (OpenMP off, native tuning off, examples/tests/server off); CPU-only unless `WL_VULKAN` is ON.

### Vulkan variant (Linux cross-compile)

Build host prerequisites (as used for the build this README was written against):

```sh
sudo apt install mingw-w64 g++-mingw-w64-x86-64-posix cmake glslc libvulkan-dev spirv-headers
```

plus a native gcc/g++, needed to build ggml's `vulkan-shaders-gen` tool, which runs on the build host. `glslc` compiles the shaders. The glslc shipped with the build host (2023.8) lacks support for coopmat2, integer_dot_product and bfloat16 shaders, so those shader paths are off in that build (the generic Vulkan paths are used).

```sh
cmake -S . -B build-vulkan -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release -DWL_VULKAN=ON
cmake --build build-vulkan -j
# headers somewhere else? add -DWL_VULKAN_HEADERS_SRC=/path/to/include
```

`vulkan-1.dll` is not linked: `libvulkan-1.a` in the build tree is the small shim compiled from `cmake/vk_loader_shim.c`, which resolves `vkGetInstanceProcAddr` from System32's `vulkan-1.dll` with `LoadLibraryEx` on first use.

### Docker (quickest on Linux)

`docker build -t whisperlive-env:24.04 tools/docker` gives an image with every tool below preinstalled (MinGW-w64 posix, cmake, ninja, glslc, Vulkan headers). Mount the repo and a whisper.cpp v1.9.6 checkout, run it with `--user $(id -u):$(id -g)`, and use the same cmake commands as in the sections here. `handover/docs/ENVIRONMENT-REBUILD.md` has an example.

### Linux cross-compile (MinGW-w64)

```sh
sudo apt install cmake ninja-build g++-mingw-w64-x86-64-posix
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
# compat variant (SSE4.2)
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

The Wine test environment is available as a Docker image: `docker build -t whisperlive-env:24.04 tools/docker` (Ubuntu 24.04, MinGW-w64, cmake, ninja, glslc, wine 9, xvfb, pulseaudio, espeak-ng, sox). Run Wine in it as the host uid (`docker run --user $(id -u):$(id -g)`, `XDG_RUNTIME_DIR=/tmp/xdg`, `HOME=/tmp/h`); Wine refuses a prefix owned by another uid. `tools/test/p0test.sh` (dialog-exit regression) and `tools/test/colourtest.sh` (colour-key check) are run the same way; both honour `WL_WORK` and `WL_REPO`. See `handover/docs/TESTING.md`.

Under Wine the Vulkan EXE runs on CPU unless `GGML_VK_VISIBLE_DEVICES=0` selects lavapipe, and lavapipe's encode is too slow and unstable to use, so Vulkan inference can only be tested on real hardware.

`tools/wine_smoke_test.sh` runs the Windows EXE under Wine with a WAV file as the audio source and checks that a transcript comes out.

```sh
tools/wine_smoke_test.sh EXE MODEL WAV LANGUAGE TRANSLATE BUDGET_SECONDS OUTDIR [SHOT_INTERVAL]
```

- `LANGUAGE`: `auto`, `pl`, `de`, `en`, ... (written to `HKCU\Software\WhisperLive\Language`). `TRANSLATE`: 0 or 1 (`Translate`).
- It starts the app with `--model`, `--wav`, `--test-exit-after BUDGET_SECONDS` and `--test-out OUTDIR/transcript.txt`, and takes an X screenshot of the root window every `SHOT_INTERVAL` seconds (default 5) until the app exits; hard cap is budget + 60 s, after which the app is killed.
- Outputs in `OUTDIR`: `transcript.txt`, `wine.log`, `shot_NNN_tT.png`. Old `transcript.txt` and `shot_*.png` there are deleted first.
- Exit status: 0 non-empty transcript (also printed), 1 empty or missing transcript, 2 usage or setup error (missing file, protected display/prefix).
- Environment: `SMOKE_DISPLAY` (default `:98`; a running Xvfb is required there), `SMOKE_PREFIX` (default `/root/.wine-smoke`), `WINE` (default `/usr/lib/wine/wine64`). The script refuses display `:99` and prefix `/root/.wine`. ImageMagick `import` is needed for screenshots.
- It does not test the tray, real microphone capture, the Vulkan variant or the transparent mode; Wine's font substitution applies to the screenshots.

## Limitations

Tested almost entirely under Wine 9 on Linux: Xvfb as display, a PulseAudio fake microphone (and WAV files via `--wav`). Lavapipe (software Vulkan) is not a usable Vulkan test target (see GPU detection below). The only real-Windows run so far (2026-12-20) was one ThinkPad E595 (Ryzen 5 3500U, Radeon Vega 8, Windows 10 Pro 19045), used for performance and Vulkan device checks. Things that therefore need checking on a real machine before relying on it live:

- Candara rendering: Wine substitutes another face, so glyph shapes, line height and the outline look are unverified (and Snap to bottom / line-limit heights depend on the real font metrics).
- Explorer tray behaviour: click handling (the duplicate-event suppression), icon re-add after an Explorer restart, tooltip.
- Real audio interfaces and Dante: WASAPI shared-mode capture on real devices, multichannel interfaces (channel select up to 64), the 4 s stall detection, 5 s retry after unplug, default-device following.
- GPU detection: whether `WhisperLive-vulkan.exe` finds the real GPU, shows `GPU:`/`iGPU: <name>` and is actually faster; the fallback to CPU when no Vulkan driver exists. Under Wine only device selection could be checked: forcing lavapipe with `GGML_VK_VISIBLE_DEVICES=0` gets it selected, but its first encode took 33 s and failed and a longer run crashed, so Vulkan inference is untested. The first real-hardware run (ThinkPad E595, Radeon Vega 8 iGPU with about 2.3 GB reserved, one 8 GB DDR4-2400 DIMM, AMD Adrenalin) showed the Vulkan build using the Vega ("device type 2", "using Vulkan0 backend" in the log). With medium Q5_0 a pass took about 0.9 s plus 0.24 s per buffered second with Fast mode, or about 5.5 s flat without it; caption latency was 1.5 to 6 s, with one lag-guard drop of 7.8 s. Nothing below medium was acceptable for Polish on that machine. This is one iGPU only: NVIDIA, discrete AMD, Intel and hybrid laptops are untested. Decode loops (for example tiny emitting 220 tokens for 2 s of audio in `--bench`) can make a single pass take far longer than these figures.
- SmartScreen: the EXEs are unsigned, so expect a warning.
- DPI on mixed-scale monitors: the window handles `WM_DPICHANGED`, but moving between monitors of different scale and Snap to bottom are untested.
- Window capture of the layered window in vMix/OBS (chroma/luma key and the Transparent background) and projector output behaviour.

Other limits:

- CPU is the default; GPU needs the separate Vulkan build. No CUDA or Metal backend. Larger models will not keep up live on CPU.
- No speaker diarisation; output is one stream of text.
- Whisper hallucinates on noise, music and near-silence (typically "Thank you." or repeated phrases). The energy gate is simple and adaptive: it can clip very quiet speech or pass loud non-speech. Trailing-silence trimming, the lone-click discard, the stock-phrase filter and repetition collapse reduce this but do not remove it. There is no neural VAD. The stock-phrase list is fixed and short.
- Re-transcribing the pending buffer repeatedly means tentative text can change until committed, and committed text is not revised. "Final text only" hides the changes but delays the text.
- Audio capture asks WASAPI for 16 kHz mono through `AUTOCONVERTPCM` so Windows does the conversion. If a device rejects that, the app falls back to the device mix format and downmixes/resamples itself with a simple resampler, which is lower quality. Single-channel capture always uses the self-resampling path (4th-order low-pass plus linear resampler).
- The Display and Prefill dialogs have only been tried under Wine. Prefill is a hint, not a constraint: with small models Whisper can echo it back on quiet or silent audio, so keep it to real names and terms. Long prefill plus "Use previous text as context" can also overflow the prompt (see Prefill above).
- Windows 10/11 x64 only. No installer, no auto-start, no portable-settings mode (registry only).
