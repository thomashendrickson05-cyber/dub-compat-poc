# P5 completion checklist: sanitizers, multi-instance stress and fuzzing

The owner accepted P4 (final commit `1fa77c0`, GitHub Actions green) and authorized
**P5 only** on 2026-12-21. This checklist maps every P5 requirement of the original
specification (the P5 row of the milestone table, the T-ASAN, T-UBSAN, T-TSAN and T-FUZZ
rows of the test catalog, risks R3/R4 and gates G2/G3) to its implementation and real
evidence. The full specification is private and is not in this repository; only the
pass rules needed to judge each row are paraphrased.

**Owner decision (2026-12-21):** P5 is **conditionally accepted** (final commit `140134f`,
CI green) and P6 is authorized. The `fuzz_preset` 10,000,000-execution criterion below stays
**outstanding**; it is not marked passed, and the loader-only `fuzz_preset_read` count is not
a substitute. How to finish it on a dedicated machine: `docs/FUZZ_PRESET_COMPLETION.md`.

Status words:
- **pass**: a test ran and met the stated rule (output linked);
- **not met**: stated plainly, with the measured value and what remains;
- **partial**: some of the rule is met; the row says which part.

Evidence folder: `docs/evidence/p5/`. Environment: Ubuntu 24.04.5, Clang 18.1.3 (all
sanitizer and fuzz builds), GCC 13.3.0, 4 vCPU "Intel(R) Xeon(R) Processor @ 2.30GHz".
The commit is in the newest `PROGRESS.md` entry.

## Milestone rule (specification, P5 row)

> T-ASAN, T-UBSAN (Vital included) and T-TSAN pass. `docs/UB_REPORT.md` lists every
> finding and its resolution. T-FUZZ has run for at least 10 million executions per
> target with no unresolved crash; corpus committed.

