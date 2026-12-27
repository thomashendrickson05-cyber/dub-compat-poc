# Design notes: milestones P0-P5

Status: P0–P4 are implemented and accepted by the owner (P4 at `1fa77c0`). P5
(sanitizers, multi-instance stress, fuzzing) is implemented and awaits the owner's
review; see section 13 and `P5_COMPLETION.md`. P6 and later are not approved. The P4
design is in section 11 and `P4_COMPLETION.md`; older milestone assignments below are
historical.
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
translation units plus the shim objects. P3 adds `libvcompat_core.a` and the `vcompat-preset` CLI (section 10).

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
| 0006 | `synth_oscillator.cpp` | offset optional modulation buffers only when non-null | P3 valid renders / ASan / UBSan | broader P5 audit |
| 0007 | `decimator.*`, `sound_engine.*` | configure the output decimator before the first block (section 12) | T-ALLOC | none |
| 0008 | `synth_oscillator.*`, `wavetable.*` | **candidate:** copy a wave that is the same as before instead of calculating it again (section 18) | `oscillator_wave_reuse`, verify build, goldens | T-FUZZ on the final revision; Apple Silicon |
| 0009 | `processor_router.*`, `voice_handler.*` | **candidate:** bring every voice up to date before the first block (section 18) | `host_cycles`, goldens | T-FUZZ on the final revision; Apple Silicon |
| 0010 | `synthesis/lookups/memory.h` | **candidate:** delay buffers keep only the three samples twice that reading needs (section 18) | `ring_storage`, goldens, identity comparisons |

Every patch header carries `Reason:`, `Upstream:` and `Test:` lines; the full rationale
is there. `diff -rq pristine/src src` shows exactly the files named here differing (19 with
the candidate patches 0008 to 0010; `verify_upstream.sh` prints the number).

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
| D16 | T-SHIM vectors produced by a real JUCE executable | RFC 4648 vectors, an independent reference encoder, and edge cases derived from reading JUCE 6.0.5 source | Circular dependency: the JUCE-linked executable is T-JUCE8, milestone P7 (section 7). **Resolved in P7**: real JUCE 6.0.5 and 8.0.6 vectors (section 15). |

## 7. Circular dependencies between milestones, and how they were resolved

1. **T-SHIM needs JUCE-produced reference vectors, but the JUCE-linked tool is P7.**
   Resolved with standard vectors (RFC 4648), random round trips against an independent
   encoder written in the test, and edge cases taken from reading JUCE 6.0.5's source. A
   byte-for-byte comparison against real JUCE remains for P7. **Resolved in P7** (section
   15): vectors computed by real JUCE 8.0.6 (the T-JUCE8 executable) and JUCE 6.0.5 (REF-A
   tree) are committed in `tests/juce_vectors/` and checked by `shim_unit`.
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
  matters for the P3 preset loader (`docs/UB_REPORT.md`, F4). Resolved for the P3 entry points by the safe parsing/validation boundary (section 10).

## 9. Not verified (honest list)

- macOS / Apple Silicon / vDSP builds: not built, not run (no macOS workflows by
  instruction).
- ARM64 Linux: not built.
- Windows / MSVC: not built.
- Coexistence with real JUCE 8.0.6 in one binary (T-JUCE8): done in P7 on Linux x86-64 only (section 15); macOS, ARM64 and Apple clang/libc++ not run (P9).
- Thread-safety (TSan) and broad real-time UB audit remain P5. Applicable P3
  ASan/UBSan construction/render/rejection tests passed (PROGRESS.md).
- Any audio comparison with upstream Vital: none yet (P3+). The P2 link smoke test renders silence; P3 tests additionally play notes and
  check finite audio. Neither is a reference sound comparison.
- The DUB MACHINE pin `1670f0a` (repository not accessible from this session).

## 10. P3 preset pipeline and public API

`vcompat_core` exposes only standard C++ types in `include/vcompat/`. Opaque
`PresetDocument` and `BuiltEngine` have out-of-line destructors; consumers can use
`unique_ptr` without engine or shim headers. The only public include directory is
`include/`. The CLI and public API consumer tests do not see upstream headers.

Pipeline on a loader thread:

```
original bytes -> size/hash/strict JSON -> top-level validation/classification
 -> original structural/numeric/payload validation -> legacy or provisional 1.x conversion
 -> safe finite scan -> full validation again -> clamp/snap controls -> fresh engine
 -> actual wavetable/spectral/LFO/mapping finite checks -> inspect/dump/smoke render
```

The original DOM is retained separately and exposed by `originalDocumentJson`.
The upgraded/normalized copy is separate; no input file is ever rewritten. The
report records original-byte SHA-256/size/version, tier/reason, conversion checks,
and every issue with severity, stable code, RFC 6901 path and stage. Unknown keys
are retained and reported. Unknown modulation endpoints are skipped with warnings;
for newer 1.x documents this raises tier 3. Missing controls use upstream defaults.

### Safe code versus engine code (audit item 5)

- `src/core/*.cpp`: OBJECT `vcompat_core_safe`, no upstream or nlohmann headers,
  `-fno-fast-math -fno-finite-math-only -fno-lto -Wall -Wextra -Werror`.
- `src/core/engine/*.cpp`: OBJECT `vcompat_core_engine`, private upstream/shim
  definitions matching the engine and fast-math flags. Upstream headers alone use
  `-isystem` in these wrappers; the upstream unity build retains visible warnings.
- Direct DOM-to-DOM conversion preserves signed/unsigned/floating number kinds;
  no untrusted input is parsed with nlohmann. Upstream conversion exceptions are
  caught, and the returned DOM is checked in safe code before any build.
- Engine/render checks pass raw buffer bytes to out-of-line integer finite scans
  in safe code. A sanitizer run demonstrated why a bit test in a fast-math caller
  is insufficient: finite assumptions can still propagate through it. No acceptance
  or rendered-buffer decision depends on an inline fast-math finite check.
- `preset_engine_boundary` deliberately calls these safe functions from fast-math
  code with NaN/Inf buffers and an upgraded NaN DOM. Linked CLI tests additionally
  reject literal overflow, float overflow and embedded NaN/Inf. Build isolation
  checks actual Ninja header dependencies, flags, link commands and public consumers.

### Validation rules and limits

| Area | Rule / protection |
|---|---|
| Bytes / JSON | 64 MiB; valid UTF-8; no BOM, duplicate keys, comments, NaN/Infinity; depth 64; 2,000,000 values; double overflow rejected; underflow becomes signed zero |
| Version / metadata | Strict decimal MAJOR.MINOR.PATCH, four digits per part; required settings object; metadata strings at most 64 KiB |
| Controls | Numbers only, finite and within float magnitude; legacy numeric settings bounded to 1e7 before int conversions; normalization clamps and rounds indexed values with one warning per correction |
| Modulations / LFOs | At most 64 connections, 8 LFOs; endpoint strings required; optional mappings checked like LFOs |
| Line data | 1–100 points; exactly 2N coordinates and N powers; x in [0,1], nondecreasing; y in [-16,16], power in [-50,50]; warnings outside editor y [0,1] / power [-20,20]; matching line-source point counts |
| Wavetables | At most 3; up to 16 groups, 16 components/group, 257 keyframes/component; ten known component names; unique integer keyframe positions 0–256 |
| Wave data | Canonical RFC 4648 Base64; exactly 8,192 decoded bytes; all float32 values finite, magnitude at most 1e6 |
| File sources | Even PCM byte count, at most 10,000,000 samples; empty normalized audio refused; sample rate 1,000–384,000; enum ranges checked; positive window size 1e-3–1e6, nonnegative start at most 1e8 and derived integer-index bound |
| File fades / modifiers | Fade in [0,1]; one-sample fade singularity rejected at keyframes and interpolated rendered frames; phase mix and filter shape constrained to [0,1] to prevent chained gain/exponential overflow; other numeric modifier bounds checked before int/exp paths |
| Sample | 1–10,000,000 frames, rate 1,000–384,000; exact 2 bytes/frame/channel (4 before legacy 0.3.7), strict Base64, legacy floats finite; optional stereo length checked separately; mono frames above upstream's 1,764,000 cap produce `sample.mono_truncated` while the original document remains complete |
| Resources | Sample/file-source estimated peak memory at most 128 MiB: 40 B/sample frame/channel and 16 B/file-source sample; this is an estimate for payload-related allocations, **not** a total process RSS guarantee |
| Upgraded document | Re-check dimensions, embedded data, numbers and memory; reject newly created fourth wavetable or NaN before construction |

