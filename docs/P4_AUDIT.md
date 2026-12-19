# P4 recovery audit — incomplete specification

The owner accepted P3 and authorized P4 only on 2026-12-19. This audit records
verified facts without treating the abbreviated handoff as the original P4
specification. No host, MIDI adapter or WAV renderer has been implemented.

## Input and scope discrepancy

The received attachment is the P4 authorization/task list. The full original
research handoff it refers to is absent. The workspace attachments contain only
the earlier P3 task and this P4 task. The original research document is explicitly
described by the inherited handoff as outside this repository. It has been
requested from the owner and must stay private when supplied.

Consequently sections 4.9–4.11 cannot yet be read or compared. In particular,
high-resolution MIDI controller mappings, program-change policy, precise host
ownership/saturation contracts, the complete renderer CLI and REF-A comparison
procedure must not be inferred from generic MIDI practice.

The current owner request does settle one discrepancy: publication, retirement,
10 ms equal-power crossfades, audio epochs and targeted allocation/rapid-load
tests belong in P4. Earlier shorthand assigning all swaps to P5 is superseded.
Deterministic seed control and round-trip export stay with their later milestones.

## Preserved baseline and tools

- Branch: `claude/festive-feynman-hlu4ua`.
- Accepted source: `bb8855ae92861f63ab2b7278a9e38242db91b1d0`, matching the remote.
- Initial tracked/untracked worktree: clean. Existing code and build products
  were preserved; both incremental builds reported no compilation work.
- Debian 13 x86-64, glibc 2.41; GCC 14.2 and Clang 19.1.7. CMake 4.5.1,
  Ninja 1.13.2, Python 3.12.14, Git 2.56.1, patch 2.8 and strace 6.13 available.
- Fresh full regression runs: GCC **22/22**, Clang **22/22**. All P3 tests and
  goldens remain unchanged, including upstream verification and both KISS modes.
- Evidence: `evidence/p4/baseline-*.log`. These are functional P3 results, not
  P4 real-time, allocation, retirement, MIDI or reference-comparison results.

## Ownership and callback boundaries inspected

`include/vcompat/preset.h` exposes opaque `PresetDocument` and `BuiltEngine`
owners with out-of-line destructors. `src/core/engine/engine_internal.h` owns
tuning, the engine, three creators and metadata in that order. Reverse member
destruction destroys creators before the engine and tuning afterwards.
`builder.cpp` builds fresh engines under `constructionMutex`; conversion/catalog
paths share that loader-side lock. Nothing here supplies host atomics, retirement
queues or an audio epoch. Destruction currently happens on the caller's thread.

`render_check.cpp` sends notes, processes at most 128 frames per engine call,
inspects raw buffers through safe out-of-line finite checks and restores FP state
with `FpGuard`. It returns metrics, not audio buffers or WAV files. It has no
thread publication, arbitrary-host-block, MIDI-file, controller-order or callback
allocation contract. The current public API must remain usable during P4.

The safe loader objects disable fast-math and LTO; private engine wrappers retain
upstream flags. P4 must preserve this boundary and the private shim include paths.

## Source findings to carry into implementation

| Finding | Source / implication |
|---|---|
| Engine buffer maximum is 128 | `synthesis/framework/common.h`; arbitrary host blocks require bounded chunks and rebased event offsets. Required 127/128/129 events in 300-frame blocks need explicit tests. |
| Channel-specific all-notes-off forwards incorrectly | `synthesis/synth_engine/sound_engine.cpp`: calls `voice_handler_->allNotesOff(channel)`; requires exact channel/timing regression and repair or correct equivalent API. |
| Router processing can allocate/free after graph changes | `framework/processor_router.cpp`: `process` → `updateAllProcessors` → clone/delete/reserve/map operations; construction and warming alone need measurement. |
| Polyphony growth can allocate | `framework/voice_handler.cpp`: `setPolyphony` → `addParallelVoices`; reserved pointer queues are not sufficient proof of preconstructed voices. |
| Oversampling reconfigures DSP | `synth_engine/sound_engine.cpp`: `checkOversampling` → `setOversamplingAmount`; structural changes require loader-side preparation. |
| Live sample/wavetable mutation waits | `producers/sample_source.cpp` and `lookups/wavetable.cpp`: allocation plus `yield` loops; preserve fresh-engine preparation rather than mutating live data. |
| Existing upstream queue is not a thread-safe host queue | `framework/circular_queue.h` uses ordinary indices and dynamically growing reserve; cannot be assumed safe for cross-thread ownership transfer. |
| FP register changes during processing | Existing UB report F5 and P3 guard tests; every host process path must restore the caller's complete FP register. |
| Seed control remains deferred | Existing atomic seed counter permits safe increments, not reproducible sound. P4 must not imply deterministic/reference parity. |

Paths in this table are below `third_party/vital/src/synthesis/` unless already
prefixed. Source findings are not runtime proofs; no new upstream patch was made.
Both KISS modes and the pristine Apple vDSP branch remain preserved.

## P4 / P8 reference dependency

No REF-A executable, target or audio-comparison harness exists in the accepted
repository. Pristine `src/common/load_save.cpp` does contain the original
`LoadSave::jsonToState`, but includes `midi_manager.h` and `synth_base.h` and uses
application/JUCE facilities outside the imported engine closure. Patch 0001
deliberately removes that application-side path. A previously consulted pinned
`synth_base.cpp` scratch copy exists outside the repository; it is not a reference
executable or comparison result.

Possible minimum test-only support must preserve the pinned upstream loader's
behavior and attribution, stay out of shipped targets and avoid importing the
application/network/UI. Its exact independence, event script and null-test rules
cannot be established without the missing original specification. This is an
open investigation, not a conclusion that REF-A is impossible. No comparison
has been performed or passed. Broader P8 parity work is not authorized.

## Resume boundary

Obtain/read the full original specification, reconcile `P4_COMPLETION.md`, then
implement/test the approved P4 architecture. Keep the full private document and
generated demonstration audio outside the public repository. No P5+, DUB MACHINE,
GUI, macOS workflow, merge or reference-accuracy claim is authorized by this audit.
