# P4 completion checklist: engine host, MIDI adapter, offline renderer

The owner accepted P3 and authorized **P4 only** (2026-12-19; the original specification
was supplied privately and reconfirmed on 2026-12-20). This checklist maps every P4
requirement from the owner's request and the specification (sections 4.9–4.11, the P4
row of the milestone table and the T-MIDI / T-ALLOC / T-RETIRE / T-RAPID rows of the
test catalog) to its implementation and real evidence. The full specification is not in
this repository; only the facts needed to judge each row are paraphrased.

Status words: **pass** = a test ran and met the stated rule (output linked);
**done** = implemented and exercised by a passing test listed in the same row;
**partial** / **not done** = stated plainly with the reason.

Evidence folder: `docs/evidence/p4/`. Commit for every result below: see the newest
`PROGRESS.md` entry (the evidence logs were produced from that tree).

## Milestone rule (specification P4 row)

> T-MIDI, T-RETIRE, T-RAPID and T-ALLOC pass on Linux. `compat-render` renders every
> fixture with finite output.

| Part | Status | Evidence |
|---|---|---|
| T-MIDI | **pass** (mock, timing, real-engine script, REF-A null test 8/8 bit-identical) | `ctest-gcc-p4-verbose.log` (tests 23, 25, 34), `refa-null-midi.log` |
| T-RETIRE | **pass** (GCC, Clang, ASan/UBSan, TSan) | test 27 in each suite log; `tsan-retire.log` |
| T-RAPID | **pass**: 100 loads while playing (GCC, Clang, ASan/UBSan, TSan); 1,000 under TSan (0 reports) and 1,000 with allocation counting (0 allocations) | test 30; `tsan-rapid100.log`, `tsan-rapid1000.log`, `gcc-rapid1000.log` |
| T-ALLOC | **pass**: 24/24 fixtures, zero allocations and frees in `process` after warm-up and also during warm-up (GCC, Clang; ASan build counts operator new) | test 29 |
| Every fixture renders, finite | **pass**: 24/24 through `compat-render`, WAV parsed independently | test 32 (`render_fixtures`) |

## Engine host (specification 4.10; owner phase 2)

| Requirement | Implementation | Status / evidence |
|---|---|---|
| `EngineHost` with prepare / lifecycle | `include/vcompat/engine_host.h`, `src/core/engine/engine_host.cpp` | done; `host_lifecycle` 272 checks |
| Sample-rate and block-size handling, arbitrary host block lengths | `prepare(rate, maxBlock)` validates (`src/core/host_checks.cpp`); blocks 1…maxBlock | done; lifecycle (prepared for 512: blocks 0, 1, 127, 128, 129, 255, 256, 257, 300, 511, 512, 200 random sizes, and 4096, which renders correctly although the documented contract is `[0, maxBlock]`), `render_fixtures` rates 22.05/44.1/48/96 kHz with blocks 1, 64, 129, 300, 4096 |
| Internal processing chunks (128 = upstream `kMaxBufferSize`) | `src/core/chunk_scheduler.h` | done; `host_timing`, `host_midi_mock` |
| Stereo rendering | `process(float* const* out, n, events)` writes L/R | done |
| Fresh engine via the existing P3 loader, built off the audio thread | builder thread per host: `readPreset` → `buildEngine` (P3 code, unchanged) | done; `host_lifecycle`, `host_retire` |
| Safe publication / ownership transfer | atomic pending slot, taken by the audio thread only | done; `host_retire`, `host_rapid_100`, TSan clean |
| Pending-engine replacement | builder exchanges the pending slot; the superseded engine is destroyed by the builder | done; `host_retire` (`pendingSuperseded == 1`, `destroyedByBuilder == 1`) |
| Bounded, preallocated retirement queue; saturation | `src/core/spsc_queue.h` (capacity fixed at construction); a full queue holds the finished engine and retries each block, and no new swap starts meanwhile | done; `host_saturation` (capacity 1: 24 full blocks, 10 deferred swaps, last request still wins) |
| Destruction never on the audio thread | `serviceRetired()` deletes only engines whose retirement epoch is older than the current audio epoch | done; `host_retire`, rapid (`destroyedOnAudio == 0`) |
| Audio-epoch instrumentation | epoch incremented once per `process`; lifetime observer records thread, epoch at retirement and at destruction | done; `host_retire`, rapid (`audioEpoch == blocks`) |
| 10 ms equal-power crossfade | sine/cosine table, exact endpoints; 480 samples at 48 kHz | done; `host_crossfade` 976 checks |
| FP control register preservation and restoration | save MXCSR → set FTZ/DAZ for processing → restore before return | done; `host_lifecycle` sets three different caller MXCSR modes, checks each is restored after `process`, and that FTZ/DAZ were set inside |
| Numeric parameter updates through a queue | `setControl(index, value)` validated in the safe half (finite, range, integer for indexed); SPSC queue applied at chunk start; structural controls (`oversampling`, `polyphony`) refused (they need a rebuild) | done; lifecycle, T-ALLOC (3,750 changes per fixture) |
| No audio-thread locks, file access, allocation, blocking or destruction | design + T-ALLOC + T-RETIRE + TSan | pass for allocation/free (counted), destruction (observed thread); locks/blocking by code review: `process` takes no mutex, waits on nothing |
| Preserve both KISS modes and vDSP | FFT code untouched in P4 | done; `fft_patch_kiss_fixed`, `fft_patch_kiss_upstream` pass; vDSP not built (no macOS run, by rule) |
| Upstream changes only through patches | patch 0007 (decimator stage preparation) with Reason/Upstream/Test header | done; `verify_upstream.sh` PASS before every commit |

