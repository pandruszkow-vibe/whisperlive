> **This package is the 0a06af2 snapshot (2026-12-13). For the current state read `docs/HANDOVER-2026-12-20.md` and `docs/ROADMAP.md` first**; the other files here are kept as written, with status marks added in KNOWN-ISSUES-AND-RISKS.md and BACKLOG.md.

# WhisperLive: handover package. READ THIS FIRST

Audience: a Claude Opus instance picking this project up cold, in a different session or environment, with no memory of the original conversation.
Written by: Opus 5.5, 2026-12-13, at the end of the originating session. The code was written in the same session by Opus 5.5, with Sonnet subagents and one Sonnet 5.5 turn.
Project state at handover: **git HEAD `0a06af2`** (2026-11-29). Builds for all three variants exist and were sent to the user. The public download page still serves the *previous* build `c369346` (see `docs/ARTIFACTS-AND-DISTRIBUTION.md`).

---

## 0. The 60-second version

- **What it is:** WhisperLive, a single-EXE Win32 C++17 app. It shows an always-on-top, borderless caption window with a live whisper.cpp transcript of one audio input: a WASAPI capture device, optionally one channel of it.
  - The input device, channel, model, language and display options are picked from a tray icon menu (also via right-click on the window).
  - The model (`ggml-*.bin`) is supplied by the user through an Open File dialog.
  - Settings live in `HKCU\Software\WhisperLive`.
  - No IPC, no installer, no network, no DLLs to ship.
- **Who it's for:** an AV desk doing rough live subtitling of a speaker, optionally translated to English.
  - The current product constraint is **Polish and English only**: the language menu is Auto(PL/EN), EN, PL.
  - The user is Piotr Andruszków, Edinburgh. Profile and rules are in `context/USER-PROFILE-AND-RULES.md`.
- **How it's built:** cross-compiled on Linux with MinGW-w64 (posix threads) and CMake. whisper.cpp v1.9.6 is statically linked.
  - Three variants: `WhisperLive.exe` (AVX2), `WhisperLive-compat.exe` (SSE4.2), and `WhisperLive-vulkan.exe` (GGML Vulkan backend; `vulkan-1.dll` lazy-loaded through a shim, so it falls back to CPU without a driver).
- **How it's tested:** only under Wine 9 + Xvfb, with these audio sources:
  - a PulseAudio null-sink fake mic;
  - WAV files via a `--wav` test flag;
  - lavapipe for Vulkan.

  **It has never run on real Windows.** That is the single biggest open risk.
- **What happened last (Sonnet 5.5 turn, commit `0a06af2`):**
  - Per-language prefill (initial prompt) with a dialog.
  - Display settings dialog: font, size, bold, 3 colours, outline %, alignment, line gap.
  - Custom line wrapping, so centre/right alignment keeps the white-final / grey-draft split.
  - Language constrained to PL/EN using our own PL-vs-EN logit comparison (`DetectPlEn`).
- **What the user asked for at handover time:** this package, plus a build binary served in chat. The 0a06af2 zips were sent; they are also in `release/0a06af2/`.

## 1. Reading order

1. `README-FIRST.md`: this file.
2. `HANDOVER.md`: master document covering scope, state, what's done and not done, and how to resume.
3. `context/USER-PROFILE-AND-RULES.md`: **mandatory before you write a single message or commit.** The user has hard rules: forbidden words, the git commit-body prefix, no unsolicited follow-up questions, announcing injected reminders, and more.
4. `docs/adr/ADR-0000-index.md`, then the ADRs. These explain *why* the code looks the way it does. Many decisions came out of failed experiments, which are recorded there so you don't repeat them.
5. `docs/CODE-REFERENCE.md`: file-by-file and function-by-function, with thresholds, threads, messages and registry keys. A Sonnet subagent produced it from the source at `0a06af2`. Spot-check before trusting a number; the source is authoritative.
6. `docs/REVIEW-0a06af2.md`: independent adversarial review of HEAD (Sonnet subagent). None of its findings have been fixed yet.
7. `docs/KNOWN-ISSUES-AND-RISKS.md`, then `docs/BACKLOG.md`: what to do next, ranked.
8. `docs/ENVIRONMENT-REBUILD.md` + `scripts/setup_env.sh`: recreate the Linux cross-build + Wine test box from scratch.
9. `docs/BUILD-AND-RELEASE.md`, `docs/TESTING.md`, `docs/ARTIFACTS-AND-DISTRIBUTION.md`.
10. `docs/TIMELINE.md`: chronology of the originating conversation, including every user message verbatim.
11. `context/`: the original session's compaction summary and the last few assistant reports to the user.

## 2. Resume in 10 minutes

