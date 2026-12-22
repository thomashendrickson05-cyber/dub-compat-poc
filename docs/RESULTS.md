# Proof-of-concept results for independent review (P10)

This is the final results document of the compatibility-engine proof of concept: the P10
milestone ("results and stop") of the original specification. It lists every test of the
specification's test catalog (section 5.1) with its status and evidence, fills in the
go/no-go table (section 5.3), ticks the final deliverables checklist (section 9), lists every
open problem and gives a checklist for an independent reviewer.

The original specification is private and is not in this repository. Only the pass rules
needed to judge each row are paraphrased here. Nothing in this document changes a pass rule.
Each result comes from a real run, with its output or log linked. A part that was not run is
marked **untested**, never passed.

**Scope.** Every accuracy result compares the engine with the public Vital 1.0.6 source
(REF-A) and an independent build of the same code (REF-B), on Linux x86-64. No claim is made
about the retail Vital application, about Vital 1.5 or later, or about universal
compatibility with `.vital` files.

## 1. Status words

| Status | Meaning |
|---|---|
| **Passed** | The pass rule is met, with real output, on every platform the rule names |
| **Conditionally accepted** | The owner accepted the result with a stated condition, or the rule is met only under a recorded method change, or with exceptions that are recorded and explained. **Not** the same as passed. |
| **Failed** | A measured result misses the rule |
| **Outstanding** | The required run was started but not finished, or a required review is still to do |
| **Untested** | Not run at all (on the platform named) |

Where one test has parts with different results, the row lists each part.

## 2. Milestones, final commits and CI

All runs below are on `thomashendrickson05-cyber/dub-compat-poc`. Each has a push run and a
pull-request run of the same commit.

| Milestone | Owner's decision | Final commit | Linux CI (push / pull request) |
|---|---|---|---|
| P0–P2: repository, upstream import, JUCE-free build | Conditionally accepted after an independent audit | `af325d294d6c026e445487774065b64fdc411cf2` | [50523785213](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50523785213) / [50523790915](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50523790915) |
| P3: loading, validation, version upgrade | Accepted | `bb8855ae92861f63ab2b7278a9e38242db91b1d0` | [50542399218](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50542399218) / [50542404481](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50542404481) |
| P4: engine host, MIDI adapter, offline renderer | Accepted | `1fa77c011fe8c969f4687272b7cc576f257edcb2` | [50579252547](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50579252547) / [50579255937](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50579255937) |
| P5: sanitizers, multi-instance, fuzzing | **Conditionally accepted**: the `fuzz_preset` count is outstanding | `140134f7edf2f0320436d431c135ef7c7278f507` | [50728955231](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50728955231) / [50728959662](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50728959662) |
| P6: determinism, seed control, round trip | **Conditionally accepted**: the T-DENORM rule was changed twice after seeing results | `c3f730109eb6af5ba0617e70cbb1b55070c12dd0` | [50750688326](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50750688326) / [50750695966](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50750695966) |
| P7: JUCE 8.0.6 coexistence | Accepted within its documented scope | `bd80cd37feb269cb2b7aad4ebb75f1b49009f265` | [50912158161](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50912158161) / [50912167479](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50912167479) |
| P8: reference parity | Accepted within its documented scope | `eb12bebd64e66a71a45d7c4fbac1c114181bef60` | [50943582111](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50943582111) / [50943588871](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50943588871) |
| P9: native ARM64 | **Conditionally accepted** (G8 and G9 not met; ARM64 goldens unreviewed) | `a64211c5ddb7f49db03cb08681f77a4db46163ec` | [50978950692](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50978950692) / [50978959694](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50978959694) |
| P9 macOS ARM64 (manual, owner-authorized) | Part of P9 | `8e2e1b7aea04d7b1e0463b442edf44b0667aa3b2` | macOS run [50970839807](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50970839807): all 4 jobs passed. Linux on the same commit: [50970841337](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50970841337) |
| P10: this document | Awaiting the owner's review | `19f7ba582c17403dde14e9207d9eade5569f2751`. Later commits are listed in `PROGRESS.md`: a documentation correction, and one more observed CPU model for the GCC exact-golden profile (F22) after a CI failure on a new runner | [50989243178](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50989243178) / [50989252433](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50989252433): 12 of 12 jobs each |

Platforms used:

- **Linux x86-64:** GitHub `ubuntu-24.04` (GCC 13, Clang 18) and the development container.
- **Linux ARM64:** GitHub `ubuntu-24.04-arm` (Neoverse-N2, GCC and Clang).
- **macOS ARM64:** GitHub `macos-15` ("Apple M1 (Virtual)", 3 threads, Apple clang 17, macOS 15.8.3). This is **not** an M1 MacBook Air, and no plug-in host (Ableton, Logic) was involved.

