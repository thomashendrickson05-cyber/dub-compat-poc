# SPDX-License-Identifier: AGPL-3.0-only
#
# P9: local ARM64 Linux cross build (Ubuntu packages g++-aarch64-linux-gnu and qemu-user).
# Used only to check ARM64 code paths before the native runners (ubuntu-24.04-arm in
# linux.yml, macos-15 in macos-arm64.yml) run them. Results under qemu are an emulation;
# measurements (T-BENCH, T-DENORM timing) are never taken from it. Usage:
#   cmake -S . -B build-a64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/aarch64-linux-gnu.cmake
# Running the tests needs the binfmt_misc registration for qemu-aarch64 (see docs/P9_COMPLETION.md),
# because the Python test drivers start the ARM64 executables directly.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_FIND_ROOT_PATH /usr/aarch64-linux-gnu)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_CROSSCOMPILING_EMULATOR qemu-aarch64;-L;/usr/aarch64-linux-gnu)
