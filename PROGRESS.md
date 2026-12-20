# Progress log (newest first)

## 2026-12-20 — P4 recovery audit with the original specification

The owner accepted P3 and authorized P4 only, supplying the original research
specification privately (not committed). Audit: `docs/P4_AUDIT.md`.

Environment: Ubuntu 24.04.5, GCC 13.3.0, Clang 18.1.3, CMake 3.28.3, Ninja 1.11.1.
HEAD = remote = `cc33d2c`; clean worktree; `verify_upstream.sh` passes.

Fresh baseline:

```text
clang: 100% tests passed, 0 tests failed out of 22
gcc:   95% tests passed, 1 tests failed out of 22
       The following tests FAILED: 5 - preset_load (Failed)
       AssertionError: (['wavetable_modifiers.vital'], 'engine states differ from golden ...')
```

The GCC state hash `7b828b37af0e68df…` equals the existing observed-Intel override
exactly; this CPU's model name ("Intel(R) Xeon(R) Processor @ 2.10GHz") was not in
the exact list. Added it (no golden changed). Afterwards:

```text
gcc:   100% tests passed, 0 tests failed out of 22
clang: 100% tests passed, 0 tests failed out of 22
```

Logs: `docs/evidence/p4/baseline-ctest-*-ubuntu24*.log`,
`docs/evidence/p4/golden-cpu-profile.json`. Next: EngineHost, MidiAdapter,
compat-render, then the P4 tests.

## 2026-12-19 — P3 accepted; P4 authorized; recovery checkpoint

The owner accepted P3 and explicitly authorized P4 only. Recovered the existing
checkout without resets, cleans or replacement builds. Initial worktree was
clean; local HEAD and the HTTPS remote branch both reported
`bb8855ae92861f63ab2b7278a9e38242db91b1d0` on
`claude/festive-feynman-hlu4ua`. Existing tools remain available: Debian 13 x86-64,
GCC 14.2, Clang 19.1.7, CMake 4.5.1, Ninja 1.13.2, Python 3.12.14, Git 2.56.1,
GNU patch 2.8 and strace 6.13; activate `/workspace/.vcompat-tools/activate.sh`.

Read the required repository handoff/design/provenance/licence documents and
inspected the public P3 API, loader/builder/ownership model, engine processing and
test registration. No P3 source, fixtures, goldens or acceptance tests changed.

Commands and actual results:

| Command | Result | Evidence |
|---|---|---|
| `tools/scripts/verify_upstream.sh` | `RESULT: PASS`; 199 manifest files; six patches reproduce seven modified files | `docs/evidence/p4/baseline-upstream.log` |
| `cmake --build build-gcc` / `cmake --build build-clang` | Both successful; `ninja: no work to do.` after CMake regeneration | `baseline-build-{gcc,clang}.log` |
| `ctest --test-dir build-gcc -V` | `100% tests passed out of 22`; 114.94 seconds | `baseline-ctest-gcc.log` |
| `ctest --test-dir build-clang -V` | `100% tests passed out of 22`; 122.95 seconds | `baseline-ctest-clang.log` |

This verifies the preserved P3 baseline, not P4 acceptance or audio-thread safety.
The two compiler suites ran concurrently. Sanitizers and P4 allocation/retirement
measurements have not run in this checkpoint.

The received P4 attachment contains the authorization/task list only. Its promised
full original research specification is absent from the attachments/workspace;
the owner has been asked for it. Exact sections 4.9–4.11 and original acceptance
criteria must be read before their contracts/mappings can be implemented.
`docs/P4_AUDIT.md` records what can be established independently. The preliminary
`docs/P4_COMPLETION.md` lists the received requirements without pretending to have
reconciled the missing original document.

Notable audit findings: the current request includes publication/retirement and
targeted real-time checks within P4, superseding older P5 shorthand. Upstream
`SoundEngine::allNotesOff(sample, channel)` incorrectly forwards only `channel` to
the one-argument overload. Router updates can clone/delete processors; voice
growth allocates; sample/wavetable mutation has loader-side spin waits. These are
source findings requiring P4 instrumentation/regressions, not passing safety
results. No reference audio comparison is available or claimed.

AGENTS, README, handoff, design and UB status now record P4-only approval. The full
private research document has not been published. P4 implementation is blocked
on that missing input; P5+, DUB MACHINE, GUI, macOS and merge remain untouched.

