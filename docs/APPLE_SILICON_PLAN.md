# Checking the final candidate on Apple Silicon

2026-12-27. **Started once, run 52177824930; the approval is used up.** Results: `FINAL_CANDIDATE.md`, "On Apple Silicon". The rules below are unchanged from before the run. Every run needs the owner's approval; the workflow has no automatic trigger. Revision to check: the engine code of `a28b8ee2d653bf24c3f501b1b025040f20403e25` on `candidate/final-engine`
(later commits there are documents, tools and this workflow).

## How

One manual start of `.github/workflows/macos-arm64.yml` on the branch `candidate/final-engine`. Four jobs on GitHub's Macs (macOS 15, ARM64) and one on Linux; the last run of this workflow took 26 minutes, before the new job and the
longer tests. Before the start: the branch's head is the documented one, and no engine file differs from `a28b8ee`.

| Job | Answers |
|---|---|
| Complete suite, coexistence with JUCE, symbol check, comparison with Linux | Does it work on a Mac, compiled by Apple's compiler and with Apple's Fourier transform? |
| `macos-against-pinned` (new) | Does it sound the same as `7729997` **on the same Mac**? 373 presets and 300 moving sounds, sample by sample. Speed and memory of both, three times in turn |
| Address and undefined-behaviour checks, thread check | Memory faults, races |

## What decides

| Gate | Passes if | If not |
|---|---|---|
| Suite | every test passes; skipped only what is skipped on a Mac anyway (x86-64 reference files, counting memory under the thread check) | not adopted; found and repaired first |
| Same sound | `different: 0` in both lists | not adopted. Every difference is a fault: both are built by the same compiler on the same machine |
| Change of preset | `host_changeover`, `host_changenotes`, `host_midi_mock`, `host_crossfade` pass | not adopted |
| **G8** | heavy sound: 99 of 100 blocks at or below 50 % of a block's time; change of preset 75 %. The **median of the three runs** counts, all three are written down | stays failed; the owner decides with the numbers |
| **G9** | at most 128 MiB for the first engine in the worst case (Linux: 125.1; with a fast transform 127.0, so there is little room) | stays failed; the owner decides with the numbers |
| Checks | no report | not adopted |

A limit is not loosened after the measurement, and a run is not repeated until it passes. If GitHub has no machine, that is reported and nothing is tried again without another approval.

## What this run cannot say

- GitHub's machines are virtual and shared. Their speed is not that of the owner's Mac and changes from machine to machine. If the three runs differ by more than a third, G8 is "not settled", not "passed".
- Nothing about a host, long sessions, sleep or several instances in a real project. That is the owner's test with a build of the complete instrument.
- Nothing about damaged presets: T-FUZZ comes after the choice of the revision and starts from zero.
