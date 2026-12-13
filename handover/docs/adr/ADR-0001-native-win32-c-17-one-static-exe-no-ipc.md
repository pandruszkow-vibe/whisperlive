# ADR-0001: Native Win32 C++17, one static EXE, no IPC

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
The user specified "a Win32 application … No IPC - single EXE". The target is an AV-desk PC, where installs are often locked down and anything that can break mid-show is a liability.

## Decision
- Plain Win32 API + GDI, C++17. No framework: no Qt, wxWidgets, WinUI or .NET.
- One process, one EXE. whisper.cpp/ggml statically linked (ADR-0002); MinGW builds use `-static` so libstdc++/winpthread are inside too.
- The EXE imports only system DLLs (kernel32, user32, gdi32, ole32, shell32, comdlg32, advapi32, msvcrt-family). This was checked with `objdump -p` on every variant.
- No helper process, named pipe, socket, COM server or IPC of any kind. The `--wav` test source and the test flags are in-process.

## Consequences
+ Copy-and-run deployment; nothing to install; works from a USB stick.
+ Small (about 3.5 MB AVX2), fast start.
- All UI is hand-written Win32 (menus, dialogs, painting); more code for UI niceties.
- No runtime CPU dispatch (ADR-0004), so three EXEs instead of one.

## Alternatives considered
- Qt/wx: rejected; heavy and against the single-EXE simplicity.
- whisper.cpp's `whisper-stream` example + an overlay process: rejected; violates "No IPC".
- Python: rejected; not a single EXE without bundlers, slow start, fragile.

## Evidence / verification
`objdump -p WhisperLive*.exe | grep 'DLL Name'` on every release. README states it.
