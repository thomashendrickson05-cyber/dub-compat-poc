# Design notes: milestones P0-P2

Status: P0, P1 and P2 are implemented. P3 has **not** been started (not approved).
Everything marked "measured" below was run on 2026-12-19 in an Ubuntu 24.04 x86-64
container with GCC 13.3.0, Clang 18.1.3, CMake 3.28.3 and Ninja 1.11.1; the logs are in
`docs/evidence/`. Nothing here was run on macOS or ARM64.

## 1. Layout

```
CMakeLists.txt                 top level: options, private config targets, vcompat_upstream
cmake/UpstreamSources.cmake    reads MANIFEST.tsv; checks unity units cover the closure exactly
cmake/Sanitizers.cmake         VCOMPAT_SANITIZE (for P5; unused so far)
compat/shim/                   JUCE-free stand-in (ours, AGPL-3.0-only), PRIVATE include path
third_party/vital/             vendored upstream (GPL-3.0-or-later): pristine/, patches/, src/, third_party/
tools/scripts/                 fetch, patch, verify, isolation and symbol checks
tests/unit/                    T-SHIM, patch-0004 FFT checks, engine link smoke
tests/build/                   no-leak compile check, file-access check, verifier negative test
docs/evidence/                 raw logs of the P2 build and test runs
```

Build products: `libvcompat_upstream.a` (static, PIC), containing upstream's two unity
translation units plus the shim objects. No `vcompat_core` yet: that is P3/P4 code.

## 2. How upstream is compiled

Upstream builds `src/synthesis` and `src/common` as two **unity translation units**
(`src/unity_build/synthesis.cpp`, `common.cpp`) that `#include` every `.cpp`. Many upstream
headers are not self-contained and only compile in that order (measured: compiling the
closure file by file gave errors in `synth_strings.h` (needs `vital::StereoEncoder`),
`wave_line_source.h` (`LineGenerator`), `load_save.cpp`, `tuning.cpp`, and in the
futils, StereoMemory, Envelope and ChorusModule code). Rather than patch many upstream headers,
this project compiles upstream's own unity files. Only `common.cpp` is patched (0005), to
drop the GUI and application `.cpp` files. `cmake/UpstreamSources.cmake` fails the
configure step unless the two unity files include each of the 87 closure `.cpp` files
exactly once and include nothing else.

Flags for upstream code: `-O3` (Release), `-ffast-math -fno-math-errno` (compile only,
as upstream), hidden visibility, PIC. SSE2 is the x86-64 baseline. `VCOMPAT_X86_AVX2=ON`
adds `-mavx2 -mfma` as a code-generation option only: Vital 1.0.6's own AVX2 path is
disabled (`#if VITAL_AVX2 ... static_assert(false)` in `poly_values.h`), so the engine
always uses its SSE2 `poly_float` on x86.

FFT backend option `VCOMPAT_FFT`:

| Value | Meaning | Default on |
|---|---|---|
| `vdsp` | upstream Accelerate/vDSP branch, untouched | Apple |
| `kiss_fixed` | KISS FFT with the vDSP packing contract (patch 0004) | Linux/Windows |
| `kiss_upstream` | KISS FFT with upstream's arithmetic unchanged (for measurement) | never |

The FFT definitions change class layouts, so they live in the private INTERFACE target
`vcompat_upstream_private_config`. Every translation unit that includes upstream headers
and links the library must use it (One Definition Rule).

## 3. Shim isolation (owner's instruction)

- `compat/shim/JuceHeader.h` declares everything in `namespace vcompat_shim`, followed by
  `using namespace vcompat_shim;` so upstream's unqualified names resolve without editing
  upstream. It `#error`s if real JUCE headers were included first.
- The directory reaches the compiler only through `vcompat_upstream_private_includes`,
  linked **PRIVATE** by `vcompat_upstream`, `vcompat_shim_obj` and the unit tests.
  `vcompat_upstream` exports no include directories at all.
