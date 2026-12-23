# Evidence: milestone P2 (2026-12-19)

Raw, unedited logs from the runs summarised in `PROGRESS.md`. Ubuntu 24.04 x86-64,
GCC 13.3.0 / Clang 18.1.3, CMake 3.28.3, Ninja 1.11.1. Absolute paths in the logs refer
to the container the work was done in.

| File | Command |
|---|---|
| `p2-verify-upstream.log` | `tools/scripts/verify_upstream.sh` |
| `p2-verifier-negative.log` | `tests/build/verifier_negative_test.sh` |
| `p2-configure-gcc.log`, `p2-build-gcc.log` | `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release`; `cmake --build build` |
| `p2-ctest-gcc-verbose.log` | `ctest --test-dir build -V` |
| `p2-configure-clang.log`, `p2-build-clang.log` | same with `CC=clang CXX=clang++`, directory `build-clang` |
| `p2-ctest-clang-verbose.log` | `ctest --test-dir build-clang -V` |
| `p2-upstream-Wall-Wextra-{gcc,clang}.log` | informational: library only, `-DCMAKE_CXX_FLAGS="-Wall -Wextra" -DVCOMPAT_BUILD_TESTS=OFF` |

CI runs of `.github/workflows/linux.yml` upload the same kinds of logs as artifacts.
