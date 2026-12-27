# SPDX-License-Identifier: AGPL-3.0-only
#
# P2 regressions and P3 acceptance tests.

set(_test_warnings -Wall -Wextra -Werror)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Exact state hashes are intentionally compiler-specific: FFT arithmetic is not
# claimed bit-identical across compilers. Each variant is reviewed and committed.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  set(_golden_compiler gcc)
else()
  set(_golden_compiler clang)
endif()
# P9: exact goldens were reviewed for x86-64 Linux with libstdc++ only. On every other target
# (ARM64 Linux, macOS, cross builds, libc++ builds) the exact-golden tests still run all their independent
# checks, report the comparison with the x86-64 golden and exit 77 ("skipped"), never
# "passed" (acceptance.py --unreviewed-platform; AGENTS.md P9 rule).
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _golden_arch)
if(_golden_arch MATCHES "^(x86_64|amd64|x64)$")
  set(_golden_arch x86_64)
elseif(_golden_arch MATCHES "^(aarch64|arm64)$")
  set(_golden_arch aarch64)
endif()
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
  string(TOLOWER "${CMAKE_OSX_ARCHITECTURES}" _golden_osx_arch)
  if(_golden_osx_arch STREQUAL "arm64")
    set(_golden_arch aarch64)
  elseif(_golden_osx_arch STREQUAL "x86_64")
    set(_golden_arch x86_64)
  else()
    set(_golden_arch "${_golden_osx_arch}")
  endif()
endif()
# The goldens were made with GNU libstdc++. LLVM libc++ (Apple's library, or -stdlib=libc++
# on Linux) implements std::complex<float> differently, which changes computed wavetables
# (finding F51), so a libc++ build is an unreviewed platform as well.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles("#include <cstddef>\n#ifndef _LIBCPP_VERSION\n#error not libc++\n#endif\nint main() { return 0; }"
  VCOMPAT_STDLIB_IS_LIBCXX)
set(_golden_stdlib "")
if(VCOMPAT_STDLIB_IS_LIBCXX)
  set(_golden_stdlib "-libcxx")
endif()
set(_golden_unreviewed "")
set(_golden_unreviewed_args)
if(APPLE)
  set(_golden_unreviewed "macos-${_golden_arch}-${VCOMPAT_FFT_RESOLVED}-${_golden_compiler}")
elseif(NOT _golden_arch STREQUAL "x86_64" OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR VCOMPAT_STDLIB_IS_LIBCXX)
  set(_golden_unreviewed "${CMAKE_SYSTEM_NAME}-${_golden_arch}-${VCOMPAT_FFT_RESOLVED}-${_golden_compiler}${_golden_stdlib}")
endif()
set(VCOMPAT_GOLDEN_PROFILE "auto" CACHE STRING "Exact golden profile: auto | debian-13 | ubuntu-24.04")
set(_golden_profile "${VCOMPAT_GOLDEN_PROFILE}")
if(_golden_unreviewed)
  set(_golden_profile unreviewed)
elseif(_golden_profile STREQUAL "auto")
  set(_golden_profile debian-13)
  if(EXISTS "/etc/os-release")
    file(READ "/etc/os-release" _os_release)
    if(_os_release MATCHES "ID=ubuntu\n" AND _os_release MATCHES "VERSION_ID=\"24.04\"")
      set(_golden_profile ubuntu-24.04)
    endif()
  endif()
