#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Symbol audit of the compatibility libraries and executables (T-NET; the symbol part
# of T-JUCE8, which runs it from tools/scripts/audit_juce8.py).
#
#  * FAIL if any symbol (defined or undefined) is in namespace juce:: (demangled), or
#    mentions JUCE in its mangled form (nm's file-name lines are not counted).
#  * FAIL if they reference networking or HTTP functions (socket, connect,
#    getaddrinfo, curl_*, ...) or contain vital.audio hosts.
#  * Linux (P7): FAIL if compat-render or vcompat-preset depends on a shared library
#    outside the C/C++ runtime (ldd), e.g. libcurl, libssl, libcrypto, libgnutls.
#    macOS (otool -L) is not run here (P9).
#  * Report how many symbols live in the private shim namespace vcompat_shim::.
#
# The runtime half of T-NET (compat-render under `unshare -rn`) is
# tests/build/check_no_network.sh.
#
# Usage: tools/scripts/scan_symbols.sh BUILD_DIR
set -euo pipefail
BUILD=${1:-build}
LIB="$BUILD/libvcompat_upstream.a"
test -f "$LIB" || { echo "missing $LIB"; exit 1; }
LIBS=("$LIB")
if [ -f "$BUILD/src/core/libvcompat_core.a" ]; then LIBS+=("$BUILD/src/core/libvcompat_core.a"); fi
if [ -f "$BUILD/vcompat-preset" ]; then LIBS+=("$BUILD/vcompat-preset"); fi
if [ -f "$BUILD/compat-render" ]; then LIBS+=("$BUILD/compat-render"); fi
status=0

# nm prints "file:" and "member.o:" lines for archives and multiple inputs; those are
# paths (the build directory may itself be called e.g. build-juce8), not symbols.
all=$(nm -C "${LIBS[@]}" 2>/dev/null | grep -v '^$' | grep -v ':$' || true)
mangled=$(nm "${LIBS[@]}" 2>/dev/null | grep -v '^$' | grep -v ':$' || true)
total=$(printf '%s\n' "$all" | grep -c ' [A-Za-z] ' || true)
juce=$(printf '%s\n' "$all" | grep -c 'juce::' || true)
juce_mangled=$(printf '%s\n' "$mangled" | grep -ci 'juce' || true)
shim=$(printf '%s\n' "$all" | grep -c 'vcompat_shim::' || true)
echo "symbols in ${LIBS[*]}: $total"
echo "  in namespace juce:: (demangled):   $juce"
echo "  mentioning 'juce' (mangled):        $juce_mangled"
echo "  in private namespace vcompat_shim:: $shim"
if [ "$juce" != 0 ] || [ "$juce_mangled" != 0 ]; then
  printf '%s\n' "$all" | grep -i 'juce' | head -20
  echo "FAIL: JUCE symbols present"; status=1
fi

undef=$(nm -u -C "${LIBS[@]}" 2>/dev/null | awk 'NF>=2 {print $NF}' | sort -u)
net=$(printf '%s\n' "$undef" | grep -E '^(socket|connect|bind|listen|accept|getaddrinfo|gethostbyname|send|sendto|recv|recvfrom|curl_.*|SSL_.*|CFNetwork.*|NSURL.*)$' || true)
echo "  undefined networking references:    $(printf '%s' "$net" | grep -c . || true)"
if [ -n "$net" ]; then echo "$net"; echo "FAIL: networking references"; status=1; fi
hosts=$(strings "${LIBS[@]}" | grep -ci 'vital\.audio' || true)
echo "  'vital.audio' strings:              $hosts"
if [ "$hosts" != 0 ]; then echo "FAIL: vital.audio strings present"; status=1; fi

if [ "$(uname -s)" = Linux ] && command -v ldd >/dev/null; then
  for exe in "$BUILD/compat-render" "$BUILD/vcompat-preset"; do
    [ -f "$exe" ] || continue
    deps=$(ldd "$exe" | awk '{print $1}' | sed 's#.*/##' | sort -u)
    extra=$(printf '%s\n' "$deps" | grep -Ev '^(linux-vdso\.so|libstdc\+\+\.so|libm\.so|libmvec\.so|libgcc_s\.so|libc\.so|ld-linux-[a-z0-9_-]+\.so|libpthread\.so|libdl\.so|librt\.so|libasan\.so|libubsan\.so|libtsan\.so|liblsan\.so|libc\+\+\.so|libc\+\+abi\.so|libunwind\.so)' || true)
    # Clang's static sanitizer runtimes (ASan, UBSan, TSan) link libresolv for their
    # interceptors; accepted only when the executable contains such a runtime.
    runtime=$(nm "$exe" 2>/dev/null | grep -Ec ' (__asan_init|__tsan_init|__ubsan_handle_[a-z_]+)$' || true)
    if printf '%s\n' "$extra" | grep -q '^libresolv\.so' && [ "$runtime" -gt 0 ]; then
      extra=$(printf '%s\n' "$extra" | grep -v '^libresolv\.so' || true)
      echo "  ldd $(basename "$exe"): libresolv accepted (pulled in by the sanitizer runtime linked into this build)"
    fi
    echo "  ldd $(basename "$exe"): $(printf '%s ' $deps)"
    if [ -n "$extra" ]; then echo "FAIL: $(basename "$exe") depends on $(printf '%s ' $extra)"; status=1; fi
  done
fi

echo "RESULT: $([ $status = 0 ] && echo PASS || echo FAIL)"
exit $status
