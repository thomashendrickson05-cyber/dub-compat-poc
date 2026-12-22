# P9 completion checklist: native ARM64 (Apple Silicon and Linux ARM64)

On 2026-12-22 the owner **accepted P8 within its documented scope** (final commit
`eb12bebd64e66a71a45d7c4fbac1c114181bef60`, GitHub Actions push run 50943582111 and pull
request run 50943588871, 9 jobs green in each) and authorized **P9 only**: native ARM64
compatibility for an M1 Mac, Apple vDSP and KISS FFT compatibility, cross-platform audio
comparisons, JUCE 8.0.6 coexistence on macOS, memory, stability and performance testing,
and a downloadable ARM64 renderer if feasible. The owner also authorized manual macOS
GitHub Actions runs (`workflow_dispatch` only) for P9 validation. This checklist maps every
P9 requirement of the original specification (the P9 row of the milestone table, section
4.14, the ARM64 clauses of T-BUILD, T-NET, T-FFT, T-DENORM, T-ARCH, T-BENCH, and gates G1,
G6, G8, G9) to its implementation and real evidence. The full specification is private
and is not in this repository; only the pass rules needed to judge each row are paraphrased.

**Not claimed:** exact compatibility with modern retail Vital (1.5 and later, or any retail
binary). REF-A is the public 1.0.6 source; it was not built on ARM64.

**Outstanding from P5 (unchanged by P9):** T-FUZZ `fuzz_preset` has 642,803 of the
required 10,000,000 executions. It is **not met** and is not marked passed; the
loader-only `fuzz_preset_read` count does not substitute for it. Procedure:
`docs/FUZZ_PRESET_COMPLETION.md`.

**Condition of the P6 acceptance (unchanged by P9):** T-DENORM passes only under the rule
as recorded in `docs/P6_COMPLETION.md` (median and 90th percentile of the per-block minimum
of three renders; changed twice after seeing results). Strict compliance with the original
every-block wording is **not** claimed, on x86-64 or on ARM64.

**P7 limitation (unchanged by P9):** DUB MACHINE's own symbols were never checked; 20
upstream classes in the global namespace could clash with same-named DUB MACHINE classes
(F32).

Status words:
- **pass**: ran and met the stated rule (output linked);
- **failed** / **not met**: ran and did not meet the rule (cause shown);
- **skipped**: ran its independent checks, but the exact comparison is reported and not
  judged (unreviewed platform, AGENTS.md P9 rule); never counted as passed;
- **not run**: stated plainly with the reason;
- **report only**: the specification asks for numbers, not a pass or fail.

## Where the work ran

| Platform | Where | Toolchain |
|---|---|---|
| macOS 15 ARM64 | GitHub `macos-15` runner (reports "Apple M1 (Virtual)", 3 threads), manual `macos-arm64.yml` | macOS 15.8.3 (24H241), Apple clang 17.0.0 (clang-1700.0.13.5), Xcode 16.4, CMake 4.5.1, Ninja |
| Linux ARM64 | GitHub `ubuntu-24.04-arm` runners (Neoverse-N2, CPU part `0xd49`), every push via `linux.yml` | GCC 13.3.0, Clang 18.1.3 |
| Linux x86-64 | GitHub `ubuntu-24.04` (seen: AMD EPYC 7763, 9V45 and 9V74, Intel Xeon 6975P-C) and the development container (Intel Xeon, model `0xcf`) | GCC 13.3.0, Clang 18.1.3 |
| Local AArch64 checks | cross builds run under `qemu-aarch64` 8.2 (renders and diagnostics only, never timing) | `aarch64-linux-gnu` GCC 13.3, Clang 18 |
| Local libc++ checks | Clang 18 + libc++ 18, Clang 19 + libc++ 19 on Linux x86-64 | LLVM |

