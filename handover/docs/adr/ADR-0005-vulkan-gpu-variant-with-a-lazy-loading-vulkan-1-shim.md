# ADR-0005: Vulkan GPU variant with a lazy-loading vulkan-1 shim

- Status: Accepted (untested on real GPUs)
- Date: 2026-11-29
- Deciders: Opus 5.5 (originating session), user requirements by Piotr Andruszków

## Context
The user wants optional English translation, which needs medium/large-v3, and those are not live on CPU. CUDA would mean NVIDIA-only plus a huge redistributable. Vulkan covers NVIDIA, AMD and Intel with stock drivers. Linking `vulkan-1.lib` would make the EXE fail to start on PCs without a Vulkan loader.

## Decision
- ggml Vulkan backend.
- `cmake/vk_loader_shim.c` builds a tiny static `libvulkan-1.a` exporting the loader entry points ggml needs. They resolve `vkGetInstanceProcAddr` (etc.) from `vulkan-1.dll` in System32 via `LoadLibraryExW` on first use.
- With no loader present, Vulkan init fails, ggml registers no GPU device, and the app runs on CPU.
- Only the host's `vulkan/`, `vk_video/` and `spirv/` header dirs are symlinked into `<build>/vk_inc`. Putting host `/usr/include` on the MinGW include path breaks libc headers.
- The host glslc (2023.8) lacks coopmat2/integer-dot/bf16, so those shader paths are off.
- The model loads with `use_gpu = true`; after load the status line shows `GPU: <ggml device description>` or `CPU`. The first GPU-type device is used; there is no chooser.

## Consequences
+ One EXE works on GPU and non-GPU machines.
- 36.5 MB (11.7 MB zipped) because SPIR-V shaders are embedded.
- Unknown first-run pipeline-compile delay on real drivers.
- Unknown behaviour on hybrid-GPU laptops (it may pick the iGPU).

## Alternatives considered
- CUDA: rejected (vendor lock, DLL size).
- DirectML / OpenVINO: not supported by whisper.cpp in a static single-EXE form at the time.
- Delay-load DLL import: MinGW lacks MSVC's `/DELAYLOAD`; the shim is the MinGW-portable equivalent.

## Evidence / verification
Ran under Wine with Mesa lavapipe (software Vulkan): status showed a GPU label and the transcript was produced. No real GPU test.
