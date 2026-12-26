# Offline verification and evidence recovery

Status **verification only**. The G9-only build is not the approved final
engine. No official executions or new findings. The existing project procedure
is in docs/FUZZ_PRESET_COMPLETION.md. No script here launches a mutation
campaign. Use a new directory for each revision. A clean candidate checkout
is separate from the scripts. All paths in fixed.sh are for this workspace.

## Build and inputs

On the clean candidate the following diagnostics were performed. V is the
absolute path of this directory in the evidence worktree. Use fresh output
paths. fixed.sh uses the same paths as the original run. The host needs
Python 3.11 or newer, Clang 18, compiler-rt, CMake and Ninja.

```bash
source /workspace/llvm18/activate
pin=012d234cdd2d4c4f17ef41014d11c91e427c9a30
bash "$V/configure.sh" "$pin" /workspace/g9-check
python3 -B "$V/stage.py" /workspace/review/inputs "$pin"
python3 -B "$V/manifest.py" /workspace/g9-check /workspace/review/inputs /workspace/review/check-build "$pin"
bash "$V/fixed.sh"
python3 -B "$V/check_ledger.py"
```

prepare.log records the build including compiler warnings. verification.json
binds the revision, tree, binary, replay, inputs and compile commands. The
script checks instrumentation on the loader, builder, upstream and driver.
Keep the exact build log and immutable binaries with a future run. Use fresh
outputs on any change. Source paths and debug information can affect the
binary digest. Never mix counts across changed code or build identities.

stage.py copied only tracked inputs. There were 695 corpus files, 259 fixture
directory files (including support files), one regression README and the
dictionary. Only the working corpus is writable among seed sets. The
deterministic input manifest digest is in stage.log. Retain the list with
each run. No private presets, third-party presets or generated artifacts
should be published.

Both binaries replayed five explicit fixture files. Four accepted and built
and one was rejected, with zero reported nonfinite renders. ASan leak
detection and UBSan halt-on-error were enabled. Leak checking required the
authorized non-ptrace-restricted context. No mutations were requested. This
tests the fixed-input replay path, not recovery of an actual crash. There
was no real crash input to reproduce. The 120-second watchdog and 4096 MiB
libFuzzer limit were configured. Resource exhaustion was not induced. A
two-CPU, 8 GiB environment has no headroom for two simultaneous 4 GiB
workers plus host overhead. Preserve the existing requirements and allow
capacity for the host, logs, snapshots and any artifacts.

## Progress and stopped-session recovery

The ledger reads the final complete parent progress line in each independent
log. It never adds intermediate counters or estimates throughput. Keep one
unmodified log per invocation. Preserve the process exit status, exact
binary, command, environment, start and stop times. Store a stopped run's
run.log, preset/ and artifacts/ under an external WORK directory. ROOT holds
the separate campaign.json and numbered checkpoints. Use a single writer.

```bash
python3 -B "$V/checkpoint.py" "$ROOT" "$WORK" "$NUMBER" "$STATUS" "$EXIT_CODE"
python3 -B "$V/ledger.py" "$ROOT"
```

Record clean only after clean exit. Use hold for any uncertainty, unexpected
termination, diagnostic, timeout, memory event or crash. Interrupted sessions
need independent review before using interrupted-reviewed. Keep the raw log
and any artifacts even when there is no complete line. Do not retry an
unresolved failure as a clean run. Archive output locally, independently
verify hashes, and restore the latest reviewed preset/ into a fresh writable
directory. Preserve the unchanged fixture set. The parent progress record
gives the conservative count at interruption. Never concatenate logs.
Checkpoints copy the stopped corpus and log into a staging directory and
rename it into place. A durable external backup is still needed before ending
a temporary Cloud environment. Hashes detect accidental changes and do not
authenticate authorship.

The historical log yielded exactly 642,803 for a parser test only. Synthetic
tests cover incomplete final records, counter resets, duplicate logs, changed
revision, artifacts, diagnostic flags, OOM, timeout, crash counters, copy and
restore, duplicate checkpoint numbers and post-copy modification. The
verification manifest stays on hold. No live campaign restart or genuine
crash/timeout/OOM recovery was tested. The ledger never declares acceptance.
A future reviewer must verify original output, session identities, exact
printed count, zero unresolved events, regression results and evidence
retention. Any engine change requires a fresh count. Preserve the historical
results and update the P5 record, findings, progress and handoff only after
actual verification.
