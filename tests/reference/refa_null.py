#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""REF-A null test (minimum P4 subset of the specification's T-MIDI real-engine row).

Renders the same preset and the same events with compat-render (built with
VCOMPAT_FFT=kiss_upstream) and with ref-render (REF-A: upstream Vital 1.0.6's own
SynthBase / LoadSave / MidiManager / plug-in block loop, see reference/README.md), then
subtracts the two float WAVs sample by sample.

Pass rule (specification 4.13, tier 1, same FFT): residual peak <= -90 dBFS;
bit-identical is expected on the same machine and build flags. Frame counts must match.

Cases: the scripted T-MIDI file (every mapped message type; tests/render/render_tests.py)
at host blocks 300, 128 and 1, and a held chord, on fixtures that contain no random
elements. Presets that use random phase or random modulation are NOT compared here:
their output depends on the process-wide random seed counter, whose control is
milestone P6 (deterministic rendering). That is the documented scope limit of this test.

usage: refa_null.py COMPAT_RENDER REF_RENDER FIXTURE_DIR WORK_DIR
"""
import json
import math
import struct
import subprocess
import sys
from array import array
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "render"))
import render_tests  # noqa: E402  (same repository: the shared T-MIDI script and SMF writer)

LIMIT_DBFS = -90.0
FIXTURES = ["osc_basic.vital", "osc_three_unison.vital"]


def samples(path):
    b = Path(path).read_bytes()
    pos = 12
    while pos + 8 <= len(b):
        cid, size = b[pos:pos + 4], struct.unpack_from("<I", b, pos + 4)[0]
        if cid == b"fmt ":
            tag, channels, rate = struct.unpack_from("<HHI", b, pos + 8)
            assert tag == 3 and channels == 2, path
        if cid == b"data":
            a = array("f")
            a.frombytes(b[pos + 8:pos + 8 + size])
            return a, rate
        pos += 8 + size + (size & 1)
    raise ValueError(f"{path}: no data chunk")


def main():
    if len(sys.argv) != 5:
        print(__doc__)
        return 2
    compat, ref, fixtures, work = (Path(a) for a in sys.argv[1:])
    work.mkdir(parents=True, exist_ok=True)
    probe = subprocess.run([str(compat), "--preset", str(fixtures / "osc_basic.vital"), "--out", str(work / "probe.wav"),
                            "--length", "0.01", "--tail", "0", "--report", str(work / "probe.json")], capture_output=True)
    if probe.returncode != 0:
        print("compat-render probe failed")
        return 1
    report = json.loads((work / "probe.json").read_text())
    if report["fft_backend"] != "kiss_upstream":
        print(f"compat-render uses FFT {report['fft_backend']}; REF-A parity needs a kiss_upstream build")
        return 1

    mid = work / "t_midi.mid"
    render_tests.write_smf(mid, render_tests.tmidi_events(), ppq=render_tests.TMIDI_PPQ)
    cases = []
    for fixture in FIXTURES:
        for block in (300, 128, 1):
            cases.append((fixture, f"T-MIDI file, block {block}", ["--midi", str(mid), "--tail", "1.0", "--block", str(block)]))
        cases.append((fixture, "chord C3 Eb3 G3 Bb3, block 256", ["--notes", "48,51,55,58", "--length", "1.0",
                                                                    "--tail", "0.5", "--block", "256"]))
    failures = 0
    for index, (fixture, label, args) in enumerate(cases):
        stem = f"{index:02d}_{Path(fixture).stem}"
        a_path, b_path = work / f"{stem}_compat.wav", work / f"{stem}_ref.wav"
        common = ["--preset", str(fixtures / fixture), "--rate", "48000", "--bpm", "120"] + args
        pa = subprocess.run([str(compat), "--out", str(a_path)] + common, capture_output=True, text=True)
        pb = subprocess.run([str(ref), "--out", str(b_path)] + common, capture_output=True, text=True)
        if pa.returncode or pb.returncode:
            failures += 1
            print(f"FAIL {fixture} {label}: exits compat={pa.returncode} ref={pb.returncode}\n{pa.stderr}{pb.stderr}")
            continue
        a, ra = samples(a_path)
        b, rb = samples(b_path)
        peak = max(max(abs(x) for x in a), 1e-30)
        residual = max((abs(x - y) for x, y in zip(a, b)), default=0.0) if len(a) == len(b) else float("inf")
        identical = len(a) == len(b) and a.tobytes() == b.tobytes()
        db = 20 * math.log10(residual) if 0 < residual < float("inf") else (-math.inf if residual == 0 else math.inf)
        ok = ra == rb and len(a) == len(b) and db <= LIMIT_DBFS
        failures += 0 if ok else 1
        print(f"{'PASS' if ok else 'FAIL'} {fixture:24s} {label:32s} frames={len(a) // 2}/{len(b) // 2} "
              f"peak={20 * math.log10(peak):+.1f} dBFS residual={'-inf' if db == -math.inf else f'{db:.1f}'} dBFS "
              f"bit_identical={identical}")
    print(f"REF-A null test: {len(cases) - failures}/{len(cases)} cases within {LIMIT_DBFS} dBFS")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
