# SPDX-License-Identifier: AGPL-3.0-only
#
# VCOMPAT_SANITIZE: "" (off), "address;undefined", or "thread".
# Applied to every target in the project, upstream code included (handoff R4:
# no blanket exclusion of the upstream closure). Sanitizer runs over the full
# suite are milestone P5 (T-ASAN, T-UBSAN, T-TSAN; docs/P5_COMPLETION.md).

set(VCOMPAT_SANITIZE "" CACHE STRING "Sanitizers: empty, 'address;undefined' or 'thread'")
if(VCOMPAT_SANITIZE)
  if("thread" IN_LIST VCOMPAT_SANITIZE AND "address" IN_LIST VCOMPAT_SANITIZE)
    message(FATAL_ERROR "VCOMPAT_SANITIZE: thread and address cannot be combined")
  endif()
  list(JOIN VCOMPAT_SANITIZE "," _san)
  add_compile_options(-fsanitize=${_san} -fno-omit-frame-pointer -fno-sanitize-recover=all)
  add_link_options(-fsanitize=${_san})
  message(STATUS "vcompat: sanitizers enabled: ${_san}")
endif()

# T-FUZZ (P5): libFuzzer targets. Clang only. Coverage instrumentation is added to
# every target (upstream code included) so the fuzzer sees the whole loader path;
# the fuzz executables link -fsanitize=fuzzer (tests/CMakeLists.txt). Use together
# with VCOMPAT_SANITIZE="address;undefined" in a dedicated build directory.
option(VCOMPAT_BUILD_FUZZERS "Build libFuzzer targets (Clang only)" OFF)
if(VCOMPAT_BUILD_FUZZERS)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "VCOMPAT_BUILD_FUZZERS needs Clang (libFuzzer)")
  endif()
  add_compile_options(-fsanitize=fuzzer-no-link)
  message(STATUS "vcompat: libFuzzer coverage instrumentation enabled")
endif()
