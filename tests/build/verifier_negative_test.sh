#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Proves tools/scripts/verify_upstream.sh can fail: each case tampers with a
# temporary copy of the vendored tree and expects verification to fail.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
status=0
for case in pristine-edit extra-file excluded-component unpatched-edit license-header bad-patch-header; do
  d="$WORK/$case"
  mkdir -p "$d"
  cp -R "$ROOT/tools" "$ROOT/third_party" "$d/"
  v="$d/third_party/vital"
  case $case in
    pristine-edit)      echo "// x" >> "$v/pristine/src/common/tuning.h" ;;
    extra-file)         touch "$v/src/synthesis/framework/extra.cpp" ;;
    excluded-component) touch "$v/src/common/synth_base.cpp" ;;
    unpatched-edit)     sed -i 's/kMaxBufferSize = 128/kMaxBufferSize = 256/' "$v/src/synthesis/framework/common.h" ;;
    license-header)     sed -i '1,8s/either version 3 of the License, or/either version 2/' "$v/src/common/tuning.cpp" ;;
    bad-patch-header)   sed -i '0,/^Reason:/s/^Reason:/Why:/' "$(ls "$v"/patches/*.patch | head -1)" ;;
  esac
  if "$d/tools/scripts/verify_upstream.sh" > "$d.log" 2>&1; then
    echo "FAIL: verification passed although '$case' was tampered with"; status=1
  else
    echo "ok: '$case' detected ($(grep -m1 -E 'FAIL|^[<>]' "$d.log" | cut -c1-110))"
  fi
done
echo "RESULT: $([ $status = 0 ] && echo PASS || echo FAIL)"
exit $status