## 2026-12-19 — Both identified Intel math runtimes independently verified

The exact 6975P-C profile passed in the GCC push job of run 50541986768. The PR
job encountered Intel Xeon 6973P-C instead. Its same-runtime c0d686c comparison
also showed identical complete state and 530,432 raw samples, zero changed
samples and zero maximum/RMS delta, with exactly the same reviewed variant hash.
Evidence: `docs/evidence/p3/ci-runtime-comparison-6973.json` (run 50541992183 /
job 155951724405). Auto-selection now explicitly recognizes only these two
identified models on Ubuntu/GCC 13; all numeric goldens and exact comparisons are
unchanged. Other unverified runtime differences still fail. No engine arithmetic
was changed. Existing work and previous artifacts remain preserved.



## 2026-12-19 — Exact GCC CPU/runtime profile verified against c0d686c

The same unchanged follow-up code passed 22/22 in one GCC CI job and failed only
one modifier frame hash in another. The failure-only diagnostic built c0d686c
and the current engine on the same Intel Xeon 6975P-C / glibc 2.39 / GCC 13
runner. They are byte-identical in state and raw wavetable data: **530,432 samples,
0 changed samples, maximum/RMS delta 0**. Both differ from the prior Ubuntu GCC
profile in the single modifier-chain frame; the warning did not change rendering.
Current output also matched its immediate repetition. Independent raw-frame hash
checks passed. Evidence: `docs/evidence/p3/ci-runtime-comparison.json`,
run 50541505502 / job 155950175012.

Added one reviewed exact golden for this identified GCC 13 / Ubuntu / Intel CPU
combination, selected by OS, compiler version and CPU model. Existing goldens are
unchanged. The complete canonical state SHA-256 was independently reconstructed
and matched `7b828b37af0e68dfcede72e10a42ba8a5fa1f691385d348d07579c7adcea1035`.
All fields other than the one frame hash are unchanged. Tests retain exact byte
comparisons, no tolerance or automatic rewriting. Unknown runtime differences
still fail. This is P3 golden validation, not measured sound parity or P4 work.



## 2026-12-19 — Follow-up GCC golden diagnosis (acceptance remains enforced)

Commit `be1d91e0fad1465d638247aa3fcf4f98ee7884ac`: Clang push/PR jobs passed
22/22, including the new long-mono warning regression. GCC push/PR passed 21/22;
only `wavetable_modifiers` T-LOAD failed. Both GCC jobs produced the same new
complete state SHA-256 `7b828b37af0e68dfcede72e10a42ba8a5fa1f691385d348d07579c7adcea1035`.
Only the first wavetable's single modifier-chain frame hash differs from the
reviewed Ubuntu GCC golden; all other frame hashes and state fields match.
The linked raw-frame hashes were independently verified. This is not waived.

Added a failure-only GCC diagnostic that builds the approved `c0d686c` reference
and compares both executables on the same CI machine, including raw finite/hash
checks, immediate repetition, numerical deltas and CPU/libc details. The normal
22-test suite and exact goldens are unchanged. P4 remains unstarted.



## 2026-12-19 — Resumed final P3 review after usage interruption

Preserved the checkout and all delivery files. Initial tree was clean at
`c0d686c922469fb476a94685f1e73c8e5e5d633e`, identical to the remote branch.
Reconfirmed successful push/PR Linux runs **50534647264** and **50534652255**:
all four GCC/Clang jobs printed `100% tests passed, 0 tests failed out of 22`.
Receipt: `docs/evidence/p3/ci-c0d686c.json`.

Compared every original P3 requirement with implementation and acceptance evidence;
see `docs/P3_COMPLETION.md`. One narrow reporting gap remained: upstream truncates
long mono samples at 1,764,000 frames without a warning. P3 now reports
`sample.mono_truncated`, retaining the original document. The focused linked test
uses generated 1,764,001-frame silence and verifies inspection warnings, actual
built length, and unchanged input. It passes with GCC, Clang, and ASan/UBSan:
`resume-boundaries-{gcc,clang,sanitize}.log` (22 boundary cases, 0 failures).
Existing fixtures and exact goldens are unchanged; no full clean builds or old
suites were restarted locally. CI will run the full matrix on this small follow-up.

