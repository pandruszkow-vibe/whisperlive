# ADR-0023: Model supplied by the user; no bundled or downloaded models

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
User: "Assume whisper model is provided by user and given via Open file dialog".

## Decision
- The first run with no usable `ModelPath` posts `WM_APP_FIRSTRUN` → Open dialog (`*.bin`).
- "Load model…" from the menu at any time. `--model` overrides for a run.
- Loading is asynchronous on the worker thread via `whisper_init_with_params` with a `_wfopen` loader (non-ASCII paths work).
- Multilingual detection via `whisper_is_multilingual` greys the language/translate items for `.en` models.

## Consequences
+ Matches the brief; small EXE.
- Operators must fetch models themselves. README + TEST-BUILD-NOTES give URLs and a model table.

## Alternatives considered
—

## Evidence / verification
—