**Getting the macOS run started.** GitHub refused to dispatch `macos-arm64.yml` (HTTP 404)
because a manual workflow must exist on the default branch. As the owner instructed, the
blocker was reported and approval requested; on 2026-12-22 the owner approved adding
**only that file** to `main` (commit `99056af`, one file, identical to the branch's copy at that time, `568e134`). The
runs are dispatched with `ref` set to the P9 branch, so the branch's version of the file
runs. The pull request is not merged.

### Runs

Manual macOS runs (`workflow_dispatch`, `ref` = the P9 branch):

| Run | Commit | Result | What it showed |
|---|---|---|---|
| [50964576019](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50964576019) | `568e134` | cancelled | Both sanitizer jobs failed to compile `json_value.cpp`: Apple's libc++ has no floating-point `std::from_chars` (F51). Cancelled once the cause was clear; fixed in `d7f0646`. |
| [50967580587](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50967580587) | `d7f0646` | failure | Build, `juce8_selftest` and 32/32 JUCE 8 renders passed; `juce8_audit` misread Apple `nm` output; `render_cli` assumed a non-vDSP build (both our test tools, F53). |
| [50969858323](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50969858323) | `1b3f51d` | cancelled | Started with the audit fix only; cancelled because it would hit the `render_cli` failure fixed in `8e2e1b7`. |
| [**50970839807**](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50970839807) | `8e2e1b7` | **success** | All four jobs passed (main, ASan+UBSan, TSan, x86-64 T-ARCH reference renders). The results below come from this run. Evidence: `docs/evidence/p9/macos-arm64-run-50970839807.log`. |

Commits after `8e2e1b7` change no engine, loader, build or test logic: `60c36cd` merges
`main` into the branch with the branch's tree unchanged (it ends the pull request's add/add
conflict on the workflow file, which had stopped pull-request CI runs), and the final
documentation commit touches `docs/`, `README.md`, `PROGRESS.md`, `HANDOFF.md`, `AGENTS.md`,
`SOURCE_PROVENANCE.md`, one comment in `tests/unit/test_decimal_number.cpp`, and adds the
stand-alone `tools/scripts/check_decimal_table.py` (not part of any build). The macOS run was
therefore not repeated; Linux CI runs on the final commit.

Linux CI (`linux.yml`, push and pull request) for the P9 commits:

| Commit | Push run | Pull-request run | Result |
|---|---|---|---|
| `718648e` | 50956207016 | 50956213565 | success, 11 jobs each |
| `568e134` | 50964293493 | 50964304668 | failure: new ARM64 T-JUCE8 job, `juce8_audit` parser (F52) |
| `d7f0646` | 50967582799 | none (conflict) | failure: the same F52 parser issue |
| `dd11095` | 50967738572 | none (conflict) | success, 12 jobs |
| `1b3f51d` | 50969861533 | none (conflict) | success, 12 jobs |
| `8e2e1b7` | 50970841337 | none (conflict) | success, 12 jobs |
| `60c36cd` | 50975170430 | 50975179677 | success, 12 jobs each (pull-request runs restored) |
| final documentation commit | see the final report | see the final report | recorded outside the repository (recording it would need another commit) |

"none (conflict)": after the owner-approved commit `99056af` put the earlier copy of the
workflow file on `main`, the branch's later edits to it made GitHub see a merge conflict, and
GitHub creates no pull-request run for a conflicting pull request. Fixed by `60c36cd`.

## Requirements

