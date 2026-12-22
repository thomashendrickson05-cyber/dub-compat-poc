#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""T-ARCH comparison (milestone P9): one platform's render set against another's.

Reads two directories written by arch_renders.py (REFERENCE, normally x86-64 Linux, and
TEST, e.g. ARM64 Linux or macOS ARM64) and compares every render present in both with
tools/parity/compare.py: bit identity, residual peak and RMS (dBFS), spectral convergence,
log-spectral distance, loudness difference, envelope correlation and, for the single-note
scenario, the pitch difference in cents.

Report only (specification T-ARCH). Each render is put in one band by its residual peak:
identical, <= -120 dBFS, <= -90, <= -60, or "investigate" (above -60 dBFS, handoff R3;
each such render must be explained in docs/P9_COMPLETION.md). The exit status is 0 even
when renders are in the "investigate" band; it is 1 only if the comparison itself cannot
be made (a render missing or failed on either side, different lengths, non-finite audio),
because then nothing was measured.

Output: a JSON report (--out), one "TARCH {...}" line per render on stdout (readable in
CI job logs, where artifacts may not be reachable), and a summary.

usage: arch_compare.py REFERENCE_DIR TEST_DIR --out report.json [--markdown summary.md]
"""
import argparse
import json
import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "parity"))
import compare  # noqa: E402

BANDS = [("identical", None), ("<=-120dBFS", -120.0), ("<=-90dBFS", -90.0), ("<=-60dBFS", -60.0), ("investigate", math.inf)]
KEEP = ["bit_identical", "lag_frames", "residual_peak_dbfs", "residual_rms_dbfs", "a_peak_dbfs", "b_peak_dbfs",
        "spectral_convergence", "lsd_median_db", "lsd_p95_db", "delta_lufs", "envelope_correlation", "icc_delta",
        "pitch_error_cents"]


def band(m):
    if m.get("bit_identical"):
        return "identical"
    r = m["residual_peak_dbfs"]
    for name, limit in BANDS[1:]:
        if r <= limit:
            return name
    return "investigate"


def finite_or_none(v):
    return v if isinstance(v, (int, float)) and math.isfinite(v) else None


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("reference", type=Path)
    ap.add_argument("test", type=Path)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--markdown", type=Path)
    args = ap.parse_args()
    ref = json.loads((args.reference / "arch_manifest.json").read_text())
    test = json.loads((args.test / "arch_manifest.json").read_text())
    ref_by = {(e["fixture"], e["scenario"]): e for e in ref["renders"]}
    test_by = {(e["fixture"], e["scenario"]): e for e in test["renders"]}
    problems, rows = [], []
    for key in sorted(set(ref_by) | set(test_by)):
        a, b = test_by.get(key), ref_by.get(key)
        if not a or not b or a["exit"] != 0 or b["exit"] != 0:
            problems.append({"render": "__".join(key), "reference": b and b["exit"], "test": a and a["exit"]})
            continue
        note = 60 if key[1] == "note" else None
        m = compare.compare(str(args.test / a["wav"]), str(args.reference / b["wav"]), note)
        if not m.get("same_length") or not m.get("finite"):
            problems.append({"render": "__".join(key), "error": m.get("error", "non-finite audio")})
            continue
        row = {"fixture": key[0], "scenario": key[1], **{k: m.get(k) for k in KEEP}}
        row["test_sha256"], row["reference_sha256"] = a["data_sha256"], b["data_sha256"]
        row["band"] = band(m)
        rows.append(row)
        print("TARCH " + json.dumps(row, sort_keys=True, allow_nan=True), flush=True)
    counts = {name: sum(1 for r in rows if r["band"] == name) for name, _ in BANDS}
    worst = sorted((r for r in rows if not r["bit_identical"]), key=lambda r: -r["residual_peak_dbfs"])[:15]
    summary = {"reference": ref["info"], "test": test["info"], "compared": len(rows), "problems": problems, "bands": counts,
               "worst": [{k: r[k] for k in ("fixture", "scenario", "residual_peak_dbfs", "residual_rms_dbfs",
                                            "spectral_convergence", "delta_lufs", "pitch_error_cents", "band")} for r in worst]}
    args.out.write_text(json.dumps({"summary": summary, "rows": rows}, indent=1, sort_keys=True, allow_nan=True) + "\n")
    label = lambda info: info.get("label") or f"{info.get('system')}-{info.get('machine')}"  # noqa: E731
    print(f"T-ARCH summary: {label(test['info'])} ({test['info'].get('engine', {}).get('fft_backend')}) vs "
          f"{label(ref['info'])} ({ref['info'].get('engine', {}).get('fft_backend')}): {len(rows)} renders compared, "
          f"{len(problems)} could not be compared")
    print("TARCH_SUMMARY " + json.dumps({"bands": counts, "compared": len(rows), "problems": len(problems)}, sort_keys=True))
    for r in worst:
        print(f"  {r['fixture']:<28} {r['scenario']:<6} residual peak {r['residual_peak_dbfs']:8.1f} dBFS, "
              f"rms {r['residual_rms_dbfs']:8.1f} dBFS, SC {r['spectral_convergence']:.2e}, "
              f"dLUFS {finite_or_none(r['delta_lufs'])}, band {r['band']}")
    for p in problems:
        print("TARCH_PROBLEM " + json.dumps(p, sort_keys=True))
    if args.markdown:
        lines = [f"### T-ARCH: {label(test['info'])} vs {label(ref['info'])}", "",
                 f"{len(rows)} renders compared ({len(problems)} could not be compared). Report only; residual above "
                 "-60 dBFS is investigated (R3).", "", "| band | renders |", "|---|---|"]
        lines += [f"| {k} | {v} |" for k, v in counts.items()]
        lines += ["", "| fixture | scenario | residual peak dBFS | residual RMS dBFS | spectral convergence | band |",
                  "|---|---|---|---|---|---|"]
        lines += [f"| {r['fixture']} | {r['scenario']} | {r['residual_peak_dbfs']:.1f} | {r['residual_rms_dbfs']:.1f} | "
                  f"{r['spectral_convergence']:.2e} | {r['band']} |" for r in worst]
        args.markdown.write_text("\n".join(lines) + "\n")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
