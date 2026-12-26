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
| G8: heavy sound (limit 50) | 42.2 | 21.0 | 24.5 | 20.6 |
| G8: change of preset (limit 75) | 92.6 | 91.5 | 69.9 | 69.8 |
| Eight notes, one oscillator | 9.7 | 3.1 | 6.1 | 2.9 |
| Sixteen notes | 19.3 | 5.7 | 7.4 | 5.2 |
| Heavy sound, 16 notes | 75.9 | 43.2 | 40.2 | 33.5 |
| Heavy sound, filter automated | 43.2 | 20.0 | 23.9 | 21.2 |
| Heavy sound, vibrato on all voices | 45.6 | 25.2 | 21.9 | 20.3 |
| Heavy sound, LFOs on wave position and two morphs | 42.9 | 37.1 | 25.6 | 21.3 |
| Heavy sound, chord stabs four times a second | 42.6 | 43.1 | 23.7 | 24.7 |
| Two oscillators, 8 voices, spread spectral morph (11 types) | 67 to 77 | 11 to 19 | 20 to 28 | 11 to 13 |

All rows: `docs/evidence/candidate-0008-0009/`. The machine is shared: single values move by a few points, and the change of preset by much more
(candidate: 91.5, 76.0 and 139.4 in three runs).

- **Held and slowly moving chords gain**, most with spread spectral morphs.
- **The first block of a chord gains nothing**, because every new note needs its first wave. That is also why a change of preset gains nothing worth mentioning.
- **G8 is judged on Apple Silicon and stays failed** (61.2 % and 100.6 % at `7729997`). With a fast transform the heavy sound gains about a sixth. That would not
  bring 61.2 % below 50 % with certainty, and nothing here suggests that the change of preset gets below 75 %. Only a macOS run can tell.

Memory: 0.2 MiB more for each engine (144.9 to 145.1 MiB for each further one). G9 stays failed.

## Open

- T-FUZZ (10,000,000 executions of `fuzz_preset`) starts from zero for any new revision. A part of it should run with `-DVCOMPAT_VERIFY_WAVE_REUSE=ON`:
  then a wrong copy is a crash that the fuzzer finds.
- macOS ARM64: build, tests, G8, bit identity with `7729997` there. Linux ARM64 was not run either.
- Everything that was open at `7729997` is still open.
