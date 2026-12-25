set -e
source /workspace/llvm18/activate
cd "$1"
E=/workspace/g9-validation/comb
clang++ -O3 -std=c++17 -DNDEBUG -I. -Iinclude -Isrc/core "$E/audio.cpp" "$2/src/core/libvcompat_core.a" "$2/libvcompat_upstream.a" -o "$E/$3"
python3 "$E/audio.py" "$3" >"$E/$3.audio" 2>&1
