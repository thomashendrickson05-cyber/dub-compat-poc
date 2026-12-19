# Undefined behaviour and floating-point report (initial, P2)

Scope: what was measured or read while making the upstream closure build in P2. The
sanitizer runs (UBSan, ASan, TSan) are milestone P5 and **have not been run**.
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

## F4. `-ffast-math` removes `std::isfinite` / NaN checks (open; P3 decision)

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

Options for P3 (not decided, needs owner approval of P3 first): validate parameter values
in the new loader (`vcompat_core`, no fast-math) before they reach the engine; or compile
the JSON parsing path without fast-math. Upstream Vital as shipped has the same
behaviour, so "fixing" it may itself be a deviation from upstream that must be recorded.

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
