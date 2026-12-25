# SPDX-License-Identifier: AGPL-3.0-only
#
# dub-compat-poc: isolated proof of concept of a JUCE-free compatibility engine
# that can play .vital preset files. Milestones P0-P2: the vendored upstream
# engine closure compiles without JUCE. See README.md and PROGRESS.md.
cmake_minimum_required(VERSION 3.22)
project(dub_compat_poc VERSION 0.1.0 LANGUAGES C CXX)
# P9: Apple's linker warns about a static library named twice on a link line ("ignoring
# duplicate libraries"), and juce8_coexistence links with -fatal_warnings. CMake 3.29+
# (CMP0156 NEW) de-duplicates libraries where the linker resolves them in any order, as
# Apple's does. Set for Apple only: Linux link lines stay exactly as before.
if(APPLE AND POLICY CMP0156)
  cmake_policy(SET CMP0156 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(VCOMPAT_FFT "auto" CACHE STRING "FFT backend: auto | vdsp | kiss_fixed | kiss_upstream")
set_property(CACHE VCOMPAT_FFT PROPERTY STRINGS auto vdsp kiss_fixed kiss_upstream)
option(VCOMPAT_X86_AVX2 "x86-64: compile upstream with -mavx2 -mfma (code generation only; upstream's own AVX2 path is disabled in 1.0.6)" OFF)
option(VCOMPAT_BUILD_TESTS "Build the tests" ON)
option(VCOMPAT_VERIFY_WAVE_REUSE "Tests and fuzzing only: calculate every wave that patch 0008 copies as well, and abort if one sample differs" OFF)
# P7 (T-JUCE8): fetch JUCE 8.0.6 into the build directory and build the coexistence
# test in tests/juce8. Off by default: no other target ever uses JUCE.
option(VCOMPAT_BUILD_JUCE8_COEXISTENCE "Build tests/juce8 against JUCE 8.0.6 (51a8a6d)" OFF)

include(cmake/Sanitizers.cmake)
include(cmake/UpstreamSources.cmake)

# ---------------------------------------------------------------- FFT backend
if(VCOMPAT_FFT STREQUAL "auto")
  if(APPLE)
    set(VCOMPAT_FFT_RESOLVED vdsp)
  else()
    set(VCOMPAT_FFT_RESOLVED kiss_fixed)
  endif()
else()
  set(VCOMPAT_FFT_RESOLVED ${VCOMPAT_FFT})
endif()
if(VCOMPAT_FFT_RESOLVED STREQUAL "vdsp")
  if(NOT APPLE)
    message(FATAL_ERROR "VCOMPAT_FFT=vdsp needs Apple's Accelerate framework")
  endif()
  set(_fft_defs VCOMPAT_FFT_KISS_FIXED=0 VCOMPAT_FFT_FORCE_KISS=0)
elseif(VCOMPAT_FFT_RESOLVED STREQUAL "kiss_fixed")
  set(_fft_defs VCOMPAT_FFT_KISS_FIXED=1 VCOMPAT_FFT_FORCE_KISS=1)
elseif(VCOMPAT_FFT_RESOLVED STREQUAL "kiss_upstream")
  set(_fft_defs VCOMPAT_FFT_KISS_FIXED=0 VCOMPAT_FFT_FORCE_KISS=1)
else()
  message(FATAL_ERROR "Unknown VCOMPAT_FFT value: ${VCOMPAT_FFT}")
endif()
message(STATUS "vcompat: FFT backend ${VCOMPAT_FFT_RESOLVED}")
if(VCOMPAT_VERIFY_WAVE_REUSE)
  list(APPEND _fft_defs VCOMPAT_VERIFY_WAVE_REUSE=1)
  message(STATUS "vcompat: every copied wave is verified (slow; not for releases)")
endif()

# ------------------------------------------- private upstream compile settings
# INTERNAL ONLY. Carries the shim and upstream include directories and the
# definitions every translation unit that includes upstream headers must agree on
# (they change class layouts, so mixing them would break the One Definition Rule).
# Link it PRIVATE, never PUBLIC/INTERFACE: then no consumer of these libraries,
# e.g. a JUCE plug-in target, can ever see compat/shim/JuceHeader.h.
#
# NOT marked SYSTEM on purpose: upstream's unity units find every engine .cpp through
# these search paths, and -isystem would make GCC/Clang silently drop every warning in
# the upstream code (that is what happened in an earlier draft; see docs/DESIGN.md).
add_library(vcompat_upstream_private_includes INTERFACE)
target_include_directories(vcompat_upstream_private_includes INTERFACE
  "${PROJECT_SOURCE_DIR}/compat/shim" ${VCOMPAT_UPSTREAM_INCLUDE_DIRS})
add_library(vcompat_upstream_private_config INTERFACE)
target_link_libraries(vcompat_upstream_private_config INTERFACE vcompat_upstream_private_includes)
target_compile_definitions(vcompat_upstream_private_config INTERFACE ${_fft_defs})

# --------------------------------------------------------- JUCE-free shim (ours)
# Built without -ffast-math and with warnings as errors.
add_library(vcompat_shim_obj OBJECT compat/shim/vcompat_shim.cpp)
target_link_libraries(vcompat_shim_obj PRIVATE vcompat_upstream_private_config)
target_compile_options(vcompat_shim_obj PRIVATE -Wall -Wextra -Werror
  -fvisibility=hidden -fvisibility-inlines-hidden)
set_target_properties(vcompat_shim_obj PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ------------------------------------------------------ upstream engine closure
add_library(vcompat_upstream STATIC ${VCOMPAT_UPSTREAM_SOURCES} $<TARGET_OBJECTS:vcompat_shim_obj>)
target_link_libraries(vcompat_upstream PRIVATE vcompat_upstream_private_config)
# -ffast-math is a COMPILE option of the upstream sources only (upstream's own builds
# use it). It must never reach a link line: some GCC toolchains then link
# crtfastmath.o, which changes the floating-point mode of the whole process.
# Upstream warnings are not silenced (no -w); the build log keeps them visible.
target_compile_options(vcompat_upstream PRIVATE -ffast-math -fno-math-errno
  -fvisibility=hidden -fvisibility-inlines-hidden)
set_target_properties(vcompat_upstream PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(VCOMPAT_X86_AVX2 AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  target_compile_options(vcompat_upstream PRIVATE -mavx2 -mfma)
endif()
if(APPLE)
  target_link_libraries(vcompat_upstream PUBLIC "-framework Accelerate")
endif()

add_subdirectory(src/core)
add_executable(vcompat-preset tools/vcompat-preset/main.cpp)
target_link_libraries(vcompat-preset PRIVATE vcompat_core)
target_include_directories(vcompat-preset PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_compile_options(vcompat-preset PRIVATE -Wall -Wextra -Werror -fno-fast-math -fno-finite-math-only)

# Offline WAV renderer (handoff 4.11). Links the counting allocator.
add_executable(compat-render tools/compat-render/main.cpp)
target_link_libraries(compat-render PRIVATE vcompat_core)
target_include_directories(compat-render PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_compile_options(compat-render PRIVATE -Wall -Wextra -Werror -fno-fast-math -fno-finite-math-only)

if(VCOMPAT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
  if(VCOMPAT_BUILD_JUCE8_COEXISTENCE)
    add_subdirectory(tests/juce8)
  endif()
elseif(VCOMPAT_BUILD_JUCE8_COEXISTENCE)
  message(FATAL_ERROR "VCOMPAT_BUILD_JUCE8_COEXISTENCE needs VCOMPAT_BUILD_TESTS=ON")
endif()
