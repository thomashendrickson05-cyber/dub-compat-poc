#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Linked CLI acceptance tests. Goldens are read-only unless --record is explicit.

--unreviewed-platform NAME (P9): exact goldens exist only for reviewed platforms (x86-64
Linux, kiss_fixed). On any other platform every independent check still runs and must
pass, the exact comparison with the reviewed x86-64 golden is reported, and the test exits
77 (CTest "skipped"), never 0: an exact result is not claimed for a platform whose goldens
have not been reviewed (AGENTS.md, P9 rule)."""
import argparse
import base64
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

SKIPPED = 77


def run(cli, command, path=None, expected=0):
    result = subprocess.run([cli, command] + ([str(path)] if path else []), capture_output=True, timeout=90)
    assert result.returncode == expected, (command, path, result.returncode, result.stdout[:3000], result.stderr[:3000])
    value = json.loads(result.stdout)
    if expected == 0 and result.stderr:
        assert json.loads(result.stderr)["ok"], result.stderr
    return value, result.stdout


def f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


def independently_check_dump(dump, document, specs, upgraded):
    controls = dump["controls"]
    assert set(controls) == {spec["name"] for spec in specs}
    for spec in specs:
        name = spec["name"]
        value = upgraded["settings"].get(name, spec["default"])
        assert controls[name] == f32(value), (name, controls[name], value)
        assert spec["min"] <= controls[name] <= spec["max"]
    assert len(dump["modulations"]) == 64 and len(dump["lfos"]) == 8 and len(dump["wavetables"]) == 3
    for i, mod in enumerate(dump["modulations"]):
        source = document["settings"]["modulations"][i] if i < len(document["settings"]["modulations"]) else {"source": "", "destination": ""}
        assert (mod["source"], mod["destination"]) == (source["source"], source["destination"])
        assert mod["amount"] == controls[f"modulation_{i + 1}_amount"]
    # Independently hash all actually loaded sample floats, including stereo.
    sample, source = dump["sample"], document["settings"]["sample"]
    assert sample["length"] == source["length"] and sample["sample_rate"] == source["sample_rate"]
    assert sample["stereo"] == ("samples_stereo" in source)
    for channel, field in [("left", "samples"), ("right", "samples_stereo" if "samples_stereo" in source else "samples")]:
        pcm = base64.b64decode(source[field], validate=True)
        ints = struct.unpack("<" + "h" * source["length"], pcm)
        data = b"".join(struct.pack("<f", f32(i * f32(1 / 32767))) for i in ints)
        assert sample[channel + "_sha256"] == hashlib.sha256(data).hexdigest()
    for index, table in enumerate(dump["wavetables"]):
        assert table["frames"] == len(table["frame_sha256"]) and 1 <= table["frames"] <= 257
        assert all(len(h) == 64 and int(h, 16) >= 0 for h in table["frame_sha256"])
        assert table["name"] == document["settings"]["wavetables"][index]["name"]
    # The simple default saw is copied in time domain then normalized to span 2.
    # This independent computation also verifies the dump hashes actual float data.
    if document["preset_name"] == "init":
        source = document["settings"]["wavetables"][0]["groups"][0]["components"][0]["keyframes"][0]["wave_data"]
        raw = base64.b64decode(source, validate=True)
        assert dump["wavetables"][0]["frame_sha256"] == [hashlib.sha256(raw).hexdigest()]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=["load", "validate", "upgrade", "tier", "linked", "render", "reproducibility"])
    parser.add_argument("cli")
    parser.add_argument("fixtures", type=Path)
    parser.add_argument("--goldens", type=Path)
    parser.add_argument("--golden-overrides", type=Path, action="append", default=[])
    parser.add_argument("--generator", type=Path)
    parser.add_argument("--record", action="store_true")
    parser.add_argument("--unreviewed-platform", default=None)
    args = parser.parse_args()
    assert not (args.record and args.golden_overrides), "recording needs an explicit destination directory"
    assert not (args.record and args.unreviewed_platform), "goldens are recorded only for reviewed platforms"
    unreviewed = args.unreviewed_platform
    def skipped(summary):
        print(f"{summary}; platform {unreviewed}: exact goldens not reviewed, reported as SKIPPED (exit 77), not passed",
              flush=True)
        sys.exit(SKIPPED)
    def golden_path(name):
        for directory in args.golden_overrides:
            if (directory / name).is_file():
                return directory / name
        return args.goldens / name
    args.cli = str(Path(args.cli).resolve())
    manifest = json.loads((args.fixtures / "manifest.json").read_text())
    if args.mode == "render":
        for test in manifest["valid"]:
            result, _ = run(args.cli, "render-check", args.fixtures / test["file"])
            assert result["finite"] and result["samples"] == 7200
        print(f"finite rendering: {len(manifest['valid'])} original fixtures passed")
        return
    if args.mode == "reproducibility":
        with tempfile.TemporaryDirectory(prefix="vcompat-fixtures-", dir=Path.cwd()) as temporary:
            subprocess.run(["python3", "-I", str(args.generator), args.cli, temporary], check=True)
            target = Path(temporary)
            expected = {p.relative_to(args.fixtures): p for p in args.fixtures.rglob("*") if p.is_file()}
            actual = {p.relative_to(target): p for p in target.rglob("*") if p.is_file()}
            assert set(expected) == set(actual)
            differing = sorted(str(path) for path in expected if expected[path].read_bytes() != actual[path].read_bytes())
            if not unreviewed:
                assert not differing, differing
        for entry in (args.fixtures / "SHA256SUMS").read_text().splitlines():
            digest, file = entry.split("  ", 1)
            assert hashlib.sha256((args.fixtures / file).read_bytes()).hexdigest() == digest
        if unreviewed:
            print("REPRODUCIBILITY_DIAGNOSTIC " + json.dumps({"files": len(expected), "differing": differing}), flush=True)
            skipped(f"fixture reproducibility: {len(expected) - len(differing)} of {len(expected)} generated files "
                    "byte-identical to the committed fixtures")
        print("fixture reproducibility: all bytes and SHA256SUMS match")
        return
    if args.mode in ("validate", "linked"):
        checks = manifest["malformed"]
        if args.mode == "linked":
            names = {"overflow", "negative_overflow", "nan", "infinity", "negative_infinity", "control_float_overflow",
                     "embedded_nan", "embedded_inf", "embedded_negative_inf", "post_upgrade_nan", "post_upgrade_four_tables"}
            checks = [t for t in checks if Path(t["file"]).stem in names]
        for test in checks:
            path = args.fixtures / test["file"]
            report, _ = run(args.cli, "dump" if args.mode == "linked" else "inspect", path, 2)
            assert not report["ok"] and report["counts"]["error"] > 0
            assert report["sha256"] == hashlib.sha256(path.read_bytes()).hexdigest()
            assert any(i["code"] == test["code"] and i["path"] == test["path"] and
                       ("stage" not in test or i["stage"] == test["stage"]) for i in report["issues"]), (test, report)
        print(f"T-VALIDATE / {args.mode}: {len(checks)} linked rejections, exact codes and paths")
        return
    if args.mode == "tier":
        for test in manifest["valid"]:
            report, _ = run(args.cli, "inspect", args.fixtures / test["file"])
            assert report["tier"] == test["tier"], (test, report)
        report, _ = run(args.cli, "inspect", args.fixtures / manifest["tier4"], 2)
        assert report["tier"] == 4
        for file, expected, codes in [("version_1_5", 4, {"upgrade.unison_renumbered", "version.provisional_rules"}),
                                       ("version_1_6", 0, {"version.v16_keys", "version.provisional_rules"}),
                                       ("tier_3", 3, {"feature.unison_octave_plus_7", "feature.v16_non_default", "feature.unknown_choice"})]:
            upgraded, _ = run(args.cli, "upgrade", args.fixtures / (file + ".vital"))
            report, _ = run(args.cli, "inspect", args.fixtures / (file + ".vital"))
            assert upgraded["settings"]["osc_1_stack_style"] == expected
            assert codes <= {i["code"] for i in report["issues"]}
            if file == "version_1_6":
                original = json.loads((args.fixtures / (file + ".vital")).read_text())
                for key in ["custom_warps", "random_values", "osc_1_spectral_morph_phase"]:
                    assert upgraded["settings"][key] == original["settings"][key]
        print("T-TIER: all four tiers, provisional conversions and warnings verified")
        return
    if args.mode == "upgrade":
        path = args.fixtures / "version_0_x.vital"
        upgraded, data = run(args.cli, "upgrade", path)
        golden = golden_path("version_0_x.upgraded.json")
        if args.record:
            golden.parent.mkdir(parents=True, exist_ok=True)
            golden.write_bytes(data)
        golden_equal = data == golden.read_bytes()
        if not unreviewed:
            assert golden_equal, "upgraded document differs from golden"
        before = json.loads(path.read_text())
        # Independently check every changed control in this legacy conversion.
        expected = dict(before["settings"])
        expected.update(osc_1_spectral_morph_amount=f32(.4), flanger_center=f32(53.69))
        expected.update({f"lfo_{i}_smooth_mode": 0.0 for i in range(8)})
        assert upgraded["settings"] == expected
        assert {k: v for k, v in upgraded.items() if k != "settings"} == {k: v for k, v in before.items() if k != "settings"}
        report, _ = run(args.cli, "inspect", path)
        assert report["upgrade_steps"] == ["upstream checks before " + version for version in ["0.7.1", "0.7.5", "0.7.6", "0.8.1", "0.9.0"]]
        render, _ = run(args.cli, "render-check", path)
        assert render["finite"] and render["samples"] == 7200 and render["peak"] > 0
        if unreviewed:
            skipped("T-UPGRADE: independently checked transformations and finite audio passed; upgraded document "
                    f"{'equals' if golden_equal else 'DIFFERS FROM'} the x86-64 golden")
        print("T-UPGRADE: exact golden, independently checked transformations, finite audio")
        return
    specs, _ = run(args.cli, "controls")
    mismatches = []
    for test in manifest["valid"]:
        path = args.fixtures / test["file"]
        original_bytes = path.read_bytes()
        document = json.loads(original_bytes)
        upgraded, _ = run(args.cli, "upgrade", path)
        original, _ = run(args.cli, "original", path)
        assert original == document and path.read_bytes() == original_bytes
        dump, data = run(args.cli, "dump", path)
        independently_check_dump(dump, document, specs, upgraded)
        golden = golden_path(path.stem + ".state.json")
        if args.record:
            golden.parent.mkdir(parents=True, exist_ok=True)
            golden.write_bytes(data)
        if data != golden.read_bytes():
            artifact = Path.cwd() / "actual-states" / path.with_suffix(".state.json").name
            artifact.parent.mkdir(parents=True, exist_ok=True)
            artifact.write_bytes(data)
            _, raw = run(args.cli, "dump-waves", path)
            artifact.with_suffix(".raw.json").write_bytes(raw)
            waves = json.loads(raw)
            maximum = 0.0
            for table in waves["wavetables"]:
                for samples, digest in zip(table["frame_data"], table["frame_sha256"]):
                    assert len(samples) == 2048 and all(math.isfinite(v) for v in samples)
                    assert hashlib.sha256(struct.pack("<2048f", *samples)).hexdigest() == digest
                    maximum = max(maximum, max(map(abs, samples)))
            expected = json.loads(golden.read_bytes())
            changed = {key: value for key, value in dump.items() if value != expected.get(key)}
            # Compact, independently hash-checked test evidence is available in
            # job logs as well as artifacts. Never accept/update a golden here.
            print("GOLDEN_DIAGNOSTIC " + json.dumps({"fixture": path.stem,
                  "state_sha256": hashlib.sha256(data).hexdigest(), "changed_fields": changed,
                  "raw_frame_hashes_verified": True, "max_abs_wave": maximum}, separators=(",", ":")), flush=True)
            mismatches.append(test["file"])
        render, _ = run(args.cli, "render-check", path)
        assert render["finite"] and render["samples"] == 7200
        assert math.isfinite(render["peak"]) and math.isfinite(render["rms"])
        if path.stem == "normalize":
            assert upgraded["settings"]["oversampling"] == 3 and upgraded["settings"]["osc_1_unison_voices"] == 2
            assert upgraded["settings"]["osc_1_level"] == 0
            report, _ = run(args.cli, "inspect", path)
            assert {"control.clamped", "control.indexed_snapped"} <= {i["code"] for i in report["issues"]}
    if unreviewed:
        skipped(f"T-LOAD: independent controls/sample hashes and finite renders passed for {len(manifest['valid'])} "
                f"fixtures; {len(manifest['valid']) - len(mismatches)} of {len(manifest['valid'])} engine states equal "
                f"the x86-64 golden (differing: {', '.join(mismatches) or 'none'})")
    assert not mismatches, (mismatches, "engine states differ from golden; actual-states contains diagnostics")
    print(f"T-LOAD: {len(manifest['valid'])} exact state goldens, independent controls/sample hashes, finite renders")


if __name__ == "__main__":
    main()
