# dub-compat-poc

This project can read .vital preset files. It is not affiliated with or endorsed by the makers of Vital.

An isolated **proof of concept** for a *compatibility engine*: a copy of the open-source
Vital 1.0.6 synthesis engine, separated from JUCE, from Vital's user interface and from
everything that touches files, the network or accounts. The goal is that DUB MACHINE can
one day load an imported `.vital` preset and have it sound the way it does in Vital.

This repository is **not** DUB MACHINE and is **not** connected to it. Nothing here is
integrated into DUB MACHINE yet.

## Where it stands (2026-12-22)

| Milestone | What it means | Status |
|---|---|---|
| P0 | Repository, rules (`AGENTS.md`), licence, documentation, Linux CI | Done |
| P1 | Import exactly the needed Vital 1.0.6 files, prove they match upstream byte for byte, audit licences | Done |
| P2 | Compile that engine **without JUCE**, using a small private stand-in | Done: builds and links with GCC 13 and Clang 18 on Linux; 10/10 tests pass |
| P3 | Preset loading, validation, version upgrade | **Done** (loader/CLI, 24 original valid + 82 malformed fixtures; clean local GCC/Clang 22/22, ASan/UBSan 8/8; see `PROGRESS.md` and PR checks) |
| P4 | Engine host, MIDI adapter, offline WAV renderer and required host-safety tests | **Done** (accepted by the owner at `1fa77c0`). T-MIDI, T-ALLOC, T-RETIRE, T-RAPID pass; REF-A: 8 random-free fixtures bit-identical for one scripted MIDI sequence on Linux. See `docs/P4_COMPLETION.md`. |
| P5 | Sanitizers (upstream code included), multi-instance stress, fuzzing | **Conditionally accepted** by the owner (final commit `140134f`). **One criterion is still outstanding:** `fuzz_preset` ran 642,803 of the required 10,000,000 executions; it must be finished on a dedicated machine (`docs/FUZZ_PRESET_COMPLETION.md`). See `docs/P5_COMPLETION.md`. |
| P6 | Deterministic playback, random seed control, preset round-trip export | **Conditionally accepted** by the owner (final commit `c3f7301`). T-DET, T-ROUNDTRIP, T-MULTI (deterministic clause) and T-DENORM (x86) pass on Linux x86-64. **Condition:** T-DENORM passes only under a rule changed twice after seeing results (both changes recorded); strict compliance with the original every-block wording is not claimed. See `docs/P6_COMPLETION.md`. |
| P7 | JUCE 8.0.6 coexistence (the engine linked next to real JUCE 8, as DUB MACHINE uses it) | **Accepted within its documented scope (2026-12-22).** T-JUCE8 passes on Linux x86-64: one executable links JUCE 8.0.6 and the engine with no duplicate-symbol warnings and no suppression flags, its renders are bit-identical to `compat-render`, and the engine libraries contain zero `juce::` symbols. Not tested on macOS or ARM64 (P9). See `docs/P7_COMPLETION.md`. |
| P8 | Reference parity: the engine's output compared with upstream Vital's own code path (REF-A) and with an independent build (REF-B) | **Accepted within its documented scope (2026-12-22).** 173 original presets compared. 155 of the 156 presets in Vital 1.0.6's own format are **bit-identical** to the public Vital 1.0.6 code (REF-A), including the engine state after loading; the one exception is a deliberately broken preset that crashes upstream itself. Against REF-B, 342 of 346 renders meet every spectral threshold; the 4 others are explained. Linux x86-64 only; the retail Vital app was not used. See `docs/PARITY_REPORT.md` and `docs/P8_COMPLETION.md`. |
| P9 | Native ARM64: Apple Silicon (macOS 15) and Linux ARM64 | **Conditionally accepted (2026-12-22).** Builds and passes every test suite on macOS 15 ARM64 (manual GitHub Actions run) and Linux ARM64, including JUCE 8.0.6 coexistence on macOS (32 of 32 renders bit-identical) and the memory and thread sanitizers (0 reports). The ARM64 sound differs from x86-64 only in tiny last-bit rounding, except two presets whose difference is fully explained; vDSP and KISS FFTs agree within −92 dBFS. **Two performance gates are not met** on GitHub's macOS runner: worst-block CPU load (p99 61 % for the heavy patch, limit 50 %; 101 % during a preset crossfade, limit 75 %) and memory (about 143 MiB per engine, provisional limit 128 MiB). A downloadable macOS ARM64 `compat-render` is an artifact of that run (not notarized). Exact ARM64 goldens are unreviewed, so those tests report "skipped". See `docs/P9_COMPLETION.md`. |
| P10 | Results and stop: final results document, go/no-go table, review checklist | **Done 2026-12-22; awaiting the owner's review.** See `docs/RESULTS.md`. No no-go condition was found; gates G1 (one macOS sub-check untested), G2 (fuzz count), G5 (one explained preset), G8 (CPU) and G9 (memory) are not fully met. |
| Later | Integration into DUB MACHINE, further platforms | **Not approved; not started.** An integration plan was given to the owner privately. |