Each milestone's checklist links its own evidence: `docs/P3_COMPLETION.md` …
`docs/P9_COMPLETION.md`, `docs/PARITY_REPORT.md`, `docs/FUZZ_PRESET_COMPLETION.md`, the raw
logs under `docs/evidence/` and the run tables in `PROGRESS.md`.

## 3. Every test in the catalog (section 5.1)

CTest names are given so each test can be re-run (`ctest --test-dir build -R NAME`).

### 3.1 Build and linkage

| ID | Pass rule (paraphrased) | Status | Result | Evidence |
|---|---|---|---|---|
| T-BUILD | Builds without JUCE; zero errors on Linux x86-64 and ARM64; `-Werror` clean for `vcompat_core` | **Passed** | Linux x86-64 GCC and Clang, Linux ARM64 GCC and Clang, macOS ARM64: zero errors. macOS build log: 2 warnings, both in vendored third-party headers, 0 in project code. Our code builds with `-Wall -Wextra -Werror`. No JUCE module on any include path (`build_isolation`, `core_no_shim_leak`, `no_shim_leak`). | every CI run in section 2; `docs/P9_COMPLETION.md` row 1 |
| T-SHIM | Base64 round trips; JUCE-made reference strings; `MemoryOutputStream`; `String`; `File` opens nothing (checked with `strace`) | **Passed on Linux x86-64 and Linux ARM64. One sub-check untested on macOS.** | `shim_unit` passes on all three platforms, including 3,232 reference vectors from real JUCE 6.0.5 (0 differ) and 8.0.6 (6 documented 6.0.5-vs-8.0.6 differences, 0 others). `shim_no_file_access` passes on both Linux platforms; **untested on macOS**: there is no `strace`, and `dtruss` needs System Integrity Protection off. | `shim_unit`, `shim_no_file_access`; `docs/P7_COMPLETION.md`; `docs/P9_COMPLETION.md` row 6 |
| T-JUCE8 | One executable links JUCE 8.0.6 (`51a8a6d`) and the engine: no duplicate-symbol warnings, no suppression flags, renders bit-identical to `compat-render`, zero `juce::` symbols in the engine libraries, JUCE calls correct | **Passed** (Linux x86-64, Linux ARM64 and macOS ARM64) | Linux x86-64: GCC, Clang and Clang ASan+UBSan builds. Linux ARM64: GCC build (CI job "T-JUCE8 gcc / JUCE 8.0.6 / ubuntu-24.04-arm", since P9). macOS: self-test 59 checks, 0 failures; 32 of 32 renders bit-identical; audit passes (link output empty; a negative control is detected; 0 shared non-standard symbols; 0 allocator replacements). | `juce8_selftest`, `juce8_render`, `juce8_audit`; CI jobs "T-JUCE8 …"; macOS run 50970839807; `docs/P7_COMPLETION.md` |
| T-NET | No networking symbols or libraries, no `vital.audio` strings; on Linux `compat-render` runs with no network | **Passed** | `symbol_scan` (`scan_symbols.sh`): 0 networking references, 0 `juce` symbols, 0 `vital.audio` strings, in every build tree. `net_unshare`: renders under `unshare -rn`. macOS: `otool -L` lists Accelerate, libc++ and libSystem only; a `sandbox-exec` probe denies the network and the render still succeeds. | `symbol_scan`, `net_unshare`; `docs/P7_COMPLETION.md` (T-NET items); `docs/P9_COMPLETION.md` row 7 |
| T-ALLOWLIST | `verify_upstream.sh`: every upstream and third-party file matches its recorded hash after reverse-patching; no extra files | **Passed** | 199 manifest rows (188-file closure, 7 third-party, 2 unity, 2 upstream documents), 7 patches. Run before every commit and in CI; `verify_upstream_negative` proves 6 kinds of tampering are caught. | `verify_upstream`, `verify_upstream_negative`; `third_party/vital/MANIFEST.tsv` |

### 3.2 Loading, validation and versions

