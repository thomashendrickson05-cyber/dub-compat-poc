# Development handoff (for Codex or any other coding agent)

## Active state: final engine candidate on `candidate/final-engine` (2026-12-27)

**Read this section first.** The sections below describe earlier revisions and stay true for them.

- **The pin is still `772999756b674457d71c97e22f2e286ca4fb35e5`.** Nobody changes it without the owner's approval.
- **Final candidate revision: `a28b8ee2d653bf24c3f501b1b025040f20403e25`.** Everything after it on the branch is tests' time limits, tools, the
  macOS workflow, documents and evidence: `git diff a28b8ee -- src include third_party cmake CMakeLists.txt` is empty.
- It contains five improvements the owner approved on 2026-12-26 and 2026-12-27: patches 0008 (copy unchanged waves), 0009 (memory for cyclic
  modulation before playing), 0010 (Codex's compact delay buffers), a change of preset that fades the old engine out before the new one fades in, and
  the repair for very short notes at a change of preset (both in `EngineHost`, `MidiAdapter`, `chunk_scheduler.h`; no vendored file).
- The candidate before the repair is kept: branch `candidate/final-engine-checkpoint-1` (engine code `3af24b9`).
- Results and limits: `docs/FINAL_CANDIDATE.md`; design: `docs/DESIGN.md` section 19; raw results: `docs/evidence/final-candidate/`.
- **State: finished on Linux, one macOS run done, not adopted.** Run 52177824930: suites and memory checks pass; the thread check got no machine; 2 of 373 presets differ from `7729997` by rounding, 140 dB down (cause proven), which fails the
  written rule; the heavy sound of G8 is not settled. G8 and G9 stay failed.
- **The owner accepted the rounding difference on 2026-12-28 as one narrow exception** (`docs/FINAL_CANDIDATE.md`); the comparison tools stay strict. No further macOS run without approval. `macos-arm64.yml` was used for the run (started by hand only) and also builds `7729997` on
  the same Mac and compares sound, speed and memory; what decides is in `docs/APPLE_SILICON_PLAN.md`. Then a listening test, the decision to adopt
  the revision, then T-FUZZ. **Nobody starts the 10,000,000 executions before the owner has approved the final revision.** Runs on any other code do
  not count (47,685 exist for the pin; none for this one).
- **For the fuzz test:** run a part of it with `-DVCOMPAT_VERIFY_WAVE_REUSE=ON`. That build calculates every
  copied wave again and aborts at a difference, so a mistake in patch 0008 becomes a crash that the fuzzer finds.
  It is slower: use it for a part, not for all of the runs.
- **To repeat the comparison:** build `compat-render` from both revisions, then
  `python3 -I tools/identity/compare_presets.py OLD NEW tests/fixtures EMPTY_FOLDER 200`,
  `python3 -I tools/identity/moving_sounds.py OLD NEW tests/fixtures EMPTY_FOLDER 300 SEED` and
  `python3 -I tools/identity/after_change.py` (its head says how).
- **If later work changes `EngineHost`, `MidiAdapter` or `chunk_scheduler.h`:** run `host_midi_mock`,
  `host_changeover`, `host_changenotes`, `host_crossfade` and `tools/stress`, and all of the comparison above.
- The three branches it was made from are untouched: `candidate/engine-performance-rt-safety` (`1c723f9`),
  `candidate/g9-compact-rings` (`012d234`), `validation/g9-independent` (`842f51b`).
- **Not approved:** adopting the candidate, any macOS run, any external fuzz job, merging pull
  request #1 or this branch, force-pushing, anything on `main`.

## Before: independent G9 follow-up (Codex)

See `docs/G9_FOLLOWUP.md` and `docs/evidence/g9-followup/`. Its result is part of the candidate above.

## Before: engine candidate on `candidate/engine-performance-rt-safety` (2026-12-26)

- **The pin is still `772999756b674457d71c97e22f2e286ca4fb35e5`.** Nobody changes it without the
  owner's approval.
- **Claude Code** prepared patches 0008 (copy unchanged waves) and 0009 (prepare voices before
  playing) on this branch. Tested code: `7591941`; later commits are documents and evidence.
  Everything about it: `docs/CANDIDATE_0008_0009.md`. State: finished on Linux, waiting for the
  owner's decision.
- **Codex** investigates the engine's memory (G9) and prepares the final fuzz test (T-FUZZ) on its
  own branch. **Nobody starts the 10,000,000 executions** before the owner has approved the final
  revision. Runs on any earlier code do not count.
- **For the fuzz test:** run a part of it with `-DVCOMPAT_VERIFY_WAVE_REUSE=ON`. That build
  calculates every copied wave again and aborts at a difference, so a mistake in patch 0008 becomes a
  crash that the fuzzer finds. It is slower: use it for a part, not for all of the runs.
- **The memory candidate is finished** (`candidate/g9-compact-rings`, `012d234`) and was tested
  together with this one in a scratch copy: no overlap in code, bit-identical, 125.2 MiB. See the
  end of `docs/CANDIDATE_0008_0009.md`. A joined branch needs the owner's approval.
- **If later work changes `SynthOscillator`, `FilterModule`, `ProcessorRouter` or the builder**
  (0008 and 0009 change the first and third and call into the builder), join the two on one
  branch and repeat: the full suite, the suite with the self-check, both tools in `tools/identity`
  against the pinned revision, and `tests/bench/bench_situations.cpp`.
- To repeat the comparison: build `compat-render` from both revisions, then
  `python3 -I tools/identity/compare_presets.py OLD NEW tests/fixtures EMPTY_FOLDER 200` and
  `python3 -I tools/identity/moving_sounds.py OLD NEW tests/fixtures EMPTY_FOLDER 300 SEED`.
- **A trial, not part of the candidate:** changing presets without two engines running at once
  (`docs/evidence/candidate-0008-0009/trial-fade-one-after-the-other.patch`, `EngineHost` only). It
  would lower the G8 change-of-preset load by about a third. Do not apply it without the owner's
  approval. (Approved on 2026-12-26 for the final candidate, where it was written anew.)
- **Not approved:** adopting the candidate, any macOS run, any external fuzz job, merging pull
  request #1 or this branch, force-pushing, anything on `main`.

## Active state — P10 accepted; integration I0 and I1 authorized (work is in DUB MACHINE)

- 2026-12-22: the owner **accepted P10 within its documented scope**, approved the integration
  plan and authorized **integration milestones I0 and I1 only**. I1 is a separate experimental
  plug-in in the **private** DUB MACHINE repository (commit `c7c8307` on its own branch), which
  pins this repository at **`772999756b674457d71c97e22f2e286ca4fb35e5`** (FetchContent, commit
  and clean tree verified). The I1 record, its handoff for the next agent (`CODEX_HANDOFF.md`),
  the integration plan and the private research specification are all in DUB MACHINE, never
  here. Development continues there (in Codex) from that handoff.
- **Nothing in this repository's code changed for I1.** Only `AGENTS.md`, this file and
  `PROGRESS.md` record the approval. The engine at `7729997` is what the plug-in uses.
- I1 used this engine's API only (`EngineHost`, the loader and `ImportReport`, the project
  fixtures for its tests, `compat-render` as its bit-identity reference, `verify_upstream.sh`).
  Engine changes requested by later integration milestones must be made **here**, under this
  file's and `AGENTS.md`'s rules, after the owner's approval, and then re-pinned there.
- **Every P5–P10 open item stays open** (owner's I0 decision 9): `fuzz_preset` 642,803 of
  10,000,000; T-DENORM only under the changed rule; G8 and G9 failed (conditionally accepted
  for listening tests only, decision 8); ARM64 goldens unreviewed; no retail Vital 1.5+ claim;
  F32 open for the integrated plug-in (see `AGENTS.md`).
- DUB MACHINE's first authorized macOS run failed for reasons in DUB MACHINE's code and test
  script, which were fixed there. The second (owner-authorized 2026-12-23, DUB MACHINE commit
  `47e69e7`) passed: the experimental plug-in, using this engine at `7729997`, rendered
  bit-identically to this repository's `compat-render` on macOS ARM64 and passed `auval`; the
  plug-in is packaged there for the owner's listening test. The owner's acceptance is pending.
- **Not approved:** I2 or any later integration milestone, P11 or any later P-milestone, any
  further macOS run in either repository, merging pull request #1.

## Previous state — P10 done (results and stop); accepted within its scope 2026-12-22

- 2026-12-22: the owner **conditionally accepted P9** (final commit
  `a64211c5ddb7f49db03cb08681f77a4db46163ec`, CI green; G8 and G9 not met; ARM64 goldens
  unreviewed) and authorized **P10 only**: the specification's "results and stop" milestone,
  plus a **read-only** inspection of the private DUB MACHINE repository and a proposed
  integration plan.
- **Done in P10:**
  - `docs/RESULTS.md`: all 32 catalog tests with status (passed, conditionally accepted,
    failed, outstanding, untested) and evidence links; the go/no-go table; the no-go
    conditions; the final deliverables checklist; 15 open problems; the macOS renderer
    preservation notes; an independent-review checklist.
  - F32 updated with the read-only DUB MACHINE check (no shared name in its source or
    portable DSP library at `1670f0a`; still open for an integrated build). New F54: CI
    uploads logs and JSON, no JUnit XML.
  - Pull request #1 retitled "Proof-of-concept results for independent review" (still a
    draft, not merged).
  - The integration architecture and milestone plan were delivered to the owner
    **privately** (a file sent in the conversation), because DUB MACHINE is private. It is
    deliberately **not** in this repository. Ask the owner for it if you need it.
- **Gate summary:** no no-go condition found. G3, G4, G6, G10 met; G7 conditionally met; G1
  not met in full (macOS `shim_no_file_access` untested); G2 not met (`fuzz_preset`
  642,803 of 10M); G5 not met as written (`normalize`, explained); **G8 and G9 failed**.
- **Not approved:** integration, any change to DUB MACHINE (no commits, branches, issues,
  pull requests or workflow runs there), P11 or any later milestone, any new macOS run.
  Stop and wait for the owner.
- DUB MACHINE was cloned read-only into `/home/user/dub-machine` (push URL disabled) for the
  inspection; that clone is outside this repository and is not part of it. (For I1 the owner
  then authorized one branch there; see the active state above.)

## Previous state — P9 implemented (conditionally accepted 2026-12-22)