What exists now: the engine compiles without JUCE (P2); presets are loaded, validated and
upgraded safely (P3); and P4 adds a real-time **engine host** (loads presets on a
background thread, swaps them in with a 10 ms crossfade, never allocates or frees memory
on the audio thread), a **MIDI adapter** that maps MIDI exactly as Vital does, and
**`compat-render`**, which writes the engine's sound to a WAV file.

How sure are we that it sounds like Vital? P8 measured it on Linux x86-64 with 173 of
the project's own presets, built to cover oscillators, wavetables, filters, modulation,
effects, samples, voice handling, oversampling and complex combinations:

- **Exact:** 155 presets are **identical to the last bit** to upstream Vital 1.0.6's own
  code (REF-A, a test-only build of the public source, `reference/`) when both use the same
  FFT and the same random seed, for chords, single notes and a scripted MIDI file, and the
  engine state after loading is identical too.
- **Explained exceptions:** one deliberately out-of-range preset crashes upstream itself
  (this engine clamps the values instead); presets with random elements match only when
  both programs start from the same seed; the Formant filter's "vocal tract" style is
  silent in the public source (here too, and the loader warns).
- **Approximate:** presets saved by Vital 1.5/1.6 are converted with rules taken from
  another project (SLOPPY); they match that project's renderer (REF-B), not real Vital
  1.5/1.6. The shipped Linux FFT follows Vital's Mac/`juce_dsp` behaviour; with upstream's
  other FFT code path, one wavetable effect (Inharmonic Stretch) sounds much louder.

This is evidence about the **public** Vital 1.0.6 source, **not** the retail Vital app,
which was not used. Nothing has been compared on macOS, ARM64 or Windows, and no
third-party presets have been tested. Details: `docs/PARITY_REPORT.md`.

P5 added safety evidence:
- the whole test suite under AddressSanitizer and UndefinedBehaviorSanitizer, with Vital's
  own code included;
- ThreadSanitizer on four engine hosts running at once;
- fuzzing of the preset loader.

See `docs/P5_COMPLETION.md` and `PROGRESS.md` for the real output.

P6 makes renders repeatable and presets exportable:
- **Deterministic mode** (`--deterministic`): random elements (random oscillator phase,
  random LFOs) start from a fixed seed, so the same preset and the same notes give
  bit-identical audio, in a fresh process or after other presets were loaded, and with four
  engine hosts loading presets at the same time. Without it, behaviour is Vital's own: random
  elements differ between loads.
