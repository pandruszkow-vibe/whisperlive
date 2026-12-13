# ADR index

Format: Context / Decision / Consequences / Alternatives considered / Evidence. Dates are when the decision was made in the originating session (all 2026-11-29; the project was built in one day). Status values: Accepted; Accepted (unverified …); Superseded by ADR-NNNN.

| ADR | Title | Status |
|---|---|---|
| [0001](ADR-0001-native-win32-c-17-one-static-exe-no-ipc.md) | Native Win32 C++17, one static EXE, no IPC | Accepted |
| [0002](ADR-0002-statically-link-whisper-cpp-pinned-to-v1-9-6.md) | Statically link whisper.cpp, pinned to v1.9.6 | Accepted |
| [0003](ADR-0003-cross-compile-on-linux-with-mingw-w64-posix-threads-msvc.md) | Cross-compile on Linux with MinGW-w64 (posix threads); MSVC supported in CMake but never compiled | Accepted (MSVC path unverified) |
| [0004](ADR-0004-three-build-variants-avx2-compat-sse4-2-vulkan-instead-o.md) | Three build variants (AVX2, compat SSE4.2, Vulkan) instead of runtime CPU dispatch | Accepted |
| [0005](ADR-0005-vulkan-gpu-variant-with-a-lazy-loading-vulkan-1-shim.md) | Vulkan GPU variant with a lazy-loading vulkan-1 shim | Accepted (untested on real GPUs) |
| [0006](ADR-0006-wasapi-shared-mode-capture-autoconvertpcm-first-own-conver.md) | WASAPI shared-mode capture: AUTOCONVERTPCM first, own converter as fallback, per-channel selection, stall detection | Accepted |
| [0007](ADR-0007-live-commit-algorithm-re-transcribe-a-growing-pending-buffe.md) | Live commit algorithm: re-transcribe a growing pending buffer; commit on silence / partial at 8 s / hard at 25 s | Accepted |
| [0008](ADR-0008-adaptive-energy-gate-instead-of-a-neural-vad.md) | Adaptive energy gate instead of a neural VAD | Accepted (revisit) |
| [0009](ADR-0009-hallucination-phrase-repetition-and-character-loop-filters.md) | Hallucination-phrase, repetition and character-loop filters, gated on audio energy | Accepted |
| [0010](ADR-0010-no-temperature-fallback-temperature-inc-0.md) | No temperature fallback (temperature_inc = 0) | Accepted |
| [0011](ADR-0011-previous-text-prompt-conditioning-off-by-default.md) | Previous-text prompt conditioning off by default | Accepted |
| [0012](ADR-0012-user-prefill-as-whisper-initial-prompt-one-text-per-languag.md) | User prefill as whisper initial_prompt, one text per language | Accepted (new, lightly tested) |
| [0013](ADR-0013-languages-restricted-to-polish-and-english-auto-decides-bet.md) | Languages restricted to Polish and English; Auto decides between exactly those two | Accepted |
| [0014](ADR-0014-lag-guard-drops-audio-rather-than-falling-behind.md) | Lag guard drops audio rather than falling behind | Accepted |
| [0015](ADR-0015-layered-always-on-top-caption-window-four-backgrounds-keye.md) | Layered always-on-top caption window; four backgrounds; keyed backgrounds forced opaque; hover reveal in transparent mode | Accepted |
| [0016](ADR-0016-text-rendering-gdi-greyscale-aa-stamped-outline-own-line.md) | Text rendering: GDI, greyscale AA, stamped outline; own line wrap since 0a06af2 | Accepted |
| [0017](ADR-0017-settings-in-hkcu-registry-only.md) | Settings in HKCU registry only | Accepted |
| [0018](ADR-0018-live-show-safety-rules-for-the-ui.md) | Live-show safety rules for the UI | Accepted |
| [0019](ADR-0019-programmatic-modal-dialogs-no-resource-dialog-templates.md) | Programmatic modal dialogs, no resource dialog templates | Accepted |
| [0020](ADR-0020-testing-under-wine-9-xvfb-pulseaudio-lavapipe-with-in.md) | Testing under Wine 9 + Xvfb + PulseAudio + lavapipe, with in-app test hooks | Accepted (stop-gap) |
| [0021](ADR-0021-distribution-unsigned-zips-via-a-public-claude-artifact-pag.md) | Distribution: unsigned zips via a public Claude artifact page; assets via upload_asset | Accepted |
| [0022](ADR-0022-git-hygiene-user-s-commit-body-prefix-no-trailers-history.md) | Git hygiene: user's commit-body prefix, no trailers, history rewritten once | Accepted |
| [0023](ADR-0023-model-supplied-by-the-user-no-bundled-or-downloaded-models.md) | Model supplied by the user; no bundled or downloaded models | Accepted |
| [0024](ADR-0024-worker-threading-and-whisper-parameters.md) | Worker threading and whisper parameters | Accepted |

## Decisions deliberately *not* taken (so you don't think they were forgotten)

- Neural VAD (Silero): model downloaded, not integrated. ADR-0008.
- LocalAgreement-style tentative stabilisation: not implemented. ADR-0007.
- Per-pixel alpha (UpdateLayeredWindow) for the transparent mode: not implemented. ADR-0015.
- Direct2D/DirectWrite text: not implemented. ADR-0016.
- Code signing, installer, auto-update: not requested.
- SRT/VTT/network caption output (e.g. to vMix title API, OBS websocket, CEA-608 encoder): not requested; would violate "No IPC" only if done via another process, so in-process output would be acceptable, but ask first.
- Portable INI settings: not implemented. ADR-0017.
