# SPDX-License-Identifier: AGPL-3.0-only
add_library(vcompat_core_safe OBJECT
  json_value.cpp decimal_number.cpp codec.cpp import_report.cpp version.cpp validator.cpp classify.cpp
  normalizer.cpp preset_reader.cpp finite_check.cpp host_checks.cpp
  midi_file.cpp wav_writer.cpp render_analysis.cpp export_merge.cpp)
target_include_directories(vcompat_core_safe PRIVATE ${PROJECT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(vcompat_core_safe PRIVATE -Wall -Wextra -Werror
  -fno-fast-math -fno-finite-math-only -fno-lto -fvisibility=hidden -fvisibility-inlines-hidden)
set_property(TARGET vcompat_core_safe PROPERTY INTERPROCEDURAL_OPTIMIZATION FALSE)

add_library(vcompat_core_engine OBJECT
  engine/catalog.cpp engine/json_bridge.cpp engine/upgrade.cpp engine/builder.cpp
  engine/dump.cpp engine/default_document.cpp engine/render_check.cpp engine/engine_host.cpp
  engine/preset_writer.cpp)
target_link_libraries(vcompat_core_engine PRIVATE vcompat_upstream_private_config)
target_include_directories(vcompat_core_engine PRIVATE ${PROJECT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR})
# The engine library itself retains normal include paths and visible warnings.
# Only this wrapper sees the upstream headers as system headers for our -Werror.
target_include_directories(vcompat_core_engine SYSTEM PRIVATE ${VCOMPAT_UPSTREAM_INCLUDE_DIRS})
target_compile_options(vcompat_core_engine PRIVATE -Wall -Wextra -Werror
  -ffast-math -fno-math-errno -fvisibility=hidden -fvisibility-inlines-hidden)
if(VCOMPAT_X86_AVX2 AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  target_compile_options(vcompat_core_engine PRIVATE -mavx2 -mfma)
endif()
set_target_properties(vcompat_core_safe vcompat_core_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(vcompat_core STATIC $<TARGET_OBJECTS:vcompat_core_safe> $<TARGET_OBJECTS:vcompat_core_engine>)
target_include_directories(vcompat_core PUBLIC ${PROJECT_SOURCE_DIR}/include)
find_package(Threads REQUIRED)
target_link_libraries(vcompat_core PRIVATE vcompat_upstream Threads::Threads)
