# ADR-0002: Statically link whisper.cpp, pinned to v1.9.6

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
whisper.cpp is the user-named engine. Its API changes between releases (e.g. ggml backend registry, `suppress_nst`, VAD params).

## Decision
- Pin **v1.9.6** (commit `96ec4d9823e9d0211944172da35f9f29134af990`, 2026-11-23).
- CMake option `WHISPER_CPP_DIR` points at a local checkout; if empty, FetchContent fetches v1.9.6.
- Built static: `BUILD_SHARED_LIBS=OFF`, examples/tests/server off, `GGML_OPENMP=OFF` (avoids libgomp DLL/static-link pain on MinGW), `GGML_NATIVE=OFF` (portable builds).
- whisper.cpp source is **unmodified**. All compatibility fixes live in our tree (`cmake/mingw_compat.h`, `cmake/vk_loader_shim.c`).

## Consequences
+ Reproducible engine behaviour; no surprise API changes.
- Upgrading is a deliberate task. Re-check `whisper_full_params` fields used, `whisper_lang_auto_detect`, `ggml_backend_dev_*`, the log callback, and `whisper_init_with_params` + `whisper_model_loader`.

## Alternatives considered
- Dynamic `whisper.dll`: rejected (single EXE).
- Tracking master: rejected (live-show stability).

## Evidence / verification
CMakeCache in all three build dirs: `WHISPER_CPP_DIR=/home/claude/whisper.cpp`; `git -C whisper.cpp describe` = `v1.9.6`; `git status` clean.