Corrected stale P3 status / compile-flag wording in repository AGENTS.md. No
standing restriction changed. P4, DUB MACHINE, merge, and macOS remain untouched.



## 2026-12-19 — P3 implementation and acceptance complete

Scope stopped at P3. No P4 engine host, GUI, DUB MACHINE integration or merge.

| Final local verification | Result | Evidence |
|---|---|---|
| Clean GCC 14.2 Release build | 22/22 tests; 0 warnings / 0 errors | `docs/evidence/p3/build-final-gcc.log`, `ctest-final-gcc.log` |
| Clean Clang 19.1.7 Release build | 22/22 tests; 27 existing upstream warnings / 0 errors; own code clean under -Werror | `build-final-clang.log`, `ctest-final-clang.log` |
| ASan+UBSan, whole engine instrumented, no exclusions | 8/8 selected tests; all 24 valid fixtures render; all 82 malformed fixtures rejected; no final sanitizer errors | `ctest-sanitize-final.log` |
| Primitives | 5,221 checks, 0 failures (strict JSON/Base64, JUCE-derived decoder comparison, NIST SHA-256 vectors) | final CTest logs |
| Fast-math caller boundary | 64 checks, 0 failures | final CTest logs |
| T-LOAD | 24 exact state goldens per compiler, independent 772 controls / actual sample hashes / default wave hash; finite audio | final CTest logs |
| T-VALIDATE / linked FP rejection | 82 exact-code/path cases; 11 linked overflow/nonfinite/post-upgrade cases | final CTest logs |
| T-UPGRADE / T-TIER | exact upgraded golden plus independent transformation checks and finite render; all four tiers | final CTest logs |
| Boundary decisions | 20 linked cases including missing samples, skipped features, correction warnings and file cap | final CTest logs |
| Fixture reproducibility | Every generated byte and SHA256SUMS match | final CTest logs |
| Upstream and verifier-negative | PASS, all six tamper cases detected; 199 pristine files unchanged; 6 patches reproduce 7 changed files | `verify-final.log`, `verifier-negative-final.log` |
| Header/FP isolation and symbols | PASS; private shim; 9 safe objects, 0 fast-math links, 0 networking/real-JUCE symbols | final CTest logs |

Ubuntu 24.04 (GCC 13 / Clang 18, glibc 2.39) exposed exact state differences from
the Debian local toolchain. Failing runs were preserved, not waived. At commit
`652f7d4d50d8f32dc41423df47196c03d6182341`, both CI jobs passed 21/22 tests; only
T-LOAD exact hashes failed. Independently checked diagnostics proved only
`frame_sha256` changed for file-source and modifier/Shepard fixtures; all other
state fields matched. Python independently re-packed every raw wave frame and
verified its SHA-256. Reviewed Ubuntu overrides also reproduce each complete
canonical state SHA-256: `docs/evidence/p3/ubuntu-golden-review.json`.
CI run: <https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50534129972>.
The test now auto-selects exact Debian/Ubuntu profiles, with no tolerance or automatic
golden regeneration. Unexpected changes still fail and emit review diagnostics.
The profile/documentation commit runs the same Linux matrix; its current checks
are linked from draft PR #1. No macOS workflow exists or was invoked.

Between local compilers, 22/25 golden files are identical. The three wavetable
cases have measured maximum absolute differences 1.19209e-7, 8.34465e-7 and
3.37632e-5; all raw hashes independently checked. This is not reference sound
validation. Full numbers: `compiler-comparison.json`.

Audit items 3, 4, 5 and 8 are implemented and tested: twice-run validation, strict
embedded-data/resource checks, fast-math isolation with linked proof, and the
complete loading/reporting path. Audit item 6 remains respected (pristine and both
FFTs preserved), item 7 concerns remain documented for later milestones.

Remaining limitations: provisional retail 1.5/1.6 rules; unsupported early wavetable
formats and 2.x; formant/cubic stubs; host allocation and concurrency/TSan work;
seed determinism; upstream sample serializer guard offset; unmeasured vDSP/KISS
and platform behavior; no reference audio comparison. Actual third-party preset
collections were not imported/tested. The CLI can load structurally compatible
third-party files, build and smoke-render them, without certifying their sound.



## 2026-12-19 — P3 boundary audit checkpoint