- **Round-trip export** (`--export`): writes the loaded engine's state as a `.vital` file;
  exporting that file again gives the same bytes, and keys this engine does not know are
  kept. Sample data is written exactly (Vital's own save rounds it slightly).
- **Denormal check**: a 30-second fading effects tail does not slow the engine down, and the
  host's floating-point settings are restored after every block.

Deterministic mode does not make random presets sound like Vital's own renders of them:
a fresh Vital process starts from a different seed (P8, finding F34).

## Build and test (Linux)

Requirements: CMake ≥ 3.22, Ninja, C++17 GCC or Clang, Python 3 and GNU patch.
`strace` enables the file-access regression check. This Cloud workspace also has
`/workspace/.vcompat-tools/activate.sh` to activate the restored tools.

```bash
tools/scripts/verify_upstream.sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
```

For Clang, use a separate directory:
`CC=clang CXX=clang++ cmake -S . -B build-clang -G Ninja -DCMAKE_BUILD_TYPE=Release`.

Sanitizers (Clang; Vital's code is instrumented too): `-DVCOMPAT_SANITIZE="address;undefined"`
(T-ASAN), `-DVCOMPAT_SANITIZE="undefined;float-cast-overflow"` (T-UBSAN) or
`-DVCOMPAT_SANITIZE=thread` (T-TSAN). Use `-DCMAKE_BUILD_TYPE=RelWithDebInfo` and a separate
directory for each. Stress runs:
`build-tsan/tests/test_engine_host rapid tests/fixtures 1000 small` (T-RAPID 1,000) and
`build-tsan/tests/test_engine_host multi tests/fixtures 4 25 small all` (four hosts) and
`build-tsan/tests/test_engine_host multidet tests/fixtures 2 4 small` (four hosts, deterministic
clause).

Fuzzing (Clang, libFuzzer):

```bash
CC=clang CXX=clang++ cmake -S . -B build-fuzz -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DVCOMPAT_SANITIZE="address;undefined" -DVCOMPAT_BUILD_FUZZERS=ON
cmake --build build-fuzz --target fuzz_preset fuzz_preset_read fuzz_base64_lfo
mkdir -p work && cp tests/fuzz/corpus/fuzz_preset/* work/
build-fuzz/tests/fuzz_preset -fork=4 -dict=tests/fuzz/preset.dict -timeout=120 -rss_limit_mb=4096 work tests/fixtures
```

Every normal build replays the committed corpus as tests (`fuzz_replay_*`).

P7 checks that the engine can live inside a JUCE 8 plug-in like DUB MACHINE:
- **One program, both libraries:** a test program links real JUCE 8.0.6 (the exact version
  DUB MACHINE uses) together with the engine. It plays presets through a JUCE
  `AudioProcessor`, the way a plug-in's audio callback would, and writes the WAV with JUCE.
  The sound is **bit-identical** to `compat-render` (32 renders: every test preset, several
  block sizes, two sample rates and a MIDI file read by JUCE).
- **No name clashes:** the engine libraries contain no JUCE code. The linker reports no
  duplicate names, even when every engine object is forced in, and the only code shared
  with JUCE is the C++ standard library's own. Nothing is hidden with "allow duplicates"
  linker options.
- **Floating-point settings:** the plug-in's JUCE `ScopedNoDenormals` and the engine's own
  floating-point guard nest correctly; the engine never changes the host's settings.
- **No audio-thread allocation:** after a one-second warm-up the JUCE audio callback
  allocated nothing.
- **Compatibility layer checked against real JUCE:** the small JUCE stand-in used to
  compile Vital's code was compared with real JUCE 6.0.5 (Vital's version) and JUCE 8.0.6
  on 3,232 cases. This found and fixed two small text-to-number differences, which never
  affected sound.
- **No network:** `compat-render` also runs inside a sandbox with no network at all.

How to run the JUCE 8 test (Linux; downloads JUCE 8.0.6 from GitHub into the build folder):

```bash
sudo apt-get install ninja-build libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev \
  libxext-dev libxcomposite-dev libfreetype-dev libfontconfig1-dev libasound2-dev
cmake -S . -B build-juce8 -G Ninja -DCMAKE_BUILD_TYPE=Release -DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON
cmake --build build-juce8
ctest --test-dir build-juce8 -L juce8 --output-on-failure
```

## Render a preset to a WAV file

```bash
build/compat-render --preset tests/fixtures/init.vital --out init.wav --notes 48,51,55,58 --length 2 --tail 2
build/compat-render --preset my.vital --out song.wav --midi song.mid --tail 4 --report song.json
```

Options: `--rate` (default 48000), `--block` (128), `--bpm` (120), `--length` (3 s),
`--tail` (2 s), `--velocity` (0.8), `--release-velocity` (0.5), `--channel` (1),
`--fft kiss_fixed|kiss_upstream|vdsp` (must match the build), `--report FILE.json`,
`--allow-silence`, `--max-peak-dbfs` (+12). The output is a 32-bit float stereo WAV
exactly as the engine produced it: never normalized or limited. Exit codes: 0 ok,
2 preset rejected, 3 non-finite audio, 4 error, 5 unexpected silence, 6 too loud.
P6 options:
- `--deterministic [--seed-base N]`: fixed random seeds (default base 0), so repeated renders
  are bit-identical; `--repeat N` renders N times in the same process and fails (exit 4)
  unless all N are bit-identical. The report lists the SHA-256 of each render's audio data.
- `--export OUT.vital`: writes the engine's state as a preset (no audio is rendered; the
  render options are refused with it).

