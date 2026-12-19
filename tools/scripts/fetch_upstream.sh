#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Re-create third_party/vital/pristine/ from the pinned upstream commit.
#
# * Blobless partial clone into a fresh temporary directory; only the paths
#   needed are checked out. Nothing inside the downloaded tree is executed.
# * Only the files listed in third_party/vital/MANIFEST.tsv are copied, and each
#   copied file's git blob SHA-1 is checked against the manifest.
# * The patched working tree (third_party/vital/src and third_party/vital/third_party)
#   is then regenerated with tools/scripts/apply_patches.sh.
#
# Usage: tools/scripts/fetch_upstream.sh            (from the repository root)
set -euo pipefail

VITAL_URL=https://github.com/mtytel/vital
VITAL_COMMIT=636ca0ef517a4db087a6a08a6a8a5e704e21f836

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
MANIFEST="$ROOT/third_party/vital/MANIFEST.tsv"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

echo "upstream HEAD now: $(git ls-remote "$VITAL_URL" HEAD)"
git clone --quiet --filter=blob:none --no-checkout "$VITAL_URL" "$WORK/vital"
git -C "$WORK/vital" checkout --quiet "$VITAL_COMMIT" -- \
  LICENSE README.md src/synthesis src/common src/interface/look_and_feel/synth_strings.h \
  src/unity_build/common.cpp src/unity_build/synthesis.cpp \
  third_party/json third_party/kissfft

rm -rf "$ROOT/third_party/vital/pristine"
python3 -I "$ROOT/tools/scripts/copy_manifest.py" "$WORK/vital" "$ROOT/third_party/vital/pristine" "$MANIFEST"
"$ROOT/tools/scripts/apply_patches.sh"
