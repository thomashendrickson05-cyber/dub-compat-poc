# Isolated G9 candidate review

**Local review only.** Implementation commit `9a4d7923ea2db6f4b34798aea8e48d557449dd7a`
on `candidate/g9-compact-rings`, directly based on
`772999756b674457d71c97e22f2e286ca4fb35e5`. No integration, pin update, remote
operation, external run or new fuzz campaign. The original checkout remains at
the base. All numbers below are Linux x86-64 Clang 18.1.8 Release, SSE2,
kiss_fixed, Intel Xeon Platinum 8573C, unless indicated otherwise.

## Memory

T-BENCH fresh-process memory probes, 48 kHz/128, 750 blocks per host. Three
runs per scenario per revision. The gate uses largest first-engine resident
growth. Values in MiB. Baseline comes from the accepted investigation in this
environment. The extra static crossfade row in that data is excluded from G9.

| Scenario | Base max | Candidate max | Reduction |
|---|---:|---:|---:|
| Silence |145.41|114.10|31.31|
| Single note |145.54|114.21|31.33|
| Chord |145.41|114.04|31.37|
| Chord, unison 8 |145.35|114.02|31.33|
| Three oscillators, unison 8, FX |145.41|114.10|31.31|
| Chord, 4× |154.48|124.80|29.68|
| Polyphony 16 |145.40|114.10|31.30|

The three candidate maxima were 124.80, 124.79 and 124.80. Worst-case growth
fell by 19.2% and cleared 128 MiB by 3.20 MiB here. Additional host medians
fell from 144.94 to 113.62 normally and 153.95 to 124.12 at 4×. Peak growth
with two 4× hosts fell from 308.24 to 248.73. Eight retained 4× hosts grew
RSS by 993.60 versus 1232.13. All benchmarks use the same acceptance rule.
P9 judges G9 on macOS ARM64. Its status remains open, with the prior failure
record intact.

The benchmark generates a default document before measuring. That exercise of
the allocator changes the starting RSS. Separate cold loads from bytes confirm
the reduction. Each row below is one independent host observation. Live bytes
come from another process tracking ordinary C++ new/new[] including the harness.

| Input | Base RSS growth | Candidate RSS growth | Base live | Candidate live |
|---|---:|---:|---:|---:|
| init |145.71|112.45|130.66|104.41|
| oversampling_4x |153.71|123.67|149.52|119.27|
| wavetable_custom |151.47|120.50|138.85|112.60|
| Three expanded tables |167.91|136.48|155.10|128.85|
| Stereo, 1,048,576 frames |246.48|220.33|207.92|181.67|

The earlier model estimated 24.25/28.25 MiB from selected call sites. Net
live allocation reductions are 26.25/30.25 MiB. The measured totals include
all ordinary allocations. Allocator behavior determines how much appears in RSS.
Six serialized init loads ended at 219.83 MiB RSS growth before destruction
versus 281.08. Heavy variant peak fell from 306.96 to 288.68. After heavy
host destruction glibc still retained pages (283.41 MiB RSS growth versus
187.04 in the baseline, despite only 1.05 MiB of reported allocated plus
mapped memory). Do not promise immediate OS reclamation or assume this
short trace establishes long-term behavior. Test host churn in integration.
Large synthetic payloads still exceed the per-instance target. No size,
polyphony or quality limits were changed.

## Correctness

See DESIGN.md for the bound and reset rules. The new unit test uses both
channel configurations, powers of two and rounded sizes, multiple wraps,
all four starting alignments, signed feedback, endpoint and fractional reads,
masked clears, copies, readback and full reset. It compares the real get()
against an independently maintained full mirror. 49,581,498 checks passed in
each of Release, combined ASan/UBSan, standalone TSan and standalone
UBSan including float-cast-overflow. The 383,001 integer rates × four
requested settings drive **synthetic fractional periods** in the 64-entry
ring for both layouts. This is not exhaustive engine rendering at those rates.

A separate differential probe used deterministic seed 812, note retriggers
and releases, irregular blocks from 1 to 512 frames and byte comparisons of
both float channels. All 108 cases matched, 4,535,040 stereo frames. All 24
accepted repository fixtures were rendered at 48 kHz. Generated effects and
feedback cases used all four oversampling settings at 1000, 8000, 11025,
16000, 22050, 24000, 32000, 44100, 48000, 88199, 88200, 88201, 96000,
176399, 176400, 176401, 192000, 352799, 352800, 352801 and 384000 Hz.
This covers both sides of each oversampling reduction. Actual oversampling
follows the unchanged engine policy. At 48 kHz the longer generated cases
ran for 600,000 frames each. A second 24-case matrix explicitly selected
comb filter model 6, using 131,072 frames for each combination of 44.1,
48, 88.2, 96, 192 and 384 kHz and four oversampling settings. All matched.
The two matrices total 132 byte-identical comparisons and 7,680,768 stereo
frames.

