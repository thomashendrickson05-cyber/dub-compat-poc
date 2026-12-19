#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Checks on third_party/vital/ that need no network.

Usage: check_allowlist.py REPO_ROOT

1. pristine hashes:  every manifest row exists under pristine/ with the exact
                     git blob SHA-1 and line count from MANIFEST.tsv.
2. allowlist:        pristine/ holds exactly the manifest rows; the working tree
                     (src/, third_party/) holds exactly the closure + third_party
                     rows. No extra file of any kind is allowed.
3. exclusions:       none of the files the handoff excludes (application,
                     GUI, networking, authentication, VitalFX engine) exist.
4. license headers:  every closure file (pristine and patched) carries the
                     GPL-3.0-or-later grant in its first 8 lines; third-party
                     files carry their own license markers.
5. LICENSE copy:     third_party/vital/LICENSE is byte-identical to pristine/LICENSE.
6. patch headers:    every patch begins with Reason/Upstream/Test fields.
Exit status is non-zero if any check fails.
"""
import hashlib
import os
import re
import sys

ROOT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
VDIR = os.path.join(ROOT, "third_party", "vital")
GPL_GRANT = b"either version 3 of the License, or"
EXCLUDED = re.compile(
    r"(synth_base|midi_manager|startup|synth_gui_interface|border_bounds_constrainer|"
    r"authentication|effects_engine|synth_plugin|synth_editor|firebase|JuceHeader)", re.I)

failures = []


def fail(msg):
    failures.append(msg)
    print("FAIL", msg)


def blob(data):
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def files_under(d):
    out = set()
    for base, dirs, files in os.walk(d):
        for f in files:
            full = os.path.join(base, f)
            out.add(os.path.relpath(full, d).replace(os.sep, "/"))
            if os.path.islink(full):
                fail(f"symlink not allowed: {full}")
    return out


rows = []
with open(os.path.join(VDIR, "MANIFEST.tsv"), encoding="utf-8") as f:
    for line in f:
        if line.startswith("#") or not line.strip():
            continue
        rows.append(line.rstrip("\n").split("\t"))

# 1. pristine hashes
for path, sha, lines, kind in rows:
    p = os.path.join(VDIR, "pristine", path)
    if not os.path.isfile(p):
        fail(f"pristine missing: {path}")
        continue
    data = open(p, "rb").read()
    n = data.count(b"\n") + (1 if data and not data.endswith(b"\n") else 0)
    if blob(data) != sha:
        fail(f"pristine hash mismatch: {path}")
    if n != int(lines):
        fail(f"pristine line count mismatch: {path} ({n} != {lines})")
closure = [r for r in rows if r[3] == "closure"]
print(f"[1] pristine: {len(rows)} manifest rows checked "
      f"({len(closure)} closure files, {sum(int(r[2]) for r in closure)} closure lines)")

# 2. allowlist
want_pristine = {r[0] for r in rows}
want_work = {r[0] for r in rows if r[3] in ("closure", "unity", "third_party")}
have_pristine = files_under(os.path.join(VDIR, "pristine"))
have_work = set()
for sub in ("src", "third_party"):
    have_work |= {sub + "/" + p for p in files_under(os.path.join(VDIR, sub))}
for extra in sorted(have_pristine - want_pristine):
    fail(f"file in pristine/ not in manifest: {extra}")
for extra in sorted(have_work - want_work):
    fail(f"file in working tree not in manifest: {extra}")
for missing in sorted(want_work - have_work):
    fail(f"working tree missing manifest file: {missing}")
top = files_under(VDIR)
allowed_top = {"LICENSE", "MANIFEST.tsv", "UPSTREAM.txt", "VENDORING.md"}
for t in sorted(top):
    first = t.split("/")[0]
    if "/" not in t and t not in allowed_top:
        fail(f"unexpected file in third_party/vital/: {t}")
    elif "/" in t and first not in ("pristine", "src", "third_party", "patches"):
        fail(f"unexpected directory in third_party/vital/: {first}")
for t in sorted(top):
    if t.startswith("patches/") and not re.fullmatch(r"patches/\d{4}-[a-z0-9-]+\.patch", t):
        fail(f"unexpected file in patches/: {t}")
print(f"[2] allowlist: pristine {len(have_pristine)} files, working tree {len(have_work)} files")

# 3. exclusions
for t in sorted(top):
    if EXCLUDED.search(os.path.basename(t)) or "/effects_engine/" in t:
        fail(f"excluded upstream component present: {t}")
print("[3] exclusions: checked")

# 4. license headers
for path, _sha, _lines, kind in rows:
    for tree in ("pristine", "") if kind != "upstream_doc" else ("pristine",):
        p = os.path.join(VDIR, tree, path) if tree else os.path.join(VDIR, path)
        if not os.path.isfile(p):
            continue
        head = b"".join(open(p, "rb").readlines()[:8])
        if kind in ("closure", "unity") and GPL_GRANT not in head:
            fail(f"GPL-3.0-or-later grant missing: {tree or 'working'}/{path}")
        if path.endswith("json/json.h") and b"Licensed under the MIT License" not in head:
            fail(f"MIT marker missing: {path}")
        if path.endswith("kissfft/kissfft.h") and b"SPDX-License-Identifier: BSD-3-Clause" not in head:
            fail(f"BSD-3-Clause marker missing: {path}")
print("[4] license headers: checked")

# 5. LICENSE copy
if open(os.path.join(VDIR, "LICENSE"), "rb").read() != open(os.path.join(VDIR, "pristine", "LICENSE"), "rb").read():
    fail("third_party/vital/LICENSE differs from pristine/LICENSE")
print("[5] LICENSE copy: checked")

# 6. patch headers
for t in sorted(top):
    if t.startswith("patches/"):
        text = open(os.path.join(VDIR, t), encoding="utf-8").read().split("\n--- ", 1)[0]
        for field in ("Reason:", "Upstream:", "Test:"):
            if field not in text:
                fail(f"{t}: header field {field} missing")
print("[6] patch headers: checked")

print("RESULT:", "FAIL (%d)" % len(failures) if failures else "PASS")
sys.exit(1 if failures else 0)
