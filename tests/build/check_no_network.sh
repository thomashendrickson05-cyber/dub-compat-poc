#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# T-NET, runtime half (test catalog 5.1): "On Linux, compat-render also runs successfully
# under unshare -rn (no network namespace)." The static half is tools/scripts/scan_symbols.sh.
#
# Inside `unshare -rn` (new user and network namespaces, no network) this script
#   1. lists the namespace's interfaces from /proc/net/dev: only the loopback "lo" may exist;
#   2. renders fx_chain.vital with compat-render and checks the exit status, the WAV file and
#      the report (frames, finite output, sound present).
# Exit 77 (reported by CTest as skipped, never as passed) when not on Linux or when the
# kernel does not allow unprivileged user namespaces (e.g. Ubuntu's AppArmor restriction;
# CI lifts it with `sysctl kernel.apparmor_restrict_unprivileged_userns=0`).
#
# Usage: check_no_network.sh COMPAT_RENDER FIXTURE_DIR WORK_DIR
set -u
CLI=$1 FIXTURES=$2 WORK=$3
if [ "$(uname -s)" != Linux ]; then echo "NOT RUN: T-NET unshare check is Linux-only"; exit 77; fi
if ! command -v unshare >/dev/null; then echo "NOT RUN: unshare not installed"; exit 77; fi
if ! err=$(unshare -rn true 2>&1); then
  echo "NOT RUN: unshare -rn is not permitted here: $err"
  exit 77
fi
mkdir -p "$WORK"
status=0

ifaces=$(unshare -rn sh -c 'tail -n +3 /proc/net/dev | cut -d: -f1 | tr -d " "' | sort | tr '\n' ' ')
echo "interfaces inside unshare -rn: ${ifaces}"
if [ "$ifaces" != "lo " ]; then echo "FAIL: expected only lo inside the network namespace"; status=1; fi

wav="$WORK/no_network.wav"; rep="$WORK/no_network.json"
rm -f "$wav" "$rep"
unshare -rn "$CLI" --preset "$FIXTURES/fx_chain.vital" --out "$wav" --report "$rep" \
  --notes 48,51,55,58 --length 1.0 --tail 0.5
rc=$?
echo "compat-render under unshare -rn: exit $rc"
if [ $rc != 0 ]; then echo "FAIL: compat-render failed without a network"; status=1; fi
if [ ! -s "$wav" ]; then echo "FAIL: no WAV written"; status=1; fi
if [ -s "$rep" ]; then
  python3 -I - "$rep" <<'PY' || status=1
import json, sys
r = json.load(open(sys.argv[1]))["render"]
print(f"report: frames {r['frames']}, finite {r['finite']}, peak {r['peak']:.4f}, silent {r['silent']}")
ok = r["frames"] == 72000 and r["finite"] is True and r["silent"] is False and r["peak"] > 1e-3
if not ok:
    print("FAIL: unexpected render report")
sys.exit(0 if ok else 1)
PY
else
  echo "FAIL: no report written"; status=1
fi
echo "RESULT: $([ $status = 0 ] && echo PASS || echo FAIL)"
exit $status
