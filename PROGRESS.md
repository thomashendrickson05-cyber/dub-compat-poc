# Progress log (newest first)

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
