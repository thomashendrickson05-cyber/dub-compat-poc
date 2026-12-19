#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Copy exactly the files listed in MANIFEST.tsv from an upstream checkout.

Usage: copy_manifest.py UPSTREAM_ROOT DEST_ROOT MANIFEST [--kinds k1,k2,...]

* Only paths listed in the manifest are copied; nothing else in the upstream
  tree is touched, executed or imported.
* Paths must be relative, must not contain '..', and must not be symlinks.
* After copying, every file's git blob SHA-1 is recomputed and compared with
  the manifest. Any mismatch aborts with a non-zero exit status.

Run with `python3 -I` (isolated mode) so nothing from the upstream tree or the
current directory can be imported.
"""
import hashlib
import os
import shutil
import sys


def git_blob_sha1(data: bytes) -> str:
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def read_manifest(path):
    rows = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            cols = line.split("\t")
            if len(cols) != 4:
                sys.exit(f"bad manifest row (expected 4 columns): {line!r}")
            rows.append(cols)
    return rows


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--kinds")]
    kinds = None
    for a in sys.argv[1:]:
        if a.startswith("--kinds="):
            kinds = set(a.split("=", 1)[1].split(","))
    if len(args) != 3:
        sys.exit(__doc__)
    src_root, dest_root, manifest = args
    errors = 0
    copied = 0
    for path, blob, _lines, kind in read_manifest(manifest):
        if kinds is not None and kind not in kinds:
            continue
        if os.path.isabs(path) or ".." in path.split("/"):
            sys.exit(f"unsafe manifest path: {path}")
        src = os.path.join(src_root, path)
        if os.path.islink(src) or not os.path.isfile(src):
            print(f"MISSING-OR-NOT-REGULAR {path}")
            errors += 1
            continue
        dst = os.path.join(dest_root, path)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)
        with open(dst, "rb") as f:
            actual = git_blob_sha1(f.read())
        if actual != blob:
            print(f"HASH-MISMATCH {path} manifest={blob} actual={actual}")
            errors += 1
        copied += 1
    print(f"copied {copied} files, {errors} errors")
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main()
