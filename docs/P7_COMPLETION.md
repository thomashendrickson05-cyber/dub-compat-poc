# P7 completion checklist: JUCE 8.0.6 coexistence (T-JUCE8)

On 2026-12-21 the owner **conditionally accepted P6** (final commit `c3f7301`, GitHub
Actions green: push run 50750688326, pull-request run 50750695966, all 12 jobs) and
authorized **P7 only**: coexistence with JUCE 8.0.6, dependency and symbol isolation, and
fit with DUB MACHINE's architecture. This checklist maps every P7 requirement of the
original specification (the P7 row of the milestone table, risk R6, the T-JUCE8 row of the
test catalog, and the T-SHIM and T-NET items that name the T-JUCE8 executable or Linux) to
its implementation and real evidence. The full specification is private and is not in this
repository; only the pass rules needed to judge each row are paraphrased.

**Outstanding from P5 (unchanged by P7):** T-FUZZ `fuzz_preset` has 642,803 of the
required 10,000,000 executions. It is **not met** and is not marked passed; the loader-only
`fuzz_preset_read` count does not substitute for it. Procedure:
`docs/FUZZ_PRESET_COMPLETION.md`.

**Condition of the P6 acceptance (unchanged by P7):** T-DENORM passes only under the rule
as recorded in `docs/P6_COMPLETION.md` (median and 90th percentile of the per-block minimum
of three renders; the rule was changed twice after seeing results). Strict compliance with
the original every-block wording is **not** claimed; local GCC, Clang and UBSan runs would
fail that literal reading. `host_denorm` still runs in every suite and passes under that
rule; on the final P7 code the local Clang run had one block of 3,750 above 1.5x (max
1.554x), GCC none (`docs/evidence/p7/host_denorm-gcc-clang.log`).

Status words:
- **pass**: a test ran and met the stated rule (output linked);
- **pass, with a stated difference**: the rule is met except for a named, explained detail;
- **not met** / **not run**: stated plainly.

Evidence folder: `docs/evidence/p7/`. Environment: Ubuntu 24.04.5 (Linux 6.18, x86-64),
GCC 13.3.0, Clang 18.1.3, CMake 3.28.3, Ninja 1.11.1, 4 vCPU. CI: GitHub `ubuntu-24.04`
runners (GCC 13.3.0, Clang 18, CMake 3.31.6). Platforms: **Linux x86-64 only**. macOS,
ARM64, Windows and Apple Clang were not run (macOS workflows are forbidden without
approval; ARM64 is P9).

## Milestone rule (specification, P7 row)

> T-JUCE8 passes on Linux: build, run and symbol audit.

