# Final engine candidate: five improvements on one branch

Branch `candidate/final-engine`, 2026-12-27. **Final candidate revision: `a28b8ee2d653bf24c3f501b1b025040f20403e25`.** Later commits change no engine code, only tools, the macOS workflow, documents and evidence.
**A proposal for the owner, not adopted.** DUB MACHINE keeps using `7729997` until the owner approves another revision. No macOS run was done for it and no fuzzing.

The candidate of 2026-12-26 (`3af24b9`, its last commit is `candidate/final-engine-checkpoint-1`) had four improvements. On 2026-12-27 the owner approved the fifth, the repair for very short notes. Everything below was
**measured again with it**; numbers of the day before are marked.

## What is in it

| | Change | Where | Prepared by |
|---|---|---|---|
| 1 | An oscillator copies its wave while everything it is calculated from is the same | patch 0008 | `candidate/engine-performance-rt-safety` (`1c723f9`), `CANDIDATE_0008_0009.md` |
| 2 | Voices with cyclic modulation get their memory before the engine is published, not on the audio thread | patch 0009 | the same |
| 3 | Delay buffers store three samples twice instead of all of them | patch 0010 (0008 on its own branch, content unchanged) | Codex, `candidate/g9-compact-rings` (`012d234`), `G9_CANDIDATE.md`, `G9_FOLLOWUP.md` |
| 4 | A change of preset fades the old engine out and then the new one in; one engine renders at a time | `EngineHost`, `MidiAdapter`, `chunk_scheduler.h`: project code, no vendored file | this branch, `DESIGN.md` section 19 |
| 5 | A very short note struck just before or during a change of preset is not lost, whether the key or a pedal ends it | `MidiAdapter`, three lines of `EngineHost` | this branch, `DESIGN.md` section 19 |

All candidate branches and the pinned revision are untouched. The public functions, the preset format, stored results and thresholds are unchanged. One public constant was added, `kFadeOutSeconds`.
`verify_upstream` passes: 19 files differ from the pristine source, all through the patches 0001 to 0010.

## What changes for the listener

Changes 1 to 3 change no sample. Change 4 changes the first 10 ms after a new preset, and nothing after them:

- The old sound fades out within 2.7 ms (44.1 and 48 kHz, usual block sizes), then the new one fades in. They no longer overlap, so there is a dip of a few milliseconds between two held sounds.
- A key pressed in exactly those milliseconds sounds only in the new sound, after 2.7 to 2.9 ms with usual block sizes and 5.02 ms at the most.
- A note of a few milliseconds that is struck up to 10 ms before the change or during it is played by the new sound, as briefly as possible. Without change 5 it could be missing (sustain pedal) or up to 24 dB too quiet.
- The same happens whenever the host loads a new engine, also for the same preset with an edited structure.

## Is everything else the same sound?

Compared with a build of `7729997`, sample by sample, Linux x86-64:

| Build | Presets | Moving sounds |
|---|---|---|
| GCC 13.3 | 373 play, 463,017,154 bytes, **0 differ** | 300 (seed 1), 543,991,784 bytes, **0 differ** |
| GCC 13.3 with the self-check | the same presets, **0 differ** | 300 others, 554,825,464 bytes, **0 differ** |
| Clang 18 with FMA | the same presets, **0 differ** | 300 others, 549,587,128 bytes, **0 differ** |

**Changes of preset** (`tools/identity/after_change.py`): 400 changes between random pairs of 175 presets, with held notes. After the change (159,870,720 bytes) **0 differ**.
During the fade-in 356 of them differ, as intended.

## Notes and pedals

| Test | Checks | Failed |
|---|---|---|
| `host_midi_mock`: 19,000 random performances around changes against a model of keys and pedals; 53,606 notes struck during a fade and 78,878 just before one | 14,193,315 | 0 |
| `changeover`: 19 situations, 27 rates and block sizes, 10 pairs of sounds; compared bit for bit with an engine started at that moment | 23,529 | 0 |
| `changenotes`: delays, 126 short notes around changes, 90 struck just before one, 132 changes in random playing | 4,627 | 0 |
| `host_crossfade`, `host_timing`, `host_lifecycle`, `host_saturation`, `host_retire` | 976, 193, 275, 17, 41 | 0 |

**Would a mistake be noticed?** 24 faults were put into the code of changes 4 and 5 on purpose, one at a time (2026-12-27). 23 make at least one of the first three tests or `host_crossfade` fail. The remaining one takes away a line that has
had no effect since change 5, because a second release of a note is ignored one step later as well. All of them, and the sixteen of the day before: `evidence/final-candidate/deliberate-faults.txt`.

