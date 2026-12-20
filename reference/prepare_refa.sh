#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-only
#
# Prepare the external source tree for REF-A (test-only reference renderer).
# Fetches upstream Vital at the pinned commit into DEST (outside this repository),
# checks out only the paths REF-A compiles, and verifies their git tree hashes.
# Nothing from DEST is ever copied into this repository. Nothing in it is executed
# here; it is only compiled by reference/CMakeLists.txt.
#
# usage: reference/prepare_refa.sh DEST
set -euo pipefail

VITAL_URL=https://github.com/mtytel/vital
VITAL_COMMIT=636ca0ef517a4db087a6a08a6a8a5e704e21f836
# Git tree hashes at VITAL_COMMIT (identical to the vital/ tree of sloppy-synth's
# upstream-import commit 32d5063cd27ba5a24d9e259aae6b966fecfca02a; recorded in
# reference/README.md).
declare -A TREES=(
  [src]=ba1c9c5077fa84e4f206b88fda6da292be303c6c
  [third_party/JUCE]=e69f34748a866249360a6b3134d151a90179c9c9
  [third_party/json]=509af9289bb65a54c42b61a811039429cba0a7af
  [third_party/kissfft]=1baad33099c48ae6393119d198f231857ba9978e
  [third_party/concurrentqueue]=adb75a0ef3ab75df0293994c304c79032de5901b
)

DEST=${1:?usage: prepare_refa.sh DEST}
if [ -e "$DEST" ] && [ -n "$(ls -A "$DEST" 2>/dev/null)" ]; then
  echo "prepare_refa: $DEST exists and is not empty" >&2
  exit 1
fi
git clone --quiet --filter=blob:none --no-checkout "$VITAL_URL" "$DEST"
for path in "${!TREES[@]}"; do
  actual=$(git -C "$DEST" rev-parse "$VITAL_COMMIT:$path")
  if [ "$actual" != "${TREES[$path]}" ]; then
    echo "prepare_refa: tree hash mismatch for $path: $actual" >&2
    exit 1
  fi
done
git -C "$DEST" checkout --quiet "$VITAL_COMMIT" -- "${!TREES[@]}" LICENSE
git -C "$DEST" diff --quiet --cached "$VITAL_COMMIT" -- "${!TREES[@]}"
echo "prepare_refa: $DEST holds upstream $VITAL_COMMIT (${!TREES[*]}), tree hashes verified"
