# G9 independent review after publication

This evidence branch starts at the published G9 head
`012d234cdd2d4c4f17ef41014d11c91e427c9a30`. Its single implementation ancestor
is `9a4d7923ea2db6f4b34798aea8e48d557449dd7a` above the existing pin
`772999756b674457d71c97e22f2e286ca4fb35e5`. No approval for adoption is
implied. No Stage 8 change is included. The original [G9 report](G9_CANDIDATE.md)
and [follow-up evidence](evidence/g9-followup/) apply to one Linux x86-64
Cloud computer. A fresh three-commit clone from GitHub verified ancestry,
reconstructed the vendor tree and reproduced the checksums and summary
(remote.log). Before publication the added files were checked as text.
The .audio records contain measurements and hashes only.

## File-source discrepancy resolved as a build-profile mismatch

**Finding.** Debian 13 with Clang 18 auto-selects the Debian golden set
recorded with Clang 19.1.7 (SOURCE_PROVENANCE.md, P3). tests/CMakeLists.txt
selects by host system and compiler family without validating this pair.
The existing Ubuntu Clang reference contains exactly the state produced by
the Debian Clang 18.1.8 build for this fixture. Matching this one hash does
not establish that all Ubuntu references are appropriate on Debian.

The release tests used the same Xeon Platinum 8573C, glibc 2.41, project
fixture, kiss_fixed, C++ library and code, changing the compiler. The original
Clang 18 failure is retained in evidence/g9/release.log. On the unchanged G9
checkout the Debian Clang 19.1.7 preset_load test passed all 24 exact state
goldens, independently checked controls/sample hashes and finite rendering.
No tolerance or stored reference changed.

| Release comparison | State hash prefix |
|---|---|
| Pin and G9 with Clang 18 | 2ad7e27f |
| G9 with Clang 19 | 2eb3f30d |
| Clang 18 CLI and libraries, substituting just common.cpp.o from 19 | 2eb3f30d |
| Clang 19 CLI and libraries, substituting just common.cpp.o from 18 | 2ad7e27f |
| Clang 18 or 19 common.cpp compiled for a diagnostic with fast math and contraction disabled | 60d701d2 |

See compare.log and strict.log for full hashes. Glibc FMA/AVX2 mask requests
did not change either result. The two-way object swap isolates the difference
to upstream unity_build/common.cpp, which compiles file_source.cpp. The same
strict result from both compilers points to floating-point code generation
under fast math. Strict mode itself yields a third state and was used only
in scratch objects. The exact optimizer pass or instruction was not identified.
This same-machine experiment does not rely on the CPU vendor explanation
in F46. It excludes the G9 ring change as the cause of this failure.

Only wavetable 0 frame hashes changed, 257/257. Comparing dump-waves from
the two compilers gave 456,735 numerically different values of 526,336,
absolute peak difference 6.56e−7, RMS 1.21e−7. The maximum ULP distance
was 10,894,149, so a uniform one-ULP description would be wrong.

**Direct comparison.** Two seconds each at 44.1, 48, 96 and 192 kHz with
seed 812, retriggers and variable blocks gave byte-identical original and G9
float output on Clang 18 (760,200 stereo frames total). The separate G9
Clang 18 versus 19 comparison at 48 kHz changed 19,894 of 192,000 channel
values in this fixture, peak absolute difference 2.3842e−7 and RMS 1.3035e−8.
The init and wavetable_custom controls matched exactly. No audibility or
cross-platform equivalence claim follows from small differences.

**Recommendation.** Use the recorded Debian 13 plus Clang 19.1.7 environment
for the Debian exact gate. Keep the Clang 18 mismatch visible. In a separately
reviewed build-system change, bind profiles to verified toolchain tuples and
show unsupported pairs explicitly. Require a reviewed comparison before
adding any profile. Do not regenerate expectations, redirect this test to the
Ubuntu directory, or change floating-point flags to force a pass.

## Reproducing the diagnostics

Evidence scripts use the paths recorded in the Cloud workspace. The two
Clang 18 Release directories are /workspace/g9-build (pin) and
/workspace/g9-release (candidate). The fresh Clang 19 Release directory
/workspace/review/c19 used the same candidate checkout, Ninja, the Debian
19.1.7-3+b1 compiler packages and default Release settings. Run the CLI
dump comparisons with compare.sh, then strict.py and waves.py. The direct
comparison reuses the two binaries compiled from evidence/g9/audio.cpp with
the respective Clang 18 libraries as described in evidence/g9/README.md.
compiler-audio.py uses the same driver with the Clang 19 engine libraries.
All reported waveform and state data came from the project's own fixtures.

