#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Symbol audit of the compatibility libraries (milestone P2 part of T-JUCE8/T-NET).
#
#  * FAIL if any symbol (defined or undefined) of libvcompat_upstream.a is in
#    namespace juce:: (demangled), or mentions JUCE in its mangled form.
#  * FAIL if the library references networking or HTTP functions
#    (socket, connect, getaddrinfo, curl_*, ...) or contains vital.audio hosts.
#  * Report how many symbols live in the private shim namespace vcompat_shim::.
#
# The full T-JUCE8 test (linking next to real JUCE 8.0.6) is milestone P7.
#
# Usage: tools/scripts/scan_symbols.sh BUILD_DIR
set -euo pipefail
BUILD=${1:-build}
LIB="$BUILD/libvcompat_upstream.a"
test -f "$LIB" || { echo "missing $LIB"; exit 1; }
status=0

all=$(nm -C "$LIB" 2>/dev/null | grep -v '^$' | grep -v ':$' || true)
mangled=$(nm "$LIB" 2>/dev/null || true)
total=$(printf '%s\n' "$all" | grep -c ' [A-Za-z] ' || true)
juce=$(printf '%s\n' "$all" | grep -c 'juce::' || true)
juce_mangled=$(printf '%s\n' "$mangled" | grep -ci 'juce' || true)
shim=$(printf '%s\n' "$all" | grep -c 'vcompat_shim::' || true)
echo "symbols in $LIB: $total"
echo "  in namespace juce:: (demangled):   $juce"
echo "  mentioning 'juce' (mangled):        $juce_mangled"
echo "  in private namespace vcompat_shim:: $shim"
if [ "$juce" != 0 ] || [ "$juce_mangled" != 0 ]; then
  printf '%s\n' "$all" | grep -i 'juce' | head -20
  echo "FAIL: JUCE symbols present"; status=1
fi

undef=$(nm -u -C "$LIB" 2>/dev/null | awk 'NF>=2 {print $NF}' | sort -u)
net=$(printf '%s\n' "$undef" | grep -E '^(socket|connect|bind|listen|accept|getaddrinfo|gethostbyname|send|sendto|recv|recvfrom|curl_.*|SSL_.*|CFNetwork.*|NSURL.*)$' || true)
echo "  undefined networking references:    $(printf '%s' "$net" | grep -c . || true)"
if [ -n "$net" ]; then echo "$net"; echo "FAIL: networking references"; status=1; fi
hosts=$(strings "$LIB" | grep -ci 'vital\.audio' || true)
echo "  'vital.audio' strings:              $hosts"
if [ "$hosts" != 0 ]; then echo "FAIL: vital.audio strings present"; status=1; fi

echo "RESULT: $([ $status = 0 ] && echo PASS || echo FAIL)"
exit $status
