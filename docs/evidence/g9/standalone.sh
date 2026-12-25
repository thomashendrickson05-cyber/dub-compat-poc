set -eo pipefail
source /workspace/llvm18/activate
cd /workspace/g9-candidate
E=/workspace/g9-validation
C=/workspace/g9-release
for san in thread undefined,float-cast-overflow; do
 ninja -C "$C" -t commands test_arch_conversions | head -1 | sed "s@-MD .*@-O1 -gline-tables-only -fno-sanitize-recover=all -fsanitize=$san $PWD/tests/unit/test_ring_storage.cpp -o $E/ring-$san@" | bash
 "$E/ring-$san"
done
