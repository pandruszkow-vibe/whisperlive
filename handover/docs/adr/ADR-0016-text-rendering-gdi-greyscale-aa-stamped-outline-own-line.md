# ADR-0016: Text rendering: GDI, greyscale AA, stamped outline; own line wrap since 0a06af2

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
The user specified Candara, white, black outline. GDI has no anti-aliased outline primitive. `BeginPath`/`StrokeAndFillPath` outlines are aliased and look poor at caption sizes. Later the user asked for configurable display, which includes alignment. Centre/right alignment with `DrawTextW` can't keep a two-tone (final white / draft grey) split on one line, because drawing the prefix separately re-centres it.

## Decision
- Font: `CreateFontW` with `ANTIALIASED_QUALITY` (greyscale; ClearType colour fringes look wrong next to a black outline), user face (default Candara), bold default.
- Outline: draw the text in the outline colour at offsets on rings (radius = `OutlinePct`% of line height, min 2 px, 0 disables; 8 steps if radius ≤2 else 16; rings step by radius/2), then the fill.
- **Since `0a06af2`:** `WrapLines` (greedy word wrap on spaces; `\n` hard breaks; leading and trailing spaces dropped) produces spans. Each line is positioned per alignment and drawn with `TextOutW` in two runs, committed `[b,m)` in the text colour and tentative `[m,e)` in the draft colour, with the outline stamped for both runs first. Line pitch = tmHeight + gap%.
- Bottom-aligned layout. The line limit clips the top (inset by outline width).
- Before `0a06af2`: `DrawTextW(DT_WORDBREAK|DT_EDITCONTROL)`, drawn twice (full text in grey, committed prefix in white) at the same origin, relying on greedy wrap being prefix-stable.

## Consequences
+ Alignment works with the two-tone split.
- Words wider than the line are not broken; they overflow and are clipped.
- No tab expansion; `\r` not stripped (transcripts don't contain them, but prefill/registry text never reaches the caption anyway).
- Kerning across the committed/draft boundary is lost (two TextOut runs). Negligible.
- Outline cost: up to 16×(rings)×lines TextOut calls per paint. Fine at 10 Hz meter repaint because the meter-only path skips text.

## Alternatives considered
- Direct2D/DirectWrite: better quality and real outline geometry; more code and COM. Upgrade path if Candara via GDI looks poor on real Windows.
- GDI+ `GraphicsPath::AddString` + `DrawPath` with anti-aliasing: viable middle ground; not tried.

## Evidence / verification
Screenshots 10/11 (old renderer), `screenshots/0a06af2/live_pl_auto.png` (new renderer, centred).
