# ADR-0007: Live commit algorithm: re-transcribe a growing pending buffer; commit on silence / partial at 8 s / hard at 25 s

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
Whisper is a 30 s-window batch model, not a streaming one. Live subtitles need text within about 1 s, and text that does not jump around forever.

## Decision
Worker loop (exact code: `src/transcriber.cpp`; numbers: `docs/CODE-REFERENCE.md`):
- Audio accumulates in `pending`. Whenever ≥0.6 s of new audio has arrived since the last run (and `pending` ≥1.2 s), run `whisper_full` on all of `pending` and show the result as **tentative** (grey).
- **Silence commit:** after speech, ≥0.8 s of quiet blocks → final pass on `pending`, with trailing silence trimmed to about 0.2 s (never below 1.2 s total). Commit all text, clear `pending`, clear the language lock.
- **Partial commit:** `pending` >8 s and whisper returned ≥2 segments → commit all but the last segment and drop the audio before the last segment's start timestamp.
- **Hard commit:** `pending` ≥25 s → commit all.
- **Paragraph break:** if the pause between utterances, counted in audio samples (`carrySilence` + leading quiet blocks), is ≥2 s, commit `\n`.
- **Lone click:** fewer than 2 voiced 100 ms blocks followed by ≥0.8 s quiet → drop without running whisper.
- Committed text is never revised.

## Consequences
+ First words appear after about 1.2 s; finals after a 0.8 s pause.
+ Bounded compute: at most a 25 s buffer per pass.
- CPU cost grows with buffer length (quadratic-ish per utterance on long monologues without pauses); Fast mode mitigates.
- A word straddling the partial-commit cut can be split or duplicated (rare; seen once in early tests, not since).
- Committed errors stay on screen.

## Alternatives considered
- whisper.cpp `stream` example's sliding window with `keep_ms`: rejected; duplicated or dropped words at window seams in its own docs and in practice.
- Silero VAD-driven segmentation (whisper.cpp ≥1.7 has VAD params): downloaded `ggml-silero-v5.1.2.bin`, never integrated; see ADR-0008.
- LocalAgreement-2 (whisper-streaming): a strong candidate for a future improvement of tentative-text stability; not implemented.

## Evidence / verification
JFK and espeak runs (`test-data/outputs`): JFK sample transcribes cleanly, both repetitions committed as separate lines.
