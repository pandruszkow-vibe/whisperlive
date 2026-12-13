# ADR-0014: Lag guard drops audio rather than falling behind

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
If inference is slower than real time, an unbounded queue makes subtitles minutes late, which is worse than useless on a live show.

## Decision
If more than 8 s is queued in `incoming_`, keep only the last 2 s, clear `pending`, and show `!! TOO SLOW: skipped N s of audio - use a smaller model or Fast mode` for 30 s. Audio arriving during model load is discarded silently and does not count.

## Consequences
+ Subtitles stay near-live; the operator gets a clear signal.
- Words are lost. That is intentional.

## Alternatives considered
- Unbounded queue: rejected.
- Auto-switch to Fast mode: possible future refinement.

## Evidence / verification
Triggered deliberately on the 2-core box with small.en and with the temperature-fallback experiment.