The file cap also bounds total embedded Base64 text. Both legacy wavetable keys are
validated because an old upgrader can replace the modern key with its legacy alias.
Missing historical settings can make the upstream upgrader throw; this is a clean
`upgrade.failed` rejection, not an attempt to invent historical defaults.

### Compatibility tiers (format assessment, not measured sound fidelity)

| Tier | Accepted behavior |
|---|---|
| 1 | 1.0.x or older, with upstream legacy upgrade where needed; 1.0.7+ patch releases reported as newer patches |
| 2 | 1.5/1.6 with only supported 1.0.6 features and provisional conversion rules |
| 3 | Other 1.x, unsupported unison/spectral choices, non-default 1.6 additions or unknown modulation endpoints: approximated/skipped with explicit warnings |
| 4 | 2.0+ refused |

Retail 1.5/1.6 rules are **provisional**, inherited from SLOPPY observations, not
independently verified against retail. Every such import emits
`version.provisional_rules`. Renumbered unison 5–11 maps down one; new 4 approximates
3, new 12 resets 0; unsupported choices reset to defaults and raise tier 3. Known
1.6 additions remain in the document, with aggregate warnings and extra warnings
when non-default. No conversion or sound equivalence is certified.

Unsupported legacy wavetable formats below 0.3.9, Line Source formats below 0.7.7,
and wavetable formats 2.0+ are refused explicitly. Formant vocal-tract style is an
upstream stub and warns. Cubic interpolation for non-Wave-Source components is an
upstream no-op and warns; values remain intact.

### Construction, dump and render semantics

Construction holds a process-wide mutex shared with catalog and legacy conversions.
A fresh tuning/engine/three creators are initialized; sample rate and modulation
switches are set before loading. Controls/defaults and mod wheel follow upstream;
modulations connect directly, in slot order, while the engine is not live. The
self-destination case is skipped and reported. Sample, wavetables, LFOs, oversampling
and all-sounds-off follow. No engine swap, host or audio-thread allocation policy
is implemented here.

Canonical dumps read actual engine controls, all 64 slots/amounts/mappings, eight
LFO shapes, each wavetable frame's little-endian float32 SHA-256, and actual sample
metadata and float32 channel hashes. `dump-waves` additionally exposes frame values
for numerical diagnostics. Sample hashes deliberately avoid upstream
`Sample::stateToJson`, which serializes its four leading guard values and omits
four trailing samples; default-document mirrors that serializer for a fresh engine.

`render-check` is a bounded smoke check: note 60, 0.1 seconds plus 0.05 seconds tail,
128-frame blocks, finite check before measuring peak/RMS. The public helper accepts
other bounded notes/durations. RAII restores FP state even if a call throws. No WAV,
MIDI host, sound comparison or real-time safety claim is part of P3.

### New deviations and test evidence

P3 intentionally adds control clamping/index snapping, missing-sample fallback with
warning, strict parser/Base64 policies, unsupported legacy refusals and the
`default-document` fixture bootstrap tool. Each differs from an unchecked upstream
load and is reported/documented. Original generated fixtures cover all ten wavetable
component types; strict golden and resource tests live in `tests/preset/`.

The sample seed counter, allocations (A1–A5), spin waits, real host FP restoration,
concurrency/TSan, deterministic seeds (P6), x86/NEON and vDSP/KISS differences remain
for the later milestones. macOS, ARM64, Windows and JUCE 8 coexistence are untested.
No audio has been compared against the original synth.

### Compiler comparison measured in P3

On Debian 13 / glibc 2.41, GCC 14.2 versus Clang 19.1.7: 22 of 25 golden files
are byte-identical. Only generated wavetable data differs. `dump-waves` values
were independently re-packed as little-endian float32 and every stored frame hash
verified with Python hashlib. Maximum absolute wavetable deltas: custom
1.1920928955078125e-7, file-source 8.344650268554688e-7, modifiers/Shepard
3.376323729753494e-5. Full counts and RMS deltas:
`docs/evidence/p3/compiler-comparison.json`. These are compiler diagnostics, not
comparisons against a reference synth or proof of audible equivalence.

Exact bit patterns can also vary with libm/toolchain versions. CI compares reviewed
platform-specific goldens; unexpected differences fail, with actual states/raw
values saved for investigation. No tolerance masks a hash mismatch.

Ubuntu exact overrides were independently reviewed from Linux CI diagnostics at
`652f7d4` (run 50534129972). Only frame hashes of file-source and modifier/Shepard
fixtures differ from Debian baselines; complete state hashes match the reviewed
JSON. `tests/CMakeLists.txt` auto-selects `ubuntu-24.04` on that OS and otherwise
uses the tested `debian-13` baseline; `VCOMPAT_GOLDEN_PROFILE` can select one
explicitly for reproducibility. This does not make other environments validated.
Missing overrides fall back to the baseline and still fail on any difference.
See `docs/evidence/p3/ubuntu-golden-review.json`.

A same-runtime reference build later identified a separate exact modifier-frame
result on Ubuntu 24.04 / GCC 13 / Intel Xeon 6975P-C. The approved c0d686c and
current executable produce identical 530,432 raw samples there, including the
new hash. The exact CPU-specific override is selected ahead of the OS/compiler
profile; all other states use the existing exact goldens. See
`docs/evidence/p3/ci-runtime-comparison.json`. No tolerance or golden autoupdate
is used, and no cross-CPU bit-identity or reference-sound claim follows.

The same comparison was repeated independently on Intel Xeon 6973P-C: identical
reference/current raw data and exactly the same variant hashes. The override
therefore explicitly covers the observed 6973P-C and 6975P-C models, with no
broader CPU-family assumption. See `ci-runtime-comparison-6973.json`.

## 11. P4 approval and preimplementation audit

The owner accepted P3 and authorized P4 only. The P4 request includes safe
publication/retirement, bounded queues, epochs, 10 ms equal-power transitions,
numeric update queues and targeted allocation/TSan stress tests. Earlier text
assigning all such work to P5 is historical. Seed control, full parity work and
platform programs retain their later milestone boundaries.

The owner supplied the original specification privately on 2026-12-20 (it is not
committed). The recovery audit reconciled it with the abbreviated handoff and the code;
discrepancies D1–D11 are in `P4_AUDIT.md`, and the implementation is section 12 below.

The accepted P3 ownership remains unchanged: one opaque `BuiltEngine` owns its
tuning, `SoundEngine`, three creators and metadata. Creators are destroyed before
the engine, and tuning after it. Construction/legacy conversion/catalog operations
share a loader-side mutex; P3 rendering expects exclusive engine ownership. That
mutex and the upstream `CircularQueue` are not a host publication protocol.

## 12. P4 engine host, MIDI adapter and offline renderer

### Threads and ownership

```
 loader / UI thread           builder thread (one per host)        audio thread
 requestLoad(bytes) ──queue──▶ readPreset → buildEngine (P3)
                               prepareDecimator, control table
                               exchange(pending) ─────────────────▶ take pending when no fade
                               (superseded pending: delete here)    live → fading, new → live
                                                                    10 ms equal-power fade
                                                                    fade done: push old engine
 serviceRetired() ◀────────────────── SPSC retire queue ◀────────── (queue full: hold, retry)
 delete if retiredAtEpoch < audioEpoch
```

- Public API: `include/vcompat/engine_host.h`. Implementation: `src/core/engine/engine_host.cpp`
  (engine half, fast-math like the other engine wrappers). Validation of rates, BPM and
  control values is in the safe half (`src/core/host_checks.cpp`).
- `requestLoad` copies the preset bytes and returns a request id (D2). Requests are
  built in order; with `coalesceQueuedRequests` only the newest queued request is built
  and the others report `Skipped`. Every request gets a `LoadOutcome` (built, rejected,
  skipped, failed) with the P3 import report.