## MIDI adapter (specification 4.9; owner phase 3)

`src/core/midi_adapter.h`, a template over the engine type (mirrors upstream
`MidiManager`; GPL-3.0-or-later). Test: `host_midi_mock` (recording mock, 118 checks).

| Message | Mapping (as upstream) | Status |
|---|---|---|
| Note on / off, velocity, release velocity | `noteOn(note, vel/127, sample, ch)`, `noteOff(note, lift/127, sample, ch)` | done |
| Note-on velocity 0 | note-off with lift 0 | done |
| Poly aftertouch | `setAftertouch(note, v/127, sample, ch)` | done |
| Channel pressure, with/without LSB (CC 0x66) | `setChannelAftertouch` with 14-bit combination | done |
| Pitch bend 0, 8192, 16383 | `setZonedPitchWheel(2·v/16383 − 1, ch, ch)`, as upstream `MidiManager` | done |
| Mod wheel CC1 | `setModWheel` | done |
| Sustain CC64, sostenuto CC66 | sustain/sostenuto on/off at ≥ 64 | done |
| Slide CC74 with/without LSB (CC 0x6A) | `setChannelSlide` | done |
| All sounds off CC120 | `allSoundsOff` | done |
| Reset controllers CC121, all notes off CC123 | upstream `allNotesOff(sample, ch)`, bug-compatible (releases every channel; DESIGN 12, finding H1) | done, documented |
| Program change, bank select CC0/CC32, soft pedal CC67 | ignored, as upstream; counted and reported | done |
| Other controllers, system messages | not used by upstream for sound (MIDI learn only); counted as `unsupported_*` and reported, never approximated | done |
| Channel handling | channel passed to the engine (MPE-style zones as upstream) | done |
| Event ordering, sample-accurate offsets across chunks | offsets clamped and ordered, counted if out of order | done; positions 127/128/129 and 255/256/257/299 in 300-sample blocks |
| MIDI file playback | `src/core/midi_file.cpp`: SMF format 0/1, PPQ, tempo map, running status, note-off-before-note-on at equal ticks (as JUCE) | done; `render_formats` (parser and rejections), `render_midi` |

## `compat-render` (specification 4.11; owner phase 4)

`tools/compat-render/main.cpp`; WAV writer `src/core/wav_writer.cpp`; analysis
`src/core/render_analysis.cpp`. Tests: `render_fixtures`, `render_cli`, `render_midi`,
`render_formats`.

| Requirement | Status |
|---|---|
| Load `.vital`, single notes and chords (`--notes`), MIDI files (`--midi`) | done |
| `--rate`, `--block`, `--bpm`, `--length`, `--tail`, `--velocity`, `--release-velocity`, `--channel` | done, strictly validated (`render_cli`: 26 invalid-value cases and 5 option conflicts exit 4) |
| FFT reporting and verification (`--fft` must match the build) | done |
| JSON import + render report (`--report`) | done (options, import report, render metrics, MIDI and adapter counters, allocations, host statistics) |
| Stereo 32-bit float WAV, minimal writer, no JUCE | done; parsed independently by `render_tests.py` |
| Deterministic seeds (`--deterministic`, `--seed-base`) and round-trip export (`--export`) | **reserved for P6**: recognised and refused with exit 4 and "reserved for milestone P6"; never ignored |
| Detect invalid input (exit 4), unsupported presets (exit 2), non-finite output (exit 3), unexpected silence (exit 5), excessive level (exit 6), processing failure (exit 4) | done; `render_cli` |
| Never normalize / limit / alter output | done; peaks of exactly 2.1 are upstream's own output clamp, kept |

## Tests requested by the owner (phase 5)

