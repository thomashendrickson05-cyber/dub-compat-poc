# Source provenance

Where every piece of this repository came from. Hashes are git blob SHA-1s
(`git hash-object`) unless marked sha256. Remote refs were checked with `git ls-remote` on
2026-12-19 at about 16:42 UTC.

## 1. Vendored code (copied into this repository)

### Vital 1.0.6 engine subset — `third_party/vital/`

| Item | Value |
|---|---|
| Upstream | <https://github.com/mtytel/vital> |
| Commit | `636ca0ef517a4db087a6a08a6a8a5e704e21f836` (HEAD of `main`, unchanged on 2026-12-19) |
| Author / copyright | Matt Tytel; each file's header is preserved unchanged |
| Licence | GPL-3.0-or-later (`third_party/vital/LICENSE`, blob `f288702d2fa16d3cdf0035b15a9fcbc552cd88e7`, sha256 `3972dc97…f9b23dde66d6af86c9dfb36986`, identical to Debian's `/usr/share/common-licenses/GPL-3`) |
| History check | 17 commits; all engine code arrived in `047d5111ff628842b7c8a4fe3d993c9cace5afe5`; `git diff --name-only 047d511 636ca0e` lists only `README.md` |
| Files | 199, listed with hash and line count in `third_party/vital/MANIFEST.tsv`: 188 engine-closure files (32,526 lines; = handoff Appendix A, 0 mismatches), 2 unity-build files, 7 bundled third-party files, upstream `LICENSE` and `README.md` |
| Retrieval | `tools/scripts/fetch_upstream.sh` (blobless clone, checkout of the needed paths, copy of manifest files only, blob-hash verification) |
| Unmodified reference | `third_party/vital/pristine/` (exact bytes; verified by `verify_upstream.sh`) |
| Local modifications | 10 patches (6 of them until P3; 0008, 0009 and 0010 are candidates) in `third_party/vital/patches/` touching 19 files; see `docs/DESIGN.md` section 5 |
| Not vendored | GUI, MIDI application code, `synth_base`, `startup`, authentication, networking (Firebase), plug-in wrappers, presets, wavetables, skins, fonts, icons, upstream's bundled JUCE |

Unity-build files (manifest kind `unity`):

| Path | Blob | Lines |
|---|---|---|
| `src/unity_build/common.cpp` | `fd8e0dbaa45582d521cce4e277c8ddb74b40cdd0` | 45 |
| `src/unity_build/synthesis.cpp` | `5af4f8fc29478e35748b0705f27ba9e56e169263` | 82 |

### Libraries bundled inside upstream Vital (copied with it, unchanged)

| Path | What | Version | Licence | Blob |
|---|---|---|---|---|
| `third_party/json/json.h` | nlohmann/json (<https://github.com/nlohmann/json>) | 3.1.2 | MIT (notice in the file header) | `6b6655af8a76bbadecbe9d85b7508ed75c75924d` |
| `third_party/kissfft/kissfft.h` | KISS FFT C++ header (<https://github.com/mborgerding/kissfft>), Mark Borgerding | CHANGELOG top entry 1.3.0 (2012-07-18); file uses SPDX headers, so it is a later snapshot | BSD-3-Clause (`COPYING`, `LICENSES/BSD-3-Clause`) | `4cc922bcfd32d5b49f33ea6c0d4fa06383db4ba8` |
| `third_party/kissfft/{COPYING,CHANGELOG,README,LICENSES/*}` | KISS FFT licence and documentation files | — | — | see `MANIFEST.tsv` |

The exact upstream KISS FFT commit that Vital copied is not recorded by Vital and was
not determined.

## 2. Code written for this project

Except the adapted files explicitly listed below, code outside `third_party/` was written for this repository and is licensed
AGPL-3.0-only (`LICENSE`). This includes `compat/shim/`, `tools/`, `cmake/`, `tests/`,
`CMakeLists.txt`, and the patch files' content (the patches modify GPL-3.0-or-later files,
which stay GPL-3.0-or-later; the combined work is distributed under AGPL-3.0, as GPLv3
section 13 permits).

`LICENSE` (AGPL-3.0 text, 661 lines, sha256
`8486a10c4393cee1c25392769ddd3b2d6c242d6ec7928e1414efff7dfb2f07ef`) came from
<https://raw.githubusercontent.com/github/choosealicense.com/gh-pages/_licenses/agpl-3.0.txt>
with the YAML front matter removed. It was compared word for word with SPDX's
`AGPL-3.0-only.txt` and differs only in `http`/`https` in URLs.

## 3. Adapted (with notice) or consulted

### 3a. Adapted: JUCE 6.0.5 (ISC)

Corrected on 2026-12-19 after the independent audit of PR #1: P0-P2 documents said the
shim was "written independently". That understated it. The shim's Base64 encoder and
decoder follow JUCE 6.0.5's `juce_Base64.cpp` closely (same structure, branch order and
identifiers), and several other members follow JUCE's logic. They are therefore treated
conservatively as **code adapted from JUCE**. JUCE's ISC copyright and permission notice is
reproduced verbatim in `compat/shim/vcompat_shim.cpp` and `compat/shim/NOTICE-JUCE-ISC.txt`.
Both shim files are marked `SPDX-License-Identifier: AGPL-3.0-only AND ISC`.

| Source | Ref | Licence | Adapted into |
|---|---|---|---|
| `third_party/JUCE/modules/juce_core/text/juce_Base64.cpp` | mtytel/vital `636ca0e` (JUCE 6.0.5) | ISC | `Base64::convertFromBase64`, `Base64::toBase64` (closely adapted) |
| `juce_core/text/juce_CharacterFunctions.h/.cpp` | same | ISC | `isWhitespace`, `String::getDoubleValue` (P7: now a close port of the non-MinGW `readDoubleValue`: 18-digit buffer, exponent writer, `strtod_l` in the C locale), token splitting |
| `juce_core/text/juce_CharPointer_UTF8.h` | same | ISC | `String::getIntValue` (P7: JUCE's `getIntValue32` is `atoi`; the shim uses `(int) strtol`, which is how glibc and Apple's libc define `atoi`) |
| `juce_core/text/juce_StringArray.cpp` | same | ISC | `StringArray::addTokens` |
| `juce_core/text/juce_String.cpp` | same | ISC | semantics of the `String` members listed in `docs/DESIGN.md` section 4 |
| `juce_core/streams/juce_MemoryOutputStream.cpp` | same | ISC | `MemoryOutputStream` semantics (preallocation, growth) |
| `juce_audio_basics/buffers/juce_FloatVectorOperations.cpp` | same | ISC | FP status register bits and read-modify-write |

All six files carry the identical notice "Copyright (c) 2020 - Raw Material Software
Limited ... ISC license" (first 21 lines byte-identical, checked).

### 3b. Consulted, not copied

These were read to check behaviour or to compare approaches. No code was copied from them
into this repository.

| Source | Ref | Licence | Used for |
|---|---|---|---|
| SUBstation, <https://github.com/OpenMusicStuff/SUBstation> | `master` = `5ac3a0d` | MIT | Compared its JUCE stand-in and patches with ours. Its file-reading stand-in and lenient Base64 decoder were **not** adopted; its "unity common.cpp without application code" idea matches our patch 0005 (written independently). |
| sloppy-synth, <https://github.com/nfsp-ta/sloppy-synth> | `claude/vital-engine-arm-2f4ebh` = `21a8746`, `main` = `4ad82b2` | GPL-3.0 | Pin check in P2; headless JUCE configuration adapted for REF-A in P4; built unmodified as REF-B in P8 (section 11). |
| JUCE 8.0.6, <https://github.com/juce-framework/JUCE> | tag `8.0.6` = `51a8a6d7aeae7326956d747737ccf1575e61e209` | dual (AGPLv3 / commercial) | P2: pin check. P7: fetched at build time for the test-only `juce8_coexistence` (section 10), and `CharacterFunctions::readDoubleValue` read to explain the JUCE 6.0.5 versus 8.0.6 differences. No code copied. |
| DUB MACHINE repository | pin `1670f0a` (from the handoff) | — | **Not checked**: the repository was not accessible from the session that did this work. Not modified. |

## 4. Tools used to produce and check the build (not distributed)

Ubuntu 24.04 container: GCC 13.3.0, Clang 18.1.3, CMake 3.28.3, Ninja 1.11.1, Python 3,
GNU patch, binutils `nm`, strace. P7 also: GNU ld 2.42, binutils `readelf` and `c++filt`,
`ldd`, util-linux `unshare`, and the Ubuntu development packages JUCE 8 needs on Linux
(X11, Xrandr, Xinerama, Xcursor, Xext, Xcomposite, freetype, fontconfig, ALSA).

## 5. P3 loader and generated fixtures (2026-12-19)

- Safe DOM/parser, codec, validator, classifier, normalizer, reader, catalog, bridge,
  dumps, render check, CLI and tests: project code, AGPL-3.0-only. SHA-256 implements
  FIPS 180-4 for fingerprints; tests use published NIST functional vectors.
- `src/core/engine/builder.cpp`: conservatively treated as adapted from Matt Tytel’s
  `SynthBase` constructor and modulation functions and `LoadSave::load*`,
  GPL-3.0-or-later. `default_document.cpp` mirrors `LoadSave::stateToJson`, same
  licence. Upstream pin `636ca0ef517a4db087a6a08a6a8a5e704e21f836`; original copyright
  and licence attribution retained. SynthBase was consulted from the pinned raw
  source in workspace scratch; it is not vendored or shipped. No application, UI,
  networking, authentication or startup code was copied.
- Original unfinished classifier’s retail 1.5/1.6 assumptions were derived from
  SLOPPY `2ab38d4` (GPL-3.0-or-later), consulted by the prior author. They have not
  been independently verified against retail software. Import reports explicitly
  mark those conversion rules provisional. No SLOPPY source copied in P3.
- Every preset in `tests/fixtures/` is generated by this project’s Python tool
  from the engine’s default document and original mathematical/integer sequences.
  No factory presets, commercial assets or third-party audio included.
- P3 local tools: Debian 13 x86-64, GCC 14.2 / Clang 19.1.7, CMake 4.5.1, Ninja
  1.13.2, Python 3.12.14, Git 2.56.1, GNU patch 2.8, strace 6.13.

Patch 0006 was written in P3 after an actual UBSan null-pointer arithmetic report.
It changes only optional modulation-buffer address formation in the two upstream
oscillator paths; GPL-3.0-or-later headers remain unchanged.

P3 completion review: the mono-sample truncation warning mirrors the hard cap
observed in pinned upstream `Sample::loadSample` (`sample_source.cpp`); no upstream
code was changed. Its regression input is original generated silence.

## 6. P4 recovery audit (2026-12-19)

The owner accepted P3 and authorized P4 only. This checkpoint adds project-written
status/audit/checklist documentation and fresh P3 regression logs. It changes no
engine/loader code or generated assets and adds no dependency. Existing pinned
upstream source was inspected for processing, ownership, controller APIs and
allocation hazards; no additional upstream code was copied. The full private
research specification has not been received or committed. See
`docs/P4_AUDIT.md` for the currently incomplete reference-support investigation.

## 7. P4 engine host, MIDI adapter, renderer, reference and demos (2026-12-20)

| File(s) | Origin | Licence |
|---|---|---|
| `include/vcompat/engine_host.h`, `src/core/engine/engine_host.cpp`, `src/core/spsc_queue.h`, `src/core/chunk_scheduler.h`, `src/core/host_checks.*`, `src/core/wav_writer.*`, `src/core/render_analysis.*`, `tools/common/counting_allocator.h` | written for this project; the host's block/chunk loop reproduces upstream `SynthPlugin::processBlock` behaviour (consulted) | AGPL-3.0-only |
| `src/core/midi_adapter.h` | adapted from upstream `MidiManager` (Vital 636ca0e, `src/common/midi_manager.cpp`), Copyright 2013-2019 Matt Tytel | GPL-3.0-or-later |
| `src/core/midi_file.*` | written for this project; ordering and running-status behaviour follow JUCE 6.0.5 `MidiFile` (treated as adapted, ISC notice in the file) | AGPL-3.0-only AND ISC |
| `tools/compat-render/main.cpp` | written for this project; `parseNote` adapted from upstream `Tuning::noteToMidiKey` (GPL-3.0-or-later, Matt Tytel), `velocityByte` from JUCE 6.0.5 `MidiMessage::floatValueToMidiByte` (ISC notice in the file); defaults and timing follow sloppy-render (consulted) | AGPL-3.0-only AND GPL-3.0-or-later AND ISC |
| `third_party/vital/patches/0007-prepare-decimator-stages.patch` | project patch to upstream `decimator.*` and `sound_engine.*` | GPL-3.0-or-later (upstream files) |
| `reference/ref-render.cpp`, `reference/juce_config/*`, `reference/CMakeLists.txt` | test-only REF-A driver; adapted from upstream `SynthPlugin::processBlock`/`prepareToPlay` and sloppy-synth `4ad82b29c81fb857e73f4e071d40cea7dcea0ae2` (headless JUCE configuration, sloppy-render front end), GPL-3.0-or-later | GPL-3.0-or-later |
| `reference/prepare_refa.sh`, `tests/reference/refa_null.py` | written for this project | AGPL-3.0-only |
| External REF-A sources (not in this repository) | upstream Vital `636ca0ef517a4db087a6a08a6a8a5e704e21f836`: `src`, `third_party/JUCE` (JUCE 6.0.5), `json`, `kissfft`, `concurrentqueue`; tree hashes verified by `prepare_refa.sh`; identical to sloppy-synth's upstream-import commit `32d5063cd27ba5a24d9e259aae6b966fecfca02a` | GPL-3.0-or-later / JUCE ISC and GPL modules / MIT / BSD / Simplified BSD (as upstream) |
| `tests/host/*`, `tests/render/*` | written for this project | AGPL-3.0-only |
| `tools/demos/make_demos.py` | written for this project; generates original presets (edits of the engine's default document), original single-cycle waveforms and original MIDI files; reads no third-party assets | AGPL-3.0-only |
| Demo WAVs | rendered by `compat-render`; distributed only as a ZIP outside the repository | — |

No factory or third-party presets, wavetables, samples or recordings were used. The full
private specification was used for requirements only and is not committed.

## 8. P5 sanitizer and fuzz files (2026-12-21; recorded in P6, missing before)

| File(s) | Origin | Licence |
|---|---|---|
| `tests/fuzz/fuzz_preset.cpp`, `tests/fuzz/fuzz_preset_read.cpp`, `tests/fuzz/fuzz_base64_lfo.cpp`, `tests/fuzz/replay_main.cpp`, `tests/fuzz/make_seeds.py`, `tests/fuzz/preset.dict` | written for this project; `fuzz_base64_lfo` compares the project's strict decoder with the JUCE-derived decoder already recorded in §3a | AGPL-3.0-only |
| `tests/fuzz/corpus/*` | generated by `make_seeds.py` and libFuzzer from the project's own fixtures only | AGPL-3.0-only (project data) |

## 9. P6 seed control and round-trip export (2026-12-21)

| File(s) | Origin | Licence |
|---|---|---|
| `src/core/engine/preset_writer.cpp` | adapted from upstream `LoadSave::stateToJson` (Vital `636ca0ef517a4db087a6a08a6a8a5e704e21f836`, `src/common/load_save.cpp` lines 94–151), Copyright 2013-2019 Matt Tytel; calls upstream `stateToJson` of `Sample`, `WavetableCreator`, `LineGenerator` and `ModulationConnection` data; deviations in `docs/DESIGN.md` §14 | GPL-3.0-or-later |
| `src/core/export_merge.h`, `src/core/export_merge.cpp` | written for this project (merge into the source document; exact inverse of upstream's `pcmToFloatData`, consulted) | AGPL-3.0-only |
| seed control in `src/core/engine/builder.cpp` (`resetSeedCounterForTesting`, `resetSeedCounterLocked`) | written for this project; sets upstream's `RandomGenerator::next_seed_` as the handoff's R8 specifies; the file stays conservatively treated as adapted (§5) | GPL-3.0-or-later (file) |
| `tests/unit/test_roundtrip.cpp`, `tests/render/render_tests.py` (`det` mode), `tests/host/test_engine_host.cpp` (`multidet`, `denorm`) | written for this project | AGPL-3.0-only |
| `tests/fixtures/roundtrip/unknown_keys.vital` | generated by `tools/fixtures/make_fixtures.py` from the project's own `wavetable_custom` document, with invented `x_test_*` keys | AGPL-3.0-only (project data) |

## 10. P7 JUCE 8.0.6 coexistence (2026-12-21)

| File(s) | Origin | Licence |
|---|---|---|
| `cmake/Juce8.cmake`, `tests/juce8/CMakeLists.txt` | written for this project; FetchContent of JUCE 8.0.6 at `51a8a6d7aeae7326956d747737ccf1575e61e209` with `GIT_SUBMODULES ""`, the pin and options DUB MACHINE's `cmake/Juce.cmake` uses according to the handoff (DUB MACHINE itself was not read or modified) | AGPL-3.0-only |
| `tests/juce8/coexistence.cpp`, `tests/juce8/coexistence_names.cpp`, `tests/juce8/shim_vectors.cpp`, `tests/juce8/juce8_tests.py` | written for this project; use JUCE 8.0.6's public API (test-only, AGPLv3 option) | AGPL-3.0-only |
| `reference/juce605-vectors.cpp` | written for this project; compiled only in the external REF-A tree against JUCE 6.0.5 `juce_core` | AGPL-3.0-only |
| `tests/juce_vectors/juce605_shim_vectors.tsv`, `tests/juce_vectors/juce806_shim_vectors.tsv` | generated by `juce605-vectors` (JUCE 6.0.5 bundled with Vital `636ca0e`) and `juce8_coexistence vectors` (JUCE 8.0.6) from inputs chosen in `tests/juce8/shim_vectors.cpp` (fixed lists and a fixed LCG); never edited by hand; regeneration commands in their headers | AGPL-3.0-only (project data; outputs of JUCE functions) |
| `tools/scripts/audit_juce8.py`, `tests/build/check_no_network.sh` | written for this project | AGPL-3.0-only |
| `compat/shim/vcompat_shim.cpp` `String::getIntValue`, `String::getDoubleValue` | changed in P7 to match JUCE 6.0.5 exactly (section 3a) | AGPL-3.0-only AND ISC (file) |

## 11. P8 reference parity (2026-12-22)

| File(s) | Origin | Licence |
|---|---|---|
| `reference/ref-render.cpp` (P8 additions: `--deterministic`, `--seed-base`, `--frames`, `--dump`, `sha256Hex`, `RefSynth::dumpState`) | written for this project inside the existing GPL REF-A driver; the dump mirrors `vcompat::dumpEngineState` (`src/core/engine/dump.cpp`) through upstream accessors; `sha256Hex` is an own implementation of FIPS 180-4 | GPL-3.0-or-later (file) |
| `reference/prepare_refb.sh` | written for this project | AGPL-3.0-only |
| External REF-B sources (not in this repository) | sloppy-synth `4ad82b29c81fb857e73f4e071d40cea7dcea0ae2`, root tree `097d0c1ed09496be14675f7ce9dbdccaa0efd887`; `vital/src` `c2cc78d6…`, `vital/third_party/JUCE` `878f28e9…`, `apps/sloppy-render` `e042a898…`, `engine` `940b81c4…` (full values in `prepare_refb.sh`); built unmodified | GPL-3.0 / JUCE 6.0.5 as bundled |
| `tools/parity/compare.py` | written for this project; the K-weighting function follows libebur128's sample-rate-independent form (Copyright (c) 2011 Jan Kokemüller, MIT; treated as adapted, notice in the file); constants checked against the ITU-R BS.1770-4 coefficient table; `refb_writer` reproduces JUCE 6.0.5's `AudioFormatWriter::convertFloatsToInts`, `roundToInt` and `AudioData::Int24::setAsInt32LE` behaviour (consulted, no code copied) | AGPL-3.0-only AND MIT |
| `tools/parity/run_parity.py`, `tools/parity/make_report.py`, `tools/parity/explained.json`, `tools/parity/report_header.md`, `tools/parity/requirements.txt` | written for this project | AGPL-3.0-only |
| `.github/workflows/parity.yml` | written for this project (manual dispatch only) | AGPL-3.0-only |
| `tests/fixtures/parity/*.vital` | generated by `tools/fixtures/make_fixtures.py` from the engine's own default document (with the project's generated noise sample), with original control values, generated single-cycle and audio-file wavetables and a generated 44.1 kHz tone sample; no third-party assets | AGPL-3.0-only (project data) |
| `tests/data/parity/*.json`, `docs/PARITY_REPORT.md` | generated by the parity harness from renders of the project's own fixtures | AGPL-3.0-only (project data) |

No factory, commercial, third-party or private presets, wavetables, samples or recordings
were used. The full private specification was used for requirements only and is not
committed.


## 12. P9 native ARM64 (2026-12-22)

| File(s) | Origin | Licence |
|---|---|---|
| `src/core/decimal_number.{h,cpp}` | written for this project (portable decimal conversion; `std::from_chars` or `strtod_l` in the "C" locale) | AGPL-3.0-only |
| `tests/unit/test_decimal_number.cpp` | written for this project; its edge-case table was computed with Python's correctly rounded `float()` (rechecked by `tools/scripts/check_decimal_table.py`) | AGPL-3.0-only |
| `tools/scripts/check_decimal_table.py` | written for this project: recomputes the edge-case table's expected bits and statuses with Python's `float()` | AGPL-3.0-only |
| `tests/fp_register.h` | written for this project from the register definitions in the Intel 64 and IA-32 manual (MXCSR) and the Arm Architecture Reference Manual (FPCR); no code copied | AGPL-3.0-only |
| `tests/unit/test_arch_conversions.cpp` | written for this project; copies the conversion of project patch 0003 (applied to upstream `synth_oscillator.cpp`) to compare it with the unpatched expression | AGPL-3.0-only AND GPL-3.0-or-later |
| `tests/bench/bench_engine.cpp`, `tools/arch/arch_renders.py`, `tools/arch/arch_compare.py` | written for this project (`arch_compare.py` reuses `tools/parity/compare.py`) | AGPL-3.0-only |
| `cmake/toolchains/aarch64-linux-gnu.cmake`, `cmake/toolchains/aarch64-linux-gnu-clang.cmake` | written for this project | AGPL-3.0-only |
| `.github/workflows/macos-arm64.yml` | written for this project (manual dispatch only; its jobs follow the private specification's section 4.14). Also on `main` as commit `99056af`, the owner's one-off approval, so GitHub can dispatch it | AGPL-3.0-only |
| `packaging/macos/README.txt` | written for this project; shipped in the downloadable macOS package with `LICENSE`, `THIRD_PARTY_LICENSES.md`, this file and the complete corresponding source (`git archive` of the same commit) | AGPL-3.0-only |
| Portability edits: `tools/scripts/scan_symbols.sh`, `tools/scripts/audit_juce8.py`, `tools/scripts/apply_patches.sh`, `tests/build/check_no_network.sh`, `tests/build/verifier_negative_test.sh`, `tools/common/counting_allocator.h`, `tests/juce8/*`, `tests/host/test_engine_host.cpp`, `tests/unit/test_preset_api.cpp`, `tests/unit/test_fft_patch.cpp`, CMake files, `linux.yml` | project files edited for macOS and AArch64 | unchanged (AGPL-3.0-only; `tests/juce8/` as recorded in section 10) |

P9 vendors nothing new and changes no upstream file or patch. Tools used only to check
the ARM64 build and never distributed: Ubuntu's `gcc-aarch64-linux-gnu` and
`g++-aarch64-linux-gnu` 13.3, Clang 18 with the GNU cross sysroot, `qemu-user` 8.2
(`qemu-aarch64`, `qemu-x86_64`), Clang 19 and LLVM libc++ 18/19 (the libc++ portability
build), valgrind massif (the memory breakdown).

## 13. Candidate after P10 (2026-12-25)

| File(s) | Origin | Licence |
|---|---|---|
| `third_party/vital/patches/0008-copy-unchanged-waves.patch` | project patch to upstream `synth_oscillator.*` and `wavetable.*` | GPL-3.0-or-later (upstream files) |
| `third_party/vital/patches/0009-prepare-voice-routers.patch` | project patch to upstream `processor_router.*` and `voice_handler.*` | GPL-3.0-or-later (upstream files) |
| `tests/unit/test_wave_reuse.cpp`, mode `cycles` of `tests/host/test_engine_host.cpp`, `tests/bench/bench_situations.cpp`, `tools/identity/*` | written for this project | AGPL-3.0-only |

No third-party code, preset or sample was added.

## 14. Compact delay memory (Codex, 2026-12-25)

Prepared as patch 0008 on `candidate/g9-compact-rings`, renumbered 0010 here. Based on engine 772999756b674457d71c97e22f2e286ca4fb35e5. The source closure,
upstream revision and pristine hashes are unchanged.

| File | Origin | License |
|---|---|---|
| `third_party/vital/patches/0010-compact-rings.patch` and regenerated `src/synthesis/lookups/memory.h` under that vendor root | Local storage change to Matt Tytel's Vital 1.0.6 at 636ca0ef517a4db087a6a08a6a8a5e704e21f836 | GPL-3.0-or-later |
| `tests/unit/test_ring_storage.cpp` and registration in `tests/CMakeLists.txt` | Project test with independent full-length mirror and real upstream interpolation | AGPL-3.0-only |

The local G9 measurement probes and scripts under `docs/evidence/g9/` were
written for this project (AGPL-3.0-only). They reuse the project's benchmark
via include and consume only project fixtures and generated data. Logs and
measurement tables were generated locally. No new engine source was imported.

The scripts in docs/evidence/g9-followup are local project diagnostics
(AGPL-3.0-only). All inputs derive from the project's own fixtures. Debian
Clang 19.1.7-3+b1 and the earlier Clang 18.1.8 environment were used for
comparison only. No compiler or additional upstream source was vendored.

## 15. Change of preset, one engine after the other (2026-12-26)

Changes to this project's own files `include/vcompat/engine_host.h`, `src/core/engine/engine_host.cpp`, `src/core/midi_adapter.h` and `src/core/chunk_scheduler.h`,
the tests `tests/host/test_midi_adapter.cpp` and `tests/host/test_engine_host.cpp`, and `tools/identity/after_change.py` and `play_changes.cpp`. All written for this project (AGPL-3.0-only). No vendored file was changed for it, and no third-party
code, preset or sample was added.