| ID | Pass rule (paraphrased) | Status | Result | Evidence |
|---|---|---|---|---|
| T-LOAD | Engine-state dumps of every valid fixture match the committed goldens; in P8 they also match REF-A's dump | **Conditionally accepted.** Goldens: passed on Linux x86-64. REF-A: 155 of 156 match; **1 failed, explained**. ARM64: **outstanding** (goldens unreviewed, test reports "skipped"). | REF-A dumps match for 155 of 156 tier-1 fixtures. `normalize`, a deliberately out-of-range fixture, differs: upstream crashes on it, and our loader clamps the values (F35). On ARM64, `preset_load` is skipped until ARM64 goldens are reviewed (AGENTS.md P9 rule). | `preset_load`; `docs/P8_COMPLETION.md`; `docs/UB_REPORT.md` F35; `docs/P9_COMPLETION.md` |
| T-VALIDATE | Every malformed fixture rejected with the expected error code and JSON path; no crash, no escaped exception, no ASan or UBSan report | **Passed** | 82 malformed fixtures, each with its expected code, path and stage, rejected on every platform. ASan+UBSan builds clean on Linux and macOS. Linked-executable checks: non-finite and overflowing numbers are rejected in the final program (`preset_linked`). | `preset_validate`, `preset_linked`, `preset_boundaries`; `docs/P3_COMPLETION.md` |
| T-UPGRADE | `version_0_x.vital` upgraded equals a golden file; finite render | **Passed on Linux x86-64; outstanding on ARM64** (golden unreviewed, reports "skipped") | Exact golden, independent arithmetic check and a finite render, on x86-64. | `preset_upgrade`; `docs/P3_COMPLETION.md` |
| T-TIER | `init`, `version_1_5`, `version_1_6`, `version_2_0` reported as tiers 1, 2, 2 and 4 (refused); unison renumbering mapped; 1.6 keys warned and kept | **Passed** (against the rule). **The 1.5/1.6 rules themselves are unverified** against retail Vital. | Tiers 1, 2, 2 and 4 as required. The 1.5/1.6 conversion rules come from another project's source (SLOPPY) and are marked provisional. | `preset_tier`; `docs/DESIGN.md`; section 6, item 4 |
| T-ROUNDTRIP | Load, export A, reload, export B: A and B byte-identical; engine dumps of the original and of A match; unknown keys kept | **Conditionally accepted** (passed with a stated difference) | A and B byte-identical for every fixture; unknown keys kept verbatim. The engine dumps differ only in `metadata.synth_version`, for the four fixtures whose declared version is not 1.0.6 (export writes 1.0.6). | `preset_roundtrip`; `docs/P6_COMPLETION.md` |

### 3.3 DSP coverage (accurate preset playback)

Every row compares with REF-A (null test) and REF-B (spectral metrics), on Linux x86-64
only. No ARM64 comparison with REF-A was made (section 6, item 5).

| ID | Additional check (paraphrased) | Status | Result | Evidence |
|---|---|---|---|---|
| T-DSP-OSC | Pitch within ±1 cent; unison widens the stereo image | **Passed** | 0.000 cents (261.6256 Hz and 133.6386 Hz); unison inter-channel correlation 0.0025; REF-A bit-identical; REF-B passes | `docs/P8_COMPLETION.md`, T-DSP table |
| T-DSP-WT | Spectral centroid follows the wavetable-position sweep monotonically | **Passed** | No window falls by more than 1 %; last/first ratio 3.71 and 1.72 | same |
| T-DSP-SAMPLE | Correlation with the source sample ≥ 0.9 | **Passed** | 0.99998 at the best lag (0.983 at lag 0) | same |
| T-DSP-FILTER | Every model renders finite, non-silent output; the cutoff moves the spectrum | **Conditionally accepted: 2 sub-results failed, both explained** | Non-silent: 40 of 41; `filter_m5_s2` (Formant "vocal tract" style) is silent because it is a stub in the public 1.0.6 source, and REF-A is silent too (F36). Cutoff: 7 of 8; `filter_sweep_m5` fails because the Formant model never reads the cutoff (F37, REF-A bit-identical). | same; `docs/UB_REPORT.md` F36, F37 |
| T-DSP-MOD | Modulated values move at the LFO rate; macro audible | **Passed** | 2.0004 Hz for 2 Hz, 0.9979 Hz for 1 Hz; macro +11.7 LU | same |
| T-DSP-FX | Tail consistent with delay and reverb; effect order respected | **Passed** | Tails −10.4 to −13.0 dBFS (delays), −35.0 dBFS (reverb); re-ordered chain differs, each bit-identical to REF-A | same |
| T-DSP-OS | Oversampling renders, parity met, CPU recorded | **Passed** | 4x and 8x bit-identical to REF-A; CPU recorded | same |

### 3.4 Real-time safety, threading and lifetimes

