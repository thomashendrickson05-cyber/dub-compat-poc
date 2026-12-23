#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""T-JUCE8 build, link and symbol audit (handoff R6 and test catalog 5.1; milestone P7).

Usage: audit_juce8.py BUILD_DIR JUCE8_EXECUTABLE

Needs a Ninja build tree configured with -DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON (GNU or LLVM
binutils on Linux; on macOS, P9, Apple's ld and LLVM nm). Every check prints what it
measured; any failure makes the exit status non-zero.

macOS (Mach-O) differences, P9: symbol names carry one leading underscore, which is removed
before any comparison (and added back for the canary's assembler label); the whole-archive
probe uses -Wl,-force_load,ARCHIVE per archive; Apple's ld reports a duplicate strong symbol
as "duplicate symbol"; linker warnings are fatal with -Wl,-fatal_warnings; visibility is
read with nm -m ("private external" = hidden) instead of readelf; dynamic exports of the
executable are its external defined symbols (nm -g --defined-only).

 [1] Compile commands (compile_commands.json):
     - compatibility-library objects (vcompat_core_safe, vcompat_core_engine,
       vcompat_upstream, vcompat_shim_obj) see no JUCE include directory and no JUCE_
       definition, and are built with -fvisibility=hidden -fvisibility-inlines-hidden;
     - the T-JUCE8 sources (tests/juce8/*.cpp) never see compat/shim or the upstream
       source directories (only the public include/vcompat headers);
     - every one of these commands is C++17.
 [2] Link line of juce8_coexistence: no -ffast-math, no duplicate-definition suppression
     (--allow-multiple-definition, -z muldefs, -allow_multiple_definition, ...), linker
     warnings fatal (-Wl,--fatal-warnings, Linux), and no crtfastmath constructor
     (set_fast_math) in the executable or in compat-render.
 [3] Links, re-run here from the exact Ninja command:
     a. the normal link: the linker prints nothing (no warnings);
     b. a whole-archive probe: the same link with both compatibility archives inside
        --whole-archive, so every one of their objects is linked next to the JUCE
        objects and any strong symbol defined on both sides would be a hard
        "multiple definition" error; must succeed and print nothing;
     c. negative control: (b) plus one object that redefines a strong symbol of the
        compatibility library; the link must fail with "multiple definition".
 [4] Symbols:
     a. nm -C over the compatibility libraries: zero juce:: symbols;
     b. externally visible symbols defined by both the compatibility libraries and the
        JUCE objects (weak ones included, which the linker would merge silently): none
        outside the C++ standard library's own template instantiations (identical code
        from the same libstdc++); a self-test shows the check detects a planted overlap;
     c. the compatibility libraries define no operator new/delete, malloc, free, ...
        (DUB MACHINE's tests replace the global operator new to count allocations);
     d. visibility: every defined global symbol of the compatibility libraries is
        hidden, except the standard library's template instantiations, which libstdc++
        declares with default visibility; the executable's dynamic symbol table exports
        no vital::, vcompat::, nlohmann::, vcompat_shim:: or global-namespace engine symbol;
     e. informative: externally linkable classes of upstream Vital in the global
        namespace (a name clash hazard against DUB MACHINE's own code, not against JUCE).
 [5] tools/scripts/scan_symbols.sh BUILD_DIR (zero juce:: symbols, no networking
     references, no vital.audio strings, ldd dependencies) passes.
"""
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

MACOS = sys.platform == "darwin"
BUILD = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else ""
EXE = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else ""
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
failures = []

COMPAT_TARGETS = ("vcompat_core_safe", "vcompat_core_engine", "vcompat_upstream", "vcompat_shim_obj")
COMPAT_LIBS = ("src/core/libvcompat_core.a", "libvcompat_upstream.a")
SUPPRESSION = re.compile(r"(allow-multiple-definition|allow_multiple_definition|muldefs|-z,muldefs|--noinhibit-exec|"
                         r"unresolved-symbols|warn-unresolved-symbols|-force_load|--no-fatal-warnings)")
ALLOCATOR_SYMBOLS = {"malloc", "free", "calloc", "realloc", "aligned_alloc", "posix_memalign", "memalign",
                     "valloc", "pvalloc", "_Znwm", "_Znam", "_ZdlPv", "_ZdaPv", "_ZdlPvm", "_ZdaPvm",
                     "_ZnwmRKSt9nothrow_t", "_ZnamRKSt9nothrow_t", "_ZnwmSt11align_val_t", "_ZnamSt11align_val_t",
                     "_ZdlPvSt11align_val_t", "_ZdaPvSt11align_val_t", "_ZdlPvmSt11align_val_t", "_ZdaPvmSt11align_val_t"}


def fail(msg):
    failures.append(msg)
    print("FAIL", msg)


def sh(args, **kw):
    return subprocess.run(args, capture_output=True, text=True, **kw)


def demangle(names):
    if not names:
        return []
    # -n: never strip a leading underscore (names are already normalized; LLVM's c++filt
    # strips one by default on Darwin).
    out = sh(["c++filt", "-n"], input="\n".join(names) + "\n").stdout.splitlines()
    return out if len(out) == len(names) else list(names)


def normal(name):
    """Mach-O symbol names carry one leading underscore; ELF names do not."""
    return name[1:] if MACOS and name.startswith("_") else name


# Standard-library entities by mangled name: std:: (St), __gnu_cxx::, __cxxabiv1::, including
# their typeinfo/vtables (_ZTI/_ZTS/_ZTV), guard variables (_ZGV) and local statics (_ZZ).
STD_MANGLED = re.compile(r"^_Z(?:T[ISVT]|GV|Z)?N?K?(?:St|9__gnu_cxx|10__cxxabiv1)")
# Compiler and sanitizer runtime artefacts emitted into every translation unit.
RUNTIME_ARTEFACTS = re.compile(r"^(DW\.ref\.__gxx_personality_v0|__gxx_personality_v0|__clang_call_terminate|"
                               r"_{2,3}(asan|ubsan|tsan|sanitizer|lsan)_[A-Za-z0-9_]+)$")


def is_std(mangled):
    """Same code from the same C++ standard library (or compiler runtime) on both sides."""
    return bool(STD_MANGLED.match(mangled) or RUNTIME_ARTEFACTS.match(mangled))


def target_of(entry):
    m = re.search(r"CMakeFiles/([^/]+)\.dir/", entry.get("output", ""))
    return m.group(1) if m else ""


def args_of(entry):
    return entry.get("arguments") or shlex.split(entry["command"])


def include_dirs(args):
    dirs, i = [], 0
    while i < len(args):
        a = args[i]
        for flag in ("-I", "-isystem", "-iquote", "-idirafter"):
            if a == flag and i + 1 < len(args):
                dirs.append(os.path.realpath(args[i + 1]))
                i += 1
                break
            if a.startswith(flag) and len(a) > len(flag):
                dirs.append(os.path.realpath(a[len(flag):]))
                break
        i += 1
    return dirs


def defined_globals(paths):
    """{mangled name: nm type} of externally visible defined symbols (weak and unique included).
    On macOS hidden ("private external") symbols are included as well: like hidden ELF
    symbols they still resolve across objects in a static link."""
    out = sh(["nm", "-g", "--defined-only"] + list(paths)).stdout
    result = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 3 and len(parts[1]) == 1:
            result[normal(parts[2])] = parts[1]
    return result


def overlap(compat, juce):
    """Shared externally visible names, split into (standard library, everything else)."""
    common = sorted(set(compat) & set(juce))
    names = demangle(common)
    std = [(m, d) for m, d in zip(common, names) if is_std(m)]
    other = [(m, d) for m, d in zip(common, names) if not is_std(m)]
    return std, other


def main():
    if not BUILD or not EXE:
        print(__doc__)
        return 2
    juce_dir = ""
    for line in open(os.path.join(BUILD, "CMakeCache.txt")):
        if line.startswith("JUCE_SOURCE_DIR:"):
            juce_dir = os.path.realpath(line.split("=", 1)[1].strip())
    if not juce_dir:
        fail("JUCE_SOURCE_DIR not in CMakeCache.txt (configure with -DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON)")
        return 1
    print(f"JUCE sources: {juce_dir}")
    version = sh(["ld", "-v"]) if MACOS else sh(["ld", "--version"])
    print(f"linker: {((version.stdout or '') + (version.stderr or '')).strip().splitlines()[0]}")

    # ---------------------------------------------------------------- [1]
    commands = json.load(open(os.path.join(BUILD, "compile_commands.json")))
    shim = os.path.realpath(os.path.join(ROOT, "compat", "shim"))
    upstream = os.path.realpath(os.path.join(ROOT, "third_party"))
    n_compat = n_ours = n_juce = 0
    for e in commands:
        t, args, src = target_of(e), args_of(e), os.path.realpath(e["file"])
        std = [a for a in args if a.startswith("-std=")]
        if t in COMPAT_TARGETS:
            n_compat += 1
            for d in include_dirs(args):
                if d == juce_dir or d.startswith(juce_dir + os.sep) or re.search(r"/juce_[^/]+$|/JUCE(/|$)", d):
                    fail(f"compatibility object sees a JUCE include directory: {src}: {d}")
            if any(a.startswith("-DJUCE_") for a in args):
                fail(f"compatibility object has a JUCE definition: {src}")
            for flag in ("-fvisibility=hidden", "-fvisibility-inlines-hidden"):
                if flag not in args:
                    fail(f"compatibility object built without {flag}: {src}")
        elif t == "juce8_coexistence":
            if src.startswith(juce_dir + os.sep):
                n_juce += 1
            else:
                n_ours += 1
                for d in include_dirs(args):
                    if d == shim or d.startswith(upstream + os.sep) or d == upstream:
                        fail(f"T-JUCE8 source sees a private compatibility include directory: {src}: {d}")
        else:
            continue
        if src.endswith((".c", ".m")):
            continue  # C / Objective-C sources (JUCE's bundled SheenBidi) have no C++ standard
        if std[-1:] not in (["-std=c++17"], ["-std=gnu++17"]):
            fail(f"not C++17 ({std}): {src}")
    print(f"[1] compile commands: {n_compat} compatibility objects (no JUCE include directory or definition, hidden "
          f"visibility), {n_ours} T-JUCE8 sources (no compat/shim or upstream include directory), "
          f"{n_juce} JUCE module sources; all C++ sources C++17")
    if n_compat == 0 or n_ours == 0 or n_juce == 0:
        fail("expected compatibility, T-JUCE8 and JUCE compile commands")

    # ---------------------------------------------------------------- [2]
    rel_exe = os.path.relpath(EXE, BUILD)
    link = sh(["ninja", "-C", BUILD, "-t", "commands", rel_exe]).stdout.strip().splitlines()[-1]
    link_cmd = link.strip()
    if link_cmd.startswith(": &&"):
        link_cmd = link_cmd[4:]
    if link_cmd.endswith("&& :"):
        link_cmd = link_cmd[:-4]
    link_args = shlex.split(link_cmd)
    flags = sorted({a for a in link_args if a.startswith("-") and not a.endswith((".o", ".a", ".so"))})
    print(f"[2] link line flags: {' '.join(flags)}")
    if "-ffast-math" in link_args or any("fast-math" in a for a in link_args):
        fail("-ffast-math on the juce8_coexistence link line")
    if sys.platform.startswith("linux") and "-Wl,--fatal-warnings" not in link_args:
        fail("-Wl,--fatal-warnings missing from the juce8_coexistence link line (tests/juce8/CMakeLists.txt)")
    if MACOS and "-Wl,-fatal_warnings" not in link_args:
        fail("-Wl,-fatal_warnings missing from the juce8_coexistence link line (tests/juce8/CMakeLists.txt)")
    bad = [a for a in link_args if SUPPRESSION.search(a)]
    if bad:
        fail(f"duplicate-definition or warning suppression on the link line: {bad}")
    libs_on_line = [a for a in link_args if a.endswith(COMPAT_LIBS)]
    if sorted(os.path.basename(a) for a in libs_on_line) != sorted(os.path.basename(a) for a in COMPAT_LIBS):
        fail(f"compatibility archives not on the link line as expected: {libs_on_line}")
    for binary in (EXE, os.path.join(BUILD, "compat-render")):
        if "set_fast_math" in sh(["nm", binary]).stdout:
            fail(f"crtfastmath constructor (set_fast_math) linked into {binary}")
    print("    no -ffast-math, no suppression flags, linker warnings are fatal; no crtfastmath constructor in "
          "juce8_coexistence or compat-render")

    # ---------------------------------------------------------------- [3]
    with tempfile.TemporaryDirectory() as tmp:
        def relink(extra_args, out_name, wrap):
            args = list(link_args)
            i = args.index("-o")
            args[i + 1] = os.path.join(tmp, out_name)
            if wrap:
                args = [a for a in args if a not in libs_on_line]
                pos = i + 2
                if MACOS:
                    args[pos:pos] = ["-Wl,-force_load," + lib for lib in libs_on_line]
                else:
                    args[pos:pos] = ["-Wl,--whole-archive"] + libs_on_line + ["-Wl,--no-whole-archive"]
            args += extra_args
            return sh(args, cwd=BUILD)

        p = relink([], "normal", False)
        out = (p.stdout + p.stderr).strip()
        if p.returncode != 0 or out:
            fail(f"normal link: exit {p.returncode}, linker output: {out[:1500]}")
        print(f"[3a] normal link: exit {p.returncode}, linker output {len(out)} bytes")

        p = relink([], "whole_archive", True)
        out = (p.stdout + p.stderr).strip()
        if p.returncode != 0 or out:
            fail(f"whole-archive probe link: exit {p.returncode}, linker output: {out[:3000]}")
        print(f"[3b] whole-archive probe (every compatibility object linked next to JUCE): exit {p.returncode}, "
              f"linker output {len(out)} bytes")

        # Negative control: a strong function symbol of the compatibility library, defined again.
        compat_defs = defined_globals(os.path.join(BUILD, lib) for lib in COMPAT_LIBS)
        strong = sorted(m for m, t in compat_defs.items() if t == "T" and m.startswith("_ZN7vcompat"))
        if not strong:
            fail("no strong vcompat:: function found for the negative control")
        else:
            canary_src = os.path.join(tmp, "canary.cpp")
            label = ("_" if MACOS else "") + strong[0]
            with open(canary_src, "w") as f:
                f.write(f'extern "C" void vcompat_audit_canary() __asm__("{label}");\n'
                        'extern "C" void vcompat_audit_canary() {}\n')
            canary_obj = os.path.join(tmp, "canary.o")
            arch = []
            if MACOS:  # same target as the link (e.g. -arch arm64 from CMAKE_OSX_ARCHITECTURES)
                for j, a in enumerate(link_args):
                    if a in ("-arch", "-isysroot", "-target") and j + 1 < len(link_args):
                        arch += [a, link_args[j + 1]]
                    elif a.startswith(("-mmacosx-version-min=", "--target=")):
                        arch.append(a)
            cc = sh([link_args[0], *arch, "-c", canary_src, "-o", canary_obj])
            if cc.returncode:
                fail(f"canary compile failed: {cc.stderr[:500]}")
            else:
                p = relink([canary_obj], "negative", True)
                out = p.stdout + p.stderr
                message = "duplicate symbol" if MACOS else "multiple definition"
                detected = p.returncode != 0 and message in out
                if not detected:
                    fail(f"negative control: duplicate {strong[0]} not reported (exit {p.returncode}): {out[:500]}")
                print(f"[3c] negative control (redefined {demangle([strong[0]])[0]}): exit {p.returncode}, "
                      f"'{message}' reported: {detected}")

    # ---------------------------------------------------------------- [4]
    libs = [os.path.join(BUILD, lib) for lib in COMPAT_LIBS]
    demangled_all = sh(["nm", "-C"] + libs).stdout
    juce_syms = [l for l in demangled_all.splitlines() if "juce::" in l]
    if juce_syms:
        fail(f"juce:: symbols in the compatibility libraries: {juce_syms[:10]}")
    print(f"[4a] nm -C over {', '.join(COMPAT_LIBS)}: {len(juce_syms)} juce:: symbols")

    obj_dir = os.path.join(BUILD, "tests", "juce8", "CMakeFiles", "juce8_coexistence.dir")
    juce_objs, our_objs = [], []
    for base, _, files in os.walk(obj_dir):
        for name in files:
            if name.endswith(".o"):
                full = os.path.join(base, name)
                (our_objs if os.path.dirname(full) == obj_dir else juce_objs).append(full)
    compat_defs = defined_globals(libs)
    juce_defs = defined_globals(juce_objs)
    std_shared, other_shared = overlap(compat_defs, juce_defs)
    for m, d in other_shared:
        fail(f"symbol defined by both the compatibility libraries and JUCE: {d} ({m}; compat {compat_defs[m]}, "
             f"JUCE {juce_defs[m]})")
    print(f"[4b] externally visible definitions: compatibility libraries {len(compat_defs)}, JUCE objects "
          f"{len(juce_defs)} ({len(juce_objs)} objects); shared: {len(other_shared)} outside the standard library, "
          f"{len(std_shared)} standard-library template instantiations")
    for m, d in std_shared:
        print(f"       standard library or runtime (one copy kept by the linker): {d[:150]}")
    # A merged copy is the same source, but the compatibility objects are compiled with
    # -ffast-math and JUCE's are not: a shared template that does floating-point arithmetic
    # could make the engine run JUCE's copy (or JUCE run ours). None may be shared.
    fp_math = re.compile(r"generate_canonical|_distribution|complex<|accumulate|inner_product|__lerp|hypot|"
                         r"::(sqrt|pow|exp|log|sin|cos|tan|atan2?|fmod|round|floor|ceil)\b")
    for m, d in std_shared:
        if fp_math.search(d):
            fail(f"shared standard-library instantiation does floating-point arithmetic: {d}")
    # Self-test of the overlap check: plant one compatibility symbol on the JUCE side.
    planted = next((m for m in sorted(compat_defs) if m.startswith("_ZN5vital")), None)
    if planted:
        _, found = overlap(compat_defs, dict(juce_defs, **{planted: "W"}))
        ok = planted in [m for m, _ in found]
        if not ok:
            fail("overlap self-test: a planted vital:: symbol was not detected")
        print(f"     self-test: planted {demangle([planted])[0][:80]} detected: {ok}")

    allocs = sorted(m for m in compat_defs if m in ALLOCATOR_SYMBOLS)
    if allocs:
        fail(f"compatibility libraries define allocator functions: {allocs}")
    print(f"[4c] allocator replacements defined by the compatibility libraries: {len(allocs)}")

    visible_default, hidden, auto_hidden = [], 0, set()
    for lib in libs:
        if MACOS:
            # nm -m: "<address> (<segment>,<section>) [weak] external|private external
            # [automatically hidden] [<annotations>] <name>". "weak external automatically
            # hidden" is a weak definition the static linker may hide in the final image; it
            # is still counted as default visibility here (the stricter reading), and each name
            # is classified like any other (P9: the first macOS run read "automatically" as the
            # symbol name).
            for line in sh(["nm", "-m", "--defined-only", lib]).stdout.splitlines():
                m = re.search(r"\) (?:weak )?(private external|external)( automatically hidden)? "
                              r"(?:\[[^\]]*\] )*(\S+)$", line)
                if not m:
                    continue
                if m.group(1) == "external":
                    visible_default.append(normal(m.group(3)))
                    if m.group(2):
                        auto_hidden.add(normal(m.group(3)))
                else:
                    hidden += 1
            continue
        for line in sh(["readelf", "-sW", lib]).stdout.splitlines():
            # Drop bracketed st_other annotations such as "[VARIANT_PCS]" (AArch64 vector-call
            # functions, e.g. libmvec's _ZGVnN4v_sinf), which add a column (P9).
            p = [t for t in line.split() if not (t.startswith("[") and t.endswith("]"))]
            if len(p) >= 8 and p[4] in ("GLOBAL", "WEAK") and p[6] != "UND":
                if p[5] == "DEFAULT":
                    visible_default.append(p[7])
                elif p[5] == "HIDDEN":
                    hidden += 1
    vd_mangled = sorted(set(visible_default))
    vd = demangle(vd_mangled)
    non_std_default = [d for m, d in zip(vd_mangled, vd) if not is_std(m)]
    for d in non_std_default:
        fail(f"default-visibility symbol outside the standard library: {d}")
    if MACOS:  # a Mach-O executable's exports are its external defined symbols
        dyn = sh(["nm", "-g", "--defined-only", "-C", EXE]).stdout.splitlines()
    else:
        dyn = sh(["nm", "-D", "--defined-only", "-C", EXE]).stdout.splitlines()
    leaked = [l for l in dyn if re.search(r"\b(vital|vcompat|vcompat_shim|nlohmann)::", l)]
    for l in leaked:
        fail(f"juce8_coexistence exports a compatibility symbol dynamically: {l}")
    print(f"[4d] visibility: {hidden} hidden definitions, {len(vd)} default (all standard-library templates: "
          f"{not non_std_default}); dynamic exports of juce8_coexistence: {len(dyn)} symbols, "
          f"{len(leaked)} from the compatibility code")
    if MACOS:
        auto_non_std = [d for m, d in zip(vd_mangled, vd) if m in auto_hidden and not is_std(m)]
        print(f"     of the default ones, {len(auto_hidden)} are weak definitions marked 'automatically hidden' "
              f"(counted as default), {len(auto_non_std)} of them outside the standard library")

    names = demangle(sorted(compat_defs))
    global_classes = set()
    for d in names:
        d2 = re.sub(r"^(typeinfo name for |typeinfo for |vtable for |VTT for |guard variable for )", "", d)
        m = re.match(r"^([A-Z][A-Za-z0-9_]*)::", d2)
        if m:
            global_classes.add(m.group(1))
    print(f"[4e] informative: {len(global_classes)} upstream classes in the global namespace with linkable "
          f"symbols (no clash with JUCE 8.0.6, see [4b]; a clash hazard only against same-named classes in "
          f"DUB MACHINE's own code): {', '.join(sorted(global_classes))}")

    # ---------------------------------------------------------------- [5]
    p = sh([os.path.join(ROOT, "tools", "scripts", "scan_symbols.sh"), BUILD])
    print("[5] scan_symbols.sh:")
    print("    " + "\n    ".join(p.stdout.strip().splitlines()))
    if p.returncode != 0:
        fail(f"scan_symbols.sh failed: {p.stderr.strip()[:500]}")

    print(f"RESULT: {'PASS' if not failures else 'FAIL (%d)' % len(failures)}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
