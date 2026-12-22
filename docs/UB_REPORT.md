# Undefined behaviour and floating-point report (P2–P4)

Scope: what was measured or read while making the upstream closure build in P2. P3 ran applicable ASan/UBSan parser, construction and rendering tests (results
below). The owner has since authorized P4's targeted allocation, retirement and
rapid-swap/TSan checks. These have not run; broader later-milestone audits remain
unapproved. The full original P4 specification is still required.
Environment: Ubuntu 24.04 x86-64, GCC 13.3.0, Clang 18.1.3.

## F1. Random-phase float to `uint32_t` conversion (fixed by patch 0003)

Upstream, `src/synthesis/producers/synth_oscillator.cpp:583-584`:

```cpp
uint32_t random_phase_left = random_generator_.next() * random_amount[2 * v] * INT_MAX;
uint32_t random_phase_right = random_generator_.next() * random_amount[2 * v + 1] * INT_MAX;
```

`next()` returns values in [-1, 1), so the product can be negative. Converting a negative
float to an unsigned integer is undefined behaviour in C++ ([conv.fpint]).

**Probe (measured).** The expression was compiled stand-alone at `-O3` with both
compilers. Both emit `cvttss2si` into a 64-bit register and keep the low 32 bits, i.e.
they behave as "convert to `int64_t`, then wrap to `uint32_t`":

| r (= next() * random_amount) | upstream result (GCC 13 and Clang 18, x86-64) | `int64_t` path (patch 0003) |
|---|---|---|
| -1.0 | 2147483648 | 2147483648 |
| -0.5 | 3221225472 | 3221225472 |
| -0.25 | 3758096384 | 3758096384 |
| 0.0 | 0 | 0 |
| 0.3 | 644245120 | 644245120 |
| 0.9999999 | 2147483392 | 2147483392 |

Clang also warns that `INT_MAX` becomes 2147483648.0f when converted to `float`.
On AArch64, `fcvtzu` saturates negative values to 0, so a native ARM build of upstream
would produce **different random phases** from x86. Patch 0003 makes every platform
produce the x86-64 values: it converts through `int64_t`, mapping non-finite values and
values with magnitude ≥ 9e18 to 0. Cross-architecture confirmation is T-ARCH (P9).

## F2. `RandomGenerator::next_seed_` data race (fixed by patch 0002)

A plain `static int` incremented in every `RandomGenerator` constructor. Two engines
constructed on two threads race on it (handoff R8). Patch 0002 makes it
`std::atomic<int>`: the seed sequence is unchanged when engines are constructed on one
thread. Proof under TSan is T-TSAN (P5).

## F3. KISS FFT singleton shared across threads (fixed by patch 0004 for KISS)

`FFT<bits>::transform()` returns one process-wide `FourierTransform` whose KISS branch
has a mutable scratch buffer. Patch 0004 makes the instance `thread_local` on the KISS
branch. `fft_patch_kiss_fixed` checks that another thread gets a different instance.
TSan proof is P5. The vDSP branch is untouched and has not been examined under TSan.

## F4. `-ffast-math` removes finite checks (P3 boundary implemented)

Upstream is built with `-ffast-math`, and so is this project's copy of it, to match
upstream's arithmetic. Fast-math implies `-ffinite-math-only`. **Measured:**

```
g++     -O3               bool f(float v){return std::isfinite(v);}  -> andps; ucomiss; setnb
g++     -O3 -ffast-math   ...                                       -> movl $1, %eax   (always true)
clang++ -O3               ...                                       -> andps; ucomiss; setne
clang++ -O3 -ffast-math   ...                                       -> movb $1, %al    (always true)
```

Clang's default warnings flag this (`-Wnan-infinity-disabled`, 8 instances in
`poly_utils.h:403` and `json.h:3496, 5255, 8713`). Consequences:

- Engine: `utils::isFinite` is only used inside `VITAL_ASSERT`, which is compiled out in
  Release builds, so engine behaviour is unchanged.
- nlohmann/json (inside the `common` unity unit, so built with fast-math): the parser's
  "number overflowed to infinity" check and the serializer's "write non-finite as null"
  check are compiled away. A preset containing e.g. `1e999` would load as infinity
  instead of being rejected.
- Our shim (`String::getDoubleValue`) is built **without** fast-math, so its NaN/inf
  handling is real.

P3 resolution: strict input parsing and every validation decision execute in safe
code without fast-math or LTO. Engine buffers are inspected through out-of-line
raw-byte integer finite checks, rather than inline FP predicates. The first
sanitizer run exposed a fast-math inline bit scan that failed to produce the
expected upgrade error; the post-upgrade validator still rejected it. The scan
was moved to the safe half, and the exact error-code tests were retained.
`preset_engine_boundary` exercises NaN/Inf from a fast-math caller; the linked CLI
rejection tests cover both input and conversion output. See
`docs/evidence/p3/ctest-sanitize.log`, `ctest-sanitize-2.log`, and
`ctest-sanitize-final.log`. Upstream arithmetic remains fast-math; bypassing this
loader still bypasses its protections.

## F5. Flush-to-zero left enabled by the engine (observation)

Measured in `engine_link_smoke`: MXCSR is `0x1fa0` before `SoundEngine::process` and
`0x9fe0` (GCC build) / `0x9fe1` (Clang build) after: FTZ (bit 15) and DAZ (bit 6) are
set, and not restored. (The lowest bits are exception status flags and differ by
compiler.) The host must save and restore the FP control register around engine calls
(handoff R7); the test restores it.

## F6. Integer-to-float constant conversions (observation)

Clang reports 15 `-Wimplicit-const-int-float-conversion` warnings: `INT_MAX` and
`UINT_MAX` used as `float` become 2^31 and 2^32 (e.g. `phaser.cpp`, `distortion.h:29`,
`synth_oscillator.cpp:115, 598, 599, 1078, 1083`, `file_source.cpp:229`,
`pitch_detector.cpp:78`). This is defined behaviour (rounding), matches upstream, and is
not patched. It only matters as a reason why values near 2^31 must be compared with
care in later tests.

## F7. Stack VLA in KISS FFT (observation)

`third_party/kissfft/kissfft.h:329` allocates its scratch buffer as a variable-length
array on the stack (Clang `-Wvla-cxx-extension`). For the 2048-point transform that is
16 KiB of stack per call. Acceptable on loader threads; something to keep in mind if a
KISS transform ever runs on an audio thread with a small stack.

## F8. Reads of possibly-undecoded memory after Base64 decoding (observation)

`wave_source.cpp:203-206` and `sample_source.cpp:332-335, 341-344` `memcpy` the full
expected size out of a `MemoryOutputStream` regardless of how many bytes were decoded.
With real JUCE that copies uninitialised memory when the Base64 text is short or
invalid; the shim zero-fills its preallocation, so the result is deterministic zeros.
Validating lengths belongs to the P3 loader.

## F8 follow-up. P3 embedded-data protection

Strict Base64, exact byte lengths, finite embedded float32 scans, resource limits
and pre/post-upgrade checks prevent the previously identified overreads through
`readPreset`/`buildEngine`. The upstream helpers remain unchanged. Malformed and
truncated wave/sample fixtures are rejected in the actual linked executable.

## F9. Legacy conversion and wavetable hazards (P3 boundary protection)

Unchecked legacy float-to-int conversions, effect-order indexing, non-finite
pow/sqrt results, unknown component null dereferences, dangerous dimensions,
negative file-source indices, single-sample fade division by zero and extreme
exponential/gain extrapolation were reviewed. P3 validates before conversion and
again after it; negative/overflowing indices and unsafe ranges are refused. Both
wavetable aliases are checked. A valid pre-upgrade document that becomes four
wavetables or NaN is rejected at `validate_upgraded`; original input is retained.

## F10. Optional null modulation-buffer arithmetic (fixed by patch 0006)

Actual ASan/UBSan note-on/note-off rendering exposed UB at upstream
`synth_oscillator.cpp:417` (and the matching detuned path at 316):
`voice_block.modulation_buffer + start` when the optional FM/RM buffer is null.
Patch 0006 offsets only non-null pointers. Modes that need the buffer still get
the same address; modes that ignore it retain null. No floating arithmetic or
sample data changes. Pristine files are untouched and the patch reproducer passes.
Initial failing log retained; subsequent public-API and all generated-fixture
renders pass ASan/UBSan. This does not substitute for the broader P5 UB audit.

## F11. Sample serializer guard offset (observed, not changed upstream)

`Sample::stateToJson` converts `left_buffers[kUpsampleTimes].get()` and the right
counterpart without adding `kBufferSamples` (4). It therefore serializes four
leading guard values and omits four trailing original samples. The P3 default
export mirrors upstream; state dumps instead hash actual channel data at offset 4,
independently checked in Python. Reference-loader comparison and a decision about
serialization behavior belong to later work; input sample data is not rewritten.

The upstream mono loader also keeps at most 1,764,000 frames, unlike the stereo
overload. P3 now emits `sample.mono_truncated` at `/settings/sample/length` for
this correction. A generated 1,764,001-frame input is tested through the linked
CLI: inspection warns, the built engine contains exactly 1,764,000 frames, and
the complete input file remains unchanged. The check passes with both compilers
and ASan/UBSan. The engine behavior itself is unchanged.

## F5 follow-up. P3 FP restoration

Builder/catalog/upgrade/default/dump/render operations use an RAII FP guard.
The public API test checks MXCSR is exactly restored after note rendering. A future
real-time host must implement the same ownership rule around every engine call;
P3 does not supply that host or claim audio-thread safety.

## F12. P4 audit: channel-specific all-notes-off forwarding (unfixed)

Source inspection of `src/synthesis/synth_engine/sound_engine.cpp` finds:

```cpp
void SoundEngine::allNotesOff(int sample, int channel) {
  voice_handler_->allNotesOff(channel);
}
```

