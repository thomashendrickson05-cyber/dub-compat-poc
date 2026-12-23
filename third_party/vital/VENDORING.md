# Vendored upstream engine code (third_party/vital)

The files here come from the Vital synthesizer source code by Matt Tytel
(<https://github.com/mtytel/vital>), commit `636ca0ef517a4db087a6a08a6a8a5e704e21f836`
(Vital 1.0.6), and are licensed GPL-3.0-or-later. Each file keeps its original copyright
and licence header. See `UPSTREAM.txt` for retrieval details and upstream's terms.

This project is not affiliated with or endorsed by the makers of Vital. The name is used
here for attribution only.

| Path | What it is | Edited? |
|---|---|---|
| `pristine/` | Exact upstream bytes for every file in `MANIFEST.tsv` (199 files: 188 engine-closure files, 2 upstream unity-build files, 7 bundled third-party files, upstream `LICENSE` and `README.md`). It is the untouched reference for future audio comparisons. | **Never** |
| `patches/NNNN-*.patch` | Every local change, applied in order with `patch -p1 --fuzz=0`. Each has `Reason:`, `Upstream:` and `Test:` lines. | Only by adding or regenerating patches |
| `src/`, `third_party/` | What the build compiles: `pristine/` with all patches applied (197 files: `pristine/` minus upstream `LICENSE`/`README.md`). | Only through patches |
| `MANIFEST.tsv` | path, git blob SHA-1, line count and kind (`closure`, `unity`, `third_party`, `upstream_doc`) for each file | Only when the closure changes |
| `LICENSE` | Upstream GPLv3 text (identical to `pristine/LICENSE`) | Never |

## Rules

1. Never edit `pristine/`, `src/` or `third_party/` by hand. Edit a scratch copy, then
   regenerate the patch (see `docs/DESIGN.md`, "Patch workflow").
2. `tools/scripts/verify_upstream.sh` must pass. It checks every pristine hash, an exact
   allowlist of files (nothing extra, nothing excluded), the GPL grant in every source
   header, the patch headers, and that pristine + patches reproduces `src/` and
   `third_party/` byte for byte. `tests/build/verifier_negative_test.sh` proves the
   checker fails on six kinds of tampering.
3. No GUI, MIDI-application, authentication, networking, configuration, preset, wavetable,
   skin or font files are vendored. `check_allowlist.py` rejects the known names.

## Reproduce from upstream

```bash
tools/scripts/fetch_upstream.sh
```

It clones upstream into a temporary directory, copies only the manifest files into
`pristine/` (verifying each git blob hash), then runs `tools/scripts/apply_patches.sh`.
