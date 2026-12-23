# Third-party licences

| Component | Where | Licence | Licence text | Status |
|---|---|---|---|---|
| This project's own code | outside `third_party/`, except adapted files below | AGPL-3.0-only | `LICENSE` | — |
| Vital 1.0.6 engine subset (Matt Tytel) | `third_party/vital/src/`, `third_party/vital/pristine/src/` | GPL-3.0-or-later | `third_party/vital/LICENSE`; grant in every file header | Vendored, 6 local patches |
| nlohmann/json 3.1.2 (Niels Lohmann) | `third_party/vital/third_party/json/json.h` | MIT | header of `json.h` | Vendored with Vital, unchanged |
| KISS FFT (Mark Borgerding) | `third_party/vital/third_party/kissfft/` | BSD-3-Clause | `kissfft/COPYING`, `kissfft/LICENSES/BSD-3-Clause` | Vendored with Vital, unchanged |
| JUCE 6.0.5 `juce_core`, `juce_audio_basics` (Raw Material Software Limited) | adapted parts in `compat/shim/vcompat_shim.cpp` and `JuceHeader.h` | ISC (for these modules) | verbatim in `compat/shim/vcompat_shim.cpp` and `compat/shim/NOTICE-JUCE-ISC.txt` | **Adapted** (Base64 closely; other members' logic); notice preserved. Corrected after the PR #1 audit: earlier text said "no code copied". |
| JUCE 6.0.5 behaviour adapted in P4 | `src/core/midi_file.cpp` (MidiFile ordering/running status), `tools/compat-render/main.cpp` (`floatValueToMidiByte`) | ISC | notice reproduced verbatim in both files | Adapted, attributed |
| REF-A test-only reference (P4) | `reference/` (driver and JUCE configuration only); compiles upstream Vital and its bundled JUCE 6.0.5 from an **external** checkout | GPL-3.0-or-later (driver); upstream licences for the external sources | `reference/README.md` | Test-only; never shipped, never linked into an engine target |
| sloppy-synth `4ad82b2` (nfsp-ta) | headless JUCE configuration adapted into `reference/juce_config/` | GPL-3.0-or-later | upstream repository | Adapted for REF-A only |
| SUBstation (OpenMusicStuff) | not in this repository | MIT | upstream repository | Consulted only; no code copied |
| JUCE 8.0.6 (Raw Material Software Limited) | **not in this repository**: fetched at build time into the build directory by `cmake/Juce8.cmake` (commit `51a8a6d`) only with `-DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON` | AGPLv3 option (JUCE 8 modules, `juce_core` included, are AGPLv3 / commercial) | JUCE's `LICENSE.md` in the fetched tree | **Test-only (P7):** linked only into `tests/juce8/juce8_coexistence`; never into an engine library or shipped tool; not distributed. No JUCE 8 code was copied into this repository; `tests/juce_vectors/juce806_shim_vectors.tsv` holds outputs of JUCE 8.0.6 functions for project-chosen inputs. |
| JUCE 6.0.5 used as a test oracle (P7) | `reference/juce605-vectors.cpp` compiles `tests/juce8/shim_vectors.cpp` against the external REF-A checkout's JUCE 6.0.5 `juce_core` | ISC (`juce_core` 6.0.5) | external checkout | Test-only; `tests/juce_vectors/juce605_shim_vectors.tsv` holds its outputs for project-chosen inputs |
| REF-B test-only reference (P8): sloppy-synth `4ad82b2` (nfsp-ta), `apps/sloppy-render` with its `vital/` tree and bundled JUCE 6.0.5 (with `juce_dsp`) | **not in this repository**: cloned and built outside it by `reference/prepare_refb.sh`, unmodified | GPL-3.0 (its `LICENSE`; README: "licensed under the GNU GPL v3, like Vital"); JUCE 6.0.5 modules as bundled | external checkout | **Test-only:** run as a separate program by `tools/parity/run_parity.py`; never linked with JUCE 8 or into any engine target, never installed, never shipped; no code copied |
| numpy 2.5.5, scipy 1.18.1, soundfile 0.14.0 (with its bundled libsndfile), cffi, pycparser, typing_extensions (P8) | **not in this repository**: installed into a separate virtual environment from `tools/parity/requirements.txt` | numpy: BSD-3-Clause AND 0BSD AND MIT AND Zlib AND CC0-1.0; scipy: BSD-3-Clause; soundfile: BSD-3-Clause; libsndfile: LGPL-2.1; cffi: MIT-0; pycparser: BSD-3-Clause; typing_extensions: PSF-2.0 | the installed packages | **Test-only:** used by the parity harness (`tools/parity/`); never linked into or shipped with any target |

## How the licences fit together

- GPL-3.0-or-later code may be combined with AGPL-3.0 code; GPLv3 section 13 and AGPLv3
  section 13 explicitly allow linking the two. The combined library is therefore
  distributed under AGPL-3.0, while each Vital file keeps its GPL-3.0-or-later notice.
- MIT (json) and BSD-3-Clause (KISS FFT) are compatible with both. Their copyright
  notices and licence texts are kept next to the code, as those licences require.
- ISC-licensed JUCE 6.0.5 code was adapted into `compat/shim/` (the Base64 functions
  closely). ISC permits use, modification and redistribution under other terms provided
  the copyright and permission notice is kept in all copies; it is reproduced verbatim in
  `compat/shim/vcompat_shim.cpp` and `compat/shim/NOTICE-JUCE-ISC.txt`, and both shim
  files are marked `AGPL-3.0-only AND ISC`. In P7 `String::getDoubleValue` was replaced by a
  closer port of JUCE 6.0.5's ISC `CharacterFunctions::readDoubleValue`, under the same notice.
- JUCE 8.0.6 (P7) is used under its AGPLv3 option by one test executable that is never
  distributed; the project's own test code is AGPL-3.0-only, so the combination is AGPLv3.
  The JUCE 8 sources were read to compare behaviour with JUCE 6.0.5; nothing from them was
  copied.

## Trademarks and names

"Vital" is the name of a product by Vital Audio. This project uses the name only to
attribute the source code it is derived from. It does not use it to name any binary,
target or product, and it does not use Vital's artwork, presets, skins or branding.

This project can read .vital preset files. It is not affiliated with or endorsed by the makers of Vital.

P3’s `src/core/engine/builder.cpp` and `default_document.cpp` are adapted from
Matt Tytel’s pinned upstream loading/saving code, retain GPL-3.0-or-later copyright
attribution and link into the combined AGPL work. Other new P3 code and original
generated fixtures are AGPL-3.0-only. See `SOURCE_PROVENANCE.md` section 5.
