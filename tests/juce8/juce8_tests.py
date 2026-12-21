#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""T-JUCE8 render comparison (handoff R6 and test catalog 5.1; milestone P7).

The pass rule: "The run renders output bit-identical to compat-render built without JUCE
(same flags)." compat-render comes from the same build tree, so it is compiled with the same
flags and links the same compatibility-library objects, but no JUCE (checked by
tools/scripts/audit_juce8.py). juce8_coexistence renders through a juce::AudioProcessor
whose processBlock (juce::ScopedNoDenormals, juce::MidiBuffer) drives vcompat::EngineHost and
writes the WAV with juce::WavAudioFormat; MIDI files are read with juce::MidiFile. The audio
data of the two WAV files is compared byte for byte; the RIFF chunks are walked here, not
by either renderer.

  1. fx_chain.vital (the case the catalog names) with compat-render's default timing
     (3 s notes, 2 s tail), at block sizes 128, 300 and 1, and at 44.1 kHz.
  2. Every valid fixture in tests/fixtures/manifest.json (1 s notes, 0.5 s tail).
  3. The scripted T-MIDI Standard MIDI File (every mapped message type) through fx_chain and
     mod_matrix at block sizes 300 and 128: compat-render's own SMF reader versus juce::MidiFile.

Both renderers run with --deterministic (P6 seed control), so presets with random phase
are comparable too.

