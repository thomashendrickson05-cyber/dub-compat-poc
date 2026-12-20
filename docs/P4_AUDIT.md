# P4 recovery audit

The owner accepted P3 at `bb8855ae92861f63ab2b7278a9e38242db91b1d0` and on
2026-12-20 authorized **P4 only**, attaching the original research handoff
("DUB MACHINE: Vital Compatibility Engine Research Handoff and Proof-of-Concept
Specification"). This file records the recovery audit performed before any P4 code
was written. The earlier version of this file (commit `cc33d2c`) recorded that the
specification was missing; that blocker is resolved below.

## Specification source

- The attachment did not reach the implementing session's file system. The
  implementing agent used the identical document from the original P0 request in
  its own session record (same title; sections 4.9–4.13 and 5.1 present). The
  document predates implementation; its "nothing is implemented" statements are
  obsolete.
- The full document is private and is **not** committed. This repository quotes
  only what it must: upstream behaviour (which anyone can verify against the
  pinned upstream source) and the P4 test pass rules, paraphrased in
  `docs/P4_COMPLETION.md`.

## Repository and environment (verified)

- Branch `claude/festive-feynman-hlu4ua`; local HEAD = remote =
  `cc33d2c68c105e6b4c42c69e0df350520e7e5988`; clean worktree. Draft PR #1 open.
- Ubuntu 24.04.5 x86-64, glibc 2.39, 4 CPUs, 15 GB RAM, CPU "Intel(R) Xeon(R)
  Processor @ 2.10GHz" (AVX-512 FP16, AMX).
- GCC 13.3.0, Clang 18.1.3 (with `libclang-rt-18-dev` installed for sanitizers),
  CMake 3.28.3, Ninja 1.11.1, Python 3.13, git 2.43, GNU patch 2.7.6, strace 6.8.
- `tools/scripts/verify_upstream.sh`: pass.

## P3 regression baseline

- Clang, fresh build: **22/22 passed**.
- GCC, fresh build: **21/22**: `preset_load` failed on the
  `wavetable_modifiers` exact-state golden.
  - Investigation: the produced state's SHA-256 (`7b828b37…`) is byte-identical
    to the existing override `tests/goldens/ubuntu-24.04/gcc-intel-697xp-c/`,
    which P3 selects only for the two Intel model names it had observed
    (6973P-C, 6975P-C). This CPU reports a generic virtual model name.
  - Disabling glibc's AVX-512, FMA and AVX2 dispatch (`GLIBC_TUNABLES`) did not
    change the state, so the cause is not (only) libm ifunc selection. The root
    cause remains unidentified.
  - Resolution, following P3's "observed models only" rule: the model string was
    added to the exact list in `tests/CMakeLists.txt`. No golden changed and no
    tolerance was introduced. Evidence: `docs/evidence/p4/golden-cpu-profile.json`.
  - After this: GCC **22/22**, Clang **22/22**.

## Implementation inspected

- Public API: `include/vcompat/preset.h` (`readPreset`, `buildEngine`, opaque
  `BuiltEngine`, `renderCheck`, `dumpEngineState`), `import_report.h`.
- Ownership: `BuiltEngine::Impl` (`src/core/engine/engine_internal.h`) owns the
  tuning, the `vital::SoundEngine`, three `WavetableCreator`s and metadata.
  `buildEngine` runs under the process-wide `constructionMutex`; destruction runs
  on the caller's thread. There is no host, publication, queue or epoch yet.
- `render_check.cpp` is a P3 smoke render (metrics only, 128-frame chunks,
  `FpGuard`). It is preserved unchanged.
- Safe loader objects are compiled without fast-math; engine wrappers with
  upstream flags. P4 keeps this split: format parsers (WAV, MIDI file) go into the
  safe half; anything touching `vital::` goes into the engine half.

## Discrepancies between the specification, the abbreviated handoff and the code

| # | Item | Resolution |
|---|---|---|
| D1 | Abbreviated docs placed engine swapping and real-time tests in P5; spec 4.10/5.1 and the owner's P4 request place host, retirement, T-RAPID and T-ALLOC in P4 | P4 scope per owner and spec. Spec's general T-TSAN/T-ASAN/T-UBSAN programme stays P5; the P4 stress tests are additionally run under TSan, ASan and UBSan as the owner requested |
| D2 | Spec 4.10 `requestLoad` returns `bool` | Returns a request id (`uint64_t`, 0 = refused) so tests can prove "final live engine = last request" |
| D3 | Spec 4.10: one *process-wide* builder thread | One builder thread per `EngineHost`; builds stay serialized by the existing process-wide `constructionMutex`. Multi-instance (T-MULTI) is P6 |
| D4 | Spec 4.10 swap: on a new pending engine during a crossfade, push the fading engine to `retired_` immediately | A pending engine is taken only when no crossfade is running (waits ≤ 10 ms) and the previous fading engine has been retired. This avoids cutting a sounding engine abruptly. If `retired_` is full, the finished fading engine is held (not rendered) and the push retried each block; the pending slot itself is the one-slot holdover |
| D5 | Spec does not define `MidiEvent` | `vcompat::MidiEvent{int sampleOffset; uint8_t size; uint8_t data[3];}`, events sorted by offset |
| D6 | Spec 4.9 maps CC121/CC123 to `allNotesOff(sample, ch)`; upstream `SoundEngine::allNotesOff(int sample, int channel)` calls `voice_handler_->allNotesOff(channel)`, i.e. releases **all** channels at sample position = channel index | Bug-compatible: the adapter calls the same upstream function, so playback matches Vital. Documented in DESIGN.md and pinned by a regression test. No upstream patch |
| D7 | Spec 4.11 lists `--deterministic --seed-base` and `--export` | Seeds and round-trip export are P6 (milestone table). The options are recognised and refused with "reserved for P6" (exit 4), never ignored |
| D8 | Spec 4.11 default velocity 0.8 | Raw MIDI carries bytes. Converted as JUCE's `MidiMessage::noteOn(int,int,float)` does (round(v × 127)): 0.8 → 102, 0.5 → 64. The engine receives 102/127, as `sloppy-render` gives |
| D9 | Spec 4.10 rule 4 re-strikes held notes on a new engine | Implemented; the adapter also replays held controller state (pitch wheel, mod wheel, pressure, slide, sustain, sostenuto) before the notes, so a swap during a bend does not jump |
| D10 | T-MIDI requires a REF-A null test; REF-A (spec 4.13) is P8 infrastructure | Investigated separately; see `docs/P4_COMPLETION.md` |
| D11 | P3 profile list excluded this CPU | See baseline above |

## Upstream findings carried into the design

These are below `third_party/vital/src/synthesis/`.

| Finding | Design consequence |
|---|---|
| `kMaxBufferSize` is 128 (`framework/common.h`) | Host splits blocks into ≤ 128-frame chunks and rebases event offsets |
| `ProcessorRouter::process` calls `updateAllProcessors` after graph changes, which clones and allocates | Measured by T-ALLOC; see results |
| `VoiceHandler::setPolyphony` → `addParallelVoices` allocates when polyphony grows | `polyphony` is treated as structural (needs a rebuild), measured by T-ALLOC |
| `checkOversampling` → `setOversamplingAmount` resizes buffers | `oversampling` is structural; the host never calls it on the audio thread |
| Sample/wavetable loaders allocate and spin (`yield`) | Only fresh engines are ever modified, on the builder thread |
| `framework/circular_queue.h` is not a cross-thread queue | The host uses its own fixed-capacity SPSC queues |
| `SoundEngine::process` sets FTZ/DAZ and never restores | Host saves and restores the full FP control register around every `process` |
| Engine construction consumes the global random seed counter | Renders are not deterministic across histories; P6 |

No upstream file was modified for this audit.
