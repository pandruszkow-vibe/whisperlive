# harness/: originals from the originating sandbox (paths hard-coded to /home/claude/...)

- `build.sh`: quick dev build of the AVX2 EXE against prebuilt static whisper libs in /home/claude/wbuild (see docs/ENVIRONMENT-REBUILD.md §3).
- `wenv.sh`: source it: Wine env (XDG_RUNTIME_DIR, WINEPREFIX=/root/.wine, DISPLAY=:99, WINEDEBUG=-all) and W=/usr/lib/wine/wine64.
- `wine_smoke_test.sh`: same as repo tools/wine_smoke_test.sh. Portable; see docs/TESTING.md.
- `smoke-runall.sh`, `smoke-run2.sh`: the batches behind test-data/outputs/smoke/.
- `pipe.py`: UNRELATED. Audacity mod-script-pipe client from the abandoned Audacity add-on attempt. Kept only for completeness.