## Independent memory and concurrency validation

Ten selected tests passed on the full engine built with ThreadSanitizer,
including lifecycle, retirement, queue saturation, crossfade, 100 rapid
requests, simultaneous instances, concurrent loaders, deterministic playback,
preset round-trip and ring bounds. No race report appeared in that run.
This covers the selected CTests, not all DAW interleavings. It complements
the earlier Release and ASan/UBSan tests. Allocation counts come from
Release, since TSan does not provide the counting mode.

One additional Release process loaded project inputs, tested seven
construction/destruction cycles, then alternated seven inputs eight times.
They included delay and comb with 1×, 2×, 4× and 8× requested oversampling,
three expanded tables, synthetic stereo audio and init. The synthetic
inputs use only the project generators documented in evidence/g9.
stability.csv reports **absolute process MiB** from statm, getrusage and
glibc mallinfo2. These include the input buffers and process state. G9 uses
the separate T-BENCH delta in the original candidate report.

| Observation | Result |
|---|---|
| Seven standalone teardowns | Reported allocated plus mapped 9.708–9.726 MiB |
| 56 serialized replacements, latest retired | Maximum 313.769 MiB allocated plus mapped during construction, 184.342 after service |
| After host teardown | 319.45 MiB RSS, 9.735 MiB allocated plus mapped, 306.26 MiB free in glibc arenas |
| Offline malloc_trim(0) | RSS dropped to 15.07 MiB with the same 9.735 MiB allocated plus mapped |
| Nine rate changes, same host | Reloads succeeded from 1 to 384 kHz and back to 48 kHz |
| Four hosts on separate playback threads | Ten seconds per host at 48 kHz, RSS 520.89 MiB, 489.86 MiB allocated plus mapped |
| Single-host 600 seconds of simulated playback | 21 readings, RSS 299.24–299.37 MiB, allocated plus mapped constant at 116.45 MiB |
| Callback accounting throughout | Zero allocations and frees, all checked samples finite |

Trimming returned 304.38 MiB after churn. After the entire run RSS fell from
216.28 to 79.00 MiB with a second diagnostic trim. This points to substantial
allocator retention and reuse. Free-arena space includes reusable and
potentially fragmented blocks. It cannot by itself quantify fragmentation
or prove that all growth is harmless. No trimming was added to the engine.
Never trim from a callback. Live payloads still cost memory, particularly
sample playback/loop resampling and expanded frame spectra. The earlier
cold-load synthetic stereo and three-table cases used 220.33 and 136.48 MiB
of RSS growth. Eightfold oversampling or a high host rate can also exceed the
usual budget without a large embedded sample. Do not use the Linux G9
benchmark pass as a universal per-preset cap. No supported resource was
removed. A long real-time DAW session under memory pressure remains untested.

For reproduction use the G9 Release libraries with the Clang 18 environment
and the two synthetic inputs generated as described in the G9 evidence.
Run from the exact candidate checkout, with D pointing to this evidence
directory in the validation worktree.

```bash
source /workspace/llvm18/activate
C=/workspace/g9-release
clang++ -std=c++17 -O3 -DNDEBUG -I. -Isrc/core -Iinclude "$D/stability.cpp" "$C/src/core/libvcompat_core.a" "$C/libvcompat_upstream.a" -o /tmp/g9-stability
/tmp/g9-stability > /tmp/g9-stability.csv
cmake -B /workspace/g9-tsan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS_RELWITHDEBINFO="-O1 -gline-tables-only -DNDEBUG" -DVCOMPAT_SANITIZE=thread
ninja -j2 -C /workspace/g9-tsan test_engine_host test_ring_storage test_roundtrip
bash "$D/tsan.sh"
```

## G2 remains on hold

[Verification materials](evidence/g9-followup/verification/README.md)
record the build, fixed-input tests and evidence safeguards. The official
count is zero. No G2 result is claimed. Do not reuse G9-only execution counts
for a different combined engine.

## Combination handoff

Claude owns the combination with performance/RT candidate
`7591941963626cb4621e9ac663da263816700a51`. No combined code was tested here.
Check the numbered patch sequence and any new ring consumers. Reconstruct
pristine sources, compare against Stage 8 alone, and retest allocation,
preset round-trip, exact PCM, thread races, memory and G8 timing on matched
hardware. Check actual project reopen, native ARM64 acceptance, high-rate
peak usage, long-running churn and the reviewed exact build profiles. Keep
the integration pin unchanged until a separate decision. The official G2
run requires a separately approved final revision.
