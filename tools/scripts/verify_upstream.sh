#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Verify the vendored upstream sources (handoff section 4.4, test T-ALLOWLIST).
#
#  A. check_allowlist.py: pristine blob hashes + line counts, exact allowlist,
#     excluded components absent, license headers, LICENSE copy, patch headers.
#  B. Reproducibility: pristine/ + patches/ (applied in order, zero fuzz) must
#     reproduce the committed working tree byte for byte.
#
# Deviation from the handoff (recorded in docs/DESIGN.md): the handoff proposed
# reverse-applying the patches to the working tree. We instead keep an
# immutable pristine copy and apply the patches forwards; this checks the same
# property and also keeps a pristine 1.0.6 reference in the repository.
#
# Usage: tools/scripts/verify_upstream.sh   (no network needed)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)

echo "== A. manifest, allowlist, headers"
python3 -I "$ROOT/tools/scripts/check_allowlist.py" "$ROOT"

echo "== B. pristine + patches reproduces the working tree"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
"$ROOT/tools/scripts/apply_patches.sh" "$OUT"
for sub in src third_party; do
  if ! diff -r "$OUT/$sub" "$ROOT/third_party/vital/$sub"; then
    echo "RESULT: FAIL (working tree differs from pristine + patches in $sub/)"
    exit 1
  fi
done
CHANGED=$(diff -rq "$ROOT/third_party/vital/pristine/src" "$ROOT/third_party/vital/src" | wc -l || true)
echo "working tree reproduced exactly; $CHANGED file(s) differ from pristine (all via patches)"
echo "RESULT: PASS"
