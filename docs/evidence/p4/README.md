# P4 evidence

Raw logs for milestone P4 (engine host, MIDI adapter, offline renderer and the
owner's requested publication, retirement, allocation and stress tests). The
requirement-to-evidence checklist is `../../P4_COMPLETION.md`; the narrative with
pasted output is the P4 entry in `../../../PROGRESS.md`.

## P4 results (final code)

| File | What it shows |
|---|---|
| `ctest-gcc-ubuntu24-p4.log` | GCC 13, Release, full suite: 34/34 (22 P3 + 12 P4) |
| `ctest-gcc-p4-verbose.log` | verbose output of the 12 P4 tests (`-L p4`): measured counters, allocation counts, timing onsets, render reports |
| `ctest-clang-ubuntu24-p4.log` | Clang 18, full suite: 34/34 |
| `ctest-asan-ubsan-p4.log` | ASan + UBSan build: 32/34, 0 sanitizer reports; the 2 failures are explained in PROGRESS (`preset_load` golden hashes differ under sanitizer codegen, as since P3; `shim_no_file_access` cannot run LeakSanitizer under strace) |
| `ctest-asan-shim-no-leak-check.log` | `shim_no_file_access` passing under ASan with `detect_leaks=0` |
| `tsan-*.log` | ThreadSanitizer runs of the host tests: lifecycle, timing, crossfade, retire, saturation, MIDI mock, T-RAPID 100 and T-RAPID 1,000 (smallest two fixtures); 0 TSan warnings in every log |
| `gcc-rapid1000.log` | T-RAPID 1,000 in the GCC build with allocation counting: 0 audio-thread allocations and frees |
| `refa-null-midi.log` | REF-A test-only reference: scripted T-MIDI sequence rendered by upstream Vital 1.0.6 (bundled JUCE 6.0.5) and by `compat-render` (`kiss_upstream`), 8/8 fixtures bit-identical, plus two negative controls |
| `demos-README.txt`, `demos-COMMANDS.txt`, `demos-SHA256SUMS` | copies of the demonstration package's description, exact render commands and file hashes (the WAVs themselves are not committed) |

## P4 recovery baseline (before implementation)

These logs recheck the accepted P3 baseline before P4 implementation.

- `baseline-upstream.log`: pristine integrity and patch reproduction, PASS.
- `baseline-build-{gcc,clang}.log`: successful incremental builds.
- `baseline-ctest-{gcc,clang}*.log`: full unchanged 22-test suite, 22/22 each.
- `golden-cpu-profile.json`, `recovery-summary.json`: baseline revision, tools and counts.
- `verify-before-recovery-commit.log`: upstream verification before the recovery checkpoint.