| # | Requirement (paraphrased) | Status | Evidence |
|---|---|---|---|
| 1 | Native Apple Silicon build (T-BUILD on ARM64) | **pass** | macOS: Release, `-DCMAKE_OSX_ARCHITECTURES=arm64`, deployment target 15.0 as specified; build log 2 warnings, **0 in project code** (both in vendored third-party headers: nlohmann/json `-Wnan-infinity-disabled`, KISS FFT variable-length array, F7). Linux ARM64: GCC 13 and Clang 18 build with `-Wall -Wextra -Werror` on our code. |
| 2 | Section 4.14 workflow: `workflow_dispatch` only, macos-15, versions printed, specification configure line, `--parallel 3`, `ctest -L "unit\|integration\|stress\|juce8"`, fx_chain render with `--report`, `ctest -L bench`, `scan_symbols.sh`, artifact `macos-arm64-results`, ASan+UBSan job, TSan job or Linux-only (record which), ARM64 Linux runner if available | **pass** | `.github/workflows/macos-arm64.yml` (no other trigger). TSan **ran on macOS** and was reliable (44 passed, 5 skipped, 0 reports), so it is not Linux-only. ARM64 Linux: two `ubuntu-24.04-arm` jobs (GCC, Clang) and an ARM64 T-JUCE8 job in `linux.yml`, on every push. Added beyond the specification: a KISS build for the T-ARCH split, the T-ARCH comparison and the renderer package. |
| 3 | All suites on macOS | **pass** (with skips listed) | Specification suite: 28 tests, 27 passed, 1 skipped (`shim_no_file_access`). Full suite: 49 tests, 45 passed, 4 skipped (`preset_load`, `preset_upgrade`, `fixture_reproducibility`: unreviewed goldens, row 14; `shim_no_file_access`: row 6). T-JUCE8 step: 3 of 3. Bench: 1 of 1. |
| 4 | All suites on Linux ARM64 | **pass** (with skips listed) | `8e2e1b7`: GCC 49 tests and Clang 49 tests, 46 passed and 3 skipped each (the three unreviewed goldens). `docs/evidence/p9/linux-arm64-ci.log`. |
| 5 | T-JUCE8 on macOS and ARM64 | **pass** | macOS: selftest 59 checks, 0 failures; **32 of 32 renders bit-identical** to `compat-render`; FPCR nesting inside a JUCE 8 `processBlock` correct in every block; audit PASS: link exit 0 with 0 bytes of linker output, negative control reports "duplicate symbol", 0 shared definitions outside the standard library (12 standard-library template instantiations, as F31), 0 `juce::` symbols in our libraries, 4 default-visibility definitions (all standard-library templates; Apple marks them "automatically hidden"), no `-ffast-math` on any link line. Linux ARM64 (GCC): selftest 59/0, 32 of 32 bit-identical, audit PASS. |
| 6 | T-SHIM on ARM64 | **pass**, one sub-check **not run** on macOS | `shim_unit` passes on macOS and Linux ARM64. `shim_no_file_access` (proves the shim opens no file, with `strace`) passes on Linux x86-64 and Linux ARM64; **not run on macOS**: there is no `strace`, and `dtruss` needs System Integrity Protection disabled, which a hosted runner does not allow. Reported as skipped. |
| 7 | T-NET on macOS: `otool -L`; no NSURLSession, CFNetwork or Network.framework | **pass** | `otool -L` of `compat-render` and `vcompat-preset`: Accelerate, `libc++.1.dylib`, `libSystem.B.dylib` only. `scan_symbols.sh`: 0 networking references, 0 `juce` symbols, 0 `vital.audio` strings. Runtime half (`net_unshare`): under `sandbox-exec` with network denied, the probe socket is refused ("Operation not permitted") and `compat-render` exits 0. |
| 8 | T-FFT with vDSP (≤ 1e-4 against a double DFT; vDSP keeps Nyquist) and KISS on macOS | **pass** | `test_fft_vdsp`: 2,027 checks, 0 failures, largest error 7.8e-9; Nyquist kept; concurrent use 0 mismatches (also under TSan, 0 reports). `fft_patch_kiss_fixed` and `fft_patch_kiss_upstream` pass on macOS. vDSP against KISS in whole renders: every render within −92.4 dBFS, 8 bit-identical (F47). |
| 9 | T-DENORM on ARM64 (last 10 s ≤ 1.5× the first 2 s; register unchanged; flush-to-zero set) | **pass under the P6 rule as recorded**; strict wording **not** claimed | macOS: last-10-s median 1.004×, p90 1.047×, p99 1.076× (limit 1.5×); FPCR changed by `process()` in **0 of 33,750** blocks; FZ (0x1000000) set inside `process()` in every block; three renders bit-identical. Linux ARM64: median 0.999×, p90 1.004–1.005×, 0 of 33,750. A single macOS render alone had p99 2.015×, so the original every-block wording would fail there too (P6 condition). |
| 10 | T-ARCH: report only; investigate any residual above −60 dBFS (R3); unit test of the random-phase and `toInt` conversions; the 34 call sites measured, not changed | **report only: done** | Linux ARM64 (GCC, Clang) and macOS (three comparisons separating architecture and FFT backend): F47. Every render above −60 dBFS was investigated by mechanism: F43 (FMA contraction), F44 (`toInt` rounding versus truncation, 34 call sites measured and unchanged), F45 (out-of-range conversion), F46 (approximate reciprocals; also the root cause of F22). `test_arch_conversions`: 82 checks, 0 failures on x86-64 and ARM64 (Linux and macOS). |
| 11 | T-BENCH: 8 scenarios × 48/96 kHz × blocks 64/128/512; average, p99, max %; peak resident memory per engine | **report: done** | macOS: 48 runs, 0 failed (F49 table; every row in the evidence). Linux x86-64 and ARM64: every push. G8 and G9 below. |
| 12 | T-DET on ARM64 (G6) | **pass** | macOS: `render_det` 24 fixtures, fresh and deterministic renders each identical twice, 3 MIDI files, negative control rejected; `host_multidet` 272 checks and `host_multidet_small`, 0 failures. Linux ARM64 GCC and Clang: pass. |
| 13 | Memory safety and stability on macOS | **pass** | ASan+UBSan: 49 tests, 45 passed, 4 skipped, **0 sanitizer reports**. TSan: 49 tests, 44 passed, 5 skipped (the 4 above plus `host_alloc`, which cannot count allocations under TSan), **0 reports**; includes `host_rapid_100`, `host_multi`, `host_multi_all`, `host_loaders`, `host_multidet`. T-ALLOC: 0 allocations and frees after warm-up for every fixture (macOS counts C++ `new`/`delete`; Linux counts `malloc`). Not repeated on ARM64: the one-off 1,000-request T-RAPID stress (a local Linux run in P4/P5); LeakSanitizer on macOS. |
| 14 | Exact goldens on a new platform | **skipped** (AGENTS.md P9 rule) | macOS and Linux ARM64: T-LOAD's independent checks and finite renders pass; 21 of 24 engine states equal the x86-64 golden (the 3 wavetable fixtures differ by a few ULP, F43, F51); T-UPGRADE's document equals the x86-64 golden; reported as skipped, never passed, until the owner reviews ARM64 goldens. |
| 15 | Cross-platform audio fidelity against REF-A | **not run** on ARM64 | REF-A (public Vital 1.0.6 + JUCE 6.0.5) was not built for ARM64. P8's 155 of 156 bit-identical results remain **x86-64 Linux** results. On ARM64 the evidence is T-ARCH (our engine on ARM64 against our engine on x86-64). |
| 16 | Downloadable ARM64 renderer (if feasible) | **done** | Artifact **`compat-render-macos-arm64`** of run 50970839807 (expires 2027-03-22). It holds `compat-render-macos-arm64-8e2e1b7.zip` (SHA-256 `4578d85f2872011554f95eb7de45192fceea3bbb9f1641c0943868f0f7ba2f4b`) and its `.sha256` file. Contents: `compat-render`, `vcompat-preset` (thin arm64 Mach-O, minimum macOS 13.3, ad-hoc linker signature, **not notarized**), `README.txt`, `LICENSE`, `THIRD_PARTY_LICENSES.md`, `SOURCE_PROVENANCE.md`, `COMMIT.txt` and the full source of that commit (`source-8e2e1b7.tar.gz`, for the GPL/AGPL). The packaged binary's fx_chain render is byte-identical to the tested build's. |
| 17 | No claim of exact compatibility with retail Vital 1.5 or later | **kept** | Nothing in P9 compares against a retail binary. |