The 49-test candidate Release suite excluding bench and including the new unit
reported 46 passes, two failures and one skip. The sandbox blocked strace
and network namespaces. Both isolation tests passed on authorized rerun.
**48 of 49 distinct tests passed after reruns.** preset_load failed for
wavetable_filesource.vital. On this CPU both revisions produce the identical
state SHA-256 2ad7e27f9b8ca3ce88d7b2cf532f2b43e503ec594faaedc3fd75eddcb73dcc2c
versus the existing 2eb3f30db799c3f20d7b8db7eb35b25755c161cc8ecae98e534664cac1f7484d.
Do not replace the golden. Review this platform separately under F22.
Preset export/reload, deterministic playback, rapid loads, concurrent builds,
multi-instance determinism, denormals, host retirement and fixed regression
corpus replays passed. No private DAW project was opened. Serialization and
public interfaces are unchanged. Actual DAW recall still requires integration
testing. Neither the secondary oscillator optimization nor Stage 8 was applied.

Release T-ALLOC, instrumented at malloc, reported zero allocations and frees
during warm-up and measured processing for each of 24 fixtures, including
3,750 queued control applications per fixture. All 14 selected engine tests
passed with ASan, leak detection and UBSan enabled, including the allocation
test with operator new counting, rapid loads, multi-host playback and preset
round-trip. Both builds retained 27 upstream warnings. There was no full
engine TSan run or separate full float-cast-overflow suite in this review.
The affected ring test was separately compiled and run with each. No changes
to synchronization were made.

## CPU and scheduling risk

Unmodified T-BENCH with one second of warm-up and five seconds measured.
Full matrix of 48 runs per revision, then eight 48 kHz/128 runs in reverse
order. Each crossfade case uses the benchmark's 30 reloads. Zero benchmark
execution errors. G8 concerns p99. Wall time varies substantially on this VM,
so the opposite signs of the changes in mean time matter.

| 48 kHz, block 128 | Base mean µs | Candidate mean µs | Base p99 % budget | Candidate p99 % |
|---|---:|---:|---:|---:|
| Heavy, full |1134.82|1145.33|150.84|139.03|
| Crossfade, full |2835.85|2899.13|202.42|201.06|
| Heavy, reverse |1169.33|1106.76|150.19|142.90|
| Crossfade, reverse |2977.59|2840.14|230.14|224.56|

Median relative change in mean block time across the 48 full cases was
−0.003%. Heavy and crossfade means increased 0.93% and 2.23% in the first
pair and decreased 5.35% and 4.62% in the second. Both revisions exceed the
50% heavy and 75% crossfade p99 limits on this host. Additional T-BENCH
memory maxima were 154.55/124.74 and 154.61/124.80 MiB (base/candidate).

Supplementary CLOCK_THREAD_CPUTIME_ID, six alternating pairs at 48 kHz/128,
375 warm-up and 1875 measured blocks. Each table value is the median of
per-run means. Relative changes are the median of the six paired changes.

| Scenario | Base µs | Candidate µs | Median paired change | Observed range |
|---|---:|---:|---:|---:|
| Heavy |1132.09|1102.07|−2.97%|−19.30 to +3.20%|
| 4× |288.52|269.40|−5.44%|−20.11 to +1.49%|
| Delay with comb filter |275.50|273.64|+0.34%|−30.19 to +4.59%|

No consistent large CPU penalty was observed. Variation prevents a guarantee
of no regression. A conditional store replaces a full history write. No
assertion about the combined Stage 8 performance follows from this isolated
comparison.

## Handoff for a later combination

1. Keep this branch and original pin intact. After owner approval establish a
   new baseline on the accepted Stage 8 SHA. Compare Stage 8 alone with the
   same tree plus this storage change. Carry only the patch, its regenerated
   file, test registration and relevant documentation. If patch numbers
   collide, renumber sequentially, regenerate from pristine and preserve the
   unrelated patches. Do not copy a whole historical vendor tree.
2. Review any added ring readers or changed SIMD widths. Run
   tools/scripts/verify_upstream.sh and its negative test. Repeat exact PCM
   and state comparisons, original engine tests, instrumented suites and
   allocation counts. Keep zero allocations and frees on the callback. Do
   not change the golden, weaken a timing threshold or silently omit a test.
3. Remeasure the paired CPU and memory matrix on matched hardware, including
   the 4× case and reload churn. Validate on authorized ARM64 hardware before
   closing G9. Confirm project reopen and recall with the owner-approved DAW
   build. Check maximum memory across live, fading, pending and retired engines.
4. Keep G2 on hold. Preserve the existing full-engine procedure in
   FUZZ_PRESET_COMPLETION.md for the eventual approved frozen engine. No
   integration pin, merge, external workflow, publication or campaign is
   authorized by this candidate record.

The evidence index is [docs/evidence/g9/README.md](evidence/g9/README.md).