- 2026-12-22: the owner **accepted P8 within its documented scope** (final commit
  `eb12bebd64e66a71a45d7c4fbac1c114181bef60`) and authorized **P9 only**: native ARM64 for an
  M1 Mac, vDSP and KISS FFT compatibility, cross-platform comparisons, JUCE 8.0.6 on macOS,
  memory, stability and performance, and a downloadable ARM64 renderer. Manual macOS runs
  (`workflow_dispatch` only) are authorized **for P9 validation only**. **P10 and later are
  not approved.** Never merge, never force-push, never touch DUB MACHINE, never integrate,
  no private or third-party presets, no claim of exact compatibility with retail Vital 1.5+.
- **`main` has one owner-approved extra commit**, `99056af` (only the macOS workflow file),
  because GitHub dispatches a manual workflow only when its file is on the default branch.
  Dispatch with `ref` = `claude/festive-feynman-hlu4ua`; the branch's copy runs. No other
  change to `main` is approved. `60c36cd` merged `main` into the branch (strategy "ours",
  tree unchanged) to end the add/add conflict that had stopped pull-request runs. If you edit
  `macos-arm64.yml` on the branch again, the pull request stays mergeable (the merge is
  recorded), but **never** push the new copy to `main` without asking the owner.
- P9 is implemented. Checklist: `docs/P9_COMPLETION.md`. Findings F43–F53:
  `docs/UB_REPORT.md`. Design: `docs/DESIGN.md` §17. Log: `PROGRESS.md` (P9 entry).
  Evidence: `docs/evidence/p9/`.
- Carried forward unchanged: the P5 `fuzz_preset` count (642,803 of 10,000,000;
  **outstanding**), the P6 T-DENORM condition, F32.

### What P9 delivered

- **macOS 15 ARM64 (run 50970839807, `8e2e1b7`, all four jobs green):** native build with 0
  warnings in project code; T-JUCE8 (32 of 32 bit-identical, audit PASS); full suite 49 tests
  (45 passed, 4 skipped); ASan+UBSan and TSan with 0 reports; T-FFT vDSP (2,027 checks, error
  7.8e-9); T-DENORM on ARM64 (under the P6 rule; FPCR unchanged in 0 of 33,750 blocks); T-DET;
  T-NET (Accelerate, libc++, libSystem only; network denied at run time); T-BENCH; T-ARCH.
- **Linux ARM64 (Neoverse-N2) on every push:** GCC and Clang full suites, T-ARCH, T-BENCH,
  T-JUCE8 (GCC).
- **T-ARCH (report only, F47):** ARM64 differs from x86-64 below audibility in loudness for
  all but `osc_warp_3`/`osc_warp_6` (explained: F44, F45); the mechanisms are FMA contraction
  (F43), `toInt` rounding (F44), out-of-range conversion (F45) and x86 approximate reciprocals
  (F46, which is also the root cause of F22). On macOS, vDSP against KISS: every render
  within −92 dBFS.
- **Gates:** G1 met (macOS: `shim_no_file_access` not run, no `strace`); G6 met; **G8 not
  met** (heavy p99 61.2 %, crossfade p99 100.6 % on macos-15); **G9 not met** (143.3 MiB
  macOS, up to 154.6 MiB Linux; provisional 128 MiB). Not relaxed.
- **Downloadable renderer:** artifact `compat-render-macos-arm64` of run 50970839807
  (expires 2027-03-22); zip SHA-256 `4578d85f…2f4b`; not notarized; README with the
  Gatekeeper steps; licences and full source included.
- **One loader portability fix** (F51, `src/core/decimal_number.cpp`); no engine change.

### How to reproduce P9

- Linux ARM64: `linux.yml` runs on every push (jobs `gcc / ubuntu-24.04-arm`,
  `clang / ubuntu-24.04-arm`, `T-JUCE8 gcc / JUCE 8.0.6 / ubuntu-24.04-arm`).
- macOS: only with the owner's authorization, dispatch manually:

```bash
gh api -X POST repos/thomashendrickson05-cyber/dub-compat-poc/actions/workflows/macos-arm64.yml/dispatches -f ref=claude/festive-feynman-hlu4ua
```

- Read job logs with `gh api repos/thomashendrickson05-cyber/dub-compat-poc/actions/jobs/JOB_ID/logs`
  (artifact downloads may be blocked in a cloud container; the logs print every result).
- Local AArch64: cross toolchains in `cmake/toolchains/`; run under
  `qemu-aarch64 -L /usr/aarch64-linux-gnu` for renders only, never timing.
- Decimal table check: `python3 -I tools/scripts/check_decimal_table.py`.

### Known limitations carried forward

- ARM64 exact goldens are unreviewed: reported as skipped, never passed, until the owner
  reviews them (AGENTS.md P9 rule).
- REF-A was not built on ARM64; P8's parity results remain x86-64 Linux results.
- G8 and G9 are not met; any improvement means changing upstream DSP and must keep output
  bit-identical (outside P9).
- The renderer is not notarized; the owner's own M1 has not been measured.
- P5 `fuzz_preset` count outstanding; P6 T-DENORM condition; F32.

**Next steps:**
1. Wait for the owner's review of P9.
2. If asked, finish the `fuzz_preset` count with `docs/FUZZ_PRESET_COMPLETION.md`.
3. Do not start P10 or any later milestone, and do not run macOS workflows beyond P9
   validation, without approval.

## Previous state — P8 implemented (accepted within its documented scope 2026-12-22)

- 2026-12-22: the owner **accepted P7 within its documented scope** (final commit
  `bd80cd37feb269cb2b7aad4ebb75f1b49009f265`, GitHub Actions push run 50912158161 and pull
  request run 50912167479, all 9 jobs green in each) and authorized **P8 only**: reference
  parity (specification section 4.13, T-PARITY, the T-DSP rows, the second half of T-LOAD,
  REF-A and REF-B in a manual `parity.yml`). **P9 and later are not approved.** Never merge,
  never force-push, never run macOS workflows, never touch DUB MACHINE, no private or
  third-party presets.
- P8 is implemented. The final commit and its CI runs are recorded in `PROGRESS.md`
  ("P8 CI"). Checklist: `docs/P8_COMPLETION.md`. Report: `docs/PARITY_REPORT.md`.
  Findings F34–F41: `docs/UB_REPORT.md`. Design: `docs/DESIGN.md` §16.
- Carried forward unchanged: the P5 `fuzz_preset` count (642,803 of 10,000,000;
  **outstanding**, never mark it passed, `fuzz_preset_read` is no substitute), the P6
  T-DENORM condition (passes only under the rule changed twice after seeing results; never
  claim strict compliance), and the unverified DUB MACHINE namespace clashes (F32).

### What P8 delivered

- **REF-A extensions** (`reference/ref-render.cpp`): `--deterministic`/`--seed-base` (the
  same seed control as compat-render), `--frames`, `--dump` (engine state as JSON: every
  control, every modulation connection, SHA-256 of wavetable, LFO and sample data).
- **REF-B**: `reference/prepare_refb.sh DEST` clones sloppy-synth, checks out `4ad82b2`,
  verifies the root tree `097d0c1e…` and four subtree hashes, and builds `sloppy-render`
  unmodified (Ninja, Release, no audio devices). Test-only, outside the repository.
- **149 parity fixtures** generated by `tools/fixtures/make_fixtures.py` into
  `tests/fixtures/parity/` (manifest key `"parity"`; the P3 `"valid"` list is unchanged).
- **Comparison tools** in `tools/parity/`: `compare.py` (every section 4.13 metric, REF-B's
  writer stage, a BS.1770 self-test), `run_parity.py` (renders and compares every fixture,
  T-LOAD dumps, T-DSP rows), `make_report.py` (report, classification and the gate),
  `explained.json` (the recorded explanations), `report_header.md`, `requirements.txt`
  (exact pins).
- **`.github/workflows/parity.yml`**: `workflow_dispatch` only. It could not be run on
  GitHub: the dispatch API returns 404 because the file is not on the default branch (the
  PR must not be merged). All its steps were run locally.
- **Results**: 173 fixtures, 0 unexplained failures, 0 stale explanations. Tier 1: 155 of
  156 bit-identical to REF-A (`normalize` crashes upstream, F35). REF-B: 342 of 346 renders
  pass. T-DSP: 66 of 68 rows pass (F36, F37 explained). Tier 2/3 (17): REF-B pass.
- **No engine change**: nothing under `src/`, `include/`, `compat/`, `third_party/`.
- **One test fix** (F42): CI found `host_denorm`'s FP-register check reading MXCSR between
  two FP operations under Clang (1 of 33,750 blocks, push run 50937147386). The test now
  forces the timing arithmetic to finish first; the check is unchanged and prints the
  differing bits if it ever fails.

### How to reproduce P8

The full commands are at the end of the header of `docs/PARITY_REPORT.md` (REF-A, REF-B,
both engine builds, the Python environment, the run, the report and the gate). The run
takes about 9 minutes on 4 cores. Regenerate the report from the committed JSON without
rendering anything:

```bash
python3 -m venv /path/outside/venv && /path/outside/venv/bin/pip install -r tools/parity/requirements.txt
/path/outside/venv/bin/python -I tools/parity/make_report.py tests/data/parity \
  --explained tools/parity/explained.json --header tools/parity/report_header.md \
  --out docs/PARITY_REPORT.md --gate
```

If you change the fixtures, regenerate them with `make_fixtures.py`, re-run the comparison
into `tests/data/parity/`, and keep `explained.json` honest: the gate fails on an
unexplained failure **and** on an explanation whose check no longer fails. Never loosen a
threshold; record any calibration change in the report header (old, new, reason, whether
after seeing results).

### Known limitations carried forward