endif()
set(_golden_profile_args)
if(_golden_profile STREQUAL "ubuntu-24.04")
  # Same-runtime reference comparison proved a separate GCC 13 math result on
  # this identified Intel runner. Keep exact CPU/OS/compiler profiles.
  if(_golden_compiler STREQUAL "gcc" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "14" AND
     CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "13" AND EXISTS "/proc/cpuinfo")
    file(READ "/proc/cpuinfo" _cpu_info)
    set(_known_intel_math FALSE)
    # "Intel(R) Xeon(R) Processor @ 2.10GHz" (AVX-512 FP16/AMX virtual CPU) was
    # observed in the P4 recovery audit producing exactly this override's state;
    # see docs/evidence/p4/golden-cpu-profile.json. "INTEL(R) XEON(R) PLATINUM 8573C"
    # (GitHub runner, AVX-512 FP16/AMX) produced exactly this override's state for both
    # the P3 reference commit and the P4 build on the same runner; see
    # docs/evidence/p4/ci-runtime-comparison-8573C.json. "Intel(R) Xeon(R) Processor @ 2.30GHz"
    # (development container after a host change during P5, AVX-512 FP16/AMX): same
    # check, docs/evidence/p5/runtime-comparison-2.30GHz.json. "Intel(R) Xeon(R) Platinum
    # 8370C" (GitHub runner, P10 pull-request run 50993390235): same check, P3 reference build
    # identical on that runner, docs/evidence/p10/ci-runtime-comparison-8370C.json.
    # Only observed models are listed (root cause: approximate reciprocals, UB_REPORT F46).
    foreach(_model IN ITEMS "Intel(R) Xeon(R) 6973P-C" "Intel(R) Xeon(R) 6975P-C"
                            "Intel(R) Xeon(R) Processor @ 2.10GHz"
                            "INTEL(R) XEON(R) PLATINUM 8573C"
                            "Intel(R) Xeon(R) Processor @ 2.30GHz"
                            "Intel(R) Xeon(R) Platinum 8370C")
      string(FIND "${_cpu_info}" "${_model}" _model_position)
      if(NOT _model_position EQUAL -1)
        set(_known_intel_math TRUE)
      endif()
    endforeach()
    if(_known_intel_math)
      list(APPEND _golden_profile_args --golden-overrides ${CMAKE_CURRENT_SOURCE_DIR}/goldens/ubuntu-24.04/gcc-intel-697xp-c)
      message(STATUS "vcompat: exact GCC 13 observed-Intel (697xP-C family) math profile")
    endif()
  endif()
  # P5: Clang 18 builds that include UBSan's "undefined" group change the fast-math
  # code generation of the upstream common.cpp unity unit (last-bit differences,
  # <= 2 ULP, in two wavetable states; identical with -fno-fast-math, valgrind-clean
  # in the plain build). Exact reviewed profile, verified for "address;undefined"
  # and "undefined;float-cast-overflow"; see docs/UB_REPORT.md F18.
  if(_golden_compiler STREQUAL "clang" AND "undefined" IN_LIST VCOMPAT_SANITIZE AND
     CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "18" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "19")
    list(APPEND _golden_profile_args --golden-overrides ${CMAKE_CURRENT_SOURCE_DIR}/goldens/ubuntu-24.04/clang-sanitize-undefined)
    message(STATUS "vcompat: exact Clang 18 UBSan-instrumented golden profile")
  endif()
  list(APPEND _golden_profile_args --golden-overrides ${CMAKE_CURRENT_SOURCE_DIR}/goldens/ubuntu-24.04/${_golden_compiler})
elseif(NOT _golden_profile STREQUAL "debian-13" AND NOT _golden_profile STREQUAL "unreviewed")
  message(FATAL_ERROR "Unrecognized exact golden profile: ${_golden_profile}")
endif()
if(_golden_unreviewed)
  # Compared with the reviewed x86-64 goldens of the same compiler family (report only).
  set(_golden_profile_args --unreviewed-platform ${_golden_unreviewed})
  set(_golden_unreviewed_args --unreviewed-platform ${_golden_unreviewed})
  message(STATUS "vcompat: exact goldens not reviewed for ${_golden_unreviewed}: T-LOAD/T-UPGRADE/reproducibility report and skip")
else()
  message(STATUS "vcompat: exact golden profile ${_golden_profile}/${_golden_compiler}")
endif()
foreach(_mode validate tier linked render)
  add_test(NAME preset_${_mode} COMMAND ${Python3_EXECUTABLE} -I
    ${CMAKE_CURRENT_SOURCE_DIR}/preset/acceptance.py ${_mode} $<TARGET_FILE:vcompat-preset>
    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)
  set_tests_properties(preset_${_mode} PROPERTIES LABELS preset TIMEOUT 180)