The intended two arguments are not forwarded. The callee instead treats the
channel as a sample offset and releases all channels through its one-argument
overload. The underlying `VoiceHandler` has a two-argument overload and a
channel-range overload. A P4 regression must check channel isolation and exact
offset forwarding before applying a documented upstream patch or choosing an
equivalent correct API. This path is not exercised by the P3 smoke renderer.
No fix or passing regression is claimed at this recovery checkpoint.

## F13. P4 audit: callback allocation/lifetime risks (unmeasured)

`ProcessorRouter::process` may call `updateAllProcessors`, which invokes
`createAddedProcessors`/`deleteRemovedProcessors`; creation can reserve queues,
clone processors and populate maps. `VoiceHandler::setPolyphony` calls
`addParallelVoices` while capacity in actual voices is insufficient. The constructor
reserves pointer queues, which alone does not prove every processing object exists.
`SoundEngine::checkOversampling` reconfigures DSP state. These operations require
off-callback preparation and instrumented T-ALLOC coverage; no zero-allocation
result has been measured for an EngineHost, which does not yet exist.

Sample and wavetable mutation allocate and spin until active audio data is no
longer in use. Fresh-engine construction avoids mutating the live engine, but
does not by itself provide safe publication, bounded retirement, epoch ordering
or non-audio-thread destruction. The owner now explicitly requires those proofs
in P4, including T-RETIRE/T-RAPID/TSan; broader P5 work remains unapproved.

## F12 resolution (P4): kept bug-compatible, pinned by a test

The compatibility engine's purpose is to sound like Vital, and Vital 1.0.6 itself releases
every channel on CC121/CC123. The MIDI adapter therefore calls the same upstream
`SoundEngine::allNotesOff(sample, channel)` (D6). `host_midi_mock` pins the exact call and
arguments, and the REF-A null test (which includes CC121 and CC123 in the scripted stream)
is bit-identical to upstream's own path. Not patched. If DUB MACHINE later wants
channel-isolated behaviour, that is a deliberate behaviour change for a later milestone,
not a fix for accuracy.

## F13 resolution (P4): measured

- T-ALLOC (GCC and Clang, glibc `malloc` interposition): 24/24 fixtures, **zero**
  allocations and frees inside `EngineHost::process` during 10 s of measured processing
  with notes, 16-note chords, sustain, bend, mod wheel, aftertouch and 3,750 numeric
  control changes, and also zero during the 1 s warm-up.
- The only warm-up allocation found was the decimator's lazy first-block configuration
  (4,112 B at 4x, 8,208 B at 8x oversampling), removed by patch 0007 (stages prepared by
  the builder before publication). Renders are byte-identical before and after.
- `oversampling` and `polyphony` changes reallocate inside the engine, so `setControl`
  refuses them (`Structural`); a new preset is loaded instead.
- Engine destruction: observed on the builder (superseded pending engines) and the
  `serviceRetired` thread only, never the audio thread (T-RETIRE, T-RAPID).

## F14. Upstream KISS branch does not compile without `juce_dsp` (observation, REF-A)

Upstream `fourier_transform.h` includes `kissfft/kissfft.h` inside `namespace vital` on
the branch used when neither vDSP nor `juce_dsp` is available. It compiles only if
`<complex>`, `<utility>` and `<vector>` were included earlier. Upstream Linux builds
always had `juce_dsp`, so upstream Linux Vital used JUCE's FFT, not KISS. The engine's
own build is unaffected (patch 0004 and the shim include order); the REF-A configuration
includes the headers first (`reference/juce_config/JuceHeader.h`). Consequence for P8:
REF-A with `kiss_upstream` reproduces upstream's KISS arithmetic, but a stock Linux Vital
binary uses `juce::dsp::FFT`, which P8's REF-B comparison has to account for.

## F15. Random output depends on process history (observation, P6)

`RandomGenerator` seeds come from a process-wide counter incremented by every generator
constructed (patch 0002 made it atomic, unchanged sequence). A preset with random phase or
random modulation therefore renders differently depending on how many engines the process
built before. `compat-render` builds more objects than REF-A, so random-phase fixtures
(including the default `init`) differ between them, while random-free fixtures are
bit-identical. Seed control (`--deterministic`, `--seed-base`) is milestone P6; until
then, reference comparisons are limited to random-free presets.

## F16. Output clamp at ±2.1 (observation)

Upstream `SoundEngine` clamps its output to ±2.1 (`sound_engine.cpp`). Loud presets
(e.g. `osc_three_unison`, `mod_matrix`) therefore peak at exactly 2.1 (+6.4 dBFS). The
renderer keeps this unchanged; a host must provide headroom or its own limiter.

## F17. Sanitizer results for the P4 code (2026-12-20)

- ASan + UBSan (Clang 18, whole engine instrumented): no reports across the 34-test suite.
- TSan (Clang 18): no reports in lifecycle, timing, crossfade, retire, saturation, MIDI
  mock, T-RAPID 100 and T-RAPID 1,000 (1,000 builds, 770,208 audio blocks).
- Logs: `docs/evidence/p4/ctest-asan-ubsan-p4.log`, `docs/evidence/p4/tsan-*.log`.

## F5 follow-up (P4): host restores the FP register

`EngineHost::process` saves MXCSR, enables FTZ/DAZ for processing and restores the
caller's value before returning; `host_lifecycle` checks three caller modes.

---

# P5 findings (sanitizers and fuzzing, 2026-12-21)

Environment: Ubuntu 24.04.5, Clang 18.1.3 (sanitizers, libFuzzer), GCC 13.3.0
(supplementary sanitizer build), 4 vCPU "Intel(R) Xeon(R) Processor @ 2.30GHz".
Upstream code is instrumented in every sanitizer build (no exclusion, handoff R4).
Status and evidence per criterion: `docs/P5_COMPLETION.md`; raw logs: `docs/evidence/p5/`.

## F18. UBSan instrumentation changes fast-math results in two wavetable states (benign)

- **Observation.** In Clang builds whose sanitizer list contains `undefined` (ASan+UBSan
  and the blocking UBSan build), `preset_load` reported different exact states for
  `wavetable_custom` and `wavetable_filesource`. No sanitizer report was produced.
- **Size.** Only wavetable frame samples differ, by at most 1.19e-7 (2 units in the last
  place at magnitudes 0.5–1); all other state fields are identical.
- **Location.** Linking the sanitized upstream library into an otherwise plain build
  reproduces it; sanitizing our own code does not. Swapping one object at a time
  isolates it to the upstream unity unit `common.cpp` (wavetable and FFT code).
- **Cause.** Fast-math code generation, not undefined behaviour:
  - different single checks (`alignment`, `null`, `bounds`, …) give yet another last-bit
    result, while `float-cast-overflow`, `shift`, `return` and `unreachable` give none;
  - with `-fno-fast-math` on that unit, the plain, `alignment`, full-UBSan and ASan+UBSan
    builds all produce identical results;
  - Valgrind memcheck on the plain Clang build reports 0 errors and no leaks for the same
    fixture (no uninitialised reads).
- **Resolution.** A reviewed exact golden profile `tests/goldens/ubuntu-24.04/clang-sanitize-undefined/`
  (two files), selected only for Clang 18 with `undefined` in `VCOMPAT_SANITIZE`, verified
  identical for `address;undefined` and `undefined;float-cast-overflow`. No tolerance.
  TSan builds match the normal Clang goldens.
- **Supplementary GCC 13 ASan+UBSan:** 0 sanitizer reports, but three wavetable states differ
  for the same reason. No GCC sanitizer profile was added, because that build is not the
  specification's configuration. Its log is kept as evidence.

## F19. Request ids could be queued out of order by concurrent callers (fixed)

- `EngineHost::requestLoad` took its id (`fetch_add`) **before** locking the job queue.
- With two requesting threads, a larger id could be queued before a smaller one. The host
  would then end on the older request while reporting a newer id as the most recent.
- Found by code review while designing T-MULTI. The id is now taken under the queue lock
  (`src/core/engine/engine_host.cpp`).
- T-MULTI checks, per host, that the live engine is the largest id requested and was built
  from that request's bytes (SHA-256).

## F20. Informational implicit-conversion run (not undefined behaviour)

- **Build.** `-fsanitize=implicit-conversion` with recovery, run over the whole 40-test suite.
- **Result.** 12 distinct source sites (`docs/evidence/p5/implicit-conversion-sites.txt`).
  None is undefined behaviour, and none blocks.
- **Upstream (9 sites, lane bit patterns):**
  - `-1` (or a small negative offset) converted to `uint32_t` as an all-ones mask or lane
    pattern: `poly_values.h` 172, 227, 295; `processor.h` 154, 208, 212; `reverb.cpp` 177;
  - `INT_MIN` compared as a lane pattern: `synth_oscillator.cpp` 146;
  - `poly_values.h` 308 stores a `uint32_t` lane value into the `int32_t` lane of a union.
    Signed-to-unsigned conversion is defined modulo 2^32. Unsigned-to-signed is
    implementation-defined before C++20, and GCC and Clang define it as modulo 2^32;
    the code only moves bit patterns.
- **Ours (1 site):** `json_value.cpp` 543 iterates UTF-8 bytes as `unsigned char` on purpose.
- **libstdc++ (2 sites):** `stl_algobase.h` 388 and `new_allocator.h` 191, the same char
  conversion inside container operations.
- **Side effect.** The same instrumentation also changes fast-math code generation (F18);
  `preset_load` differs there for `wavetable_filesource`. The run is informational and
  not gated.

## F21. GCC `-Wmismatched-new-delete` false positive in the counting allocator (fixed)

- **Problem.** GCC 13 with `-fsanitize=address` reported `free()` on memory from
  `operator new` in `tools/common/counting_allocator.h`, so the supplementary GCC
  sanitizer build failed to compile (`-Werror`).
- **Why it is a false positive.** The file replaces the whole global new/delete family as
  a matched set: new allocates with malloc, delete frees with free.
- **Fix.** The warning is disabled only around those definitions, for GCC only, with the
  reason in a comment.

## F22. Exact GCC golden profile and a new development CPU (procedure, not a defect)