**Everything at once** (`tools/stress`): several instances, each with a new preset every 5 to 400 ms of sound, notes from one sample to a second and a half, up to 40 keys, both pedals, wheels, four sample rates. Four runs with two to six
instances (GCC, Clang, address and undefined-behaviour check, thread check): 505 changes, 7,256 notes, 5,114 of them short. No memory call in the audio call, every sample finite, no report, and nothing sounds
after the last key and pedal are up. `evidence/final-candidate/stress.txt`.

**Musical check** with three generated sounds, before and after, by measurement (the owner has not listened yet):

- A chord struck together with the change reaches its level 2 to 4 ms later.
- A bass or chord held through the change is 2.5 to 4 dB quieter in the first 20 ms, 10 dB if a slowly rising pad follows.
- The click of the old sound is smaller: -66 dB instead of -50 dB above 2 kHz for a low chord.

## Tests

The engine's complete suite, all of `ctest`, the timing tests alone afterwards; engine code exactly `a28b8ee`, 2026-12-27:

| Build | Result |
|---|---|
| GCC 13.3 | 52 of 52, timing 2 of 2 |
| GCC 13.3, self-check on (`VCOMPAT_VERIFY_WAVE_REUSE`) | 52 of 52, timing 2 of 2 |
| Clang 18 | 52 of 52, timing 2 of 2 |
| GCC 13.3, `kiss_upstream`, self-check on | 49 of 49, timing 2 of 2 |
| Clang 18, address and undefined-behaviour checks, self-check on | 52 of 52, timing 2 of 2, no report |
| Clang 18, thread check | 50 of 52, timing 2 of 2; the two that count memory (`host_alloc`, `host_cycles`) cannot run under this check and are skipped. No report |

Under the thread check `host_changenotes` first met its limit of 900 s, because other jobs used the machine. Alone it passes in 543 s. The limits of the two longest tests of the change of preset are longer now
(`c06dc9f`, no check changed).

`host_multidet` compares with an engine that starts at the frame of the change. A replacing engine now starts one chunk later, so the start of its reference was moved on 2026-12-26 (`83b26b8`, test only). It still
compares bit for bit; no threshold and no stored result was changed.

**ARM64, emulated** (GCC 13 for `aarch64`, run with QEMU; not a Mac, not Apple's compiler or Fourier transform): the MIDI model, `ring_storage` (49,581,498 checks), wave reuse and six modes of `test_engine_host` pass; 233 presets and 100 moving sounds are bit-identical to an ARM64 build of `7729997`.
`evidence/final-candidate/arm64-emulated.txt`.

`verify_upstream` passes.

## Inside DUB MACHINE

DUB MACHINE's unified instrument and the experimental plug-in, built with this engine in a scratch copy: its complete regression passes in two builds (GCC; Clang with FMA), its longest tests also under
the address, undefined-behaviour and thread checks. Projects and library sounds written with one engine open bit-identically with the other, in both directions.

## Speed and memory

This computer only, 48 kHz, 128 samples, median of three runs, 99 of 100 blocks at or below; per cent of a block's time. All runs: `evidence/final-candidate/bench_engine.tsv`.

| | `7729997` | Final candidate | `7729997`, fast transform | Final candidate, fast transform |
|---|---|---|---|---|
| G8 heavy sound (limit 50) | 44.7 | **20.2** | 24.8 | **19.8** |
| G8 change of preset (limit 75) | 91.2 | **50.5** | 65.8 | **45.0** |
| Eight notes, one oscillator | 9.8 | 3.2 | 3.6 | 2.9 |
| Sixteen notes | 20.9 | 4.7 | 6.7 | 5.3 |
| G9 first engine, worst case, MiB (limit 128) | 154.7 | **125.1** | 156.5 | **127.0** |
| First engine, usual case, MiB | 145.6 | 114.5 | 147.5 | 116.3 |
| Each further engine, usual case, MiB | 144.9 | 113.7 | 144.9 | 113.7 |

"Fast transform" is a build with FFTW, for measuring only. Apple's transform is a fast one too, so these two columns are the better guess for a Mac, not a
prediction. The change of preset gains with both; the heavy sound gains much less with a fast transform. G9 has only 1 MiB of room there.

## Open

- **G8 and G9 are judged on Apple Silicon and stay failed** until a macOS run has shown otherwise. All numbers here are from Linux.
- macOS ARM64: build, tests, bit identity, speed, memory.
- **T-FUZZ** (10,000,000 executions of `fuzz_preset`) was not started. It begins with zero on the revision that the owner approves. A part of it should run with
  `-DVCOMPAT_VERIFY_WAVE_REUSE=ON`: then a wrongly copied wave is a crash that the fuzzer finds.
- A listening test of change 4.
- A sound with a very long sample or many wavetables of its own still needs more than 128 MiB.
- Known and accepted limits of change 4: `DESIGN.md` section 19.
- Everything that was open at `7729997` is still open.

## Recommendation

Use this revision as the final one, in this order: one macOS run with it (G8, G9, bit identity), a listening test, the owner's decision to adopt it, and only then the long fuzz test.
