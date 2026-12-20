# WhisperLive cross-build + Wine test env, mirrors handover/docs/ENVIRONMENT-REBUILD.md (Ubuntu 24.04)
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN dpkg --add-architecture i386 && apt-get update -qq && apt-get install -y -qq --no-install-recommends \
  build-essential git cmake ninja-build zip unzip curl ca-certificates \
  g++-mingw-w64-x86-64-posix gcc-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 mingw-w64-x86-64-dev \
  glslc libvulkan-dev spirv-headers mesa-vulkan-drivers \
  wine wine64 xvfb xdotool imagemagick pulseaudio pulseaudio-utils espeak-ng sox ffmpeg procps \
  && rm -rf /var/lib/apt/lists/*
RUN mkdir -p /run/user/0
ENV XDG_RUNTIME_DIR=/run/user/0 WINEDEBUG=-all
WORKDIR /work