- **Trigger.** The development container moved to "Intel(R) Xeon(R) Processor @ 2.30GHz"
  (AVX-512 FP16/AMX) during P5. `preset_load` (GCC) then produced the existing reviewed
  observed-Intel state `7b828b37…` for `wavetable_modifiers`.
- **Check.** The P3 reference commit `c0d686c` built on the same machine produced an
  identical state (0 changed samples, `old_equals_new: true`).
- **Resolution.** The model was added to the exact list. No golden changed and no tolerance
  was added (`docs/evidence/p5/runtime-comparison-2.30GHz.json`).
- **Root cause still unidentified.** The CPU-dependent GCC 13 wavetable math remains
  unexplained (carried forward, P9).
- **P10 recurrence (same procedure).** Pull-request run 50993390235 (`0f030dd`, job
  `gcc / ubuntu-24.04`) ran on a GitHub runner with "Intel(R) Xeon(R) Platinum 8370C", a
  model not on the list. `preset_load` failed for `wavetable_modifiers` only. The state was
  `7b828b37…`, byte-identical to the reviewed observed-Intel golden, and the P3 reference
  `c0d686c` built on the same runner gave an identical state (0 of 530,432 samples changed;
  `docs/evidence/p10/ci-runtime-comparison-8370C.json`). The push run of the same commit
  passed on another CPU. The model was added to the exact list; no golden changed and no
  tolerance was added. The root cause is now known (F46), and any new runner CPU model can
  cause the same failure until it is observed and listed.

## F23. T-TSAN results and negative control

- **No ThreadSanitizer reports** in:
  - T-MULTI: four hosts and four random loader threads, with coalescing, and with every
    request built (100 builds);
  - concurrent wavetable builds from two loader threads, states compared bit for bit;
  - concurrent FFT transforms in both KISS modes;
  - T-RAPID 100;
  - and the P4 host tests.
- **Negative control.** The FFT test compiled against the **pristine** upstream
  `fourier_transform.h` (without patch 0004) produced 886 TSan data-race reports inside KISS
  FFT before it was stopped. The test detects the shared-scratch race that patch 0004 removes.

## F24. T-FUZZ results

- **`fuzz_base64_lfo`:** 10,000,000 executions in 548 s, no crash.
  - The strict Base64 decoder never disagreed with `base64DecodedSize` or with the
    JUCE-derived decoder on any string it accepted.
  - No accepted LFO rendered a non-finite buffer.
- **`fuzz_preset`:** 642,803 executions on 4 workers in 6,933 s, under ASan+UBSan with
  coverage of the whole closure.
  - 0 crashes, 0 timeouts (120 s), 0 out-of-memory events (4 GiB).
  - The 983-input merged corpus replays with 534 accepted and built presets and **0**
    non-finite renders.
  - **Below the 10,000,000 required** because every accepted input builds a fresh engine
    (~0.27 s under ASan); see `docs/P5_COMPLETION.md` "What remains".
- **`fuzz_preset_read` (supplementary, loader gate only):** 10,129,556 executions in two
  runs (6,804,819 + 3,324,737, summed from libFuzzer's own output), 0 crashes, timeouts
  or out-of-memory events. It does not substitute for the `fuzz_preset` count.
- **No crash was found**, so `tests/fuzz/regressions/` holds no reproducers yet.

## F25. Upstream PCM save path is lossy (observation, P6)

`utils::floatToPcmData` (utils.cpp:68, used by `Sample::stateToJson` and FileSource saving)
assigns `clamp(value * kPcmScale, -kPcmScale, kPcmScale)` (kPcmScale = 32767) to an `int16_t`,
so the float-to-integer conversion truncates toward zero, while `pcmToFloatData` (utils.cpp:82)
decodes `pcm * (1.0f / kPcmScale)`. A float produced by the decoder
does not always map back to the same integer under truncation, so each upstream save/load
cycle can move a value by one LSB, and -32768 (valid in a file) becomes -32767. Together
with F11 this made upstream-style export fail T-ROUNDTRIP (first P6 run: 51 failures:
sample and FileSource hashes, A != B).

Resolution (P6, our export only; upstream unchanged): `pcm16FromFloats` uses the exact
inverse of the decoder (round to nearest of `double(f) * 32767`, clamp to [-32768, 32767]).
`test_roundtrip` checks the inverse on all 65,536 int16 values. A value that did not come
from PCM (the default sample noise of a preset without a sample) is reported as
`export.pcm_rounded` (Info).

## F11 follow-up (P6): decision

The export writes the sample's own data (offset `kBufferSamples`, `originalLength()` frames)
instead of upstream's guard-offset serialization. Loading the export gives the same channel
data as the original (T-ROUNDTRIP, engine dumps with sample hashes). Upstream's own save
behaviour is unchanged.

## F15 resolution (P6): seed control

`BuildOptions::deterministicSeeds` / `EngineHost::Options::deterministicSeeds`, `compat-render
--deterministic --seed-base N` and `vcompat::resetSeedCounterForTesting` set the seed counter
under the builder lock immediately before construction, after pre-warming `RandomValues`
(which otherwise takes one seed in the middle of the first build of a process). Results:

- T-DET: every valid fixture is bit-identical twice in fresh processes and twice in one
  process with `--deterministic`; 21 of 24 fixtures depend on the seed base.
- T-MULTI deterministic clause: renders of four concurrently loading hosts equal
  single-instance renders bit for bit, while other threads build non-deterministically.
- Without `--deterministic`, behaviour stays upstream's (seeds continue across builds); the
  T-DET and T-MULTI negative controls show the difference.

Not resolved by this: REF-A for random-using presets. Upstream in a fresh process has the
`RandomValues` gap; `--deterministic` removes it. A fresh-process render without
`--deterministic` reproduces upstream's sequence only if both programs construct the same
generators in the same order (unverified beyond the P4 REF-A scope, P8).

## F26. T-DENORM: timer interrupts in per-block timing (measurement note, P6)

Per-block CPU time on the development VM (kernel CONFIG_HZ=250) shows one block in about 35
taking ~50 µs longer: the 4 ms timer interrupt is charged to the running thread. The spikes
are equally frequent in the first 2 s (still audible tail) and the last 10 s (far below
-650 dBFS); per-second medians are flat (104–113 µs). This is why the T-DENORM rule uses the
median and 90th percentile, not the 99th (`docs/DESIGN.md` §14).

Second observation: slower periods lasting seconds. In the UBSan suite on `0458498`,
per-second medians inside one render varied from 228 to 441 µs, including at 3–4 s where
the output was still at -209 dBFS, and T-DENORM failed (p90 1.804 ×); the same build passed
on `4f1cc0b`. Such periods come from the machine (other virtual machines, frequency), not
from the signal. T-DENORM therefore renders the tail three times (bit-identical outputs)
and uses the per-block minimum; single-render ratios are still printed. Neither observation
is a defect of the engine. Upstream's tail settles at a constant residual of about -678 to
-684 dBFS (a normal float, not a denormal) after ~16 s in the T-DENORM configuration.

## F27. Use-after-free in the new round-trip test (ours, fixed)

The `asan-ubsan` CI job on checkpoint `e77c3a1` failed `preset_roundtrip`:
`heap-use-after-free` in `test_roundtrip.cpp:135`. The relabelling check took a pointer
into a temporary (`parse(original).find("synth_version")`) destroyed at the end of the full
expression. The GCC and Clang release builds had passed by chance. Fixed in `4f1cc0b` (the
parsed documents are kept alive); test code only, no library code involved. The local
ASan run of the fixed test: `test_roundtrip: 275 checks, 0 failures`.

## F28. Data race in the new multidet test harness (ours, fixed)

The `tsan` CI job failed `host_multidet` and `host_multidet_small` on checkpoint `eb7e363`
(the commit that added the test; push run 50739737219, pull-request run 50739742848) and
again on `4f1cc0b` (runs 50740505544, 50740512303), with the same report at
`test_engine_host.cpp:971`: the two non-deterministic builder threads called `CHECK()`, which
increments the test framework's plain global counter (`vtest::checks()::count`),
concurrently with the main thread. Fixed in `0458498` (failures counted in an atomic,
checked on the main thread after `join()`). Test code only; no host or engine code was
involved, and the TSan report named no other location. Local TSan run after the fix:
`host_multidet_small` 0 warnings, 8/8 instances equal
(`docs/evidence/p6/tsan-multidet_small-after-fix.log`).

# P7 findings (JUCE 8.0.6 coexistence, 2026-12-21)

## F29. The shim's number parsing differed from real JUCE (ours, fixed)

The JUCE reference vectors added in P7 (`tests/juce_vectors/`, computed by real JUCE 6.0.5
and 8.0.6) showed that two shim members were approximations, not exact copies:

- `String::getIntValue` was a hand-written loop that rejected a leading `+` ("+5" gave 0).
  JUCE 6.0.5 and 8.0.6 call `atoi` (`CharPointer_UTF8::getIntValue32`), which gives 5. The
  P2 unit test had asserted the wrong value (`== 0`, "JUCE does not accept '+'").
- `String::getDoubleValue` parsed with `std::istringstream`. JUCE 6.0.5's
  `CharacterFunctions::readDoubleValue` (non-MinGW branch) copies at most 18 significant
  digits into a buffer, drops leading integer zeros (so "-0" becomes "-" and gives +0.0),
  returns NaN for an exponent magnitude above 308 and +infinity for "-inf", and calls
  `strtod_l` in the C locale.

The shim of `c3f7301`, run against the committed vectors
(`docs/evidence/p7/test_shim-old-shim-c3f7301-vs-juce-vectors.log`): **11 of 3,232 cases
differ from JUCE 6.0.5** ("+5"; "-0", "-00", "-0e5"; "-inf"; "1e309", "-1e309"; "1e-320",
"4.9e-324", "1e-400"; "0.000000000000000000001234"), 9 from JUCE 8.0.6. Fixed in P7:
`getIntValue` is `(int) strtol(text, nullptr, 10)` (what glibc and Apple's libc define
`atoi` as, without `atoi`'s undefined behaviour on overflow), and `getDoubleValue` is a port
of JUCE 6.0.5's `readDoubleValue` (ISC notice already in the file; the exponent accumulator
saturates instead of overflowing `int`). After the fix: 0 of 3,232 cases differ from
JUCE 6.0.5.

Impact on sound: none found and none expected. Upstream reaches these two functions only
from `tuning.cpp`'s text parsers (Scala, `.kbm`, `.tun` files; never called, and the
shim's `File` reads nothing) and from `LoadSave::compareVersionStrings`, which the P3
loader only reaches with versions of the form `MAJOR.MINOR.PATCH`, at most four digits each
(`src/core/version.h`), where the old and new code agree. With the corrected shim, the full
GCC and Clang suites (46 tests each, `render_fixtures`, `render_det` and `preset_roundtrip`
included) pass unchanged, and the
REF-A null test was run again on the `kiss_upstream` tree: 8/8 cases bit-identical, as in
P4 (`docs/evidence/p7/refa_null_midi-kissup.log`). That is still only the P4 REF-A scope
(one scripted MIDI sequence and one chord, two presets, Linux), not sound parity.

## F30. JUCE 6.0.5 and JUCE 8.0.6 parse some numbers differently (observation)

On the same 3,232 inputs the two JUCE versions differ in 6 cases, all in
`String::getDoubleValue`/`getFloatValue`: "-inf" (6.0.5: +infinity, 8.0.6: -infinity),
"1e309" and "-1e309" (6.0.5: NaN, 8.0.6: ±infinity), "1e-320", "4.9e-324" and "1e-400"
(6.0.5: NaN, 8.0.6: 0). Every other case, Base64 included, is identical. The shim follows
JUCE 6.0.5, the version Vital 1.0.6 was built with; `test_shim` lists the six cases on every
run and fails on any other difference. For DUB MACHINE this means: a JUCE 8 plug-in that
parsed the same text with its own `juce::String` could get a different value in these edge
cases; the engine itself never parses such text (F29).

## F31. Standard-library code shared between the engine and JUCE (integration note)

In one executable, a C++ template instantiated by both the engine libraries and JUCE (for
example `std::vector<float>::~vector`) exists twice as a weak symbol, and the linker keeps
one copy for both. The engine's objects are compiled with `-ffast-math` and JUCE's are not,
so a shared template doing floating-point arithmetic could make the engine run JUCE's copy
(or the reverse) and change results slightly. `audit_juce8.py` lists every shared
instantiation and fails on any that looks like floating-point work: GCC 13 Release shares 15
(destructors, reference counting, integer-vector growth, typeinfo), Clang 18 ASan+UBSan 30
(also `std::vector<float>` construction and growth, which copy values but do no
arithmetic). None does floating-point arithmetic, and the renders are bit-identical to
`compat-render`. The list depends on compiler, standard library and flags, so it must be
re-checked in DUB MACHINE's own build (Apple clang, libc++; P9 or integration).

## F32. Upstream classes in the global namespace (integration note)

20 upstream classes have linkable symbols in the global namespace (`FileSource`,
`LineGenerator`, `LoadSave`, `PitchDetector`, `Tuning`, `WaveSource`, `WavetableCreator`,
... the full list is printed by `audit_juce8.py` [4e]). None clashes with JUCE 8.0.6 (no
shared symbol, [4b]). If DUB MACHINE's own code defined a class with the same name and a
vtable or inline member, the linker could merge them silently (an ODR violation that no
linker reports). DUB MACHINE's source was not read (not accessible from this session), so
this is unverified for DUB MACHINE. Options when integrating: check DUB MACHINE's symbols
with the same intersection check, or seal the engine (one relocatable object with hidden
symbols made local), which needs the public API marked with default visibility first.

**P10 update (read-only check, 2026-12-22).** With the owner's approval, DUB MACHINE (a
private repository) was read at `1670f0aaf7d514b203988398ef94d1b0f6e71799`, without any
change to it. Two checks were made:

