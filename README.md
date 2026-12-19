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
| P3 | Preset loading, validation, version upgrade | **Done** (loader/CLI, 24 original valid + 82 malformed fixtures; clean local GCC/Clang 22/22, ASan/UBSan 8/8; see `PROGRESS.md` and PR checks) |
| P4 | Engine host, MIDI adapter, offline WAV renderer and required host-safety tests | **Approved; recovery audit in progress.** Full original specification not received; implementation awaits it. See `docs/P4_COMPLETION.md`. |
| P5 and later | Later safety audit, determinism, reference/platform work and eventual integration | **Not approved; not started** |

What P2 proves: the engine code compiles and links with no JUCE at all, no JUCE names
leak out of the library, and a sound engine can be created and run for one block.
P3 now loads generated presets, constructs engines and checks finite nonzero audio.
No audio has been compared against a reference synth, so sound reproduction is unverified. See `PROGRESS.md` for the full test output and the list of
what is still unverified.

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
the documented Linux toolchains. Both KISS implementations remain preserved and
regression-tested. Other platforms/FFT audio comparisons remain unverified.

The owner accepted P3 and authorized P4 only. The current P4 request includes
safe engine publication/retirement, allocation measurements, rapid-load stress
and a limited reference-comparison dependency investigation, in addition to the
host, MIDI adapter and offline renderer. The old shorthand placing all swap work
under P5 no longer describes the approved scope. P4 implementation is blocked on
receipt of the full original specification, particularly sections 4.9–4.11.
P5 and later remain unstarted. No reference sound parity is claimed.

## What is in here

| Path | Contents |
|---|---|
| `third_party/vital/pristine/` | The original Vital 1.0.6 files, unchanged (the reference copy) |
| `third_party/vital/patches/` | The 6 small changes made to them, each with its reason |
| `third_party/vital/src/` | Original + changes: what actually gets compiled |
| `compat/shim/` | A tiny JUCE-free replacement for the few JUCE pieces the engine uses (private to this build) |
| `tools/scripts/` | Scripts that fetch, patch and verify the upstream files and check the build |
| `tests/` | The tests (none of them are shipped) |
| `docs/` | Design notes, deviations from the plan, findings, raw logs |

## Licence

The project's own code is AGPL-3.0-only (`LICENSE`). The Vital files keep their
GPL-3.0-or-later licence and copyright notices. Bundled nlohmann/json is MIT and KISS FFT
is BSD-3-Clause. See `THIRD_PARTY_LICENSES.md` and `SOURCE_PROVENANCE.md`.

No factory or commercial presets, wavetables, samples, skins, fonts, artwork or branding are included,
and nothing here connects to the network.