| ID | Pass rule (paraphrased) | Status | Result | Evidence |
|---|---|---|---|---|
| T-MIDI | Mock engine records the exact calls, arguments and in-chunk offsets of the mapping table, including events at 127, 128 and 129 in 300-sample blocks; the real-engine render of the scripted MIDI file null-tests against REF-A | **Passed** | 118 mock checks; onset delay 0 frames in 6 layouts × 8 positions; real engine at blocks 300, 128 and 1; REF-A 8 of 8 bit-identical. **Scope:** the REF-A part is one scripted MIDI sequence on Linux x86-64 (P8 extended it to 155 fixtures with the same file). | `host_midi_mock`, `host_timing`, `render_midi`; `docs/P4_COMPLETION.md`; `docs/evidence/p8/refa_null_midi-kissup.log` |
| T-ALLOC | Zero allocations and frees in `EngineHost::process` on the audio thread after a 1 s warm-up, over 10 s of notes, 16-note chords, pedal, bend, mod wheel, aftertouch and control changes, every valid fixture | **Passed** | 24 of 24 fixtures: 0 allocations, 0 frees, also during warm-up. Linux counts `malloc`; macOS counts `operator new` (no `malloc` interposition there). 0 inside a real `juce::AudioProcessor::processBlock` (T-JUCE8). | `host_alloc`; `docs/P4_COMPLETION.md`; `docs/P9_COMPLETION.md` |
| T-RETIRE | Every engine destroyed on a non-audio thread, after the audio thread retired it; superseded pending engines destroyed by the builder | **Passed** | Linux GCC, Clang, ASan+UBSan, TSan; macOS | `host_retire`; `docs/P4_COMPLETION.md` |
| T-RAPID | 100 loads while playing; 1,000 under TSan: no crash, no audio-thread allocation, no leak, last request live, finite audio, no skipped block | **Passed** (Linux x86-64) | 100 loads: allocations 0, ASan leak check clean. 1,000 under TSan: 0 reports, 1,000 built, 1,001 swaps, 0 non-finite. The 1,000-load run was not repeated on ARM64 (not required by the rule). | `host_rapid_100`; `docs/P4_COMPLETION.md`; `docs/P5_COMPLETION.md` |
| T-MULTI | Four hosts with their own audio threads and random loaders: no race, no audio-thread allocation, each plays its last load; deterministic renders equal a single-instance render | **Passed** | 0 TSan reports; deterministic clause passes (`host_multidet`, 272 checks on macOS) | `host_multi`, `host_multi_all`, `host_multidet`, `host_multidet_small`; `docs/P5_COMPLETION.md`, `docs/P6_COMPLETION.md` |
| T-TSAN | All stress tests under ThreadSanitizer, including two loader threads rendering wavetables at once | **Passed** | 0 reports on Linux x86-64 (full suite and stress runs) and on macOS (1,383 s run) | `host_loaders` and CI job `tsan / clang`; `docs/P5_COMPLETION.md` |
| T-ASAN | Full suite under `-fsanitize=address,undefined`, Vital included | **Passed** | 0 reports on Linux x86-64 and macOS | CI job `asan-ubsan / clang`; macOS run 50970839807 |
| T-UBSAN | Blocking run with `-fno-sanitize-recover=all`: no unresolved report; informational implicit-conversion run listed | **Passed** | Blocking run: 0 reports. Informational run: findings listed and judged (F20); they do not block. | CI job `ubsan-blocking / clang`; `docs/UB_REPORT.md` F20 |
| T-FUZZ | `fuzz_preset` and `fuzz_base64_lfo`: at least 10,000,000 executions each, no crash | **Outstanding (not met)** | `fuzz_base64_lfo`: 10,000,000 executions in 548 s, no crash. **`fuzz_preset`: 642,803 of 10,000,000 executions (6.4 %)**, 0 crashes, 0 timeouts, 0 out-of-memory. The loader-only target `fuzz_preset_read` (10,129,556 executions) is supplementary and is **not** a substitute. | `docs/P5_COMPLETION.md`; `docs/FUZZ_PRESET_COMPLETION.md` (procedure to finish it) |
| T-DENORM | 30 s decaying tail: per-block time in the last 10 s ≤ 1.5 × the median of the first 2 s; host FP register unchanged; flush-to-zero set inside | **Conditionally accepted** | Passes **only under the measurement rule as recorded**: median and 90th percentile of the per-block minimum of three renders, a rule changed twice after seeing results (once after a failing UBSan run). The original every-block wording would fail: single blocks above 1.5× were measured (local Clang in P7; 1.956× and 1.535× in two memory-check builds in P8; one macOS render alone had p99 2.015×). Register checks pass on x86-64 (MXCSR) and ARM64 (FPCR changed in 0 of 33,750 blocks on macOS). | `host_denorm`; `docs/P6_COMPLETION.md`; `docs/P9_COMPLETION.md` row 9 |

### 3.5 Determinism, architecture and performance