| Test | Rule | Result |
|---|---|---|
| T-MIDI mock | recorded calls, arguments and in-chunk offsets equal the 4.9 table | **pass**, 118 checks |
| T-MIDI timing | events at 127/128/129 inside 300-sample blocks | **pass**: onset delay 0 frames in all 6 layouts × 8 positions |
| T-MIDI real engine | scripted SMF with every mapped type through the real engine; exact adapter counters, finite, non-silent, silent after all-sound-off | **pass** at blocks 300, 128, 1 |
| T-MIDI REF-A null test | residual ≤ −90 dBFS vs upstream's own path, same FFT | **pass**, 8/8 cases bit-identical (residual −∞ dB); random-free fixtures only (seed control is P6); negative controls detect a 4-sample timing change (−52.5 dBFS). See `reference/README.md` |
| T-ALLOC | every valid fixture, 1 s warm-up + 10 s measured, notes, 16-note chords, sustain, bend, mod wheel, aftertouch, numeric changes; zero allocations/frees in `process` after warm-up | **pass**, 24/24, 0/0; warm-up also 0/0 after patch 0007 (before it: 1 allocation of 4,112 B at 4x and 8,208 B at 8x oversampling, first block) |
| T-RETIRE | destructor thread and epoch; superseded pending engines destroyed by the builder | **pass** |
| T-RAPID 100 | ≥ 100 loads while playing: final engine = last request, finite, no skipped blocks, no audio-thread allocation, no leaks | **pass** (GCC/Clang: allocations 0; ASan leak check clean) |
| T-RAPID 1,000 under TSan (smaller fixture) | as above, no TSan reports | **pass**: 1,000 built, 1,001 swaps, 1,000 crossfades, 770,208 blocks, nonfinite 0, 0 TSan warnings (2,062.6 s); allocations counted separately in the GCC build: 0 allocations, 0 frees over 1,000 loads |
| Offline renders | every valid fixture: WAV structure, rate, channels, frames, finite, audible | **pass**, 24/24; plus pitch (MIDI 69 = 440.01 Hz at 48 kHz, 440.12 Hz at 44.1 kHz) |
| 22 P3 regressions | unchanged | **pass** in every suite (GCC, Clang); ASan: see sanitizer row |
| Boundary, failure-path, saturation, variable-block, lifecycle | — | **pass** (`host_lifecycle`, `host_saturation`, `render_cli`, `render_formats`) |
| GCC 13.3 | — | **34/34** |
| Clang 18.1 | — | **34/34** |
| ASan + UBSan | no sanitizer report | **0 reports**; 32/34 pass; `preset_load` fails only on two exact wavetable golden hashes, which are compiler/flag-profile specific and were excluded from P3's sanitizer runs for that reason; `shim_no_file_access` aborts because LeakSanitizer cannot run under strace and passes with `detect_leaks=0` |
| TSan | no TSan report on host stress tests | **0 reports**: lifecycle, timing, crossfade, retire, saturation, MIDI mock, rapid 100, rapid 1,000 |

## P4/P8 reference dependency (owner's explicit question)

T-MIDI's real-engine row asks for a null test against REF-A, while REF-A is P8
infrastructure. Resolution: the **minimum** REF-A subset was built (`reference/`,
test-only, external sources, never shipped) and the T-MIDI null test was performed. The
broader P8 programme (all fixtures, REF-B, `parity.yml`, `PARITY_REPORT.md`, T-LOAD
reference dumps) was **not** started. Presets with randomness cannot be null-tested until
P6 seed control exists.

## Owner's additional request: demonstrations

| Requirement | Status |
|---|---|
| Eight original 48 kHz stereo demos from the engine (saw, dub chord stab, pad, 3-osc unison, wavetable sweep, modulated chord, delay + reverb, MIDI progression) | **done**: `tools/demos/make_demos.py` (original presets edited from the engine's default document, original wavetables and MIDI) |
| Untouched technical renders and a separate, clearly labelled listening-safe set | done (technical: float32 raw; listening-safe: one constant gain to −6 dBFS peak, 24-bit) |
| Presets, MIDI files, commands, README, hashes | done; ZIP outside the repository; `docs/evidence/p4/demos-*` |
| No other synthesizer / private presets | done; every sample comes from `compat-render` |

## Not claimed

- **Sound accuracy** beyond the random-free REF-A null test: not verified for the other
  fixtures, for presets from real users, or against vDSP/macOS (no macOS run, by rule).
- **Determinism** of presets with random elements across processes or hosts (P6).
- Multi-instance hosts (T-MULTI), the general sanitizer programme over all fixtures, and
  architecture comparisons (P5+).
