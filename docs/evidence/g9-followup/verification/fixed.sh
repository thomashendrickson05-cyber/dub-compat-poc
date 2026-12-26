#!/bin/bash
set -eo pipefail
source /workspace/llvm18/activate
export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
cd /workspace/review/inputs/fixtures
files=(init.vital wavetable_filesource.vital sample_osc.vital oversampling_4x.vital version_2_0.vital)
timeout 120 /workspace/g9-check/tests/fuzz_preset_replay "${files[@]}"
timeout 120 /workspace/g9-check/tests/fuzz_preset -runs=1 -timeout=120 -rss_limit_mb=4096 "${files[@]}"