- Construction is serialized by P3's process-wide `constructionMutex`; destruction
  takes the same mutex, so no engine is built and destroyed concurrently with another
  engine's catalog or legacy-conversion work.
- The audio thread never allocates, frees, locks, waits or touches files. It swaps
  pointers, renders, mixes the fade, applies queued controls and pushes finished
  engines into a preallocated queue. Engines are deleted only by the builder
  (superseded pending engines, never published) or by `serviceRetired` (published
  engines, only after an audio epoch later than their retirement), or at host teardown.
- Epoch: `audioEpoch` increments once per `process` call. The lifetime observer records
  request id, destroying thread, whether the engine was published, the epoch at
  retirement and the epoch at destruction (T-RETIRE).
- Saturation: if the retire queue is full when a fade ends, the finished engine is held
  (not rendered) and the push is retried every block; no new swap starts while an engine
  is held (D4). The pending slot is the single holdover, so a burst of loads cannot grow
  memory: at most live + fading/held + pending + queue capacity engines exist.

### Processing

- `process(out, n, events, count)` accepts any `n` from 0 up to the prepared maximum
  (`host_lifecycle`, prepared for 512, covers 0, 1, 127–129, 255–257, 300, 511, 512 and
  200 random sizes; every call advances the epoch by one and frames are counted
  exactly). Larger blocks (4096 in the test) are also rendered correctly because the host
  keeps no per-block buffers, but the documented contract stays `[0, maxBlock]`. It splits into chunks of 128 samples (upstream
  `kMaxBufferSize`) exactly like upstream `SynthPlugin::processBlock`: per chunk,
  `correctToTime`, deliver the chunk's MIDI events with their in-chunk offsets, render.
  REF-A confirms this produces bit-identical output to upstream's own loop.
- FP: MXCSR is saved, FTZ/DAZ set for processing (upstream engines leave denormal
  handling changed; JUCE wrappers set `ScopedNoDenormals`), recorded in the statistics,
  and restored before returning.
- Change of engine: 10 ms, **one engine after the other** since the final candidate (section 19;
  up to `7729997` both rendered during an equal-power crossfade). The first engine starts without a
  fade.
- Events go only to the live engine. On a swap, the adapter replays held controller
  state (pitch, mod wheel, pressure, slide, sustain, sostenuto) and then re-strikes held
  notes on the new engine in its first chunk (spec rule 4, extended: D9).
- Numeric controls: `setControl(index, value)` checks the value against the engine's
  control table (finite, in range, integral for indexed controls) and queues it (SPSC,
  preallocated); the audio thread applies queued values at chunk start with `Value::set`.
  `oversampling` and `polyphony` are refused as structural (they reallocate inside the
  engine; load a preset instead).
- `setBpm` validates (1–999 BPM) and stores an atomic value that the audio thread passes
  to the live and fading engines at the start of every `process` call, as a plug-in host's
  play head does each block.

### MIDI adapter

`src/core/midi_adapter.h` is a template over the engine type so the recording mock in
`tests/host/test_midi_adapter.cpp` can stand in for `SoundEngine`. It follows upstream
`MidiManager` (GPL-3.0-or-later; the table is in `P4_COMPLETION.md`):
velocities are `byte / 127`; pitch bend calls `setZonedPitchWheel(2·v/16383 − 1, ch, ch)`;
pressure and slide combine MSB/LSB as upstream (MSB starts at 0, LSB at −1 = unset);
CC121 and CC123 call upstream `allNotesOff(sample, channel)`, which releases **every**
channel and passes the channel index as the sample position (finding H1, D6): reproduced
on purpose so playback matches Vital, pinned by a test, not patched. Program change,
bank select and the soft pedal are ignored as upstream does; any other controller or
system message is counted as unsupported and reported (`compat-render` report), never
approximated. Malformed messages are counted.

### MIDI files and `compat-render`

- `src/core/midi_file.cpp`: SMF format 0/1 with PPQ timing (format 2 and SMPTE timing are
  rejected with a message), running status (kept across meta and sysex, as JUCE does),
  tempo map, mandatory end-of-track, limits (16 MiB, 1,000,000 events, 256 tracks,
  3,600 s). Events at the same tick: note-off before note-on (as JUCE `MidiFile`), then
  track, then file order. Sample position = `llround(seconds × rate)`.
- `tools/compat-render/main.cpp`: options, exit codes and report in `README.md`. Note
  names follow upstream `Tuning::noteToMidiKey` (as sloppy-render), in which octave
  numbers change at A: C3 = 48 and C4 = 60, but A3 = 45. MIDI numbers are unambiguous.
  Velocity floats are converted like JUCE `MidiMessage::floatValueToMidiByte`
  (round(v × 127)), D8.
- Output is written exactly as rendered. Peaks of exactly 2.1 come from upstream's output
  clamp (`sound_engine.cpp`), not from the renderer.

### Patch 0007 (decimator stage preparation)

Upstream `Decimator::process` configures its half-band stages lazily on the first block
and `setOversampleAmount` grows a shared buffer: one allocation (4,112 B at 4x, 8,208 B at
8x) on the audio thread in the first block after a load. Patch 0007 adds
`Decimator::prepareStages()` / `SoundEngine::prepareDecimator()`, which the builder calls
before publication. Renders of `oversampling_4x`, `normalize` and `init` are byte-identical
before and after the patch.

### Allocation counting (`tools/common/counting_allocator.h`)

Glibc builds interpose `malloc`/`free` and the aligned variants (this also catches
`operator new`); ASan builds replace `operator new/delete`; TSan builds cannot replace
either (its runtime defines them), so counting reports mode `none` and allocation
assertions print "not measured" (T-ALLOC exits as skipped) rather than passing on zeros.

### REF-A (test-only)

`reference/` builds upstream Vital 1.0.6 with its own loader, MIDI manager and plug-in
block loop against its bundled JUCE 6.0.5 without `juce_dsp`, from an external checkout
verified by tree hash. It is never part of the engine build. See `reference/README.md`.

### P4 deviations (in addition to D1–D11 in `P4_AUDIT.md`)

