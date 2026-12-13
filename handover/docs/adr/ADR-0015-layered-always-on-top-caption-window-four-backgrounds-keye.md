# ADR-0015: Layered always-on-top caption window; four backgrounds; keyed backgrounds forced opaque; hover reveal in transparent mode

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
Outputs at an AV desk: projector/confidence monitor (black or dark), vMix/OBS window capture with chroma key (green) or luma key (black), or a floating overlay on the operator's own screen (transparent).

## Decision
- `WS_POPUP` + `WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED`, with no taskbar button. All painting goes to a memory DC, then BitBlt.
- Backgrounds: Dark grey RGB(18,18,22) (opacity 50–100 % via LWA_ALPHA); Black RGB(0,0,0); Chroma green RGB(0,177,64) = #00B140; Transparent = colour key RGB(0,0,1). The near-black key means anti-aliased black outline edges blend towards black, not into a fringe colour.
- Black/green/transparent are always alpha 255, so a downstream keyer never sees a semi-transparent key colour.
- Transparent mode: keyed pixels are click-through, so on `WM_NCMOUSEMOVE` over a visible pixel the window drops the key and paints dark grey ("revealed"). On `WM_NCMOUSELEAVE` it returns, except during size/move; the cursor is re-checked at `WM_EXITSIZEMOVE`.
- `WM_NCHITTEST` returns HTCAPTION everywhere (drag to move) and edge codes in a 7 px DPI-scaled border. Double-click maximise is suppressed.
- `WM_DISPLAYCHANGE`: if less than half the window is on any monitor, move it to the default rect.

## Consequences
+ One window serves all four outputs.
- Transparent mode capture in OBS/vMix is untested (per-pixel alpha of layered windows varies by capture method). README recommends green/black.
- The display dialog lets the user choose text, draft or outline colours equal to the key colour or the chroma green, which would punch holes or be keyed out. Not guarded (backlog/REVIEW).

## Alternatives considered
- DirectComposition/UpdateLayeredWindow with per-pixel alpha: better for transparent mode but more code; possible upgrade.
- A separate "output" and "control" window: rejected for simplicity.

## Evidence / verification
Screenshots 10, 11, 13, 14, 15, 16 in `screenshots/`. Chroma-green outline bleed above the clip with a line limit was found and fixed (clip inset).
