# dub-compat-poc

This project can read .vital preset files. It is not affiliated with or endorsed by the makers of Vital.

An isolated **proof of concept** for a *compatibility engine*: a copy of the open-source
Vital 1.0.6 synthesis engine, separated from JUCE, from Vital's user interface and from
everything that touches files, the network or accounts. The goal is that DUB MACHINE can
one day load an imported `.vital` preset and have it sound the way it does in Vital.

This repository is **not** DUB MACHINE and is **not** connected to it. Nothing here is
integrated into DUB MACHINE yet.

## Where it stands (2026-12-19)

| Milestone | What it means | Status |
|---|---|---|
| P0 | Repository, rules (`AGENTS.md`), licence, documentation, Linux CI | Done |
| P1 | Import exactly the needed Vital 1.0.6 files, prove they match upstream byte for byte, audit licences | Done |
| P2 | Compile that engine **without JUCE**, using a small private stand-in | Done: builds and links with GCC 13 and Clang 18 on Linux; 10/10 tests pass |
| P3 | Preset loading, validation, version upgrade | **Implemented; final CI verification in progress** (loader, CLI, 24 original fixtures, validation and finite renders; see `PROGRESS.md`) |
| P4 and later | Rendering audio, comparing it with Vital, macOS, DUB MACHINE | **Not started** (not approved) |

What P2 proves: the engine code compiles and links with no JUCE at all, no JUCE names
leak out of the library, and a sound engine can be created and run for one block.
P3 now loads generated presets, constructs engines and checks finite nonzero audio.
No audio has been compared against a reference synth, so sound reproduction is unverified. See `PROGRESS.md` for the full test output and the list of
what is still unverified.

## Build and test (Linux)

Requirements: CMake ≥ 3.22, Ninja, a C++17 compiler (GCC 13 or Clang 18 tested),
Python 3, GNU patch. `strace` is optional (one test is skipped without it).

```bash
tools/scripts/verify_upstream.sh
```

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build
```

```bash
ctest --test-dir build --output-on-failure
```

To use Clang instead, configure a separate build directory with
`CC=clang CXX=clang++ cmake -S . -B build-clang -G Ninja -DCMAKE_BUILD_TYPE=Release`.

Options: `-DVCOMPAT_FFT=auto|vdsp|kiss_fixed|kiss_upstream` (FFT back end; see
`docs/DESIGN.md`), `-DVCOMPAT_X86_AVX2=ON`, `-DVCOMPAT_BUILD_TESTS=OFF`.

## What is in here

| Path | Contents |
|---|---|
| `third_party/vital/pristine/` | The original Vital 1.0.6 files, unchanged (the reference copy) |
| `third_party/vital/patches/` | The 5 small changes made to them, each with its reason |
| `third_party/vital/src/` | Original + changes: what actually gets compiled |
| `compat/shim/` | A tiny JUCE-free replacement for the few JUCE pieces the engine uses (private to this build) |
| `tools/scripts/` | Scripts that fetch, patch and verify the upstream files and check the build |
| `tests/` | The tests (none of them are shipped) |
| `docs/` | Design notes, deviations from the plan, findings, raw logs |

## Licence

The project's own code is AGPL-3.0-only (`LICENSE`). The Vital files keep their
GPL-3.0-or-later licence and copyright notices. Bundled nlohmann/json is MIT and KISS FFT
is BSD-3-Clause. See `THIRD_PARTY_LICENSES.md` and `SOURCE_PROVENANCE.md`.

No Vital presets, wavetables, samples, skins, fonts, artwork or branding are included,
and nothing here connects to the network.
