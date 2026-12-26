set -e
source /workspace/llvm18/activate
T=/workspace/g9-tsan
export TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1
ctest --test-dir "$T" -R '^(ring_storage|host_lifecycle|host_crossfade|host_retire|host_saturation|host_loaders|host_multidet_small|host_rapid_100|host_multi|preset_roundtrip)$' -j1 -V
