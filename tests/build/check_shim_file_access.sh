#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# T-SHIM, file-access part: run the upstream tuning loader on a path through the
# shim's File and record every file-related system call with strace. The probe
# path must never be opened, stat'ed or otherwise touched.
#
# Usage: check_shim_file_access.sh PATH_TO_test_shim
set -euo pipefail
EXE=$1
if ! command -v strace >/dev/null; then
  echo "SKIPPED: strace not installed (result: not run)"; exit 77
fi
PROBE="/tmp/vcompat-shim-probe-$$-does-not-exist.scl"
LOG=$(mktemp)
trap 'rm -f "$LOG"' EXIT
if ! strace -f -e trace=%file -o "$LOG" "$EXE" --file-probe "$PROBE"; then
  echo "probe program failed"; exit 1
fi
echo "file-related system calls made by the probe process: $(wc -l < "$LOG")"
if grep -F "$PROBE" "$LOG"; then
  echo "RESULT: FAIL (the shim touched the probe path)"; exit 1
fi
echo "RESULT: PASS (probe path never touched)"