| # | Deviation | Reason |
|---|---|---|
| D12 | REF-A is built from upstream Vital directly (identical tree hashes to sloppy-synth's import commit), not with sloppy-synth's engine wrapper | sloppy-synth 4ad82b2 changes `kNumMacros` to 8, maps CCs to macros and reports version 1.5.5, so it is not Vital 1.0.6's path |
| D13 | REF-A null test limited to random-free fixtures | random phase depends on the process-wide seed counter; seed control is P6 |
| D14 | TSan runs do not count allocations | TSan's runtime owns `operator new` and `malloc`; allocation is proven by the GCC, Clang and ASan runs instead |
| D15 | `compat-render` note names keep upstream's A-based octave numbering | REF-A / sloppy-render parity; documented in usage and README; demos use MIDI numbers |
| D16 | The 1,000-request TSan stress uses the two smallest fixtures without coalescing (every request is built) | specification: "1,000 under TSan with a smaller fixture" |

## 13. P5: sanitizers, multi-instance stress and fuzzing

Approved by the owner on 2026-12-21 (P5 only). The checklist is `docs/P5_COMPLETION.md`;
findings F18–F24 are in `docs/UB_REPORT.md`.

### Sanitizer builds

`VCOMPAT_SANITIZE` (`cmake/Sanitizers.cmake`) instruments **every** target, upstream
unity units included, with `-fno-sanitize-recover=all`. Four builds are used:

| Build | Flags | Use |
|---|---|---|
| T-ASAN | Clang 18, `address;undefined` | full suite, blocking |
| T-UBSAN | Clang 18, `undefined;float-cast-overflow` | full suite, blocking |
| T-TSAN | Clang 18, `thread` | full suite plus the stress runs |
| informational | Clang 18, `-fsanitize=implicit-conversion` with recovery | listed, not gated (F20) |

A supplementary GCC 13 `address;undefined;float-cast-overflow` build is also run.

Two test-environment adjustments, both narrow and documented:

- `shim_no_file_access` runs under strace, where LeakSanitizer cannot work, so that one
  test sets `ASAN_OPTIONS=detect_leaks=0`. The same binary is leak-checked by `shim_unit`.
- UBSan instrumentation changes the fast-math code generation of one upstream unit, so
  an exact reviewed golden profile is selected for Clang 18 builds with `undefined` (F18).
  The policy stays "exact per build profile, never a tolerance".

### T-MULTI and concurrent loaders

`test_engine_host multi HOSTS N [small] [all]`:

- four `EngineHost` instances, each with its own audio thread and retire-service thread;
- four loader threads send requests to random hosts at random intervals.

Checks:

- each host ends on the largest request id it received, built from that request's bytes;
- no engine is destroyed on any audio thread;
- no audio-thread allocation (when countable), finite audio, and one epoch per block.

`all` turns off coalescing, so every request is built. The process-wide builder lock
(`constructionMutex`, handoff R2 mitigation 1) serializes all engine construction across
hosts.

`loaders` builds wavetable presets from two threads and compares every engine's full
state, including frame hashes, with a single-threaded reference. `test_fft_patch` adds
two threads transforming through the thread-local FFT singleton.

The deterministic clause of T-MULTI (renders equal to a single-instance render) depends
on seed history independence, which is P6, and is not claimed.

While designing T-MULTI, a real ordering bug was found and fixed: a request id was taken
before the queue lock (F19).

### Fuzzing

| Target | Path | Speed (ASan+UBSan, 1 core) |
|---|---|---|
| `fuzz_preset` | bytes → `readPreset` → `buildEngine` → 256-sample render | ~10–40 exec/s (engine construction ~0.27 s under ASan) |
| `fuzz_base64_lfo` | strict Base64 vs the JUCE-derived decoder (abort on disagreement); input spliced in as `/settings/lfos/0` → validation → upstream `LineGenerator` | ~18,000–30,000 exec/s |
| `fuzz_preset_read` (supplementary) | bytes → `readPreset` only (the hostile-input gate) | see `docs/P5_COMPLETION.md` |

How they are built and run:

- `-DVCOMPAT_BUILD_FUZZERS=ON` (Clang) adds `-fsanitize=fuzzer-no-link` to every target,
  so coverage includes upstream code; the fuzz executables link `-fsanitize=fuzzer`.
- Every build, GCC included, also compiles each target with `tests/fuzz/replay_main.cpp`.
  The `fuzz_replay_*` tests then run the committed corpus and every reproducer in
  `tests/fuzz/regressions/` as ordinary regression tests.
- Seeds and the dictionary come from the project's own fixtures (`tests/fuzz/make_seeds.py`).
  The full fixtures are passed as a second, read-only seed directory.

## 14. P6: deterministic playback, seed control and round-trip export

Approved by the owner on 2026-12-21 together with the conditional acceptance of P5 (the
`fuzz_preset` 10M execution count stays outstanding; `docs/FUZZ_PRESET_COMPLETION.md`).
Requirement-to-evidence checklist: `docs/P6_COMPLETION.md`.

### Seed control (handoff 4.8 / R8)

Upstream seeds every `RandomGenerator` from one process-wide counter
(`utils::RandomGenerator::next_seed_`, atomic since patch 0002), incremented by every
constructor and copy constructor. Users: FileSource, TriggerRandom, RandomLfo,
SynthOscillator, SampleSource and the default `Sample` noise. The SoundEngine constructor
creates every voice (`setPolyphony(kMaxPolyphony)`), so no generator is constructed while
processing; all of an engine's seeds are taken during its construction.

- `vcompat::resetSeedCounterForTesting(int seedBase)` sets the counter under the process-wide
  builder lock (`constructionMutex`). `seedCounterForTesting()` reads it.
- `BuildOptions::deterministicSeeds` / `seedBase` (and the same fields in
  `EngineHost::Options`): `makeFreshEngine` sets `next_seed_ = seedBase` inside the builder lock
  immediately before constructing the engine, as R8 specifies. Concurrent builds cannot
  interleave with it.
- Pre-warming: `RandomValues::instance()` (a function-local static in `synth_oscillator.h`,
  fixed seed 4) takes one counter value in its constructor, the first time a SynthOscillator is
  constructed in a process. Without care, the first deterministic build of a process would get
  a gap in its seed sequence that later builds do not. The reset therefore calls
  `RandomValues::instance()` before storing `seedBase`.
- Consequence: `--deterministic --seed-base 0` is **not** the same seed sequence as a fresh
  process without `--deterministic` (which has the gap after the first SynthOscillator). Both
  are reproducible. For REF-A (upstream in a fresh process) use fresh processes without
  `--deterministic`, as the P4 REF-A comparison did.
- Without `deterministicSeeds`, behaviour is upstream's: seeds continue across builds, so the
  second build of a random-using preset in one process sounds different (shown by the T-DET
  negative control).

What is *not* covered by seed control: anything that depends on host transport time
(`correctToTime` receives the host's frame position), block layout, MIDI timing and control
changes. Identical inputs at identical host frames are required for identical output; T-MULTI's
deterministic clause reproduces the frame at which each engine became live.

### Round-trip export

`vcompat::exportPreset(BuiltEngine&, const PresetDocument&, ImportReport&)`
(`src/core/engine/preset_writer.cpp`, GPL-3.0-or-later, adapted from
`LoadSave::stateToJson`, load_save.cpp 94–151) produces the engine's state in upstream's save
format and merges it into the source document as read (`src/core/export_merge.cpp`,
AGPL-3.0-only, safe code without fast-math):

- every engine control; the 64 modulation slots; the 8 LFO shapes; each wavetable from
  `WavetableCreator::stateToJson`; the sample; `synth_version` "1.0.6"; preset name, author,
  comments, style and macro names (upstream keeps these in `SynthBase`; this port keeps them in
  `BuiltEngine` metadata, defaults as `SynthBase`);
- objects merge recursively: an original key the engine does not write is kept verbatim
  (`export.kept_unknown_key`, Info), except the two keys upstream's save writes only
  sometimes at that path (`line_mapping` of a modulation slot, `samples_stereo` of the sample):
  if the engine's state lacks them they are not copied (`export.dropped_omitted_key`), because
  copying them would contradict the engine's state (e.g. stereo data for a sample the engine
  holds as mono). A source `line_mapping` is always written from the engine (deviation 3
  below), so for it the rule is only a fallback. Surplus original array entries are dropped
  (`export.dropped_entries`); an `export.summary` is always added;
- a source `synth_version` other than 1.0.6 is relabelled (`export.version_relabelled`: Warning
  when the source is newer, Info when older). Retail-only keys of newer files are kept verbatim;
  whether a newer reader treats them correctly inside a 1.0.6-labelled file is untested;
- the output is canonical JSON (`json::writeCanonical`, shortest round-trip floats), so
  export(export(x)) == export(x) byte for byte.

Deviations from upstream's `stateToJson`, each needed for T-ROUNDTRIP and documented as F25/F11
in `docs/UB_REPORT.md`:

1. **Exact PCM.** Upstream's `floatToPcmData` truncates toward zero with scale 32767 while the
   decoder multiplies by 1/32767, so a save/load cycle can lose one LSB per value and maps
   -32768 to -32767 (F25). The export uses the exact inverse of the decoder (round to nearest,
   clamp to [-32768, 32767]); every 16-bit value round-trips (tested for all 65,536). Values
   that were not loaded from PCM (the engine's default sample noise when a preset has no
   sample) cannot be represented exactly: `export.pcm_rounded` (Info) is reported, and the
   sample hashes of the re-imported engine differ from the original (checked; nothing else does).
2. **Actual sample data.** Upstream serializes from the buffer start, i.e. four guard values,
   and drops the last four samples (F11). The export writes the sample's own data (buffer
   offset `kBufferSamples`).
3. **Linear modulation mappings.** Upstream writes `line_mapping` only when it is not linear.
   A linear mapping present in the source is written (from the engine) so the document does not
   lose it.
4. FileSource audio keeps upstream's saved length (`max_position + 2 * window + extra`), with
   exact PCM.

