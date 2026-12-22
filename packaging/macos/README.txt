SPDX-License-Identifier: AGPL-3.0-only

compat-render for macOS on Apple Silicon (arm64)
================================================

This folder holds two command-line programs built by this project's GitHub Actions
workflow .github/workflows/macos-arm64.yml:

  compat-render   renders a .vital preset to a 32-bit float stereo WAV file
  vcompat-preset  checks a .vital preset and prints what was imported

This project can read .vital preset files. It is not affiliated with or endorsed by the
makers of Vital.

What it is, and what it is not
------------------------------
- A proof-of-concept compatibility engine built from the public Vital 1.0.6 source code.
- It is NOT the retail Vital application. Exact compatibility with retail Vital (1.5 or
  later, or any retail binary) has NOT been verified.
- On Linux x86-64, 155 of 156 project fixtures render sample-for-sample identically to the
  public 1.0.6 source (docs/PARITY_REPORT.md). Results on macOS ARM64 are reported in the
  workflow log (T-ARCH) and may differ slightly.
- Presets that use randomness sound different on every run unless you add --deterministic.
- Command line only: no graphical interface, no plug-in, no network access.

First run (Gatekeeper)
----------------------
The programs are not notarized by Apple. After unzipping, open Terminal in this folder and
remove the download quarantine flag once:

  xattr -d com.apple.quarantine compat-render vcompat-preset

If macOS still refuses ("cannot be verified"), re-sign the files locally with an ad-hoc
signature (this only marks them as allowed on your own Mac):

  codesign --force --sign - compat-render vcompat-preset

The programs need macOS 13.3 (Ventura) or later on an Apple Silicon Mac (M1 or newer).
To check: Apple menu > About This Mac.

Examples
--------
Render a four-note chord (C3 Eb3 G3 Bb3) for 3 seconds plus a 2-second tail:

  ./compat-render --preset MyPreset.vital --out chord.wav --notes C3,Eb3,G3,Bb3 --report chord.json

Play a standard MIDI file:

  ./compat-render --preset MyPreset.vital --midi song.mid --out song.wav

Make random phases and random LFOs repeatable between runs:

  ./compat-render --preset MyPreset.vital --out a.wav --deterministic

Check a preset without rendering (import status, version, unsupported features):

  ./vcompat-preset inspect MyPreset.vital

Run ./compat-render --help for every option. Output is never normalized or limited:
loud presets produce loud files, so lower your speakers before listening.

Exit codes of compat-render: 0 ok, 2 preset rejected, 3 non-finite output, 4 error,
5 unexpected silence, 6 peak above --max-peak-dbfs.

Your presets
------------
Everything runs locally on your Mac. Do not commit your own or third-party presets, or
renders of them, to the public repository.

Licences and source
-------------------
- The project's own code: GNU AGPL v3 only (LICENSE).
- Code from Vital 1.0.6: GNU GPL v3 or later. Bundled nlohmann/json: MIT.
  KISS FFT: BSD-3-Clause. Details: THIRD_PARTY_LICENSES.md and SOURCE_PROVENANCE.md.
- The complete corresponding source code of these binaries is included as
  source-<commit>.tar.gz (the same commit the binaries were built from).
- No warranty of any kind (see LICENSE, sections 15 and 16).