- Source: none of the 20 names above occurs anywhere in DUB MACHINE's `src/` or `tests/`.
  Its portable DSP code declares its classes inside its own namespace.
- Symbols: DUB MACHINE's portable DSP library was built on Linux (GCC 13, Release, out of
  tree in a scratch directory) and its externally visible definitions intersected with those
  of `libvcompat_upstream.a` and `libvcompat_core.a`. The only shared symbol is one
  standard-library template instance (`std::vector<float>::_M_default_append`), which is
  defined identically by the standard library and is harmless. No non-standard symbol is shared.

Not checked: DUB MACHINE's JUCE plug-in layer, its tests' global `operator new`/`delete`
replacement together with the engine (the engine archives define neither, P7 [4c]), and a
combined plug-in link on macOS. **F32 therefore stays open** until the same intersection
check (`audit_juce8.py` [4b], [4e]) runs on an integrated build.

## F33. Problems in the new P7 test tools (ours, fixed)

- `scan_symbols.sh` counted `nm`'s file-name lines, so a build directory named
  `build-juce8` produced "mentioning 'juce': 4". It now skips those lines.
- `audit_juce8.py` first treated compiler and sanitizer runtime artefacts
  (`DW.ref.__gxx_personality_v0`, `__clang_call_terminate`, `___asan_globals_registered`)
  and some standard-library names as clashes; it now classifies standard-library entities
  by their mangled names. The new `ldd` check rejected `libresolv`, which Clang's static
  sanitizer runtimes link; it is accepted only when the binary contains such a runtime
  (checked on the ASan, UBSan and TSan builds; release builds depend on the C/C++ runtime
  only).
- `juce8_tests.py` first gave compat-render the chord "C3,Eb3,G3,Bb3", which upstream's
  note-name convention reads as 48 51 55 **46**, while the JUCE executable played 58; 28 of
  32 comparisons differed until both used MIDI numbers. Not an engine difference.
- The vector files were first placed in `tests/fixtures/`, which `fixture_reproducibility`
  requires to contain only generated fixtures; they moved to `tests/juce_vectors/`.
- **Found by CI after the checkpoint (`9248771`):** `build_isolation` failed in both
  T-JUCE8 CI jobs with 16 "object depends on a JUCE header" lines, each naming a JUCE
  module object file, not a header. CMake 3.31 on the runner records the linker's own
  dependency file (`--dependency-file`, GNU ld 2.35+), so `ninja -t deps` also lists link
  edges, whose dependencies are the linked objects; the check read the JUCE test
  executable's linked objects as headers. CMake 3.28 here records no link edges, so the
  local run passed (confirmed with CMake 3.31.6 from PyPI on a two-file project). The
  check now tells compile edges from link edges: headers are checked for compile edges, and
  every linked input of a link edge outside `tests/juce8` is checked for JUCE objects,
  which makes the check stricter than before, not weaker.

## F34. Seed history differs between fresh processes of different programs (P8)

Upstream draws random oscillator phases and random-LFO seeds from one process-wide counter
(`RandomValues`, upstream `utilities/synth_constants`/`random_lfo`). Its value when the
playing engine is built depends on everything the process constructed first:

- compat-render: the control catalog (`src/core/engine/catalog.cpp:17`) builds one
  `vital::SoundEngine` before the playing engine, so a fresh compat-render plays at
  seed 11 (checked: a fresh render equals `--deterministic --seed-base 11`, all samples).
- REF-A: `RandomValues` is created lazily inside engine construction; a fresh REF-A
  equals none of our seed bases 0 to 400, and differs from its own `--seed-base 0`.
- REF-B: a fresh `sloppy-render` equals our `--seed-base 2` (residual 2 LSB of 24 bits;
  next best seed: 0.646).

22 of the 173 fixtures are seed-sensitive (REF-A's fresh render differs from its
deterministic one). For all 22, the deterministic rows are bit-identical to REF-A (same
seed base in both programs). Their fresh-process rows (44) fail the null test and are
reported as failed, explained by this finding. This is the process-history effect already
documented in P6 (deterministic mode), not a DSP difference; it also means a retail Vital
render of a seed-sensitive preset can never be matched sample for sample, only by
spectral metrics.

## F35. Out-of-range values: upstream crashes, our loader clamps (P8)

The P3 `normalize` fixture is deliberately out of range: `oversampling` 30,
`osc_1_unison_voices` 2.3, `osc_1_level` -1.

- Upstream crashes on it: REF-A (SIGSEGV, exit -11) and REF-B (SIGSEGV, after warning that
  oversampling was set to 2x). Oversampling 30 alone crashes both; the other two values
  alone do not. REF-A's dump shows an oversampling factor of 2^30.
- Our loader clamps oversampling to 3 and the level to 0, and snaps unison 2.3 to 2
  (`control.clamped`, `control.indexed_snapped`). The dumps differ in exactly these
  controls and the derived oversampling factor.
- Single-value checks: our snap of unison 2.3 to 2 is bit-identical to REF-A. Level -1
  (upstream, which does not crash on it alone) versus our clamp to 0: both produce only a
  decaying start transient (ours peak -10.96 dBFS, REF-A -13.29 dBFS) and are silent after
  about 0.1 s.

No reference output exists for this fixture; it is the one tier-1 fixture whose REF-A
threshold is **not met**. The clamp is deliberate (P3) and keeps the engine from
crashing.

## F36. Formant filter "vocal tract" style is a silent stub in public 1.0.6 (P8)

Filter model 5 style 2 is an empty stub in the public 1.0.6 source and outputs silence.
Our engine and REF-A output silence bit-identically, and our loader warns
`feature.formant_vocal_tract_stub`. REF-B substitutes the AOIE style (comment in
`sloppy_engine.cpp`: the style is an empty stub in the public source and Vital 1.6.4 makes
sound with it); its render is sample-identical to its own style-0 render. The REF-B
comparisons and the T-DSP filter row fail for this fixture and stay failed: the feature
is unsupported (tier 3 in practice), reported at import.

## F37. The Formant model ignores the cutoff control (P8)