The export runs on a `BuiltEngine` that is not live in a host (it reads engine objects without
synchronization); `compat-render --export` builds its own engine. The handoff placed the
exporter under `src/export/`; it lives in `src/core/engine/preset_writer.cpp` (engine code,
built with the engine wrappers' flags) and `src/core/export_merge.cpp` (safe code), because the
first needs engine headers and the second must not see fast-math.

### `compat-render` options added

`--deterministic`, `--seed-base N` (requires `--deterministic`; 0–2147483647),
`--repeat N` (1–16: N renders in one process, each with a fresh `EngineHost`; exit 4 unless all
WAV data chunks are bit-identical; the first is written) and `--export FILE.vital` (build,
export, exit; render options are refused with it). The report gains a `determinism` section
(SHA-256 of each repetition's WAV data chunk and its allocations after warm-up) and an `export`
section. The P4 refusals ("reserved for milestone P6") are gone.

### Tests

| Test | What it checks |
|---|---|
| `preset_roundtrip` (T-ROUNDTRIP) | every valid fixture plus `roundtrip/unknown_keys.vital`: load → export A → reload A → export B; A == B byte for byte (canonical), engine dumps of original and A equal (except `metadata.synth_version` for relabelled versions), 12 unknown keys preserved verbatim; merge rules; PCM inverse; seed API |
| `render_det` (T-DET) | every valid fixture rendered twice in fresh processes and twice in one process with `--deterministic`; SHA-256 of the WAV data chunk computed in Python; negative controls |
| `host_multidet`, `host_multidet_small` (T-MULTI deterministic clause) | four hosts, real-time paced audio threads, random loads, non-deterministic builds on other threads; each host's final engine equals a single-instance render bit for bit; seed base 1 differs; without deterministic seeds the renders differ |
| `host_denorm` (T-DENORM, x86) | 30 s effects tail decaying below −650 dBFS; per-block thread CPU time; MXCSR next to `process()` for two host states; FZ and DAZ inside `process()` |
| `render_cli` | the new options, their failure paths and CLI export round trip |

T-DENORM details. CPU time per `process()` call (`CLOCK_THREAD_CPUTIME_ID`) is measured,
because wall time includes preemption by other processes. The 30 s tail is rendered three
times, each by a fresh host with deterministic seeds; the three outputs must be
bit-identical, so the same signal is measured three times. The per-block time used for the
rule is the minimum over the three renders of the same block: a denormal slowdown depends on
the signal and would show at the same blocks in every render, while machine interference
lands at different times in each render. The required statistics are the median and the
90th percentile of the last 10 s of that series, each ≤ 1.5 × the median of its first 2 s.
Each render's own ratios, the p99, the maximum and the literal every-block count are printed.

Two changes were made after seeing results (old value, new value, reason):
1. p99 → p90. The first runs showed one block in about 35 hit by the kernel's 4 ms timer
   interrupt (CONFIG_HZ=250), charged to the thread; the 99th percentile sat on those blocks
   in both windows (first 2 s: p99 = 1.69 × its own median).
2. single render → per-block minimum of three renders. The UBSan suite on `0458498` failed
   (p90 = 1.804 ×) with per-second medians from 228 to 441 µs inside one render, including at
   3–4 s, where the output is still at −209 dBFS, far above the denormal range; the same build
   had passed on `4f1cc0b`. The failing log is kept
   (`docs/evidence/p6/ctest_build-ubsan-0458498-denorm-failure.log`).

No negative control (denormals not flushed) is possible, because upstream
`SoundEngine::process` itself calls `disableDenormalisedNumberSupport()`
(`sound_engine.cpp:250`).

## 15. P7: JUCE 8.0.6 coexistence (T-JUCE8)

Approved by the owner on 2026-12-21 (P7 only): T-JUCE8 on Linux (build, run and symbol
audit), dependency and symbol isolation, and fit with DUB MACHINE's architecture. The
handoff's requirements are R6 (one executable with JUCE 8.0.6 `juce_core`,
`juce_audio_basics`, `juce_audio_processors` and the PoC libraries; symbol audit; hidden
visibility; `-ffast-math` compile-only; C++17) and the T-JUCE8 row of the test catalog.

### Build

- `-DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON` (default OFF, needs `VCOMPAT_BUILD_TESTS`; the
  audit needs Ninja) includes `cmake/Juce8.cmake`: FetchContent of
  `https://github.com/juce-framework/JUCE.git` at `51a8a6d7aeae7326956d747737ccf1575e61e209`
  with `GIT_SUBMODULES ""`, as DUB MACHINE's `cmake/Juce.cmake` does according to the
  handoff. Configure fails unless the fetched tree's `git HEAD` is that commit (also with
  `-DFETCHCONTENT_SOURCE_DIR_JUCE` pointing at a local checkout). JUCE lands in the build
  directory; nothing from it is committed.
- `tests/juce8/` builds one console application, `juce8_coexistence`
  (`juce_add_console_app`), from `coexistence.cpp`, `coexistence_names.cpp` and
  `shim_vectors.cpp`, linking `juce::juce_core`, `juce_audio_basics`,
  `juce_audio_processors` and `juce_audio_utils` (DUB MACHINE's plug-in target links
  `juce_audio_utils`; `juce_audio_formats`, `juce_events`, `juce_gui_basics`,
  `juce_gui_extra` and `juce_data_structures` come in as their dependencies) plus
  `vcompat_core` and `vcompat_upstream`, with `JUCE_WEB_BROWSER=0` and `JUCE_USE_CURL=0` as in
  DUB MACHINE, `juce::juce_recommended_config_flags`, `-Wall -Wextra -Werror` on our three
  files and `-Wl,--fatal-warnings` on Linux.
- The compatibility libraries are compiled exactly as in every other tree; the option adds
  targets and changes nothing else. `compat-render` in the same tree links no JUCE and is
  the comparison renderer.

### How a JUCE 8 plug-in hosts the engine (the shape DUB MACHINE can follow)

`CompatProcessor` in `coexistence.cpp` is a test-only `juce::AudioProcessor` with a stereo
output bus:

| JUCE call | Thread | What it does with the engine |
|---|---|---|
| constructor / `prepareToPlay(rate, block)` | message thread | `EngineHost::prepare(rate, block)`; preallocates a `std::vector<vcompat::MidiEvent>(4096)` |
| `requestLoad(bytes)` (DUB: preset browser) | message thread | `EngineHost::requestLoad`; the build runs on the host's builder thread |
| `processBlock(AudioBuffer&, MidiBuffer&)` | audio thread | `juce::ScopedNoDenormals`; copies each `MidiBuffer` event of 1–3 bytes into the preallocated array (sample offset unchanged; longer messages counted and skipped; events beyond 4096 counted as dropped and fail the test); `EngineHost::process(left, right, n, events, count)` |
| timer / idle (DUB: message thread) | message thread | `EngineHost::serviceRetired()` destroys retired engines off the audio thread |

Measured in this arrangement (`juce8_selftest`, `juce8_render`): no allocation or free in
`processBlock` after a one-second warm-up (malloc counting; operator new counting under
ASan); the x86 MXCSR is FTZ|DAZ inside `processBlock` (set by `ScopedNoDenormals`), unchanged
by `EngineHost::process`, and restored by `ScopedNoDenormals` afterwards in every block; a
host thread that already has FTZ|DAZ set gives identical output; two processor instances
processed alternately give identical output; MIDI files read with `juce::MidiFile`
(`createMatchingNoteOffs=false`, sample position `llround(seconds × rate)` as
`compat-render`) give the same audio as `compat-render`'s own reader.

`coexistence_names.cpp` includes the public `vcompat` headers before JUCE's and compiles
with `using namespace juce; using namespace vcompat;`, using `MidiEvent`, `LoadStatus`,
`ImportReport`, `toString` etc. unqualified next to `juce::String`, `MidiMessage`,
`AudioBuffer` and `MemoryOutputStream`: no ambiguity.

### Symbol isolation: what the audit establishes

`tools/scripts/audit_juce8.py` (test `juce8_audit`; output in `docs/evidence/p7/`):

1. Compile commands: 26 compatibility objects see no JUCE include directory or `JUCE_`
   definition and use `-fvisibility=hidden -fvisibility-inlines-hidden`; the T-JUCE8 sources
   see neither `compat/shim` nor upstream source directories; every C++ command is C++17.
2. Link line: no `-ffast-math`, no duplicate-definition or warning suppression flag,
   `-Wl,--fatal-warnings` present; no `crtfastmath` constructor (`set_fast_math`) in
   `juce8_coexistence` or `compat-render` (the check was confirmed to find it in a test
   program linked with `-ffast-math`, GCC and Clang).
