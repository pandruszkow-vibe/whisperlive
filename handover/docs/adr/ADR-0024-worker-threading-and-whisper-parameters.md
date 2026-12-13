# ADR-0024: Worker threading and whisper parameters

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
whisper_full on CPU is heavy. The UI must never block.

## Decision
- Threads: UI (message loop, painting, menus, dialogs), capture (WASAPI event thread), transcriber worker (owns `whisper_context`), plus ggml's internal compute threads.
- Capture pushes samples via `Transcriber::Push` under the transcriber mutex.
- The worker posts `WM_APP_UPDATE` through `onChange_`, coalesced with an atomic `notifyPending_`.
- The UI reads a `View` snapshot under the mutex.
- `n_threads = clamp(hardware_concurrency - 1, 1, 8)`.
- `abort_callback` lets model reload and reset interrupt a running `whisper_full`.
- Greedy decoding, `no_context = true` (our own prompt handling), `single_segment = false` (segments needed for the partial commit), `suppress_blank`, `suppress_nst`, `temperature_inc = 0`.

## Consequences
+ UI stays responsive at 10 Hz meter + text updates.
- A whisper_full in flight delays option changes until it ends or aborts.

## Alternatives considered
—

## Evidence / verification
docs/CODE-REFERENCE.md §2.