First implementation commit: `59b69a073e6677b4618fda8862765c5ea467a586`, pushed
successfully to the existing branch. Its Linux CI exposed GCC 13
`-Wmaybe-uninitialized` diagnostics for Unicode temporaries (initialized now), and
an exact Ubuntu wavetable hash mismatch (under investigation, not waived):
<https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50532742531>
and <https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50532748120>.

The first ASan/UBSan run failed 3/5 selected tests. Full evidence retained in
`docs/evidence/p3/ctest-sanitize.log`. The causes and corrections:

- Fast-math upgrade inline finite scan was optimized inconsistently under the
  sanitized build. The second validation pass still rejected the NaN, but with a
  different error code. All upgrade scans and rendered-buffer checks now execute
  out of line in safe code; raw-buffer checks use integer loads, and safe objects
  explicitly disable LTO. The tests keep expecting the original exact code.
- UBSan found arithmetic on an optional null modulation-buffer pointer on a note
  event inside a block. New patch 0006 conditionally offsets only non-null buffers
  in both oscillator paths. Pristine source unchanged; verifier passes. No audio
  arithmetic changed.
- ASan/UBSan rerun: **6/6 passed**, including the fast-math boundary unit test
  (64 checks), primitives (5,221 checks) and public API finite rendering. Evidence:
  `docs/evidence/p3/ctest-sanitize-2.log`.

Expanded to 24 valid fixtures (all ten wavetable component types) and 82 malformed
fixtures. Added 20 linked boundary decisions, interpolated fade singularity checks,
strict future wavetable refusal, unsupported cubic modifier warnings, and corrected
classification of fractional unknown indexed choices and unknown modulation endpoints.
`dump-waves` exports diagnostic wavetable values so CI hash differences can be
measured without weakening exact golden tests. The expanded ASan/UBSan run passed **8/8** selected tests, including all 24
valid-fixture renders and all 82 malformed rejections. See
`docs/evidence/p3/ctest-sanitize-final.log`. Clean final builds are running.
Ubuntu exact golden investigation and final documentation remain pending.

## 2026-12-19 — Codex P3 implementation checkpoint (acceptance expansion in progress)

Verified takeover at `a0f5bf5614de6df5d6e703fcefbd4b0bfc7b2a93`, on
`claude/festive-feynman-hlu4ua`, with a clean tree and matching origin. The published
Cloud configuration matched its source version, but its workspace-local tools had
not survived. Restored CMake 4.5.1 / Ninja 1.13.2 from PyPI and Debian Clang 19.1.7
in `/workspace/.vcompat-tools/`; source its `activate.sh` in this environment.
GCC 14.2, Python 3.12.14, Git 2.56.1, GNU patch 2.8, strace 6.13 available.
Both compilers compiled and ran an ASan+UBSan probe. No system configuration changed.

Before editing, upstream verification and all six verifier tamper cases passed;
clean baseline builds passed 10/10 tests per compiler. Logs:
`docs/evidence/p3/{configure,build,ctest}-{gcc,clang}.log`.

Implemented the safe parser pipeline, twice-run validation, normalization, engine
catalog/bridge/upgrader/builder, opaque public ownership, canonical dumps, default
export, finite rendering check and CLI. Strict parser range-check UB at 2^63 fixed;
object duplicate detection avoids quadratic scanning. Added matching line point
counts, file fade singularity rejection, validation of both legacy wavetable aliases.
Sample dumps hash actual samples rather than the upstream serializer’s guard region.

Current real results (before the full final clean/sanitizer runs):

- `preset_api` and `preset_primitives`: 2/2 passed.
- T-LOAD: 23 fixtures, exact state goldens, independent control/sample-hash checks, finite renders.
- T-VALIDATE: 72 linked rejections with exact error codes, paths and post-upgrade stages.
- T-UPGRADE: exact golden, independently calculated changes, finite nonzero render.
- T-TIER: tiers 1/2/3 accepted, tier 4 refused; provisional conversion warnings checked.
- Linked floating-point rejection test: 11 malformed/overflow/post-upgrade cases.
- Fixture generator reproduced every byte and SHA256SUMS.
- GCC/Clang golden comparison: 22/24 files identical; custom and file-source
  wavetable hashes differ. Compiler-specific goldens preserve the exact differences.

