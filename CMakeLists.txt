cmake_minimum_required(VERSION 3.20)
project(WhisperLive LANGUAGES C CXX RC)

if(NOT WIN32)
  message(FATAL_ERROR "WhisperLive is a Windows application; use a Windows toolchain (see cmake/mingw-w64-x86_64.cmake).")
endif()

option(WL_AVX2 "Build for AVX/AVX2/FMA/F16C/BMI2 CPUs (OFF = SSE4.2-only 'compat' build)" ON)
set(WHISPER_CPP_DIR "" CACHE PATH "Existing whisper.cpp checkout (empty = fetch v1.9.6 from GitHub)")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

if(MSVC)
  # Static CRT; must be set before whisper/ggml targets are created.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/utf-8)
elseif(MINGW)
  # Old mingw-w64 headers lack THREAD_POWER_THROTTLING_STATE (needed by ggml-cpu).
  # Force-include a shim into ALL C/C++ compilation, whisper/ggml included.
  set(WL_COMPAT_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/cmake/mingw_compat.h")
  add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-include${WL_COMPAT_HEADER}>")
  add_link_options(-static)
endif()

# whisper.cpp / ggml configuration (CPU only, static, no extras)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
if(WL_AVX2)
  set(GGML_AVX ON CACHE BOOL "" FORCE)
  set(GGML_AVX2 ON CACHE BOOL "" FORCE)
  set(GGML_FMA ON CACHE BOOL "" FORCE)
  set(GGML_F16C ON CACHE BOOL "" FORCE)
  set(GGML_BMI2 ON CACHE BOOL "" FORCE)
  set(GGML_SSE42 ON CACHE BOOL "" FORCE)
else()
  set(GGML_AVX OFF CACHE BOOL "" FORCE)
  set(GGML_AVX2 OFF CACHE BOOL "" FORCE)
  set(GGML_FMA OFF CACHE BOOL "" FORCE)
  set(GGML_F16C OFF CACHE BOOL "" FORCE)
  set(GGML_BMI2 OFF CACHE BOOL "" FORCE)
  set(GGML_SSE42 ON CACHE BOOL "" FORCE)
endif()

if(WHISPER_CPP_DIR)
  add_subdirectory("${WHISPER_CPP_DIR}" whisper.cpp EXCLUDE_FROM_ALL)
else()
  include(FetchContent)
  FetchContent_Declare(whisper
    GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp
    GIT_TAG v1.9.6
    GIT_SHALLOW TRUE)
  FetchContent_GetProperties(whisper)
  if(NOT whisper_POPULATED)
    FetchContent_Populate(whisper)
    add_subdirectory(${whisper_SOURCE_DIR} ${whisper_BINARY_DIR} EXCLUDE_FROM_ALL)
  endif()
endif()

add_executable(WhisperLive WIN32
  src/main.cpp
  src/icon.cpp
  src/capture.cpp
  src/transcriber.cpp
  src/app.rc)
set_source_files_properties(src/app.rc PROPERTIES OBJECT_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/app.manifest;${CMAKE_CURRENT_SOURCE_DIR}/src/app.ico")

target_compile_definitions(WhisperLive PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
target_link_libraries(WhisperLive PRIVATE whisper ole32 comdlg32 shell32 user32 gdi32 advapi32)
target_include_directories(WhisperLive PRIVATE src)

if(MINGW)
  target_link_options(WhisperLive PRIVATE -municode -mwindows -static)
endif()
if(MSVC)
  target_link_options(WhisperLive PRIVATE /MANIFEST:NO)  # manifest is embedded via app.rc
endif()

if(NOT WL_AVX2)
  set_target_properties(WhisperLive PROPERTIES OUTPUT_NAME WhisperLive-compat)
endif()
