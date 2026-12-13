# ADR-0017: Settings in HKCU registry only

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
A single EXE with no installer needs persistent settings. The user is comfortable with the registry.

## Decision
- `HKCU\Software\WhisperLive`, written on every change and at exit.
- Strings are REG_SZ (UTF-16); everything else is REG_DWORD with clamping on load.
- Unknown or invalid values fall back to defaults. `Channel` is stored +1 so 0 means mix.
- The window rect is restored only if it intersects a monitor.

## Consequences
+ Simple, per-user, survives EXE replacement.
- No portable mode (a USB stick moved between PCs loses settings); no export or import. Backlog: optional `WhisperLive.ini` beside the EXE.

## Alternatives considered
- INI beside the EXE: rejected initially (Program Files write permissions); could be optional.

## Evidence / verification
README settings table.
