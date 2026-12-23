#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""T-ARCH render set (milestone P9): renders the same fixtures with one compat-render build.

The same command runs on every platform (x86-64 Linux, ARM64 Linux, macOS ARM64); the
directories it writes are then compared with arch_compare.py. Report only: the
specification asks for residual and spectral metrics per fixture, with anything above
-60 dBFS residual investigated (handoff R3); nothing here is a pass/fail threshold.

Fixtures: every entry under "valid" and "parity" in tests/fixtures/manifest.json (the P8
set). Scenarios, the same as the P8 harness's deterministic REF-B scenarios
(tools/parity/run_parity.py): 48 kHz, host block 128, 120 BPM, 3 s held then 2 s tail,
--deterministic --seed-base 2 (so presets with random elements render the same signal
on every platform):
  chord  notes 48,51,55,58
  note   note 60
Each render is a fresh process. The program exits non-zero only if a render fails or is
not finite; silence is allowed (--allow-silence) and reported.

usage: arch_renders.py --compat-render BUILD/compat-render --fixtures tests/fixtures
                       --out DIR [--label NAME] [--jobs N] [--only NAME ...]
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import platform
import subprocess
import sys
import time
from pathlib import Path

CHORD, NOTE = "48,51,55,58", "60"
COMMON = ["--rate", "48000", "--block", "128", "--bpm", "120", "--length", "3", "--tail", "2",
          "--deterministic", "--seed-base", "2", "--allow-silence"]
SCENARIOS = {"chord": CHORD, "note": NOTE}


def wav_data_sha256(path):
    data = path.read_bytes()
    pos = 12
    while pos + 8 <= len(data):
        size = int.from_bytes(data[pos + 4:pos + 8], "little")
        if data[pos:pos + 4] == b"data":
            return hashlib.sha256(data[pos + 8:pos + 8 + size]).hexdigest()
        pos += 8 + size + (size & 1)
    return None


def render(cli, fixture, scenario, out):
    wav, report = out / f"{fixture.stem}__{scenario}.wav", out / f"{fixture.stem}__{scenario}.json"
    cmd = [cli, "--preset", str(fixture), "--notes", SCENARIOS[scenario], *COMMON, "--out", str(wav), "--report", str(report)]
    start = time.monotonic()
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=1800)
    entry = {"fixture": fixture.stem, "scenario": scenario, "exit": p.returncode,
             "seconds": round(time.monotonic() - start, 3)}
    if p.returncode != 0:
        entry["output"] = (p.stdout + p.stderr)[-600:]
        return entry
    r = json.loads(report.read_text())
    entry["wav"] = wav.name
    entry["data_sha256"] = wav_data_sha256(wav)
    rr = r.get("render", {})
    entry["finite"] = rr.get("finite")
    entry["peak_dbfs"] = rr.get("peak_dbfs")
    entry["frames"] = rr.get("frames")
    entry["silent"] = rr.get("silent")
    return entry


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--compat-render", required=True)
    ap.add_argument("--fixtures", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--label", default=None, help="platform label recorded in the manifest")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--only", nargs="*")
    args = ap.parse_args()
    cli = str(Path(args.compat_render).resolve())
    args.out.mkdir(parents=True, exist_ok=True)
    manifest = json.loads((args.fixtures / "manifest.json").read_text())
    fixtures = [args.fixtures / e["file"] for e in manifest["valid"]] + [args.fixtures / e["file"] for e in manifest["parity"]]
    if args.only:
        fixtures = [f for f in fixtures if f.stem in set(args.only)]
    info = {"label": args.label, "machine": platform.machine(), "system": platform.system(), "platform": platform.platform(),
            "python": platform.python_version(), "scenarios": dict(SCENARIOS), "common_arguments": COMMON}
    jobs = [(f, s) for f in fixtures for s in SCENARIOS]
    start = time.monotonic()
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        results = list(pool.map(lambda job: render(cli, job[0], job[1], args.out), jobs))
    info["seconds"] = round(time.monotonic() - start, 1)
    # The FFT backend and build options, from the first successful report.
    for e in results:
        if e["exit"] == 0:
            r = json.loads((args.out / (Path(e["wav"]).stem + ".json")).read_text())
            info["engine"] = {k: r[k] for k in ("tool", "fft_backend") if k in r}
            break
    failed = [e for e in results if e["exit"] != 0 or e.get("finite") is not True]
    info["renders"], info["failed"] = len(results), len(failed)
    (args.out / "arch_manifest.json").write_text(json.dumps({"info": info, "renders": results}, indent=1, sort_keys=True) + "\n")
    print(f"T-ARCH renders ({args.label or platform.machine()}): {len(results)} renders of {len(fixtures)} fixtures in "
          f"{info['seconds']} s; failed or non-finite: {len(failed)}")
    for e in failed:
        print("TARCH_RENDER_FAILED " + json.dumps(e, sort_keys=True))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
