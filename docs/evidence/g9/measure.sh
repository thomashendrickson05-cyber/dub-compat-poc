set -eo pipefail
source /workspace/llvm18/activate
E=/workspace/g9-validation
C=/workspace/g9-release
B=/workspace/g9-build
cd /workspace/g9-candidate
for r in 1 2 3; do
 for s in silence note_1 chord_8 chord_8_unison_8 chord_8_3osc_unison_8_fx chord_8_os_4x poly_16; do
  "$C/tests/bench_engine" --memory-probe "$s"
 done
done >"$E/new.jsonl"
args=(-O3 -std=c++17 -DNDEBUG -I. -Iinclude -Isrc/core /workspace/g9/probe.cpp "$C/src/core/libvcompat_core.a" "$C/libvcompat_upstream.a")
clang++ "${args[@]}" -o "$E/probe"
"$E/probe" 5 8 >"$E/scale.csv"
"$E/probe" 4 -1 >"$E/reload.csv"
for f in /tmp/g9-{three,stereo}.vital; do
 "$E/probe" 1 1 "$f" >"$E/$(basename "$f").csv"
done
