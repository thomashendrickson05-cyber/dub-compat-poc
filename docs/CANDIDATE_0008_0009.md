# Candidate: copy unchanged waves (0008), prepare voices before playing (0009)

Branch `candidate/engine-performance-rt-safety`, 2026-12-25, based on `abf0c31`, whose code equals the pinned revision `7729997`.
**A proposal for the owner, not adopted.** DUB MACHINE keeps using `7729997` until the owner approves another revision. No macOS
run and no fuzzing was done for it. Design: `docs/DESIGN.md` section 18.

## What it does

| Patch | Problem | Change |
|---|---|---|
| 0008 | An oscillator calculated its wave again about every 7 ms for every note, also when nothing had changed | The wave is copied while everything it is calculated from is the same |
| 0009 | If modulation routes form a cycle (vibrato: an LFO on the voice's tuning), each group of voices allocated memory on the audio thread when it first played: 85 allocations for each cycle | `buildEngine` prepares all groups before the engine is published: 0 |

Files: 8 upstream files through the two patches, one call in `src/core/engine/builder.cpp`, one CMake option, tests, tools. No change of the
public API, the preset format, stored results or thresholds.

## Is the sound the same?

Compared with a build of `7729997`, sample by sample, Linux x86-64:

| Build (`7591941`) | Presets | Moving sounds |
|---|---|---|
| GCC 13.3 | 373 play, 463,017,154 bytes, **0 differ** | 300, 543,991,784 bytes, **0 differ** |
| GCC 13.3 with the self-check | 373, 463,017,154 bytes, **0 differ** | 300 others, 554,825,464 bytes, **0 differ** |
| Clang 18 with FMA | 373, 463,017,154 bytes, **0 differ** | 300 others, 549,587,128 bytes, **0 differ** |

Presets: the 174 generated fixtures (`version_2_0.vital` is refused by both builds, as it should be) and 200 random variations of them
(`tools/identity/compare_presets.py`). Moving sounds: random sounds with LFOs, random sources, envelopes, wheels and other routes on wave position, morph,
pitch, unison and more, many of them cyclic, played from random MIDI files with more notes than voices (`tools/identity/moving_sounds.py`).

With `-DVCOMPAT_VERIFY_WAVE_REUSE=ON` the engine calculates every wave that it copies as well and aborts at the first difference. It ran the whole
test suite with GCC, with Clang and the address and undefined-behaviour checks, and in the `kiss_upstream` mode, and one of the comparisons above: **no abort**.

**Would a mistake be noticed?** One part of the comparison record after the other was taken out on purpose:

| Taken out | `oscillator_wave_reuse` (659 checks) | The comparison above (233 presets or more, 60 moving sounds or more) |
|---|---|---|
| leftover values | 54 fail | 207 and 42 sounds differ |
| highest harmonic | 25 fail | 19 and 51 |
| frame | 24 fail | 6 and 0 |
| morph amount | 13 fail | 14 and 6 |
| edits in place | 12 fail | 0: a preset file cannot edit a table while it plays |
| rounding mode | 10 fail | not compared: a file render never changes it |
| morph type | 4 fail | 0: a preset file cannot change the type while it plays |
| table version, table address, buffer address, owner | none fail | not compared |

The last four are a second line of defence: no case was found in which one of them alone decides. They stay, because they cost nothing measurable.

**Found on the way and repaired** before the final runs: the first version did not compare all of the leftover values that the reference
FFT mode reads, a table edited in place at the same address, and the processor's rounding mode (`host_lifecycle` changes it). Each has a test now.

## Tests

The engine's complete suite at `7591941`; the timing tests ran alone afterwards. All of `ctest`, nothing left out:

| Build | Result |
|---|---|
| GCC 13.3 | 51 of 51 |
| GCC 13.3, self-check | 51 of 51 |
| Clang 18 | 51 of 51 |
| Clang 18, AddressSanitizer and UndefinedBehaviorSanitizer, self-check | 51 of 51 |
| Clang 18, ThreadSanitizer | 49 of 51; `host_alloc` and `host_cycles` skip themselves, because they replace the memory functions |
| GCC 13.3, `kiss_upstream`, self-check | 48 of 48; three tests with stored results do not exist in this mode |

New: `oscillator_wave_reuse` and `host_cycles`. Stored results and thresholds are unchanged. `verify_upstream` passes.

## Speed

One core of a cloud machine (Xeon, 48 kHz, blocks of 128), per cent of a block's time, median of three runs. "Fast transform": both revisions built
with FFTW in place of KISS FFT, **only to estimate** what a platform with a fast transform gains (macOS uses Apple's vDSP). FFTW is not part of the engine.

| 99 of 100 blocks take at most | `7729997` | Candidate | `7729997`, fast transform | Candidate, fast transform |
|---|---|---|---|---|
| G8: heavy sound (limit 50) | 41.3 | 23.7 | 24.4 | 21.5 |
| G8: change of preset (limit 75) | 94.9 | 77.2 | 73.2 | 71.8 |
| Eight notes, one oscillator | 10.6 | 2.9 | 4.0 | 2.9 |
| Sixteen notes | 19.2 | 5.1 | 7.4 | 5.3 |
| Heavy sound, 16 notes | 74.4 | 33.7 | 40.9 | 33.5 |
| Heavy sound, filter automated | 43.0 | 21.8 | 25.2 | 22.7 |
| Heavy sound, vibrato on all voices | 42.5 | 26.5 | 25.2 | 22.4 |
| Heavy sound, LFOs on wave position and two morphs | 42.0 | 36.2 | 25.2 | 25.0 |
| Heavy sound, chord stabs four times a second | 44.0 | 43.8 | 26.4 | 26.4 |
| Two oscillators, 8 voices, spread spectral morph (11 types) | 68 to 75 | 12 to 14 | 21 to 29 | 12 to 13 |

All rows: `docs/evidence/candidate-0008-0009/`. Measured at `7591941`. The machine is shared: single values move by a few points, and the change of preset by more.
An earlier series at `90d914f` gave the same picture, except that two of its three values for the change of preset were far off (91.5 and 139.4 beside 76.0).

- **Held and slowly moving chords gain**, most with spread spectral morphs.
- **The first block of a chord gains nothing**, because every new note needs its first wave.
- **The change of preset** gains with KISS FFT (the old engine, which still runs, copies its waves) and next to nothing with a fast transform. The new engine's first block, a chord start,
  costs most of it.
- **G8 is judged on Apple Silicon and stays failed** (61.2 % and 100.6 % at `7729997`). With a fast transform the heavy sound gained an eighth in this series and a sixth in the earlier one,
  the change of preset about 2 %. That would leave the first near its limit, rather above than below, and the second above it. Only a macOS run can tell.

### What would help the change of preset (a trial, not part of the candidate)

Fading the old engine out over 5 ms and then the new one in over 5 ms, so that never two run at once, was tried in a scratch copy of the candidate
(`EngineHost` only, about 25 lines; no vendored file). G8, change of preset, three runs each:

| | Candidate | Candidate with the trial |
|---|---|---|
| KISS FFT | 80.0, 74.3, 77.2 | 53.5, 55.3, 53.2 |
| Fast transform | 93.8, 68.2, 71.8 | 45.8, 48.6, 45.2 |

`host_crossfade`, `host_lifecycle` and 100 rapid changes pass with it. Keys pressed in the first 5 ms still go to the old engine and start again in the new one, so they sound up to
5 ms late, and the two sounds no longer overlap. It needs the owner's approval, tests of its own and a listening test.

Memory: 0.2 MiB more for each engine (144.9 to 145.1 MiB for each further one). G9 stays failed.

## Together with the memory candidate

`candidate/g9-compact-rings` (`012d234`, `docs/G9_CANDIDATE.md` there) was joined with this candidate **in a scratch copy**, as patch 0010. The code does not overlap; four documents do
(`HANDOFF.md`, `PROGRESS.md`, `SOURCE_PROVENANCE.md`, `docs/DESIGN.md`), and both use the patch number 0008.

| | Result (GCC 13.3, Linux x86-64) |
|---|---|
| `verify_upstream` | passes, 19 files differ from the pristine source |
| Complete suite, normally and with the self-check | 52 of 52 each |
| 373 presets and 300 moving sounds against `7729997` | 0 differ |
| Largest first engine (G9, limit 128 MiB) | 125.2, against 154.8 at `7729997` |
| G8: heavy sound, change of preset | 21 and 75 % |
| the same with the trial above | 20 and 52 % |

Numbers: `docs/evidence/candidate-0008-0009/joined-with-g9.txt`. Nothing was pushed as a joined revision; that needs the owner's approval. G8 and G9 stay failed until a macOS run.

## Open

- T-FUZZ (10,000,000 executions of `fuzz_preset`) starts from zero for any new revision. A part of it should run with `-DVCOMPAT_VERIFY_WAVE_REUSE=ON`:
  then a wrong copy is a crash that the fuzzer finds.
- macOS ARM64: build, tests, G8, bit identity with `7729997` there. Linux ARM64 was not run either.
- Everything that was open at `7729997` is still open.
