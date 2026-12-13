# Adversarial review of WhisperLive at 0a06af2

Scope: the whole tree, with most attention on the 0a06af2 changes (`src/dialogs.cpp`, `WrapLines`/`Paint` in `src/main.cpp`, `DetectPlEn` and prompt building in `src/transcriber.cpp`).

How it was checked:
- Code read end to end.
- whisper.cpp behaviour checked against the local checkout `/home/claude/whisper.cpp` (96ec4d9). Line numbers below refer to `src/whisper.cpp` there.
- `sh /home/claude/harness/build.sh` builds clean with `-Wall -Wextra`. Nothing was run, and no repo file was modified.

Labels:
- CONFIRMED: traced in the code or in the whisper.cpp source.
- PLAUSIBLE: depends on Windows behaviour or timing that I could not run here.

## Summary table (ranked)

| # | Sev | Status | Where | One-liner |
|---|---|---|---|---|
| 1 | critical | CONFIRMED | dialogs.cpp:203-212 | The modal loop swallows WM_QUIT, so Exit with a dialog open leaves a headless zombie process |
| 2 | important | CONFIRMED | main.cpp:1025-1049, 671, 643-663; dialogs.cpp:200,213 | Tray and menu commands stay live while a modal dialog is open, so dialogs nest and owner enable state breaks |
| 3 | important | CONFIRMED | transcriber.cpp:491-497; whisper.cpp:7314-7315 | Prefill is the first thing truncated once prefill plus tail exceed about 223 tokens |
| 4 | important | CONFIRMED | main.cpp:76,265,839-857; dialogs.cpp:113-125 | A text or outline colour equal to the colour key vanishes in transparent mode, and non-black outlines get dark fringes |
| 5 | important | CONFIRMED (code path), trigger rare | transcriber.cpp:504-506 | A persistent `whisper_full` failure makes a hot retry loop and freezes the captions |
| 6 | important | CONFIRMED (stale ctx), PLAUSIBLE (impact) | transcriber.cpp:481, 63-70 | `DetectPlEn` runs under the previous call's `audio_ctx` and cannot be aborted |
| 7 | important | PLAUSIBLE | main.cpp:810-812 with transcriber.cpp:158-177 | Roll-up line breaks can reflow as the 2000-char tail window slides |
| 8 | important | PLAUSIBLE | capture.cpp:252-259; main.cpp:351-364 | `StartCapture` joins the capture thread on the UI thread, so a stuck driver freezes the UI |
| 9 | important | PLAUSIBLE | dialogs.cpp:192-200 | A dialog opened while the caption window is hidden may be invisible, with the owner disabled |
| 10 | minor | CONFIRMED | main.cpp:707-719 | A word wider than the line is clipped, not broken |
| 11 | minor | CONFIRMED | main.cpp:1126 | Saved window rect is accepted if it touches any monitor by 1 px |
| 12 | minor | CONFIRMED | main.cpp:841-848 | Outline stamping is sparse at large outline % |
| 13 | minor | CONFIRMED | dialogs.cpp:185,179-181 | Dialog sizing is not per-monitor-DPI aware |
| 14 | minor | CONFIRMED | dialogs.cpp:208-216 | The dialog has no initial focus and no `DefDlgProc` |
| 15 | minor | CONFIRMED | transcriber.cpp:482,539-542 | The fallback "en" from a failed detection counts as a detection and can lock the language |
| 16 | minor | CONFIRMED | main.cpp:372-378 | CRLF in prefill becomes two spaces, and EM_LIMITTEXT 400 does not bound tokens |
| 17 | minor | PLAUSIBLE | whole app | No single-instance guard, no crash containment or watchdog |
| 18 | minor | CONFIRMED | main.cpp:181-215 etc. | Registry writes on the UI thread, failures ignored |
| 19 | nit | CONFIRMED | main.cpp:790-795 | A trailing "\n" gives a blank last line, so 1-line mode goes blank after a 2 s pause |
| 20 | nit | CONFIRMED | README | Doc mismatch on the FontPt range |

---

## Critical

### 1. Modal loop swallows WM_QUIT (CONFIRMED)

File: `src/dialogs.cpp:203-212`.