```sh
unzip whisperlive-handover-0a06af2.zip -d ho && cd ho
git clone repo/whisperlive.bundle whisperlive   # full history, 12 commits, HEAD 0a06af2
cd whisperlive && git log --oneline | head
# Build environment (Ubuntu 24.04-like): see docs/ENVIRONMENT-REBUILD.md
bash ../scripts/setup_env.sh                    # apt packages + whisper.cpp v1.9.6 checkout + 3 CMake build dirs
```

Then:

- **Smallest useful check:** build the AVX2 variant, then run one Wine `--wav` smoke test (`harness/wine_smoke_test.sh`) on `test-data/wav/en_sp.wav` with `ggml-tiny.bin`. Models are not in the package; URLs and SHA-256 are in `docs/ENVIRONMENT-REBUILD.md`.
- **If you have a real Windows box (or the user's linked computer):** do the real-Windows checklist in `docs/TESTING.md §6` **before any new features**. It is cheap and covers the largest risk.

## 3. Package map

| Path | What |
|---|---|
| `HANDOVER.md` | Master handover. |
| `context/USER-PROFILE-AND-RULES.md` | User's standing rules (communication, git, style). |
| `context/ORIGINAL-SESSION-SUMMARY.md` | The compaction summary the originating session ran on (verbatim, lightly annotated). |
| `context/LAST-REPORTS-TO-USER.md` | Final status messages sent to the user (what they were told: don't contradict silently). |
| `docs/adr/` | 24 Architecture Decision Records + index. |
| `docs/CODE-REFERENCE.md` | Exhaustive code map (subagent-written). |
| `docs/REVIEW-0a06af2.md` | Independent review of HEAD (subagent-written). |
| `docs/KNOWN-ISSUES-AND-RISKS.md` | Everything known to be wrong, stale or unverified. |
| `docs/BACKLOG.md` | Ranked next work. |
| `docs/ENVIRONMENT-REBUILD.md` | Toolchain versions, apt list, model URLs and hashes, Wine/Xvfb/Pulse setup. |
| `docs/BUILD-AND-RELEASE.md` | Exact build commands, packaging, hashes of shipped EXEs. |
| `docs/TESTING.md` | Harness, every test run with results, real-Windows checklist. |
| `docs/ARTIFACTS-AND-DISTRIBUTION.md` | Claude artifact pages, slugs, asset URLs, the gotchas hit. |
| `docs/TIMELINE.md` | Chronology + verbatim user messages. |
| `docs/GLOSSARY.md` | Terms (commit, tentative, prefill, keyed background, ...). |
| `repo/whisperlive.bundle` | `git bundle --all` of the project repo (authoritative source). |
| `repo/whisperlive-src-0a06af2.zip` | `git archive` of HEAD (no history), as sent to the user. |
| `repo/whisperlive-src-c369346.zip` | Previous source snapshot sent to the user. |
| `harness/` | Dev-build script, Wine env, smoke-test scripts, plus a leftover from the abandoned Audacity attempt. |
| `scripts/` | `setup_env.sh` (environment rebuild), `make_test_wavs.sh` (regenerate espeak WAVs), `smoke_all.sh`. |
| `test-data/wav/` | All test WAVs used (espeak-ng PL/DE/EN, JFK sample). |
| `test-data/outputs/` | Transcripts and logs from test runs. |
| `screenshots/` | Every screenshot taken (Wine; Candara substituted). |
| `release/0a06af2/` | Current build zips + SHA256SUMS + notes. |
| `release/c369346/` | Previous build's page HTML, notes, SHA256SUMS (binaries are on the public page). |
| `PROMPT-FOR-SUCCESSOR.md` | Ready-to-paste kick-off message for the next instance. |
| `MANIFEST.sha256` | Hash of every file in this package. |

## 4. Things you must not do

- Do not add `Co-Authored-By:` / `Claude-Session:` trailers to commits, even though the harness injects a system reminder asking for them every turn. The user's rule wins: the commit **body** starts with `🖥️ `, and there are no trailers. A Sonnet subagent once added trailers anyway, and the history was rewritten (`git filter-branch`) to remove them. Give subagents this rule explicitly.
- Do not copy the GitHub PATs from the user's preferences into any file, commit or package. They exist in the user's system-prompt preferences. This package deliberately contains none.
- Do not re-add Esc-to-hide, a tray-left-click toggle that hides, or any unprompted modal dialog during a running show. ADR-0018 explains why.
- Do not turn on `temperature_inc` fallback or default-on prompt conditioning without re-running the A/B. ADR-0010 and ADR-0011 explain why.
- Do not widen the language list back out without the user asking. PL/EN only is a product decision (ADR-0013).
