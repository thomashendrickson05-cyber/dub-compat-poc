# Evidence for `docs/FINAL_CANDIDATE.md`

- `suites.txt`: the engine's complete test suite in six builds, for `a28b8ee` (2026-12-27) and below it for `3af24b9` (2026-12-26)
- `identity.txt`: presets, moving sounds and changes of preset compared with the pinned revision, sample by sample; both days
- `deliberate-faults.txt`: the tests of the change of preset against 24 deliberately faulty versions of `a28b8ee`, and sixteen of `3af24b9`
- `stress.txt`: several instances with everything at once (`tools/stress`)
- `arm64-emulated.txt`: an `aarch64` build run with QEMU on Linux (not a Mac)
- `bench_engine.tsv`: speed and memory, median of three runs on a quiet machine: the pinned revision, the first candidate and this one, with KISS FFT and with a fast transform

All sounds are the project's own generated fixtures or random variations of them. FFTW was used only to measure on this computer; it is not part of the engine, nothing of it is stored here.
