# ADR-0013: Languages restricted to Polish and English; Auto decides between exactly those two

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
User request: "constrain the languages to Polish and English". Before this, whisper's auto-detect on tiny/small called Polish German, Korean or Cyrillic in different runs, and output junk. whisper.cpp has no "restrict detection to these languages" parameter.

## Decision
- The menu offers Auto (Polish / English), English, Polish (Polski). The registry value is validated; anything else becomes `auto`.
- English-only (`.en`) models always run `en`; the menu is greyed.
- Auto with a multilingual model: until the language is locked, `DetectPlEn(ctx, pending, n, threads)` runs `whisper_pcm_to_mel` + `whisper_lang_auto_detect(ctx, 0, threads, probs)` and returns `"pl"` if `probs[pl] > probs[en]` else `"en"` (empty on error, which falls back to the last candidate or `en`). That language is passed explicitly to `whisper_full` with `detect_language = false`.
- Two-vote lock: the language locks when two consecutive detections agree and the later one ran on ≥3 s of audio. It is cleared on commit, device reset, model load, and language/translate change. (The brace bug that made `candidateLang` reset every iteration was fixed in the same commit.)
- The status line shows the language actually used for the pass.

## Consequences
+ Never outputs a third language; no Korean or German garbage.
- **Extra encoder pass per step until locked** (doubling cost at utterance starts on CPU). The lock is cleared at every commit, so this recurs each utterance. Candidate fix: keep the lock across commits while the speaker continues, or detect once per N seconds.
- Short Polish synthetic speech on tiny was still classed EN (2 of 3 test clips correct). Advice: set the language explicitly.
- The detection uses the first 30 s window at offset 0 of `pending` only. Fine, since `pending` ≤25 s.

## Alternatives considered
- Use whisper's `detect_language`/`language="auto"`: rejected (picks any of 99 languages).
- Mask logits of other language tokens inside whisper_full: not possible without patching whisper.cpp.
- Patch whisper.cpp: rejected (ADR-0002 keeps it pristine).

## Evidence / verification
TESTING.md §4.6: matrix of pl_sp/pl_test/en_sp × {pl, auto}.
