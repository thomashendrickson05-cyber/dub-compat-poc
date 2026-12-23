#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Generate the T-FUZZ seed inputs and dictionary from the project's own fixtures.

Usage: make_seeds.py VCOMPAT_PRESET_CLI OUT_DIR
Writes OUT_DIR/fuzz_preset/seed_*, OUT_DIR/fuzz_base64_lfo/seed_* and
OUT_DIR/preset.dict. Everything is derived from tests/fixtures (original,
project-generated presets) and the engine's control names; no external data.
"""
import base64, hashlib, json, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures"


def write(directory, data):
    directory.mkdir(parents=True, exist_ok=True)
    name = "seed_" + hashlib.sha1(data).hexdigest()
    (directory / name).write_bytes(data)


def main():
    cli, out = sys.argv[1], Path(sys.argv[2])
    preset_dir, lfo_dir = out / "fuzz_preset", out / "fuzz_base64_lfo"
    manifest = json.loads((FIXTURES / "manifest.json").read_text())
    docs = [json.loads((FIXTURES / t["file"]).read_bytes()) for t in manifest["valid"]]

    # fuzz_preset: small documents that reach every stage quickly (the full
    # fixtures are passed to the fuzzer as a second, read-only seed directory).
    minimal = {"synth_version": "1.0.6", "settings": {}}
    write(preset_dir, json.dumps(minimal).encode())
    for version in ("0.9.0", "0.7.5", "1.0.0", "1.5.5", "1.6.0"):
        write(preset_dir, json.dumps({"synth_version": version, "settings": {"osc_1_on": 1.0}}).encode())
    for doc in docs:
        settings = doc["settings"]
        small = {"synth_version": doc.get("synth_version", "1.0.6"), "settings": {}}
        for key in ("lfos", "modulations"):
            if key in settings:
                small["settings"][key] = settings[key]
        for key, value in settings.items():
            if isinstance(value, (int, float)) and value != 0:
                small["settings"][key] = value
        write(preset_dir, json.dumps(small, separators=(",", ":")).encode())
        if "sample" in settings:
            write(preset_dir, json.dumps({"synth_version": "1.0.6", "settings": {"sample": settings["sample"]}}).encode())
        for table in settings.get("wavetables", [])[:1]:
            write(preset_dir, json.dumps({"synth_version": "1.0.6", "settings": {"wavetables": [table]}},
                                         separators=(",", ":")).encode())

    # fuzz_base64_lfo: every distinct LFO object, plus short canonical Base64 strings.
    seen = set()
    for doc in docs:
        for lfo in doc["settings"].get("lfos", []):
            data = json.dumps(lfo, separators=(",", ":")).encode()
            if data not in seen:
                seen.add(data)
                write(lfo_dir, data)
    for raw in (b"", b"f", b"fo", b"foo", bytes(range(16)), bytes(8 * [0, 0, 128, 63])):
        write(lfo_dir, base64.b64encode(raw))

    # Dictionary: JSON punctuation, key names, control names, Base64 padding.
    tokens = {'"', ":", ",", "{", "}", "[", "]", "true", "false", "null", "-1", "0", "1", "1e308", "-0",
              "=", "==", "\\u0000", '"settings"', '"synth_version"', '"1.0.6"'}
    def keys(value):
        if isinstance(value, dict):
            for k, v in value.items():
                tokens.add(json.dumps(k))
                keys(v)
        elif isinstance(value, list):
            for v in value:
                keys(v)
    for doc in docs:
        keys(doc)
    for control in json.loads(subprocess.run([cli, "controls"], capture_output=True, check=True).stdout):
        tokens.add(json.dumps(control["name"]))
    lines = []
    for token in sorted(tokens):
        escaped = token.replace("\\", "\\\\").replace('"', '\\"')
        lines.append(f'"{escaped}"')
    (out / "preset.dict").write_text("\n".join(lines) + "\n")
    print(f"seeds: {len(list(preset_dir.iterdir()))} fuzz_preset, {len(list(lfo_dir.iterdir()))} fuzz_base64_lfo; "
          f"dictionary: {len(lines)} tokens")


if __name__ == "__main__":
    main()
