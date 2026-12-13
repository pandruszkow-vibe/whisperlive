# ADR-0003: Cross-compile on Linux with MinGW-w64 (posix threads); MSVC supported in CMake but never compiled

- Status: Accepted (MSVC path unverified)
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
Development happened in a Linux cloud sandbox with no Windows machine. whisper.cpp/ggml use C++ threads; MinGW's win32 thread model lacks `std::thread`/`std::mutex` on older GCC.

## Decision
- Toolchain file `cmake/mingw-w64-x86_64.cmake`: `x86_64-w64-mingw32-gcc-posix` / `g++-posix` (GCC 13-posix on Ubuntu 24.04), `windres`.
- `cmake/mingw_compat.h` is force-included into **all** C/C++ translation units, whisper/ggml included. Ubuntu 24.04's mingw-w64 v11 headers lack `THREAD_POWER_THROTTLING_STATE`, which ggml-cpu uses; the shim defines it when missing.
- `-static` link.
- The MSVC path is written (static CRT via `CMAKE_MSVC_RUNTIME_LIBRARY`, `/utf-8`) but **has never been compiled**.
- A faster hand-rolled dev build exists: `harness/build.sh` compiles our 5 sources against prebuilt static libs in `/home/claude/wbuild` (≈1–2 min vs a full CMake rebuild).

## Consequences
+ No Windows needed to build.
- MSVC-specific warnings/errors are unknown (e.g. narrowing, `wcsncpy` deprecation, designated initialisers).
- Windows-only behaviour is only exercised under Wine (ADR-0020).

## Alternatives considered
- MSVC under Wine: not attempted.
- clang-cl + xwin: possible later; not needed.

## Evidence / verification
Build logs `/home/claude/avx2.log`, `compat.log`. The compile error `THREAD_POWER_THROTTLING_STATE` was hit in ggml-cpu.c and fixed with the shim.
