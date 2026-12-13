# Compaction summary the originating session ran on (verbatim)

The originating conversation ran out of context once, on 2026-11-29 around 12:20. The harness replaced the earlier turns with the summary below. Everything after it (the 0a06af2 turn and the 2026-12-13 handover) happened on top of this summary, so this is exactly the knowledge the later turns had.

Annotations added on 2026-12-13 are marked **[2026-12-13: …]**.

---

1. Primary Request and Intent:
   - The original request ("Create an Audacity add on for whisper.cpp") was abandoned by the user ("Never mind").
   - Current project, as the user stated it: "a Win32 application that shows an always on top window with the whisper.cpp live transcript of text coming in through a particular microphone input (from tray icon selector). No IPC - single EXE. Assume whisper model is provided by user and given via Open file dialog."
   - Later additions:
     - Screenshots of the app should be shown periodically, as the code is written and edited (sent with SendUserFile).
     - Font: Candara, white with a black outline.
     - Use Sonnet subagents in parallel from now on.
     - The tool is for an AV desk, roughly subtitling a live speaker and optionally translating to English.
     - Prepare a test EXE build and publish it as an artifact.
     - The page must be public. The user wanted the zips uploaded as public assets.
   - Standing user preferences (system prompt):
     - Very long, candid output; informal register; no essay or conclusion format.
     - No follow-up questions unless solicited.
     - Forbidden words (see USER-PROFILE-AND-RULES.md).
     - Reminders must be announced.
     - Git: no Co-Authored-By headers. Prefix the commit body (not the headline) with "🖥️ ". Self-attribute as "Opus 5.5".
     - Prefer cloning Git repos locally.

2. Key Technical Concepts:
   - Win32 C++17, GDI, layered window with colour key, a tray icon using NOTIFYICON_VERSION_4, and registry settings.
   - WASAPI shared-mode capture: AUTOCONVERTPCM to 16 kHz mono; fallback converter with biquad low-pass and linear resampler; channel-select mode; stall detection.
   - whisper.cpp v1.9.6 statically linked, CPU/AVX2, a compat build (SSE4.2), and a Vulkan build.
   - Vulkan loaded lazily through a small shim (cmake/vk_loader_shim.c), so vulkan-1.dll is not an import.
   - Live commit logic in the Transcriber worker:
     - Tentative text is re-run about every 0.6 s.
     - Commit on 0.8 s silence, on a partial commit at 8 s, or at 25 s.
     - A pause of 2 s or more gives a paragraph break, measured in audio time.
     - Adaptive energy gate.
     - Trailing silence is trimmed to about 0.2 s before the final pass.
     - Lone clicks are discarded.
     - Auto-language lock needs two agreeing detections.
     - Lag guard drops a backlog over 8 s.
     - Hallucination filter plus loop collapse (textfilter.h).
     - Prompt conditioning is off by default.
   - Cross-compile from Linux with MinGW-w64 (posix threads) and a force-included cmake/mingw_compat.h.
   - Testing under Wine 9, Xvfb, PulseAudio null sink plus virtual mic, and espeak-ng WAVs. The WAV test source is the --wav flag.
   - Claude artifacts: publish_files (no zips), upload_asset (zips as assets, with shared_live public), declare_capabilities (downloads, assets), and the downloads capability, which is unavailable in the mobile view.

