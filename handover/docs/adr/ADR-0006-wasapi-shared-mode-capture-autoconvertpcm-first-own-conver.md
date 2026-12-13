# ADR-0006: WASAPI shared-mode capture: AUTOCONVERTPCM first, own converter as fallback, per-channel selection, stall detection

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
Input sources are USB interfaces, Dante Virtual Soundcard (up to 64 channels) and onboard line-in. Whisper wants 16 kHz mono float. The user said "a particular microphone input", which on a desk often means one channel of a multichannel interface.

## Decision
- Event-driven WASAPI shared mode on a dedicated thread (COM MTA).
- **Mix mode** requests 16 kHz mono float with `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | SRC_DEFAULT_QUALITY`, so the Windows audio engine resamples. If the device rejects that, it falls back to the device mix format: downmix, two cascaded RBJ biquad low-passes (4th order), linear resampler. The downmix is scaled by 1/sqrt(N), power-preserving, so one live channel among many isn't attenuated by N.
- **Channel mode** always uses the device mix format and picks channel *c*, then the same low-pass and resampler. Engine conversion would downmix first and lose the channel.
- A channel ≥ the device's channel count is a **visible failure** ("Channel N not on <device> (has M)"), never a silent mix.
- Stall detection: no packets for 4 s → failure ("No audio from device (stalled) - retrying").
- Retry and default-following live in the UI timer (2 s); see HANDOVER §2.1.
- Device enumeration happens every time the menu opens.

## Consequences
+ Good quality in the common case (engine SRC).
- The fallback resampler is basic: linear interpolation after the low-pass. Acceptable for speech; not for anything else.
- Exclusive mode is not supported (by design: never steal the device from the mixer software).

## Alternatives considered
- Exclusive mode: rejected (can lock out vMix/OBS).
- WinMM/DirectSound: rejected (legacy).
- libsamplerate/speexdsp: rejected (dependency); could be added statically if quality complaints arrive.

## Evidence / verification
Tested under Wine against PulseAudio: real WASAPI code path, 48 kHz null-sink monitor as virtual mic, fed with espeak via `paplay`. Channel select tested with `--wav` multichannel files. Never on real hardware.