Remaining at that checkpoint: expand boundary coverage, finish sanitizer and clean builds,
finish documentation, push and verify final Linux CI. P4 remains unstarted.



## 2026-12-19 — P3 started (approved), unfinished; handoff written; development stopped

The owner conditionally accepted P0-P2 after an independent audit of `af325d2`,
authorised P3, then asked for a development handoff and a stop. **P3 is not complete.**
Full state and next steps: `HANDOFF.md`.

Done in this phase:

- Audit item 1: JUCE 6.0.5 (ISC) attribution for the adapted shim code; provenance and
  licence documents corrected (commit `6cc1842`).
- Audit item 2: CI result for `af325d2` recorded (below, in the P2 section).
- P3 code written but **not wired into CMake, not linked, not run, not tested**:
  `include/vcompat/{import_report,preset}.h`, `src/core/{float_bits.h, json_value,
  codec, import_report, version, validator, classify, catalog.h, document.h}`.
  Not written: normalizer, reader pipeline, `src/core/engine/*` (catalog, upgrade
  wrapper, builder, dump), CLI, fixtures, P3 tests, P3 docs.

Checks actually run (GCC 13.3.0, Clang 18.1.3, Ubuntu 24.04 x86-64):

```bash
for f in src/core/*.cpp; do g++ -std=c++17 -fsyntax-only -Wall -Wextra -Werror -Iinclude -Isrc/core "$f"; done   # and clang++
tools/scripts/verify_upstream.sh
python3 tools/scripts/check_allowlist.py
cmake --build build && ctest --test-dir build
cmake --build build-clang && ctest --test-dir build-clang
```

| Check | Result | Evidence |
|---|---|---|
| Syntax check of the 6 P3 `.cpp` files, `-Wall -Wextra -Werror` | GCC 6/6 and Clang 6/6 exit 0 (syntax only: nothing linked or executed) | `docs/evidence/p3-wip/syntax-check.log` |
| `verify_upstream.sh` | `RESULT: PASS` (7 files differ from pristine, all via patches) | console |
| `check_allowlist.py` | `RESULT: PASS` | console |
| Existing tests (unchanged CMake) | GCC 10/10 passed, Clang 10/10 passed | `docs/evidence/p3-wip/regression-ctest.log` |
| P3 tests (T-LOAD, T-VALIDATE, T-UPGRADE, T-TIER, linked fast-math test) | **Do not exist yet** | — |

Open items carried forward: `HANDOFF.md` section 9.

## 2026-12-19 — P0, P1, P2 complete; stopped before P3 (awaiting approval)

Branch `claude/festive-feynman-hlu4ua` (draft pull request into `main`).
Environment: Ubuntu 24.04 x86-64 container; GCC 13.3.0, Clang 18.1.3, CMake 3.28.3,
Ninja 1.11.1, Python 3, GNU patch, strace. **Not run on macOS, ARM64 or Windows.**
Raw logs: `docs/evidence/` (the files are named in each section below).

### Exact commands

```bash
tools/scripts/verify_upstream.sh
tests/build/verifier_negative_test.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build -V
CC=clang CXX=clang++ cmake -S . -B build-clang -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-clang
ctest --test-dir build-clang -V
# informational warning census of the upstream code (not gated), per compiler:
cmake -S . -B build-wall -G Ninja -DCMAKE_BUILD_TYPE=Release -DVCOMPAT_BUILD_TESTS=OFF -DCMAKE_CXX_FLAGS="-Wall -Wextra"
cmake --build build-wall --target vcompat_upstream
```

### Results

| Check | GCC 13.3 | Clang 18.1 | Evidence |
|---|---|---|---|
| Configure | OK (FFT backend `kiss_fixed`) | OK | `p2-configure-*.log` |
| Build: errors | 0 | 0 | `p2-build-*.log` |
| Build: warnings (default flags) | **0** | **27** (all in upstream code; listed below) | `p2-build-*.log` |
| Upstream code with `-Wall -Wextra` (informational) | 440 warnings, 0 in `compat/shim` | 490 warnings, 0 in `compat/shim` | `p2-upstream-Wall-Wextra-*.log` |
| Our code (shim, tests) with `-Wall -Wextra -Werror` | 0 | 0 | build logs |
| `ctest` | **10/10 passed** | **10/10 passed** | `p2-ctest-*-verbose.log` |
| `verify_upstream.sh` | PASS | — | `p2-verify-upstream.log` |
| `verifier_negative_test.sh` (6 tamper cases) | PASS: all 6 detected | — | `p2-verifier-negative.log` |