```bash
build/compat-render --preset tests/fixtures/random_phase.vital --out a.wav --deterministic --repeat 2
build/compat-render --preset tests/fixtures/roundtrip/unknown_keys.vital --export copy.vital
```

Note names follow upstream Vital's convention, in which the octave number changes at A:
C3 = 48 and C4 = 60 as usual, but A3 = 45 (the A below C3). MIDI numbers avoid any doubt.

Listening demonstrations: `python3 tools/demos/make_demos.py build/vcompat-preset
build/compat-render OUT_DIR` generates eight original presets and MIDI files and renders
them (technical and listening-safe sets). The audio is not stored in this repository.

REF-A reference comparison (test-only, optional, downloads upstream Vital into a folder
you choose): see `reference/README.md`.

## Try a preset

The CLI accepts a file path and prints JSON. It does not alter that file.

```bash
build/vcompat-preset inspect tests/fixtures/init.vital
build/vcompat-preset dump tests/fixtures/init.vital
build/vcompat-preset render-check tests/fixtures/init.vital
build/vcompat-preset upgrade your-preset.vital > upgraded.json
build/vcompat-preset default-document > default.json
```

`inspect` validates, classifies and reports corrections. `dump` also constructs a
fresh engine and exports its controls, connections, shapes and data hashes.
`render-check` checks a short note for finite audio and prints peak/RMS; it does
not write or play an audio file. `dump-waves` includes generated wavetable values
for diagnostics. `original` exports the preserved original document as canonical
JSON; `controls` lists parameter ranges.

On successful dump/upgrade/render commands, the structured import report goes to
stderr and the requested JSON goes to stdout. Rejections return exit 2 and a JSON
report on stdout; non-finite audio returns 3, internal/usage errors return 4.
Exit 0 means the requested operation succeeded, not that sound reproduction has
been verified.

Supported 1.0.x/older formats use the pinned upgrader. 1.5/1.6 rules are provisional,
with explicit warnings; unsupported newer features are approximated or skipped
and reported. 2.x is refused. Some early wavetable formats are refused for safety.
Compatible third-party `.vital` files can use this pipeline, but no proprietary
preset collection was imported or tested here. All bundled fixtures are original.

Options: `-DVCOMPAT_FFT=auto|vdsp|kiss_fixed|kiss_upstream`,
`-DVCOMPAT_X86_AVX2=ON`, `-DVCOMPAT_BUILD_TESTS=OFF`,
`-DVCOMPAT_SANITIZE="address;undefined"`. Exact golden tests cover `kiss_fixed` on
the documented Linux x86-64 toolchains (libstdc++); on any other platform they report
"skipped". Both KISS implementations and Apple vDSP remain preserved and regression-tested.
P9 compared macOS ARM64 (vDSP and KISS) and Linux ARM64 against x86-64 (T-ARCH,
`docs/UB_REPORT.md` F47); Windows remains untested.

