// Benchmark mode: WhisperLive.exe --bench <file.wav> --model <ggml.bin> [--lang pl|en] [--cpu]
//                                 [--no-flash-attn] [--out <path>]
// Runs without any window, tray icon or registry access. See README, "Benchmark".
#pragma once

// Returns true when --bench is present on the command line; *exitCode is then the process exit code.
bool RunBenchIfRequested(int* exitCode);
