# ADR-0019: Programmatic modal dialogs, no resource dialog templates

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
`0a06af2` needed two settings dialogs. The RC file has only the icon and manifest. Dialog templates in `.rc` work with windres too, but layout-in-code keeps everything DPI-scaled with one helper and in one file.

## Decision
- `src/dialogs.cpp`: window class `WhisperLiveDlg` (COLOR_BTNFACE). Controls are created with `CreateWindowExW` at 96-dpi coordinates scaled by `MulDiv(v, dpi, 96)`, using the system message font at 9 pt.
- Modal: the owner is disabled and a nested `GetMessageW` loop runs with `IsDialogMessageW` for Tab/Enter/Esc. `WM_QUIT` is re-posted.
- The dialog is `WS_EX_TOPMOST` (the caption window is topmost) and centred on the owner's monitor.
- Display dialog: `ChooseColorW` (static custom-colour array), font combo filled from `EnumFontFamiliesExW` (TrueType, no `@` vertical faces), live preview via a callback. Cancel re-applies the original settings.
- IDs are `WLD_*`: `IDC_*` names collided with `windows.h` cursor macros (`IDC_SIZE`, …), which broke the first compile.

## Consequences
+ No .rc dialog maintenance; DPI-correct.
- Hand-rolled modal loop: re-entrancy and focus edge cases are ours to handle (see REVIEW).
- Accessibility and keyboard behaviour are less complete than real dialog-manager dialogs (e.g. Esc → IDCANCEL depends on `IsDialogMessage` sending `WM_COMMAND IDCANCEL` to a non-dialog class; verify).

## Alternatives considered
- `DialogBoxIndirectParamW` with an in-memory DLGTEMPLATE: viable alternative that gets the real dialog manager; consider if focus/Esc issues appear.

## Evidence / verification
Screenshots `screenshots/0a06af2/display_dialog.png`, `prefill_dialog2.png`. The colour picker and Esc were not exercised.
