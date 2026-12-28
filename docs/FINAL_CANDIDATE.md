# Final engine candidate: five improvements on one branch

Branch `candidate/final-engine`, 2026-12-27. **Final candidate revision: `a28b8ee2d653bf24c3f501b1b025040f20403e25`.** Later commits change no engine code, only tools, the macOS workflow, documents and evidence.
**A proposal for the owner, not adopted.** DUB MACHINE keeps using `7729997` until the owner approves another revision. One macOS run was done for it (below: not passed as a whole), no fuzzing.

The candidate of 2026-12-26 (`3af24b9`, its last commit is `candidate/final-engine-checkpoint-1`) had four improvements. On 2026-12-27 the owner approved the fifth, the repair for very short notes. Everything below was
**done again with it**; what is from the day before says so.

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

**Musical check** with three generated sounds, before and after, by measurement on 2026-12-26, without change 5, which does not concern held notes (the owner has not listened yet):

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

**ARM64, emulated** (GCC 13 for `aarch64`, run with QEMU; not a Mac, not Apple's compiler or Fourier transform): the MIDI model, `ring_storage` (49,581,498 checks), wave reuse and five modes of `test_engine_host` pass; 233 presets and 100 moving sounds are bit-identical to an ARM64 build of `7729997`.
`evidence/final-candidate/arm64-emulated.txt`.

`verify_upstream` passes.

## Inside DUB MACHINE

DUB MACHINE, built with this engine in a scratch copy: its complete regression, 113 groups, passes in two builds (GCC; Clang with FMA). 31 groups also ran under the address and undefined-behaviour checks and 13 under the thread check, without a report. 90 projects and 66 library sounds written with one engine open bit-identically with the other, in both
directions. 70 more sounds made for it are bit-identical with both engines.

## Speed and memory

This computer only, 48 kHz, 128 samples, median of three runs, 99 of 100 blocks at or below; per cent of a block's time. Measured on 2026-12-27 with nothing else running; the computer was a little slower than the
day before, for both revisions. All runs of both days: `evidence/final-candidate/bench_engine.tsv`.

| | `7729997` | Final candidate | `7729997`, fast transform | Final candidate, fast transform |
|---|---|---|---|---|
| G8 heavy sound (limit 50) | 45.6 | **21.8** | 25.8 | **21.1** |
| G8 change of preset (limit 75) | 136.5 | **54.3** | 68.4 | **41.4** |
| Eight notes, one oscillator | 11.1 | 3.6 | 4.5 | 3.3 |
| Sixteen notes | 22.2 | 6.0 | 10.8 | 5.6 |
| G9 first engine, worst case, MiB (limit 128) | 154.7 | **125.2** | 156.5 | **126.9** |
| First engine, usual case, MiB | 145.6 | 114.4 | 147.4 | 116.2 |
| Each further engine, usual case, MiB | 144.9 | 113.7 | 144.9 | 113.7 |

The change of preset scatters most: 115 to 164 for `7729997`, 52 to 63 for the candidate (day before: 88 to 94, and 50 to 55).

"Fast transform" is a build with FFTW, for measuring only. Apple's transform is a fast one too, so these two columns are the better guess for a Mac, not a
prediction. The change of preset gains with both; the heavy sound gains much less with a fast transform. G9 has only 1 MiB of room there.

## On Apple Silicon

Run 52177824930, 2026-12-27, one start, GitHub's virtual Apple M1. **Not passed as a whole**, by the rules written down before it (`APPLE_SILICON_PLAN.md`). Evidence: `evidence/final-candidate/macos-52177824930/`.

| | Result |
|---|---|
| Complete suite | passes: 54 of 54, 4 of them skipped as on every Mac. With them the changes of preset, short notes, no memory taken on the audio thread, 32 of 32 renders the same inside JUCE 8 |
| Address and undefined-behaviour checks | pass, 54 of 54 (the same 4 skipped), no report |
| Thread check | **not run**: GitHub had no machine. Clean on Linux |
| Same sound as `7729997` on the same Mac | **gate failed: 2 of 373 presets differ**; 300 of 300 moving sounds are identical |
| G8, heavy sound, limit 50 % | **not passed, not settled.** Same Mac in turn: `7729997` 58.1, 67.5, 81.7; candidate 54.9, 49.9, 81.4 (median 54.9). On the second Mac 12.8 for the candidate |
| G8, change of preset, limit 75 % | below: 54.9, 58.2, 52.2; second Mac 17.6. `7729997`: 116.9, 113.1, 112.6 |
| G9, first engine, limit 128 MiB | below: 108.9, 126.6, 102.9; second Mac 113.4. `7729997`: 99.0, 144.6, 158.6. The method scatters: memory left from the step before is used again and not counted |

The first Mac was disturbed: single blocks of *silence* and of one note took five to seven times their time there. So its heavy-sound numbers say little about either engine.

**The two presets** (`filter_m6_s2`, `filter_m6_s5`, the comb filter's two "negative flange" styles): the largest difference is 0.0000002 of full scale, 140 dB below the sound. Reproduced on Linux with Clang for ARM64: the same two differ,
and 16 of 16 other settings of these two styles (139 to 149 dB below); 32 of 32 settings of the other four styles are identical. With reordering of arithmetic switched off in the compiler (`-fno-associative-math -ffp-contract=off`) both
revisions are identical again. So it is rounding: patch 0010 changes the code next to that calculation, and under upstream's `-ffast-math` the compiler then groups it differently. It is no wrong read of the smaller buffer.
The earlier emulated ARM64 comparison was built with GCC and could not show it.

**Accepted exception (owner, 2026-12-28), narrowly defined:** only the comb filter's two negative flange styles (model 6, styles 2 and 5), on ARM64, between `7729997` and `a28b8ee`, at the measured size of 138.6 to 149.2 dB below the signal, as long
as the evidence above is kept. It is no general tolerance. These sounds are not bit-identical, and `compare_presets.py` stays strict and keeps listing them. Any other or larger difference is a fault.

## Open

- **G8 and G9 stay failed**: the heavy sound is not settled on a Mac, and the revision is not adopted.
- Thread check on macOS.
- **T-FUZZ** (10,000,000 executions of `fuzz_preset`) was not started. It begins with zero on the revision that the owner approves. A part of it should run with
  `-DVCOMPAT_VERIFY_WAVE_REUSE=ON`: then a wrongly copied wave is a crash that the fuzzer finds.
- A listening test of change 4.
- A sound with a very long sample or many wavetables of its own still needs more than 128 MiB.
- Known and accepted limits of change 4: `DESIGN.md` section 19.
- Everything that was open at `7729997` is still open.

## Recommendation

Use this revision as the final one, in this order: a listening test and a measurement on the owner's Mac, the owner's decision to adopt it, and only then the long fuzz test.