3. Files and Code Sections:
   - /home/claude/whisperlive/ (git repo; HEAD c369346 after history rewrite). **[2026-12-13: HEAD is now 0a06af2; see HANDOVER.]**
     - src/main.cpp: UI.
       - Window, tray, menus, registry settings, painting (DrawOutlined, outline radius about 7.5% of line height), background modes (enum Bg: DARK, BLACK, GREEN, TRANSPARENT with kKey RGB(0,0,1) and hover-reveal), clean output, final-text-only, MaxLines, SnapToBottom, channel menu (ID_CHAN_MIX=500, ID_CHAN_BASE=501 up to 64), the device timer (kTimerDevice 2 s), WM_DISPLAYCHANGE.
       - CLI flags: --model, --wav, --test-exit-after, --test-out, --no-prompt.
       - Registry values: Background, CleanOutput, HideTentative, MaxLines, Channel (stored +1), UsePrompt (default 0), and others.
     - src/capture.cpp/.h:
       - `Start(deviceId, int channel, SamplesFn, StatusFn)` and `Channels()`.
       - Out-of-range channel fails visibly; the mix path divides by sqrt(channels).
       - Stall detection fails after 4 s without packets.
       - The status text says "retrying".
     - src/transcriber.cpp/.h: worker loop, Options{language, translate, fast, usePrompt=false}, the status line with backend label and the load-error warning, AbortCallback.
     - src/textfilter.h: Lower, Normalize, IsHallucinationPhrase, CollapseRepetition, and CollapseCharLoops. The last was unit-tested; single bytes need 12 repeats, units of 2–8 bytes need 6.
     - src/icon.cpp/.h, src/app.rc, src/app.manifest, src/app.ico.
     - tools/make_icon.py, tools/wine_smoke_test.sh.
     - CMakeLists.txt: options WL_AVX2 and WL_VULKAN, plus WL_VULKAN_HEADERS_SRC. Also cmake/mingw-w64-x86_64.cmake, cmake/mingw_compat.h, cmake/vk_loader_shim.c.
     - README.md: AV desk quick setup, model table, registry table, limitations. The committed README states that prompt conditioning is off by default.
     - shots/ (screenshots), LICENSE (MIT, Opus 5.5), .gitignore.
   - Final commit sequence (hashes after filter-branch): 5b5d7d2 (checkpoint), b324a25 (filters), 0f04ad2 (channel), a1a2524 (AV UI), 1d60851, ce087cb (Vulkan), 3405c63 (live-show safety), f98866a (docs), 7354441 (status/screenshots), 68d1a33 (loop collapse and language lock), c369346 (prompt default off).
   - Build dirs: /home/claude/cmbuild-avx2, cmbuild-compat and cmbuild-vulkan (CMake); quick dev build via /home/claude/harness/build.sh into /home/claude/wl/dev.
   - /home/claude/release/: stripped EXEs in bin/, zips dl/*-win64-testbuild-c369346.zip, SHA256SUMS.txt, TEST-BUILD-NOTES.txt.
   - /home/claude/release-page/index.html: the published download page.
   - /home/claude/whisperlive-src-c369346.zip: source zip, sent to the user.
   - Current published EXE SHA-256s (stripped):
     - WhisperLive.exe 93b2452ab4410456d3d55ddda555e81aae6f894dd71122313ec02cf675dc7295
     - WhisperLive-compat.exe e59e41e1fe575958fdc8df4f559588d0ba818f7c37c7ceb39e9f0f9a69bbf550
     - WhisperLive-vulkan.exe a9f6d3ade76f07644064b075d2a0a74de4e870e62f33c8d326e25d33a4e5ed19
   - Public page asset URLs for build c369346:
     - avx2: /_blob/9535ecd2e97bd31c1b2087e59dd2f7a0
     - compat: /_blob/4343b062b7cd754ad6e14ca60835bca8
     - vulkan: /_blob/3b458bbe18fc1a9f078a278f50e33c04
   - Harness (not shipped): /home/claude/harness/wenv.sh (Wine env: XDG_RUNTIME_DIR=/run/user/0, WINEDEBUG=-all, WINEPREFIX=/root/.wine, DISPLAY=:99, W=/usr/lib/wine/wine64), pipe.py, build.sh. Models are in /home/claude/models/ (tiny, tiny.en, small.en, silero VAD), and test audio is in /home/claude/wl/test.wav and /home/claude/smoke/wav/.

4. Errors and fixes:
   - Wine crash "free(): invalid pointer": fixed by creating /run/user/0 and setting XDG_RUNTIME_DIR.
   - ggml-cpu.c compile error (THREAD_POWER_THROTTLING_STATE missing): fixed with the force-included mingw_compat.h.
   - Esc hid the window during testing, which led to removing Esc-to-hide for AV safety.
   - A false-positive in CollapseCharLoops (numbers like 1000000): fixed with a 12-repeat threshold for single bytes.
   - Chroma-green outline bleed above the clip: fixed by insetting the clip top by the outline width when a line limit is set.
   - temperature_inc=0.4 caused slow steps and dropped utterances: reverted to 0.0.
   - The prompt conditioning A/B led to default off.
   - Trailers added by subagents: removed via git filter-branch.
   - The unused-variable/leading-space "\n" issue in commitText was fixed in review #2.
   - Review #3 findings addressed:
     - Old model kept on a failed load.
     - Opacity forced to 100% on key backgrounds.
     - Display-change rescue.
     - Stall detection.
     - Tray left-click only shows.
     - 64-channel menu.
   - Review #3 claimed WM_DPICHANGED was missing; I verified it was already handled.
   - Artifact errors:
     - publish_files refused .zip, so zips go through upload_asset.
     - The first page stayed owner-only (422 on the public upload), so I created a new page.
     - My permission guard blocked the first public EXE upload. I stopped, explained, and retried only after the user set approvals to manual; it then succeeded.
     - The first guard denial, running the downloaded AppImage, was not worked around.
     - The user reported "Downloads aren't available in this view": added direct links and a Copy link button.

5. Problem Solving:
   - Solved: the full app works end to end under Wine with the real WASAPI path, the --wav path, the multilingual model, translation, language pinning, channel select (WAV test), the Vulkan variant (software Vulkan under Wine), and the compat variant. EXEs are fully static and import only system DLLs; the compat EXE has zero ymm instructions.
   - Open limits:
     - Nothing has been tested on real Windows (Candara, tray clicks, real interfaces/Dante, GPU detection, mixed-DPI projector, SmartScreen).
     - The MSVC build was never compiled.
     - Auto-language is unreliable on tiny models; the advice is to set the language explicitly.
     - Speed figures come from a contended 2-core sandbox.

6. All user messages: see docs/TIMELINE.md (identical list).

7. Pending Tasks (at that time):
   - No explicit open tasks remain. Tasks 4 and 5 were marked completed.
   - Optional housekeeping offered to the user: delete the old private page 6pp5owNyKMLaxKGyhE7REJ, and remove the unused 7354441 zips from the public page.

8. Current Work (at that time):
   - The final user message was the "Downloads aren't available in this view error message." report. In response I updated /home/claude/release-page/index.html:
     - Added a ".direct" line under each download row with an absolute /_blob link and a "Copy link" button.
     - Reworded the unavailable-downloads message to: "This view can't save files (the Claude mobile app usually can't). Use the direct link below, or open this page in a desktop browser."
     - Syntax-checked it with node and dry-ran it, then republished to the public artifact (version 1795954408-b2c3, shared_live public).
   - I then wrote the long final status message listing features, decisions, limits and housekeeping. The source zip had been delivered just before, and the task list was completed.

9. Optional Next Step (at that time):
   - None is required. If the user reports that the direct links also fail, the next step is to open the page in a desktop browser or host the zips elsewhere (for example a GitHub release) and link to that URL; I could also delete the stale private page if asked.