- Checks (all pass, see `docs/evidence/p2-ctest-*-verbose.log`):
  - `no_shim_leak`: a consumer that links only `vcompat_upstream` compiles a file with
    `__has_include` guards; it fails to compile if `JuceHeader.h`, `sound_engine.h` or
    `fourier_transform.h` is visible.
  - `build_isolation` (`check_build_isolation.py`, Ninja builds):
    (1) no `juce_*`/`JUCE` directory or foreign `JuceHeader.h` on any include path, the compiler's
    built-in paths included; (2) Ninja's dependency log shows every `JuceHeader.h` used
    resolving to `compat/shim/JuceHeader.h`; (3) `-ffast-math` appears only in the two
    upstream unity compile commands and in no link command; (4) `compat/shim` is on the
    include path of exactly six sources: the two unity files, the shim and the three unit tests.
  - `symbol_scan`: `nm -C` of the library: 0 `juce::` symbols, 0 mangled `juce`,
    80 `vcompat_shim::` symbols, 0 undefined networking symbols, 0 `vital.audio` strings.
- **Not yet tested:** linking the library into a real JUCE 8.0.6 target in the same binary
  (handoff R6, test T-JUCE8, milestone P7). The private namespace is the design that
  should make this safe; it is not yet demonstrated.

### Warnings are not hidden

An earlier P2 draft marked the shim and upstream include directories `SYSTEM`. Because
the unity files find each engine `.cpp` through those search paths, GCC and Clang then
treated **all upstream code as system headers and silently dropped every warning**
(caught while preparing the evidence: `-Wall -Wextra` reported 0, which was not
credible). Fixed: the library build uses plain `-I`. Test targets alone see upstream
directories as `-isystem`, so that `-Werror` applies to test code, not to upstream headers.
`compat/shim` is a plain `-I` everywhere, so our header is checked by `-Werror`.

## 4. The shim surface (complete list)

Found by compiling the closure; nothing else is provided. Behaviour follows JUCE 6.0.5
(the version upstream used), read from its ISC-licensed `juce_core` / `juce_audio_basics`
sources at upstream commit 636ca0e (`third_party/JUCE/...`, not vendored here). Parts of
the shim are **adapted from JUCE** (Base64 closely; see `SOURCE_PROVENANCE.md` 3a) and carry
JUCE's ISC notice. (P0-P2 text said "written independently"; corrected after the PR #1 audit.)

