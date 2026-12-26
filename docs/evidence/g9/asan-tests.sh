set -eo pipefail
source /workspace/llvm18/activate
cd /workspace/g9-candidate
E=/workspace/g9-validation
S=/workspace/g9-san
export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1
export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
ctest --test-dir "$S" -R '^(ring_storage|engine_link_smoke|preset_engine_boundary|preset_api|host_lifecycle|host_alloc|host_crossfade|host_retire|host_saturation|host_timing|preset_roundtrip|host_multi|host_rapid_100|render_formats)$' -j2 -V >"$E/asan.log" 2>&1
