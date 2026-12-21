# SPDX-License-Identifier: AGPL-3.0-only
#
# JUCE 8.0.6 for the P7 coexistence test ONLY (handoff R6, T-JUCE8).
#
# Fetched exactly as DUB MACHINE's cmake/Juce.cmake does: CMake FetchContent,
# commit 51a8a6d7aeae7326956d747737ccf1575e61e209 (tag 8.0.6), GIT_SUBMODULES "".
# The sources land in the build directory, never in this repository. JUCE is
# never linked into vcompat_core or vcompat_upstream; only the test targets in
# tests/juce8/ use it. Included only when VCOMPAT_BUILD_JUCE8_COEXISTENCE=ON.
#
# Offline or repeated local builds can point CMake's standard override at an
# existing checkout: -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE. Whatever the
# source, the configure step fails unless its git HEAD is the pinned commit.
include_guard(GLOBAL)
include(FetchContent)

set(VCOMPAT_JUCE8_COMMIT 51a8a6d7aeae7326956d747737ccf1575e61e209)

FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG ${VCOMPAT_JUCE8_COMMIT}
  GIT_SUBMODULES ""
  GIT_PROGRESS FALSE)

# Same module options as DUB MACHINE's plug-in target: no web browser, no curl
# (set per target in tests/juce8/CMakeLists.txt). JUCE's own options:
set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(JUCE)

find_package(Git REQUIRED)
execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${juce_SOURCE_DIR}" rev-parse HEAD
  OUTPUT_VARIABLE _vcompat_juce8_head OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE _vcompat_juce8_rc)
if(NOT _vcompat_juce8_rc EQUAL 0 OR NOT _vcompat_juce8_head STREQUAL VCOMPAT_JUCE8_COMMIT)
  message(FATAL_ERROR "JUCE source at ${juce_SOURCE_DIR} is '${_vcompat_juce8_head}', "
                      "expected the pinned commit ${VCOMPAT_JUCE8_COMMIT} (JUCE 8.0.6)")
endif()
message(STATUS "vcompat: JUCE 8.0.6 at ${_vcompat_juce8_head} (${juce_SOURCE_DIR}), coexistence test only")
