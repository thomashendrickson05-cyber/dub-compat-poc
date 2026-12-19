#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Diagnose an exact golden mismatch without changing or accepting a golden."""
import hashlib
import json
import math
import platform
from pathlib import Path
import struct
import subprocess
import sys

old_cli, new_cli, fixture, expected = map(Path, sys.argv[1:5])


def capture(cli):
    p = subprocess.run([str(cli.resolve()), "dump-waves", str(fixture.resolve())],
                       capture_output=True, check=True, timeout=90)
    value = json.loads(p.stdout)
    for table in value["wavetables"]:
        for samples, digest in zip(table["frame_data"], table["frame_sha256"]):
            assert all(math.isfinite(v) for v in samples)
            assert hashlib.sha256(struct.pack("<2048f", *samples)).hexdigest() == digest
    return value


old, new = capture(old_cli), capture(new_cli)
assert new == capture(new_cli), "current engine dump changed on immediate repetition"
golden = json.loads(expected.read_text())
cpu = {}
if Path("/proc/cpuinfo").exists():
    for line in Path("/proc/cpuinfo").read_text().split("\n\n")[0].splitlines():
        if ":" in line:
            key, value = line.split(":", 1)
            if key.strip() in ["vendor_id", "model name", "flags"]:
                cpu[key.strip()] = value.strip()
diffs = []
for a, b in zip(old["wavetables"], new["wavetables"]):
    assert len(a["frame_data"]) == len(b["frame_data"])
    for fa, fb in zip(a["frame_data"], b["frame_data"]):
        diffs.extend(x - y for x, y in zip(fa, fb))
for value in [old, new]:
    for table in value["wavetables"]:
        table.pop("frame_data")
summary = {"libc": platform.libc_ver(), "cpu": cpu,
           "old_matches_expected": old == golden, "new_matches_expected": new == golden,
           "old_equals_new": old == new,
           "differing_top_level_fields": [k for k in old if old[k] != new[k]],
           "samples_compared": len(diffs), "changed_samples": sum(v != 0 for v in diffs),
           "max_absolute_delta": max(map(abs, diffs)),
           "rms_delta": math.sqrt(sum(v * v for v in diffs) / len(diffs)),
           "old_wavetables": old["wavetables"], "new_wavetables": new["wavetables"]}
Path("runtime-comparison.json").write_text(json.dumps(summary, indent=2) + "\n")
print("RUNTIME_COMPARISON " + json.dumps(summary, separators=(",", ":")), flush=True)