Clang default-flag warnings (27, upstream code, not patched):
15 × `-Wimplicit-const-int-float-conversion` (`INT_MAX`/`UINT_MAX` as `float`),
8 × `-Wnan-infinity-disabled` (`poly_utils.h:403`, `json.h:3496/5255/8713`; see
`docs/UB_REPORT.md` F4), 4 × `-Wvla-cxx-extension` (`kissfft.h:329`).

GCC `-Wall -Wextra` breakdown: 228 missing-field-initializers, 98 unused-parameter,
81 sign-compare, 14 unused-function, 10 ignored-qualifiers, 6 class-memaccess,
2 overloaded-virtual, 1 char-subscripts. Clang: 228 missing-field-initializers, 101 unused-parameter,
83 sign-compare, 15 implicit-const-int-float-conversion, 14 unused-function,
13 unused-private-field, 10 ignored-qualifiers, 8 nan-infinity-disabled, 6 missing-braces,
4 vla-cxx-extension, 4 overloaded-virtual, 2 tautological-overlap-compare, 2 char-subscripts.

### The 10 tests and what they printed (GCC run; Clang identical except where noted)

| Test | Label | Output (abridged, verbatim) |
|---|---|---|
| `shim_unit` | unit | `T-SHIM: 103 checks, 0 failures` |
| `shim_no_file_access` | unit | `file-related system calls made by the probe process: 9` / `RESULT: PASS (probe path never touched)` |
| `fft_patch_kiss_fixed` | unit | forward vs. double DFT, 1000 frames: max error `1.5e-08` (bins), `4.66e-09` (Nyquist), upper half untouched in 1000/1000; inverse max error ≤ `1.09e-08` in all four buffer states; round trip `5.51e-07`; `2026 checks, 0 failures` |
| `fft_patch_kiss_upstream` | unit | documents upstream behaviour: Nyquist zeroed in 1000/1000 frames (error `0.0445`); pure-Nyquist input gives bin `0` (expected `2048`); inverse error `5` with dirty unused slots, `0.000164` with Nyquist set; round trip `0.00724`; `2025 checks, 0 failures` |
| `engine_link_smoke` | build | `engine controls: 772, parameter table entries: 794` / `rendered 128 silent samples, peak 0` / `FP control register before 0x1fa0, after process 0x9fe0` (Clang: `0x9fe1`) |
| `no_shim_leak` | build | compiles and runs (it is a compile-time check) |
| `verify_upstream` | build | `199 manifest rows checked (188 closure files, 32526 closure lines)`; `working tree reproduced exactly; 7 file(s) differ from pristine (all via patches)`; `RESULT: PASS` (twice) |
| `verify_upstream_negative` | build | 6 × `ok: '<case>' detected`, `RESULT: PASS` |
| `symbol_scan` | build | `symbols: 5379`; `juce:: 0`; `mangled juce 0`; `vcompat_shim:: 80`; `networking 0`; `vital.audio 0`; `RESULT: PASS` |
| `build_isolation` | build | `[1] 21 directories scanned (including 7 built-in), no JUCE`; `[2] 633 distinct headers; JuceHeader.h resolved to: compat/shim/JuceHeader.h`; `[3] -ffast-math: 2 compile commands, 0 link commands`; `[4] shim include path used by 6 sources`; `RESULT: PASS` |

Library: `build/libvcompat_upstream.a`, 3,076,940 bytes (GCC, Release).

### Problems found and fixed during P2 (not hidden)

1. **Upstream does not compile file by file** (headers not self-contained). Fixed by
   compiling upstream's own unity units; patch 0005. Deviation D3.
2. **`load_save.cpp` needed `WavetableCreator`** after `synth_base.h` was removed: direct
   include added in patch 0001.
3. **A warning-suppression mistake of my own:** the first draft marked the upstream include
   directories `SYSTEM`, which silently hid every upstream warning (`-Wall -Wextra`
   reported 0). Fixed before commit; the counts above are from the corrected build. See
   `docs/DESIGN.md` section 3.
