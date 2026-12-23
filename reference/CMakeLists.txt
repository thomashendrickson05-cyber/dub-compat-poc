# SPDX-License-Identifier: GPL-3.0-or-later
# REF-A: test-only reference renderer (see README.md). Standalone project; not part of
# the compatibility-engine build, never installed, never shipped.
#
#   reference/prepare_refa.sh /path/to/refa-src
#   cmake -S reference -B build-refa -G Ninja -DREFA_SOURCE_DIR=/path/to/refa-src
#   cmake --build build-refa
cmake_minimum_required(VERSION 3.16)
project(compat_refa LANGUAGES C CXX)

set(REFA_SOURCE_DIR "" CACHE PATH "Checkout prepared by prepare_refa.sh")
if(NOT EXISTS "${REFA_SOURCE_DIR}/src/unity_build/synthesis.cpp")
  message(FATAL_ERROR "REFA_SOURCE_DIR must point to a checkout prepared by reference/prepare_refa.sh")
endif()

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(V ${REFA_SOURCE_DIR})
set(CFG ${CMAKE_CURRENT_SOURCE_DIR}/juce_config)
find_package(Threads REQUIRED)

add_executable(ref-render
  ref-render.cpp
  ${V}/src/unity_build/synthesis.cpp
  ${V}/src/unity_build/common.cpp
  ${CFG}/include_juce_core.cpp
  ${CFG}/include_juce_audio_basics.cpp
  ${CFG}/include_juce_audio_formats.cpp
  ${CFG}/include_juce_data_structures.cpp
  ${CFG}/include_juce_events.cpp)
target_include_directories(ref-render PRIVATE
  ${CFG} ${V}/third_party/JUCE/modules ${V}/third_party
  ${V}/src/common ${V}/src/common/wavetable ${V}/src/interface/look_and_feel
  ${V}/src/synthesis/synth_engine ${V}/src/synthesis/effects ${V}/src/synthesis/effects_engine
  ${V}/src/synthesis/filters ${V}/src/synthesis/framework ${V}/src/synthesis/lookups
  ${V}/src/synthesis/modulators ${V}/src/synthesis/modules ${V}/src/synthesis/producers
  ${V}/src/synthesis/utilities)
target_compile_definitions(ref-render PRIVATE HEADLESS=1 NO_AUTH=1 JUCE_STANDALONE_APPLICATION=1
  JUCE_USE_XRANDR=0 NDEBUG=1 LINUX=1)
# Upstream's Linux recipe (as in Vital's Makefile and sloppy-synth): fast-math, O3.
target_compile_options(ref-render PRIVATE -msse2 -ffast-math -O3 -ftree-vectorize -ftree-slp-vectorize
  -funroll-loops -Wno-deprecated-declarations)
target_link_libraries(ref-render PRIVATE Threads::Threads ${CMAKE_DL_LIBS} rt)

# T-SHIM reference vectors from JUCE 6.0.5 (milestone P7): the same generator the T-JUCE8
# executable runs against JUCE 8.0.6 (tests/juce8/shim_vectors.cpp), compiled here against
# the JUCE 6.0.5 bundled with upstream Vital, juce_core only. Test-only, like ref-render.
#   juce605-vectors tests/juce_vectors/juce605_shim_vectors.tsv
add_executable(juce605-vectors
  juce605-vectors.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../tests/juce8/shim_vectors.cpp
  ${CFG}/include_juce_core.cpp)
target_include_directories(juce605-vectors PRIVATE ${CFG} ${V}/third_party/JUCE/modules)
target_compile_definitions(juce605-vectors PRIVATE JUCE_APP_CONFIG_HEADER="AppConfig.h"
  JUCE_STANDALONE_APPLICATION=1 NDEBUG=1 LINUX=1)
target_link_libraries(juce605-vectors PRIVATE Threads::Threads ${CMAKE_DL_LIBS} rt)
