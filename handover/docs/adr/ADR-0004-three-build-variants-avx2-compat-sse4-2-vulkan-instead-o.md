# ADR-0004: Three build variants (AVX2, compat SSE4.2, Vulkan) instead of runtime CPU dispatch

- Status: Accepted
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
AV-desk PCs range from new laptops to decade-old towers and VMs that hide AVX. ggml can build all CPU variants as loadable backends (`GGML_CPU_ALL_VARIANTS` + `GGML_BACKEND_DL`), but that means DLLs, which breaks ADR-0001.

## Decision
- `WhisperLive.exe`: AVX, AVX2, FMA, F16C, BMI2, SSE4.2.
- `WhisperLive-compat.exe`: SSE4.2 only.
- `WhisperLive-vulkan.exe`: AVX2 CPU flags + `GGML_VULKAN=ON` (ADR-0005).
- `GGML_NATIVE=OFF` everywhere. The output name is chosen in CMakeLists from `WL_AVX2`/`WL_VULKAN`.

## Consequences
+ Each EXE stays single-file.
- The user must pick; the README and TEST-BUILD-NOTES explain it. An AVX2 EXE on a non-AVX2 CPU dies with an illegal instruction at first use, with no friendly message.
- Possible improvement: a CPUID check at start that shows a message box pointing to the compat EXE (backlog).

## Alternatives considered
- Single EXE with ggml dynamic backends: rejected (DLLs).
- Building only SSE4.2: rejected (several times slower).

## Evidence / verification
The compat EXE was checked to contain zero ymm-register instructions (`objdump -d | grep -c ymm` = 0). Both ran under Wine.
