# ADR-0018: Live-show safety rules for the UI

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
On an AV desk a stray key or click must not blank the program feed, and failures must be visible but non-blocking. Review #3 and testing produced a set of rules. One trigger: during testing Esc hid the window, which on a live feed would drop the subtitles.

## Decision
- No Esc-to-hide. Hiding happens only via the menu item "Hide window".
- Tray left click only ever **shows**; it never toggles to hidden.
- Duplicate tray events (legacy + V4 for one click) within 400 ms are ignored.
- A failed model load keeps the previous model running (status shows the error for 60 s); the old context is freed only after a successful load.
- No unprompted modal dialogs once a model is loaded. The first-run Open dialog appears only when there is no usable saved model. Settings dialogs open only on request.
- Capture failures retry automatically and show in the status line.
- Lag guard (ADR-0014). Display-change rescue (ADR-0015).
- Clean output is blank (not "Listening…") while idle with a model loaded.

## Consequences
+ Predictable during a show.
- Less discoverable (no Esc to dismiss).

## Alternatives considered
—

## Evidence / verification
Review #3 findings list in `context/ORIGINAL-SESSION-SUMMARY.md` §4. Screenshot 18 (bad model keeps old).
