# Third-party licences

| Component | Where | Licence | Licence text | Status |
|---|---|---|---|---|
| This project's own code | everything outside `third_party/` | AGPL-3.0-only | `LICENSE` | — |
| Vital 1.0.6 engine subset (Matt Tytel) | `third_party/vital/src/`, `third_party/vital/pristine/src/` | GPL-3.0-or-later | `third_party/vital/LICENSE`; grant in every file header | Vendored, 5 local patches |
| nlohmann/json 3.1.2 (Niels Lohmann) | `third_party/vital/third_party/json/json.h` | MIT | header of `json.h` | Vendored with Vital, unchanged |
| KISS FFT (Mark Borgerding) | `third_party/vital/third_party/kissfft/` | BSD-3-Clause | `kissfft/COPYING`, `kissfft/LICENSES/BSD-3-Clause` | Vendored with Vital, unchanged |
| JUCE 6.0.5 `juce_core`, `juce_audio_basics` (Raw Material Software) | not in this repository | ISC (for these modules) | in each JUCE source file | Consulted only (behaviour reference for `compat/shim`); no code copied |
| SUBstation (OpenMusicStuff) | not in this repository | MIT | upstream repository | Consulted only; no code copied |
| JUCE 8.0.6 | not in this repository | AGPLv3 / commercial | upstream repository | Not used yet (planned for P7 coexistence tests) |

## How the licences fit together

- GPL-3.0-or-later code may be combined with AGPL-3.0 code; GPLv3 section 13 and AGPLv3
  section 13 explicitly allow linking the two. The combined library is therefore
  distributed under AGPL-3.0, while each Vital file keeps its GPL-3.0-or-later notice.
- MIT (json) and BSD-3-Clause (KISS FFT) are compatible with both. Their copyright
  notices and licence texts are kept next to the code, as those licences require.
- ISC-licensed JUCE code was only read. Had any of it been copied, ISC would only
  require keeping its notice; none was copied.

## Trademarks and names

"Vital" is the name of a product by Vital Audio. This project uses the name only to
attribute the source code it is derived from. It does not use it to name any binary,
target or product, and it does not use Vital's artwork, presets, skins or branding.

This project can read .vital preset files. It is not affiliated with or endorsed by the makers of Vital.
