# Known issues, stale docs, and risks at 0a06af2

Sources:
- **[R#n]**: `REVIEW-0a06af2.md` finding n (Sonnet subagent, 2026-12-13).
- **[G#n]**: `CODE-REFERENCE.md` §8 gotcha n.
- **[T]**: testing.
- **[S]**: stated to the user earlier.

**Status note (2026-12-20):** the original text below is the 0a06af2 snapshot and is kept; the last column of §1 and the markers in §2-§3 give the status at 8d5bd85. Verification wording follows the commit bodies (Wine-reproduced / Wine-tested / compile-only). Verify each item before relying on it. Subagent findings marked PLAUSIBLE are unrun.

## 1. Defects (ranked)

| Pri | Item | Source | Notes / suggested fix | Status as of 2026-12-20 |
|---|---|---|---|---|
| P0 | **Modal loop swallows `WM_QUIT`.** Exit chosen while a settings dialog is open leaves a headless process holding the mic. | R#1 (CONFIRMED) | In `RunModal`: `BOOL r = GetMessageW(...); if (r == 0) { PostQuitMessage(int(m.wParam)); break; } if (r < 0) break;`. Also make Exit close any open dialog first. | FIXED 2b9d54d (re-posts WM_QUIT). Reproduced first: shipped 0a06af2 with --test-open-display/--test-open-prefill + --test-exit-after 12 was still running, windowless, at 60 s; fixed build exits in about 19 s. Re-run on every later build (tools/test/p0test.sh) |
| P0 | **Tray and menu stay live while a dialog is open.** Dialogs can nest, an inner dialog re-enables the owner while the outer is open, and Load model / Clear / Exit run mid-dialog. | R#2 (CONFIRMED) | Global `g.modalOpen` flag: when set, the tray click brings the dialog to the front instead of showing the menu, and `OnCommand` refuses re-entry. | FIXED 2b9d54d (modalDepth guard: tray/menu/commands bring the open dialog forward). Exit path Wine-tested; tray-click-during-dialog not exercised under Wine |
| P1 | **Prefill truncated first.** whisper keeps only the last ~223 prompt tokens (whisper.cpp:7314). Prefill + context tail can exceed that, and the prefill is what gets cut. | R#3 (CONFIRMED) | Put the tail first and the prefill last, or cap the tail so prefill + tail fit under about 200 tokens (tokenise with `whisper_tokenize`). Show a token count in the dialog. | FIXED 52732d7 (prefill last in prompt; Wine/compile, no model-level check stated) |
| P1 | **Colour-key collisions.** A text, draft or outline colour equal to RGB(0,0,1) vanishes in transparent mode. Non-black outlines produce dark AA fringes that aren't keyed. Green text on a green background gets keyed out. | R#4 (CONFIRMED) | Clamp user colours away from the key (e.g. RGB(0,0,1) → RGB(0,0,2)). Warn in the dialog when the colour is close to the background or key colour. | FIXED 4d3b80c for key collisions and keyed backgrounds (compile-only); dark AA fringes with a non-black outline in transparent mode remain OPEN |
| P1 | **Persistent `whisper_full` failure loops.** A non-abort nonzero return `continue`s with state unchanged, giving a 50 ms hot loop, frozen captions and a stale status. | R#5 (CONFIRMED path, rare trigger) | Count failures. After N, drop `pending` and show an error in the status line. | FIXED 52732d7 (status "!! Inference error N", 1-5 s backoff, drop after 3; compile-only, not reproduced) |
| P1 | **`DetectPlEn` can't be aborted and uses a stale `audio_ctx`.** It runs under the previous call's `audio_ctx` (Fast mode) with no abort callback, so model load or exit waits for it. | R#6 | Pass explicit params: whisper.cpp's `whisper_lang_auto_detect` has no params struct. Options are `whisper_set_mel` + a manual encode, setting `state->exp_n_audio_ctx` through a dummy `whisper_full`, or accepting it and documenting. Also consider caching the detection across passes (cost). | PARTLY FIXED 18235e4 (not started while an abort is pending); stale audio_ctx and non-abortable pass remain, documented |
| P2 | **Roll-up reflow.** As the 2000-char tail window slides, the first line's break moves and can shift visible lines in a long paragraph. | R#7, G#2 (PLAUSIBLE) | Cut the tail at a `\n`, or cut at a line boundary computed by `WrapLines`. Alternatively keep a stable "display epoch" start index that only advances at paragraph breaks. | OPEN |
| P2 | **`StartCapture` joins the capture thread on the UI thread.** A stuck driver freezes the UI, so captions stop repainting. | R#8 (PLAUSIBLE) | Join with a timeout. Detach and leak the stuck thread rather than block the UI. | OPEN |
| P2 | **Dialog opened while the caption window is hidden.** It may be invisible, with the owner disabled. | R#9 (PLAUSIBLE) | Show the owner first, or don't disable a hidden owner. Bring the dialog to the foreground. | FIXED a56f57f (dialog created unowned; hidden-owner path compile-only) |
| P2 | **Fallback `"en"` counts as a detection.** A failed `DetectPlEn` can feed the two-vote lock with `en`. | R#15 | Don't update `candidateLang` on detection failure. | FIXED 52732d7 |
| P2 | **Short Polish clips classed as English in Auto (tiny).** Hallucinated output follows. | T §3.2 | Bias towards PL (e.g. require `p_en > 1.5·p_pl` to choose EN), or let the operator set a preferred default language for Auto. Advise an explicit language. | PARTLY FIXED 18235e4 (EN only if p_en > 10 x p_pl; threshold rests on 7 synthetic clips, needs real speech; Wine-reproduced on tiny) |
| P3 | **Long words not broken.** A word wider than the line is clipped. | R#10 | Break by characters when a single word exceeds `maxW`. | FIXED a56f57f (Wine-tested, wrap screenshots) |
| P3 | **Sparse outline stamping at large outline %.** 16 samples on a large ring leave gaps. | R#12 | Choose steps proportional to the circumference, e.g. `max(8, 2π·r/1.5)`. | FIXED a56f57f (Wine-tested, outline screenshots) |
| P3 | **Dialog DPI.** Sizing isn't per-monitor-DPI aware. No initial focus and no `DefDlgProc`, so Esc/Enter may not behave. | R#13, R#14 | Use `GetDpiForWindow(owner)`, call `SetFocus` on the first control, and consider `DialogBoxIndirect`. | FIXED a56f57f (owner DPI, DefDlgProc, initial focus, Enter/Esc; Wine screenshots; high-DPI compile-only) |
| P3 | **Saved rect accepted when it touches any monitor by 1 px.** | R#11 | Require ≥50 % overlap, like the `WM_DISPLAYCHANGE` rescue. | FIXED a56f57f (>= 50 % overlap; multi-monitor path compile-only) |
| P3 | **Prefill length and CRLF.** CRLF becomes two spaces. `EM_LIMITTEXT 400` counts chars, not tokens. | R#16 | Collapse whitespace runs; show the token count. | PARTLY FIXED 52732d7 (whitespace collapse); token count in the dialog OPEN |
| P3 | **A trailing `\n` gives a blank last line.** In 1-line mode the caption goes blank after a 2 s pause. | R#19 | Arguably desirable for roll-up (it clears the screen), but decide deliberately. Could be an option. | OPEN |
| P3 | **No single-instance guard.** Two instances fight over the registry and the mic. | R#17 | Named mutex, plus bring the existing window forward. | FIXED a56f57f (named mutex Local\WhisperLive.SingleInstance; Wine-tested) |
| P3 | **`--model` and `--no-prompt` persist to the registry.** | G#13 | Keep CLI overrides out of `g.cfg` persistence. | FIXED a56f57f (CLI overrides no longer persist; Wine smoke) |
| P3 | **`ClearTranscript` leaves the pending audio.** The current utterance's draft reappears. | G#21 | Also request a worker reset of `pending`. | FIXED 18235e4 (Clear drops queued audio and the draft, aborts the running pass; Wine/compile) |
| P3 | **`committed_` grows without bound** over a long show. | G#36 | Trim to the last N KB. Note Save transcript needs the full text, so maybe spool to a temp file. | OPEN |
| P3 | **Hallucination filter misses URL-ish junk** ("Bógu.pl", "www.milvam.com"). | T | Drop segments that are entirely or mostly a domain/URL when the audio energy is low, or always in Polish/English live captions. | OPEN |
| P4 | **Registry writes on the UI thread, failures ignored.** | R#18 | Low impact. | OPEN |
| P4 | **Vulkan shim lazy init isn't thread-safe.** | G#42 | Single-threaded in practice. | OPEN |

### 1a. New findings since 0a06af2 (status 2026-12-20)

| Pri | Item | Source | Status |
|---|---|---|---|
| P1 | **Lavapipe is not a usable Vulkan test target.** By default ggml-vulkan ignores CPU-type devices, so the Vulkan EXE under Wine runs on CPU ("CPU (no usable Vulkan GPU found)"), and the earlier TESTING.md claim that it showed a GPU label was wrong. With `GGML_VK_VISIBLE_DEVICES=0` lavapipe is selected ("GPU: llvmpipe") but the first encode took 33 s and failed (rc -6) and a longer run segfaulted. | e6546be, aee36bd, a21f800 | OPEN (inherent). Vulkan inference cannot be tested under Wine here; only device selection can. |
| P1 | **medium latency on the ThinkPad E595 (Ryzen 5 3500U, Vega 8 iGPU).** medium Q5_0 with the Vulkan build: pass about 0.9 s + 0.24 s per buffered second with Fast mode, about 5.5 s flat without; latency 1.5-6 s, one lag-guard drop of 7.8 s. The owner reports nothing below medium is acceptable for Polish. | first real-Windows run, 2026-12-20; `--bench` (890989f, 8d5bd85) | OPEN. Tuning series (threads, flash attention) via `tools/run-bench.bat`; see ROADMAP. |
| P1 | **Decode loops can cost a minute per pass.** In `--bench`, tiny looped 220 tokens on 2 s of audio. | `--bench` | OPEN, mitigation in progress (transcriber work not yet committed). |
| P3 | **Auto-to-Polish bias cost:** quiet or accented English under the 10x threshold shows as Polish. | 18235e4 | OPEN, needs real speech to tune. |

## 2. Stale or wrong documentation (repo README and release notes)

Status 2026-12-20: README items below FIXED in 740cb7b (a Sonnet subagent's edit, reviewed and committed by Opus 5.5; documentation only), and README later extended in a21f800. `TEST-BUILD-NOTES.txt` and the public page remain OPEN (the public artifact page is unchanged; newer test builds went to the owner in chat).

- **README "How live text is committed" → "Auto language"** still describes the pre-0a06af2 behaviour ("whisper.cpp runs a separate language-detection encoder pass… Steps before the 3 s mark still use auto-detect."). It should describe `DetectPlEn` (pl vs en only, every pass until locked).
- **README Display bullet** "Larger text / Smaller text: 2 pt steps, 8-96 pt": the clamp is now 8–160 [R#20].
- **README settings table:** has a duplicated `FontPt` row ("clamped 8-96, default 18") next to the new combined row. Delete the old row.
- **README "Text rendering" section:** describes fixed white/grey/black and "radius about 7.5 %". The defaults are now configurable, and the default outline is 8 %.
- **README mix scaling:** the "Mix all channels sums all of them (scaled by 1/sqrt(N))" claim is true only on the fallback converter path. On the AUTOCONVERTPCM path Windows' own downmix applies [G#29].
- **README limitations:** don't mention the new dialogs or prefill echo risk in the limitations list (only in the menu description).
- **`TEST-BUILD-NOTES.txt` (c369346):** doesn't cover prefill, the display dialog or PL/EN-only.
- **The public page:** still describes and serves c369346.

## 3. Risks (not defects)

1. Never run on real Windows (TESTING §6 checklist). **Update 2026-12-20: first real-Windows data exists.** ThinkPad E595, Ryzen 5 3500U, Radeon Vega 8 iGPU (about 2.3 GB reserved of 8 GB single-channel DDR4-2400, 5.9 GB visible), AMD Adrenalin, Windows 10 Pro 19045. The Vulkan build selects the Vega (log: device type 2, "using Vulkan0 backend"). medium Q5_0: pass about 0.9 s + 0.24 s per buffered second with Fast mode, about 5.5 s flat without; latency 1.5-6 s, one lag-guard drop of 7.8 s. This is one machine and one session; the rest of the §6 checklist (tray, keyers, DPI, hot-plug, long run) is still not done.
2. Tiny-model quality: all Polish results here are tiny + espeak. Real accuracy is unknown; recommend base/small minimum, medium/large-v3 on GPU for translation.
3. Prefill echo on silence: unmeasured.
4. Unsigned EXEs: SmartScreen; some venue IT policies block them.
5. Vulkan on real GPUs: untested (2026-12-20: one iGPU, the Vega 8, works; NVIDIA, discrete AMD, Intel and hybrid laptops still untested) (device choice on hybrid laptops, first-run shader compile time, driver bugs).
6. Transparent mode under OBS/vMix capture: untested; README already steers to green/black.
7. Performance: CPU numbers come only from a contended 2-core VM under Wine.
8. MSVC build never compiled; a Windows-native contributor may hit errors first thing.
9. whisper.cpp pinned at v1.9.6; upstream security and bug fixes are not tracked.
10. The handover itself: `CODE-REFERENCE.md` and `REVIEW-0a06af2.md` are subagent outputs, spot-checked but not line-by-line verified by Opus. The source is authoritative.
