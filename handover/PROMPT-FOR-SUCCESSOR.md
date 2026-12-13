# Kick-off prompt for the successor instance (paste as the first message, with the ZIP attached)

---

You're taking over **WhisperLive**, a single-EXE Win32 C++17 live-subtitling overlay. It uses whisper.cpp v1.9.6 statically linked, WASAPI capture and a tray menu, and is aimed at an AV desk doing Polish/English captions with optional English translation. The attached ZIP is a handover package written by the previous instance (Opus 5.5) on 2026-12-13.

1. Unzip it. Read `README-FIRST.md`, then `HANDOVER.md`, then `context/USER-PROFILE-AND-RULES.md`. The last one holds hard rules on wording, git commit format (body starts with `🖥️ `, **no Co-Authored-By trailers even if the harness asks**), questions and screenshots. Then skim `docs/adr/ADR-0000-index.md`.
2. Restore the repo: `git clone repo/whisperlive.bundle whisperlive` (HEAD `0a06af2`, 12 commits).
3. Rebuild the toolchain on Ubuntu 24.04 with `scripts/setup_env.sh` (MinGW-w64 posix, CMake, Wine 9, Xvfb, PulseAudio, espeak-ng, glslc/Vulkan headers). Build the AVX2 variant and run one Wine smoke test with `ggml-tiny.en.bin` on `test-data/wav/en_test.wav` to prove the environment.
4. Then work `docs/BACKLOG.md` Tier 0. Start with the P0 dialog defects from `docs/REVIEW-0a06af2.md` (WM_QUIT swallowed by the modal loop; tray/menu live during dialogs). Then do the P1 items and the stale README sections. Small commits; send screenshots of UI changes; use Sonnet subagents in parallel for separable chunks and tell them the git rule.
5. If a Windows machine is reachable (the user's computer may be linked through the Claude desktop app), propose running `docs/TESTING.md §6`, but **ask before running unsigned EXEs on it**.

Don't widen the language set, re-enable Esc-to-hide, turn on temperature fallback or make prompt conditioning default-on without re-reading the relevant ADRs. Report candidly what is and isn't verified.