| ID | Pass rule (paraphrased) | Status | Result | Evidence |
|---|---|---|---|---|
| T-DET | Bit-identical renders twice in fresh processes and twice in one process with `--deterministic`, on each platform | **Passed** | Linux x86-64, Linux ARM64 and macOS ARM64: 24 fixtures and 3 MIDI files; a negative control is detected | `render_det`; `docs/P6_COMPLETION.md`; `docs/P9_COMPLETION.md` row 12 |
| T-FFT | Each FFT backend within 1e-4 of a double-precision DFT; `kiss_upstream` zeroes Nyquist (recorded); `kiss_fixed` and `vdsp` keep it | **Passed** | `kiss_fixed`: max error 1.5e-8, Nyquist kept (2,026 checks). `kiss_upstream`: Nyquist zeroed in 1,000 of 1,000 frames, recorded (2,025 checks). `vdsp`: max error 7.8e-9, Nyquist kept, 0 mismatches under concurrent use (2,027 checks). | `fft_patch_kiss_fixed`, `fft_patch_kiss_upstream`, `fft_vdsp` (macOS only); `PROGRESS.md` |
| T-ARCH | Report only: per-fixture metrics x86-64 against ARM64; every residual above −60 dBFS investigated and explained; unit test of the conversions | **Conditionally accepted** (report done; the owner conditionally accepted P9) | 248 (GCC) and 252 (Clang) of 346 Linux ARM64 renders, and 252 on macOS, have residuals above −60 dBFS. They were investigated **by mechanism**, not one by one: FMA contraction (F43), `toInt` rounding versus truncation (F44), out-of-range conversion (F45), approximate reciprocals (F46). Median loudness difference 0.00001 LU; two presets reach 1.61 LU, explained by F44/F45. On macOS, vDSP against KISS: max −92.4 dBFS. `arch_conversions`: 82 checks, 0 failures on both architectures. | `arch_conversions`; `docs/UB_REPORT.md` F43–F47; `docs/evidence/p9/` |
| T-PARITY | Section 4.13 thresholds met for tier 1 (REF-A null ≤ −90 dBFS with matched FFT, or bit-identical; REF-B spectral thresholds); results in `docs/PARITY_REPORT.md` | **Conditionally accepted (accepted within P8's documented scope): 1 fixture failed REF-A, 4 renders failed REF-B, all explained. Linux x86-64 only; ARM64 untested.** | REF-A: 155 of 156 tier-1 fixtures bit-identical (residual exactly zero). `normalize` failed: REF-A crashes on it (F35). REF-B: 342 of 346 renders pass every threshold; the 4 failures are `normalize` ×2 (REF-B crashes too) and the vocal-tract style ×2 (REF-B substitutes another style, F36). No threshold was changed. `parity.yml` was never run on GitHub (it is not on `main`); every step ran locally. | `docs/PARITY_REPORT.md`; `tests/data/parity/`; `docs/P8_COMPLETION.md` |
| T-BENCH | Eight scenarios, 48 and 96 kHz, blocks 64/128/512: average, p99 and maximum per block, and peak memory per engine, on Linux x86-64 and ARM64 | **Passed** (recorded on every platform). Its pass rule is G8 and G9, which **failed** (section 4). | macOS 48 runs, 0 failed; Linux x86-64 and ARM64 on every push | `bench`; `docs/UB_REPORT.md` F48, F49; `docs/P9_COMPLETION.md` row 11 |

## 4. Go/no-go table (section 5.3)

| Gate | Go if (paraphrased) | Result | Evidence |
|---|---|---|---|
| G1 | T-BUILD, T-SHIM, T-JUCE8 and T-NET pass on Linux and ARM64 | **Not met in full:** met on Linux x86-64 and Linux ARM64. On macOS ARM64 all four pass except one T-SHIM sub-check, which is **untested** (`shim_no_file_access`, no `strace`). | section 3.1 |
| G2 | T-VALIDATE passes; T-FUZZ reaches 10M executions per target with no open crash | **Not met:** T-VALIDATE passes; `fuzz_base64_lfo` reached 10M; **`fuzz_preset` has 642,803 of 10M (outstanding)**. No crash has been found in any run. | section 3.4 |
| G3 | T-ASAN, T-UBSAN and T-TSAN have no unresolved reports | **Met** (Linux x86-64 and macOS) | section 3.4 |
| G4 | T-ALLOC zero steady-state audio-thread allocations; T-RETIRE, T-RAPID and T-MULTI pass | **Met** | section 3.4 |
| G5 | T-PARITY vs REF-A: residual ≤ −90 dBFS on every tier-1 fixture with matched FFT, or bit-identical; REF-B thresholds met | **Not met as written:** 155 of 156 tier-1 fixtures bit-identical; `normalize` **failed** (upstream crashes, F35); REF-B 342 of 346, 4 failed (F35, F36). Every failure is explained. Linux x86-64 only. | section 3.5 |
| G6 | T-DET passes on both platforms | **Met** (Linux x86-64, Linux ARM64, macOS ARM64) | section 3.5 |
| G7 | T-UPGRADE, T-TIER and T-ROUNDTRIP pass; tier 3 and 4 behaviour as specified | **Conditionally met:** T-TIER passes, and tier 3 (warnings) and tier 4 (refused) behave as specified. T-ROUNDTRIP passes with a stated difference. T-UPGRADE passes on x86-64; its ARM64 golden is unreviewed. | section 3.2 |
| G8 | macos-15 ARM64, 48 kHz, 128-sample blocks: heavy patch p99 ≤ 50 %; crossfade p99 ≤ 75 %; no unbounded growth in T-DENORM | **Failed:** heavy patch p99 **61.2 %** (average 24.7 %, maximum 147.6 %); crossfade p99 **100.6 %** (average 39.9 %). Growth: 0 audio-thread allocations after warm-up; a long resident-memory trace was not run. Measured on a virtual 3-thread runner, not an M1 MacBook Air; that is a caveat, not an excuse. | `docs/UB_REPORT.md` F49; `docs/P9_COMPLETION.md` |
| G9 | Peak memory per engine recorded; ≤ 128 MiB (provisional ceiling) | **Failed:** recorded; macOS 143.3 MiB, Linux 145.4–154.6 MiB. The cause is upstream's per-voice preallocation (heap peak 139.5 MiB: oscillators 53.2 MiB, comb filters 34.0 MiB). The ceiling was not relaxed; whether it is acceptable is the owner's decision (open question 4). | `docs/UB_REPORT.md` F48 |
| G10 | Provenance and licences complete; no factory content; no trademarked names in product strings | **Met** | `SOURCE_PROVENANCE.md`, `THIRD_PARTY_LICENSES.md`; `check_allowlist.py` blocks unexpected files; targets and binaries are named `vcompat_*`, `compat-render` and `vcompat-preset`. The help text mentions the `.vital` file extension only. Upstream's own namespace and file-type strings remain inside the vendored code. | `SOURCE_PROVENANCE.md`; `tools/scripts/check_allowlist.py` |

**No-go conditions** (section 5.3), checked one by one:

| Condition | Found? | Evidence |
|---|---|---|
| An audio-thread allocation that cannot be removed | **No**: 0 after warm-up, and 0 during warm-up | T-ALLOC |
| An ODR or link conflict with JUCE 8 | **No**, on Linux x86-64 and macOS ARM64 | T-JUCE8 audit |
| A fuzz crash in Vital code without a fix | **None found**, but the `fuzz_preset` run is incomplete (6.4 %) | T-FUZZ |
| Unexplained non-determinism | **No**. Without `--deterministic`, presets that use randomness differ between runs, as in Vital; with it, every render repeats exactly. | T-DET |
| A tier-1 parity failure without an explanation | **No**: the one failure (`normalize`) is explained (F35) | T-PARITY |

**Summary:** no no-go condition was found. Four gates are not fully met: G1 (one macOS sub-check
untested), G2 (fuzz count), G5 (one explained fixture), G8 and G9 (performance and memory,
failed). G3, G4, G6 and G10 are met; G7 is conditionally met. Whether integration should
start is the owner's decision. M1 performance inside a real host (Ableton) is a separate
check that has not been made.

## 5. Final deliverables checklist (section 9)

| Item | Status | Evidence |
|---|---|---|
| Private repository with `AGENTS.md`, `README.md`, `LICENSE` (AGPL-3.0), `PROGRESS.md` | **Done, with a deviation: the repository is public**, not private. The owner has been told several times; visibility was not changed (that is the owner's decision). | repository root |
| `third_party/vital/` with the 188-file closure, nlohmann JSON 3.1.2, KISS FFT; `MANIFEST.tsv`; `UPSTREAM.txt`; upstream `LICENSE` | **Done** | `third_party/vital/` |
| Patch series `0001`–`0004` (+ `0005+`), each documented; `verify_upstream.sh` passes | **Done**: patches 0001–0007 | `third_party/vital/patches/`; `docs/DESIGN.md` |
| JUCE stand-in in a private namespace; ARM64 FPCR denormal handling; surface documented | **Done** | `compat/shim/`; `docs/DESIGN.md`; T-DENORM on ARM64 |
| `vcompat_core`: reader, validator, version classifier, upgrader, normalizer, engine builder, exporter, import report | **Done** | `src/core/`; P3, P6 |
| MIDI adapter mirroring upstream's MIDI handling (non-MPE), timed per 128-sample chunk | **Done** | `src/core/midi_adapter.h`; T-MIDI |
| `EngineHost`: builder thread, pending/live/fading slots, retire queue, crossfade, note continuity, numeric-edit queue | **Done** | `include/vcompat/engine_host.h`; P4 |
| `compat-render` command-line renderer | **Done** | P4; macOS package (section 7) |
| Fixture generator and all fixtures, with SHA-256 values | **Done** | `tests/fixtures/`, `SHA256SUMS`; `fixture_reproducibility` |
| Test suites for every ID in 5.1, wired to CTest labels | **Done, with a deviation:** every ID has tests (section 3), but CTest labels group them by kind and milestone (`unit`, `integration`, `stress`, `juce8`, `bench`, `p4`…`p9`), not by test ID. Section 3 maps each ID to its CTest names. | `tests/CMakeLists.txt` |
| `reference/`: REF-A and REF-B builds (test-only); `tools/parity/compare.py` | **Done** | `reference/README.md`; P8 |
| `linux.yml` (automatic); `macos-arm64.yml` and `parity.yml` (manual) | **Done, with a gap:** both manual workflows exist. `macos-arm64.yml` ran once with owner approval. **`parity.yml` was never run on GitHub** (GitHub needs the file on `main`; every step ran locally). | `.github/workflows/` |
| `docs/DESIGN.md`, `docs/UB_REPORT.md`, `docs/PARITY_REPORT.md`, `docs/RESULTS.md` | **Done** (this file) | `docs/` |
| `SOURCE_PROVENANCE.md` and `THIRD_PARTY_LICENSES.md` complete | **Done** | repository root |
| Go/no-go table filled in with evidence links | **Done** (section 4) | this file |
| Results pull request for independent review; owner informed; work stopped | **Done**: the existing draft pull request [#1](https://github.com/thomashendrickson05-cyber/dub-compat-poc/pull/1) is retitled "Proof-of-concept results for independent review". It stays a draft and is **not merged**. | pull request #1 |

**Evidence rules (section 5.2), honestly:**

- "Each test writes machine-readable results (JUnit XML or JSON) that CI uploads": **partly
  met.** CI uploads JSON for the engine-state dumps, the benchmark (`bench.json`), the
  runtime comparison, T-ARCH and the parity results. For the other tests it uploads plain
  CTest logs, not JUnit XML (finding F54).
- "PROGRESS.md links each run": met.
- "A test not run is reported as not run": met. The tests that were not run are listed in
  section 6.
- "Threshold changes recorded": met. The two T-DENORM method changes (P6) and the five P8
  method decisions are recorded with old value, new value and reason. No parity threshold
  was changed.

## 6. Open problems

None of these is hidden or marked as passed. Numbers 1–6 are the items the owner asked to be
kept visible.

1. **Full-engine fuzzing incomplete (P5).** `fuzz_preset` has 642,803 of the required
   10,000,000 executions, with 0 crashes. Do not substitute `fuzz_preset_read`. The
   procedure, commands and committed corpus to finish it on a dedicated machine are in
   `docs/FUZZ_PRESET_COMPLETION.md`.
2. **T-DENORM passes only under a changed rule (P6).** The rule was changed twice after
   seeing results; strict every-block compliance is not claimed, and single blocks above
   1.5× were measured.
3. **G8 (CPU) and G9 (memory) failed (P9).** Heavy-patch p99 61.2 % (limit 50 %), crossfade
   p99 100.6 % (limit 75 %), about 143 MiB per engine (provisional limit 128 MiB). Measured
   on GitHub's virtual M1 runner, not on the owner's MacBook Air and not inside Ableton.
   Lowering them would mean changing upstream's preallocation or voice handling, which is
   not approved.
4. **Retail Vital 1.5/1.6 accuracy unverified.** The 1.5/1.6 conversion rules are
   provisional (taken from SLOPPY's source). No retail Vital preset or render was used. The
   owner may supply presets made in retail Vital (open question 3).
5. **ARM64 reference parity and exact results outstanding.** REF-A was not built for ARM64,
   so the 155-of-156 bit-identical result holds for Linux x86-64 only. On ARM64 the engine
   was compared with itself on x86-64 (T-ARCH). The exact ARM64 goldens (`preset_load`,
   `preset_upgrade`, `fixture_reproducibility`) are unreviewed and report "skipped". 21 of
   24 P3 fixtures already match x86-64 exactly; 3 wavetable fixtures differ in a few last
   bits.
6. **Possible name clashes with DUB MACHINE (F32).** 20 upstream classes live in the global
   namespace. P10 made a read-only, source-level check of DUB MACHINE at `1670f0a` and of its
   portable DSP library built on Linux. It found no shared class name and no shared
   non-standard symbol (one shared standard-library template instance only, which is
   harmless). The JUCE plug-in layer and a combined plug-in link were **not** checked, so the
   check must be repeated on the integrated build.
7. `shim_no_file_access` is untested on macOS (no `strace`).
8. `parity.yml` was never run on GitHub; its steps ran locally only.
9. Tests that write no JUnit XML (F54); see section 5.
10. ARM64 runs not repeated: the 1,000-load TSan stress test, a leak check on macOS, and a long
    resident-memory trace (G8 growth clause).
11. Vital 1.0.6 behaviours kept on purpose for accuracy: the all-notes-off quirk, the ±2.1
    output limit, the silent vocal-tract stub (F36) and the Formant model ignoring the cutoff
    (F37).
12. Without `--deterministic`, presets that use randomness sound different on every load,
    as in Vital. Deterministic mode makes our engine repeatable; it does not reproduce
    Vital's own random values.
13. GCC builds give processor-dependent results (F22; root cause F46, approximate
    reciprocals). Clang builds are unaffected. The exact-golden test keeps a list of the
    processor models it has observed. In P10 a GitHub runner with a new model (Xeon Platinum
    8370C) failed `preset_load` for one fixture: its state was byte-identical to the reviewed
    Intel golden, and the P3 reference gave the same state on that runner. The model was
    added to the list; no golden or tolerance changed. Any new runner model can fail the
    same way until it is observed.
14. The repository is public, not private (owner's decision).
15. Plug-in state size limits, AU state sizes in Ableton and Logic, and M1 performance inside
    a real host are untested. They belong to integration, which is not approved.

## 7. Downloadable macOS ARM64 renderer (preserved)

| Item | Value |
|---|---|
| Artifact | `compat-render-macos-arm64` of macOS run [50970839807](https://github.com/thomashendrickson05-cyber/dub-compat-poc/actions/runs/50970839807) (commit `8e2e1b7`) |
| Expires | **2027-03-22** (GitHub's retention limit; it cannot be extended from here). **Download a copy before that date** to keep it. |
| Contents | `compat-render-macos-arm64-8e2e1b7.zip`, SHA-256 `4578d85f2872011554f95eb7de45192fceea3bbb9f1641c0943868f0f7ba2f4b`: `compat-render`, `vcompat-preset`, `README.txt`, `LICENSE`, `THIRD_PARTY_LICENSES.md`, `SOURCE_PROVENANCE.md`, `COMMIT.txt` and the full source tarball |
| Requirements | macOS 13.3 or later on an M1 or newer Mac. Ad-hoc signed and **not notarized**; `README.txt` explains the one-time Terminal step. |
| How it was checked | The packaged renderer was run in the same job, and its render was identical to the tested build. |
| Rebuilding | A new manual run of `macos-arm64.yml` needs the owner's approval. It builds the branch it is started on; `COMMIT.txt` and the SHA-256 identify the build. The packaging steps are the `package` step of `.github/workflows/macos-arm64.yml`; the README shipped in the package is `packaging/macos/README.txt`. |

Private presets and their renders must stay on the owner's Mac. Never commit them.

## 8. Independent-review checklist

A reviewer can tick these without access to the private specification.

**Repository and provenance**

- [ ] `tools/scripts/verify_upstream.sh` passes on a fresh clone (199 manifest rows, 7 patches).
- [ ] `third_party/vital/pristine/` is untouched since P1 (`git log -- third_party/vital/pristine`),
      and its blob hashes match upstream `636ca0ef517a4db087a6a08a6a8a5e704e21f836` (the verifier checks this).
- [ ] `python3 tools/scripts/check_allowlist.py` and `python3 tools/scripts/check_build_isolation.py` pass.
- [ ] No factory presets, wavetables, samples, skins, fonts or icons are committed (`git ls-files`).
- [ ] No "Vital", "Vital Audio", "Tytel" or "Matt Tytel" in target, library, binary or product names.
- [ ] New files carry an SPDX line; adapted code keeps its notice (`SOURCE_PROVENANCE.md`).

**Builds and tests**

- [ ] Linux CI on the final commit is green (both runs; 12 jobs each).
- [ ] Local build: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build && ctest --test-dir build` (expect 49 tests; check which are skipped and why).
- [ ] The macOS run 50970839807 log matches `docs/evidence/p9/macos-arm64-run-50970839807.log`.
- [ ] Exact-golden tests report "skipped" on ARM64, never "passed".

**Claims to check against evidence**

- [ ] REF-A 155 of 156 bit-identical: regenerate `docs/PARITY_REPORT.md` from `tests/data/parity/` with `tools/parity/make_report.py` (byte-identical) and, if possible, rebuild REF-A with `reference/prepare_refa.sh`.
- [ ] The `normalize` failure: REF-A and REF-B crash on it (F35).
- [ ] The F36 and F37 Formant explanations against the public 1.0.6 source.
- [ ] `fuzz_preset` count is 642,803 in `docs/evidence/` and is reported as not met everywhere.
- [ ] T-DENORM: the two rule changes are recorded with old rule, new rule and reason (`docs/P6_COMPLETION.md`).
- [ ] G8 and G9 numbers in F48 and F49 match the macOS log.
- [ ] T-ARCH residuals above −60 dBFS: the mechanisms F43–F46 account for the pattern (spot-check a few fixtures).
- [ ] No statement claims retail Vital, Vital 1.5+, macOS REF-A parity, or universal compatibility.

**Real-time and threading design**

- [ ] `EngineHost::process` contains no lock, allocation, file access or engine destruction (read `src/core/engine/`).
- [ ] The retire queue, pending-engine replacement and saturation behaviour match `docs/DESIGN.md`.
- [ ] The floating-point register is saved and restored around processing (T-DENORM register checks).

**Restrictions**

- [ ] The pull request is a draft and not merged; no force-push in the branch history.
- [ ] `main` differs from its initial state only by `99056af` (the owner-approved workflow file).
- [ ] No macOS workflow has an automatic trigger.
- [ ] DUB MACHINE was not modified (its repository is private; the owner can confirm no commits, branches, issues, pull requests or workflow runs were made by this project).

## 9. Where integration stands

Integration with DUB MACHINE has **not** started and is not approved. In P10 the owner asked
for a read-only inspection of DUB MACHINE and a proposed integration plan. Because DUB
MACHINE is private, that plan was delivered to the owner privately and is **not** in this
public repository. Nothing in DUB MACHINE was changed.
