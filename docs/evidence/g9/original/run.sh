#!/bin/bash
set -eo pipefail
source /workspace/llvm18/activate
cd /workspace/dub-compat-poc
D=/workspace/g9
B=/workspace/g9-build
test "$(git rev-parse HEAD)" = 772999756b674457d71c97e22f2e286ca4fb35e5
test -z "$(git status --porcelain)"
cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C "$B" -j3 bench_engine
args=(-O3 -std=c++17 -DNDEBUG -I. -Iinclude -Isrc/core "$D/probe.cpp" "$B/src/core/libvcompat_core.a" "$B/libvcompat_upstream.a")
clang++ "${args[@]}" -o "$D/probe"
clang++ -DPROFILE -no-pie "$D/profile.cpp" "${args[@]}" -o "$D/profile"
python3 - <<'PY'
import base64,json
s=json.load(open('tests/fixtures/sample_osc.vital'))
a=s['settings']['sample']
for k in ('samples','samples_stereo'):a[k]=base64.b64encode(base64.b64decode(a[k])*2048).decode()
a['length']*=2048
json.dump(s,open('/tmp/g9-stereo.vital','w'))
PY
for f in init mod_matrix sample_osc wavetable_custom wavetable_filesource /tmp/g9-stereo; do
 p=tests/fixtures/$f.vital
 [[ $f == /* ]] && p=$f.vital
 out=$D/${f##*/}
 "$D/probe" 1 1 "$p" >"$out.csv"
 "$D/profile" 1 1 "$p" 2>"$out.sites" >/dev/null
 sort -nr "$out.sites" | awk '{print "0x"$3}' | llvm-addr2line -f -C -e "$D/profile" | sed -n '1~2p' | paste <(sort -nr "$out.sites") - >"$out.alloc"
done
"$D/probe" 4 -1 >"$D/reload.csv"
"$D/probe" 5 8 >"$D/scale.csv"
for r in 1 2 3; do
 for scenario in silence note_1 chord_8 chord_8_unison_8 chord_8_3osc_unison_8_fx chord_8_os_4x poly_16 crossfade; do
 "$B/tests/bench_engine" --memory-probe "$scenario"
 done
done >"$D/bench.jsonl"
