# Rules for anyone working in this repository (people and AI agents)

This repository is an isolated proof of concept: a JUCE-free compatibility engine, derived
from the Vital 1.0.6 synthesis engine, that will later let DUB MACHINE play imported
`.vital` presets accurately. It is not a separate synth product.

## Owner's standing restrictions

- Do **not** modify the original `dub-machine` repository, except as the owner authorizes for an
  integration milestone (I1, 2026-12-22: one new branch there and one manual macOS run, plus one
  more manual macOS run authorized on 2026-12-23; see the I0/I1 entry below). Its `main`, its existing branches and its pull requests stay untouched.
- Do **not** integrate the compatibility engine into DUB MACHINE beyond what an approved
  integration milestone allows (I1: a **separate** experimental plug-in only; DUB MACHINE's own
  plug-in, engine, parameters and identifiers are not changed).
- Do **not** import proprietary presets, artwork, branding, networking or authentication
  components.
- Do **not** trigger macOS GitHub Actions workflows, **except** the manual macOS ARM64
  workflow (`.github/workflows/macos-arm64.yml`, `on: workflow_dispatch` only), which the
  owner authorized on 2026-12-22 for **P9 validation only**. Never give a macOS workflow an
  automatic trigger (push, pull request, schedule, label). If GitHub refuses to run a manual
  workflow because its file is not on the default branch, report it and ask the owner before
  changing the repository structure (for example adding anything to `main`). That happened
  in P9: on 2026-12-22 the owner approved **one** commit to `main`, `99056af`, which adds only
  `.github/workflows/macos-arm64.yml` (identical to the P9 branch's file) so the manual run can
  be dispatched with `ref` set to the P9 branch. No other change to `main` is approved.
  (`60c36cd` merged `main` into the P9 branch with strategy "ours", tree unchanged, only to
  end the pull request's add/add conflict on that file; it did not change `main`.)
- Do **not** begin a milestone without the owner's approval. The owner accepted P4
  (final commit `1fa77c0`) and, on 2026-12-21, **conditionally accepted P5** (final
  commit `140134f`, CI green) and explicitly approved **P6 only** (deterministic
  playback, random seed control, preset round-trip export: T-DET, T-ROUNDTRIP,
  T-MULTI including its deterministic clause, T-DENORM on x86; see
  `docs/P6_COMPLETION.md`). Later on 2026-12-21 the owner **conditionally accepted P6**
  (final commit `c3f7301`, CI green) and explicitly approved **P7 only**: JUCE 8.0.6
  coexistence (T-JUCE8 on Linux: build, run and symbol audit; dependency and symbol
  isolation; fit with DUB MACHINE's architecture; see `docs/P7_COMPLETION.md`). On
  2026-12-22 the owner **accepted P7 within its documented scope** (final commit
  `bd80cd3`, CI green) and explicitly approved **P8 only**: reference parity (REF-A and
  REF-B test-only builds, `parity.yml` on manual dispatch, T-PARITY with
  `docs/PARITY_REPORT.md`, T-LOAD against REF-A's state dump, the T-DSP rows; see
  `docs/P8_COMPLETION.md`). On 2026-12-22 the owner **accepted P8 within its documented
  scope** (final commit `eb12beb`, CI green) and explicitly approved **P9 only**: native
  ARM64 (Apple Silicon build, vDSP and KISS FFT, T-DENORM on ARM64, T-ARCH, T-BENCH, all
  suites including T-JUCE8 on macOS, memory and stability, and a downloadable ARM64
  renderer if feasible; see `docs/P9_COMPLETION.md`). Later on 2026-12-22 the owner
  **conditionally accepted P9** (final commit `a64211c`, CI green; G8 and G9 not met, ARM64
  goldens unreviewed) and approved **P10 only**: the specification's "results and stop"
  milestone (`docs/RESULTS.md`: every test with evidence, the go/no-go table, open problems,
  an independent-review checklist; the results pull request), plus a **read-only** inspection
  of the private DUB MACHINE repository and a proposed integration plan delivered to the
  owner privately (never committed here). P0–P9 are preserved milestones. On 2026-12-22 the
  owner **accepted P10 within its documented scope**, approved the integration plan and
  authorized **integration milestones I0 and I1 only** (on 2026-12-23 also one more manual
  macOS run for I1, done in DUB MACHINE). I1 lives in the private DUB MACHINE
  repository (record there: its `CODEX_HANDOFF.md` and `PROGRESS.md`), pins this repository at
  **`772999756b674457d71c97e22f2e286ca4fb35e5`**, and changes nothing in this repository except
  these records. I2 and later integration milestones, P11 or any later P-milestone, any engine
  change for integration, and any further macOS run need new approval. Never merge the pull
  request, never force-push.
- **Engine candidate (owner, 2026-12-25):** patches 0008 and 0009 may be prepared and tested on the
  branch `candidate/engine-performance-rt-safety` only. Codex investigates memory (G9) and prepares
  T-FUZZ on its own branch. No new pin, no 10,000,000-run fuzz test, no macOS run and no merge
  without the owner's further approval.
- **Final engine candidate (owner, 2026-12-26):** both of these, Codex's compact delay buffers (patch 0010)
  and a change of preset without two engines rendering at once may be joined and validated on the branch
  `candidate/final-engine` only. The pin stays; no 10,000,000-run fuzz test, no macOS run, no merge and
  no adoption without the owner's separate approval. See the top of `HANDOFF.md`.
- **Short-note repair (owner, 2026-12-27):** the tested repair for very short notes at a change of preset may be
  added to `candidate/final-engine`, and the complete candidate validated again. The state before it is kept as
  `candidate/final-engine-checkpoint-1` (`0104200`). Nothing else changed: no new pin, no macOS run, no T-FUZZ, no merge.
- **P9 rule:** never claim exact compatibility with modern retail Vital versions (1.5 and
  later, or any retail binary) until independently verified. REF-A is the public 1.0.6
  source; cross-architecture differences are reported (T-ARCH), not hidden; exact goldens
  for a new platform are committed only after review, and until then that platform's golden
  tests report "skipped", never "passed".
- **P7 limitation, keep stated:** DUB MACHINE's own symbols were never checked in an
  integrated build; 20 upstream classes in the global namespace could clash with same-named
  DUB MACHINE classes (F32). P10's read-only check of DUB MACHINE `1670f0a` (its source and
  its portable DSP library) found no shared name. I1 (DUB MACHINE commit `c7c8307`, Linux)
  then linked DUB MACHINE's processor, its JUCE 8.0.6 plug-in layer and DSP library with this
  engine in one executable: DUB MACHINE's render was byte-identical with and without the
  engine, no non-standard symbol was defined by both, and none of the 20 classes was defined
  by DUB MACHINE. DUB MACHINE's manual macOS runs (ARM64) repeated that combined-link check with
  the same result, and the second (2026-12-23, DUB MACHINE commit `47e69e7`) audited the separate
  experimental plug-in's exports: only its two AU entry points are exported, no symbol of this
  engine (see DUB MACHINE's `PROGRESS.md`). F32 stays **open for the integrated plug-in**
  (integration milestone I5), where the check must be repeated.
- **P10 rule:** DUB MACHINE is private. Never copy its source, documents, parameter lists or
  other details into this public repository; refer to it only by name and commit. Read it
  only when the owner asks, and never commit, branch, open issues or pull requests, or run
  workflows there unless the owner authorizes it for a specific integration milestone (I1:
  one branch and one manual macOS run). The private research specification and the
  integration plan are kept in DUB MACHINE, never here.
- **P8 rule:** parity thresholds come from the specification (section 4.13). Never loosen
  one to make a comparison pass; any calibration change is recorded with the old value,
  the new value, the reason and whether it was made after seeing results. A failed
  comparison stays failed and is explained with evidence.
- **P6 condition, keep stated:** T-DENORM passes only under the rule as recorded (median
  and 90th percentile of the per-block minimum of three renders, changed twice after
  seeing results); never claim strict compliance with the original every-block wording.
  Local GCC, Clang and UBSan runs would fail that literal reading.
- **Outstanding P5 item, never to be marked passed without a real run:** T-FUZZ
  `fuzz_preset` has 642,803 of the required 10,000,000 executions. The loader-only
  `fuzz_preset_read` count must not be substituted for it. The procedure to finish it on
  a dedicated machine is `docs/FUZZ_PRESET_COMPLETION.md`; keep its commands, the
  committed corpus and the evidence intact.
- P4 includes the host, MIDI adapter, offline renderer, and the publication,
  retirement, allocation and stress tests explicitly requested by the owner.
  Older documentation placing all engine-swap work under P5 is superseded for
  this P4 scope. See `docs/P4_COMPLETION.md`. The 8/8 REF-A
  bit-identical results cover one scripted MIDI sequence on Linux only; they are
  not comprehensive sound parity (P8).
- The original research specification (sections 4.9–4.11 and the 5.1 test
  catalog) was supplied privately by the owner on 2026-12-20. Never commit the full
  private research document to this public repository; quote only upstream facts
  and the pass rules needed to judge a test. Do not claim an acceptance criterion
  passed without real output, and never describe the REF-A reference comparison
  as performed unless it was.
- Do not implement a graphical interface, change repository visibility, add
  networking or authentication, or use the owner's private third-party presets.
- Keep the JUCE compatibility shim's include paths private (see "Shim isolation" below).
- Keep the pristine Vital 1.0.6 reference (`third_party/vital/pristine/`) untouched.
- Do not conceal compiler errors, warnings, failed tests or unresolved issues. Never claim
  a test passed without real output; paste or link the output in `PROGRESS.md`.

## Naming and licensing

- Never use "Vital", "Vital Audio", "Tytel" or "Matt Tytel" in repository, binary, target,
  library or product names. Use `vcompat` / "compatibility engine". Attribution in
  provenance documents, comments and under `third_party/vital/` is fine (and required).
- The project's own code is **AGPL-3.0-only** (`LICENSE`); start new files with
  `// SPDX-License-Identifier: AGPL-3.0-only`.
- Code adapted from another project keeps that project's notice and licence, and the SPDX
  line names both (e.g. the shim: `AGPL-3.0-only AND ISC`; code mirroring upstream Vital
  functions: `GPL-3.0-or-later`). When in doubt whether code is "adapted", treat it as
  adapted and attribute it. Record it in `SOURCE_PROVENANCE.md`.
- Vendored Vital files keep their **GPL-3.0-or-later** headers unchanged. Bundled
  nlohmann/json (MIT) and KISS FFT (BSD-3-Clause) keep theirs.
- Never commit factory presets, wavetables, samples, skins, fonts or icons. `.gitignore`
  blocks the common extensions; `check_allowlist.py` blocks unexpected vendored files.
- No networking in any shipped target. `scan_symbols.sh` fails on networking symbols.
- The README must keep the sentence: "This project can read .vital preset files. It is not
  affiliated with or endorsed by the makers of Vital."

## Vendored upstream code

- Upstream: <https://github.com/mtytel/vital> at `636ca0ef517a4db087a6a08a6a8a5e704e21f836`.
- Only the files in `third_party/vital/MANIFEST.tsv` may exist there.
- Change upstream code only through `third_party/vital/patches/NNNN-slug.patch`, each with
  `Reason:`, `Upstream:` and `Test:` lines in its header. Never hand-edit `pristine/`,
  `src/` or `third_party/`.
- `tools/scripts/verify_upstream.sh` must pass before every commit.

## Shim isolation

- `compat/shim/JuceHeader.h` declares everything in `namespace vcompat_shim`, never `juce`.
- Its directory is added only through the INTERFACE target
  `vcompat_upstream_private_includes`, which is linked **PRIVATE** and only by targets that
  compile upstream code or test it. Never link it PUBLIC/INTERFACE, never add
  `compat/shim` to a global include path, and never `install()` it.
- `tests/build/no_shim_leak.cpp` and `tools/scripts/check_build_isolation.py` enforce this.

## Test-only reference (REF-A)

- `reference/` builds a test-only renderer from upstream Vital and its bundled JUCE 6.0.5,
  fetched by `reference/prepare_refa.sh` into a directory **outside** this repository.
  Never commit those sources, never add `reference/` to the main build, never link it
  into an engine or shipped target, never install it.
- Keep `juce_dsp` out of REF-A (FFT parity with `-DVCOMPAT_FFT=kiss_upstream`).
- Do not describe a reference comparison as performed unless `refa_null.py` (or the P8
  harness) actually ran; record its output.
- REF-B (`sloppy-render` from sloppy-synth `4ad82b2`, unmodified) is test-only like REF-A:
  fetched and built outside this repository, never committed, never linked into or shipped
  with any engine target. Its output is compared with spectral metrics only.

## JUCE 8.0.6 coexistence test (T-JUCE8, P7)

- JUCE 8.0.6 at `51a8a6d7aeae7326956d747737ccf1575e61e209` (DUB MACHINE's pin) is fetched by
  `cmake/Juce8.cmake` (FetchContent, `GIT_SUBMODULES ""`) into the build directory, and only
  when `-DVCOMPAT_BUILD_JUCE8_COEXISTENCE=ON` (default OFF; needs Ninja for the audit). Never
  commit JUCE sources, never install them.
- Only targets in `tests/juce8/` may use JUCE. Never link JUCE into `vcompat_core`,
  `vcompat_upstream`, `compat-render`, `vcompat-preset` or any other target, and never give
  a compatibility-library target a JUCE include directory or definition.
  `tools/scripts/audit_juce8.py` (test `juce8_audit`) enforces this.
- Never add `-Wl,--allow-multiple-definition`, `-z muldefs`, `--no-fatal-warnings` or
  similar; linker warnings are fatal for `juce8_coexistence`.
- The T-SHIM reference vectors in `tests/juce_vectors/` come from real JUCE only (the
  command is in each file's header); never edit them by hand. The shim follows JUCE 6.0.5
  (Vital 1.0.6's version); `test_shim` lists every JUCE 6.0.5 versus 8.0.6 difference and
  fails on any other difference.
- JUCE 8 is used under its AGPLv3 option, test-only, and is not distributed.

## Fuzzing (P5)

- Fuzz targets live in `tests/fuzz/`. Every crash found is fixed and its input added to
  `tests/fuzz/regressions/<target>/` (replayed by `fuzz_replay_*` in every build).
- Corpus inputs are generated from the project's own fixtures only (`make_seeds.py`);
  never add third-party presets or the owner's private presets to a corpus.
- Report execution counts exactly as libFuzzer printed them; never round up to a target.

## Build flags

- `-ffast-math` is a compile option only of upstream unity units, private engine
  wrappers in `src/core/engine/`, and the deliberate fast-math boundary test. Never put it on a
  link line (crtfastmath changes the whole process's FP mode); `check_build_isolation.py`
  fails if it appears there. Safe loader code, the shim and all other tests are
  built without it; safe loader objects explicitly disable finite-math assumptions and LTO.
- Upstream warnings are not silenced: no `-w`, and the upstream include directories are
  not marked SYSTEM for the upstream unity build. Test targets and private engine
  wrappers see upstream headers as `-isystem`, so `-Werror` applies to our code.
- Our own code builds with `-Wall -Wextra -Werror`.

## Git and CI

- Work on a branch, open a **draft** pull request, never push to `main` directly. (Single
  owner-approved exception: `99056af`, the macOS workflow file only; see the macOS rule above.)
  (The handoff's `poc/<milestone>-<slug>` branch names are preferred where the tooling
  allows; the P0-P2 work is on `claude/festive-feynman-hlu4ua` because the session that
  produced it could only push there. See `docs/DESIGN.md`, deviations.)
- Linux CI (`.github/workflows/linux.yml`) runs on push and pull request.
- Any macOS workflow must be `on: workflow_dispatch` only. `macos-arm64.yml` may be run for
  P9 validation (owner's authorization of 2026-12-22); any other macOS run needs new approval.

## Where things are documented

| File | Content |
|---|---|
| `README.md` | Plain-language status, build and test commands |
| `PROGRESS.md` | Milestone log with real command output (newest first) |
| `SOURCE_PROVENANCE.md` | Where every piece of code came from, with commit hashes |
| `THIRD_PARTY_LICENSES.md` | Licences of everything vendored or consulted |
| `docs/DESIGN.md` | Architecture, shim surface, patches, deviations from the handoff, findings |
| `docs/UB_REPORT.md` | Undefined-behaviour and floating-point findings |
| `docs/evidence/` | Raw build and test logs for the latest milestone |
| `HANDOFF.md` | Current state (P10 accepted; integration I0/I1 authorized, done in DUB MACHINE) and next steps, the outstanding P5 fuzz item, the P6 T-DENORM condition, accepted P3/P4 and conditionally accepted P5/P6 baselines, historical handoff and restrictions |
| `docs/P4_COMPLETION.md` | P4 requirement-to-evidence checklist |
| `docs/P5_COMPLETION.md` | P5 requirement-to-evidence checklist (sanitizers, T-MULTI, fuzzing) |
| `docs/FUZZ_PRESET_COMPLETION.md` | How to finish the outstanding 10M `fuzz_preset` count on a dedicated machine |
| `docs/P6_COMPLETION.md` | P6 requirement-to-evidence checklist (determinism, seed control, round trip, denormals) |
| `docs/P7_COMPLETION.md` | P7 requirement-to-evidence checklist (JUCE 8.0.6 coexistence, symbol isolation) |
| `docs/P8_COMPLETION.md` | P8 requirement-to-evidence checklist (reference parity) |
| `docs/P9_COMPLETION.md` | P9 requirement-to-evidence checklist (native ARM64) |
| `docs/RESULTS.md` | P10 final results: every test with status and evidence, go/no-go table, deliverables checklist, open problems, independent-review checklist |
| `docs/PARITY_REPORT.md` | P8 parity report, generated from `tests/data/parity/` by `tools/parity/make_report.py`; never edit its generated part by hand |
| `reference/README.md` | REF-A test-only reference renderer: provenance, build, scope limit |
