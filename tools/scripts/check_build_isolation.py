#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Build-isolation checks for milestone P2 (T-BUILD). Needs a Ninja build tree.

Usage: check_build_isolation.py BUILD_DIR

1. No JUCE on any include path: for every compile command in
   compile_commands.json, every -I / -isystem / -iquote / -idirafter directory
   (and the compiler's built-in search directories) is searched for juce_*
   module directories, juce_*.h files, JUCE directories, or a JuceHeader.h other
   than compat/shim/JuceHeader.h.
2. Real header dependencies: `ninja -t deps` lists every header each object
   actually included. Every JuceHeader.h must be compat/shim/JuceHeader.h and no
   header may come from a JUCE tree.
3. -ffast-math only in compile commands of upstream sources, never in a link
   command (handoff R6: crtfastmath.o would change the whole process's FP mode).
4. The shim directory does not leak: no target outside this repository's
   upstream/shim/test targets gets compat/shim on its include path. (The
   compile-time half of this check is tests/build/no_shim_leak.cpp.)
Exit status is non-zero on any failure.

In a tree configured with -DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON (milestone P7), the
objects of the test-only target juce8_coexistence compile real JUCE 8.0.6 on purpose:
checks 1 and 2 skip that target's objects (and say how many), check 4 still covers
them (they must never see compat/shim), and tools/scripts/audit_juce8.py audits them.
"""
import json
import os
import re
import shlex
import subprocess
import sys

BUILD = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "build")
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SHIM = os.path.join(ROOT, "compat", "shim", "JuceHeader.h")
JUCE_NAME = re.compile(r"^(juce_.*|JUCE)$")
failures = []


def fail(msg):
    failures.append(msg)
    print("FAIL", msg)


def scan_dir(d, seen):
    """Return offending paths under an include directory."""
    bad = []
    d = os.path.realpath(d)
    if d in seen or not os.path.isdir(d):
        return bad
    seen.add(d)
    for base, dirs, files in os.walk(d):
        for name in dirs:
            if JUCE_NAME.match(name):
                bad.append(os.path.join(base, name))
        for name in files:
            full = os.path.join(base, name)
            if name.startswith("juce_") and name.endswith(".h"):
                bad.append(full)
            if name == "JuceHeader.h" and os.path.realpath(full) != os.path.realpath(SHIM):
                bad.append(full)
    return bad


# 1. include paths
with open(os.path.join(BUILD, "compile_commands.json")) as f:
    commands = json.load(f)
seen = set()
shim_users = set()
include_flags = ("-I", "-isystem", "-iquote", "-idirafter")
JUCE8_OBJECTS = "/tests/juce8/CMakeFiles/juce8_coexistence.dir/"
juce8_skipped = 0
for entry in commands:
    args = entry.get("arguments") or shlex.split(entry["command"])
    is_juce8 = JUCE8_OBJECTS in "/" + entry.get("output", "")
    dirs = []
    i = 0
    while i < len(args):
        a = args[i]
        for flag in include_flags:
            if a == flag and i + 1 < len(args):
                dirs.append(args[i + 1]); i += 1
                break
            if a.startswith(flag) and len(a) > len(flag):
                dirs.append(a[len(flag):])
                break
        i += 1
    for d in dirs:
        if os.path.realpath(d) == os.path.realpath(os.path.dirname(SHIM)):
            shim_users.add(os.path.relpath(entry["file"], ROOT))
        if is_juce8:
            continue
        for bad in scan_dir(d, seen):
            fail(f"JUCE found on include path of {entry['file']}: {bad}")
    juce8_skipped += is_juce8
compiler = (commands[0].get("arguments") or shlex.split(commands[0]["command"]))[0]
probe = subprocess.run([compiler, "-x", "c++", "-E", "-v", "-"], input="", capture_output=True, text=True)
builtin, collecting = [], False
for line in probe.stderr.splitlines():
    if line.startswith("#include <...> search starts here"):
        collecting = True
        continue
    if line.startswith("End of search list"):
        break
    if collecting:
        builtin.append(line.strip().split(" (")[0])
for d in builtin:
    for bad in scan_dir(d, seen):
        fail(f"JUCE found in compiler built-in include directory: {bad}")
print(f"[1] include paths: {len(commands)} compile commands, {len(seen)} directories scanned "
      f"(including {len(builtin)} built-in), no JUCE" if not failures else "[1] include paths: FAILED")
if juce8_skipped:
    print(f"    skipped {juce8_skipped} compile commands of the test-only juce8_coexistence target (audit_juce8.py)")

# 2. actual header dependencies (Ninja deps log)
# `ninja -t deps` lists compile edges (object files, whose dependencies are headers) and,
# with CMake 3.27+ and a linker that writes dependency files (GNU ld 2.35+; CMake 3.31 on
# the CI runner does, CMake 3.28 here does not), link edges too, whose dependencies are the
# linked objects and libraries. Headers are checked for compile edges; for link edges every
# linked input is checked, so no target outside tests/juce8 may link a JUCE object either.
deps = subprocess.run(["ninja", "-C", BUILD, "-t", "deps"], capture_output=True, text=True, check=True).stdout
JUCE_PATH = re.compile(r"(/JUCE/|/juce_[^/]*/|/juce_[^/]*\.h$|/juce-src/)")
objects, headers, juceheaders = 0, set(), set()
skip, is_link, juce8_objects, juce8_links, links, link_inputs = False, False, 0, 0, 0, 0
for line in deps.splitlines():
    if line and not line.startswith(" "):
        output = line.split(": #deps", 1)[0]
        is_link = not output.endswith((".o", ".obj"))
        skip = JUCE8_OBJECTS in "/" + output or (is_link and "/tests/juce8/" in "/" + output)
        if is_link:
            juce8_links += skip
            links += not skip
        else:
            juce8_objects += skip
            objects += not skip
        continue
    h = line.strip()
    if not h or skip:
        continue
    p = os.path.realpath(os.path.join(BUILD, h))
    if is_link:
        link_inputs += 1
        if JUCE_PATH.search(p) or JUCE8_OBJECTS in p:
            fail(f"a target outside tests/juce8 links a JUCE object or library: {output} <- {p}")
        continue
    headers.add(p)
    if os.path.basename(p) == "JuceHeader.h":
        juceheaders.add(p)
    if JUCE_PATH.search(p):
        fail(f"object depends on a JUCE header: {output} <- {p}")
for p in juceheaders:
    if p != os.path.realpath(SHIM):
        fail(f"a JuceHeader.h other than the shim was included: {p}")
print(f"[2] header deps: {objects} objects, {len(headers)} distinct headers; JuceHeader.h resolved to: "
      + ", ".join(os.path.relpath(p, ROOT) for p in sorted(juceheaders))
      + (f"; skipped {juce8_objects} juce8_coexistence objects" if juce8_objects else ""))
print(f"    link deps (linker dependency files): {links} link edges, {link_inputs} linked inputs, no JUCE"
      + (f"; skipped {juce8_links} juce8_coexistence link edge(s)" if juce8_links else "")
      + ("" if links or juce8_links else " (this CMake/linker records none)"))

# 3. -ffast-math placement
cmds = subprocess.run(["ninja", "-C", BUILD, "-t", "commands"], capture_output=True, text=True, check=True).stdout
fast_compiles = 0
for line in cmds.splitlines():
    if "-ffast-math" not in line:
        continue
    is_compile = " -c " in line
    m = re.search(r" -c (\S+)", line)
    src = m.group(1) if m else ""
    if not is_compile:
        fail(f"-ffast-math in a non-compile (link) command: {line[:200]}")
    elif not any(path in src for path in ("/third_party/vital/src/unity_build/", "/src/core/engine/", "/tests/unit/test_preset_engine_boundary.cpp")):
        fail(f"-ffast-math used for a non-upstream source: {src}")
    else:
        fast_compiles += 1
print(f"[3] -ffast-math: {fast_compiles} compile commands (upstream and engine wrappers only), 0 link commands"
      if fast_compiles else "[3] -ffast-math: not found in any command")

# 4. who sees the shim directory
allowed = re.compile(r"^(third_party/vital/src/|compat/shim/|tests/unit/|tests/fuzz/|src/core/engine/)")
for f in sorted(shim_users):
    if not allowed.match(f):
        fail(f"compat/shim is on the include path of an unexpected source: {f}")
print(f"[4] shim include path used by {len(shim_users)} sources: " + ", ".join(sorted(shim_users)))

# 5. Safe sources must explicitly undo finite-math assumptions, and must not
# include upstream/shim/json headers even indirectly (actual Ninja dependencies).
safe_objects = set()
for entry in commands:
    src = os.path.realpath(entry["file"])
    if os.path.dirname(src) != os.path.join(ROOT, "src", "core") or not src.endswith(".cpp"):
        continue
    args = entry.get("arguments") or shlex.split(entry["command"])
    for flag in ("-fno-fast-math", "-fno-finite-math-only", "-fno-lto"):
        if flag not in args:
            fail(f"safe source missing {flag}: {src}")
    for a in args:
        if a == "-ffast-math" or a == "-ffinite-math-only" or a == "-Ofast":
            fail(f"unsafe floating-point flag for safe source: {src}: {a}")
    safe_objects.add(args[args.index("-o") + 1])
current = ""
for line in deps.splitlines():
    if line and not line.startswith(" "):
        current = line.split(": #deps", 1)[0]
    elif current in safe_objects:
        path = os.path.realpath(os.path.join(BUILD, line.strip()))
        if path.startswith(os.path.join(ROOT, "third_party") + os.sep) or path == SHIM:
            fail(f"safe object included engine header: {current}: {path}")
print(f"[5] safe/engine separation: {len(safe_objects)} safe objects checked")

print("RESULT:", "FAIL (%d)" % len(failures) if failures else "PASS")
sys.exit(1 if failures else 0)
