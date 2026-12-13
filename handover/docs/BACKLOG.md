# Backlog (ranked). Nothing here has been agreed with the user except where marked [asked].

Ranking rule: live-show safety > real-Windows validation > correctness > operator UX > features. Ask the user before large features. He has asked for nothing beyond the items marked done.

## Tier 0: before anyone uses 0a06af2 at a show
1. Fix the P0 dialog issues: WM_QUIT swallowing and tray/menu re-entrancy during dialogs (KNOWN-ISSUES §1).
2. Fix the P1 items:
   - prefill truncation order;
   - colour-key collisions;
   - `whisper_full` failure loop;
   - fallback "en" counting as a detection.
3. Update the README stale sections and TEST-BUILD-NOTES (KNOWN-ISSUES §2).
4. Run the real-Windows checklist (TESTING §6). The user's linked computer, if it's Windows, is the obvious place. **Ask before running EXEs there.**
5. Upload the fixed build to the public page, or send it in chat (his latest preference), with notes.

## Tier 1: robustness and verification
6. Windows CI (GitHub Actions `windows-latest`): MSVC + MinGW build, plus a headless `--wav` smoke run. Needs the repo pushed to `pandruszkow-vibe`. **Ask first.**
7. Host-side unit tests for `textfilter.h` and a refactored, pure `WrapLines`.
8. A CPUID check in the AVX2 EXE with a friendly message pointing to compat.
9. Single-instance guard (named mutex) plus bringing the existing window forward.
10. Put the git hash into VERSIONINFO and show it in the menu header.
11. Capture thread join with a timeout (R#8).
12. Bound `committed_` memory over long sessions.

## Tier 2: quality of captions
13. Cut `DetectPlEn` cost:
    - detect once per utterance on ≥2 s, then trust it;
    - or keep the language across commits until a confidence drop;
    - add an operator-set "Auto prefers Polish" bias.
14. Neural VAD: integrate whisper.cpp's Silero VAD (`ggml-silero-v5.1.2.bin`, 885 KB). It could be **embedded as a resource**, which keeps "single EXE" and doesn't add a second Open dialog. Replace or augment the energy gate.
15. Tentative-text stability (LocalAgreement-2: show only the prefix that two consecutive passes agree on, in grey). Fewer visible rewrites, without the "Final text only" delay.
16. URL/domain hallucination filter; expand the PL stock-phrase list from real-world Polish runs.
17. Per-language prefill token counter in the dialog.

## Tier 3: AV-desk features (ask before building)
18. Caption output beyond the window, in-process only (no IPC rule):
    - an SRT/VTT log with timestamps;
    - a text file that rewrites the last N lines, for vMix/OBS "text from file";
    - possibly vMix TCP/HTTP API or OBS websocket. Network is in-process, but it's a scope change: ask.
19. A hotkey (global, configurable) to blank/unblank the captions, for an operator emergency.
20. Profanity/mask list.
21. Better transparent mode via `UpdateLayeredWindow` per-pixel alpha (smooth edges, any outline colour).
22. Direct2D/DirectWrite renderer if Candara-in-GDI looks poor on real Windows.
23. A portable INI mode (settings beside the EXE when a `WhisperLive.ini` exists).
24. A GPU device chooser for the Vulkan build.
25. Code signing (needs the user's certificate).

## Housekeeping (pending user's word)
- Delete the stale private page `6pp5owNyKMLaxKGyhE7REJ`.
- Remove the unused `7354441` and old `c369346` assets from the public page after publishing a newer build.
- Unify zip naming (BUILD-AND-RELEASE §2).
- Push the repo to `pandruszkow-vibe` (private?) and record the remote in HANDOVER.