## Gates

| Gate | Rule (paraphrased) | Status |
|---|---|---|
| G1 | T-BUILD, T-SHIM, T-JUCE8 and T-NET pass on Linux and ARM64 | **Met on Linux x86-64 and Linux ARM64. macOS: met except one T-SHIM sub-check not run** (`shim_no_file_access`, no `strace`; row 6) |
| G6 | T-DET passes on both platforms | **Met** (Linux x86-64, Linux ARM64, macOS ARM64) |
| G8 | On macos-15 at 48 kHz/128: heavy scenario p99 ≤ 50 %; crossfade p99 ≤ 75 %; no unbounded growth | **Not met**: heavy p99 **61.2 %**, crossfade p99 **100.6 %** (averages 24.7 % and 39.9 %). Growth: 0 audio-thread allocations after warm-up; a long resident-size trace was not run. Caveats (not excuses): virtual shared runner, not a dedicated M1; crossfade p99 from 120 blocks (F49). |
| G9 | ≤ 128 MiB per engine (provisional) | **Not met**: macOS largest first-engine growth 143.3 MiB; Linux 145.4–154.6 MiB. Upstream's per-voice preallocation (F48). Not relaxed. |

## Changes made in P9

- **Engine:** none. No file under `include/`, `compat/` or `third_party/` changed; the
  patches are unchanged (0001–0007); `verify_upstream.sh` passes.