| Name | Provided | Differences from JUCE 6.0.5 |
|---|---|---|
| `String` | over `std::string`: `trim`, `toLowerCase`, `getIntValue`, `getDoubleValue`, `getFloatValue`, `contains`, `containsOnly`, `upTo/fromFirst/LastOccurrenceOf`, `substring` (x2), `removeCharacters`, `operator[]`, `+`, `+=`, `==`, `!=`, `isEmpty`, `length` | Byte-indexed, not code-point-indexed (identical for ASCII; differs for non-ASCII UTF-8). `toLowerCase` is ASCII-only. Number parsing is always C-locale (JUCE is too). |
| `StringArray` | `addTokens` (both overloads, JUCE's quote/break semantics), `add`, `size`, `operator[]` (empty `String` out of range), iteration | none known |
| `File` | path holder, `getFileExtension`, `getFileNameWithoutExtension`, `readLines` | **No file access**: `readLines` yields nothing. Used only by `Tuning` for `.scl`/`.kbm`/`.tun` files, which `.vital` presets do not need. Checked by the `shim_no_file_access` test (strace). |
| `MemoryOutputStream` | `write`, `writeByte`, `getData`, `getDataSize`, initial size 256 | Preallocated storage is **zero-filled**. JUCE leaves it uninitialised, and upstream `memcpy`s the full expected size after decoding without checking how much was decoded (`wave_source.cpp:203-206`, `sample_source.cpp:332-335` and `341-344`). With a short or invalid Base64 string, real JUCE would copy uninitialised memory; the shim copies zeros, deterministically. |
| `Base64` | `convertFromBase64`, `toBase64` | Decoder follows JUCE exactly: groups of four, rejects invalid characters, `=` in positions 0-1 and partial groups; stops at NUL; continues after padding. Encoder is RFC 4648. |
| `FloatVectorOperations` | `disableDenormalisedNumberSupport`, `get/setFpStatusRegister` | Same bits as JUCE: MXCSR `0x8040` (FTZ+DAZ) on x86, FPCR bit 24 (FZ) on AArch64. |
| `JUCE_LEAK_DETECTOR`, `JUCE_DECLARE_NON_COPYABLE(_WITH_LEAK_DETECTOR)` | macros | Leak detector is empty. |
| `ProjectInfo::versionString` | `"1.0.6"` | Inside the shim namespace (JUCE generates it globally). |

Deliberately absent: `jassert` (the closure never uses it), any `juce::` namespace,
`NO_AUTH`/`HEADLESS` (never referenced by the closure), threads, files, networking.

## 5. Patches

| # | File(s) | Change | Test now | Test later |
|---|---|---|---|---|
| 0001 | `load_save.h/.cpp` | Keep only PCM helpers, `updateFromOldVersion`, `getAuthor/getLicense(json)`, version comparison; drop SynthBase, files, config, expiry | T-SHIM (version compare, author/licence) | T-UPGRADE (P3) |
| 0002 | `utils.h/.cpp` | `RandomGenerator::next_seed_` becomes `std::atomic<int>` | build | T-TSAN (P5) |
| 0003 | `synth_oscillator.cpp` | random phase: float to `uint32_t` through `int64_t` (was UB) | build; codegen probe (`docs/UB_REPORT.md`) | T-UBSAN (P5), T-ARCH (P9) |
| 0004 | `fourier_transform.h` | KISS: `thread_local` FFT singleton; optional vDSP packing contract; `VCOMPAT_FFT_FORCE_KISS` | `fft_patch_kiss_fixed`, `fft_patch_kiss_upstream` | T-FFT (P9, macOS), T-TSAN (P5) |
| 0005 | `unity_build/common.cpp` | drop GUI/application `.cpp` includes; include the three engine headers they had supplied | build, CMake coverage check | none |

Every patch header carries `Reason:`, `Upstream:` and `Test:` lines; the full rationale
is there. `diff -rq pristine/src src` shows exactly these 7 files differing.

### Patch workflow

```bash
tools/scripts/apply_patches.sh /tmp/stage      # pristine + patches into a scratch dir
# edit /tmp/stage/src/..., then regenerate the one patch you changed, e.g.:
#   (header lines) + diff -u --label a/src/X --label b/src/X pristine/src/X /tmp/stage/src/X
tools/scripts/apply_patches.sh                 # rewrite third_party/vital/src from scratch
tools/scripts/verify_upstream.sh               # must pass
```

## 6. Deviations from the handoff (and why)

| # | Handoff | Done instead | Why |
|---|---|---|---|
| D1 | Branches `poc/<milestone>-<slug>` | `claude/festive-feynman-hlu4ua` | The session that did the work can push only to that branch. Rename or merge as the owner prefers. |
| D2 | Vendor the patched tree; check by reverse-applying patches | `pristine/` copy + forward patch series; verifier re-applies and compares byte for byte | Owner asked to preserve a pristine 1.0.6 reference for audio comparisons; forward application with `--fuzz=0` is stricter and the pristine tree is hash-checked against upstream blob IDs. |
| D3 | Compile the 188 closure files individually | Compile upstream's two unity units (manifest kind `unity`, patch 0005) | Upstream headers are not self-contained (measured, section 2). Unity build keeps upstream headers byte-identical and matches upstream's own build. |
| D4 | Patch 0003 via `int32_t` | via `int64_t` | Matches the measured x86-64 codegen for every in-range value and stays defined if an unvalidated preset pushes the value past `INT32` range. |
| D5 | Patch 0004: thread-local scratch inside the transform | `thread_local` FFT singleton for the KISS branch | Per-oscillator transforms run on the audio thread and must not allocate; a thread-local instance allocates once per thread. |
| D6 | "Fix" KISS Nyquist handling | `kiss_fixed` is defined as **the vDSP branch's packing contract** (Nyquist in `data[N]`, upper half untouched) | Gives a precise, testable target identical to what Mac users of Vital hear; the upstream arithmetic remains selectable (`kiss_upstream`). |
| D7 | (none) | `VCOMPAT_FFT_FORCE_KISS` | Lets a Mac build use the KISS path for cross-architecture comparison later. |
| D8 | PUBLIC include directories on the upstream library | private INTERFACE config targets linked PRIVATE; the library exports nothing | Owner's instruction to keep shim include paths private. |
| D9 | Build upstream with `-w` | No `-w`, and no SYSTEM marking for the library build | Owner's instruction not to conceal compiler output. Warnings are counted in `PROGRESS.md`. |
| D10 | Define `NO_AUTH=1` (and `HEADLESS`) | Not defined | The closure never references them (checked with grep); the code they guard is not vendored at all. |
| D11 | Provide `jassert` in the shim | Not provided | Unused by the closure; adding unused surface would only hide future mistakes. |
| D12 | `ProjectInfo` at global scope | Inside `vcompat_shim` | Avoids a global symbol that could clash with a JUCE project's generated `ProjectInfo`. |
| D13 | (unspecified) | Shim compiled without `-ffast-math`, with `-Werror` | Our parsing code must handle NaN/inf deterministically (see `docs/UB_REPORT.md` F4). |
| D14 | `macos-arm64.yml` workflow in P0 | Not added | Owner said not to trigger macOS workflows; P0-P2 do not need one. Linux CI only. |
| D15 | P2 = compile only | Also a link + run smoke test (`engine_link_smoke`) | Proves the closure is complete (no missing symbols), at almost no cost. |
| D16 | T-SHIM vectors produced by a real JUCE executable | RFC 4648 vectors, an independent reference encoder, and edge cases derived from reading JUCE 6.0.5 source | Circular dependency: the JUCE-linked executable is T-JUCE8, milestone P7 (section 7). |

## 7. Circular dependencies between milestones, and how they were resolved

1. **T-SHIM needs JUCE-produced reference vectors, but the JUCE-linked tool is P7.**
   Resolved with standard vectors (RFC 4648), random round trips against an independent
   encoder written in the test, and edge cases taken from reading JUCE 6.0.5's source. A
   byte-for-byte comparison against real JUCE remains for P7.
2. **P2 "builds with -Werror" vs. upstream code that has hundreds of `-Wall -Wextra`
   warnings and must not be edited for style.** Resolved: `-Werror` applies to our code
   (shim, tests); upstream warnings stay visible but are not gated (section 3). P3/P4's
   `vcompat_core` will be held to `-Werror`.
3. **Patch tests (T-UPGRADE, T-TSAN, T-UBSAN, T-FFT, T-ARCH) belong to P3-P9, but the
   patches are created in P2.** Resolved: each patch header names its later test; P2
   adds what can run now (FFT numeric checks, shim tests, link smoke) and says plainly
   what has not run.
4. **Audio fixtures need `compat-render` (P3/P4), which needs the P2 library.** Nothing
   in P2 depends on fixtures; the pristine tree is kept so fixtures can later be rendered
   from unpatched upstream code as well.

## 8. Findings while verifying the handoff

Confirmed:
- All pins: Vital `636ca0e` (= HEAD of main), SUBstation `5ac3a0d`, sloppy-synth
  `21a8746` (branch `claude/vital-engine-arm-2f4ebh`) / `4ad82b2` (main), JUCE tag
  `8.0.6` = `51a8a6d`. (`git ls-remote`, 2026-12-19.)
- Appendix A: 188 paths, 0 blob-hash or line-count mismatches, 32,526 lines.
  Appendix B hashes match.
- Every closure file carries the GPL-3.0-or-later grant. No `juce::` qualifiers anywhere.
- KISS forward transform zeros the Nyquist bin (measured: in 1000/1000 random frames).

Corrections or additions to the handoff:
- **AVX2:** the handoff says the SIMD width is selected by macro. In 1.0.6, AVX2 is
  disabled outright (`static_assert(false)` under `VITAL_AVX2`); x86 always runs SSE2.
- **KISS inverse** (upstream) also counts the Nyquist bin twice and **reads the unused
  upper half** of the buffer (`data[N+2..2N)`). With stale data there, the measured
  error is about 5.0 on a signal of peak 0.06 (`fft_patch_kiss_upstream`).
- Spectral-morph code wraps time samples into `data[N..N+3]`; the vDSP branch reads
  `data[N]` as the Nyquist bin, so that is upstream Mac behaviour, reproduced by
  `kiss_fixed`.
- `synthesis/lookups/wave_frame.cpp:87-92` (`toTimeDomain`) copies `N+2` floats into
  `time_domain` (which holds `2N`) and then clears the unused tail of the **frequency**
  buffer instead of `time_domain[N+2..2N)`. With vDSP and with `kiss_fixed` this is
  harmless, because their inverse never reads that range. Upstream KISS's inverse does
  read it, so on Linux/Windows builds of Vital the result may depend on whatever those
  slots held before. Not patched; whether it changes audible output must be measured
  (P3 with fixtures, P9 cross-platform). Recorded as open question Q1 in `PROGRESS.md`.
- Spectral buffers are 1028 `poly_float`s, so the `data[N+1]` writes are in bounds.
- Yield spin-waits in `wavetable.cpp:87` and `sample_source.cpp:282,293` (handoff A5): confirmed,
  not changed in P2.
- The FFT singleton is used only by loader-side code and the `PredefinedWaveFrames`
  function-local static.
- `kissfft::transform` is `const` and uses a stack VLA scratch buffer (Clang flags
  `-Wvla-cxx-extension`, 4 times).
- `SoundEngine::process` leaves FTZ/DAZ set on return (measured: MXCSR `0x1fa0` before,
  `0x9fe0` after). A host must save and restore the FP mode around it (R7).
- JUCE 6.0.5's `MemoryOutputStream` leaves preallocated memory uninitialised; the shim
  zero-fills (section 4).
- SUBstation's stand-in performs file I/O and uses a lenient Base64 decoder; it was
  consulted only (no code copied), and those choices were not adopted.
- Under `-ffast-math`, `std::isfinite` compiles to a constant `true` (measured with
  GCC 13 and Clang 18). Inside the engine it is only used in `VITAL_ASSERT` (compiled out
  in Release), but nlohmann/json's overflow and non-finite checks also disappear. This
  matters for the P3 preset loader (`docs/UB_REPORT.md`, F4). Decision deferred to P3.

## 9. Not verified (honest list)

- macOS / Apple Silicon / vDSP builds: not built, not run (no macOS workflows by
  instruction).
- ARM64 Linux: not built.
- Windows / MSVC: not built.
- Coexistence with real JUCE 8.0.6 in one binary (T-JUCE8, P7).
- Thread-safety (TSan), UB under sanitizers (UBSan/ASan): not run (P5).
- Any audio comparison with upstream Vital: none yet (P3+). The link smoke test renders
  128 samples of **silence** only; it proves linking and basic execution, not sound.
- The DUB MACHINE pin `1670f0a` (repository not accessible from this session).
