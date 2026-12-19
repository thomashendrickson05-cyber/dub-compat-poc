# P4 requirement checklist — not complete

The owner accepted P3 and authorized P4 only on 2026-12-19. This preliminary list
maps the received P4 task to current evidence. The promised full original research
specification is missing. Its sections 4.9–4.11 and full acceptance criteria must
be read and reconciled before this can be an original-spec completion checklist.
No P4 implementation or P4 acceptance pass is claimed.

| Requirement | Status / evidence |
|---|---|
| Read original full research specification | **Blocked: not received.** Owner asked to provide it; do not publish it. |
| Read listed repository documents and inspect P3 API, ownership, tests | Done for received material; `P4_AUDIT.md` records findings. Comparison against original spec remains blocked. |
| Verify branch, worktree, remote and tools | Done: clean accepted `bb8855ae92861f63ab2b7278a9e38242db91b1d0`, matching remote; tools listed in audit/progress. |
| Preserve all 22 P3 regressions | Fresh GCC and Clang **22/22** each; `evidence/p4/baseline-ctest-{gcc,clang}.log`; tests/fixtures/goldens unchanged. |
| Record P4-only approval and scope discrepancy | Done: AGENTS, HANDOFF, README, DESIGN, UB report and progress updated; P5+ remains unapproved. |
| EngineHost prepare/lifecycle, sample rate, block sizes, stereo and internal chunks | Not implemented; exact contracts await original sections 4.9–4.11. |
| Fresh off-audio-thread preset preparation | Existing P3 loader builds fresh engines; host integration not implemented. |
| Safe publication/ownership, pending replacement, bounded retirement and saturation | Not implemented; no epoch/lifetime/queue-safety result. |
| Audio epoch instrumentation and non-audio destruction | Not implemented; T-RETIRE pending. |
| 10 ms equal-power crossfades and FP register restoration | Not implemented for a host; existing P3 smoke guard is preserved. |
| Numeric updates through appropriate bounded queues | Not implemented; permitted update classifications/contracts await specification. |
| No callback locks/files/allocations/frees/blocking/destruction | Not verified; source hazards documented in audit and UB report. |
| Preserve FFT modes and upstream patch/integrity procedure | Preserved; baseline verifier and both KISS regression modes pass. No upstream files changed. |
| MIDI notes, zero-velocity note-on, velocity/lift, poly/channel pressure, bend | Not implemented; exact section 4.9 mappings needed. |
| MIDI modulation, sustain/sostenuto, high-resolution controllers and resets | Not implemented; unsupported behavior must be reported. |
| MIDI all-sounds/all-notes-off, program change and channel policy | Not implemented; upstream forwarding defect recorded for regression/repair. |
| MIDI ordering and offsets including 127/128/129 in 300 frames | T-MIDI mock/timing tests not implemented. |
| Standard MIDI-file parser/playback | Not implemented. |
| compat-render notes/chords/MIDI; rate/block/BPM/durations/velocity/channel | Not implemented; CLI contract awaits original section 4.11. |
| FFT reporting/verification and structured import/render reports | Not implemented in renderer; existing P3 import reports preserved. |
| Stereo float32 WAV writer without full JUCE | Not implemented. |
| Explicit deferred options, strict arguments and renderer failure detection | Not implemented; no fake/ignored arguments introduced. |
| Preserve raw audio without normalization/limiting | No P4 renders yet; required policy retained. |
| T-MIDI recording mocks, exact mappings and real-engine script | Not run. |
| T-MIDI REF-A null comparison / limited P8 dependency | Not run; initial dependency inspection in `P4_AUDIT.md`, exact original comparison protocol missing. |
| T-ALLOC every fixture: 1 s warm-up + 10 s measured, notes/chords/controllers/updates | Not run; zero callback allocations/frees not claimed. |
| T-RETIRE thread IDs, epochs, superseded pending ownership/destruction | Not run. |
| T-RAPID ≥100 loads playing / 1,000-request TSan stress and final engine | Not run; no finite/continuity/leak/allocation assertion passed. |
| Render every valid P3 fixture; verify WAV structure/rate/channels/frames/audio | Not run; P3 metric-only smoke renders do not satisfy this criterion. |
| Queue saturation, variable block, lifecycle and failure-path tests | Not implemented. |
| P4 GCC/Clang builds and ASan/UBSan/TSan checks | Not run; only preserved P3 GCC/Clang baselines have been rerun. |
| CPU/memory measurements and allocation/retirement counts | Not collected for P4. |
| Eight original 48 kHz stereo demonstrations from actual engine | Not generated. Saw, dub chord, pad, three-oscillator unison, wavetable sweep, modulated chord, delay/reverb and MIDI progression pending. |
| Demo presets/MIDI/commands, optional listening-safe copies and private ZIP | Not generated; public repository will not contain demo audio/private material. |
| Architecture/deviation/provenance/handoff documentation | Recovery audit updated; implementation and completion evidence still pending. |
| Checkpoints, verifier before commits, same branch, final Linux CI and draft PR | Recovery documentation/evidence checkpoint only; current revision and CI are in git/PR. P4 completion verification remains pending. No merge, force push or macOS workflow. |
| Final 14-item owner report and stop at P4 | Not ready; report must distinguish rendering, real-time safety, determinism and measured reference accuracy. |

The immediate blocker is missing specification text, not missing permission to
work on P4. P5 and later, DUB MACHINE integration, GUI work, private presets,
repository visibility changes, macOS runs and merging remain outside scope.
