# Timeline of the originating session

All times are UTC (= Europe/London in winter). Most of the work happened on 2026-11-29. Exact times are known only where a commit, file mtime or message timestamp records them.

## User messages (verbatim, in order)

| # | When | Message |
|---|---|---|
| 1 | 2026-11-29 morning | "Create an Audacity add on for whisper.cpp" |
| 2 | | "[Request interrupted by user]", then: "Never mind. Focus on something else: a Win32 application that shows an always on top window with the whisper.cpp live transcript of text coming in through a particular microphone input (from tray icon selector). No IPC - single EXE. Assume whisper model is provided by user and given via Open file dialog." |
| 3 | | "Periodic screenshots of the application as you write and edit more code please" |
| 4 | | "Starting now" |
| 5 | | "And show me the screenshots. I thought that's obvious." |
| 6 | | "Spin off tasks to Sonnet subagents." |
| 7 | | "Font Candara white with black outline." |
| 8 | | "Remember subagents from now on. As many in parallel as is helpful." |
| 9 | | "List done/remaining." |
| 10 | | "+clarify scope" |
| 11 | | "This is meant to run on an AV desk for roughly subtitling and optionally to-English translating a live speaker." |
| 12 | | "Prep an EXE build to test out. Publish as artifact. Then continue." |
| 13 | | "Reupload. I made it public" |
| 14 | | "Try uploading as public" |
| 15 | | "Publish just the page no binaries. I'll make it public and tell youto continue" |
| 16 | | "Check status now" |
| 17 | | "Try uploading again, I set tools to manual approve." |
| 18 | ~12:15 | "Downloads aren't available in this view error message." |
| 19 | 12:44 | "Add configurable prefill, configurable output display, constrain the languages to Polish and English. Then, continue working." |
| 20 | 2026-12-13 10:22 | "Write a disgustingly comprehensive handover/context transfer package for this, including the ADR and anything else you feel helpful. The target audience is a Claude Opus instance that will resume this work elsewhere. Package as a single ZIP." |
| 21 | 2026-12-13 10:24 | "Also give me a build binary and serve it here in the chat." |

## Work chronology

### Phase 0: Audacity (abandoned)
- Audacity source checkout (`/home/claude/aud`), AppImages 3.7 and 4.0 downloaded, and a mod-script-pipe client (`pipe.py`) written.
- The permission guard **denied running the downloaded AppImage**; this was not worked around.
- The user then redirected to the Win32 app (message 2).

### Phase 1: core app (before commit 1)
- Win32 skeleton: layered topmost window, tray, menus, registry settings.
- WASAPI capture with AUTOCONVERTPCM + fallback converter.
- Transcriber worker with the commit rules.
- whisper.cpp v1.9.6 cross-compiled with MinGW. Hit the `THREAD_POWER_THROTTLING_STATE` compile error, fixed with `mingw_compat.h`.
- Wine bring-up. `free(): invalid pointer` crash, fixed by creating `/run/user/0` + `XDG_RUNTIME_DIR`.
- An early UI preview with stubbed transcription (`/home/claude/preview/preview.exe`) gave the first screenshots.
- Candara + outlined text (message 7). Screenshots sent periodically.
- Sonnet subagents used in parallel for: CMake/Vulkan build, channel selection, filters, docs, reviews.

### Phase 2: AV-desk hardening (commits on 2026-11-29)

