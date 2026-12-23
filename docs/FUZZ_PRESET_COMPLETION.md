# Finishing the outstanding T-FUZZ `fuzz_preset` count (P5 requirement, still open)

This is a self-contained procedure for a person or coding agent (for example Codex) who
has to finish the one P5 acceptance criterion that is **not met**. Read it in full
before starting. It does not depend on any conversation history.

## The requirement and where it stands

- **Rule (private specification, T-FUZZ row, paraphrased):** the libFuzzer target
  `fuzz_preset` (bytes → `readPreset` → validate → upgrade → build → render 256 samples),
  under ASan+UBSan, seeded with all fixtures, must run **at least 10,000,000 executions
  with no unresolved crash**. Any crash is fixed and its input added as a regression test.
- **Measured so far:** **642,803 executions**, 0 crashes, 0 timeouts, 0 out-of-memory
  events (4 workers, 6,933 s; `docs/evidence/p5/fuzz_preset-run1.log`). The library code
  that run exercised is identical to commit `140134f` (no change to `src/`, `include/`,
  `third_party/`, `cmake/` or `tests/fuzz/fuzz_preset.cpp` between `ea14f1e`, where it
  was built, and `140134f`).
- **Status:** **NOT MET.** The owner accepted P5 conditionally on 2026-12-21 with this
  item explicitly outstanding. Never mark it passed until a real run reaches the count.
- **Not a substitute:** the supplementary `fuzz_preset_read` target (loader gate only,
  10,129,556 executions) and the `fuzz_base64_lfo` target (10,000,000, met) do not count
  toward `fuzz_preset`.

## Why it is slow, and what that means for hardware

Every input that passes validation builds a complete fresh engine (wavetable rendering,
voice construction) and renders 256 samples, exactly as the host would. Under
ASan+UBSan plus coverage that costs about 0.27 s per accepted input. On the 4-vCPU
development VM the target averaged about 93 executions per second (about 23 per core).

| Machine | Expected rate | Time for 10,000,000 |
|---|---|---|
| 4 cores (measured) | ~93 exec/s | ~30 h |
| 16 cores | ~370 exec/s | ~7.5 h |
| 32 cores | ~740 exec/s | ~3.8 h |
| 64 cores | ~1,500 exec/s | ~1.9 h |

These are estimates from the measured per-core rate, not measurements. Memory: the P5
logs do not record it; the P5 report noted about 409 MB for one fuzz worker, observed
during the run. `-rss_limit_mb=4096` lets a worker grow to 4 GB before libFuzzer reports an
out-of-memory input, so plan conservatively for 2–4 GB of RAM per `-fork` worker (an
allowance, not a measurement).

## Do not change the target to make it faster

The count is only valid for the target as specified. Do **not**:
- skip the build or the render, shorten the render, or disable a sanitizer;
- remove ASan or UBSan, or run without coverage instrumentation;
- replace the corpus with trivially rejected inputs;
- count `fuzz_preset_read` or `fuzz_base64_lfo` executions;
- round a count up, or estimate executions that libFuzzer did not print.

## Which commit to fuzz

Counts may only be summed across runs that exercise **the same code**. Record the commit
of every run. If `src/`, `include/`, `third_party/`, `cmake/` or `tests/fuzz/fuzz_preset.cpp`
changed between two runs, their counts belong to different code and must not be added.

- Recommended: run the whole 10,000,000 on the newest commit of
  `claude/festive-feynman-hlu4ua` that the owner has accepted (it includes all P6
  changes). Then the 642,803 above is historical and is not added.
- Alternative: run at `140134f` and add the 642,803 to the new count. Say so explicitly.

## Procedure (Linux x86-64, Clang 18, Ubuntu 24.04 or similar)

```bash
git clone https://github.com/thomashendrickson05-cyber/dub-compat-poc.git
cd dub-compat-poc
git checkout <COMMIT>            # record it
git rev-parse HEAD
tools/scripts/verify_upstream.sh # must print RESULT: PASS
```

Build the fuzzer (ASan+UBSan, coverage, Vital code instrumented):

```bash
CC=clang CXX=clang++ cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DVCOMPAT_SANITIZE="address;undefined" -DVCOMPAT_BUILD_FUZZERS=ON
```

```bash
cmake --build build-fuzz --target fuzz_preset fuzz_preset_replay
```

Seed a working corpus from the committed corpus (the fixtures are passed as a second,
read-only seed directory):

```bash
mkdir -p fuzzwork/preset fuzzwork/artifacts && cp tests/fuzz/corpus/fuzz_preset/* fuzzwork/preset/
```

Run with one worker per core (replace `N` with the number of cores) and keep the whole
log. `-runs` stops the run once libFuzzer has counted that many executions:

```bash
(time build-fuzz/tests/fuzz_preset -fork=N -dict=tests/fuzz/preset.dict -timeout=120 -rss_limit_mb=4096 -runs=10000000 -artifact_prefix=fuzzwork/artifacts/ -print_final_stats=1 fuzzwork/preset tests/fixtures) > fuzzwork/fuzz_preset-full.log 2>&1; echo "exit=$?" >> fuzzwork/fuzz_preset-full.log
```

- If the run is interrupted (machine time limit, reboot), restart the same command with
  the same `fuzzwork/preset` directory: libFuzzer resumes from the grown corpus. Keep
  every log. The total is the sum of the **last `#N` progress line of each run**, exactly
  as printed. Lower `-runs` on a restart to the remaining number.
- Progress lines look like
  `#642803: cov: 45716 ft: 42918 corp: 1651 exec/s: 14 oom/timeout/crash: 0/0/0 time: 6933s`.
  The number after `#` is the execution count. `oom/timeout/crash` must stay `0/0/0`.

## If libFuzzer finds a crash, timeout or out-of-memory input

1. The input is written to `fuzzwork/artifacts/` (`crash-*`, `timeout-*`, `oom-*`).
2. Reproduce it: `build-fuzz/tests/fuzz_preset fuzzwork/artifacts/crash-...`.
3. Fix the defect. Changes to Vital's code go only through a new
   `third_party/vital/patches/NNNN-slug.patch` with `Reason:`, `Upstream:` and `Test:`
   lines (see `AGENTS.md`), and `tools/scripts/verify_upstream.sh` must pass.
4. Copy the input to `tests/fuzz/regressions/fuzz_preset/` (it is replayed by the
   `fuzz_replay_preset` test in every build) and add a finding to `docs/UB_REPORT.md`.
5. The fix changes the code, so **restart the count** on the fixed commit.

## After the count is reached

1. Merge the grown corpus into the committed one, with the same size limit used in P5
   (inputs of at most 32 KiB; record how many larger inputs were left out):
   `build-fuzz/tests/fuzz_preset -merge=1 -max_len=32768 -rss_limit_mb=4096 fuzzwork/merged tests/fuzz/corpus/fuzz_preset fuzzwork/preset`,
   then replace `tests/fuzz/corpus/fuzz_preset/` with `fuzzwork/merged/`.
2. Run `ctest --test-dir build -R fuzz_replay_preset` in a normal build.
3. Save the logs as `docs/evidence/p5/fuzz_preset-full*.log` (libFuzzer `NEW_FUNC`
   lines may be removed with `grep -v NEW_FUNC`; say so if you do).
4. Update, with the exact counts and the commit: the `fuzz_preset` rows of
   `docs/P5_COMPLETION.md`, finding F24 in `docs/UB_REPORT.md`, the newest entry of
   `PROGRESS.md`, and `HANDOFF.md`.
5. Commit on a branch, push, and leave the decision to the owner. Do not merge the pull
   request.