- REF-A is the public Vital 1.0.6 source built here, not the retail binary.
- Tier 2/3 conversions match REF-B (SLOPPY's rules), not real Vital 1.5/1.6.
- Seed-sensitive presets can only be matched sample for sample with seed control (F34).
- The shipped `kiss_fixed` FFT differs strongly from upstream's KISS branch for
  Inharmonic Stretch (F41); which FFT retail Vital uses per platform is unverified.
- Linux x86-64 only. macOS (vDSP), Apple Clang, ARM64 and Windows were not run (P9).
- GCC renders still depend on the processor model (F22; root cause open).
- P5 `fuzz_preset` count outstanding; P6 T-DENORM condition; F32.

**Next steps:**
1. Wait for the owner's review of P8.
2. If asked, finish the `fuzz_preset` count with `docs/FUZZ_PRESET_COMPLETION.md`.
3. Do not start P9 or any later milestone without approval.

## Previous state — P7 implemented (accepted within its documented scope 2026-12-22)


- 2026-12-21: the owner **conditionally accepted P6** (final commit
  `c3f730109eb6af5ba0617e70cbb1b55070c12dd0`, GitHub Actions push run 50750688326 and pull
  request run 50750695966, all 12 jobs green) and authorized **P7 only**: JUCE 8.0.6
  coexistence (T-JUCE8 on Linux: build, run and symbol audit; dependency and symbol
  isolation; fit with DUB MACHINE's architecture). **P8 and later are not approved.** Never
  merge, never force-push, never run macOS workflows, never touch DUB MACHINE, no GUI, no
  networking, no private or third-party presets.
- **P6 condition (keep stated):** T-DENORM passes only under the rule as recorded (median
  and 90th percentile of the per-block minimum of three renders, changed twice after seeing
  results); never claim strict compliance with the every-block wording. Local GCC, Clang and
  UBSan runs would fail that literal reading.
- **Outstanding P5 item:** `fuzz_preset` has 642,803 of the required 10,000,000 executions;
  never mark it passed, never substitute `fuzz_preset_read`; procedure in
  `docs/FUZZ_PRESET_COMPLETION.md`; keep `tests/fuzz/corpus/fuzz_preset/` and
  `docs/evidence/p5/` intact.
- P7 status and evidence: `docs/P7_COMPLETION.md`, the newest `PROGRESS.md` entry,
  `docs/DESIGN.md` §15 (deviations P7-1 to P7-5), `docs/UB_REPORT.md` F29–F33, logs in
  `docs/evidence/p7/`. The final commit and its CI runs are in `PROGRESS.md` ("CI").
- REF-A: re-run after the shim fix, still 8/8 bit-identical for one scripted MIDI sequence
  and one chord on two presets, Linux (`docs/evidence/p7/refa_null_midi-kissup.log`). This
  is **not** comprehensive sound parity (P8, unmeasured).

### What P7 delivered

| Part | Where | Evidence |
|---|---|---|
| Option `-DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON` (default OFF, needs tests and Ninja): FetchContent JUCE 8.0.6 at `51a8a6d7aeae7326956d747737ccf1575e61e209`, `GIT_SUBMODULES ""`, pin verified at configure | `cmake/Juce8.cmake`, `CMakeLists.txt` | CI prints the fetched HEAD |
| `juce8_coexistence`: one console app linking `juce_core`, `juce_audio_basics`, `juce_audio_processors`, `juce_audio_utils` and both compatibility libraries; a test-only `juce::AudioProcessor` (`CompatProcessor`) hosting `vcompat::EngineHost` the way a JUCE 8 plug-in would; `-Wl,--fatal-warnings` | `tests/juce8/CMakeLists.txt`, `coexistence.cpp`, `coexistence_names.cpp` | `juce8_selftest` (59 checks), `juce8_render` (32/32 bit-identical with `compat-render`) |
| Link and symbol audit: compile flags, link line, re-link, whole-archive probe with negative control, `juce::` count, overlap with JUCE (std-only, F31), allocator symbols, visibility and dynamic exports, global-namespace classes (F32), `scan_symbols.sh` | `tools/scripts/audit_juce8.py` | `juce8_audit` |
| T-SHIM reference vectors from real JUCE 8.0.6 (T-JUCE8 executable) and JUCE 6.0.5 (REF-A tree); the shim must equal 6.0.5 and may differ from 8.0.6 only where the JUCE versions differ | `tests/juce8/shim_vectors.cpp`, `reference/juce605-vectors.cpp`, `tests/juce_vectors/*.tsv`, `tests/unit/test_shim.cpp` | `shim_unit` (3,232 cases; 0 differences from 6.0.5; 6 listed 8.0.6 differences, F30) |
| Shim number parsing corrected to JUCE 6.0.5 (`getIntValue` = `atoi` semantics via `strtol`; `getDoubleValue` = port of `CharacterFunctions::readDoubleValue`, ISC) | `compat/shim/vcompat_shim.cpp` | F29; old shim's 11 differences in `docs/evidence/p7/test_shim-old-shim-c3f7301-vs-juce-vectors.log` |
| T-NET runtime half: `compat-render` under `unshare -rn`; `ldd` allowlist in `scan_symbols.sh` | `tests/build/check_no_network.sh` (`net_unshare`), `tools/scripts/scan_symbols.sh` | `net_unshare`, `symbol_scan` |
| `check_build_isolation.py` ignores the JUCE test's own objects in checks 1 and 2 (the audit covers them) and reads linker dependency files (CMake 3.31) as link inputs, checking them for JUCE objects | `tools/scripts/check_build_isolation.py` | `build_isolation` (F33) |
| CI job `juce8` (GCC Release, Clang Release, Clang RelWithDebInfo ASan+UBSan): `ctest -L juce8 -V`, then the full suite in the JUCE tree; the T-NET step lifts Ubuntu 24.04's AppArmor user-namespace restriction | `.github/workflows/linux.yml` | CI runs in `PROGRESS.md` |

Decisions to keep (reasons in DESIGN §15): static libraries with everything hidden, no
export macro (P7-1); `juce8_render` compares with the same tree's `compat-render` (P7-2);
MXCSR read directly because JUCE 8 made its FP-register accessors private (P7-3); the shim
follows JUCE 6.0.5, judged against both JUCE versions (P7-4); never edit the vector files
by hand, regenerate them with the commands in their headers (`reference/README.md` for
6.0.5); JUCE is test-only and never linked into a compatibility target.

### How to verify P7 from scratch

```bash
cmake -S . -B build-juce8 -G Ninja -DCMAKE_BUILD_TYPE=Release -DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON
cmake --build build-juce8
ctest --test-dir build-juce8 -L juce8 -V
ctest --test-dir build-juce8 -LE juce8 -j4
```

The JUCE build needs the X11, Xrandr, Xinerama, Xcursor, Xext, Xcomposite, freetype, fontconfig and
ALSA development packages on Linux (the list is in the `juce8` CI job), because
`juce_audio_utils` pulls in JUCE's GUI modules. To reuse a local JUCE checkout at the pin:
`-DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE` (configure still checks the commit).

### Known limitations carried forward

- Linux x86-64 only. macOS, Apple Clang, ARM64 (P9) and Windows not run.
- TSan was not run in the JUCE tree (the engine host's threads are covered by TSan in the
  main tree).
- DUB MACHINE's own symbols were not checked (F32 lists 20 upstream classes in the global
  namespace that could clash with a DUB MACHINE class of the same name).
- REF-A covered the P4 scope only at the end of P7; P8 then compared 173 fixtures (see above).
- GCC renders still depend on the processor model (F22; root cause open).
- P5 `fuzz_preset` count outstanding; P6 T-DENORM condition as stated above.

(P7 was accepted within its documented scope on 2026-12-22; P8 followed.)

### Test counts (P7)

46 tests in a normal build: the 45 of P6 plus `net_unshare` (CTest "skipped" where
unprivileged user namespaces are not allowed). A JUCE tree adds `juce8_selftest`,
`juce8_render` and `juce8_audit` (49).

## Previous state — P6 implemented (conditionally accepted 2026-12-21)


- 2026-12-21: the owner **conditionally accepted P5** (final commit
  `140134f7edf2f0320436d431c135ef7c7278f507`, all 12 GitHub Actions jobs green) and
  authorized **P6 only**: deterministic playback, random seed control and preset round-trip
  export (T-DET, T-ROUNDTRIP, T-MULTI including its deterministic clause, T-DENORM on x86).
  P7 and later are not approved. Work on `claude/festive-feynman-hlu4ua`; keep draft PR #1;
  never merge, never force-push, never run macOS workflows, never touch DUB MACHINE, no GUI,
  no networking, no private or third-party presets.
- **Outstanding P5 item (condition of the acceptance):** T-FUZZ `fuzz_preset` has 642,803 of
  the required 10,000,000 executions. Never mark it passed; never substitute the loader-only
  `fuzz_preset_read` count. The complete procedure for a dedicated machine (hardware
  estimate, exact build and run commands, resume, crash handling, documents to update) is
  `docs/FUZZ_PRESET_COMPLETION.md`. The committed corpus `tests/fuzz/corpus/fuzz_preset/`
  and the evidence in `docs/evidence/p5/` must stay intact.
- P6 status and evidence: `docs/P6_COMPLETION.md`, the newest `PROGRESS.md` entry,
  `docs/DESIGN.md` §14, `docs/UB_REPORT.md` F25–F28 and the F11/F15 follow-ups, logs in
  `docs/evidence/p6/`.
- Last code commit of P6: `51cb46e3ac4b87dbe81d00c72519c979657486cc` (all five local
  builds 45/45; GitHub Actions in `docs/P6_COMPLETION.md`). The commit after it changes
  only documentation and evidence logs; check its CI with
  `gh api repos/<owner>/<repo>/actions/runs?head_sha=...`.
- REF-A: still 8/8 bit-identical for one scripted MIDI sequence on Linux (`kiss_upstream`,
  random-free fixtures). This is **not** comprehensive sound parity (P8, unmeasured).
  Deterministic mode does not make random presets match upstream renders (DESIGN §14).

### What P6 delivered

| Part | Where | Evidence |
|---|---|---|
| Seed control: `resetSeedCounterForTesting`, `BuildOptions`/`EngineHost::Options` `deterministicSeeds` + `seedBase` (set under the builder lock right before construction; `RandomValues` pre-warmed) | `include/vcompat/preset.h`, `include/vcompat/engine_host.h`, `src/core/engine/builder.cpp` | `preset_roundtrip` (seed API), `render_det`, `host_multidet*` |
| Round-trip export: `exportPreset` (mirror of `LoadSave::stateToJson`, merged into the source document, exact PCM, actual sample data) | `src/core/engine/preset_writer.cpp`, `src/core/export_merge.*` | `preset_roundtrip` (T-ROUNDTRIP), `render_cli` |
| `compat-render --deterministic --seed-base --repeat --export` | `tools/compat-render/main.cpp` | `render_cli`, `render_det` |
| T-DET | `tests/render/render_tests.py` mode `det` | `render_det` |
| T-MULTI deterministic clause | `tests/host/test_engine_host.cpp` mode `multidet` | `host_multidet`, `host_multidet_small` (also under TSan) |
| T-DENORM (x86) | `tests/host/test_engine_host.cpp` mode `denorm` | `host_denorm` |
| Unknown-keys fixture | `tools/fixtures/make_fixtures.py` → `tests/fixtures/roundtrip/unknown_keys.vital` | `fixture_reproducibility` |

Decisions to keep (reasons in DESIGN §14): exact PCM inverse instead of upstream's
truncating save (F25); the sample's own data instead of the guard-offset serialization
(F11); a source `line_mapping` is always written; exports are labelled 1.0.6 and keep
retail-only keys verbatim; `--deterministic --seed-base 0` deliberately differs from a fresh
process without the flag (pre-warmed `RandomValues`); T-DENORM measures thread CPU time and
requires the median and p90 of the last 10 s (p99 was the first rule; changed after the
first runs because of timer-interrupt blocks, F26), applied to the per-block minimum of
three bit-identical renders (one render was the first method; changed after the local
UBSan suite on `0458498` failed with machine interference, log kept in
`docs/evidence/p6/`). The maximum per-block ratio is reported, not required: on this VM it
exceeds 1.5 x in some builds; on the GitHub runners it stayed below 1.11 x (see
`docs/P6_COMPLETION.md`).

Two bugs in the new test code were found by the CI sanitizer jobs and fixed: a
use-after-free in `test_roundtrip` (ASan, F27, fixed in `4f1cc0b`) and a data race from
worker threads calling `CHECK()` in `multidet` (TSan, F28, seen on `eb7e363` and `4f1cc0b`,
fixed in `0458498`). Keep `CHECK()` on the main
thread in multi-threaded tests (the counter is a plain global).

**Next steps:**
1. Wait for the owner's review of P6.
2. If asked, finish the `fuzz_preset` count with `docs/FUZZ_PRESET_COMPLETION.md`.
3. Do not start P7 or any later milestone without approval.

### Test counts (P6)

45 tests in a normal build: the 40 of P5 plus `preset_roundtrip`, `render_det`,
`host_multidet`, `host_multidet_small` and `host_denorm`. `host_denorm` is RUN_SERIAL and
returns 77 (CTest "skipped") on non-x86 machines.

## Previous state — P5 (conditionally accepted 2026-12-21; `fuzz_preset` count outstanding)

- Owner accepted P4 at `1fa77c011fe8c969f4687272b7cc576f257edcb2` (GitHub Actions
  green) on 2026-12-21 and authorized **P5 only**: sanitizers and fuzzing (T-ASAN,
  T-UBSAN with upstream code included, T-TSAN, T-FUZZ, `docs/UB_REPORT.md`). P6 and
  later are not approved. Work on `claude/festive-feynman-hlu4ua`; keep draft PR #1;
  never merge, never force-push, never run macOS workflows, never touch DUB MACHINE,
  no GUI, no networking, no private or third-party presets.
- P5 status and evidence: `docs/P5_COMPLETION.md` and the newest `PROGRESS.md` entry.
- CI-verified commits: `1644fe4` (all 12 jobs green) and `1599900` (corpus update; all
  jobs green, one fuzz-smoke job re-run after a runner `apt-get` 403). Later commits are
  documentation only; check their CI with
  `gh api repos/<owner>/<repo>/actions/runs?head_sha=...`.
- T-FUZZ: `fuzz_base64_lfo` 10,000,000 executions (met); `fuzz_preset` 642,803 (NOT
  met); supplementary `fuzz_preset_read` 10,129,556 (does not substitute).
- The private specification must never be committed. If you do not have it, ask the
  owner; do not invent pass rules. What P4/P5 need is paraphrased in
  `docs/P4_AUDIT.md`, `docs/P4_COMPLETION.md`, `docs/P5_COMPLETION.md` and `docs/DESIGN.md`.
- REF-A: 8/8 bit-identical for one scripted MIDI sequence on Linux (`kiss_upstream`).
  This is **not** comprehensive sound parity, which is P8 and unmeasured.

### What P5 delivered

| Part | Where | Evidence |
|---|---|---|
| Sanitizer builds with upstream code instrumented (T-ASAN, T-UBSAN, T-TSAN), all 40 tests | `cmake/Sanitizers.cmake`, CI job `sanitizers` | `docs/evidence/p5/ctest-*-p5.log` |
| T-MULTI (four hosts) and two-thread wavetable builds; concurrent FFT test | `tests/host/test_engine_host.cpp` (`multi`, `loaders`), `tests/unit/test_fft_patch.cpp` | `tsan-*.log`, `gcc-multi_4_100_all.log` |
| F19 fix: request ids queued in order | `src/core/engine/engine_host.cpp` `requestLoad` | T-MULTI |
| Fuzz targets, replay tests, seeds, dictionary, corpus | `tests/fuzz/`, `-DVCOMPAT_BUILD_FUZZERS=ON`, CI job `fuzz-smoke` | `fuzz_*.log` |
| Findings F18–F24 and a status index of all findings | `docs/UB_REPORT.md` | — |

**Open P5 item:** `fuzz_preset` reached 642,803 of the 10,000,000 executions the
specification requires (0 crashes). Finishing it needs about 28 hours on 4 cores; see
`docs/P5_COMPLETION.md` "What remains". Do not describe T-FUZZ as passed for that target
until a real run reaches the count.

**Next steps (historical, superseded by the P6 section above):** the owner reviewed P5,
accepted it conditionally and approved P6; the `fuzz_preset` count remains to be finished
(`docs/FUZZ_PRESET_COMPLETION.md`).

**If a GitHub runner fails `preset_load` (GCC):**
- read the `RUNTIME_COMPARISON` line in the job log;
- add the CPU model to `tests/CMakeLists.txt` only if the P3 reference and current builds
  are equal and match an existing reviewed golden (F22).

**If a sanitizer build fails `preset_load`:** compare against F18, add an exact reviewed
profile only with the same evidence, and never add a tolerance.

### What P4 delivered

| Part | Where | Evidence |
|---|---|---|
| Engine host (builder thread, atomic pending slot, 10 ms equal-power crossfade, SPSC retire queue with saturation handling, epochs, FP restore, control queue) | `include/vcompat/engine_host.h`, `src/core/engine/engine_host.cpp` | `host_*` tests |
| MIDI adapter (upstream `MidiManager` mappings, template for mocks) and SMF parser | `src/core/midi_adapter.h`, `src/core/midi_file.cpp` | `host_midi_mock`, `render_midi`, `render_formats` |
| `compat-render` (float32 WAV, JSON report, strict CLI, P6 options reserved) | `tools/compat-render/main.cpp` | `render_fixtures`, `render_cli` |
| Patch 0007 (decimator stages prepared before publication) | `third_party/vital/patches/` | T-ALLOC warm-up 0 |
| REF-A test-only reference and T-MIDI null test | `reference/`, `tests/reference/refa_null.py` | 8/8 bit-identical (opt-in test) |
| Demonstrations generator | `tools/demos/make_demos.py` | audio delivered as a ZIP outside the repo |

### How to verify from scratch

```bash
tools/scripts/verify_upstream.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
ctest --test-dir build --output-on-failure           # 34 tests
CC=clang CXX=clang++ cmake -S . -B build-clang -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-clang && ctest --test-dir build-clang
CC=clang CXX=clang++ cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DVCOMPAT_SANITIZE="address;undefined"
CC=clang CXX=clang++ cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DVCOMPAT_SANITIZE=thread
build-tsan/tests/test_engine_host rapid tests/fixtures 1000 small   # about 40-60 min
```

Expected exceptions under ASan (not sanitizer findings): `preset_load` (two exact
wavetable golden hashes are compiler/flag-profile specific, excluded from sanitizer runs
since P3) and `shim_no_file_access` (LeakSanitizer cannot run under strace; passes with
`ASAN_OPTIONS=detect_leaks=0`). Under TSan, allocation counting is unavailable and
reported as "not measured". REF-A: `reference/README.md`.

### Known limitations carried forward (not P4 defects)

- GCC 13 `preset_load` goldens are selected by exact CPU model (`tests/CMakeLists.txt`).
  A GitHub runner with an unlisted model can fail `wavetable_modifiers` even though the
  code is unchanged; the final P4 CI met this with "INTEL(R) XEON(R) PLATINUM 8573C" and
  the model was added after the workflow's same-runner comparison showed P3 and P4
  identical (`docs/evidence/p4/ci-runtime-comparison-8573C.json`). If it recurs: read the
  `RUNTIME_COMPARISON` line in the gcc job log; add the model only if `old_equals_new` is
  true and the state equals an existing reviewed golden. Never edit goldens or add tolerance.
- Random-phase / random-modulation presets differ between processes (seed counter):
  resolved in P6 by `--deterministic` (default behaviour stays upstream's).
- No macOS / vDSP / ARM64 / Windows run (macOS workflows are forbidden without approval).
- REF-A covers only random-free fixtures and the T-MIDI script; full parity is P8.
- CC121/CC123 release all channels, as upstream does (bug-compatible, DESIGN 12).
- Multi-instance hosts (T-MULTI) and the general sanitizer programme are later work.

### Next steps (only after the owner approves them)

1. Address any owner/auditor review findings on P4 (allowed: they are P4 work).
2. Otherwise wait. P5 must not start without explicit approval.

## Historical P3 completion state — accepted by owner

The original Claude handoff below is historical; sections 6–7 describing unbuilt
work are superseded by this section and the newest PROGRESS.md entry.

Resumed completion review preserved the clean `c0d686c` checkout and independently
confirmed both final Linux runs, all four jobs / 22 tests each. A small P3
follow-up now reports upstream mono sample truncation, with focused GCC/Clang /
ASan/UBSan proof. Existing fixture/golden data is unchanged. See
`docs/P3_COMPLETION.md` and the newest PROGRESS.md entry. Exact GCC goldens now include the identified Intel 6975P-C runtime profile;
a same-machine build of c0d686c and the current engine showed zero raw-sample
differences. Evidence is in docs/evidence/p3/ci-runtime-comparison.json.
The previous usage
interruption prevented the PR description/final report from being delivered;
those are the remaining administrative closeout steps.

Takeover was verified at `a0f5bf5614de6df5d6e703fcefbd4b0bfc7b2a93` on
`claude/festive-feynman-hlu4ua`, existing draft PR #1. Continuation checkpoints:
`59b69a073e6677b4618fda8862765c5ea467a586` (pipeline/fixtures),
`16a0b468b75cf916a997303d62142ccec63e3dd7` (safe boundary/UB patch),
`652f7d4d50d8f32dc41423df47196c03d6182341` (evidence/CI diagnostics).
Use `git log` / PR checks for the final profile/documentation commit and CI status.

Implemented: public opaque library, safe parser/validator/classifier/normalizer,
strict Base64/SHA-256, private engine catalog/DOM bridge/legacy upgrader/builder,
canonical actual-state dumps, default document, bounded finite rendering and CLI.
24 original valid fixtures cover all ten wavetable component types; 82 malformed
fixtures and 20 extra boundary cases are tested. Goldens are exact per compiler
and tested Linux profile; normal tests never rewrite them. Original documents and
unsupported fields are retained, with structured correction/approximation reports.

Verification: clean local GCC and Clang **22/22** tests each. Applicable ASan/UBSan
**8/8**, including all valid renders and malformed rejections, with upstream fully
instrumented. The initial sanitizer failures were fixed, not suppressed: raw
out-of-line safe finite scans, plus upstream optional-pointer patch 0006. Pristine
files unchanged; six patches reproduce the working copy. See `docs/evidence/p3/`.

CI initially exposed GCC 13 warnings (fixed) and two Ubuntu wavetable hash
variants. Independent raw-frame hash checks and complete canonical state SHA-256
checks produced reviewed Ubuntu overrides; all other state fields match. Latest
Linux CI remains visible through PR #1 and Actions; no macOS workflow is present.

Local builds: `build-gcc`, `build-clang`, `build-sanitize`. Activate tools with
`source /workspace/.vcompat-tools/activate.sh`; the published environment had not
retained the former install, so tools were restored locally without sudo.

Audit items 3/4/5/8 are complete for the P3 entry points. Retail 1.5/1.6 conversion
rules remain explicitly provisional. Sound reproduction has NOT been verified.
Remaining issues: allocation/swap host, concurrency/TSan, deterministic seeds,
sample serializer guard offset, legacy unsupported formats, stubs, vDSP/KISS and
architecture comparisons. These are detailed in DESIGN.md and UB_REPORT.md.

At this historical P3 closeout, P4 required separate owner approval and the full
original milestone specification. Approval has now arrived (active state above);
the full original specification has not. Other standing restrictions still apply.

Written 2026-12-19, at the end of the Claude Code session that produced P0-P2 and the
unfinished start of P3. It is meant to be enough to continue **without** that
conversation. Read it together with `AGENTS.md` (binding rules), `PROGRESS.md` (log with
real command output), `docs/DESIGN.md`, `docs/UB_REPORT.md` and `SOURCE_PROVENANCE.md`.

Contents:

1. Project in one paragraph
2. Restrictions (binding, do not relax)
3. Repository, branch, pull request, commits
4. Completed work (P0, P1, P2, audit items 1-2)
5. P3: specification and the design decided so far
6. P3: exact state of the unfinished work
7. Exact next steps, in order
8. How to build and test
9. Outstanding issues and open questions for the owner
10. Remaining milestones
11. Where facts came from (and what is unverified)

---

## 1. Project in one paragraph

`dub-compat-poc` is an isolated proof of concept: a JUCE-free "compatibility engine",
built from the Vital 1.0.6 synthesis engine (GPL-3.0-or-later), that will later let the
owner's synth **DUB MACHINE** play imported `.vital` presets accurately. It is not a
separate synth product. The owner is a programming beginner: explain results in plain
language, report honestly, never overstate.

## 2. Restrictions (binding, do not relax)

From the owner's instructions (verbatim where quoted) and `AGENTS.md`:

- "Do not modify the original `dub-machine` repository."
- "Do not integrate the compatibility engine into DUB MACHINE."
- "Do not import proprietary presets, artwork, branding, networking or authentication
  components."
- "Do not trigger macOS GitHub Actions workflows." Any future macOS workflow must be
  `on: workflow_dispatch` only and must not be run without the owner's approval.
- "Do not begin additional milestones without my approval." **Approved: P0, P1, P2
  (conditionally accepted after an independent audit) and P3. P4 and later are NOT
  approved.** The owner's latest instruction: stop at the completion of P3.
- **Do not merge the pull request.** Keep working in the existing **draft** PR.
- "Keep the JUCE compatibility shim's include paths private to prevent conflicts with
  real JUCE headers." (`AGENTS.md` "Shim isolation".)
- "Do not conceal compiler errors, failed tests or unresolved issues." Never claim a
  test passed without real output; put the output in `PROGRESS.md` / `docs/evidence/`.
- Keep `third_party/vital/pristine/` untouched. Change upstream code only through
  `third_party/vital/patches/NNNN-slug.patch` (headers `Reason:`, `Upstream:`, `Test:`).
  `tools/scripts/verify_upstream.sh` must pass before every commit.
- Preserve **both** FFT implementations (Apple vDSP and KISS, with the `kiss_fixed` and
  `kiss_upstream` modes). Do **not** claim macOS sound parity until it is measured.
- Naming: never use "Vital", "Vital Audio", "Tytel" or "Matt Tytel" in repository,
  binary, target, library or product names; use `vcompat` / "compatibility engine".
  Attribution in provenance documents and comments is required and fine.
- Licences: own code `AGPL-3.0-only` (first line `// SPDX-License-Identifier:
  AGPL-3.0-only`). Adapted code keeps its notice and the SPDX line names both licences
  (shim: `AGPL-3.0-only AND ISC`; code mirroring upstream Vital functions, e.g. the
  future engine builder: `GPL-3.0-or-later`). Record it in `SOURCE_PROVENANCE.md`.
- Never commit factory presets, wavetables, samples, skins, fonts or icons. Test
  fixtures must be **original or generated by this project's own tools**.
- No networking in any shipped target (`scan_symbols.sh` enforces this).
- README must keep: "This project can read .vital preset files. It is not affiliated
  with or endorsed by the makers of Vital."
- `-ffast-math` only on the upstream unity units (and, planned, `src/core/engine/`),
  never on a link line. Our own code builds with `-Wall -Wextra -Werror`. Upstream
  warnings are not silenced.
- Git: never push to `main`; never force-push others' history. Commit messages in this
  repo so far end with co-author/session trailers; use your own tool's convention.

## 3. Repository, branch, pull request, commits

- Repository: <https://github.com/thomashendrickson05-cyber/dub-compat-poc>
  (GitHub reports it as **public**; the owner described it as private — unresolved,
  see section 9).
- Branch: `claude/festive-feynman-hlu4ua` (the session could only push there; the
  handoff's preferred `poc/<milestone>-<slug>` naming is a recorded deviation).
- Draft PR: <https://github.com/thomashendrickson05-cyber/dub-compat-poc/pull/1>
  (base `main`). Not merged; must not be merged by an agent.
- Upstream: <https://github.com/mtytel/vital> at
  `636ca0ef517a4db087a6a08a6a8a5e704e21f836` (199 files, blob hashes in
  `third_party/vital/MANIFEST.tsv`).

| Commit | Content |
|---|---|
| `73bdaa1` | Initial commit (owner) |
| `2bf0746` | Pristine Vital 1.0.6 engine subset, unmodified |
| `7d67725` | P0-P2: JUCE-free build, verifier, tests, docs |
| `af325d2` | PROGRESS.md: CI results for P2 — **the commit the independent audit reviewed** |
| `6cc1842` | Audit item 1-2: JUCE 6.0.5 ISC attribution for adapted shim code; af325d2 CI recorded |
| (this commit) | P3 work in progress (unbuilt) + this handoff; see `git log` for the SHA |

## 4. Completed work

### P0 — repository rules and documents
`AGENTS.md`, `README.md`, `PROGRESS.md`, `SOURCE_PROVENANCE.md`,
`THIRD_PARTY_LICENSES.md`, `LICENSE` (AGPL-3.0), `.gitignore` (blocks preset/media
extensions), Linux CI `.github/workflows/linux.yml` (GCC and Clang on ubuntu-24.04, on
push and pull request; no macOS workflow exists).

### P1 — pristine import and verifier
- `third_party/vital/pristine/` = exact upstream files; `third_party/vital/src` and
  `third_party/vital/third_party` = pristine + patches.
- `tools/scripts/verify_upstream.sh`: checks every blob hash against `MANIFEST.tsv`,
  the allowlist (`check_allowlist.py`), licence headers, patch headers, and re-applies
  all patches to a fresh copy of `pristine/` to prove `src/` is exactly pristine +
  patches. `tests/build/verifier_negative_test.sh` proves 6 tamper cases are detected.
- `fetch_upstream.sh`, `copy_manifest.py`, `apply_patches.sh` reproduce the import.

### P2 — JUCE-free build
- Patches: `0001-trim-load-save` (keeps only `updateFromOldVersion`,
  `compareVersionStrings`, `compareFeatureVersionStrings` and helpers),
  `0002` atomic `RandomGenerator::next_seed_`, `0003` defined random-phase float→uint32
  conversion, `0004` thread-safe KISS FFT (the `kiss_fixed` mode), `0005` common unity
  build without the application files. Details: `docs/DESIGN.md` section 5.
- Shim `compat/shim/` (`JuceHeader.h`, `vcompat_shim.cpp`) in `namespace vcompat_shim`,
  reached only through the INTERFACE target `vcompat_upstream_private_includes`, linked
  PRIVATE. Parts are adapted from JUCE 6.0.5 (ISC) and attributed
  (`compat/shim/NOTICE-JUCE-ISC.txt`).
- CMake targets: `vcompat_upstream` (STATIC), `vcompat_shim_obj` (OBJECT),
  `vcompat_upstream_private_config`; option `VCOMPAT_FFT=auto|vdsp|kiss_fixed|kiss_upstream`
  (auto = vdsp on Apple, kiss_fixed elsewhere), `VCOMPAT_X86_AVX2`, `VCOMPAT_BUILD_TESTS`.
- Tests (10, all passing on GCC 13.3 and Clang 18.1, locally and in CI): `shim_unit`,
  `shim_no_file_access`, `fft_patch_kiss_fixed`, `fft_patch_kiss_upstream`,
  `engine_link_smoke` (silence only — no audio comparison yet), `no_shim_leak`,
  `verify_upstream`, `verify_upstream_negative`, `symbol_scan`, `build_isolation`.
- 16 deviations from the original handoff are listed in `docs/DESIGN.md` section 6.

### Audit items (owner's list after the independent audit of `af325d2`)
1. **Done (6cc1842).** Base64 and other shim functions reviewed against JUCE 6.0.5;
   conservatively attributed as adapted ISC code; notices preserved;
   `SOURCE_PROVENANCE.md` §3a/§3b and `THIRD_PARTY_LICENSES.md` corrected.
2. **Done (6cc1842).** `PROGRESS.md` records the green CI for `af325d2`
   (push run 50523785213, PR run 50523790915; 4/4 jobs, 10/10 tests each).
3. Strict validation before the upstream upgrader and again after it — **designed and
   partly written (validator.cpp), not built or tested.**
4. Reject malformed Base64, wrong decoded lengths, invalid embedded floats, unsupported
   versions, dangerous dimensions, excessive resources — **written in validator.cpp /
   classify.cpp / codec.cpp, not built or tested.**
5. Fast-math validation issue — **design decided (section 5.3), not implemented; the
   required linked-executable test does not exist yet.**
6. Preserve pristine source and both FFT implementations; no macOS parity claim —
   **respected so far** (no upstream change in this phase; verifier passes).
7. Keep allocation, FP-restoration, concurrency and architecture issues documented for
   their milestones — **still documented** (`docs/UB_REPORT.md` F1-F8,
   `docs/DESIGN.md` §8-9, this file §9). Must be carried into the P3 docs update.
8. Implement and test P3 preset loading with explicit reporting of unsupported
   features and version differences — **in progress (section 6).**

## 5. P3: specification and the design decided so far

### 5.1 The P3 specification (from the owner's original handoff, section 4.8 and tests)

Pipeline (loader thread only, inside try/catch, never on the audio thread):

```text
bytes -> PresetReader (size cap, UTF-8, parse, keep original document)
      -> PresetValidator (schema + ranges + decoded sizes; R1)          -> reject with report
      -> VersionClassifier (tier 1-4 from synth_version + feature scan)  -> tier 4: reject
      -> VersionUpgrader
           * older than 1.0.6, or settings.sub_octave present: LoadSave::updateFromOldVersion (upstream, unchanged)
           * 1.5.x/1.6.x: compat 1.x layer (unison renumbering, 1.6 keys -> defaults,
             out-of-list choices -> reset), each step reported
      -> (validate again)                                                [owner's audit item 3]
      -> Normalizer (clamp controls to ValueDetails ranges; snap indexed values; report each change)
      -> EngineBuilder (fresh vital::SoundEngine; mirrors SynthBase ctor + LoadSave::load* functions)
      -> BuiltEngine { engine, 3 WavetableCreators, 8 LFO sources, sample, metadata, ImportReport }
```

Validator checks required by the handoff (each failure is an Error with a JSON path):
1. Top level object; `synth_version` string matching `^\d+\.\d+\.\d+$`; `settings` object.
2. Every numeric control in `settings` is a finite number. Unknown keys → `Info`, kept.
3. `modulations`: array of ≤ 64 objects with string `source` and `destination`;
   optional `line_mapping` passes the LFO-shape checks.
4. `lfos`: array of ≤ 8; `num_points` integer 1…100; `points` exactly 2×num_points
   finite numbers; `powers` num_points finite numbers; x in 0…1 and non-decreasing.
5. `wavetables`: array of ≤ 3; groups ≤ 16, components ≤ 16, keyframes ≤ 257; component
   `type` one of the ten names (Wave Source, Line Source, Audio File Source, Shepard
   Tone Source, Phase Shift, Wave Window, Frequency Filter, Slew Limiter, Wave Folder,
   Wave Warp); keyframe `position` integer 0…256; wave-source `wave_data` decodes to
   exactly 8,192 bytes; file sources: even byte count within the cap, sample rate,
   `fade_style`, `phase_style`, `window_size` in range.
6. `sample`: `length` 1…10,000,000; `sample_rate` 1,000…384,000; `samples` decodes to
   exactly 2×length bytes; same for `samples_stereo`.
7. Total base64 payload ≤ the file-size cap.

Fidelity tiers: 1 = saved by ≤ 1.0.6 (near bit-exact); 2 = 1.5/1.6 using only 1.0.6
features (needs 1.x layer); 3 = uses post-1.0.6 features (approximate, warnings);
4 = 2.x and later (refused).

P3 completion criteria: **T-LOAD, T-VALIDATE, T-UPGRADE and T-TIER pass; all fixtures
generated; every malformed fixture rejected with the expected error code.**

| Test | Procedure | Pass criterion |
|---|---|---|
| T-LOAD | Load every valid fixture; dump the built engine's state (every control value; modulation slots with source, destination and amount; LFO points; wavetable frame data hashes; sample length and rate) as canonical JSON | Dumps match committed golden files (REF-A comparison is P8, not P3) |
| T-VALIDATE | Load each `malformed/*.vital` (one per R1 row, plus: invalid JSON; wrong types; NaN/Inf literals; 65 modulations; 9 LFOs; 4 wavetables; `num_points` = 0, −1 and 101; unknown component type; short `wave_data`; sample `length` mismatch; huge `length`; negative `sample_rate`; keyframe position 300) | Every file rejected with the expected error code and JSON path; no crash, no exception escapes (ASan/UBSan desirable) |
| T-UPGRADE | `version_0_x.vital` through `updateFromOldVersion` | Upgraded document equals a golden file; engine renders finite audio |
| T-TIER | `init` (1.0.6), `version_1_5`, `version_1_6`, `version_2_0` | Tiers 1, 2, 2, 4 (refused); renumbered unison index mapped as specified; 1.6 keys reported as `Warning` and kept |

Owner's extra P3 requirements (audit list): validate before **and** after the upgrader;
reject the listed malformed inputs; prove non-finite and overflowing numbers are
rejected **in the final linked executable**, not only in unit tests; explicit reporting
of unsupported features and version differences; original/generated fixtures only.

### 5.2 Upstream facts the design relies on (verified in the vendored source)

- Upstream load path (pristine `src/common/load_save.cpp` 94-267 and 1027-1052; the
  vendored `src/` copy is trimmed by patch 0001, so read `pristine/` for these):
  `jsonToState` refuses a newer feature version (MAJOR.MINOR) than 1.0.6, calls
  `updateFromOldVersion` if the version is older than 1.0.6 or `settings.sub_octave`
  exists, then `loadControls`, `loadModulations`, `loadSample`, `loadWavetables`
  (jsonToState + render), `loadLfos` (jsonToState + render), `loadSaveState`,
  `checkOversampling`.
- `loadControls` iterates a copy of `engine->getControls()`; a value present in
  settings is converted to float and set **without clamping**; absent → 
  `Parameters::getDetails(name).default_value`; then mod wheel is applied.
- `loadModulations`: `clearModulations()`; for each entry `index++` first; if the
  source or mono destination is unknown to the engine → `continue` (line_mapping not
  loaded); if both non-empty → set names and `connectModulation`; then `line_mapping`
  jsonToState or `initLinear`. `SynthBase::connectModulation` builds a
  `modulation_change` (createModulationChange: source, mono destination and switch,
  `destination_scale = Parameters::getParameterRange`, poly switch/destination,
  modulation processor, `num_audio_rate` = bank entries with the same source, a
  different destination and not control-rate); if
  `poly_destination->router() == modulation_processor` it is invalid and the names are
  cleared; otherwise queued and later applied with `engine->connectModulation(change)`.
  The builder should apply the changes directly, in the same order, on the not-yet-live
  engine. Scratch copies of `synth_base.cpp/.h` are **not** in the repo (upstream
  `src/common/synth_base.cpp` at the pinned commit: ctor 29-60, createModulationChange
  137-162, connectModulation 168-179, clearModulations 212-232, loadFromJson 340-352).
- nlohmann 3.1.2 (vendored `third_party/json/json.h`): converting to `int`/`float`
  accepts **booleans** too (true→1); to `bool` requires a JSON boolean; const
  `operator[]` with a missing key is undefined behaviour; non-const `operator[]` inserts
  null, whose conversion then throws `type_error`.
- `updateFromOldVersion` reads many keys unconditionally (missing → exception), does
  float→int conversions (UB for huge values), `pow`/`sqrt` of possibly negative values
  (NaN), divisions (inf), `decodeFloatToOrder` (negative code indexes before an array),
  and the 0.5.0 step appends a fourth wavetable ("Sub"), which would index past the
  3-oscillator array in `loadWavetables` if the preset already had 3.
- `WavetableCreator::jsonToState`: LineGenerator form if `num_points`, `points`,
  `powers` exist and the latter two are arrays; otherwise `updateJson(version)` with
  legacy branches (<0.3.3 indexes a 9-entry table with an unchecked int = UB; 0.3.7 and
  0.3.9 re-encode buffers; <0.7.7 converts old Line Sources reading
  `points[2*(num_points-1)]`), then groups. `WavetableComponentFactory::createComponent`
  returns nullptr for an unknown type, which is dereferenced.
- `Sample::jsonToState`: `memcpy(length*2)` from the decoded buffer regardless of its
  size (overread if short); mono `loadSample` truncates to 1,764,000 frames, stereo does
  not; memory about 32 bytes/frame/channel plus decode transients. A missing `sample`
  makes upstream throw.
- `FileSource`: `renderWaveBlend` computes `int start_index = start/(window/2048) +
  window/2 + 1024` then `% 2048` and writes `time_domain[(start_index+i) % 2048]` —
  negative or overflowing values write out of bounds; `getNormalizationScale` reads
  `buffer[size-1]` (size 0 → index −1); `window_fade` giving `fade_samples == 1` →
  0/0 NaN (upstream behaviour, caught by a post-build finite check).
- LineGenerator: `kMaxPoints = 100`; reads `points[2i]`, `points[2i+1]`, `powers[i]`
  for `i < min(100, powers.size())`; `powerScale` uses `exp(power)`.
- `SynthModule::getModulationSources()` / `getMonoModulationDestinations()` merge
  sub-module maps into the module's own map (side effect) — call them only on a
  catalog engine.
- 1.0.6 unison styles: 0 Normal, 1 CenterDropOctave, 2 CenterDropOctave2, 3 Octave,
  4 Octave2, 5 PowerChord, 6 PowerChord2, 7 MajorChord, 8 MinorChord, 9 HarmonicSeries,
  10 OddHarmonicSeries. Formant filter (model 5) style 2 = vocal tract, a stub in the
  public source. Filter `style` range is 0…9 for every model.
- Retail 1.5/1.6 facts are from SLOPPY `2ab38d4` (consulted, not copied; **not verified
  against retail Vital**): from 1.5.0 stack index 4 = new "Octave + 7", 1.0.6's 4…10
  moved to 5…11, 12 = "Sub Harmonics"; 1.6 keys `custom_warps`, `random_values` (array
  of objects, `seed` default 4), `modulation_N_ramp_up` / `_ramp_down` (default −10),
  `osc_N_spectral_morph_phase` (default 0.5); new spectral morphs in 1.5.1.

### 5.3 Design decisions (made in this session; record them in docs/DESIGN.md)

1. **Fast-math (audit item 5, UB_REPORT F4).** Under `-ffast-math` GCC 13 and Clang 18
   compile `std::isfinite` to constant `true` (measured). In addition, nlohmann template
   code is instantiated both in the fast-math upstream units and in any of our units
   that include it, and the linker keeps one copy (COMDAT), so even a non-fast-math
   unit could end up running the fast-math copy. Decision:
   - all accept/reject decisions are made in our own code, in our own namespace, with
     bit-level tests (`src/core/float_bits.h`), on values parsed by our own strict
     parser (`src/core/json_value.*`), never by nlohmann;
   - the **safe half** (`src/core/*.cpp`) is compiled with
     `-fno-fast-math -fno-finite-math-only -Wall -Wextra -Werror` and includes **no**
     upstream or nlohmann header;
   - the **engine half** (`src/core/engine/*.cpp`) includes upstream headers and is
     compiled with upstream's flags (`-ffast-math -fno-math-errno`, hidden visibility,
     same definitions) so upstream inline functions are not instantiated with mixed
     flags; plus `-Wall -Wextra -Werror` with upstream include dirs as `-isystem`;
   - converting our DOM to nlohmann (json bridge) keeps the number kind (unsigned /
     signed / float) exactly as nlohmann's own parser would;
   - after building, every rendered wavetable sample is checked finite with the bit
     test (safety net);
   - **proof required by the owner:** ctest runs the linked `vcompat-preset` CLI on
     fixtures containing `1e999`, `-1e999`, NaN/Infinity literals, a control above
     FLT_MAX (e.g. `1e39`), and base64 with an embedded NaN/Inf float32, and expects the
     rejection exit code and error code. `check_build_isolation.py` must be extended:
     fast-math allowed for `src/core/engine/` only, forbidden for `src/core/*.cpp`.
2. **Strict parser instead of nlohmann for reading** (`json_value.*`): RFC 8259 only,
   rejects BOM, NaN/Infinity literals, duplicate keys (nlohmann silently keeps the
   last), invalid UTF-8/lone surrogates, depth > 64, > 2,000,000 values, overflow to
   infinity (`json.number_overflow`); underflow becomes ±0. Integers stored like nlohmann
   3.1.2 (uint64 / int64, double on overflow; "-0" as signed integer).
3. **Strict Base64** (`codec.*`): canonical RFC 4648 only (length % 4, '=' only at the
   end, zero unused bits), size computed before allocation. For every accepted string,
   JUCE's lenient decoder produces the same bytes (test still to write: compare with
   the shim's `Base64::convertFromBase64`).
4. **Validation runs twice.** Original phase: Errors only (Warnings/Infos suppressed to
   avoid duplicates); for pre-1.0.6 documents also every number in `settings` must be
   finite with |v| ≤ 1e7 (`upgrade.implausible_value`), `effect_chain_order` in
   [0, 2^31) before 0.3.4, sample data in the pre-0.3.7 float format checked as finite
   float32. Upgraded phase: full checks including Warnings/Infos. The upgrader runs
   inside try/catch; an exception → Error `upgrade.failed`; any non-finite value it
   produces → Error in the second pass.
5. **Range policy.** "Safe" bounds are hard limits (Error), chosen where a value feeds
   an int conversion, index, loop count or `exp`/`pow`; "typical" bounds are the
   editor's range (Warning, value kept). Controls: type/finite/fits-float are Errors;
   out-of-range values are clamped by the Normalizer with a Warning (a deviation from
   upstream, which does not clamp — needed because e.g. `oversampling` = 30 would
   allocate 2^30× buffers); non-integral indexed values snapped with `std::round` and
   a Warning (handoff rule).
6. **Unsupported, reported as Errors:** wavetable format older than 0.3.9
   (`wavetable.legacy_format_unsupported`); Line Source in a wavetable older than 0.7.7
   (`wavetable.legacy_line_source_unsupported`); versions ≥ 2.0
   (`version.unsupported_future`).
7. **Tiers:** ≥ 2.0 → 4 (refused). Feature version ≤ 1.0 → 1 (1.0.7+ patch versions:
   Info `version.newer_patch`; upstream loads them unchanged). 1.5/1.6 → 2 via the 1.x
   layer, raised to 3 when a post-1.0.6 feature is found. Other 1.x (1.1-1.4, ≥ 1.7) →
   3 with Warning `version.unknown_1x`.
8. **1.x layer:** unison renumbering (4 → 3 Warning + tier 3; 5…11 → −1 Info; 12 → 0
   Warning + tier 3; other → 0 Warning + tier 3); 1.6 keys kept, one aggregated Warning
   `version.v16_keys`, non-default values → Warning `feature.v16_non_default` + tier 3;
   indexed choices outside the 1.0.6 list → default + Warning `feature.unknown_choice`
   + tier 3 (`view_*` reset silently). Formant vocal-tract style → Warning
   `feature.formant_vocal_tract_stub` in every tier, value kept.
9. **Missing sample:** upstream throws; we keep the default sample with Warning
   `sample.missing` (deviation).
10. **Circular dependency:** fixtures need a base document, but the handoff's
    `compat-render` export is a P4/P6 tool. Resolution: P3 adds
    `vcompat-preset default-document` (minimal mirror of `LoadSave::stateToJson` for a
    fresh engine) and `tools/fixtures/make_fixtures.py` builds all fixtures from it.
    Record as a deviation.
11. **Engine construction consumes `RandomGenerator` seeds** (the default sample is
    44,100 frames of noise from the seed counter; the catalog engine also consumes
    seeds). Deterministic seeding is P6 (handoff R8); note it, do not solve it in P3.
12. **Default limits** (`include/vcompat/preset.h` `LoadLimits`): file 64 MiB, depth 64,
    2,000,000 values, sample frames ≤ 10,000,000, sample rate 1,000…384,000, groups ≤ 16,
    components ≤ 16, keyframes ≤ 257, audio-file samples ≤ 10,000,000, estimated memory
    ≤ 128 MiB (40 B/frame/channel for samples, 16 B/sample for audio files), metadata
    strings ≤ 64 KiB.

## 6. P3: exact state of the unfinished work

**Nothing below is wired into CMake; CI does not compile it.** All `.cpp` files pass
`-fsyntax-only -Wall -Wextra -Werror` with GCC 13.3 and Clang 18.1
(`docs/evidence/p3-wip/syntax-check.log`, 12/12 exit 0). None is linked, run or tested.
The existing 10 tests still pass on both compilers
(`docs/evidence/p3-wip/regression-ctest.log`).

| File | State | Notes |
|---|---|---|
| `include/vcompat/import_report.h` | Done | Severity, ImportIssue (code, jsonPath, message, stage), ImportReport |
| `include/vcompat/preset.h` | Declarations only | readPreset, original/loadableDocumentJson, buildEngine, dumpEngineState, renderCheck, defaultDocumentJson, engineControls; `LoadLimits`, `BuildOptions` |
| `src/core/float_bits.h` | Done | isFinite (double/float), isFiniteWithin, fitsFloat |
| `src/core/json_value.h/.cpp` | Done, untested | parser, canonical writer (sorted keys, shortest doubles with ".0"), childPath (RFC 6901) |
| `src/core/codec.h/.cpp` | Done, untested | decodeBase64Strict, base64DecodedSize, base64StatusName, sha256Hex |
| `src/core/import_report.cpp` | Done, untested | toJson is canonical |
| `src/core/version.h/.cpp` | Done, untested | strict MAJOR.MINOR.PATCH, ≤ 4 digits per part |
| `src/core/validator.h/.cpp` | Written, untested | all rules of 5.1 + 5.3; error codes listed below |
| `src/core/classify.h/.cpp` | Written, untested | classify, apply1xLayer, known1xSettings, reportStubFeatures |
| `src/core/catalog.h` | Interface only | implement in `src/core/engine/catalog.cpp` |
| `src/core/document.h` | Done | internal PresetDocument (original, loadable, version, tier, hasSample) |
| Normalizer | **Not written** | clamp to ValueDetails min/max (Warning `control.clamped`), snap indexed (Warning `control.indexed_snapped`), each change reported, stage `normalize` |
| Preset reader pipeline (`src/core/preset_reader.cpp`) | **Not written** | readPreset: size cap → sha256 → parse → validateTopLevel → classify → validate(Original) → upgrade (legacy and/or 1.x) → validate(Upgraded, extraKnownSettings = known1xSettings) → reportStubFeatures → normalize; catch everything |
| `src/core/engine/*` | **Not written** | catalog, json_bridge, upgrade (try/catch around `LoadSave::updateFromOldVersion`, report applied steps 0.2.0…0.9.0 / sub_octave), builder, dump, default document, renderCheck |
| CLI `tools/vcompat-preset/main.cpp` | **Not written** | subcommands inspect / dump / upgrade / default-document / render-check; exit 0 ok, 2 rejected, 3 non-finite render, 4 internal error |
| Fixtures, tests, docs | **Not written** | see section 7 |

Error/warning codes already used by the written code (tests should expect these):
`document.not_object`, `version.missing|not_string|malformed|unsupported_future|newer_patch|legacy_upgrade|compat_1x|unknown_1x|v16_keys`,
`settings.missing|not_object|unknown_key`, `document.unknown_key`, `metadata.field_type|too_long`,
`control.not_number|field_type|non_finite|out_of_float_range`, `controls.defaulted`,
`upgrade.implausible_value|effect_chain_order_range|unison_renumbered`,
`modulations.not_array|too_many`, `modulation.not_object|missing_field|field_type|unknown_source|unknown_destination|half_empty`,
`lfos.not_array|too_many`,
`line.not_object|missing_field|num_points_range|points_not_array|powers_not_array|points_length|powers_length|x_range|x_order|y_range|y_outside_typical_range|power_range|power_outside_typical_range|field_type|non_finite|out_of_float_range`,
`sample.missing|not_object|missing_field|field_type|not_integer|field_range|base64_invalid|decoded_length|embedded_non_finite|embedded_out_of_range`,
`wavetables.not_array|too_many`,
`wavetable.not_object|missing_field|version_malformed|legacy_format_unsupported|groups_not_array|too_many_groups|group_not_object|components_not_array|too_many_components|component_not_object|unknown_component_type|keyframes_not_array|too_many_keyframes|keyframe_not_object|keyframe_position_range|keyframe_position_duplicate|legacy_line_source_unsupported|field_type|not_integer|field_range|outside_typical_range|audio_file_odd_length|audio_file_empty|file_source_index_overflow|base64_invalid|decoded_length`,
`wavetable.wave_data.base64_invalid|decoded_length|embedded_non_finite|embedded_out_of_range`,
`resources.memory_budget`,
`feature.unison_octave_plus_7|unison_sub_harmonics|unison_unknown|v16_non_default|unknown_choice|formant_vocal_tract_stub`,
and from the parser: `json.bom|syntax|non_finite_literal|duplicate_key|invalid_utf8|too_deep|too_many_values|number_overflow`.
Planned but not yet emitted: `file.too_large`, `upgrade.failed`, `upgrade.non_finite`,
`control.clamped`, `control.indexed_snapped`, `build.failed`, `build.non_finite_wavetable`.

Known review points in the written code (check when you build it):
- `validator.cpp` `validateDocument` parses the version into a local but decides
  "legacy" from `options.version`; the pipeline must pass the same parsed version.
- `line.y_range` uses [−16, 16] and power safe range ±50 — policy choices, documented
  nowhere else yet; confirm or adjust and document.
- The handoff's "x non-decreasing" rule is enforced as an Error; verify against
  presets the editor writes (generated fixtures only).
- `classify.cpp` treats `random_values` as default only if every element is exactly
  `{"seed": 4}`; this is an assumption from SLOPPY, unverified.
- `fitsFloat` accepts up to FLT_MAX exactly (conservative).

## 7. Exact next steps, in order

1. **CMake** (`src/core/CMakeLists.txt`, added from the top-level file):
   - OBJECT `vcompat_core_safe`: `src/core/*.cpp`; include dirs `include/`, `src/core`
     only; options `-fno-fast-math -fno-finite-math-only -Wall -Wextra -Werror`.
   - OBJECT `vcompat_core_engine`: `src/core/engine/*.cpp`; link PRIVATE
     `vcompat_upstream_private_includes` (allowed: it compiles upstream code) and
     `vcompat_upstream_private_config`; upstream dirs seen as `-isystem` (move the
     test-only `vcompat_test_includes` idea to a top-level target); fast-math compile
     option; `-Wall -Wextra -Werror`.
   - STATIC `vcompat_core`: both object libs; PUBLIC include `include/`; PRIVATE link
     `vcompat_upstream`. Never expose `compat/shim` PUBLIC/INTERFACE.
   - Update `tools/scripts/check_build_isolation.py` (fast-math allowed only for
     upstream units and `src/core/engine/`; shim path allowed for `src/core/engine/`),
     `tools/scripts/scan_symbols.sh` (scan `vcompat_core` and the CLI), and add a
     no-leak test proving a consumer of `vcompat_core` sees no shim header.
2. **Engine half:** `catalog.cpp` (controls from one cached `SoundEngine::getControls()`
   + `Parameters::getDetails`, names from `getModulationSources()` /
   `getMonoModulationDestinations()`, constants), `json_bridge.cpp`, `upgrade.cpp`,
   `builder.cpp` (SPDX `GPL-3.0-or-later`, mirrors the SynthBase ctor and
   `LoadSave::load*`; process-wide mutex; `setSampleRate` + `updateAllModulationSwitches`
   before loading; `allSoundsOff`; post-build finite check of all wavetable frames),
   `dump.cpp` (canonical JSON per T-LOAD; hashes via `sha256Hex`), `default_document.cpp`,
   `render_check.cpp` (save/restore MXCSR/FPCR around `process`, blocks of 128).
3. **Safe half:** normalizer and `preset_reader.cpp` (order in section 6).
4. **CLI** `tools/vcompat-preset/main.cpp` (no networking; reads a file path).
5. **Fixtures** `tools/fixtures/make_fixtures.py` (deterministic; base from
   `vcompat-preset default-document`; commit outputs + `SHA256SUMS`; a ctest re-runs the
   generator and compares): `init`, `osc_basic`, `osc_three_unison`,
   `wavetable_custom` (generated sine→saw keyframes + a line source),
   `wavetable_filesource` (generated chirp), `sample_osc` (generated stereo noise),
   `filters_each`, `mod_matrix`, `fx_chain`, `oversampling_4x`, `random_phase`,
   `version_0_x` ("0.7.0" with legacy fields, wavetable version 0.7.0 without a Line
   Source), `version_1_5` (stack style 5 → 4), `version_1_6` (1.6 keys at defaults),
   `version_2_0`, and `malformed/*` (every T-VALIDATE case in 5.1 plus `1e999`,
   NaN/Infinity literals, control `1e39`, embedded NaN float32 in `wave_data`, bad
   base64 characters/padding, memory budget, unsupported version, duplicate key, BOM).
   Each malformed fixture needs a manifest entry: expected code + JSON path.
6. **Tests** (ctest): json parser unit tests; strict base64 vs the shim's JUCE-derived
   decoder (every accepted string decodes identically); SHA-256 NIST vectors;
   T-VALIDATE; T-TIER; T-UPGRADE (golden upgraded document + finite render);
   T-LOAD (golden dumps — check honestly whether GCC and Clang dumps are identical and
   record it); **linked-executable fast-math test** (run the `vcompat-preset` binary on
   the non-finite/overflow fixtures; expect exit 2 and the code). Optional but valuable:
   an ASan/UBSan build of T-VALIDATE.
7. **Docs:** `PROGRESS.md` (new P3 section, real output), `docs/DESIGN.md` (P3
   architecture, tiers, policies, validation rules table, new deviations including
   clamping, missing-sample handling, unsupported legacy wavetables, default-document
   tool), `docs/UB_REPORT.md` (F4 resolution with the linked-executable evidence; new
   hazards from 5.2; F8 resolved by length validation), `SOURCE_PROVENANCE.md` (SLOPPY
   2ab38d4 consulted for 1.x facts; builder mirrors upstream LoadSave/SynthBase under
   GPL-3.0-or-later), `README.md` status. Keep the allocation (A1-A5), FP restoration
   (R7, F5), concurrency (A6, seeds, KISS singleton) and architecture (NEON vs x86,
   vDSP vs KISS, macOS unmeasured) items listed for P4/P5/P6/P9.
8. Run `tools/scripts/verify_upstream.sh`, both builds and ctest; commit; push to
   `claude/festive-feynman-hlu4ua`; check the Linux CI via the GitHub REST API; record
   run IDs in `PROGRESS.md`. **Stop at the end of P3** and report exact commit hashes,
   test results and unresolved issues for independent review. Do not start P4. Do not
   merge.

## 8. How to build and test

Ubuntu 24.04 (or similar) with CMake ≥ 3.22, Ninja, GCC or Clang, Python 3, GNU patch,
strace:

```bash
tools/scripts/verify_upstream.sh
tests/build/verifier_negative_test.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build -V
CC=clang CXX=clang++ cmake -S . -B build-clang -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-clang
ctest --test-dir build-clang -V
```

Syntax check of the unbuilt P3 sources (until they are in CMake):

```bash
for f in src/core/*.cpp; do g++ -std=c++17 -fsyntax-only -Wall -Wextra -Werror -Iinclude -Isrc/core "$f"; done
```

FFT modes: `-DVCOMPAT_FFT=kiss_fixed` (default on Linux), `kiss_upstream` (upstream's
exact KISS behaviour, for comparisons), `vdsp` (Apple only). The two `fft_patch_*`
tests take about 25-30 s each.

## 9. Outstanding issues and open questions for the owner

- Repository visibility: GitHub says **public**; the owner said private. Unanswered.
- DUB MACHINE version `1670f0a` from the handoff was never confirmed (no access).
- UB_REPORT F4 (fast-math) — design in 5.3, implementation and proof pending.
- F5: the engine sets FTZ/DAZ and does not restore them; the host must save/restore
  the FP control register (R7). Only the test restores it so far. P4/P5 item.
- F7: KISS FFT uses a 16 KiB stack VLA per transform. Audio-thread concern for later.
- F8: Base64 overreads in upstream — to be prevented by P3 length validation.
- Allocation on the audio thread (handoff A1-A5): preset loads, modulation connects,
  oversampling changes and wavetable renders allocate/free; plan = build a new engine
  off-thread and swap (P4/P5). Not addressed in P3 beyond building a not-live engine.
- Concurrency: seed counter (patched atomic by 0002, but construction still not
  deterministic — P6), KISS singleton (patched by 0004 for KISS only).
- Architecture: not built or tested on macOS, ARM64 or Windows, or next to real JUCE
  8; no sanitizer runs; no audio has been compared with Vital (P4+). vDSP vs KISS and
  NEON vs x86 differences unmeasured.
- Unverified assumptions about retail 1.5/1.6 (section 5.2, SLOPPY-derived).
- The original handoff's `poc/<milestone>-<slug>` branch naming was not used (tooling).

## 10. Remaining milestones (historical P3-era section; current approval: P6 only)

Status as of 2026-12-21: P0–P4 accepted, P5 conditionally accepted (`fuzz_preset` count
outstanding), P6 implemented and awaiting review, P7 and later not approved. The text
below is the original P3-era overview and is kept for history.

P3 loader/validator/upgrader (in progress) → P4 engine host and `compat-render`
(offline renderer, MIDI adapter) → P5 real-time safety / engine swap → P6 determinism
(seeds) → P7/P8 reference comparisons (REF-A null test against upstream's own loader,
golden audio) → P9 platform matrix (macOS vDSP, ARM64, Windows, JUCE 8 coexistence) and
later integration work. The owner's full handoff document (not in this repository) is
the authority on milestone contents; ask the owner for it before starting any of them.

## 11. Where facts came from

- `[V]`-style facts above were checked in the vendored source at the pinned commit
  (paths and line numbers given). The pristine tree is the reference for files that
  patch 0001 trims.
- Retail 1.5/1.6 behaviour: SLOPPY `2ab38d4` (GPL-3.0-or-later fork; consulted, not
  copied), unverified against retail Vital.
- JUCE 6.0.5 (ISC): adapted in the shim, see `compat/shim/NOTICE-JUCE-ISC.txt`.
- Measurements (fast-math codegen, MXCSR, warning counts, test results) are in
  `docs/UB_REPORT.md`, `PROGRESS.md` and `docs/evidence/`.