4. With `SYSTEM` removed, the test targets (built with `-Werror`) failed on 61 warnings
   from upstream headers (none from our code). Fixed by giving test targets alone an
   `-isystem` view of upstream directories. The earlier `-Wno-unused-parameter` workaround
   on the FFT tests was removed.

### Unresolved issues and open questions

- **Q1** `wave_frame.cpp` `toTimeDomain` leaves `time_domain[N+2..2N)` stale, and
  upstream's KISS inverse reads that range. On Linux/Windows Vital this may change
  output; `kiss_fixed` does not read it. Needs measurement in P3/P9 before deciding
  which behaviour to match (`docs/DESIGN.md` section 8).
- **Q2** Under `-ffast-math`, JSON overflow and non-finite checks compile away
  (`docs/UB_REPORT.md` F4). Must be handled by the P3 loader; decision needs P3 approval.
- **Q3** `SoundEngine::process` leaves FTZ/DAZ set; the integration must save and restore
  the FP mode (R7).
- **Blocker for full pin verification:** the DUB MACHINE repository (pin `1670f0a`) is
  not accessible from this session, so that pin was not checked.
- CI on GitHub (`linux` workflow, commit `7d67725`): **all 4 jobs passed**. Push run
  <https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50523460120>,
  pull-request run <https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50523489047>.
  The CI logs show the same numbers as the local runs: `100% tests passed, 0 tests failed
  out of 10` for GCC and for Clang; build warnings 0 (GCC 13.3.0) and 27 (Clang 18.1.3);
  upstream `-Wall -Wextra` census 440 and 490. No macOS workflow exists, and none was triggered.
- CI for the **latest P0-P2 commit `af325d294d6c026e445487774065b64fdc411cf2`**: all 4 jobs
  passed. Push run <https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50523785213>
  (jobs 155894745872 clang, 155894746059 gcc), pull-request run
  <https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50523790915>
  (jobs 155894764241 gcc, 155894764483 clang). Each job log: `100% tests passed, 0 tests failed
  out of 10`; build warnings 0 (gcc) / 27 (clang); `-Wall -Wextra` census 440 (gcc) / 490 (clang).
  This is the commit the independent audit reviewed.
- GitHub reports this repository as **public**; the owner had described it as private.
  Nothing in it is secret (all code is GPL/AGPL), but the owner should confirm this is intended.

### Not verified yet (by design: later milestones)

macOS/vDSP and Apple Silicon (P9); ARM64 Linux; Windows; linking next to real JUCE 8.0.6
(T-JUCE8, P7); sanitizers (P5); seed determinism (P6); preset upgrade and loading
(T-UPGRADE, P3); **any audio rendering or comparison with Vital**: none has happened yet.
The smoke test renders silence only.

### P1 record: upstream import

- `git ls-remote` (2026-12-19 16:42 UTC): mtytel/vital `HEAD` = `main` =
  `636ca0ef517a4db087a6a08a6a8a5e704e21f836` (as pinned). SUBstation `master` = `5ac3a0d`,
  sloppy-synth `claude/vital-engine-arm-2f4ebh` = `21a8746`, `main` = `4ad82b2`, JUCE tag
  `8.0.6` = `51a8a6d`: all as pinned in the handoff.
- 199 files imported (`MANIFEST.tsv`); handoff Appendix A: 188 paths, 0 hash mismatches,
  0 line-count mismatches, 32,526 lines; Appendix B hashes match.
- Licence audit: all 188 closure files and both unity files carry the GPL-3.0-or-later
  grant (checked by `check_allowlist.py` in both trees); json.h MIT; KISS FFT
  BSD-3-Clause; upstream `LICENSE` is GPLv3, identical to Debian's copy.
- Before patches existed, `verify_upstream.sh` passed, and five manual tamper cases were
  each detected; those cases are now automated (`verifier_negative_test.sh`, six cases).

### P0 record: repository setup

`LICENSE` (AGPL-3.0, sha256 `8486a10c…b2f07ef`), `AGENTS.md`, `README.md` (with the
required disclaimer), `.gitignore` (blocks preset/sample/font extensions), Linux CI
`.github/workflows/linux.yml` (GCC + Clang matrix: verify, build, test, warning census,
log upload). No macOS workflow (deviation D14).
