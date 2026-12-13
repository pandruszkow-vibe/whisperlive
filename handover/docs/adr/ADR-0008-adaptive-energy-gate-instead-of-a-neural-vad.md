# ADR-0008: Adaptive energy gate instead of a neural VAD

- Status: Accepted (revisit)
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
Whisper hallucinates on silence ("Thank you.", "Subtitles by the Amara.org community"). A gate is needed to keep silence away, and it must adapt to venue noise floors.

## Decision
- 100 ms RMS blocks.
- Noise floor: `nf = rms < nf ? 0.7*nf + 0.3*rms : nf*1.005`, clamped to [1e-5, 0.05]. It falls fast and rises about 5 %/s.
- Voice threshold: `max(3*nf, 0.0025)`.
- Quiet blocks drive the commit and paragraph rules (ADR-0007). Hallucination-phrase dropping consults the RMS under the segment (ADR-0009).

## Consequences
+ Zero cost, no extra model file.
- Can clip very quiet speech; can pass loud non-speech (applause, music) to whisper.
- A sustained loud floor (e.g. continuous music) raises the floor, which can mute speech until it decays.

## Alternatives considered
- Silero VAD via whisper.cpp's built-in VAD: the model was downloaded to `/home/claude/models/ggml-silero-v5.1.2.bin` but not wired in. Doing so needs a second model path in the UI, which contradicts "model provided by user via Open file dialog" unless bundled (an 885 KB embed would be acceptable). Backlog candidate.

## Evidence / verification
Tuned by ear on espeak and JFK WAVs plus the Pulse virtual mic. No real-venue noise test.
