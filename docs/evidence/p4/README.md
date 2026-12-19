# P4 recovery evidence

These logs recheck the accepted P3 baseline before P4 implementation. They do not
represent P4 acceptance, allocation, retirement, MIDI or reference-audio results.

- `baseline-upstream.log`: pristine integrity and patch reproduction, PASS.
- `baseline-build-{gcc,clang}.log`: successful incremental builds; no compilation
  required, existing build products preserved.
- `baseline-ctest-{gcc,clang}.log`: full unchanged 22-test suite, 22/22 each.
- `recovery-summary.json`: verified baseline revision, tools and result counts.
- `verify-before-recovery-commit.log`: required upstream verification immediately
  before the documentation/evidence checkpoint.

The missing original research specification and remaining requirements are
recorded in `../../P4_AUDIT.md` and `../../P4_COMPLETION.md`.
