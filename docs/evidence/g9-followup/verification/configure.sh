#!/bin/bash
set -eo pipefail
source /workspace/llvm18/activate
test "$(git rev-parse HEAD)" = "${1:?full approved revision required}"
test -z "$(git status --porcelain)"
test ! -e "${2:?new empty build path required}"
tools/scripts/verify_upstream.sh
clang++ --version
cmake --version
ninja --version
cmake -S . -B "$2" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo '-DVCOMPAT_SANITIZE=address;undefined' -DVCOMPAT_BUILD_FUZZERS=ON
cmake --build "$2" --parallel 2 --target fuzz_preset fuzz_preset_replay
