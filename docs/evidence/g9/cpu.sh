set -eo pipefail
source /workspace/llvm18/activate
E=/workspace/g9-validation
for id in base1 new1 new2 base2;do
 case "$id" in base*) b=/workspace/g9-build;; *) b=/workspace/g9-release;; esac
 args=(--quick)
 case "$id" in *1) args=();; esac
 "$b/tests/bench_engine" "${args[@]}" --out "$E/$id.json" >"$E/$id.log" 2>&1
done
