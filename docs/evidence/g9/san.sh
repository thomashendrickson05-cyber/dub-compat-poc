set -e
source /workspace/llvm18/activate
cd /workspace/g9-candidate
cmake -B "$1" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O1 -gline-tables-only -DNDEBUG" "-DVCOMPAT_SANITIZE=$2"
ninja -C "$1" -j2