```cpp
while (!d.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
    if (m.message == WM_QUIT) { PostQuitMessage(int(m.wParam)); break; }   // dead code
```

Defect:
- `GetMessageW` returns 0 when it retrieves WM_QUIT, so the loop condition fails first.
- The `m.message == WM_QUIT` branch can never run.
- The quit message is consumed and never re-posted.

Failure scenarios:
- The Display or Prefill dialog is open and the operator picks Exit from the tray menu. The tray callback still reaches the disabled owner and `ShowMenu` still works (see #2). `ID_EXIT` calls `DestroyWindow(g.hwnd)`.
  - `WM_DESTROY` deletes the tray icon and posts quit.
  - The nested loop eats the quit.
  - Control returns into `wWinMain`'s main loop, which then blocks forever in `GetMessageW` with no windows.
  - The process lives on with no UI. The transcriber thread and the audio capture keep running, and the mic stays held.
  - A relaunch then gives two instances.
- The same path is hit by `--test-exit-after` (the `kTimerTestExit` timer calls `DestroyWindow`) while a test dialog is open.

Fix:
```cpp
for (;;) {
    BOOL r = GetMessageW(&m, nullptr, 0, 0);
    if (r == 0) { PostQuitMessage(int(m.wParam)); break; }
    if (r < 0) break;
    if (d.done) break;
    ...
}
```
Also see #2: block `ID_EXIT` and the other commands while a modal is up.

---

## Important

### 2. Tray and menu stay live during a modal dialog, so dialogs nest (CONFIRMED)

Files: `main.cpp:1025-1049` (`WM_APP_TRAY`), `main.cpp:572-573` (`ShowMenu`, which `SendMessage`s WM_COMMAND), `main.cpp:643-663`, `dialogs.cpp:200,213`.

Defect:
- `EnableWindow(owner, FALSE)` blocks mouse and keyboard on the caption window only.
- The tray callback is a posted message, so it is still delivered, and `ShowMenu` runs inside the dialog's loop.
- `kTimerDevice` also keeps firing; that part is fine.

Failure scenarios:
- With Display open, the operator opens the tray menu and chooses Prefill. A second `RunModal` nests.
  - When the inner dialog closes, `EnableWindow(owner, TRUE)` re-enables the owner while the outer dialog is still up.
  - The outer dialog is then no longer modal.
- The outer dialog's Cancel runs `onApply(cfg)`, which reverts fonts on air. If the inner Display dialog was closed first, fonts are reverted and re-saved by `SaveSettings` in `OnCommand` in an order the operator did not intend.
- "Load model" from the tray opens a `GetOpenFileName` inside the dialog loop.
- "Clear transcript", "Hide window" and device switches all execute while a dialog is open.
- Exit triggers #1.
- `SetForegroundWindow(g.hwnd)` in `ShowMenu` fails on a disabled window. The popup may then not dismiss on click-away. (PLAUSIBLE)

Fix:
- Add a `g.modalDepth` counter, incremented around `EditDisplayDialog` and `EditPrefillDialog`.
- Make `ShowMenu` return early (or only offer Show window / Exit-after-close) when it is non-zero. `OnCommand` should refuse everything except font-size keys.
- Alternatively: do not disable the owner, and make the dialog a topmost modeless window with `IsDialogMessage` in the main loop. That also removes the nested-loop WM_QUIT hazard.

### 3. Prefill is the part that gets truncated (CONFIRMED)

Files: `transcriber.cpp:491-497`; whisper.cpp `whisper_full_with_state` at 7117-7150 and 7314-7315.

Defect:
- With `carry_initial_prompt=false` (the default; `wp` is not touched), the initial prompt tokens go into `prompt_past1` as `[prefill..., tail...]`.
- At decode time only `n_take1 = min(max_prompt_ctx - 1, size)` tokens are taken from the END of `prompt_past1`.
- `max_prompt_ctx = min(n_max_text_ctx, n_text_ctx/2)`, which is 224 for every Whisper model, so the budget is 223 tokens.
- The code puts the prefill first and the previous-text tail after it, so the prefill is cut from the front.

Failure scenario:
- The dialog allows 400 characters, and Polish text tokenizes at roughly 2-3 characters per token.
- Prefill is therefore about 130-200 tokens. With "Use previous text as context" on, a 200-byte tail adds roughly 60-90 more.
- That gives about 190-290 tokens against a 223-token budget. The names the operator typed first (usually the important ones) silently fall out.
- No warning is shown. whisper only logs at debug level here.

Fix:
- Order the prompt as tail first, then prefill, so overflow trims the old tail.
- Also cap the prefill to a token budget. Use `whisper_tokenize` to count, cap it at about 150 tokens, and shrink the tail to `220 - prefillTokens`.
- Or set `wp.carry_initial_prompt = true` with prefill-only as `initial_prompt`. That keeps the prefill in `prompt_past0`, which is always taken first. In that case the tail would have to be dropped or fed another way.
- Also say in the dialog text that about 400 characters is a hard ceiling.

### 4. Colour-key collisions in transparent mode (CONFIRMED)

Files: `main.cpp:76,265,277` (key is `RGB(0,0,1)` and `LWA_COLORKEY` is applied when `KeyedNow()`); `main.cpp:839-857` (outline and text colours come from the user); `dialogs.cpp:113-125`; `LoadSettings` (`main.cpp:155-157`).

Defects and scenarios:
- (a) Exact collision.
  - If text, draft or outline colour is exactly `RGB(0,0,1)`, those pixels are keyed out.
  - They become transparent and click-through, so the text or outline disappears.
  - `ChooseColorW` allows picking it, and `LoadSettings` accepts it. Nothing validates.
  - Black is not a problem: the key is deliberately 0,0,1, not 0,0,0.
- (b) Fringes.
  - Text is drawn with `ANTIALIASED_QUALITY` greyscale blending against the key background (0,0,1).
  - With the default black outline (`outlinePct` > 0), edge pixels blend to near-black and are invisible against video, which is the design intent.
  - With a non-black outline, or `outlinePct == 0` and light text, edge pixels are a blend of the colour and (0,0,1). That is a dark halo that is not the key colour and is therefore NOT keyed.
  - On a broadcast key this shows as a dark or coloured fringe.
- (c) Chroma green.
  - `BG_GREEN` is `RGB(0,177,64)` and nothing stops a green-ish outline or text colour, which the downstream keyer will eat.
  - This is only a warning, but the dialog could warn.

Fix:
- On colour pick, load and `ReadDisplay`: if a colour equals the key, nudge it by one unit (for example `RGB(0,0,2)`).
- Document that outline 0 and non-black outlines fringe in transparent mode, or disable those options when `background == BG_TRANSPARENT`.
- Optional: a "text-only" mode that renders to a 32-bit DIB and uses `UpdateLayeredWindow` with per-pixel alpha. That removes the key altogether.

### 5. Failed `whisper_full` becomes a hot retry loop and frozen captions (CONFIRMED path)

File: `transcriber.cpp:504-506`.

```cpp
int rc = whisper_full(...);
...
if (rc != 0 || abort_) continue;
```

Defect:
- On a nonzero return that is not an abort, `pending` and `lastRunSize` are left unchanged and the status is not updated.
- Next iteration `n >= lastRunSize + 0.6 s` is true, so `whisper_full` is called again, 50 ms later (the `wait_for` interval), forever.
- `tentative_` stays at the last good text and `status_` still shows the last good step time.

Failure scenario:
- A persistent error (encode or decode allocation failure after a big model swap, GPU/Vulkan device loss on the Vulkan build, or `-5`/`-6` returns) pins a core at 100 %.
- The captions freeze with no visible error.

Fix:
- On `rc != 0 && !abort_`: set a visible status such as "!! inference error N", clear `pending` and `lastRunSize`, and back off for a second or two.
- After N consecutive failures, free and reload the context.

### 6. `DetectPlEn` runs with a stale `audio_ctx` and is not abortable (CONFIRMED stale; PLAUSIBLE impact)

File: `transcriber.cpp:63-70` and call site `:481`.

Defects:
- `whisper_pcm_to_mel` and `whisper_lang_auto_detect` act on the default state. `whisper_full` recomputes the mel and clears the kv cache itself, so there is no content interference. I checked that the mel is rebuilt inside `whisper_full` and `whisper_lang_auto_detect_internal` clears kv.
- But `state->exp_n_audio_ctx` is set only inside `whisper_full` (whisper.cpp:7159). `whisper_lang_auto_detect_internal` encodes with whatever that field held after the PREVIOUS `whisper_full` call.
  - In Fast mode (`wp.audio_ctx = n*50/16000 + 128`) the detector therefore sees a context sized for the previous step's buffer, not this one.
  - This differs from the old path (`language="auto"` inside `whisper_full`), where `exp_n_audio_ctx` was already updated before the internal detect (7159 comes before 7014).
  - It mostly under-reads the newest ~0.6 s, and with Fast mode off it is a no-op (`audio_ctx` 0).
- The detect call passes `nullptr, nullptr` as abort callback (`whisper_lang_auto_detect` public wrapper, 4249). A model load or Exit cannot interrupt it.
  - On a large CPU model a single encoder pass can be several seconds, and the UI-side `LoadModel` or shutdown waits for it.
- Cost: this is one extra full encoder pass per step until the language locks (about 3 s plus two agreeing detections). That is the same as the old `auto` behaviour, so it is not a regression. But every utterance shorter than 3 s pays it on every step.
  - On slow CPUs this can trip the "TOO SLOW" lag guard (transcriber.cpp:267).
- Detection only looks at offset 0 of the buffer, which is at most 25 s. That is fine, but it includes any leading lead-in silence or noise, so the first detections can be skewed.

Fix:
- Call `whisper_full` with `detect_language=true` and `language="auto"` just once per utterance to learn the language (via `whisper_full_lang_id`), or run `DetectPlEn` only on the most recent 5-8 s with the same `audio_ctx` policy.
- Better: skip detection once the first two steps agree.
- For abort, split the encoder work or guard it by only running detection when `!abort_`.
- If you keep it as is, document that `exp_n_audio_ctx` carries over.

### 7. Roll-up lines can reflow as the tail window slides (PLAUSIBLE)

Files: `transcriber.cpp:158-177` (`Snapshot` cuts the committed text to the last about 2000 characters at a word boundary); `main.cpp:810-812` and `WrapLines`.

Defect:
- Greedy wrap is not shift-invariant. Once `committed_` is longer than 2000 characters (any real show), each newly committed word moves the cut by about one word.
- Wrapping then starts at a different word, so the break positions of the whole paragraph can change until a `\n` re-syncs.
- With 1-4 line roll-up, the visible last lines can jump or re-break at the moment of a commit, even though the text did not change.

Fix:
- Cut the tail only at a `\n` (paragraph) boundary, or keep a stable anchor: remember the index of the cut in `committed_` and only advance it when the cut would move by more than, say, 500 characters and always to the start of a `\n`-delimited paragraph.
- Alternatively wrap only the last paragraph, and keep a wrapped-line cache for older ones.

### 8. `StartCapture` joins the capture thread on the UI thread (PLAUSIBLE)

Files: `capture.cpp:252-259` (`Stop` calls `thread_.join()`), `main.cpp:351-364` and the 2 s timer at `main.cpp:993-1020`.

Defect:
- A stuck WASAPI call (`Activate`, `Initialize`, `GetMixFormat`, `Start` or `client->Stop()` on a hung USB or Dante virtual device) blocks the join.
- The UI thread is the one calling `Stop`, so the caption window stops repainting and the tray menu stops responding. The transcriber thread is unaffected but nothing is shown.
- Triggers: choose a device or channel in the menu, or the automatic retry timers (5 s explicit device, 10 s default).

Fix:
- Run `Stop` plus `Start` on a helper thread, or `SetEvent` and detach with a generation counter so a late thread can no longer call back.
- At minimum, move the retry timer's `StartCapture` off the UI thread.

### 9. Dialog may be invisible when the caption window is hidden (PLAUSIBLE)

File: `dialogs.cpp:192-200`.

Defect:
- The dialog is created owned by `g.hwnd`. `SetVisible(false)` hides `g.hwnd`.
- Windows hides owned popups together with a hidden owner in some cases, and I could not confirm this either way.
- If it applies here: Tray, Prefill, with the window hidden, then `EnableWindow(owner, FALSE)`. The dialog is not on screen and the loop waits forever. The operator has to know to left-click the tray icon, which calls `ShowWindow(g.hwnd, ...)` and reveals it.

Fix:
- Show or reveal the owner before opening the dialog, or use a null owner (center on the work area) and disable nothing.
- Cheap test on a real machine: Hide window, then Prefill.

---

## Minor

### 10. A word wider than the line is clipped, not broken (CONFIRMED)

File: `main.cpp:707-719`.

- The `sz.cx > maxW && le > ls` guard only breaks between words. A single word wider than `maxW` stays on one line and is clipped by the clip region.
- Right alignment uses `x = area.right - lw`, which is negative, so the TAIL of the word shows and its start is cut. Centre alignment cuts both ends.
- Scenario: 100 pt or larger text in a narrow window with a long Polish compound, a URL or an email, or the 160 pt maximum.
- Fix: when a single word exceeds `maxW`, break it by characters (binary search with `GetTextExtentExPointW`), and only on surrogate-pair boundaries.

### 11. Saved rect accepted if it touches any monitor (CONFIRMED)

File: `main.cpp:1126`.

- `MonitorFromRect(&g.cfg.rect, MONITOR_DEFAULTTONULL)` is non-null when even 1 px overlaps a monitor.
- Scenario: the show moves from a two-monitor setup to one, or the projector is not connected at boot. The window is created at the old coordinates with a 1 px sliver visible, or a rect with right <= left (a corrupt registry) is used.
- The `WM_DISPLAYCHANGE` handler (`:949-963`) uses a proper 50 % overlap test, but startup does not.
- Fix: reuse that test at startup. Also reject empty or inverted rects.

### 12. Outline stamping gets sparse at large outline % (CONFIRMED)

File: `main.cpp:841-848` (and `DrawOutlined`, `:289-305`).

- There are always 16 samples per ring. At `outlinePct` 25 the outer ring radius is about 25 px for a 100 px line, so samples are about 10 px apart. The outline is scalloped and shows gaps between stamps.
- The first ring is at `radius`, then `radius - radius/2`, and so on, so there are only 2-3 rings.
- Fix: derive the number of steps from the radius (`steps = max(8, ceil(2*pi*ring/2))`), or clamp the dialog to 15 %. Cost is already about steps x rings x 2 `TextOutW` per line per paint, so raising the count needs a cache, e.g. render the outlined line into a bitmap only when the text changes.

### 13. Dialog sizing is not DPI-v2 aware (CONFIRMED)

File: `dialogs.cpp:185,179-181`.

- `AdjustWindowRectEx` and `SystemParametersInfoW(SPI_GETNONCLIENTMETRICS)` use system-DPI metrics, so caption size and font metrics are off on a monitor whose DPI differs from the primary monitor's DPI at launch (the app is PerMonitorV2 per the manifest).
- Result: slightly clipped client area or wrong spacing. Not fatal.
- Fix: use `AdjustWindowRectExForDpi` and `SystemParametersInfoForDpi`.

### 14. Dialog has no initial focus or `DefDlgProc` (CONFIRMED)

File: `dialogs.cpp:208-216`.

- The class is a plain WS_POPUP with its own `DlgProc` and no `DefDlgProc`. `IsDialogMessage` still handles Tab, Esc and Enter, and Enter falls back to IDOK.
- But no control is focused on open, and `DM_SETDEFID` default-button tracking is not done, so the default-button highlight stays on OK even when focus is on Apply or Cancel.
- In the Prefill dialog the operator has to click into the edit control before typing. `SetFocus(first control)` after `build()` fixes it.
- Also `BN_DOUBLECLICKED` on the owner-drawn colour swatches is not filtered, because the handler ignores `HIWORD(wp)`.

### 15. Failed detection counts as a detection (CONFIRMED)

File: `transcriber.cpp:482` and `:539-542`.

- If `DetectPlEn` returns empty (whisper error, or `whisper_lang_id` failure), `runLang` falls back to `candidateLang` or "en", and that value then goes through the lock logic as if it were a detection.
- Two failures in a row with n >= 3 s lock the language to "en" for the utterance.
- Fix: treat an empty result as "no vote" and skip the lock update.

### 16. Prefill whitespace and length (CONFIRMED)

Files: `main.cpp:372-378` (`flat`), `dialogs.cpp:269-270`.

- The edit control returns "\r\n", and `flat` replaces each character, so each line break becomes two spaces. Harmless but wasteful tokens, and the prompt differs from what the user typed.
- `EM_LIMITTEXT 400` counts UTF-16 units, not tokens (see #3). The advice text says "about 400 characters" without explaining that a prefill plus tail can exceed the budget.
- The prefill is chosen per decode pass from `runLang`. In Auto mode before the lock, the prompt can alternate between the EN and PL prefill from step to step as detection flips.

### 17. No single-instance guard and no crash containment (PLAUSIBLE)

- There is no mutex. Two launches double-open the mic and fight for the tray.
- There is no `try`/`catch` around the worker loop, no `SetUnhandledExceptionFilter`, and no watchdog. A `bad_alloc` or a ggml `abort()` (for example under memory pressure while loading a new model with the old context resident) ends the process and the captions vanish.
- Suggestion: a named mutex, plus a tiny parent-side restart loop (or `--supervise`) that relaunches within a second and reloads the last settings.

### 18. Registry writes on the UI thread (CONFIRMED)

File: `main.cpp:181-215`.

- `SaveSettings` writes about 30 values on every mouse-wheel tick, resize or menu click.
- Return values are ignored.
- On a slow or locked-down profile (roaming, AV scanner) this can stall the UI thread.
- Suggestion: debounce on a 1 s timer, and write once at exit.

---

## Nits

### 19. Trailing paragraph break gives a blank last line (CONFIRMED)

File: `main.cpp:790-795` with `transcriber.cpp:444`.

- After a pause of at least 2 s, `committed_` ends with "\n" and the tentative text is empty.
- `WrapLines` returns a final empty span, so bottom alignment puts a blank line at the bottom and the last spoken line moves up.
- With "1 line" the caption goes blank after 2 s of silence; with N lines the text scrolls up by one.
- This may be intended as roll-up clearing; if not, drop trailing empty spans when there is no tentative text.

### 20. README says FontPt is clamped 8-96; code clamps 8-160 (CONFIRMED)

Files: README registry table vs `main.cpp:151`.

---

## Checked and found OK

Verified, no defect:
- GDI handles are balanced in `Paint` (both paths), `DrawLevelBar`, `SnapToBottom`, the dialog fonts and brushes, the clip region and the menus (submenus freed through `DestroyMenu(m)`). `CreateCompatibleBitmap` failure is benign.
- `RebuildFonts` is never called while a font is selected into a live DC.
- `WrapLines` edge cases:
  - empty text gives one empty span;
  - "\n\n" gives empty paragraphs and blank lines;
  - leading and trailing spaces are dropped;
  - trailing spaces at a commit or draft join and the `cIdx` split are correct, including when a space is inserted between committed and tentative (the inserted space is drawn in draft colour);
  - a line that starts after `cIdx` is entirely draft;
  - `outlinePct == 0` gives `outline = 0` with no ring loop, and `OutlinePx` returns 0.
  - CR and tab characters in `full` would render as stray glyphs in `TextOutW`, but Whisper does not emit them.
- `whisper_pcm_to_mel` plus `whisper_lang_auto_detect` on the default state does not corrupt a following `whisper_full`: `whisper_full` rebuilds the mel (`whisper_full_with_state` calls `whisper_pcm_to_mel_with_state`) and clears the kv cache. Only `exp_n_audio_ctx` and timing counters carry over (see #6).
- The prompt string outlives `whisper_full` (local `std::string`).
- The registry round trip for Polish characters is correct (REG_SZ with UTF-16, `RegStr` buffer is 2048 wchars, and `RegStr` terminates the string itself).
- The prompt conversion uses UTF-8 `Narrow`, and `Widen` substitutes bad sequences.
- The tray V4 twin-event handling and `TaskbarCreated` re-add logic look right.
- Dialog `WM_CLOSE`, Esc and Alt+F4 all go through `done`, and Cancel reverts the live preview.
