# REF-A: test-only reference renderer

**Test-only. Never shipped, never installed, never linked into any compatibility-engine
target.** It exists so the compatibility engine's output can be null-tested against
upstream Vital 1.0.6's own code path (specification section 4.13, REF-A). P4 used it for
the minimum T-MIDI subset (`tests/reference/refa_null.py`); P8 uses it for the full parity
programme (`tools/parity/run_parity.py`, `.github/workflows/parity.yml`,
`docs/PARITY_REPORT.md`). This directory also holds the preparation script of the second
test-only reference, REF-B (see "REF-B" below).

## What it is

`ref-render` renders a `.vital` preset through upstream code only:

- `HeadlessSynth` / `SynthBase::loadFromFile` (upstream `LoadSave`) loads the preset;
- MIDI goes through `SynthBase::processMidi` → upstream `MidiManager`;
- the block loop is upstream `SynthPlugin::processBlock` (per block:
  `processModulationChanges`, `processKeyboardEvents`; per chunk of at most
  `kMaxBufferSize` samples: `correctToTime`, `processMidi`, `processAudio`), and preparation
  is `SynthPlugin::prepareToPlay`; denormals are off during processing, as JUCE plug-in
  wrappers do;
- JUCE is the JUCE 6.0.5 bundled with upstream Vital, **without `juce_dsp`**, so
  `fourier_transform.h` selects the KISS branch exactly as the compatibility engine does
  when built with `-DVCOMPAT_FFT=kiss_upstream`;
