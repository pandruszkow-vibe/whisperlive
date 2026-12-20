# WhisperLive roadmap (as of 2026-12-20)

Goal: live Polish (and English) captions of church services on a **ThinkPad E595** (Ryzen 5 3500U, Radeon Vega 8 iGPU, Windows 10), alongside VideoPsalm, with **whisper medium or larger**. The owner has tested smaller models for Polish and rejects them; that constraint is fixed. Ranking rule (unchanged from the original backlog): live-show safety > real-hardware validation > correctness > operator UX > features.

Status legend: ✅ done · 🔄 in progress · ⏳ next · 💤 later · ❓ needs the owner's decision.

## Phase 0: Fix what was broken at 0a06af2 ✅
Everything from the original Tier 0 list except the real-Windows checklist: dialog `WM_QUIT` hang (P0, reproduced and fixed), modal re-entrancy, prefill truncation, inference-error hot loop, colour-key collisions, Auto PL→EN misdetection (10× bias), single instance, dialog keys/DPI, long-word breaking, outline gaps, CLI overrides persisting, stale README. Details: `docs/HANDOVER-2026-12-20.md` §4.

## Phase 1: Make medium usable on the E595 🔄
Measured on the E595 (medium Q5_0, Vulkan, 2026-12-20): the GPU **is** used, but a pass costs ≈ 0.9 s + 0.24 s per buffered second with Fast mode and ≈ 5.5 s flat without. Caption latency is 1.5–6 s with occasional dropped audio. Causes: the re-transcribe-everything design, single-channel DDR4 (one 8 GB DIMM), and tight RAM (5.9 GB visible; about 1.2 GB available before WhisperLive starts).

| # | Item | State |
|---|---|---|
| 1.1 | Diagnostic log (`%TEMP%\WhisperLive.log` + `-stderr.log`), iGPU label, "Open diagnostic log" | ✅ |
| 1.2 | `--bench` mode, `tools/run-bench.bat` (quantisation × flash attention × threads 7/4/2 × CPU) | ✅ built; ⏳ **owner to run on the E595** |
| 1.3 | Latency-bounded scheduler: online cost model, adaptive commit length, skip tentative passes when behind, per-pass token cap against decode loops | 🔄 Sonnet agent; uncommitted in working tree at handover time |
| 1.4 | Hardware: second 8 GB SO-DIMM (dual channel, 16 GB) | 🔄 ordered from CeX by the owner, arriving the week of 2026-12-27. Re-bench after fitting |
| 1.5 | Show-machine hygiene: close Claude desktop (about 1 GB), Radeon Software UI, Audacity, OneDrive; disable startup items (Acrobat sync, Edge auto-launch, OneDrive, PinIt) | ⏳ owner (advice given; `ram-report.ps1` exists) |
| 1.6 | Pick the default model file and settings from bench results: medium Q5_0 / Q8_0 / f16 vs **large-v3-turbo Q5_0** (large encoder, 4-layer decoder, may beat medium here because this app's decode share is high), flash attention on/off, thread count for GPU builds | ⏳ blocked on 1.2 results |
| 1.7 | ❓ Fast mode default ON for GPU/slow machines (it is the biggest lever; without it every pass encodes the full 30 s window) | ❓ owner's call after 1.3 + 1.6 numbers |
| 1.8 | Thread count for GPU passes as a setting or auto (fewer CPU threads may leave the shared 15 W budget to the Vega) | ⏳ after 1.2 |
| 1.9 | whisper.cpp newer than v1.9.6: evaluate Vulkan/AMD improvements; upgrade only as its own tested change (ADR-0002 pins deliberately) | 🔄 research agent at handover |

## Phase 2: Measure quality, not just speed ⏳
| # | Item |
|---|---|
| 2.1 | Golden transcripts of the owner's recordings with large-v2 (beam 5): `whisperlive-work/golden/` (worship 3:44, sermon 9:30). 🔄 at handover |
| 2.2 | CER/WER harness: run WhisperLive offline (`--wav`, paced in real time) per model/setting and score against golden. Answers "does committing earlier or Fast mode hurt Polish accuracy?" with numbers |
| 2.3 | Collect a small set of real service audio (with consent) as the regression corpus. Recordings of real people stay out of git |

## Phase 3: Fit the service structure 💤
| # | Item |
|---|---|
| 3.1 | Music handling: WhisperLive is for speech (sermons), not worship songs (owner, 2026-12-20; the worship recording is a contrast sample). During songs it burns GPU and emits hallucinated or looped text. Suppress captions on music: neural VAD (whisper.cpp's Silero VAD, about 885 KB, could be embedded as a resource) and/or an operator "music: captions off" toggle or hotkey |
| 3.2 | Operator hotkey to blank/unblank captions (backlog #19) |
| 3.3 | Text-file / SRT output for OBS/vMix/VideoPsalm overlays (backlog #18; ❓ scope) |
| 3.4 | Profanity/mask list, URL-hallucination filter (backlog #16, #20) |

## Phase 4: Ship properly 💤
| # | Item |
|---|---|
| 4.1 | Real-Windows checklist (`handover/docs/TESTING.md` §6) on the E595: WASAPI mic path, tray, DPI, transparent key, dialogs while hidden |
| 4.2 | GitHub pre-release per tested build (three zips + SHA256SUMS + notes); currently only `testbuild-0a06af2` is published |
| 4.3 | ❓ Windows CI on GitHub Actions (MSVC + MinGW build, headless `--wav` smoke). Original backlog says "ask first" |
| 4.4 | Version/git hash in VERSIONINFO and the menu header (backlog #10) |
| 4.5 | CPUID check in the AVX2 EXE pointing to compat (backlog #8) |
| 4.6 | ❓ Code signing (needs the owner's certificate) |

## Explicitly not planned
Models smaller than medium; widening languages beyond PL/EN (ADR-0013); Esc-to-hide or unprompted modals during a show (ADR-0018); temperature fallback or default-on prompt conditioning without an A/B (ADR-0010/0011).