usage: juce8_tests.py COMPAT_RENDER JUCE8_COEXISTENCE FIXTURE_DIR WORK_DIR
"""
import hashlib
import json
import math
import struct
import subprocess
import sys
from array import array
from pathlib import Path

failures = []
# The chord juce8_coexistence plays, as MIDI numbers: compat-render's note names follow upstream
# Tuning::noteToMidiKey, where "Bb3" is 46, not 58 (documented in compat-render --help).
CHORD = "48,51,55,58"


def check(cond, msg):
    if not cond:
        failures.append(msg)
        print("FAIL:", msg)


def run(args):
    p = subprocess.run([str(a) for a in args], capture_output=True, text=True)
    return p


def wav_info(path):
    """Walks the RIFF chunks; accepts plain or extensible IEEE float (JUCE may write either)."""
    b = Path(path).read_bytes()
    assert b[0:4] == b"RIFF" and b[8:12] == b"WAVE", f"{path}: not RIFF/WAVE"
    pos, fmt, data = 12, None, None
    while pos + 8 <= len(b):
        cid, size = b[pos:pos + 4], struct.unpack_from("<I", b, pos + 4)[0]
        body = b[pos + 8:pos + 8 + size]
        assert len(body) == size, f"{path}: truncated {cid!r} chunk"
        if cid == b"fmt ":
            fmt = body
        elif cid == b"data":
            data = body
        pos += 8 + size + (size & 1)
    assert fmt is not None and data is not None, f"{path}: missing fmt or data chunk"
    tag, channels, rate, _, align, bits = struct.unpack_from("<HHIIHH", fmt, 0)
    if tag == 0xFFFE:  # WAVE_FORMAT_EXTENSIBLE: sub-format GUID starts with the real tag
        tag = struct.unpack_from("<H", fmt, 24)[0]
    assert tag == 3 and bits == 32 and align == 4 * channels, f"{path}: not 32-bit IEEE float ({tag}, {bits} bits)"
    samples = array("f")
    samples.frombytes(data)
    if sys.byteorder != "little":
        samples.byteswap()
    finite = all(math.isfinite(x) for x in samples)
    peak = max((abs(x) for x in samples if math.isfinite(x)), default=0.0)
    return {"channels": channels, "rate": rate, "frames": len(samples) // channels, "finite": finite, "peak": peak,
            "sha256": hashlib.sha256(data).hexdigest(), "data": data}


def first_difference(a, b):
    n = min(len(a), len(b)) // 4
    fa, fb = array("f"), array("f")
    fa.frombytes(a[:n * 4])
    fb.frombytes(b[:n * 4])
    for i in range(n):
        if struct.pack("<f", fa[i]) != struct.pack("<f", fb[i]):
            return f"first difference at sample {i} (frame {i // 2}): {fa[i]!r} vs {fb[i]!r}"
    return "lengths differ" if len(a) != len(b) else "none"


def compare(label, cli, juce, preset, work, compat_extra, juce_extra, expect_sound=True):
    stem = label.replace(" ", "_").replace("/", "_")
    cwav, crep, jwav = work / f"{stem}_compat.wav", work / f"{stem}_compat.json", work / f"{stem}_juce8.wav"
    allow = [] if expect_sound else ["--allow-silence"]
    pc = run([cli, "--preset", preset, "--out", cwav, "--report", crep, "--deterministic"] + allow + compat_extra)
    check(pc.returncode == 0, f"{label}: compat-render exit {pc.returncode}: {pc.stderr.strip()[-300:]}")
    if pc.returncode:
        return None
    frames = json.loads(crep.read_text())["render"]["frames"]
    extra = [str(a).replace("{frames}", str(frames)) for a in juce_extra]
    pj = run([juce, "render", "--preset", preset, "--out", jwav, "--deterministic"] + extra)
    check(pj.returncode == 0, f"{label}: juce8_coexistence exit {pj.returncode}: {(pj.stdout + pj.stderr).strip()[-400:]}")
    if pj.returncode:
        return None
    c, j = wav_info(cwav), wav_info(jwav)
    same = c["data"] == j["data"]
    check(c["channels"] == j["channels"] == 2, f"{label}: channels {c['channels']} / {j['channels']}")
    check(c["rate"] == j["rate"], f"{label}: rate {c['rate']} / {j['rate']}")
    check(c["frames"] == j["frames"] == frames, f"{label}: frames {c['frames']} / {j['frames']} / report {frames}")
    check(c["finite"] and j["finite"], f"{label}: non-finite output")
    if expect_sound:
        check(c["peak"] > 1e-3, f"{label}: silent (peak {c['peak']})")
    check(same, f"{label}: JUCE 8 render is not bit-identical to compat-render ({first_difference(c['data'], j['data'])})")
    summary = pj.stdout.strip().splitlines()[-1] if pj.stdout.strip() else ""
    print(f"T-JUCE8 {label}: {c['frames']} frames at {c['rate']} Hz, peak {c['peak']:.4f}, data SHA-256 "
          f"{c['sha256'][:16]} (compat-render) {j['sha256'][:16]} (JUCE 8), bit-identical {same}")
    print(f"    {summary}")
    return same


def tmidi_smf(path):
    # The same scripted stream as the T-MIDI real-engine test and the REF-A null test.
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "render"))
    import render_tests  # noqa: E402  (tests/render/render_tests.py; -I keeps the script dir off sys.path)
    events = render_tests.tmidi_events()
    render_tests.write_smf(path, events, ppq=render_tests.TMIDI_PPQ)
    return len(events)


def main():
    if len(sys.argv) != 5:
        print(__doc__)
        return 2
    cli, juce, fixtures, work = (Path(a) for a in sys.argv[1:])
    work.mkdir(parents=True, exist_ok=True)
    results = []

    fx = fixtures / "fx_chain.vital"
    for block in (128, 300, 1):
        results.append(compare(f"fx_chain block {block}", cli, juce, fx, work,
                               ["--notes", CHORD, "--block", block], ["--block", block]))
    results.append(compare("fx_chain 44.1 kHz block 300", cli, juce, fx, work,
                           ["--notes", CHORD, "--rate", 44100, "--block", 300], ["--rate", 44100, "--block", 300]))

    manifest = json.loads((fixtures / "manifest.json").read_text())
    for entry in manifest["valid"]:
        name = entry["file"]
        results.append(compare(Path(name).stem, cli, juce, fixtures / name, work,
                               ["--notes", CHORD, "--length", 1.0, "--tail", 0.5], ["--length", 1.0, "--tail", 0.5]))

    smf = work / "t_midi.mid"
    count = tmidi_smf(smf)
    print(f"T-MIDI SMF: {count} events, written by tests/render/render_tests.py helpers")
    for name in ("fx_chain.vital", "mod_matrix.vital"):
        for block in (300, 128):
            results.append(compare(f"{Path(name).stem} MIDI file block {block}", cli, juce, fixtures / name, work,
                                   ["--midi", smf, "--tail", 1.0, "--block", block],
                                   ["--midi", smf, "--frames", "{frames}", "--block", block]))

    identical = sum(1 for r in results if r)
    print(f"T-JUCE8 render comparison: {identical} of {len(results)} renders bit-identical to compat-render")
    check(identical == len(results), "not every render is bit-identical")
    if failures:
        print(f"{len(failures)} failure(s)")
        return 1
    print("all T-JUCE8 render checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
