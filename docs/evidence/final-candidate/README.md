# Evidence for `docs/FINAL_CANDIDATE.md`

- `suites.txt`: the engine's complete test suite in six builds, and the corrected `host_multidet` and the extended `host_changeover` in all six
- `identity.txt`: presets, moving sounds and changes of preset compared with the pinned revision, sample by sample
- `deliberate-faults.txt`: the tests of the change of preset against sixteen deliberately faulty versions
- `arm64-emulated.txt`: an `aarch64` build run with QEMU on Linux (not a Mac)
- `bench_engine.tsv`: speed and memory, median of three runs on a quiet machine: the pinned revision, the first candidate and this one, with KISS FFT and with a fast transform

All sounds are the project's own generated fixtures or random variations of them. FFTW was used only to measure on this computer; it is not part of the engine, nothing of it is stored here.