3. The exact Ninja link is re-run: linker output empty. A **whole-archive probe** links every
   object of both compatibility archives next to the JUCE objects: links, empty output. With
   one extra object redefining a strong `vcompat::` function the probe fails with "multiple
   definition" (negative control). A plain static link alone would not prove the absence of
   duplicates, because the linker only pulls archive members it needs.
4. `nm -C` over both archives: zero `juce::` symbols. The externally visible definitions of
   the archives and of the JUCE objects intersect only in standard-library instantiations
   and runtime artefacts (F31); a planted `vital::` symbol is detected (self-test). The
   archives define no `operator new`/`delete` or `malloc` family (DUB MACHINE's tests replace
   global `operator new`). Every defined global symbol of the archives is hidden except the
   standard-library instantiations, which libstdc++ declares with default visibility;
   `juce8_coexistence` exports no compatibility symbol dynamically.
5. `scan_symbols.sh` passes (now also `ldd`).

**Deviation P7-1 ("export only the vcompat API").** R6 asks for hidden visibility
"exporting only the vcompat API". The compatibility libraries are static archives. With
`-fvisibility=hidden`, every symbol in them, the `vcompat` API included, is hidden: DUB
MACHINE's code links against the API statically, and the final module (the AU bundle, or
here the executable) exports none of the engine's symbols, which is the isolation the
requirement is after (verified on Linux: 0 dynamic exports). No shared-library build of the
engine exists, so no export macro was added; a shared build would need the API marked with
default visibility (`VCOMPAT_API`), and so would a "sealed" single-object library (F32).

**Deviation P7-2 (comparison renderer).** "Bit-identical to compat-render built without JUCE
(same flags)": `juce8_render` uses `compat-render` from the same build tree, which links the
very same compatibility objects and no JUCE (checked by `scan_symbols.sh`), so the flags are
identical by construction. The main GCC tree's `compat-render` (configured without the JUCE
option) was also compared by hand: the fx_chain chord render's audio data has the same
SHA-256 (`d5efe976…`) as the JUCE executable's, and `builder.cpp` has the same compile
flags in both trees (`docs/evidence/p7/manual-checks.log`).

**Deviation P7-3 (`FloatVectorOperations`).** The catalog names
`juce::FloatVectorOperations::disableDenormalisedNumberSupport`; it is used and checked (it
sets and clears FTZ|DAZ). JUCE 8 made `getFpStatusRegister`/`setFpStatusRegister` private,
so the test reads MXCSR directly (`_mm_getcsr`), independently of both JUCE and the shim.
`FloatVectorOperations::add` is also checked.

**Deviation P7-4 (T-SHIM vectors).** The catalog asks for JUCE-produced reference strings
"generated once by the T-JUCE8 executable and committed". Done (`juce806_shim_vectors.tsv`,
3,232 cases: Base64 both ways including malformed input, the `String`/`StringArray`/`File`
members upstream uses, `MemoryOutputStream`). In addition, the same generator compiled
against JUCE 6.0.5 (`reference/juce605-vectors.cpp`, REF-A tree) produced
`juce605_shim_vectors.tsv`, because the shim imitates JUCE 6.0.5, not 8.0.6. Rule: the shim
equals JUCE 6.0.5 on every case and may differ from JUCE 8.0.6 only where the two JUCE
versions differ (6 cases, F30). This found F29. `juce8_selftest` regenerates the 8.0.6 file
on every JUCE build and fails if it differs from the committed one. Inputs are ASCII (plus
three UTF-8 Base64 cases): the shim counts bytes where JUCE counts code points (section 4).

**Deviation P7-5 (T-NET runtime half added).** The catalog's T-NET also runs `compat-render`
under `unshare -rn` on Linux; that part had not existed since P4. Added as `net_unshare`
(`tests/build/check_no_network.sh`): inside the namespace only `lo` exists and a render
succeeds. It reports "not run" (CTest skip, exit 77, never a pass) where unprivileged user
namespaces are not allowed; CI lifts Ubuntu 24.04's AppArmor restriction for it.
`scan_symbols.sh` gained the catalog's `ldd` check (Linux); `otool -L` on macOS is P9.

### Not covered by P7

