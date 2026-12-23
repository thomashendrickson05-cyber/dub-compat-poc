# SPDX-License-Identifier: AGPL-3.0-only
#
# T-JUCE8 (handoff R6, test catalog 5.1; milestone P7). Built only with
# -DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON. JUCE 8.0.6 is fetched into the build
# directory by cmake/Juce8.cmake and used by these test targets only: the
# compatibility libraries are compiled exactly as in every other build (their
# compile commands never see a JUCE include directory or definition; checked by
# tools/scripts/audit_juce8.py).
include(${PROJECT_SOURCE_DIR}/cmake/Juce8.cmake)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

juce_add_console_app(juce8_coexistence PRODUCT_NAME juce8_coexistence)
target_sources(juce8_coexistence PRIVATE coexistence.cpp coexistence_names.cpp shim_vectors.cpp)
# DUB MACHINE's plug-in target defines the same two (no web browser, no curl).
target_compile_definitions(juce8_coexistence PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_include_directories(juce8_coexistence PRIVATE ${PROJECT_SOURCE_DIR}/tools/common ${PROJECT_SOURCE_DIR}/tests)
target_link_libraries(juce8_coexistence
  PRIVATE
    juce::juce_core juce::juce_audio_basics juce::juce_audio_processors juce::juce_audio_utils
    vcompat_core vcompat_upstream
  PUBLIC
    juce::juce_recommended_config_flags)
# Any linker warning fails the link (GNU ld and lld; Apple ld: -fatal_warnings, P9);
# audit_juce8.py also re-runs the link and requires empty linker output.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(juce8_coexistence PRIVATE -Wl,--fatal-warnings)
elseif(APPLE)
  target_link_options(juce8_coexistence PRIVATE -Wl,-fatal_warnings)
endif()
# Our files build with warnings as errors; JUCE's own module sources keep JUCE's flags.
set_source_files_properties(coexistence.cpp coexistence_names.cpp shim_vectors.cpp PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Werror")

set(_juce8_fixtures ${PROJECT_SOURCE_DIR}/tests/fixtures)
add_test(NAME juce8_selftest COMMAND juce8_coexistence selftest ${_juce8_fixtures}
  ${PROJECT_SOURCE_DIR}/tests/juce_vectors/juce806_shim_vectors.tsv)
add_test(NAME juce8_render COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/juce8_tests.py
  $<TARGET_FILE:compat-render> $<TARGET_FILE:juce8_coexistence> ${_juce8_fixtures} ${CMAKE_CURRENT_BINARY_DIR}/juce8_render)
add_test(NAME juce8_audit COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/scripts/audit_juce8.py
  ${PROJECT_BINARY_DIR} $<TARGET_FILE:juce8_coexistence>)
set_tests_properties(juce8_selftest juce8_render juce8_audit PROPERTIES LABELS "juce8;p7" TIMEOUT 1800)
