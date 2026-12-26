# Final engine candidate: four improvements on one branch

Branch `candidate/final-engine`, 2026-12-26. Tested code: `3af24b9c4bbca5b2903fd53c48e32812b8df97e7`; later commits are tools, documents and evidence.
**A proposal for the owner, not adopted.** DUB MACHINE keeps using `7729997` until the owner approves another revision. No macOS run was done for it and no fuzzing.

## What is in it

| | Change | Where | Prepared by |
|---|---|---|---|
| 1 | An oscillator copies its wave while everything it is calculated from is the same | patch 0008 | `candidate/engine-performance-rt-safety` (`1c723f9`), `CANDIDATE_0008_0009.md` |
| 2 | Voices with cyclic modulation get their memory before the engine is published, not on the audio thread | patch 0009 | the same |
| 3 | Delay buffers store three samples twice instead of all of them | patch 0010 (0008 on its own branch, content unchanged) | Codex, `candidate/g9-compact-rings` (`012d234`), `G9_CANDIDATE.md`, `G9_FOLLOWUP.md` |
| 4 | A change of preset fades the old engine out and then the new one in; one engine renders at a time | `EngineHost`, `MidiAdapter`, `chunk_scheduler.h`: project code, no vendored file | this branch, `DESIGN.md` section 19 |

All candidate branches and the pinned revision are untouched. The public functions, the preset format, stored results and thresholds are unchanged. One public constant was added, `kFadeOutSeconds`.
`verify_upstream` passes: 19 files differ from the pristine source, all through the patches 0001 to 0010.

## What changes for the listener

Changes 1 to 3 change no sample. Change 4 changes the first 10 ms after a new preset, and nothing after them:

- The old sound fades out within 2.7 ms (44.1 and 48 kHz, usual block sizes), then the new one fades in. They no longer overlap, so there is a dip of a few milliseconds between two held sounds.
- A key pressed in exactly those milliseconds sounds only in the new sound, after 2.7 to 2.9 ms with usual block sizes and 5.02 ms at the most.
- The same happens whenever the host loads a new engine, also for the same preset with an edited structure.

@@RESULTS@@
