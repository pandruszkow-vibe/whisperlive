# ADR-0010: No temperature fallback (temperature_inc = 0)

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
whisper.cpp's default (`temperature_inc = 0.2`) re-decodes at higher temperatures when compression-ratio/logprob checks fail. It was tried at 0.4 to fight loops.

## Decision
`wp.temperature_inc = 0.0f`. Loops are handled by the textfilter (ADR-0009) instead.

## Consequences
+ Predictable step time.
- Loses whisper's own recovery from bad decodes.

## Alternatives considered
- `temperature_inc` 0.2/0.4: **rejected after test**. On the 2-core box, fallback retries roughly tripled step time on exactly the hard stretches; the backlog tripped the lag guard (ADR-0014), and a whole sentence was dropped.

## Evidence / verification
Session test logs (summarised in TESTING.md §4.4). Re-test on real hardware before reconsidering; on a fast GPU the trade-off may flip.