`FormantFilter::setupFilter` takes each formant's cutoff from its formant table (x/y,
blend, transpose) and never reads `filter_state.midi_cutoff`. A cutoff LFO therefore
cannot move the spectrum: the T-DSP "cutoff moves" row fails for `filter_sweep_m5`
(centroid max/min 1.0003; the rule asks for at least 1.2). REF-A is bit-identical and REF-B within every
threshold, so this is upstream behaviour, recorded as a failed row with this explanation.

## F38. Harness bug: T-LOAD dumps compared across FFT backends (P8, ours, fixed)

The first full run compared REF-A's state dump with the dump of the default build
(`kiss_fixed`). Wavetable frames made through the FFT (Audio File sources and
frequency-domain modifiers) differ between FFT backends, so 5 fixtures differed. The
decisive comparison now uses the `kiss_upstream` build (REF-A's backend): 0 differences
for all 5. The default-build comparison is kept as information and names the differing
paths (all wavetable data).

## F39. Method decisions made after seeing results (P8)

Both were made after the first runs and are recorded in `docs/PARITY_REPORT.md`:

1. **REF-B output stage.** REF-B writes 24-bit PCM through JUCE 6.0.5, which clips at
   ±1.0 and truncates to 24 bits; our float output keeps upstream's ±2.1 range. 94 of the
   342 judged renders go above full scale. Compared raw, 6 of them fail a REF-B threshold
   (chords of `filter_m3_s4`, `fx_eq`, `mod_lfo_rate`, `mod_matrix`, `osc_three_unison`,
   `sample_osc`; raw spectral convergence up to 0.323, ΔLUFS up to 1.94) and the raw null
   residual peaks of the clipped renders range from −61.0 to +0.8 dBFS (unclipped: at most
   −74.6 dBFS); no render that stays within full scale fails
   raw. The REF-B metrics are now computed after applying
   REF-B's exact output stage to our render (`compare.refb_writer`: clip, `roundToInt` of
   x·(2^31−1), arithmetic shift by 8). Raw metrics stay in the JSON. No threshold changed.
2. **REF-B seed base 2.** Random fixtures failed against REF-B because of F34. Our renders
   for REF-B use `--deterministic --seed-base 2`, the seed state a fresh REF-B has.

## F40. P3 tier-2/3 fixtures cannot reveal unison renumbering (P8)

The P3 `version_1_5`, `version_1_6` and `tier_3` fixtures have one unison voice, so the
stack-style conversion of the 1.x layer is inaudible and they render like `init`. P8 adds
14 newer-version fixtures: every 1.5-era stack style 0–12 with four voices, and a complex
1.6.0 preset. All pass the REF-B thresholds (residual ≤ −126 dBFS). REF-B applies the same
SLOPPY conversion rules, so this confirms that our conversion matches SLOPPY's, not that
it matches retail Vital 1.5/1.6 (still unverified; `version.provisional_rules`).

## F41. Open question Q1 measured: upstream's KISS branch changes Inharmonic Stretch (P8)

P2 recorded (DESIGN §8, PROGRESS Q1) that upstream's KISS inverse FFT reads the unused
upper half of its buffer (`data[N+2..2N)`), which the vDSP branch, `juce_dsp` and our
`kiss_fixed` never read; Q1 named one site that leaves that range stale
(`wave_frame.cpp` `toTimeDomain`) and asked for a measurement. P8 measured the whole
effect on every fixture (our `kiss_fixed` default build against our `kiss_upstream` build,
which is bit-identical to REF-A) and found a second, larger site. The per-fixture numbers
below are the combined effect of the KISS branch (upper-half reads and its Nyquist
handling); they are not split by site.

- **Spectral morph "Inharmonic Stretch" (type 4, `osc_morph_4`): large difference.**
  `inharmonicScaleMorph` (`spectral_morph.h`) stores its shifted-index table at
  `dest + 2 + kMaxPolyIndex`, that is from float 2052 after the transform input, inside the
  range upstream KISS reads back. Upstream's KISS branch therefore adds the index table to
  the spectrum: its chord is 19.9 LU louder than `kiss_fixed` (spectral convergence 7.7,
  residual +9.9 dBFS). REF-B (`juce_dsp`) agrees with `kiss_fixed` to 2 LSB (residual
  −128.9 dBFS); REF-A against REF-B: ΔLUFS 13.6 LU after REF-B's clip, convergence 3.6.
  The table depends only on the morph amount, so the upstream result is deterministic
  (REF-A and `kiss_upstream` are bit-identical).
- **Other FFT-dependent fixtures: small differences.** Residual peaks −44.9 dBFS
  (`complex_fm_bass`), −54.2 (`osc_warp_7`), −59.0 (`osc_morph_10`), −59.5 (`osc_warp_8`),
  then −62 to −77 for wavetable fixtures; spectral convergence ≤ 0.0019. 154 of 173
  fixtures differ by at most −90 dBFS; 4 are bit-identical.

So the shipped Linux build (`kiss_fixed`, chosen in P2 to follow the vDSP packing
contract) follows the `juce_dsp`/vDSP behaviour, and REF-A's tier-1 null test is run with
the matched `kiss_upstream` build as the specification's "same FFT" requires. Which FFT the
retail Vital binaries use on each platform is not verified here; if a retail Linux or
Windows build used the KISS branch, Inharmonic Stretch presets would sound louder there
than with this engine. No engine change was made.

## F42. `host_denorm` register check read the register mid-arithmetic under Clang (P8, ours, test; fixed)

**Found by CI:** push run 50937147386 (commit `9395680`), job "clang / ubuntu-24.04":
`host_denorm` failed one check, "host FP control register unchanged after process()",
in 1 of 33,750 blocks; the timing part passed (last 10 s median 1.003x, max 1.108x). The
pull-request run of the same commit (50937154066) passed, and so had every earlier run.

**Cause (test, not engine).** The test reads MXCSR immediately before and after
`EngineHost::process()` and requires the two values to be equal; `process()` saves the
register at entry and restores it at exit. The disassembly of the Clang 18 test binary
shows the "before" read (`stmxcsr`) scheduled *between* the multiply and the add of the
preceding `threadCpuSeconds()` (`mulsd` … `stmxcsr` … `addsd`); GCC keeps program order.
The compiler may do this because, without FP-environment access enabled, it treats FP
arithmetic as having no side effects. When the multiply is exact and the add is not, the
add sets the sticky inexact flag (0x0020) after the "before" read but before `process()`
saves the register; `process()` then restores exactly what it saved, so "after" carries
the flag and differs from "before". The multiply `tv_nsec · 1e-9` is exact only when
`tv_nsec` is a power of two (the mantissa of 1e-9 is odd), and the add is then inexact for
`tv_sec ≥ 1`: shown by `docs/evidence/p8/inexact-flag-demo.log` (multiply leaves
`0x1F80`, add gives `0x1FA0`). This explains a rare, timing-dependent failure in the Clang
tree only. The failed block itself cannot be re-examined, so this is the established
mechanism, not a replay of that block.

**Fix.** An empty `asm volatile` with the timing value as an operand makes its arithmetic
complete before the "before" read (verified in the new disassembly: `addsd` now precedes
`stmxcsr`, and only integer instructions lie between the reads and the call). The check is
unchanged (exact equality of the whole register, flags included), and the test now prints
the differing bits if it ever fails again. Re-run after the fix
(`docs/evidence/p8/host_denorm-after-fix.log`): 0 of 33,750 blocks changed in the GCC,
Clang, Clang ASan+UBSan and GCC ASan trees. No engine code changed.

The P6 condition is unaffected and still applies: in that re-run the slowest single block
was above 1.5x in the two ASan trees (1.956x and 1.535x), so the original every-block
wording would fail; T-DENORM passes only under the recorded rule.

## F43. ARM64 default document differs by a few ULP: FMA contraction (P9, build-profile difference)

**Observed.** On AArch64 (GCC 13 and Clang 18, native Neoverse-N2 and qemu) the default
document that the loader builds differs from the x86-64 one: 1,147 of 2,048 floats of the
default wavetable frame (in each of the three default wavetables) by up to 4 ULP (at most
5.96e-8), and 29 of the 44,100 16-bit values of the default sample by 1. Every fixture's re-generated bytes and 3 of 24 T-LOAD engine states
(`wavetable_custom`, `wavetable_filesource`, `wavetable_modifiers`) therefore differ from the
x86-64 goldens; T-UPGRADE's upgraded document is identical.

**Cause, measured.** The upstream units are compiled with `-ffast-math`, and on AArch64 both
compilers fuse multiply-adds into `fmadd`/`fmla` (3,015 fused instructions in the AArch64 GCC
`compat-render`, 2,995 in the AArch64 Clang one; the x86-64 builds, without `-mfma`, have none;
counted with `objdump -d`). A diagnostic AArch64 GCC
build with `-ffp-contract=off` (0 fused instructions) produces a default document
**byte-identical** to x86-64 GCC and Clang (SHA-256 `597b1f1b…` for all three); the `toInt`
rounding change of F44 leaves it unchanged. Diagnostic builds are local only, never
committed.

**Handling.** Not changed (upstream arithmetic as compiled). The goldens for AArch64 were not
reviewed, so T-LOAD, T-UPGRADE and the reproducibility test run every independent check,
report the comparison and exit 77 (skipped), never passed (AGENTS.md P9 rule). In audio the
contraction alone is small: ARM64 renders with and without contraction stay within −60 dBFS
residual for all 70 renders of the T-ARCH subset (52 within −120 dBFS).

## F44. `toInt` rounds on x86-64 and truncates on ARM64 (upstream platform difference; P9 measured)

Upstream maps `vital::utils::toInt` (and `truncToInt`, which is `toInt`) to SSE2
`cvtps2dq` (round to nearest even) and to NEON `vcvtq_s32_f32` (truncate toward zero). 34
call sites outside `poly_utils.h` use them (19 in `synth_oscillator.cpp`, among them the
wavetable frame index; 5 in `phaser.cpp`; 3 in `modulation_connection_processor.cpp`; …).
`test_arch_conversions` executes the instructions and pins the behaviour on both
architectures (for example frame position 254.6 selects frame 255 on x86-64 and 254 on
ARM64).