| Part | Status | Evidence |
|---|---|---|
| T-ASAN | **pass**: 40/40, 0 sanitizer reports | `ctest-asan-ubsan-clang-p5.log` |
| T-UBSAN | **pass**: blocking run 40/40, 0 reports; informational implicit-conversion run listed (F20) | `ctest-ubsan-blocking-p5.log`, `implicit-conversion-sites.txt` |
| T-TSAN | **pass**: 0 ThreadSanitizer reports in every stress run and in the full suite | see the T-TSAN section |
| UB_REPORT lists every finding | **pass**: F1–F24 with an index table of status | `docs/UB_REPORT.md` |
| T-FUZZ `fuzz_base64_lfo` ≥ 10,000,000 executions, no crash | **pass**: 10,000,000 in 548 s | `fuzz_base64_lfo-10M.log` |
| T-FUZZ `fuzz_preset` ≥ 10,000,000 executions, no crash | **not met**: **642,803** executions (6.4 %), 0 crashes, 0 timeouts, 0 out-of-memory | `fuzz_preset-run1.log`; see "What remains" |
| Supplementary `fuzz_preset_read` (loader gate only) | **supplementary, not a substitute for `fuzz_preset`**: 10,129,556 executions in two runs summed exactly as libFuzzer printed them (6,804,819 in 7,185 s on 3 workers, the run then reached the session's 2-hour job limit; 3,324,737 in 2,789 s on 4 workers, `exit=0`), 0 crashes, timeouts or OOMs | `fuzz_preset_read-run1.log`, `fuzz_preset_read-run2.log` |
| Corpus committed | **pass**, with a stated size limit (see the T-FUZZ section) | `tests/fuzz/corpus/` |

## T-ASAN: full suite under `-fsanitize=address,undefined`, upstream code included

| Requirement | Implementation | Status / evidence |
|---|---|---|
| Upstream code instrumented (no exclusion, R4) | `cmake/Sanitizers.cmake` applies the flags to every target, upstream unity units included; `-fno-sanitize-recover=all` | done |
| Full suite, no reports | Clang 18 RelWithDebInfo; reports written to files with `ASAN_OPTIONS`/`UBSAN_OPTIONS` `log_path`, none were written | **pass**: 40/40, 0 report files |
| Leak checking | LeakSanitizer is on for every test except the one run under strace (`shim_no_file_access`, where LSan cannot run); the same binary is leak-checked by `shim_unit` | done; F17 note in `docs/UB_REPORT.md` |
| Exact goldens under UBSan instrumentation | UBSan changes fast-math code generation in one upstream unit (≤ 2 ULP in two wavetable states; identical with `-fno-fast-math`; Valgrind-clean). Exact reviewed profile `tests/goldens/ubuntu-24.04/clang-sanitize-undefined/` | done; F18 |
| Supplementary GCC 13 ASan+UBSan | 0 sanitizer reports; `preset_load` differs for three wavetable states (same cause, no GCC sanitizer profile added) | `ctest-asan-ubsan-gcc-supplementary.log` |

## T-UBSAN: `-fsanitize=undefined,float-cast-overflow`, upstream code included, no recovery

| Requirement | Status / evidence |
|---|---|
| Blocking run, full suite, no unresolved reports | **pass**: 40/40, 0 report files (`ctest-ubsan-blocking-p5.log`) |
| Minimum check set (float-cast-overflow, pointer-overflow, shift, signed-integer-overflow, alignment, null, bounds) | Included: `undefined` (Clang 18) contains all of these, and `float-cast-overflow` is named explicitly |
| Informational `-fsanitize=implicit-conversion` run, findings listed | 12 sites, none undefined: 9 upstream SIMD lane bit patterns, 1 deliberate UTF-8 byte conversion of ours, 2 in libstdc++ (F20; `implicit-conversion-sites.txt`, `ctest-implicit-conversion-informational.log`) |
| Every finding fixed (patch) or documented with evidence that it is benign | `docs/UB_REPORT.md` index. Earlier UB fixes are patches 0002, 0003, 0006; P5 found no new UB. |

## T-TSAN: all stress tests under `-fsanitize=thread`

| Stress test | Result | Evidence |
|---|---|---|
| T-RAPID 1,000 (smaller fixtures; rerun after the F19 change) | **0 reports**: 1,000 built, 1,001 swaps, 1,000 crossfades, 688,129 audio blocks, 0 non-finite, 1,634 s | `tsan-rapid_1000_small.log` |
| T-RAPID 100 | **0 reports** | `tsan-rapid_100.log` |
| T-MULTI: four hosts, four audio threads, four random loader threads | **0 reports**, with coalescing (100 requests) and with every request built (100 builds, 280 s); every host ends on its newest request; no engine destroyed on an audio thread | `tsan-multi_4_25.log`, `tsan-multi_4_25_small_all.log` |
| Concurrent wavetable rendering from two loader threads | **0 reports**; every built state, including all frame hashes, equals the single-thread reference | `tsan-loaders.log` |
| Concurrent FFT transforms (patch 0004), both KISS modes | **0 reports**, bit-identical results | `tsan-fft_kiss_fixed.log`, `tsan-fft_kiss_upstream.log` |
| Negative control: same FFT test against the pristine upstream header | **886 data-race reports** (test detects the race patch 0004 removes) | `tsan-negative-control-pristine-fft.log` |
| Full suite under TSan | **0 reports**: 40/40 passed; `host_alloc` reports "skipped" because allocations cannot be counted under TSan (never reported as zero) | `ctest-tsan-p5.log` |
| "For any report in Vital code, add a patch or document" | No report in Vital code with the patches applied | — |

## T-MULTI (owner priority: multiple-instance operation)

The original specification places T-MULTI in the P6 milestone row and also lists it
among T-TSAN's stress tests. Its thread-safety, allocation and "renders the preset it
last loaded" parts are done here. Its **deterministic-mode clause** needs seed history
independence (P6) and is **not claimed**.

| Requirement | Status / evidence |
|---|---|
| Four `EngineHost` instances, each with its own audio thread, four loader threads at random | done: `test_engine_host multi` |
| No data race | **pass** (TSan, above) |
| No allocation on audio threads | **pass** (GCC, glibc malloc counting): 400 builds across 4 hosts, 794,656 audio blocks, 0 allocations, 0 frees (`gcc-multi_4_100_all.log`) |
| Each instance renders the preset it last loaded | **pass**: per host, live id = largest requested id, and that outcome's SHA-256 equals the requested bytes |
| Deterministic mode: equals a single-instance render | **not tested; P6** |
| Bug found while designing it | F19: request ids could be queued out of order by concurrent callers; fixed |

## T-FUZZ

| Requirement | Implementation | Status / evidence |
|---|---|---|
| `fuzz_preset`: bytes → `readPreset` → validate → upgrade → build → render 256 samples, under ASan+UBSan, seeded with all fixtures | `tests/fuzz/fuzz_preset.cpp`; `-DVCOMPAT_BUILD_FUZZERS=ON` instruments every target for coverage; seeds: `tests/fuzz/corpus/fuzz_preset` plus `tests/fixtures` (24 valid and 82 malformed) | **not met (count)**: 642,803 executions, 4 workers, 6,933 s; 0 crashes, timeouts or OOMs; coverage 45,716 edges |
| `fuzz_base64_lfo`: Base64 and LFO paths | `tests/fuzz/fuzz_base64_lfo.cpp`. The strict decoder is checked against `base64DecodedSize` and against the JUCE-derived decoder upstream uses, and any disagreement aborts. The input is also spliced in as `/settings/lfos/0` → validation → upstream `LineGenerator` load and render | **pass**: 10,000,000 executions, 548 s, no crash |
| ≥ 10,000,000 executions per target | — | `fuzz_base64_lfo` yes; `fuzz_preset` no (see "What remains") |
| Any crash fixed and added as a regression test | `tests/fuzz/regressions/<target>/` replayed by `fuzz_replay_*` | No crash occurred; each directory holds only a README (git does not track empty directories; their absence failed CI on `e6737e0`, fixed in `1644fe4`) |
| Corpus committed | `tests/fuzz/corpus/fuzz_base64_lfo` (1,205 inputs, merged after 10M executions); `tests/fuzz/corpus/fuzz_preset`: the merged corpus has 983 inputs (25+ MB), of which the **695 inputs ≤ 32 KiB** (4.0 MB) are committed. The 288 larger inputs are mutations of the full-size fixtures, which are themselves replayed. `tests/fuzz/corpus/fuzz_preset_read`: 979 inputs (4.6 MB), merged with an 8 KiB length cap after 10.1M executions; the cap keeps 9,727 of the 9,964 coverage edges the uncapped merge (1,318 inputs, 12 MB) reached. | done, with these stated limits |
| Corpus replay in every build | `fuzz_replay_preset` (corpus + fixtures), `fuzz_replay_preset_read`, `fuzz_replay_base64_lfo` | pass in GCC, Clang, ASan+UBSan, UBSan and TSan suites |
| Non-finite audio from accepted presets | counted, not a crash: 0 in the whole 983-input merged corpus (534 accepted and built) | replay output in `PROGRESS.md` |
| Fuzz smoke run in CI | `.github/workflows/linux.yml` job `fuzz-smoke` (200,000 `fuzz_base64_lfo` executions, 5 minutes of `fuzz_preset`) | see CI result in `PROGRESS.md` |

### What remains for T-FUZZ `fuzz_preset`

Every input that passes validation builds a fresh engine, exactly as the host does.
That costs about 0.27 s under ASan+UBSan plus coverage, so the target reached only
about 93 executions per second on all four cores of this machine.

- **Remaining:** 9,357,197 executions.
- **Estimated time:** about 28 hours on 4 cores at that rate (about 112 CPU-hours).
- **How to finish:** run the command in `README.md` (fork mode, committed corpus plus
  fixtures) on a dedicated machine, then sum the executions libFuzzer reports. A
  dedicated machine means more cores and no interactive session.

Two things this does **not** change:
- The P5 acceptance rule is not met for this target until that run exists.
- The supplementary `fuzz_preset_read` count does not substitute for it.

## CI (specification: Linux workflow runs the sanitizer builds and a fuzz smoke run)

`.github/workflows/linux.yml` now has:
- the existing GCC and Clang Release jobs;
- `sanitizers` (asan-ubsan, ubsan-blocking, tsan; full suite; TSan job lowers
  `vm.mmap_rnd_bits` for the Ubuntu 24.04 kernel);
- `fuzz-smoke`.

No macOS workflow exists or was triggered.

**Results on `1644fe4cb6849e858357ce9b0f619570d0a288e0`** (push run
[50715230073](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50715230073),
pull-request run
[50715236995](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50715236995)):
all 12 jobs succeeded.

| Job | Push run | Pull-request run |
|---|---|---|
| gcc | 40/40 | 40/40 |
| clang | 40/40 | 40/40 |
| asan-ubsan (T-ASAN) | 40/40 | 40/40 |
| ubsan-blocking (T-UBSAN) | 40/40 | 40/40 |
| tsan (T-TSAN) | 40/40 (`host_alloc` skipped) | 40/40 (`host_alloc` skipped) |
| fuzz smoke | `fuzz_base64_lfo` 200,000 runs; `fuzz_preset` 806 runs | same counts |

The previous commit `e6737e0` failed CI in every test job, on the same three tests
only (`fuzz_replay_*`: `replay: not found: tests/fuzz/regressions/<target>`), because
git does not store the empty regression directories. `1644fe4` adds a README to each.

## Carried forward (not P5 defects)

- **Determinism (P6):** random-phase presets differ between processes (F15); the T-MULTI
  deterministic clause, T-DET, T-ROUNDTRIP and T-DENORM are P6.
- **Platforms (P9):** CPU-dependent GCC 13 wavetable math, root cause unknown (F22).
  macOS vDSP, ARM64, Windows and JUCE 8 coexistence are unmeasured.
- **Sound parity (P8):** REF-A is 8/8 bit-identical for one scripted MIDI sequence on
  Linux only. That is **not** comprehensive sound parity, which is unmeasured.
- **Upstream behaviour kept on purpose:** the bug-compatible all-notes-off behaviour
  (F12) and the ±2.1 output clamp (F16).
