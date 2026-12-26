set -eo pipefail
source /workspace/llvm18/activate
E=/workspace/g9-validation
for id in base new; do
 if [[ $id = base ]]; then cd /workspace/dub-compat-poc; b=/workspace/g9-build; else cd /workspace/g9-candidate; b=/workspace/g9-release; fi
 clang++ -O3 -std=c++17 -DNDEBUG -I. -Iinclude -Isrc/core "$E/thread-cost.cpp" "$b/src/core/libvcompat_core.a" "$b/libvcompat_upstream.a" -o "$E/$id-cost"
done
for round in 1 2 3 4 5 6; do
 order="base new"
 if (( round%2==0 )); then order="new base"; fi
 for id in $order; do
   "$E/$id-cost" | sed "s/^/$round $id /"
 done
done >"$E/thread-cost.txt"