**Audible effect, measured** with a diagnostic AArch64 build whose `toInt` rounds like SSE2
(local only): against the normal AArch64 build, 35 of 70 T-ARCH subset renders differ by more
than −60 dBFS residual peak and 12 are identical. The Quantize warp (`osc_warp_3`, phase
quantized with `trunc`/`toInt`) is the clearest case: x86-64 against ARM64 differs by
−1.61 LU (chord) and −1.54 LU (note), spectral convergence 0.30–0.34; with rounding the
loudness difference is 0.000 LU and the spectral convergence 0.004–0.010.

**Handling.** Not changed (handoff R3: measure, do not change the call sites). The ARM64
build therefore runs upstream's own NEON code path; retail Vital built for ARM64 from the
same code would behave the same way (not verified against a retail binary).

## F45. Pulse-width warp depends on out-of-range conversion (upstream platform difference; P9)

Related to F6 (`INT_MAX` used as a float constant).

`pulseWidthPhase` clamps `phase * distortion` to `[INT_MIN, INT_MAX]` as floats and converts
with `toInt`; `pulseWidthWindow` then mutes every sample whose converted phase equals
`INT_MIN`. But `(float)INT_MAX` is 2^31, outside `int32_t`. SSE2 returns the "integer
indefinite" value `0x80000000` (`INT_MIN`) for it, so on x86-64 those samples are muted;
NEON's `fcvtzs` saturates to `INT_MAX`, so on ARM64 they are not muted and the waveform
differs. `test_arch_conversions` pins both results (x86-64: −2147483648 and window 0;
AArch64: 2147483647 and window 1).

**Measured:** `osc_warp_6` (Pulse Width) differs by +0.24 LU (chord) and +0.12 LU (note),
spectral convergence 0.30 and 0.13; rounding alone (F44) changes nothing; a diagnostic ARM64
build that also maps out-of-range values to `INT_MIN` like SSE2 brings it to 0.000 LU and
spectral convergence 0.004 and 0.001. Not changed (upstream behaviour, measured).

## F46. Approximate reciprocals make x86-64 output depend on the CPU vendor (root cause of F22; P9)

**Background.** F22 (P4/P5) found GCC builds producing different exact states on some Intel
CPUs and kept a CPU-keyed golden profile; the cause was open.

**Mechanism.** Under `-ffast-math` both GCC and Clang replace floating-point divisions (and
GCC `1/sqrtf`) in upstream DSP code with the approximate instructions `rcpps`/`rsqrtps` plus
one Newton-Raphson step (248 such instructions in the GCC `compat-render`, 286 in the Clang
one: `DirtyFilter`, `LadderFilter`, `CombFilter`, `SynthOscillator`, `Envelope`, `Reverb`,
`Delay`, …). Intel's and AMD's manuals only bound these approximations (relative error ≤
1.5 × 2^-12); the exact results are implementation-specific and differ between vendors.

**Evidence.**
1. `qemu-x86_64 -cpu max` (8.2) computes these instructions as full-precision division and
   square root: a probe program gives `rcpss` equal to the correctly rounded 1/x for 8 of 8
   inputs under qemu and 2 of 8 on the development CPU (Intel Xeon, model `0xcf`), and
   `rsqrtss` equal to the rounded 1/sqrt(x) for 7 of 8 and 1 of 8. Running the same x86-64
   binaries under qemu changes the output of both builds (`compat-render --preset
   tests/fixtures/parity/complex_dub_chord.vital --notes 60 --length 1 --tail 0.5
   --deterministic`: GCC data SHA-256 `97fb1621…` native, `569ab2d2…` emulated; Clang
   `9b152657…` and `e7682187…`; re-measured for this report).
2. In the P9 CI runs the GCC jobs ran on "AMD EPYC 7763" and the Clang jobs on "Intel(R)
   Xeon(R) 6975P-C". The CI GCC T-ARCH renders equal the local Intel GCC renders in only 4 of
   346; the CI Clang renders (Intel) equal the local Intel Clang renders in 346 of 346.
3. glibc's FMA/AVX2 dispatch is not the cause: disabling FMA and AVX2 through
   `GLIBC_TUNABLES` (verified effective in `ld.so --list-diagnostics`) leaves the GCC and
   Clang output unchanged. Disabling SSE4.1 does change the GCC output (GCC also calls
   glibc's vector math library `libmvec`, which dispatches on SSE4.1; Clang does not use it);
   every x86-64 server CPU in question has SSE4.1, so this does not explain the vendor split.
4. ARM64 has no such dependence: the reciprocal estimates are architecturally defined there,
   and upstream's AArch64 division is a real `fdiv`. All 346 ARM64 GCC renders are
   bit-identical between the native Neoverse-N2 runner and qemu (F50).

**Consequence.** x86-64 exact results are a property of the CPU vendor as well as of the
build. This applies equally to any x86-64 build of the upstream code compiled with
`-ffast-math` (retail behaviour not verified). The CPU-keyed GCC golden profile stays as it
is (no golden changed). The evidence does not yet show a Clang golden difference between
vendors; it predicts one wherever the affected code reaches a golden, and none has been seen
in CI so far.

## F47. T-ARCH: x86-64 against ARM64 on Linux and macOS (P9, results)

Native runs in GitHub Actions (push run 50956207016 and pull-request run 50956213565 of
`718648e`; identical numbers): every valid and parity fixture (173) in two scenarios, 346
renders per compiler, ARM64 (Neoverse-N2) against x86-64 of the same compiler, kiss_fixed
FFT, deterministic seeds.

| Measure | GCC | Clang |
|---|---|---|
| bit-identical | 2 | 2 |
| residual peak ≤ −120 / ≤ −90 / ≤ −60 dBFS | 33 / 6 / 57 | 33 / 2 / 57 |
| above −60 dBFS ("investigate") | 248 | 252 |
| residual RMS, median | −75.6 dBFS | −78.0 dBFS |
| loudness difference \|ΔLUFS\|, median / 95th percentile / max | 0.00001 / 0.0009 / 1.61 LU | 0.00001 / 0.0007 / 1.61 LU |
| residual peak, median | −47.5 dBFS | −47.6 dBFS |
| renders above 0.1 LU | 4 (`osc_warp_3`, `osc_warp_6`) | 4 (the same) |
| spectral convergence, median / max | 4.3e-4 / 0.34 | 1.4e-4 / 0.34 |

**Investigation (R3).** Every render above −60 dBFS was investigated by mechanism with
controlled builds on a 35-fixture subset (the 15 worst and every 8th of the rest, 70
renders):
- the only loudness differences above 0.1 LU are fully explained: `osc_warp_3` by
  truncation (F44) and `osc_warp_6` by out-of-range conversion (F45);
- FMA contraction alone is below −60 dBFS everywhere (F43);
- `toInt` rounding moves 35 of 70 renders (F44);
- **combined (controlled experiment).** x86-64 GCC run with exact reciprocals
  (`qemu-x86_64`, F46) against AArch64 GCC with SSE2-style conversion (a diagnostic build
  whose `toInt` rounds and maps out-of-range values to `INT_MIN`), with and without FMA
  contraction: the renders above −60 dBFS fall from 57 to 36 of 70 and those within
  −120 dBFS rise from 4 to 23; the largest loudness difference falls from 1.61 LU to
  **0.0012 LU** (median 0.0001 LU) and the largest spectral convergence from 0.34 to 0.045.
  The same x86 binary with and without exact reciprocals differs above −60 dBFS in 55 of 70
  renders, so the approximate reciprocals matter as much on x86 itself as across
  architectures. `complex_fm_bass` (−3.9 dBFS before) leaves the "investigate" band.
- **what remains.** The 36 renders still above −60 dBFS are nonlinear, phase-sensitive
  patches (FM warps `osc_warp_7/8`, distortion `fx_distortion_t4/t5`, `osc_warp_1`, …;
  residual peak −7.8 to −35 dBFS) with unchanged loudness and spectrum envelope. Their
  remaining last-bit sources are not attributed further; candidates are GCC's calls into
  glibc's vector maths library (different algorithms on x86-64 and AArch64; Clang does not
  use it and shows the same picture, so it is not the main one) and target-specific code
  generation that `-ffast-math` allows (reassociation, instruction selection).

**macOS 15 ARM64** (manual run 50970839807, `8e2e1b7`, Apple clang 17, the same 346
renders against the x86-64 Clang renders made in the same run). The workflow splits the
difference into its two possible causes:

| Comparison | bit-identical | ≤ −120 / ≤ −90 / ≤ −60 dBFS | above −60 dBFS | residual RMS median | \|ΔLUFS\| max | spectral convergence max |
|---|---|---|---|---|---|---|
| architecture: x86-64 KISS against macOS KISS | 2 | 32 / 3 / 57 | 252 | −76.8 dBFS | 1.61 LU (`osc_warp_3`) | 0.34 |
| FFT backend: macOS KISS against macOS vDSP | 8 | 293 / 30 / 15 | **0** | −145.6 dBFS | 0.000 LU | 0.0000 |
| overall: x86-64 against macOS vDSP (shipped build) | 2 | 33 / 2 / 57 | 252 | −76.8 dBFS | 1.61 LU (`osc_warp_3`) | 0.34 |

- The macOS architecture comparison matches the Linux ARM64 Clang one band for band (252
  renders above −60 dBFS in both; the same four renders above 0.1 LU, `osc_warp_3` and
  `osc_warp_6`, explained by F44 and F45), so Apple Silicon behaves like the Neoverse-N2.
- **vDSP against KISS (`kiss_fixed`): every render is within −92.4 dBFS** (worst
  `complex_fm_bass`), 8 are bit-identical, and loudness does not change. The FFT backend
  therefore contributes nothing audible on macOS; the x86-64-to-Mac differences come from
  the architecture (F43–F46). T-FFT on macOS: `test_fft_vdsp` 2,027 checks, 0 failures,
  largest error 7.8e-9 against a double-precision DFT (limit 1e-4); Nyquist kept, as the
  specification states for vDSP.

