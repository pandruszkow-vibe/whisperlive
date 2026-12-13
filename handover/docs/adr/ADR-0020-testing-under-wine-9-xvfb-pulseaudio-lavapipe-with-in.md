# ADR-0020: Testing under Wine 9 + Xvfb + PulseAudio + lavapipe, with in-app test hooks

- Status: Accepted (stop-gap)
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
No Windows machine in the sandbox.

## Decision
- Wine 9.0 (Ubuntu), `WINEPREFIX=/root/.wine` (dev) or `/root/.wine-smoke` (smoke script), `DISPLAY=:99` (dev) or `:98` (smoke), `XDG_RUNTIME_DIR=/run/user/0`. That dir must exist, or Wine crashes with `free(): invalid pointer`. `WINEDEBUG=-all`.
- Audio: PulseAudio with a null sink plus a virtual source; espeak-ng WAVs played into it to exercise the real WASAPI path. Otherwise `--wav file.wav` feeds the transcriber directly.
- Test hooks: `--model`, `--wav`, `--test-exit-after <s>`, `--test-out <file>` (UTF-8 full transcript at exit), `--no-prompt`, `--test-open-display`, `--test-open-prefill`.
- Screenshots via ImageMagick `import -window root`.
- `tools/wine_smoke_test.sh` automates one run: registry, run, periodic screenshots, transcript check, exit code. It refuses `:99` and `/root/.wine` to avoid clobbering the dev session.

## Consequences
+ Exercises the real code paths, WASAPI included.
- False confidence risk: Wine's tray, fonts, DPI, WASAPI timing and GDI differ from Windows.

## Alternatives considered
- A GitHub Actions `windows-latest` runner: possible (the user has a GitHub org for agent use). It would give real Windows compile (MSVC + MinGW) and a headless smoke run with `--wav`. Strong backlog candidate.

## Evidence / verification
docs/TESTING.md.
