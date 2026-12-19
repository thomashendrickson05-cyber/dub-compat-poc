#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Exercise safe boundaries and reported compatibility decisions through the CLI."""
import copy
import base64
import json
from pathlib import Path
import subprocess
import sys
import tempfile

cli, fixture = str(Path(sys.argv[1]).resolve()), Path(sys.argv[2])
base = json.loads(fixture.read_text())
checks = 0
with tempfile.TemporaryDirectory(prefix="vcompat-boundaries-", dir=Path.cwd()) as directory:
    def call(document, command="inspect", code=None, path=None, warning=None, tier=None):
        global checks
        file = Path(directory) / "preset.vital"
        data = json.dumps(document).encode()
        file.write_bytes(data)
        result = subprocess.run([cli, command, str(file)], capture_output=True, timeout=90)
        assert result.returncode == (2 if code else 0), (result.returncode, result.stdout[:2000], result.stderr[:2000])
        output = json.loads(result.stdout)
        report = output if command == "inspect" or code else json.loads(result.stderr)
        if code:
            assert any(i["code"] == code and (path is None or i["path"] == path) for i in report["issues"]), report
        if warning:
            assert any(i["code"] == warning and i["severity"] == "warning" for i in report["issues"]), report
        if tier: assert report["tier"] == tier
        assert file.read_bytes() == data
        checks += 1
        return output, report

    tiny = {"synth_version": "1.0.6", "settings": {}}
    call(tiny, "dump", warning="sample.missing")
    d = copy.deepcopy(base)
    d["settings"].update(custom_unknown={"preserve": True})
    upgraded, report = call(d, "upgrade")
    assert upgraded["settings"]["custom_unknown"] == {"preserve": True}
    assert any(i["code"] == "settings.unknown_key" and i["severity"] == "info" for i in report["issues"])
    for version in ["1.1.0", "1.7.0"]:
        d = copy.deepcopy(base); d["synth_version"] = version
        call(d, warning="version.unknown_1x", tier=3)
    d = copy.deepcopy(base); d["synth_version"] = "1.0.7"
    _, report = call(d, tier=1)
    assert any(i["code"] == "version.newer_patch" for i in report["issues"])
    for style, expected in [(4, 3), (5, 4), (11, 10), (12, 0), (13, 0), (-1, 0), (4.5, 0)]:
        d = copy.deepcopy(base); d["synth_version"] = "1.5.0"; d["settings"]["osc_1_stack_style"] = style
        output, report = call(d, "upgrade")
        assert output["settings"]["osc_1_stack_style"] == expected
        assert report["tier"] == (2 if style in [5, 11] else 3)
    d = copy.deepcopy(base); d["synth_version"] = "1.5.0"; d["settings"]["osc_1_spectral_morph_type"] = 100.5
    output, _ = call(d, "upgrade", warning="feature.unknown_choice", tier=3)
    assert output["settings"]["osc_1_spectral_morph_type"] == 0
    for field in ["source", "destination"]:
        d = copy.deepcopy(base); d["synth_version"] = "1.5.0"
        d["settings"]["modulations"] = [{"source": "lfo_1", "destination": "osc_1_level", field: "post_version_feature"}]
        output, _ = call(d, "dump", warning="modulation.unknown_" + field, tier=3)
        assert output["modulations"][0]["source"] == output["modulations"][0]["destination"] == ""
    d = copy.deepcopy(base); d["settings"].update(filter_1_model=5.0, filter_1_style=2.0)
    call(d, "dump", warning="feature.formant_vocal_tract_stub")
    d = copy.deepcopy(base); d["settings"]["modulations"] = [{"source": "lfo_1", "destination": ""}]
    _, report = call(d, "dump")
    assert any(i["code"] == "modulation.half_empty" for i in report["issues"])
    # A legacy upgrader reads missing historical controls: catch its exception.
    call({"synth_version": "0.2.0", "settings": {}}, code="upgrade.failed")
    # Validate a legacy alias even if both names are present (the upgrader replaces it).
    d = copy.deepcopy(base); d["synth_version"] = "0.2.0"; d["settings"]["wave_tables"] = [{}] * 4
    call(d, code="wavetables.too_many", path="/settings/wave_tables")
    # Verify the upstream mono-sample cap against an actually constructed engine,
    # including its warning and preservation of the original input file.
    d = copy.deepcopy(base)
    length = 1764001
    d["settings"]["sample"] = {"name": "Original generated long silence", "length": length,
                                "sample_rate": 48000,
                                "samples": base64.b64encode(bytes(length * 2)).decode()}
    _, report = call(d, warning="sample.mono_truncated")
    assert any(i["code"] == "sample.mono_truncated" and i["path"] == "/settings/sample/length"
               and i["stage"] == "validate_upgraded" for i in report["issues"])
    output, _ = call(d, "dump", warning="sample.mono_truncated")
    assert output["sample"]["length"] == 1764000
    assert d["settings"]["sample"]["length"] == length

    # Byte cap in the linked file-reading CLI, using a sparse 64 MiB + 1 file.
    file = Path(directory) / "oversize.vital"
    with file.open("wb") as stream: stream.truncate(64 * 1024 * 1024 + 1)
    result = subprocess.run([cli, "inspect", str(file)], capture_output=True, timeout=30)
    assert result.returncode == 2 and json.loads(result.stdout)["issues"][0]["code"] == "file.too_large"
    checks += 1
print(f"boundary decisions: {checks} linked cases passed")