- **Loader (one portability fix):** `src/core/decimal_number.{h,cpp}` (F51): Apple's libc++
  has no floating-point `std::from_chars`; a `strtod_l` implementation is used only where
  the library lacks it. Linux (libstdc++) still uses `std::from_chars`.
- **Tests:** FP-register checks ported to AArch64 (`tests/fp_register.h`); T-DENORM on
  ARM64; `test_fft_vdsp` (Apple); `test_arch_conversions`; `test_decimal_number`;
  `bench_engine` (T-BENCH); the unreviewed-platform golden policy; `render_cli` chooses an
  FFT backend the build does not use.
- **Tools:** `tools/arch/` (T-ARCH renders and comparison); Mach-O and AArch64 support in
  `scan_symbols.sh` and `audit_juce8.py`; BSD `patch` in `apply_patches.sh`; `perl -pi` in
  the verifier's negative test; `sandbox-exec` network denial for T-NET on macOS; AArch64
  cross toolchain files.
- **CI:** `linux.yml` gained two native ARM64 jobs (GCC, Clang: full suite and T-ARCH) and
  a T-JUCE8 job on ARM64; `macos-arm64.yml` (manual) builds, tests, benchmarks, compares and
  packages on macOS 15 ARM64, with ASan+UBSan and TSan jobs.
- **Packaging:** `packaging/macos/README.txt` and the package step (below).

## Open items for the owner's review

- **G8 and G9 are not met** on the specified machine. Improving them would mean changing the
  upstream DSP (voice preallocation, effect buffers, the crossfade's two engines), which is
  beyond P9 and must keep output bit-identical. The owner's own M1 has not been measured.
- **ARM64 goldens are unreviewed.** Whether to commit exact ARM64 goldens (F43: a few ULP in
  the default wavetable; F51: libc++ `complex<float>`) is the owner's decision.
- **REF-A was not built on ARM64**, so there is no ARM64 reference comparison.
- **The renderer is not notarized.** macOS will block it on first launch; `README.txt` in
  the package explains how to allow it.
- Carried forward unchanged: P5 `fuzz_preset` count (**not met**), the P6 T-DENORM
  condition, F32.
