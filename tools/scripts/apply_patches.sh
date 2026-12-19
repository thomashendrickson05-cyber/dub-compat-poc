#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Regenerate the patched working tree from the pristine upstream copy.
#
#   third_party/vital/pristine/{src,third_party}  (exact upstream bytes, never edited)
#     + third_party/vital/patches/*.patch         (applied in file-name order, zero fuzz)
#     = third_party/vital/{src,third_party}        (what the build compiles)
#
# Usage: tools/scripts/apply_patches.sh [OUTPUT_DIR]
#   With no argument the working tree in third_party/vital/ is replaced.
#   With OUTPUT_DIR the result is written there instead (used by verify_upstream.sh).
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
VDIR="$ROOT/third_party/vital"
OUT=${1:-$VDIR}

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
cp -R "$VDIR/pristine/src" "$VDIR/pristine/third_party" "$STAGE/"

shopt -s nullglob
for p in "$VDIR"/patches/*.patch; do
  if ! patch -p1 --batch --forward --fuzz=0 --no-backup-if-mismatch --quiet -d "$STAGE" < "$p"; then
    echo "FAILED to apply $(basename "$p")" >&2
    exit 1
  fi
  echo "applied $(basename "$p")"
done
# patch(1) may leave .orig/.rej files on failure; a successful run must leave none.
if find "$STAGE" -name '*.orig' -o -name '*.rej' | grep -q .; then
  echo "unexpected .orig/.rej files" >&2
  exit 1
fi

rm -rf "$OUT/src" "$OUT/third_party"
mkdir -p "$OUT"
cp -R "$STAGE/src" "$STAGE/third_party" "$OUT/"
