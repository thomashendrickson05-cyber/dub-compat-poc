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

## Index: every finding and its status (end of P8)

| ID | Finding | Kind | Status |
|---|---|---|---|
| F1 | Random-phase negative float → `uint32_t` | UB (upstream) | Fixed, patch 0003 |
| F2 | `RandomGenerator::next_seed_` data race | Data race (upstream) | Fixed, patch 0002; TSan-clean in T-MULTI/T-RAPID |
| F3 | KISS FFT singleton scratch shared by threads | Data race (upstream) | Fixed for KISS, patch 0004; negative control in F23; vDSP unmeasured (P9) |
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
| F22 | CPU-specific GCC 13 wavetable math | Build-profile difference | Exact CPU profile extended; root cause open (P9) |
| F23 | T-TSAN results and negative control | Results | Clean |
| F24 | T-FUZZ results | Results | No crash; fuzz_preset execution count below the required 10M (open; `docs/FUZZ_PRESET_COMPLETION.md`) |
| F25 | Upstream PCM save path truncates | Upstream behaviour | Export uses the exact inverse (P6); upstream unchanged |
| F26 | Timer interrupts and slow periods in per-block timing | Measurement note | T-DENORM uses median and p90 of the per-block minimum of three renders (P6) |
| F27 | Use-after-free in `test_roundtrip` | Memory bug (ours, test) | Fixed in `4f1cc0b`; found by CI ASan |
| F28 | Data race in the multidet test harness | Data race (ours, test) | Fixed in `0458498`; found by CI TSan |
| F29 | Shim `getIntValue`/`getDoubleValue` differed from real JUCE (11 of 3,232 cases) | Shim bug (ours) | Fixed in P7; 0 differences from JUCE 6.0.5; no effect on sound |
| F30 | JUCE 6.0.5 and 8.0.6 parse 6 numeric edge cases differently | Observation | Shim follows 6.0.5; listed by every `test_shim` run |
| F31 | Weak standard-library instantiations shared with JUCE | Integration note | None does floating-point work on Linux GCC/Clang; re-check in DUB MACHINE's build |
| F32 | 20 upstream classes in the global namespace | Integration note | No clash with JUCE 8.0.6; unverified against DUB MACHINE's own code |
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
