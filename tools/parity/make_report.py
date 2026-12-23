#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Generate the parity report from run_parity.py results, and gate on unexplained failures.

usage: make_report.py RESULTS_DIR --explained tools/parity/explained.json --out REPORT.md
                      [--header docs/parity_header.md] [--gate]

Every failed check stays FAILED in the report. A failure counts as "explained" only if
  * it is a fresh-process REF-A row of a seed-sensitive fixture (REF-A's own output changes
    between two seed histories) whose deterministic REF-A rows all pass (finding F34), or
  * tools/parity/explained.json lists that fixture and check with a finding and reason.
--gate exits 1 if any failure is unexplained, or if an explained.json entry names a check
that did not fail (a stale explanation).
"""
import argparse
import json
import math
import sys
from pathlib import Path


def fmt(v, digits=2):
    if v is None:
        return "–"
    if isinstance(v, bool):
        return "yes" if v else "no"
    if isinstance(v, float):
        if math.isinf(v):
            return "−∞" if v < 0 else "+∞"
        if abs(v) != 0 and (abs(v) < 1e-3 or abs(v) >= 1e5):
            return f"{v:.2e}"
        return f"{v:.{digits}f}"
    return str(v)


def checks_of(res):
    """Yields (check id, passed, details) for one fixture."""
    tier = res["entry"]["tier"]
    load = res["load_vs_refa"]["status"]
    if not (load == "refa_refused" and tier >= 2):  # Vital 1.0.6 refuses newer versions: nothing to compare
        yield "load_vs_refa", load == "identical", load
    for scenario, m in res["refa"].items():
        if tier >= 2 and m.get("not_compared"):
            continue  # REF-A (Vital 1.0.6) refuses newer versions: no comparison exists
        yield f"refa.{scenario}", bool(m.get("pass")), m
    for scenario, m in res["refb"].items():
        yield f"refb.{scenario}", bool(m.get("pass")), m
    for tag, d in res["dsp"].items():
        yield f"dsp.{tag}", bool(d.get("pass")), d


def classify(results, explained):
    rows, unexplained, used = {}, [], set()
    for name, res in sorted(results.items()):
        det_ok = all(res["refa"][s].get("pass") for s in ("chord_det2", "midi_det") if s in res["refa"])
        out = []
        for check, ok, details in checks_of(res):
            reason = None
            if not ok:
                if check in ("refa.chord_fresh", "refa.note_fresh") and res.get("seed_sensitive") and det_ok:
                    reason = "F34: seed history (fresh processes of different programs); deterministic rows bit-identical"
                elif check in explained.get(name, {}):
                    e = explained[name][check]
                    reason = f"{e['finding']}: {e['reason']}"
                    used.add((name, check))
                else:
                    unexplained.append(f"{name} {check}")
            out.append((check, ok, reason, details))
        rows[name] = out
    stale = [f"{n} {c}" for n, checks in explained.items() if not n.startswith("_") for c in checks if (n, c) not in used]
    return rows, unexplained, stale


def fixture_class(res):
    tier = res["entry"]["tier"]
    if tier >= 4:
        return "refused (tier 4)"
    det = [res["refa"][s] for s in ("chord_det2", "midi_det") if s in res["refa"]]
    if tier == 1 and det and all(m.get("bit_identical") for m in det) and res["load_vs_refa"]["status"] == "identical":
        return "exact (bit-identical to REF-A)"
    if tier == 1 and det and all(m.get("pass") for m in det):
        return "within tier-1 threshold (not bit-identical)"
    if tier == 1:
        return "tier 1, REF-A threshold NOT met"
    return f"tier {tier}: measured against REF-B only (REF-A refuses newer versions)"


def table(res, rows):
    lines = ["| Comparison | Result | Bit/sample-identical | Residual peak dBFS | Residual RMS dBFS | Lag | SC | ΔLUFS | Env. corr. | LSD median / p95 dB | ΔICC | Pitch err. cents |",
             "|---|---|---|---|---|---|---|---|---|---|---|---|"]
    status = {c: (ok, reason) for c, ok, reason, _ in rows}
    def result(check):
        if check not in status:
            return "not compared"
        ok, reason = status[check]
        return "pass" if ok else ("FAIL (explained)" if reason else "**FAIL**")
    for scenario, m in res["refa"].items():
        label = {"chord_det2": "REF-A chord, deterministic (seed 2)", "chord_fresh": "REF-A chord, fresh process",
                 "note_fresh": "REF-A note 60, fresh process", "midi_det": "REF-A T-MIDI file, deterministic (seed 0)"}[scenario]
        if m.get("not_compared"):
            lines.append(f"| {label} | {result('refa.' + scenario)} ({m['not_compared']}) |" + " – |" * 10)
            continue
        lines.append(f"| {label} | {result('refa.' + scenario)} | {fmt(m.get('bit_identical'))} | {fmt(m.get('residual_peak_dbfs'), 1)} | "
                     f"{fmt(m.get('residual_rms_dbfs'), 1)} | {fmt(m.get('lag_frames'))} | {fmt(m.get('spectral_convergence'), 4)} | "
                     f"{fmt(m.get('delta_lufs'), 3)} | {fmt(m.get('envelope_correlation'), 5)} | {fmt(m.get('lsd_median_db'), 3)} / "
                     f"{fmt(m.get('lsd_p95_db'), 3)} | {fmt(m.get('icc_delta'), 4)} | {fmt(m.get('pitch_error_cents'), 3)} |")
    for scenario, v in res["refb"].items():
        label = {"chord": "REF-B chord (seed 2, through REF-B's writer)", "note": "REF-B note 60 (seed 2, through REF-B's writer)"}[scenario]
        if v.get("not_compared"):
            lines.append(f"| {label} | {result('refb.' + scenario)} ({v['not_compared']}) |" + " – |" * 10)
            continue
        m = v["writer_matched"]
        failed = f" ({', '.join(v['failed'])})" if v.get("failed") else ""
        pitch = fmt(m.get("pitch_error_cents"), 3) if v.get("pitch_measurable") else ("n/a" if scenario == "chord" else "not measurable")
        lines.append(f"| {label} | {result('refb.' + scenario)}{failed} | {fmt(m.get('sample_identical'))} | {fmt(m.get('residual_peak_dbfs'), 1)} | "
                     f"{fmt(m.get('residual_rms_dbfs'), 1)} | {fmt(m.get('lag_frames'))} | {fmt(m.get('spectral_convergence'), 4)} | "
                     f"{fmt(m.get('delta_lufs'), 3)} | {fmt(m.get('envelope_correlation'), 5)} | {fmt(m.get('lsd_median_db'), 3)} / "
                     f"{fmt(m.get('lsd_p95_db'), 3)} | {fmt(m.get('icc_delta'), 4)} | {pitch} |")
        raw = v["raw"]
        lines.append(f"| REF-B {scenario}, raw float vs REF-B file (informational) | – | – | {fmt(raw.get('residual_peak_dbfs'), 1)} | "
                     f"{fmt(raw.get('residual_rms_dbfs'), 1)} | {fmt(raw.get('lag_frames'))} | {fmt(raw.get('spectral_convergence'), 4)} | "
                     f"{fmt(raw.get('delta_lufs'), 3)} | {fmt(raw.get('envelope_correlation'), 5)} | – | – | – |")
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("results", type=Path)
    ap.add_argument("--explained", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--header", type=Path)
    ap.add_argument("--gate", action="store_true")
    args = ap.parse_args()
    summary = json.loads((args.results / "summary.json").read_text())
    results = {n: json.loads((args.results / f"{n}.json").read_text()) for n in summary["rows"]}
    explained = json.loads(args.explained.read_text())
    rows, unexplained, stale = classify(results, explained)

    out = []
    if args.header and args.header.exists():
        out += args.header.read_text().rstrip("\n").splitlines() + [""]
    out += ["## Generated results", "",
            f"Fixtures: {len(results)} ({sum(1 for r in results.values() if r['category'] == 'valid')} P3 valid, "
            f"{sum(1 for r in results.values() if r['category'] == 'parity')} parity). Runner time: {summary['elapsed_seconds']} s.", ""]
    # Totals per check family.
    fam = {}
    for name, checks in rows.items():
        for check, ok, reason, _ in checks:
            key = check if not check.startswith("dsp.") else "dsp"
            f = fam.setdefault(key, [0, 0, 0])
            f[0 if ok else (1 if reason else 2)] += 1
    out += ["| Check | Passed | Failed, explained | Failed, unexplained |", "|---|---|---|---|"]
    for key in sorted(fam):
        out.append(f"| {key} | {fam[key][0]} | {fam[key][1]} | {fam[key][2]} |")
    out += ["", "### Classification", "", "| Class | Fixtures |", "|---|---|"]
    classes = {}
    for name, res in results.items():
        classes.setdefault(fixture_class(res), []).append(name)
    for cls in sorted(classes):
        names = sorted(classes[cls])
        shown = ", ".join(f"`{n}`" for n in names) if len(names) <= 12 else f"{len(names)} fixtures (see the per-fixture tables)"
        out.append(f"| {cls} | {shown} |")
    out += ["", "### Failures", ""]
    any_fail, seed_rows = False, []
    for name, checks in rows.items():
        for check, ok, reason, _ in checks:
            if not ok:
                any_fail = True
                if reason and reason.startswith("F34:"):
                    seed_rows.append(f"`{name}` {check.split('.')[1]}")
                    continue
                out.append(f"- `{name}` {check}: {'explained, ' + reason if reason else '**UNEXPLAINED**'}")
    if seed_rows:
        out.append(f"- Fresh-process REF-A rows of seed-sensitive fixtures ({len(seed_rows)} rows), explained, F34: "
                   "seed history differs between fresh processes of different programs; the deterministic rows of "
                   "these fixtures are bit-identical: " + ", ".join(seed_rows))
    if not any_fail:
        out.append("None.")
    if stale:
        out += ["", "Stale explanations (listed in explained.json but the check passed): " + ", ".join(stale)]
    out += ["", "## Per-fixture results", ""]
    for name in sorted(results):
        res = results[name]
        e = res["entry"]
        insp = res["inspect"]
        out += [f"### `{name}`", "",
                f"File `tests/fixtures/{e['file']}`, tier {e['tier']}, group {e.get('group', 'P3 valid')}; "
                f"class: {fixture_class(res)}; seed-sensitive: {fmt(res.get('seed_sensitive'))}; "
                f"import issues: {', '.join(insp['issues']) if insp['issues'] else 'none'}.", ""]
        load = res["load_vs_refa"]
        detail = f" ({load['count']} differences, first: {load['differences'][0]})" if load["status"] == "different" else ""
        out.append(f"T-LOAD state dump versus REF-A: **{load['status']}**{detail}.")
        dflt = res.get("load_vs_refa_default_fft") or {}
        if dflt.get("status") and dflt["status"] != load["status"]:
            out.append(f"Informational: the default (kiss_fixed) build's dump is **{dflt['status']}** "
                       f"({dflt.get('count')} differences, in {', '.join(dflt.get('differing_paths', []))}): FFT backend, F38.")
        fft = res.get("fft_backend_chord")
        if fft:
            out.append(f"FFT backend (our kiss_fixed vs our kiss_upstream, chord, seed 2): bit-identical {fmt(fft['bit_identical'])}, "
                       f"residual peak {fmt(fft['residual_peak_dbfs'], 1)} dBFS.")
        out += [""] + table(res, rows[name]) + [""]
        if res["dsp"]:
            for tag, d in res["dsp"].items():
                vals = {k: v for k, v in d.items() if k not in ("rule", "pass", "track_hz")}
                out.append(f"- T-DSP {tag}: **{'pass' if d.get('pass') else 'FAIL'}** — {d.get('rule', '')}. Measured: "
                           + ", ".join(f"{k} {fmt(v, 3) if not isinstance(v, (list, dict)) else v}" for k, v in vals.items()))
            out.append("")
    args.out.write_text("\n".join(out) + "\n")
    print(f"report: {args.out}; unexplained failures: {len(unexplained)}; stale explanations: {len(stale)}")
    for u in unexplained:
        print("UNEXPLAINED", u)
    for s in stale:
        print("STALE", s)
    if args.gate and (unexplained or stale):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
