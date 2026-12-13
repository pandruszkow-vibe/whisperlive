# ADR-0011: Previous-text prompt conditioning off by default

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
Feeding the committed tail as `initial_prompt` can stabilise spelling across utterances, but is a known cause of whisper loops and dropped text.

## Decision
- Menu toggle "Use previous text as context" (`UsePrompt`), default **0**.
- When on, about 200 bytes of tail (cut at a space) is appended after the prefill (ADR-0012).
- `--no-prompt` forces it off for a run.

## Consequences
+ Avoids one observed failure.
- Loses possible spelling consistency.

## Alternatives considered
- Default on: rejected after A/B (24 runs). Loops occurred **with and without** the prompt (so the prompt wasn't their cause), but one run with the prompt on dropped the start of an utterance that repeated earlier wording; that never happened with it off. Small sample: the user was told so.

## Evidence / verification
TESTING.md §4.3.