**On a Mac (Apple Silicon, macOS 13.3 or later):** download the artifact
`compat-render-macos-arm64` from the manual "macos-arm64" GitHub Actions run listed in
`docs/P9_COMPLETION.md` and follow the `README.txt` inside (first-run Gatekeeper steps,
examples). To build from source instead: Xcode command-line tools, CMake and Ninja, then
`cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64`
and `cmake --build build`.

The owner accepted P4, conditionally accepted P5 (with the `fuzz_preset` count outstanding)
and P6 (with the T-DENORM condition), accepted P7 and P8 within their documented scope,
conditionally accepted P9, and authorized P10 only. P10 (the results document,
`docs/RESULTS.md`) is done and awaits review; integration and anything later are not
approved and not started. The original specification was supplied privately and is not in this public
repository.

## What is in here

| Path | Contents |
|---|---|
| `third_party/vital/pristine/` | The original Vital 1.0.6 files, unchanged (the reference copy) |
| `third_party/vital/patches/` | The 7 small changes made to them, each with its reason |
| `third_party/vital/src/` | Original + changes: what actually gets compiled |
| `compat/shim/` | A tiny JUCE-free replacement for the few JUCE pieces the engine uses (private to this build) |
| `include/vcompat/` | Public API: preset loading (`preset.h`) and the engine host (`engine_host.h`) |
| `tools/compat-render/`, `tools/vcompat-preset/` | The WAV renderer and the preset inspection tool |
| `tools/demos/` | Generator for the original listening demonstrations |
| `reference/` | Test-only reference renderer (REF-A) and the script that fetches and builds REF-B; never shipped |
| `tools/parity/` | The P8 comparison tools: metrics, runner, report generator, recorded explanations |
| `tests/fixtures/parity/`, `tests/data/parity/` | The 149 original parity presets and the per-preset comparison results |
| `docs/PARITY_REPORT.md` | The P8 reference parity report (generated) |
| `docs/P8_COMPLETION.md` | P8 requirement-to-evidence checklist |
| `docs/P9_COMPLETION.md` | P9 requirement-to-evidence checklist (native ARM64) |
| `docs/RESULTS.md` | **P10 final results**: every test with status and evidence, go/no-go table, open problems, independent-review checklist |
| `packaging/macos/README.txt` | README shipped inside the downloadable macOS renderer |
| `tests/fuzz/` | T-FUZZ targets, replay driver, seed generator, dictionary, corpus and crash reproducers |
| `docs/P5_COMPLETION.md` | P5 requirement-to-evidence checklist |
| `docs/FUZZ_PRESET_COMPLETION.md` | How to finish the outstanding P5 `fuzz_preset` 10M count |
| `docs/P6_COMPLETION.md` | P6 requirement-to-evidence checklist |
| `docs/P7_COMPLETION.md` | P7 requirement-to-evidence checklist |
| `tests/juce8/`, `cmake/Juce8.cmake` | The JUCE 8.0.6 coexistence test (T-JUCE8); JUCE itself is downloaded at build time, never stored here |
| `tests/juce_vectors/` | Results computed by real JUCE 6.0.5 and 8.0.6, used to check the JUCE stand-in |
| `tools/scripts/` | Scripts that fetch, patch and verify the upstream files and check the build |
| `tests/` | The tests (none of them are shipped) |
| `docs/` | Design notes, deviations from the plan, findings, raw logs |

## Licence

The project's own code is AGPL-3.0-only (`LICENSE`). The Vital files keep their
GPL-3.0-or-later licence and copyright notices. Bundled nlohmann/json is MIT and KISS FFT
is BSD-3-Clause. See `THIRD_PARTY_LICENSES.md` and `SOURCE_PROVENANCE.md`.

No factory or commercial presets, wavetables, samples, skins, fonts, artwork or branding are included,
and nothing here connects to the network.