| Commit (final hash) | Time | Content |
|---|---|---|
| `5b5d7d2` | 11:28 | Checkpoint before AV-desk features |
| `b324a25` | 11:29 | Hallucination and repetition filters, GPU flag |
| `0f04ad2` | 11:30 | Per-channel input selection |
| `a1a2524` | 11:31 | AV-desk display options (backgrounds, lines, clean output, final-only, snap), channel menu, prompt toggle |
| `1d60851` | 11:34 | No Esc-to-hide (Esc had hidden the window during testing); fix chroma outline bleed with a line limit |
| `ce087cb` | 11:37 | Optional Vulkan GPU variant (lazy loader shim) |
| `3405c63` | 11:39 | Live-show safety: keep the old model on a failed load, stall detection, keyed-background opacity, display-change rescue (review #3 findings) |
| `f98866a` | 11:44 | Docs: AV-desk operator guide |
| `7354441` | 11:47 | Persistent backend label and load-failure warning; screenshots |
| `68d1a33` | 11:58 | Char-loop collapse, two-vote language lock, no temperature fallback |
| `c369346` | 12:00 | Prompt conditioning default off; README |

The commit timestamps are clustered because the history was rewritten with `git filter-branch` to strip `Co-Authored-By` trailers that Sonnet subagents had added. The *work* behind them spanned the earlier hours. Hashes mentioned to the user before the rewrite are dead.

Code reviews during phase 2:
- Review #2 found an unused-variable and leading-space `"\n"` issue in `commitText`; fixed.
- Review #3 (Sonnet) findings, all addressed in `3405c63` and nearby: old model lost on a failed load; opacity forced to 100 % on key backgrounds; display-change rescue; stall detection; tray left-click show-only; 64-channel menu.
- Review #3 also claimed `WM_DPICHANGED` was unhandled. Checked: it was handled, so this was a false positive.

Other fixes in this phase:
- `CollapseCharLoops` mangled "1000000"; the single-byte threshold was raised to 12.
- `temperature_inc = 0.4` was tried and reverted.
- Prompt conditioning A/B: 24 runs.

### Phase 3: release (c369346), about 11:50–12:15

Test build zips, SHA256SUMS and TEST-BUILD-NOTES were prepared, then the page went through these steps:
1. **First page:** private `6pp5owNy…`.
2. **Public assets:** the user made it public, but the public asset upload returned 422.
3. **New page:** "publish just the page" produced page `4J7QHC4b…`, which the user made public.
4. **First EXE upload:** blocked by the permission guard. I stopped and explained.
5. **Retry:** the user set approvals to manual, and the upload succeeded.
6. **Mobile:** the user reported "Downloads aren't available in this view". Direct `/_blob` links and Copy-link buttons were added, and the page was republished at version `1795954408-b2c3`.

The source zip `whisperlive-src-c369346.zip` was sent, followed by a long status report (`context/LAST-REPORTS-TO-USER.md` §1).

### Phase 4: prefill / display / PL-EN (0a06af2), 12:44–12:57, run by Sonnet 5.5

The user switched the model to Sonnet 5.5 for this turn.
- Transcriber changes:
  - `prefillEn` / `prefillPl` options;
  - `DetectPlEn`;
  - pl/en-only run language;
  - fixed the brace bug in `candidateLang`.
- New `src/dialogs.{h,cpp}`. The first compile failed on the `IDC_*` macro clash; the IDs were renamed to `WLD_*`.
- `main.cpp`: `DisplayCfg`, `WrapLines` + `TextOutW` rendering, menu items, test hooks, 3-entry language table.
- Tests:
  - dialog screenshots;
  - a live centred-yellow run;
  - a language matrix;
  - prefill runs. The `.reg` UTF-16 import was needed because `wine reg add` mangled Polish.
- The prefill dialog intro text was clipped. Fixed by repositioning the controls, rebuilt, and re-shot (`prefill_dialog2.png`).
- All 3 CMake variants rebuilt and `release2/` packaged.
- Commit `0a06af2` at 12:56, with the 🖥️ body and no trailers.
- Screenshots and the source zip sent, plus the report (`context/LAST-REPORTS-TO-USER.md` §2).

### Phase 5: handover (2026-12-13), run by Opus 5.5

- The session was linked to the user's computer (desktop app). Not used.
- The three `0a06af2` build zips were sent in chat (message 21).
- Two Sonnet subagents wrote `docs/CODE-REFERENCE.md` and `docs/REVIEW-0a06af2.md` in parallel. Opus wrote the rest of this package.
