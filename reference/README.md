# REF-A: test-only reference renderer

**Test-only. Never shipped, never installed, never linked into any compatibility-engine
target.** It exists so the compatibility engine's output can be null-tested against
upstream Vital 1.0.6's own code path (specification section 4.13, REF-A). P4 uses it for
the minimum required subset only (the T-MIDI real-engine row); the full parity programme
(every fixture, REF-B, `parity.yml`, `docs/PARITY_REPORT.md`) is milestone P8 and has not
started.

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
unaltered 32-bit float WAV.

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

## Scope limit

Presets with random elements (random oscillator phase, random LFOs) depend on the
process-wide random seed counter, which differs between the two programs (the
compatibility engine builds more engines in one process). Seed control is milestone P6
(deterministic rendering). The P4 null test therefore uses the random-free fixtures
`osc_basic` and `osc_three_unison`; see `tests/reference/refa_null.py`.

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
