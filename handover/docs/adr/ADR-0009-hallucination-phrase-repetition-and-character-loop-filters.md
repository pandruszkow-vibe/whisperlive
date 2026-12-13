# ADR-0009: Hallucination-phrase, repetition and character-loop filters, gated on audio energy

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
Tiny/base/small models emit stock phrases on near-silence and degenerate loops ("7.1-1-1-1-1…", "the the the the") on noise. A naive phrase blacklist would delete real speech ("Thank you" at the end of a talk).

## Decision
`src/textfilter.h`:
- `IsHallucinationPhrase`: lower-case, strip edge punctuation, compare to a fixed list (EN + some PL/DE/FR/RU/ES/JA equivalents, Amara credits). A match is dropped **only if** the RMS under the segment's timestamps is <1.5× voice threshold **or** no-speech probability >0.3.
- `CollapseRepetition`: a 1–4-word phrase repeated ≥4× back to back becomes 1 copy.
- `CollapseCharLoops`: a unit of 2–8 bytes repeated ≥6×, or a single byte ≥12× (raised from a lower value after "1000000" was mangled), becomes 1 copy. UTF-8 safe by construction (byte units at boundaries checked).
- Also in transcriber: `IsNoise` drops `[...]`, `(...)`, `*...*` and short ♪ segments; segments with no-speech probability ≥0.6 are dropped.

## Consequences
+ Kills the worst junk without silencing real speech.
- The list is fixed and short; other hallucinations pass.
- Filters apply per segment, so a hallucination merged with real text in one segment survives.

## Alternatives considered
- Logprob-threshold-based rejection (`logprob_thold`): not used; needs the temperature fallback (ADR-0010) to be meaningful.

## Evidence / verification
Unit-tested `CollapseCharLoops` with a scratch harness (cases incl. numbers like 1000000, Polish diacritics). The test file was not kept in the repo (backlog: add `tests/`).
