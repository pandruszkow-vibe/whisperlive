#!/bin/sh
# quick manual rebuild of the test exe (CMake path is being verified separately)
set -e
mkdir -p /home/claude/wl/dev && cd /home/claude/wl/dev
X=x86_64-w64-mingw32-g++-posix
INC="-I/home/claude/whisper.cpp/include -I/home/claude/whisper.cpp/ggml/include"
x86_64-w64-mingw32-windres /home/claude/whisperlive/src/app.rc -O coff -o app_res.o
$X -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX -D_WIN32_WINNT=0x0A00 -include /home/claude/whisperlive/cmake/mingw_compat.h $INC -municode -mwindows -static /home/claude/whisperlive/src/main.cpp /home/claude/whisperlive/src/dialogs.cpp /home/claude/whisperlive/src/icon.cpp /home/claude/whisperlive/src/capture.cpp /home/claude/whisperlive/src/transcriber.cpp app_res.o -o WhisperLive.exe /home/claude/wbuild/src/libwhisper.a /home/claude/wbuild/ggml/src/ggml.a /home/claude/wbuild/ggml/src/ggml-cpu.a /home/claude/wbuild/ggml/src/ggml-base.a -lole32 -lcomdlg32 -lshell32 -luser32 -lgdi32 -ladvapi32
ls -la WhisperLive.exe