endforeach()
if(VCOMPAT_FFT_RESOLVED STREQUAL "kiss_fixed" OR _golden_unreviewed)
  foreach(_mode load upgrade)
    add_test(NAME preset_${_mode} COMMAND ${Python3_EXECUTABLE} -I
      ${CMAKE_CURRENT_SOURCE_DIR}/preset/acceptance.py ${_mode} $<TARGET_FILE:vcompat-preset>
      ${CMAKE_CURRENT_SOURCE_DIR}/fixtures --goldens ${CMAKE_CURRENT_SOURCE_DIR}/goldens/${_golden_compiler} ${_golden_profile_args})
    set_tests_properties(preset_${_mode} PROPERTIES LABELS preset TIMEOUT 180 SKIP_RETURN_CODE 77)
  endforeach()
  add_test(NAME fixture_reproducibility COMMAND ${Python3_EXECUTABLE} -I
    ${CMAKE_CURRENT_SOURCE_DIR}/preset/acceptance.py reproducibility $<TARGET_FILE:vcompat-preset>
    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures --generator ${PROJECT_SOURCE_DIR}/tools/fixtures/make_fixtures.py
    ${_golden_unreviewed_args})
  set_tests_properties(fixture_reproducibility PROPERTIES LABELS preset TIMEOUT 180 SKIP_RETURN_CODE 77)
endif()

