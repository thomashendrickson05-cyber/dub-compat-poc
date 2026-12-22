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
# Exit 77 (reported by CTest as skipped, never as passed) when the isolation tool is
# missing or not permitted, e.g. Linux kernels that do not allow unprivileged user
# namespaces (Ubuntu's AppArmor restriction; CI lifts it with
# `sysctl kernel.apparmor_restrict_unprivileged_userns=0`).
#
# macOS (P9): there are no network namespaces; the same render runs under
# `sandbox-exec` with a profile that denies every network operation
# ("(version 1)(allow default)(deny network*)"). A probe first checks that the sandbox
# really refuses a socket connection (PermissionError, not "connection refused").
#
# Usage: check_no_network.sh COMPAT_RENDER FIXTURE_DIR WORK_DIR
set -u
CLI=$1 FIXTURES=$2 WORK=$3
mkdir -p "$WORK"
status=0
case "$(uname -s)" in
  Linux)
    if ! command -v unshare >/dev/null; then echo "NOT RUN: unshare not installed"; exit 77; fi
    if ! err=$(unshare -rn true 2>&1); then
      echo "NOT RUN: unshare -rn is not permitted here: $err"
      exit 77
    fi
    ifaces=$(unshare -rn sh -c 'tail -n +3 /proc/net/dev | cut -d: -f1 | tr -d " "' | sort | tr '\n' ' ')
    echo "interfaces inside unshare -rn: ${ifaces}"
    if [ "$ifaces" != "lo " ]; then echo "FAIL: expected only lo inside the network namespace"; status=1; fi
    ISOLATE=(unshare -rn)
    ;;
  Darwin)
    if ! command -v sandbox-exec >/dev/null; then echo "NOT RUN: sandbox-exec not available"; exit 77; fi
    PROFILE='(version 1)(allow default)(deny network*)'
    if ! sandbox-exec -p "$PROFILE" /usr/bin/true 2>/dev/null; then
      echo "NOT RUN: sandbox-exec is not permitted here"; exit 77
    fi
    probe=$(sandbox-exec -p "$PROFILE" python3 -I -c '
import socket
try:
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.settimeout(2)
    s.connect(("127.0.0.1", 9))
    print("connected")
except PermissionError as e:
    print("denied:", e)
except OSError as e:
    print("not denied:", e)
' 2>&1)
    echo "network probe inside the sandbox: $probe"
    case "$probe" in denied:*) ;; *) echo "FAIL: the sandbox did not deny a socket connection"; status=1 ;; esac
    ISOLATE=(sandbox-exec -p "$PROFILE")
    ;;
  *) echo "NOT RUN: no network isolation tool known for $(uname -s)"; exit 77 ;;
esac

wav="$WORK/no_network.wav"; rep="$WORK/no_network.json"
rm -f "$wav" "$rep"
"${ISOLATE[@]}" "$CLI" --preset "$FIXTURES/fx_chain.vital" --out "$wav" --report "$rep" \
  --notes 48,51,55,58 --length 1.0 --tail 0.5
rc=$?
echo "compat-render under ${ISOLATE[0]}: exit $rc"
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