| Part | Status | Evidence |
|---|---|---|
| Build (`juce8_coexistence`, JUCE 8.0.6 at DUB MACHINE's pin, fatal linker warnings) | **pass** (GCC Release, Clang Release, Clang ASan+UBSan; locally and in CI) | `build-juce8*.log`, CI job "T-JUCE8 … / JUCE 8.0.6" step "Build" |
| Run (`juce8_selftest`, `juce8_render`) | **pass** | `ctest-juce8-*-verbose.log` |
| Symbol audit (`juce8_audit`: `audit_juce8.py` + `scan_symbols.sh`) | **pass** | `ctest-juce8-*-verbose.log` |

## T-JUCE8 (test catalog row)

> Build `tests/juce8/coexistence.cpp` linking JUCE 8.0.6 (`51a8a6d`) `juce_core`,
> `juce_audio_basics`, `juce_audio_processors` and `vcompat_core` + `vcompat_upstream` into
> one executable, using `juce::String`, `juce::Base64`, `juce::MemoryOutputStream` and
> `juce::FloatVectorOperations::disableDenormalisedNumberSupport`, rendering `fx_chain.vital`
> through `EngineHost`; then run `scan_symbols.sh`. Pass: links with no duplicate-symbol
> warnings and no suppression flags; output bit-identical to `compat-render` built without
> JUCE (same flags); `nm -C` over the compatibility libraries lists zero `juce::` symbols;
> the JUCE calls give correct results.

| Pass condition | Implementation | Status and evidence |
|---|---|---|
| One executable linking the three JUCE modules and both compatibility libraries | `tests/juce8/CMakeLists.txt`: `juce_add_console_app(juce8_coexistence)`, links `juce::juce_core`, `juce_audio_basics`, `juce_audio_processors`, `juce_audio_utils` (DUB MACHINE's plug-in links it), `vcompat_core`, `vcompat_upstream` | **pass**: builds in all three configurations; build-log warnings: GCC 0, Clang 27 (Release and ASan+UBSan), all 27 in upstream Vital code, the same ones every Clang build has shown since P2; none in JUCE or our code (`-Werror` on our files) |
| JUCE 8.0.6 at `51a8a6d7aeae7326956d747737ccf1575e61e209`, FetchContent, `GIT_SUBMODULES ""` | `cmake/Juce8.cmake`; configure fails unless the fetched tree's `git HEAD` is the pin | **pass**: CI prints `51a8a6d7aeae7326956d747737ccf1575e61e209` from `git -C build/_deps/juce-src rev-parse HEAD` |
| No duplicate-symbol warnings | `-Wl,--fatal-warnings` on the link; `audit_juce8.py` [3a] re-runs the exact Ninja link (output must be empty), [3b] links **every** object of both archives next to the JUCE objects (a plain archive link only pulls the members it needs), [3c] negative control | **pass**: [3a] and [3b] linker output 0 bytes; [3c] one extra object redefining `vcompat::EngineHost::setControl(int, double)` makes the probe fail with "multiple definition" |
| No suppression flags | `audit_juce8.py` [2] rejects `--allow-multiple-definition`, `-allow_multiple_definition`, `-z muldefs`, `--noinhibit-exec`, the unresolved-symbol relaxations, `-force_load` and `--no-fatal-warnings` on the link line, and requires `-Wl,--fatal-warnings` on Linux | **pass** |
| Bit-identical to `compat-render` built without JUCE (same flags) | `tests/juce8/juce8_tests.py` (`juce8_render`): `compat-render --deterministic` vs. `juce8_coexistence render` (`juce::AudioProcessor` → `EngineHost`), WAV `data` bytes compared | **pass**: 32 of 32 comparisons bit-identical (fx_chain at blocks 128, 300, 1; at 44.1 kHz; all 24 valid fixtures; the T-MIDI file through fx_chain and mod_matrix read with `juce::MidiFile`). Deviation P7-2: the comparison `compat-render` is the one in the same tree (same objects, no JUCE); the main GCC tree's `compat-render` was also compared by hand: same data SHA-256 (`manual-checks.log`) |
| `nm -C` over the compatibility libraries: zero `juce::` symbols | `audit_juce8.py` [4a]; `scan_symbols.sh` | **pass**: 0 |
| The JUCE calls give correct results | `coexistence.cpp` `checkJuceApis` (in `juce8_selftest`): `juce::String`, `juce::Base64` (RFC 4648 section 10 vectors both ways; malformed input rejected), `juce::MemoryOutputStream`, `juce::FloatVectorOperations::disableDenormalisedNumberSupport` (sets and clears FTZ|DAZ in MXCSR) and `FloatVectorOperations::add`; in the render path `juce::MidiFile` reads the T-MIDI file and `juce::WavAudioFormat` writes the output that `juce8_render` compares | **pass**: `juce8_coexistence selftest: 59 checks, 0 failures` |
| Then run `scan_symbols.sh` | `audit_juce8.py` [5] | **pass** |

## Risk R6 (required items)

| Requirement | Implementation | Status |
|---|---|---|
| 1. Test target `juce8_coexistence` (above), rendering a preset while exercising `String`, `Base64`, `MemoryOutputStream`, `FloatVectorOperations` | as above | **pass** |
| 2. Symbol audit: no `juce::` in any compatibility object; no duplicate-symbol warnings; nothing hidden with `-allow_multiple_definition` or similar | as above; additionally [4b] the externally visible definitions of the compatibility archives and of the JUCE objects intersect only in standard-library template instantiations and runtime artefacts (F31; any other overlap, or any shared floating-point math symbol, fails); a planted `vital::` symbol is detected (self-test) | **pass**; F31: GCC 15 shared standard-library instantiations, Clang ASan+UBSan 30, none of them floating-point math |
| 3. `-fvisibility=hidden -fvisibility-inlines-hidden`, exporting only the `vcompat` API | flags on every compatibility target since P2; [1] checks every compile command; [4d] `readelf` visibility and `nm -D` exports | **pass, with a stated difference** (deviation P7-1): the libraries are static, so every symbol in them, the `vcompat` API included, is hidden, and the final executable exports **no** compatibility symbol dynamically. The only default-visibility definitions are standard-library instantiations, which libstdc++ declares with default visibility. No shared-library build exists, so no export macro was added |
| 4. `-ffast-math` only as a compile option, never on a link line; no `crtfastmath` | [1]/[2] of `audit_juce8.py`, check 3 of `check_build_isolation.py`; `set_fast_math` absent from `juce8_coexistence` and `compat-render` | **pass**; the detection was confirmed on a test program linked with `-ffast-math` (GCC and Clang; `manual-checks.log`). Compile-only scope as since P2: upstream unity units and the private engine wrappers (`AGENTS.md`), not the safe loader |
| 5. C++17 throughout | `CMAKE_CXX_STANDARD 17`; [1] checks every C++ compile command of the JUCE tree, JUCE included | **pass** |

## DUB MACHINE architecture fit (owner's P7 priority)

| Item | Status |
|---|---|
| The engine is hosted inside a real `juce::AudioProcessor` the way a JUCE 8 plug-in would (message-thread prepare and load, audio-thread `processBlock`, retirement serviced off the audio thread) | **done**: `CompatProcessor` in `coexistence.cpp`; table in `docs/DESIGN.md` §15 |
| No allocation in `processBlock` after warm-up, inside JUCE | **pass**: 0 (malloc counting; operator new counting under ASan) |
| Floating-point mode: `juce::ScopedNoDenormals` around `EngineHost::process`, which saves and restores the register | **pass**: FTZ|DAZ inside every block, unchanged by `EngineHost::process`, restored afterwards; a thread that already has FTZ|DAZ gives identical output |
| Two plug-in instances in one process | **pass**: two processors processed alternately give identical output |
| Namespaces: `using namespace juce; using namespace vcompat;` in one file | **pass**: `coexistence_names.cpp` compiles without ambiguity |
| Global `operator new`/`delete` (DUB MACHINE's tests replace them) | **pass**: the compatibility archives define neither, nor `malloc` and friends ([4c]) |
| Upstream classes in the global namespace (`SoundEngine`, `Wavetable`, …) | **not a clash here, unverified for DUB MACHINE**: 20 global-namespace class names listed by [4e] (F32); DUB MACHINE's own symbols could not be checked (its repository is not available to this work and must not be modified) |
| DUB MACHINE's build itself | **not done, by instruction**: no integration, DUB MACHINE untouched |

## T-SHIM item named by the catalog

> Decode JUCE-produced reference strings (generated once by the T-JUCE8 executable and
> committed).

| Item | Status |
|---|---|
| Reference vectors generated by the T-JUCE8 executable and committed | **pass**: `tests/juce_vectors/juce806_shim_vectors.tsv` (3,232 cases: Base64 both ways including malformed input, the `String`/`StringArray`/`File` members upstream uses, `MemoryOutputStream`), header lines name the generator and command; `juce8_selftest` regenerates it on every JUCE build and fails if it differs |
| The shim matches the JUCE it imitates | **pass, with a stated difference** (deviation P7-4): the shim follows JUCE 6.0.5 (Vital 1.0.6's version), so the same generator was also built against JUCE 6.0.5 (`reference/juce605-vectors.cpp`, REF-A tree) and `juce605_shim_vectors.tsv` committed. `shim_unit`: shim equals JUCE 6.0.5 on all 3,232 cases; differs from JUCE 8.0.6 only in the 6 cases where the two JUCE versions themselves differ (F30) |
| Found and fixed through this | **F29**: the shim's `getIntValue`/`getDoubleValue` differed from JUCE in 11 of 3,232 cases (`test_shim-old-shim-c3f7301-vs-juce-vectors.log`); fixed by porting JUCE 6.0.5's parsing (ISC, attributed). Sound unchanged: GCC and Clang suites unchanged, REF-A null test 8/8 bit-identical again (`refa_null_midi-kissup.log`) |

## T-NET items (Linux)

| Item | Status |
|---|---|
| `scan_symbols.sh`: `nm -u`/`nm -C` and `ldd` on Linux | **pass** in every tree (release, ASan, UBSan, TSan, GCC ASan, both JUCE trees); the `ldd` allowlist was added in P7 (accepts `libresolv` only next to a static sanitizer runtime) |
| `compat-render` runs successfully under `unshare -rn` (deviation P7-5: missing since P4, added now) | **pass**: `net_unshare` (only `lo` inside the namespace; fx_chain render, 72,000 frames, finite, peak > 1e-3) locally and in CI (the workflow lifts Ubuntu 24.04's AppArmor restriction on unprivileged user namespaces). Where namespaces are not allowed it reports **skipped** (exit 77), never passed |

## Regression suites on the final P7 code

See `docs/evidence/p7/suite-summary.txt` and PROGRESS.md ("Full suites").

## CI

See PROGRESS.md ("CI"): the push and pull-request runs of the final commit, and the
checkpoint failures found and fixed on the way (F33).

## Not covered by P7 (and why)

- macOS, Apple Clang, ARM64 (P9; macOS workflows need the owner's approval) and Windows.
- TSan with JUCE: the JUCE test is single-host and its threads are the engine host's own,
  which TSan already covers in the main tree (`host_multi*`, `host_loaders`); not run in the
  JUCE tree.
- DUB MACHINE's own symbols, build and plug-in formats (no integration by instruction).
- Sound parity with Vital beyond the P4 REF-A scope (P8). The REF-A result is 8/8
  bit-identical for one scripted MIDI sequence and one chord on two presets on Linux only;
  it is **not** comprehensive sound parity.