add_executable(test_preset_api unit/test_preset_api.cpp)
target_link_libraries(test_preset_api PRIVATE vcompat_core)
target_compile_options(test_preset_api PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
add_test(NAME preset_api COMMAND test_preset_api)

# P6: T-ROUNDTRIP and seed control (no audio thread).
add_executable(test_roundtrip unit/test_roundtrip.cpp)
target_include_directories(test_roundtrip PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(test_roundtrip PRIVATE vcompat_core)
target_compile_options(test_roundtrip PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
add_test(NAME preset_roundtrip COMMAND test_roundtrip ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)
set_tests_properties(preset_roundtrip PROPERTIES LABELS "preset;p6" TIMEOUT 900)

# Test code is ours and is held to -Werror. The upstream headers it includes are not
# (their warnings are visible in the vcompat_upstream build log instead), so for test
# targets ONLY the upstream directories are -isystem. compat/shim stays a normal -I:
# JuceHeader.h is our code and keeps being checked here.
add_library(vcompat_test_includes INTERFACE)
target_include_directories(vcompat_test_includes INTERFACE "${PROJECT_SOURCE_DIR}/compat/shim")
target_include_directories(vcompat_test_includes SYSTEM INTERFACE ${VCOMPAT_UPSTREAM_INCLUDE_DIRS})
add_library(vcompat_test_config INTERFACE)
target_link_libraries(vcompat_test_config INTERFACE vcompat_test_includes)
target_compile_definitions(vcompat_test_config INTERFACE ${_fft_defs})

add_executable(test_preset_primitives unit/test_preset_primitives.cpp)
target_include_directories(test_preset_primitives PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(test_preset_primitives PRIVATE vcompat_core vcompat_test_config)
target_compile_options(test_preset_primitives PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
add_test(NAME preset_primitives COMMAND test_preset_primitives)

# P9: decimal conversion of the strict JSON reader (std::from_chars or the strtod_l fallback).
add_executable(test_decimal_number unit/test_decimal_number.cpp)
target_include_directories(test_decimal_number PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(test_decimal_number PRIVATE vcompat_core)
target_compile_options(test_decimal_number PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
add_test(NAME decimal_number COMMAND test_decimal_number)
set_tests_properties(decimal_number PROPERTIES LABELS "unit;p9")

add_executable(test_preset_engine_boundary unit/test_preset_engine_boundary.cpp)
target_include_directories(test_preset_engine_boundary PRIVATE ${PROJECT_SOURCE_DIR}/src/core ${PROJECT_SOURCE_DIR}/src/core/engine)
target_link_libraries(test_preset_engine_boundary PRIVATE vcompat_core vcompat_test_config)
target_compile_options(test_preset_engine_boundary PRIVATE ${_test_warnings} -ffast-math -fno-math-errno)
add_test(NAME preset_engine_boundary COMMAND test_preset_engine_boundary)
# Patch 0008: waves are copied only while nothing they depend on has changed. A build with
# VCOMPAT_VERIFY_WAVE_REUSE=ON also calculates every copied wave and aborts on a difference.
add_executable(test_wave_reuse unit/test_wave_reuse.cpp)
target_include_directories(test_wave_reuse PRIVATE ${PROJECT_SOURCE_DIR}/src/core ${PROJECT_SOURCE_DIR}/src/core/engine)
target_link_libraries(test_wave_reuse PRIVATE vcompat_core vcompat_test_config)
target_compile_options(test_wave_reuse PRIVATE ${_test_warnings})
add_test(NAME oscillator_wave_reuse COMMAND test_wave_reuse ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)
set_tests_properties(oscillator_wave_reuse PROPERTIES LABELS "integration" TIMEOUT 3600)
add_test(NAME preset_boundaries COMMAND ${Python3_EXECUTABLE} -I
  ${CMAKE_CURRENT_SOURCE_DIR}/preset/boundaries.py $<TARGET_FILE:vcompat-preset>
  ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/init.vital)
set_tests_properties(preset_boundaries PROPERTIES LABELS preset TIMEOUT 180)

# T-SHIM: the JUCE-free stand-in, plus the trimmed upstream LoadSave on top of it.
add_executable(test_shim unit/test_shim.cpp)
target_link_libraries(test_shim PRIVATE vcompat_upstream vcompat_test_config)
target_compile_options(test_shim PRIVATE ${_test_warnings})
add_test(NAME shim_unit COMMAND test_shim
  --juce605-vectors ${CMAKE_CURRENT_SOURCE_DIR}/juce_vectors/juce605_shim_vectors.tsv
  --juce806-vectors ${CMAKE_CURRENT_SOURCE_DIR}/juce_vectors/juce806_shim_vectors.tsv)
add_test(NAME shim_no_file_access COMMAND ${PROJECT_SOURCE_DIR}/tests/build/check_shim_file_access.sh $<TARGET_FILE:test_shim>)
set_tests_properties(shim_unit shim_no_file_access PROPERTIES LABELS unit)
set_tests_properties(shim_no_file_access PROPERTIES SKIP_RETURN_CODE 77)
if("address" IN_LIST VCOMPAT_SANITIZE)
  # LeakSanitizer stops under ptrace (strace). The same test_shim binary is leak-checked
  # by shim_unit; ASan's memory-error checks stay on here. See docs/UB_REPORT.md F17.
  set_tests_properties(shim_no_file_access PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endif()

# Patch 0004 (FFT), both KISS modes. Header-only: these do NOT link the library,
# so their FFT mode can differ from the library's without breaking the ODR.
foreach(_mode fixed upstream)
  add_executable(test_fft_kiss_${_mode} unit/test_fft_patch.cpp)
  target_link_libraries(test_fft_kiss_${_mode} PRIVATE vcompat_test_includes)
  if(_mode STREQUAL "fixed")
    target_compile_definitions(test_fft_kiss_${_mode} PRIVATE VCOMPAT_FFT_KISS_FIXED=1 VCOMPAT_FFT_FORCE_KISS=1)
  else()
    target_compile_definitions(test_fft_kiss_${_mode} PRIVATE VCOMPAT_FFT_KISS_FIXED=0 VCOMPAT_FFT_FORCE_KISS=1)
  endif()
  target_compile_options(test_fft_kiss_${_mode} PRIVATE ${_test_warnings})
  find_package(Threads REQUIRED)
  target_link_libraries(test_fft_kiss_${_mode} PRIVATE Threads::Threads)
  add_test(NAME fft_patch_kiss_${_mode} COMMAND test_fft_kiss_${_mode})
  set_tests_properties(fft_patch_kiss_${_mode} PROPERTIES LABELS unit)
endforeach()
# P9 T-BENCH (report only; label "bench", not part of the default label sets of the
# sanitizer jobs). Prints TBENCH lines and writes bench.json in the test directory.
add_executable(bench_engine bench/bench_engine.cpp)
target_include_directories(bench_engine PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(bench_engine PRIVATE vcompat_core Threads::Threads)
target_compile_options(bench_engine PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
# Musical situations (chords, stabs, automation, moving modulation, every spectral morph); run by hand.
add_executable(bench_situations bench/bench_situations.cpp)
target_include_directories(bench_situations PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(bench_situations PRIVATE vcompat_core Threads::Threads)
target_compile_options(bench_situations PRIVATE ${_test_warnings})
add_test(NAME bench COMMAND bench_engine --out ${CMAKE_CURRENT_BINARY_DIR}/bench.json)
set_tests_properties(bench PROPERTIES LABELS "bench;p9" TIMEOUT 3600 RUN_SERIAL TRUE)
# P9 T-ARCH unit half: float-to-integer conversions on x86-64 and AArch64 (report + check).
add_executable(test_arch_conversions unit/test_arch_conversions.cpp)
target_link_libraries(test_arch_conversions PRIVATE vcompat_test_config)
target_compile_options(test_arch_conversions PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
add_test(NAME arch_conversions COMMAND test_arch_conversions)
set_tests_properties(arch_conversions PROPERTIES LABELS "unit;p9")

add_executable(test_ring_storage unit/test_ring_storage.cpp)
target_link_libraries(test_ring_storage PRIVATE vcompat_upstream vcompat_test_config)
target_compile_options(test_ring_storage PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
add_test(NAME ring_storage COMMAND test_ring_storage)
set_tests_properties(ring_storage PROPERTIES LABELS "unit;g9")
# P9 T-FFT for upstream's unchanged vDSP branch (Apple only; Accelerate).
if(APPLE)
  add_executable(test_fft_vdsp unit/test_fft_patch.cpp)
  target_link_libraries(test_fft_vdsp PRIVATE vcompat_test_includes Threads::Threads "-framework Accelerate")
  target_compile_definitions(test_fft_vdsp PRIVATE VCOMPAT_FFT_KISS_FIXED=0 VCOMPAT_FFT_FORCE_KISS=0 VCOMPAT_TEST_FFT_VDSP=1)
  target_compile_options(test_fft_vdsp PRIVATE ${_test_warnings})
  add_test(NAME fft_vdsp COMMAND test_fft_vdsp)
  set_tests_properties(fft_vdsp PROPERTIES LABELS "unit;p9")
endif()

# T-BUILD: link + smoke (the closure is complete enough to link and run one block).
add_executable(test_engine_link_smoke unit/test_engine_link_smoke.cpp)
target_link_libraries(test_engine_link_smoke PRIVATE vcompat_upstream vcompat_test_config)
target_compile_options(test_engine_link_smoke PRIVATE ${_test_warnings})
add_test(NAME engine_link_smoke COMMAND test_engine_link_smoke)

# Consumer view: linking vcompat_upstream alone must not expose the shim (compile-time check).
add_executable(test_no_shim_leak build/no_shim_leak.cpp)
target_link_libraries(test_no_shim_leak PRIVATE vcompat_upstream)
add_executable(test_core_no_shim_leak build/no_shim_leak.cpp)
target_link_libraries(test_core_no_shim_leak PRIVATE vcompat_core)
target_compile_options(test_core_no_shim_leak PRIVATE ${_test_warnings})
add_test(NAME core_no_shim_leak COMMAND test_core_no_shim_leak)
target_compile_options(test_no_shim_leak PRIVATE ${_test_warnings})
add_test(NAME no_shim_leak COMMAND test_no_shim_leak)

add_test(NAME verify_upstream COMMAND ${PROJECT_SOURCE_DIR}/tools/scripts/verify_upstream.sh)
add_test(NAME verify_upstream_negative COMMAND ${PROJECT_SOURCE_DIR}/tests/build/verifier_negative_test.sh)
add_test(NAME symbol_scan COMMAND ${PROJECT_SOURCE_DIR}/tools/scripts/scan_symbols.sh ${PROJECT_BINARY_DIR})
# T-NET runtime half (P7): compat-render without a network (unshare -rn); 77 = not run.
add_test(NAME net_unshare COMMAND ${PROJECT_SOURCE_DIR}/tests/build/check_no_network.sh
  $<TARGET_FILE:compat-render> ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${CMAKE_CURRENT_BINARY_DIR}/net_unshare)
set_tests_properties(net_unshare PROPERTIES SKIP_RETURN_CODE 77 LABELS "p7")
set_tests_properties(engine_link_smoke no_shim_leak verify_upstream verify_upstream_negative symbol_scan
                     PROPERTIES LABELS build)
if(CMAKE_GENERATOR STREQUAL "Ninja")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME build_isolation COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/scripts/check_build_isolation.py ${PROJECT_BINARY_DIR})
  set_tests_properties(build_isolation PROPERTIES LABELS build)
endif()

# ---------------------------------------------------------------- P4: host, MIDI, renderer
# T-MIDI mock half: adapter + chunk scheduler against a recording engine (no engine linked).
add_executable(test_midi_adapter host/test_midi_adapter.cpp)
target_include_directories(test_midi_adapter PRIVATE ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src/core)
target_compile_options(test_midi_adapter PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
add_test(NAME host_midi_mock COMMAND test_midi_adapter)
set_tests_properties(host_midi_mock PROPERTIES LABELS "unit;p4")

# EngineHost against the real engine (T-RETIRE, T-RAPID, T-ALLOC, timing, lifecycle).
add_executable(test_engine_host host/test_engine_host.cpp)
target_include_directories(test_engine_host PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(test_engine_host PRIVATE vcompat_core Threads::Threads)
target_compile_options(test_engine_host PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
foreach(_mode lifecycle timing crossfade changeover changenotes retire saturation alloc cycles)
  add_test(NAME host_${_mode} COMMAND test_engine_host ${_mode} ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)
  set_tests_properties(host_${_mode} PROPERTIES LABELS "integration;p4" TIMEOUT 900 SKIP_RETURN_CODE 77)
endforeach()
# The longest of them; ten minutes under the thread check, more on a busy machine.
set_tests_properties(host_changeover host_changenotes PROPERTIES TIMEOUT 3600)
add_test(NAME host_rapid_100 COMMAND test_engine_host rapid ${CMAKE_CURRENT_SOURCE_DIR}/fixtures 100)
set_tests_properties(host_rapid_100 PROPERTIES LABELS "stress;p4" TIMEOUT 900)
# P5: T-MULTI and concurrent loaders (also run under TSan for T-TSAN).
add_test(NAME host_multi COMMAND test_engine_host multi ${CMAKE_CURRENT_SOURCE_DIR}/fixtures 4 25)
add_test(NAME host_multi_all COMMAND test_engine_host multi ${CMAKE_CURRENT_SOURCE_DIR}/fixtures 4 10 small all)
add_test(NAME host_loaders COMMAND test_engine_host loaders ${CMAKE_CURRENT_SOURCE_DIR}/fixtures 8)
set_tests_properties(host_multi host_multi_all host_loaders PROPERTIES LABELS "stress;p5" TIMEOUT 1800)
# P6: T-MULTI deterministic clause and T-DENORM (x86; skipped elsewhere with code 77).
add_test(NAME host_multidet COMMAND test_engine_host multidet ${CMAKE_CURRENT_SOURCE_DIR}/fixtures 3 6)
add_test(NAME host_multidet_small COMMAND test_engine_host multidet ${CMAKE_CURRENT_SOURCE_DIR}/fixtures 2 4 small)
set_tests_properties(host_multidet host_multidet_small PROPERTIES LABELS "stress;p6" TIMEOUT 3600)
add_test(NAME host_denorm COMMAND test_engine_host denorm ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)
set_tests_properties(host_denorm PROPERTIES LABELS "timing;p6" TIMEOUT 900 RUN_SERIAL TRUE SKIP_RETURN_CODE 77)

add_executable(test_render_formats host/test_render_formats.cpp)
target_include_directories(test_render_formats PRIVATE ${PROJECT_SOURCE_DIR}/src/core)
target_link_libraries(test_render_formats PRIVATE vcompat_core)
target_compile_options(test_render_formats PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
add_test(NAME render_formats COMMAND test_render_formats)
set_tests_properties(render_formats PROPERTIES LABELS "unit;p4")

# compat-render end to end (P4): every fixture, CLI failure paths, real-engine T-MIDI.
foreach(_mode fixtures cli midi)
  add_test(NAME render_${_mode} COMMAND ${Python3_EXECUTABLE} -I
    ${CMAKE_CURRENT_SOURCE_DIR}/render/render_tests.py ${_mode} $<TARGET_FILE:compat-render>
    $<TARGET_FILE:vcompat-preset> ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${CMAKE_CURRENT_BINARY_DIR}/render_${_mode})
  set_tests_properties(render_${_mode} PROPERTIES LABELS "integration;p4" TIMEOUT 900)
endforeach()
# T-DET (P6): fresh-process and in-process (--deterministic) renders are bit-identical.
add_test(NAME render_det COMMAND ${Python3_EXECUTABLE} -I
  ${CMAKE_CURRENT_SOURCE_DIR}/render/render_tests.py det $<TARGET_FILE:compat-render>
  $<TARGET_FILE:vcompat-preset> ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${CMAKE_CURRENT_BINARY_DIR}/render_det)
set_tests_properties(render_det PROPERTIES LABELS "integration;p6" TIMEOUT 3600)

# REF-A null test (opt-in, test-only reference; see reference/README.md).
set(VCOMPAT_REFA_RENDER "" CACHE FILEPATH "Path to the test-only REF-A ref-render executable")
if(VCOMPAT_REFA_RENDER)
  if(NOT VCOMPAT_FFT_RESOLVED STREQUAL "kiss_upstream")
    message(FATAL_ERROR "VCOMPAT_REFA_RENDER needs -DVCOMPAT_FFT=kiss_upstream (REF-A shares upstream KISS)")
  endif()
  add_test(NAME refa_null_midi COMMAND ${Python3_EXECUTABLE} -I
    ${CMAKE_CURRENT_SOURCE_DIR}/reference/refa_null.py $<TARGET_FILE:compat-render> ${VCOMPAT_REFA_RENDER}
    ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${CMAKE_CURRENT_BINARY_DIR}/refa_null)
  set_tests_properties(refa_null_midi PROPERTIES LABELS "reference;p4" TIMEOUT 900)
endif()

# ---------------------------------------------------------------- P5: T-FUZZ
# Each target is built as a corpus replay test in every build (no libFuzzer needed),
# and as a libFuzzer executable with -DVCOMPAT_BUILD_FUZZERS=ON (Clang).
set(_fuzz_dir ${CMAKE_CURRENT_SOURCE_DIR}/fuzz)
foreach(_target fuzz_preset fuzz_preset_read fuzz_base64_lfo)
  set(_variants ${_target}_replay)
  if(VCOMPAT_BUILD_FUZZERS)
    list(APPEND _variants ${_target})
  endif()
  foreach(_exe ${_variants})
    if(_exe MATCHES "_replay$")
      add_executable(${_exe} fuzz/${_target}.cpp fuzz/replay_main.cpp)
    else()
      add_executable(${_exe} fuzz/${_target}.cpp)
      target_link_options(${_exe} PRIVATE -fsanitize=fuzzer)
    endif()
    target_include_directories(${_exe} PRIVATE ${PROJECT_SOURCE_DIR}/src/core ${PROJECT_SOURCE_DIR}/src/core/engine)
    target_link_libraries(${_exe} PRIVATE vcompat_core vcompat_test_config)
    target_compile_options(${_exe} PRIVATE ${_test_warnings} -fno-fast-math -fno-finite-math-only)
  endforeach()
endforeach()
add_test(NAME fuzz_replay_preset COMMAND fuzz_preset_replay ${_fuzz_dir}/corpus/fuzz_preset
  ${_fuzz_dir}/regressions/fuzz_preset ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)
add_test(NAME fuzz_replay_preset_read COMMAND fuzz_preset_read_replay ${_fuzz_dir}/corpus/fuzz_preset_read
  ${_fuzz_dir}/regressions/fuzz_preset_read)
add_test(NAME fuzz_replay_base64_lfo COMMAND fuzz_base64_lfo_replay ${_fuzz_dir}/corpus/fuzz_base64_lfo
  ${_fuzz_dir}/regressions/fuzz_base64_lfo)
set_tests_properties(fuzz_replay_preset fuzz_replay_preset_read fuzz_replay_base64_lfo PROPERTIES LABELS "fuzz;p5" TIMEOUT 1800)
