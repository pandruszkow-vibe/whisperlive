# ADR-0012: User prefill as whisper initial_prompt, one text per language

- Status: Accepted (new, lightly tested)
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
User request: "configurable prefill". For live subtitling the useful prefill is vocabulary: speaker names, venue, jargon, Polish diacritics. Whisper's `initial_prompt` biases decoding towards the prompt's spelling and style. One prompt can't serve both languages, since a Polish prompt nudges English audio towards Polish.

## Decision
- Two registry strings `PrefillEn`, `PrefillPl` (REG_SZ, UTF-16), edited in the "Prefill (initial prompt)…" dialog. Edit controls are limited to 400 chars.
- `PushOptions` flattens CR/LF/TAB to spaces, trims, and converts to UTF-8.
- At each `whisper_full`, the prompt is the prefill for the run language. If `UsePrompt` is on, the committed tail is appended.
- In Auto, the language chosen for that pass picks the prefill.
- The menu item is checked when either text is non-empty.

## Consequences
+ Steers names and diacritics: verified once ("mieszkam w Łodzi" appeared with a PL prefill containing "Łodzi").
- Risk: small models can echo the prompt on quiet audio. Unmeasured; documented.
- Prompt tokens count against whisper's 224-token prompt budget (whisper.cpp truncates). 400 chars of Polish can be about 150+ tokens; fine, but long prefill + tail may be cut.

## Alternatives considered
- A single shared prefill: rejected (cross-language bias).
- Hotword boosting via logits: whisper.cpp has no such API in v1.9.6 (grammar-based constraints exist but are a poor fit).

## Evidence / verification
TESTING.md §4.5 (two runs). Note: the first prefill test wrote the registry with `wine reg add` from a UTF-8 shell, which mangled "ł/ó" (visible as boxes in the first dialog screenshot). The second used a UTF-16LE `.reg` + `regedit /S` and was correct. This was a test-harness artefact, not an app bug.
