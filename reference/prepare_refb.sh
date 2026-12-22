#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Prepare and build REF-B (test-only reference renderer, specification section 4.13):
# apps/sloppy-render from sloppy-synth at the pinned commit, built as published (JUCE
# 6.0.5 bundled with its vital/ tree, juce_dsp FFT), unmodified. Everything is fetched
# and built in DEST, outside this repository; nothing from DEST is ever copied into it,
# linked into a compatibility-engine target, installed or shipped. REF-B output is
# compared with spectral metrics only (tools/parity/run_parity.py).
#
# usage: reference/prepare_refb.sh DEST
# result: DEST/build/sloppy-render
set -euo pipefail

URL=https://github.com/nfsp-ta/sloppy-synth
COMMIT=4ad82b29c81fb857e73f4e071d40cea7dcea0ae2
ROOT_TREE=097d0c1ed09496be14675f7ce9dbdccaa0efd887
declare -A TREES=(
  [vital/src]=c2cc78d672147a738f21750924668529a87ffab2
  [vital/third_party/JUCE]=878f28e9a388dfe3c11aaed0bf1f8c2f8de95a9d
  [apps/sloppy-render]=e042a898e99ed41def32f3dc19a1e78bf8ad1171
  [engine]=940b81c4618fec52c7f8d0b21f48b72467096ef0
)

DEST=${1:?usage: prepare_refb.sh DEST}
if [ -e "$DEST" ] && [ -n "$(ls -A "$DEST" 2>/dev/null)" ]; then
  echo "prepare_refb: $DEST exists and is not empty" >&2
  exit 1
fi
git clone --quiet --filter=blob:none --no-checkout "$URL" "$DEST/src"
actual=$(git -C "$DEST/src" rev-parse "$COMMIT^{tree}")
[ "$actual" = "$ROOT_TREE" ] || { echo "prepare_refb: root tree mismatch: $actual" >&2; exit 1; }
for path in "${!TREES[@]}"; do
  actual=$(git -C "$DEST/src" rev-parse "$COMMIT:$path")
  [ "$actual" = "${TREES[$path]}" ] || { echo "prepare_refb: tree hash mismatch for $path: $actual" >&2; exit 1; }
done
git -C "$DEST/src" checkout --quiet "$COMMIT"
[ -z "$(git -C "$DEST/src" status --porcelain)" ] || { echo "prepare_refb: checkout not clean" >&2; exit 1; }
cmake -S "$DEST/src" -B "$DEST/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSLOPPY_WITH_AUDIO_DEVICES=OFF >/dev/null
cmake --build "$DEST/build" --target sloppy-render
echo "prepare_refb: $DEST/build/sloppy-render built from sloppy-synth $COMMIT (tree $ROOT_TREE, unmodified)"
