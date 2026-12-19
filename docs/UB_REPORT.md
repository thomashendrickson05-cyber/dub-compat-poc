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