The ARM64 output is therefore a faithful run of upstream's own NEON path, not a bit-exact
copy of x86-64. The P8 parity results (155 of 156 bit-identical to REF-A) remain x86-64
results; REF-A was not built on ARM64.

## F48. Memory per engine exceeds the provisional G9 limit (P9, resource finding)

T-BENCH (fresh process per scenario) measures, on every CI machine (x86-64 AMD and Intel,
ARM64 Neoverse-N2) and locally: first engine about 145.4 MiB resident, a second engine
144.9 MiB more, 154.5 MiB with 4× oversampling. G9's provisional limit is 128 MiB per
engine, so it is **exceeded** by about 14–21 % on Linux. A heap profile (valgrind 3.22
massif, x86-64 GCC build, `compat-render --preset tests/fixtures/init.vital --notes 60
--length 0.2 --tail 0`) puts the heap peak at 139.5 MiB (146,253,559 bytes), dominated by
the copies upstream makes when `VoiceHandler::setSampleRate` → `createAddedProcessors`
clones each voice's processors for the maximum polyphony: `SynthOscillator` copies 53.2 MiB
(37.8 %) and `CombFilter` copies 34.0 MiB (24.1 %); then the reverb (8.0 + 4.0 MiB) and the
delay (8.0 + 8.0 MiB) buffers; 570 smaller sites hold 18.2 MiB. This is upstream's
preallocation design (nothing is allocated on the audio thread), not a leak. REF-A's memory
was not measured. Not changed in P9. Reducing it would need an upstream patch (for
example sizing voices to the preset's polyphony), which is outside P9.

**macOS 15 ARM64** (manual run 50970839807, `8e2e1b7`, "Apple M1 (Virtual)", 3 threads):
the largest first-engine resident growth is **143.3 MiB** (8-note chord scenario), also above
the provisional 128 MiB. macOS's resident-size figures are less regular than Linux's (macOS
compresses and lazily maps memory): first-engine growth ranges from 11.2 to 143.3 MiB by
scenario, and the second-engine growth from 17.0 to 152.3 MiB. The peak growth with two
engines is 147.5–230.6 MiB. G9 is provisional and is reported, not relaxed.

**Growth over time (G8's "no unbounded growth").** T-BENCH does not track resident size over
time. The evidence is indirect: T-ALLOC counts **0** allocations and frees inside
`EngineHost::process` after warm-up for every valid fixture on macOS too (C++ `new`/`delete`
counting there; Linux counts `malloc` as well), and LeakSanitizer (part of ASan on Linux)
reports no leak in any test. A long resident-size trace was not run.

## F49. T-BENCH and G8 on the CI machines (P9, measurements)

G8 is defined on macos-15 (48 kHz, block 128): heavy scenario (8 notes, 3 oscillators,
unison 8, all effects) p99 ≤ 50 % of the block budget, crossfade p99 ≤ 75 %. The Linux CI
machines are reported for information:

| Machine (job) | heavy p99 | crossfade p99 |
|---|---|---|
| x86-64 AMD EPYC 7763 (GCC, push run) | 44.0 % | 94.4 % |
| x86-64 Intel Xeon 6975P-C (Clang, push run) | 30.2 % | 66.8 % |
| ARM64 Neoverse-N2 (GCC; push / pull-request run) | 47.8 % / 46.4 % | 96.8 % / 95.5 % |
| ARM64 Neoverse-N2 (Clang; push / pull-request run) | 42.6 % / 43.5 % | 89.0 % / 87.0 % |

(`718648e`, runs 50956207016 and 50956213565; 4 vCPU shared cloud runners, not isolated.)

During a crossfade two engines run in the same block, so its cost is about twice the
heavy scenario's; on three of the four machines that exceeds 75 %.

**macos-15 ARM64, the machine G8 is defined on** (manual run 50970839807, `8e2e1b7`,
"Apple M1 (Virtual)", 3 hardware threads, vDSP FFT, 1 s warm-up and 5 s measured per run;
48 runs, 0 failed). At 48 kHz, block 128 (budget 2,666.67 µs):

| Scenario | average | p99 | max |
|---|---|---|---|
| silence | 0.7 % | 3.2 % | 20.7 % |
| 1 note | 1.0 % | 2.7 % | 5.5 % |
| 8-note chord | 2.8 % | 9.2 % | 14.8 % |
| 8 notes, unison 8 | 3.1 % | 7.9 % | 12.2 % |
| **heavy: 8 notes, 3 oscillators, unison 8, all effects** | 24.7 % | **61.2 %** | 147.6 % |
| 8 notes, 4× oversampling | 5.0 % | 14.0 % | 66.9 % |
| 16 voices | 4.3 % | 8.8 % | 16.6 % |
| **crossfade** (120 measured blocks, 31 swaps) | 39.9 % | **100.6 %** | 106.1 % |

**G8 is not met on this runner:** heavy p99 61.2 % (limit 50 %), crossfade p99 100.6 %
(limit 75 %). The average load is moderate (24.7 % and 39.9 %), but single blocks are
uneven: the heavy scenario's slowest block took 147.6 % of the budget. Caveats, none of which
changes the verdict: the runner is a virtual machine on shared Apple hardware, not a
dedicated M1 MacBook Air (the specification itself notes the difference); it has 3 threads
and the benchmark is not isolated from the other processes of the job; the crossfade figure
comes from 120 blocks, so its p99 is close to its maximum. The upstream DSP was not changed
to improve these numbers (out of P9 scope; any optimisation would have to keep output
bit-identical). The owner's own M1 is untested.

## F50. Method checks for P9 (procedure)

- **qemu against native ARM64.** The local AArch64 GCC renders under `qemu-aarch64` are
  bit-identical to the native Neoverse-N2 CI renders for all 346 T-ARCH renders, so the
  local diagnostic experiments (F43–F45) measure what native hardware does. qemu was never
  used for timing.
- **Emulated suite.** The full suite under qemu (older test files, before the golden policy
  and the `scan_symbols.sh` fix) passed 40 tests; `fixture_reproducibility` and
  `symbol_scan` failed for those two since-fixed reasons, `preset_load` and `host_alloc`
  timed out at emulation speed, and `render_det` was stopped. Superseded by the native ARM64
  CI suite: 48 of 48, three of them skipped by the golden policy.
- **Unreviewed goldens are skipped, not passed** (AGENTS.md P9 rule): on ARM64 Linux T-LOAD
  reports 21 of 24 engine states equal to the x86-64 golden (F43), T-UPGRADE an identical
  document, and the reproducibility diagnostic 203 of 259 regenerated fixture files differing (the
  fixture generator embeds the engine's default document, which differs by F43; not checked
  file by file).

## F51. Apple's C++ library (libc++) differs from GNU libstdc++ in three ways that matter (P9)

1. **No floating-point `std::from_chars`.** The first manual macOS run (50964576019) failed
   to compile `src/core/json_value.cpp` (Apple clang 17, Xcode 16.4 SDK): libc++ provides only
   the integer overloads. Fixed with `src/core/decimal_number.cpp`: `std::from_chars` where the
   library has it (libstdc++, so Linux is unchanged) and `strtod_l` in the "C" locale
   otherwise, with the same status rules (overflow: the result is infinite; underflow: a
   non-zero token rounds to zero; subnormal results are accepted, as `std::from_chars` does;
   errno is not used because C leaves underflow's errno implementation-defined).
   `test_decimal_number`: 43 edge cases against independently computed bits on every platform;
   200,000 round trips; and, where both exist, 300,000 random tokens and 20,000 exact
   round-half-even midpoints (plus nudged neighbours) with **0 disagreements**. A libstdc++
   build forced onto the `strtod_l` path passes T-LOAD, T-UPGRADE and T-VALIDATE unchanged.
2. **`std::to_chars` for `double` needs macOS 13.3** in Apple's headers (availability
   attribute), so the downloadable package's deployment target is 13.3, not 11.0 as first
   planned. The main build uses the specification's 15.0.
3. **`std::complex<float>` is computed differently.** libstdc++ calls glibc's `cabsf`,
   `cargf` and `cexpf`; libc++ implements `abs`, `arg` and `exp` itself with `hypotf`,
   `atan2f`, `expf` and `logb`/`scalbn`. Upstream's wavetable code (`WaveFrame` frequency
   domain, the Phase Shift and Frequency Filter modifiers, the Shepard tone source) uses
   `std::complex<float>`, so a Linux build with Clang and `-stdlib=libc++` gives different
   wavetable frames for `wavetable_modifiers` (2 of 3 wavetables; the plain wave source is
   identical) and fails the exact T-LOAD golden. Measured locally with Clang 18 + libc++ 18 and
   Clang 19 + libc++ 19 (both build with no warning in project code). This is a property of
   the C++ library, so it applies to macOS as well. Handling: a libc++ build is now an
   unreviewed golden platform (`Linux-x86_64-kiss_fixed-clang-libcxx`), reported as skipped,
   never passed.

## F52. Tool fix from the first ARM64 JUCE 8 job (P9)

The new T-JUCE8 job on `ubuntu-24.04-arm` (commit `568e134`) rendered 32 of 32 bit-identical
to `compat-render`, but `juce8_audit` failed: AArch64 `readelf` prints an extra
`[VARIANT_PCS]` column for vector-call functions (GCC's libmvec references such as
`_ZGVnN4v_sinf`), so the visibility parser read `UND` as a symbol name. Fixed in `dd11095`
by dropping bracketed annotations before reading the columns; x86-64 audit unchanged (PASS);
the local AArch64 libraries give 37 default-visibility symbols, all standard-library
templates. No rule was relaxed.

## F53. Two test-tool fixes from the manual macOS runs (P9)

Manual run 50967580587 (`d7f0646`) built everything (2 warnings in the build log, none in
project code), passed `juce8_selftest` and rendered 32 of 32
bit-identical through JUCE 8, then stopped at two failures of our own tools:

1. **`juce8_audit` on Mach-O.** Apple's `nm -m` prints "weak external automatically hidden
   NAME" for weak definitions the linker may hide; the parser took the word "automatically"
   as the symbol name. Fixed in `1b3f51d`: the phrase is recognised, and such symbols are
   still **counted as default visibility** (the stricter reading), with their number printed
   (run 50970839807: 4, all in the standard library, 0 outside it).
2. **`render_cli` picked `--fft vdsp` as the mismatching backend**, which is the backend of a
   macOS build, so the expected "does not match this build" error never came (ASan+UBSan
   job: 48 of 49 passed, no sanitizer report). Fixed in `8e2e1b7`: the test reads the
   build's backend from a report first and asks for a different one.

Run 50970839807 (`8e2e1b7`) then passed every job. No rule or threshold was relaxed.

## F54. Test results are logs and JSON, not JUnit XML (P10, evidence rule)

The specification's evidence rules ask that each test write machine-readable results
(JUnit XML or JSON) that CI uploads. Checked in P10: CI uploads JSON for the engine-state
dumps (`actual-states/*.json`), the benchmark (`bench.json`), the runtime comparison
(`runtime-comparison.json`), T-ARCH and the parity results (`tests/data/parity/`). For the
other tests it uploads plain CTest logs (`ctest.log`, `ctest-spec.log`, `ctest-juce8.log`,
…). No job passes `--output-junit` to CTest. The rule is therefore **partly met**. The fix
would be one CTest option per job, which changes CI and is not part of P10; it is recorded
for the owner's decision. No test result is affected.

## Index: every finding and its status (end of P10)

| ID | Finding | Kind | Status |
|---|---|---|---|
| F1 | Random-phase negative float → `uint32_t` | UB (upstream) | Fixed, patch 0003 |
| F2 | `RandomGenerator::next_seed_` data race | Data race (upstream) | Fixed, patch 0002; TSan-clean in T-MULTI/T-RAPID |
| F3 | KISS FFT singleton scratch shared by threads | Data race (upstream) | Fixed for KISS, patch 0004; negative control in F23. vDSP (P9): one shared transform per size, no scratch; `test_fft_vdsp` concurrent check (2 threads × 2,560 transforms, 0 mismatches) passes under macOS TSan with 0 reports (Accelerate itself is not instrumented) |
| F4 | `-ffast-math` removes finite checks | Build hazard | Resolved in P3 (safe loader without fast-math; linked-executable test) |
| F5 | Engine leaves FTZ/DAZ set | Observation | Resolved by the host (P3/P4 FP save/restore, tested); P7: nests correctly inside a JUCE 8 `processBlock` under `juce::ScopedNoDenormals` |
| F6 | `INT_MAX`/`UINT_MAX` as float constants | Observation (defined) | Documented; no change |
| F7 | Stack VLA in KISS FFT | Observation | Documented; 2048-point frame size fixed |
| F8 | Reads of possibly-undecoded memory after Base64 | Upstream hazard | Prevented by exact decoded-size validation (P3); fuzzed (fuzz_base64_lfo) |
| F9 | Legacy conversion and wavetable hazards | Upstream hazards | Prevented by validation (P3); fuzzed (fuzz_preset) |
| F10 | Null modulation-buffer pointer arithmetic | UB (upstream) | Fixed, patch 0006 |
| F11 | Sample serializer offset | Upstream behaviour | Documented; P6 export writes actual sample data (F11 follow-up) |
| F12 | Channel-specific all-notes-off forwarding | Upstream behaviour | Kept bug-compatible, pinned by a test (P4) |
| F13 | Callback allocation/lifetime risks | Real-time | Measured: 0 audio-thread allocations (P4, P5 T-MULTI) |
| F14 | Upstream KISS branch needs `<complex>` (REF-A) | Build observation | Worked around in REF-A only |
| F15 | Random output depends on process history | Determinism | Resolved by seed control (P6): T-DET, T-MULTI deterministic clause; REF-A for random presets still P8 |
| F16 | Output clamp at ±2.1 | Upstream behaviour | Documented |
| F17 | P4 sanitizer results | Results | Clean; extended by P5 |
| F18 | UBSan instrumentation changes fast-math wavetable results | Build-profile difference | Exact reviewed profile; not UB (valgrind-clean, `-fno-fast-math` identical) |
| F19 | Request ids queued out of order by concurrent callers | Concurrency bug (ours) | Fixed; checked by T-MULTI |
| F20 | Implicit-conversion sites | Informational, defined | Documented; no change |
| F21 | GCC `-Wmismatched-new-delete` false positive | Build (ours) | Scoped suppression with reason |
| F22 | CPU-specific GCC 13 wavetable math | Build-profile difference | Exact CPU profile extended (again in P10: Xeon Platinum 8370C, after a CI failure on that runner); root cause found in P9: approximate reciprocal instructions differ by CPU vendor (F46) |
| F23 | T-TSAN results and negative control | Results | Clean |
| F24 | T-FUZZ results | Results | No crash; fuzz_preset execution count below the required 10M (open; `docs/FUZZ_PRESET_COMPLETION.md`) |
| F25 | Upstream PCM save path truncates | Upstream behaviour | Export uses the exact inverse (P6); upstream unchanged |
| F26 | Timer interrupts and slow periods in per-block timing | Measurement note | T-DENORM uses median and p90 of the per-block minimum of three renders (P6) |
| F27 | Use-after-free in `test_roundtrip` | Memory bug (ours, test) | Fixed in `4f1cc0b`; found by CI ASan |
| F28 | Data race in the multidet test harness | Data race (ours, test) | Fixed in `0458498`; found by CI TSan |
| F29 | Shim `getIntValue`/`getDoubleValue` differed from real JUCE (11 of 3,232 cases) | Shim bug (ours) | Fixed in P7; 0 differences from JUCE 6.0.5; no effect on sound |
| F30 | JUCE 6.0.5 and 8.0.6 parse 6 numeric edge cases differently | Observation | Shim follows 6.0.5; listed by every `test_shim` run |
| F31 | Weak standard-library instantiations shared with JUCE | Integration note | None does floating-point work on Linux GCC/Clang; re-check in DUB MACHINE's build |
| F32 | 20 upstream classes in the global namespace | Integration note | No clash with JUCE 8.0.6. P10 read-only check of DUB MACHINE `1670f0a` (source and portable DSP library): no shared name. **Open** until an integrated plug-in build is checked |
| F33 | False positives and a note mismatch in the new P7 test tools; link edges read as headers (CI, CMake 3.31) | Test tools (ours) | Fixed (the last one after the checkpoint, found by CI) |
| F34 | Seed history differs between fresh processes of different programs | Measurement note | Deterministic rows bit-identical for all 22 seed-sensitive fixtures; 44 fresh rows failed, explained (P8) |
| F35 | `normalize`: upstream crashes on oversampling 30; our loader clamps | Upstream crash / deliberate deviation | Tier-1 REF-A threshold **not met** for this fixture (no reference output); explained |
| F36 | Formant vocal-tract style is a silent stub in public 1.0.6 | Unsupported feature (upstream) | Bit-identical to REF-A (silence); REF-B rows failed, explained; reported at import |
| F37 | Formant model ignores the cutoff control | Upstream behaviour | T-DSP cutoff row failed, explained; REF-A bit-identical |
| F38 | T-LOAD dump compared across FFT backends | Harness bug (ours) | Fixed in P8; 0 differences with REF-A's backend |
| F39 | REF-B output stage and seed base | Method decisions after seeing results | Recorded; no threshold changed |
| F40 | P3 tier-2/3 fixtures inaudible for unison conversion | Test coverage | 14 fixtures added; all pass REF-B (SLOPPY rules, not retail) |
| F41 | Upstream KISS inverse reads Inharmonic Stretch's index table (Q1 measured) | Upstream platform difference | Measured: `osc_morph_4` +19.9 LU on the KISS branch; shipped `kiss_fixed` matches REF-B (`juce_dsp`) |
| F42 | `host_denorm` read MXCSR between two FP operations under Clang | Test measurement bug (ours) | Fixed in P8 (barrier; check unchanged, differing bits now printed); found by CI push run 50937147386 |
| F43 | ARM64 default document differs by a few ULP (FMA contraction) | Build-profile difference (P9) | Measured; ARM64 goldens unreviewed, reported as skipped |
| F44 | `toInt` rounds on x86-64, truncates on ARM64 | Upstream platform difference (P9) | Measured (`test_arch_conversions`); explains `osc_warp_3`; not changed |
| F45 | Pulse-width warp depends on out-of-range conversion | Upstream platform difference (P9) | Measured; explains `osc_warp_6`; not changed |
| F46 | Approximate reciprocals differ by CPU vendor | Root cause of F22 (P9) | Measured (native and emulated); not changed |
| F47 | T-ARCH x86-64 against ARM64 (Linux and macOS) | Results (P9, report only) | Every render above −60 dBFS investigated; loudness outliers explained; FFT backend difference on macOS ≤ −92 dBFS |
| F48 | Memory per engine above the provisional G9 limit | Resource finding (P9) | **G9 not met**: 145.4–154.6 MiB Linux, 143.3 MiB macOS (limit 128 MiB, provisional); upstream preallocation; not changed |
| F49 | T-BENCH and G8 | Measurements (P9) | **G8 not met** on macos-15: heavy p99 61.2 % (50 %), crossfade p99 100.6 % (75 %) |
| F50 | Method checks (qemu, emulated suite, golden policy) | Procedure (P9) | qemu bit-identical to native ARM64 for 346 renders |
| F51 | Apple libc++: no float `from_chars`; `to_chars` needs 13.3; different `complex<float>` | Portability (P9) | Fixed (`decimal_number`); package targets 13.3; libc++ goldens unreviewed |
| F52 | AArch64 `readelf` column broke `juce8_audit` | Test tool (ours, P9) | Fixed in `dd11095`; found by CI |
| F53 | macOS `nm` "automatically hidden" broke `juce8_audit`; `render_cli` assumed a non-vDSP build | Test tools (ours, P9) | Fixed in `1b3f51d` and `8e2e1b7`; found by manual macOS run 50967580587 |
| F54 | Test results are logs and JSON, not JUnit XML | Evidence rule (P10) | **Partly met**; CI change not made (owner's decision) |
