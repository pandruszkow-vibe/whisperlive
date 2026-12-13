# Glossary

| Term | Meaning in this project |
|---|---|
| **Pending buffer** | Audio (16 kHz mono float) not yet committed; re-transcribed on every pass. |
| **Pass / step** | One `whisper_full` call over the pending buffer. "step X s" in the status line is its wall time. |
| **Tentative / draft** | Text from the latest pass for the pending buffer. Drawn in the draft colour (default light grey); may change on the next pass. Hidden by "Final text only". |
| **Committed / final** | Text appended to `committed_`; never revised. Drawn in the text colour (default white). |
| **Silence commit** | Commit triggered by ≥0.8 s of quiet after speech. |
| **Partial commit** | Pending >8 s and ≥2 segments: commit all but the last segment. |
| **Hard commit** | Pending ≥25 s: commit everything. |
| **Paragraph break** | A committed `\n` after a ≥2 s pause (measured in audio samples). |
| **Energy gate / voice threshold** | Adaptive RMS gate over 100 ms blocks; `voiceThr = max(3·noiseFloor, 0.0025)`. |
| **Lag guard** | Drops queued audio over 8 s, keeping the last 2 s; shows `!! TOO SLOW`. |
| **Prefill** | User text per language (PL/EN) passed as whisper's `initial_prompt`. |
| **Context / prompt conditioning** | Optional tail of the committed text appended to the prompt ("Use previous text as context"). Off by default. |
| **Language lock / sticky language** | In Auto, the detected PL/EN locked once two consecutive detections agree (the later on ≥3 s); cleared on commit. |
| **`DetectPlEn`** | Our function: mel + `whisper_lang_auto_detect` probabilities, returns whichever of pl/en is higher. |
| **Keyed background** | Black, chroma green or transparent background; always 100 % alpha so external keyers work. |
| **Colour key** | RGB(0,0,1), made transparent by `LWA_COLORKEY` in Transparent mode. |
| **Reveal / hover reveal** | Transparent mode temporarily painting dark grey while the pointer is over visible pixels, so the window can be moved. |
| **Clean output** | Hides the status line and level meter (program feed). |
| **Roll-up / Lines shown** | Show only the last N (1–4) wrapped lines, bottom-aligned. |
| **Snap to bottom** | Size the window to the monitor work area width, at the bottom, tall enough for N lines. |
| **Variant** | AVX2 (`WhisperLive.exe`), compat SSE4.2 (`WhisperLive-compat.exe`), Vulkan (`WhisperLive-vulkan.exe`). |
| **Shim** | `cmake/vk_loader_shim.c` (lazy `vulkan-1.dll`) or `cmake/mingw_compat.h` (missing MinGW header type), depending on context. |
| **Smoke test** | `tools/wine_smoke_test.sh` run with `--wav` under Wine. |
| **Dev build** | `harness/build.sh` quick link against prebuilt static whisper libs. |
| **The page** | The public Claude artifact download page (slug `1aaf014b-…`). |