- `ProjectInfo::versionString` is `1.0.6` (as upstream's plug-in), so `LoadSave`'s version
  checks behave as in Vital 1.0.6.

Options and timing match `compat-render` (`--notes/--length/--tail/--velocity/
--release-velocity/--channel` or `--midi`, `--rate`, `--block`, `--bpm`), and it writes an
unaltered 32-bit float WAV. P8 added:

- `--deterministic [--seed-base N]`: creates upstream's `RandomValues` table, then sets the
  process-wide seed counter `vital::utils::RandomGenerator::next_seed_` to N (default 0)
  immediately before the synth (and so the sound engine) is constructed, exactly as
  `compat-render --deterministic` does, so presets with random elements are comparable;
- `--dump FILE`: after loading, writes the engine state in the layout of
  `vcompat-preset dump` (controls, modulations, LFO shapes, wavetable frame SHA-256,
  sample SHA-256, sample rate, oversampling) for T-LOAD's comparison with REF-A; with no
  `--out` it exits after the dump;
- `--frames N`: overrides the total frame count.

## Source and provenance

| Item | Value |
|---|---|
| Upstream source | <https://github.com/mtytel/vital> at `636ca0ef517a4db087a6a08a6a8a5e704e21f836`, paths `src`, `third_party/JUCE`, `third_party/json`, `third_party/kissfft`, `third_party/concurrentqueue` (fetched by `prepare_refa.sh` into a directory **outside** this repository; never committed) |
| Verified tree hashes | `src` `ba1c9c50…`, `third_party/JUCE` `e69f3474…`, `third_party/json` `509af928…`, `third_party/kissfft` `1baad330…`, `third_party/concurrentqueue` `adb75a0e…` (full values in `prepare_refa.sh`) |
| Specification's named harness | sloppy-synth `4ad82b29c81fb857e73f4e071d40cea7dcea0ae2`. Its `vital/` tree at its upstream-import commit `32d5063` has the same five tree hashes, so the code is identical. sloppy-synth's own engine wrapper is **not** used: at `4ad82b2` it raises `kNumMacros` from 4 to 8 (changing the engine's controls and modulation sources), maps MIDI CCs to macros, renumbers 1.5-era stack styles and reports version 1.5.5, so it is not Vital 1.0.6's path. Only its headless JUCE configuration was adapted (`juce_config/`). |
| Licences | `ref-render.cpp` and `juce_config/*`: GPL-3.0-or-later (they compile with upstream Vital and JUCE 6.0.5 under the GPL). `prepare_refa.sh`: AGPL-3.0-only (project script). |
| Networking | JUCE's `juce_core` contains networking classes; `ref-render` never uses them, curl is disabled, and it is not a shipped target (`scan_symbols.sh` covers shipped targets only). |

One local configuration detail: upstream `fourier_transform.h` includes `kissfft/kissfft.h`
inside `namespace vital` on the non-vDSP, non-`juce_dsp` branch, which compiles only if
kissfft's standard headers were already included. Upstream Linux builds always used
`juce_dsp`, so that branch was never built there. `juce_config/JuceHeader.h` includes
`<complex>`, `<utility>` and `<vector>` first. No upstream file is modified.

## Build and run

```bash
reference/prepare_refa.sh /path/outside/repo/refa-src
cmake -S reference -B /path/outside/repo/build-refa -G Ninja -DREFA_SOURCE_DIR=/path/outside/repo/refa-src
cmake --build /path/outside/repo/build-refa
cmake -S . -B build-kissup -G Ninja -DCMAKE_BUILD_TYPE=Release -DVCOMPAT_FFT=kiss_upstream \
  -DVCOMPAT_REFA_RENDER=/path/outside/repo/build-refa/ref-render
cmake --build build-kissup
ctest --test-dir build-kissup -R refa_null --output-on-failure
```

or directly: `python3 -I tests/reference/refa_null.py build-kissup/compat-render
/path/to/ref-render tests/fixtures /tmp/refa-null`.

## Scope limits

- REF-A is the **public** Vital 1.0.6 source built here, not the retail Vital binary.
  Matching it shows the compatibility engine reproduces that code path, not identity with
  retail Vital (whose closed parts may differ; F36).
- Presets with random elements depend on the process-wide seed counter, whose history
  differs between programs (F34: a fresh `compat-render` builds its playing engine at seed
  11 because the control catalog builds one engine first; a fresh `ref-render` creates
  `RandomValues` lazily inside its engine construction). The P4 `refa_null` test uses the
  random-free fixtures `osc_basic` and `osc_three_unison`; P8 compares every fixture with
  `--deterministic` in both programs, and records the fresh-process rows too.

## REF-B (P8, test-only)

`prepare_refb.sh DEST` clones sloppy-synth <https://github.com/nfsp-ta/sloppy-synth> at
`4ad82b29c81fb857e73f4e071d40cea7dcea0ae2` into `DEST/src` (outside this repository),
verifies the root tree `097d0c1e…` and the trees of `vital/src`, `vital/third_party/JUCE`,
`apps/sloppy-render` and `engine`, checks the checkout is clean, and builds
`DEST/build/sloppy-render` exactly as published (`-DCMAKE_BUILD_TYPE=Release
-DSLOPPY_WITH_AUDIO_DEVICES=OFF`; its JUCE 6.0.5 with `juce_dsp`, so its FFT is
`juce_dsp`'s). Nothing is modified, copied into this repository, linked into an engine
target, installed or shipped. Licence: GPL-3.0 (sloppy-synth's `LICENSE`); used test-only.

REF-B differs from upstream Vital 1.0.6 by design: 8 macros instead of 4, MIDI CCs mapped to
macros, renumbered 1.5-era stack styles, version 1.5.5 reported, newer 1.x presets loaded
with warnings, the stubbed vocal-tract formant style replaced by AOIE, and a 24-bit PCM
writer that clips at full scale. Its options: preset, `-n` notes, `-l` length, `-t` tail,
`-r` rate, `-b` block, `--bpm`, `--library DIR` (where it may write; the harness gives it a
scratch directory). Note-ons on channel 1 at sample 0 with velocity 0.8, note-offs at
`length × rate` with velocity 0.5, as `compat-render`'s defaults. No MIDI-file option and
no seed control: a fresh `sloppy-render` builds its engine at seed 2 (F34), so the harness
renders the compatibility engine with `--deterministic --seed-base 2` for REF-B. REF-B is
compared with spectral metrics only (specification 4.13).

## JUCE 6.0.5 reference vectors (P7)

The same external tree also builds `juce605-vectors` (`reference/juce605-vectors.cpp` plus
`tests/juce8/shim_vectors.cpp`, JUCE 6.0.5 `juce_core` only). It writes the T-SHIM
reference vectors computed by the JUCE version bundled with upstream Vital 1.0.6, the version
the JUCE stand-in (`compat/shim`) imitates. The committed result is
`tests/juce_vectors/juce605_shim_vectors.tsv`; `test_shim` compares the stand-in with it and
with the JUCE 8.0.6 vectors made by the T-JUCE8 executable. Test-only, like `ref-render`.

```bash
cmake --build /path/outside/repo/build-refa --target juce605-vectors
/path/outside/repo/build-refa/juce605-vectors tests/juce_vectors/juce605_shim_vectors.tsv
```