- macOS, ARM64, Apple clang and libc++, AUv2: not built (no macOS workflow may run without
  the owner's approval; P9). F31's shared-instantiation list must be re-checked there.
- ThreadSanitizer with JUCE linked in: not run (the engine host's TSan coverage is the
  normal `tsan` job; the test processor adds no thread of its own).
- DUB MACHINE's own symbols (F32) and its `operator new` replacement linked together with the
  engine: DUB MACHINE was neither read nor modified.

## 16. P8: reference parity (T-PARITY)

Approved by the owner on 2026-12-22 (P8 only). Results: `docs/PARITY_REPORT.md`
(generated), per-fixture JSON in `tests/data/parity/`, checklist `docs/P8_COMPLETION.md`.

**Two references, both outside the build.** REF-A (`reference/`, upstream 1.0.6 with its
JUCE 6.0.5 and no `juce_dsp`) gained `--deterministic/--seed-base`, `--frames` and
`--dump`; REF-B is sloppy-synth `4ad82b2`'s `sloppy-render`, fetched and built unmodified by
`reference/prepare_refb.sh`. Neither is added to the main CMake project, linked into an
engine target, installed or shipped. They run as separate programs from
`tools/parity/run_parity.py`.

**Matched builds.** REF-A is compared with a compatibility-engine build configured with
`-DVCOMPAT_FFT=kiss_upstream` (the KISS branch REF-A compiles), both built here with the
same GCC; the null test then isolates everything except the code itself. REF-B (whose FFT is
`juce_dsp`) is compared with the default build (`kiss_fixed`, the shipped Linux FFT), the
configuration that matters for the product. The kiss_fixed versus kiss_upstream difference
of our own engine is recorded per fixture, so the FFT backend is isolated as the
specification asks.

**Seed control on both sides (F34).** Upstream draws random phases and random-LFO seeds
from a process-wide counter. Fresh processes of different programs reach the engine
construction with different counter histories (our import pipeline's control catalog
builds one `SoundEngine` first: seed 11; REF-A creates `RandomValues` lazily inside its
construction; REF-B is at seed 2). The deterministic mode (P6) sets the counter just
before construction in both engines, so seed-sensitive presets are compared exactly;
fresh-process rows are still run and reported.

**REF-B output stage (F39).** REF-B writes 24-bit PCM through JUCE 6.0.5's writer, which
clips at ±1.0; upstream's own output clamp is ±2.1. `compare.refb_writer` applies REF-B's
exact output stage to our float render before the REF-B metrics, so the engines are
compared rather than the writers; raw comparisons are kept as information.

**Fixtures.** 149 parity fixtures are generated next to the P3 set by
`tools/fixtures/make_fixtures.py` under `tests/fixtures/parity/` and listed under the new
manifest key `"parity"`; the `"valid"` list (and with it every P3–P7 golden and suite) is
unchanged. Each fixture isolates one engine area; four complex presets combine them; 14
newer-version presets (1.5.0 stack styles with four unison voices, and one 1.6.0 preset)
exercise the 1.x conversion layer against REF-B, because the P3 tier-2/3 fixtures have one
unison voice and therefore sound identical to `init` (F40).

**Gate.** `make_report.py --gate` fails on any failed check that is not explained, and on
any explanation in `tools/parity/explained.json` whose check no longer fails. Explanations
never turn a failure into a pass: the report lists them as failed (explained). Fresh-process
rows of seed-sensitive fixtures are explained by rule (F34) only when the same fixture's
deterministic rows pass.

**No engine change.** P8 changed no file under `src/`, `include/`, `compat/` or
`third_party/`; the patches are unchanged (0001–0007) and `verify_upstream.sh` passes. One
test was corrected (F42: `host_denorm` now finishes its timing arithmetic before reading
the FP register; the check is unchanged).

## 17. P9: native ARM64 (Apple Silicon, Linux ARM64)

Approved by the owner on 2026-12-22 (P9 only), together with manual macOS GitHub Actions
runs for P9 validation (`workflow_dispatch` only). Checklist: `docs/P9_COMPLETION.md`.
Findings F43–F50: `docs/UB_REPORT.md`.

**No engine change; one loader portability fix.** P9 changes no file under `include/`,
`compat/` or `third_party/`, and the patches are unchanged (0001–0007). Under `src/` it
changes only the strict JSON reader's number conversion: Apple's libc++ has no
floating-point `std::from_chars`, so `src/core/decimal_number.cpp` adds a `strtod_l` ("C"
locale) implementation used only where the library lacks it (F51; `test_decimal_number`
proves both agree bit for bit and in status where both exist). On Linux with libstdc++ the
reader still calls `std::from_chars`, so Linux behaviour is unchanged. The upstream NEON code path
(`VITAL_NEON`, selected by `__ARM_NEON`) and the upstream vDSP FFT branch are compiled as
they are. Differences between x86-64 and ARM64 are measured and reported (T-ARCH), never
"fixed" by changing upstream arithmetic (handoff R3: the 34 `toInt`/`truncToInt` call sites
are measured, not changed).

**FP control register in tests (`tests/fp_register.h`).** One header gives the tests
MXCSR on x86-64 and FPCR on AArch64: read and write, the flush bits (MXCSR FTZ|DAZ `0x8040`,
FPCR.FZ bit 24), the sticky status bits that the "other bits unchanged" check ignores (x86
only; FPCR has none), three host modes per architecture (default, and two rounding modes)
and a value barrier (`asm volatile` with an `x` or `w` register operand, the F42 fix). The
lifecycle FP check, T-DENORM, `test_preset_api` and the JUCE 8 coexistence checks use it, so
they now run on AArch64 instead of being skipped. The engine itself already saved, set and
restored FPCR through the shim since P2 (`compat/shim/vcompat_shim.cpp`).

**Exact goldens on platforms that were not reviewed.** The exact state goldens
(`tests/goldens/`) were reviewed for Ubuntu 24.04 x86-64 (GCC, Clang and their recorded
profiles). On any other platform (any non-x86-64 or non-Linux system, macOS always) CMake
names the platform (`Linux-aarch64-kiss_fixed-gcc`, `macos-arm64-vdsp-appleclang`, …) and
passes `--unreviewed-platform NAME` to the T-LOAD, T-UPGRADE and reproducibility tests. They
run every independent check (status codes, issue codes, tier, finite and in-range values,
idempotence), compare with the x86-64 golden of the same compiler family and print the
result, then exit 77, which CTest reports as **skipped**, never passed (AGENTS.md P9 rule).
`--record` is refused on an unreviewed platform, so a new platform's goldens can only be
committed after review. x86-64 Linux behaviour is unchanged.

**T-FFT for vDSP.** `test_fft_vdsp` (Apple only) compiles `test_fft_patch.cpp` against the
upstream Accelerate branch (`VCOMPAT_FFT_KISS_FIXED=0`, `VCOMPAT_FFT_FORCE_KISS=0`, linked
with `-framework Accelerate`): every size against a double-precision DFT (≤ 1e-4) and the
Nyquist contract (vDSP keeps it, as `kiss_fixed` does). The vDSP branch keeps one
process-wide instance per size, which is expected and checked: it has no shared scratch
buffer (the transform is in place on the caller's data), unlike the upstream KISS branch
that patch 0004 made thread-local.

**T-ARCH tools (`tools/arch/`).** `arch_renders.py` renders every valid and parity fixture
(173) in two scenarios (chord 48,51,55,58 and note 60; 48 kHz, block 128, deterministic
seeds, 3 s plus a 2 s tail) and writes a manifest with data hashes. `arch_compare.py` reuses
`tools/parity/compare.py` (residual, spectral convergence, LSD, loudness, envelope, pitch,
inter-channel coherence) and puts each render in a band: identical, ≤ −120, ≤ −90, ≤ −60 dBFS
residual peak, or "investigate". It prints one `TARCH {json}` line per render and a summary,
because GitHub artifact downloads are not reachable from the development container: CI
results must be readable from the job logs. It fails only when renders are missing, failed,
non-finite or of different length; differences are reported, not judged. The unit half,
`test_arch_conversions`, executes the relevant conversion instructions directly and pins
each architecture's documented behaviour (F44, F45, patch 0003).

**T-BENCH (`tests/bench/bench_engine.cpp`).** The eight specification scenarios at 48 and
96 kHz with blocks of 64, 128 and 512: each run uses a fresh `EngineHost` with a service
thread, 1 s warm-up and 5 s measured; per-block wall time as a percentage of the block's
real-time budget (mean, p99, max). The crossfade scenario reloads the heavy preset 30 times
and times the swap block and every block while `crossfading()`. Memory is measured in a fresh
child process per scenario (first engine, marginal second engine, peak growth; `/proc` and
`getrusage` on Linux, `mach_task_basic_info` on macOS). Output: `TBENCH`, `TBENCH_MEMORY`
and `TBENCH_GATES` lines and `bench.json`. It exits non-zero only if a run fails: G8/G9 are
judged on macos-15 from its numbers and reported elsewhere as information.

**Portability changes for macOS (tools and tests only).** `scan_symbols.sh` reads `otool
-L` with an allowlist (libSystem, libc++, libc++abi, Accelerate, the sanitizer runtimes) and
strips Mach-O's leading underscore; `audit_juce8.py` uses Apple's linker idioms
(`-force_load`, "duplicate symbol", `nm -m` visibility, `-fatal_warnings`); the JUCE 8 test
links with `-Wl,-fatal_warnings` on Apple; CMake policy CMP0156 is set on Apple only, so the
linker does not warn about libraries named twice; `apply_patches.sh` falls back to BSD
`patch` options (same meaning) when GNU patch is absent; the verifier's negative test edits
files with `perl -pi` instead of GNU `sed -i`; `net_unshare` (T-NET runtime) runs the render
under `sandbox-exec` with a deny-network profile on macOS, after checking that the sandbox
really refuses a socket; the counting allocator drops the ELF-only `tls_model` hint on
Apple. Every change keeps the Linux behaviour identical.

**Linux ARM64 in the push CI.** `linux.yml` gained two `ubuntu-24.04-arm` jobs (GCC and
Clang, native Neoverse-N2) that run the whole suite and T-ARCH against the x86-64 renders of
the same compiler, uploaded by the `build-test` jobs of the same run. These are Linux jobs,
not macOS, so they run on push like the rest of `linux.yml`.

**Local ARM64 checks (cross toolchains, emulation).** `cmake/toolchains/aarch64-linux-gnu.cmake`
(GCC 13) and `aarch64-linux-gnu-clang.cmake` (Clang 18 with the GNU cross sysroot) build the
whole project for AArch64; `qemu-aarch64` runs it. Emulation is used for code-path checks and
renders only, never for timings. For the ARM64 GCC renders it was validated against native
hardware: all 346 T-ARCH renders are bit-identical between qemu and the Neoverse-N2 CI runner
(F50).

**macOS workflow (`.github/workflows/macos-arm64.yml`).** `on: workflow_dispatch` only.
Jobs: x86-64 Linux reference renders (Clang, kiss_fixed); macos-15 with the specification's
configure line (Ninja, Release, arm64, deployment target 15.0, JUCE 8 coexistence), the
version print, `verify_upstream.sh`, T-JUCE8, the specification's label set and the full
suite, the fx_chain render with `--report`, T-BENCH, `scan_symbols.sh`, a second build with
the KISS FFT so that T-ARCH separates architecture from FFT (x86 KISS vs Mac KISS, Mac KISS
vs Mac vDSP, x86 vs Mac default), and a downloadable package; plus ASan+UBSan and TSan jobs
(LeakSanitizer is unavailable with Apple's toolchain on arm64; leaks are checked on Linux).
The package is built separately with deployment target 13.3 (the first macOS whose libc++ has
floating-point `std::to_chars`, used by the preset writer),
must render fx_chain byte-identically to the tested build, and contains `compat-render`,
`vcompat-preset`, `LICENSE`, `THIRD_PARTY_LICENSES.md`, `SOURCE_PROVENANCE.md`, a README
(`packaging/macos/README.txt`: Gatekeeper steps, examples, limits) and `git archive` of the
same commit as the complete corresponding source (GPL/AGPL distribution).

**Results and outcome.** Manual run 50970839807 (`8e2e1b7`) passed every job; the
requirement-by-requirement record is `docs/P9_COMPLETION.md`, the findings are F43–F53 in
`docs/UB_REPORT.md`. No engine code changed in P9; the one loader change is the portable
decimal reader (F51). Two gates are not met on the specified runner and were not relaxed:
G8 (heavy p99 61.2 %, crossfade p99 100.6 %) and the provisional G9 (143.3 MiB per engine on
macOS, up to 154.6 MiB on Linux), both properties of upstream's DSP and its per-voice
preallocation. On macOS the vDSP and KISS FFTs agree within −92 dBFS in every T-ARCH render;
the x86-64-to-ARM64 differences come from the architecture (F43–F46).

**Repository structure.** A manual workflow can only be dispatched when its file exists on
the default branch. With the owner's approval (2026-12-22) `main` received exactly one
commit, `99056af`, adding `.github/workflows/macos-arm64.yml`; runs are dispatched with
`ref` set to the P9 branch, so the branch's copy is what runs. Because the branch edited the
file afterwards, GitHub then saw an add/add conflict and stopped creating pull-request runs;
`60c36cd` merges `main` into the branch with strategy "ours" (tree unchanged), which ends the
conflict. `main` was not changed again and the pull request is not merged.

## 18. Candidate after P10: patches 0008 and 0009 (2026-12-25)

Prepared at the owner's request on the branch `candidate/engine-performance-rt-safety`. The
revision that DUB MACHINE uses stays `7729997` until the owner approves another one. Results:
`docs/CANDIDATE_0008_0009.md`.

### Patch 0008: copy unchanged waves

An oscillator does not read the wavetable while it plays. For each voice it calculates a
band-limited wave from the wavetable's spectrum (the spectral morph and one inverse Fourier
transform) and crossfades from the previous wave to the new one. Upstream does this about every
7 ms for every sounding wave, whether or not anything has changed.

The patch keeps, for every wave buffer, a record of what the wave in it was calculated from:

| Part of the record | Why |
|---|---|
| owner | a cloned oscillator copies the pointers of the original; its record must not match |
| buffer address | the voice may be playing another voice's buffer, or silence |
| table address, version, `edits` | `version` changes only when the number of frames changes; `edits` is new and counts changes in place |
| morph type, frame, highest harmonic, morph amount | the arguments of the morph function. The amount is compared by its bits |
| four leftover values | most morph functions leave them in the target buffer, and the inverse transform reads the first (the Nyquist bin), or all four with `kiss_upstream` |
| rounding mode of the processor | the engine keeps the one the host has set (section 12); found by `host_lifecycle` in the verify build |

If the record of the wave that is playing equals the source of the wave that is due, the wave is
copied into the other buffer, exactly where the calculation would have put it. The rest of the
oscillator is unchanged: both buffers, their pointers, the crossfade and the leftover values are as
upstream. A record is written together with its buffer, so it always describes what is there.

`-DVCOMPAT_VERIFY_WAVE_REUSE=ON` builds an engine that also calculates every copied wave and
aborts if one sample differs. It is for tests and fuzzing, never for a release.

What it does not help: a wave whose morph amount or highest harmonic changes all the time (an
LFO on the morph, strong vibrato) is calculated each time, as before. The first wave of a note
is always calculated. The gain is large where the transform is slow (KISS FFT, Linux) and
smaller where it is fast (vDSP, Apple).

### Patch 0009: prepare the voices

All 17 groups of voices share one processing order and have their own copies of the processors. A
group compares a change counter at the start of each block and catches up if it is behind. A
modulation route changes the order, so after a build every group is behind until it plays for the
first time, on the audio thread. Catching up allocates only when a processor is missing, and that
is the case for `Feedback` nodes, which upstream inserts where the routes form a cycle. An LFO on
the voice's transposition or tuning is one, because LFOs can follow the pitch of the voice.

`prepareLocalProcessors()` runs the same catching up for the router, the routers inside it and
every group of voices. `buildEngine` calls it at the end. The copies are made from the same
originals, in the same state: feedback nodes of the original voice are never processed between the
build and the first note, so an early copy equals a late one. `tests/host` mode `cycles` counts
allocations from the first block until all voices have played: 85 for each cycle before, 0 now.

### Patch 0010: compact delay memory (Codex; 0008 on `candidate/g9-compact-rings`)

`MemoryTemplate` keeps the same power-of-two period N, logical mask, interpolation
limits, cursor and channels. For each channel, a masked read begins at 0 through
N−1. Both the stereo and four-channel paths load four contiguous floats with an
unaligned load, so N+2 is the final reachable index. Scalar reads are masked
individually. Storage now contains N+3 zero-initialized floats. Each push writes
the primary location and mirrors offsets 0, 1 and 2. Revisit the bound before
changing the interpolation width or adding any reader.

The old masked clear zeroed the three extension samples unconditionally for
selected channels even when the prefix was outside the cleared interval. This
behavior is preserved. Copies still start with zeroed history at the source
cursor. No voice count, sample-rate policy, processing order, feedback arithmetic,
serialization, or publication and retirement logic changes. The storage test
compares a full mirror with the compact implementation through the actual
interpolator. Its rate sweep exercises synthetic fractional delays, separately
from the full engine render comparisons.

## 19. Final candidate: one engine after the other (2026-12-26)

Up to `7729997` a new engine started at once and was crossfaded with the old one for 10 ms, so
both rendered in the same blocks. That is the most expensive moment of all (G8, second limit).
Since the final candidate `EngineHost` renders **exactly one engine in each chunk**:

1. **Fade-out.** The old engine goes on alone and fades out with a raised cosine: 2.5 ms rounded
   up to whole chunks, 128 frames (2.7 ms) at 44.1 and 48 kHz. A chunk is the smallest step in
   which the new engine can start. With a steady block size that does not fit, the fade ends
   with the last chunk before 5 ms and is stretched to end exactly there.
2. **Start.** The new engine gets the controllers and the notes held **at that moment**
   (`MidiAdapter::replay`, as before) and fades in for the rest of the 10 ms, equal power curve.

The fade-out clicks less than the old 10 ms one although it is shorter: the cosine is flat at both ends, the
old curve ended with a corner. Peak above 2 kHz for a low chord: -66 dB instead of -50 dB.

**Events during the fade-out** go to the old engine, except new notes:

| Event | Old engine | New engine |
|---|---|---|
| note struck | not told: it would only be heard as a click of the old sound | struck at its start, after the notes held before, in the order played. Late by at most the fade-out |
| key released that was held before | released | not struck |
| note struck and released, or released in the new engine's first chunk, by its key or by a pedal | not told | struck at its start and released one chunk later. Not lost: a voice takes one event in each chunk, so an immediate release would cancel it |
| note struck in the last 10 ms before the change, released as above | released | the same: struck again and released one chunk later. The old engine has hardly played it |
| pedal, wheel, bend, pressure, slide | as usual | gets the state at its start |
| all notes off, all sound off | as usual | nothing is struck |

Limits: an aftertouch message for one key in those milliseconds is not repeated for the new
engine (nor was it before, for held keys). If a note is struck and released and *then* the pedal goes down, all within
the fade-out and the new engine's first chunk, the pedal keeps the note until it is lifted. A host that changes its block size all the time can
exceed 5 ms by one chunk. Below 25.6 kHz one chunk is longer than 5 ms.

`tests/host` mode `changeover` compares the result with an engine that was started at that very moment with the
expected events: identical from the end of the fade on, bit for bit, for 19 situations, 27 combinations of rate and
block size and 10 pairs of sounds. `changenotes` measures the delay, plays 126 short notes around changes and 90 struck just before one, and plays at
random over 132 changes;
`host_midi_mock` does the latter 19,000 times with a model of the keys and pedals.
One existing test needed another expectation, not another tolerance: `host_multidet` compares with an engine that starts at the
frame of the change. A replacing engine now starts one chunk later, and `fx_chain.vital` has effects that run freely, so the
reference starts at that frame too. It is still compared bit for bit.
