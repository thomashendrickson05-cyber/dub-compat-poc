set -eo pipefail
source /workspace/llvm18/activate
cd /workspace/g9-candidate
D=/workspace/g9-validation
B=/workspace/g9-release
sed -e 's/auto bytes=presetBytes(s);/std::vector<uint8_t> bytes;/' -e 's/j?presetBytes(s,j):bytes/bytes/' -e '/double base=currentRssMiB();/a\ printf("absoluteBase,0,%.3f,%.3f,0\\n",currentRssMiB(),peakRssMiB());' "$D/probe.cpp" >"$D/cold.cpp"
sed -e '/static void\* track/i static std::atomic<long> total,high;' -e '/\*p={n,pc}/i long v=total.fetch_add(n)+n,x=high.load();while(v>x\&\&!high.compare_exchange_weak(x,v)){}' -e 's/free(a);/total-=a->size;free(a);/' -e 's/void dump(){/void dump(){printf("new_live_and_peak_MiB %.4f %.4f\\n",total.load()\/1048576.,high.load()\/1048576.);/' "$D/profile.cpp" >"$D/high.cpp"
args=(-O3 -std=c++17 -DNDEBUG -I. -Iinclude -Isrc/core "$D/cold.cpp" "$B/src/core/libvcompat_core.a" "$B/libvcompat_upstream.a")
clang++ "${args[@]}" -o "$D/cold"
clang++ -DPROFILE -no-pie "$D/high.cpp" "${args[@]}" -o "$D/high"
for f in tests/fixtures/{init,oversampling_4x,wavetable_custom}.vital /tmp/g9-{three,stereo}.vital; do
 o=$D/cold-$(basename "$f" .vital)
 "$D/cold" 1 1 "$f" >"$o.csv"
 "$D/high" 1 1 "$f" 2>/dev/null | grep new_live >"$o.peak"
done
"$D/cold" 1 -1 tests/fixtures/init.vital >"$D/cold-reload.csv"
