#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""compat-render end-to-end tests (P4, P6).

  fixtures  render every valid fixture; independently parse each WAV (RIFF/fmt/fact/data,
            IEEE float32, stereo, rate, exact frame count), check finite, non-silent,
            report consistency and zero process allocations after warm-up; plus other
            rates and block sizes for one fixture
  cli       argument validation, P6 options (--deterministic, --seed-base, --repeat,
            --export) and their failure paths, FFT check, import rejection, silence and
            level detection, missing files, export round trip through the CLI
  midi      T-MIDI real-engine half: a scripted Standard MIDI File with every mapped
            message type rendered through the real engine; adapter counters, delivery,
            frame count, finite and non-silent output
  det       T-DET (P6): every valid fixture rendered twice in fresh processes and twice in
            one process with --deterministic (--repeat 2); SHA-256 of the WAV data chunk
            must match in both cases (hashed here, independently of the renderer's report);
            negative controls (no --deterministic in one process, other seed base)

usage: render_tests.py MODE COMPAT_RENDER VCOMPAT_PRESET FIXTURE_DIR WORK_DIR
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


def check(cond, msg):
    if not cond:
        failures.append(msg)
        print("FAIL:", msg)


def run(cli, args, expect=None):
    p = subprocess.run([str(cli)] + [str(a) for a in args], capture_output=True, text=True)
    if expect is not None:
        check(p.returncode == expect, f"{args}: exit {p.returncode}, expected {expect}; stderr: {p.stderr.strip()[-300:]}")
    return p


def read_wav(path):
    """Independent strict parser for the float32 WAV layout (not the C++ inspector)."""
    b = Path(path).read_bytes()
    assert b[0:4] == b"RIFF" and b[8:12] == b"WAVE", "not RIFF/WAVE"
    assert struct.unpack_from("<I", b, 4)[0] == len(b) - 8, "RIFF size"
    pos, fmt, frames_fact, data = 12, None, None, None
    while pos + 8 <= len(b):
        cid, size = b[pos:pos + 4], struct.unpack_from("<I", b, pos + 4)[0]
        body = b[pos + 8:pos + 8 + size]
        assert len(body) == size, "truncated chunk"
        if cid == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", body, 0)
        elif cid == b"fact":
            frames_fact = struct.unpack_from("<I", body, 0)[0]
        elif cid == b"data":
            data = body
        pos += 8 + size + (size & 1)
    tag, channels, rate, byte_rate, align, bits = fmt
    assert tag == 3 and bits == 32, "not IEEE float32"
    assert align == 4 * channels and byte_rate == align * rate, "inconsistent fmt"
    samples = array("f")
    samples.frombytes(data)
    if sys.byteorder != "little":
        samples.byteswap()
    frames = len(samples) // channels
    assert frames_fact == frames, "fact frame count"
    return {"channels": channels, "rate": rate, "frames": frames, "samples": samples}


def stats(samples):
    finite = all(math.isfinite(x) for x in samples)
    peak = max((abs(x) for x in samples if math.isfinite(x)), default=0.0)
    return finite, peak


def mode_fixtures(cli, preset_cli, fixtures, work):
    manifest = json.loads((fixtures / "manifest.json").read_text())
    rows = []
    for entry in manifest["valid"]:
        name = entry["file"]
        stem = Path(name).stem
        wav, rep = work / f"{stem}.wav", work / f"{stem}.json"
        p = run(cli, ["--preset", fixtures / name, "--out", wav, "--report", rep, "--notes", "C3,Eb3,G3,Bb3",
                      "--length", "1.0", "--tail", "0.5"], 0)
        if p.returncode != 0:
            continue
        w = read_wav(wav)
        r = json.loads(rep.read_text())
        check(w["channels"] == 2 and w["rate"] == 48000, f"{name}: format {w['channels']} ch {w['rate']} Hz")
        check(w["frames"] == 48000 + 24000, f"{name}: frames {w['frames']}")
        finite, peak = stats(w["samples"])
        check(finite, f"{name}: non-finite samples")
        check(peak > 1e-3, f"{name}: silent (peak {peak})")
        check(abs(peak - r["render"]["peak"]) <= 1e-7 * max(1.0, peak), f"{name}: report peak {r['render']['peak']} vs WAV {peak}")
        check(r["render"]["frames"] == w["frames"] and r["render"]["normalized"] is False, f"{name}: report render fields")
        check(r["fft_backend"] in ("kiss_fixed", "kiss_upstream", "vdsp"), f"{name}: fft backend")
        check(r["import"]["ok"] is True and r["load_status"] == "built", f"{name}: import report")
        check(r["import"]["tier"] == entry["tier"], f"{name}: tier {r['import']['tier']} expected {entry['tier']}")
        a = r["allocations"]
        check(a["counting"] in ("malloc", "operator_new", "none"), f"{name}: counting mode {a['counting']}")
        if a["counting"] == "none":
            print(f"{name}: allocations not measured (counting mode none, TSan build)")
        else:
            check(a["in_process_after_warmup"]["allocations"] == 0 and a["in_process_after_warmup"]["frees"] == 0,
                  f"{name}: process allocations after warm-up {a['in_process_after_warmup']}")
        check(r["midi"]["events_delivered"] == 8 and r["midi"]["adapter"]["note_on"] == 4 and
              r["midi"]["adapter"]["note_off"] == 4, f"{name}: MIDI delivery {r['midi']}")
        if entry["tier"] >= 2:
            check(any("fidelity tier" in w_ for w_ in r["warnings"]), f"{name}: tier warning missing")
        rows.append((name, w["frames"], peak, r["render"]["rms"], r["render"]["realtime_factor"],
                     a["in_process_total"]["allocations"]))
    for row in rows:
        print("render %-28s frames=%d peak=%.4f rms=%.4f realtime=x%.1f process_allocs=%d" % row)
    check(len(rows) == len(manifest["valid"]), f"rendered {len(rows)} of {len(manifest['valid'])} fixtures")

    # Pitch: MIDI 69 must sound at 440 Hz (standard tuning, upstream default) at two rates.
    for rate in (48000, 44100):
        wav = work / f"pitch_{rate}.wav"
        if run(cli, ["--preset", fixtures / "osc_basic.vital", "--out", wav, "--notes", "69", "--rate", rate,
                     "--length", "0.5", "--tail", "0"], 0).returncode:
            continue
        w = read_wav(wav)
        left = list(w["samples"][0::2])[rate // 10: rate // 10 + 4096]
        mean = sum(left) / len(left)
        left = [x - mean for x in left]
        expected = rate / 440.0

        def ac(lag):
            return sum(left[i] * left[i + lag] for i in range(len(left) - lag))
        lags = range(int(expected) - 6, int(expected) + 7)
        values = {lag: ac(lag) for lag in range(lags.start - 1, lags.stop + 1)}
        best = max(lags, key=lambda lag: values[lag])
        a, b, c = values[best - 1], values[best], values[best + 1]
        period = best + 0.5 * (a - c) / (a - 2 * b + c)  # parabolic refinement
        hz = rate / period
        print(f"pitch: MIDI 69 at {rate} Hz -> {hz:.2f} Hz")
        check(abs(hz - 440.0) < 0.5, f"pitch at {rate} Hz: {hz:.3f} Hz, expected 440")

    # Other rates and block sizes: exact frame counts, finite, non-silent.
    for rate, block, length, tail in [(44100, 1, 0.05, 0.05), (44100, 300, 0.5, 0.25), (96000, 64, 0.5, 0.25),
                                      (48000, 4096, 0.5, 0.25), (22050, 129, 0.5, 0.0)]:
        wav = work / f"rate_{rate}_{block}.wav"
        p = run(cli, ["--preset", fixtures / "fx_chain.vital", "--out", wav, "--rate", rate, "--block", block,
                      "--length", length, "--tail", tail], 0)
        if p.returncode:
            continue
        w = read_wav(wav)
        expected = int(length * rate) + int(tail * rate)
        check(w["rate"] == rate and w["frames"] == expected, f"rate {rate} block {block}: {w['rate']} Hz {w['frames']} frames, expected {expected}")
        finite, peak = stats(w["samples"])
        check(finite and peak > 1e-4, f"rate {rate} block {block}: finite={finite} peak={peak}")


def mode_cli(cli, preset_cli, fixtures, work):
    init = fixtures / "init.vital"
    out = work / "cli.wav"
    run(cli, [], 4)
    run(cli, ["--preset", init], 4)
    run(cli, ["--preset", init, "--out", out, "--bogus"], 4)
    run(cli, ["--preset", init, "--out", out, "--rate"], 4)
    # P6 options: valid forms run; malformed values and invalid combinations are refused.
    short = ["--length", "0.1", "--tail", "0"]
    run(cli, ["--preset", init, "--out", out, "--deterministic"] + short, 0)
    run(cli, ["--preset", init, "--out", out, "--deterministic", "--seed-base", "2147483647"] + short, 0)
    run(cli, ["--preset", init, "--out", out, "--deterministic", "--repeat", "2"] + short, 0)
    # init has random oscillator phase on by default, so without --deterministic a second build in
    # the same process differs; the renderer must report that, not hide it.
    run(cli, ["--preset", init, "--out", out, "--repeat", "2"] + short, 4)
    p = run(cli, ["--preset", init, "--out", out, "--seed-base", "0"] + short, 4)
    check("--seed-base needs --deterministic" in p.stderr, "--seed-base without --deterministic message")
    for extra in (["--seed-base", "-1"], ["--seed-base", "2147483648"], ["--seed-base", "1.5"], ["--seed-base", "x"],
                  ["--seed-base", ""], ["--seed-base", "99999999999"], ["--repeat", "0"], ["--repeat", "17"],
                  ["--repeat", "2x"], ["--deterministic", "--deterministic"], ["--repeat", "2", "--repeat", "3"]):
        run(cli, ["--preset", init, "--out", out, "--deterministic"] + extra, 4)
    exported = work / "cli_export.vital"
    for conflict in (["--out", out], ["--notes", "C3"], ["--midi", work / "none.mid"], ["--block", "64"], ["--bpm", "90"],
                     ["--length", "1"], ["--tail", "1"], ["--velocity", "0.5"], ["--release-velocity", "0.5"],
                     ["--channel", "2"], ["--allow-silence"], ["--max-peak-dbfs", "0"], ["--repeat", "2"]):
        p = run(cli, ["--preset", init, "--export", exported] + conflict, 4)
        check("cannot be combined with --export" in p.stderr, f"--export with {conflict[0]}: message")
    run(cli, ["--export", exported], 4)
    run(cli, ["--preset", init, "--export", ""], 4)
    run(cli, ["--preset", init, "--export", exported, "--export", exported], 4)
    run(cli, ["--preset", init, "--export", work / "no_such_dir" / "x.vital"], 4)
    for name in ("version_2_0.vital", sorted(p.name for p in (fixtures / "malformed").glob("*.vital"))[0]):
        path = fixtures / name if (fixtures / name).exists() else fixtures / "malformed" / name
        rep = work / "export_rejected.json"
        run(cli, ["--preset", path, "--export", work / "rejected.vital", "--report", rep], 2)
        r = json.loads(rep.read_text())
        check(r["load_status"] == "rejected" and r["import"]["ok"] is False and r["export"]["sha256"] is None,
              f"{name}: export rejection report")
        check(not (work / "rejected.vital").exists(), f"{name}: nothing written for a rejected export")
    # Export round trip through the CLI: export(export(x)) == export(x) byte for byte, unknown keys kept.
    rt = fixtures / "roundtrip" / "unknown_keys.vital"
    a, b, rep = work / "rt_a.vital", work / "rt_b.vital", work / "rt_a.json"
    run(cli, ["--preset", rt, "--export", a, "--report", rep], 0)
    run(cli, ["--preset", a, "--export", b], 0)
    check(a.read_bytes() == b.read_bytes(), "CLI export of an export is byte-identical")
    r = json.loads(rep.read_text())
    check(r["export"]["sha256"] == hashlib.sha256(a.read_bytes()).hexdigest() and r["export"]["bytes"] == len(a.read_bytes()),
          "export report hash and size")
    codes = [i["code"] for i in r["import"]["issues"]]
    check(codes.count("export.kept_unknown_key") == 12, f"CLI export kept 12 unknown keys ({codes.count('export.kept_unknown_key')})")
    exported_doc, source_doc = json.loads(a.read_text()), json.loads(rt.read_text())
    check(exported_doc["x_test_top_level"] == source_doc["x_test_top_level"], "unknown top-level key value kept")
    check(exported_doc["settings"]["x_test_setting_object"] == source_doc["settings"]["x_test_setting_object"],
          "unknown settings object kept")
    run(cli, ["--preset", init, "--export", exported, "--deterministic", "--seed-base", "5"], 0)
    run(cli, ["--preset", exported, "--out", out] + short, 0)
    run(cli, ["--preset", init, "--out", out, "--length", "0.1", "--tail", "0", "--report", work / "fft.json"], 0)
    backend = json.loads((work / "fft.json").read_text())["fft_backend"]
    # A backend this build does not use (P9: on macOS the build's backend is vdsp).
    other = "kiss_fixed" if backend == "vdsp" else "vdsp"
    p = run(cli, ["--preset", init, "--out", out, "--fft", other], 4)
    check("does not match this build" in p.stderr, f"fft mismatch message (build {backend}, requested {other})")
    run(cli, ["--preset", init, "--out", out, "--fft", "nonsense"], 4)
    run(cli, ["--preset", init, "--out", out, "--fft", backend, "--length", "0.1", "--tail", "0"], 0)
    bad_values = [["--rate", "44100.5"], ["--rate", "500"], ["--rate", "nan"], ["--block", "0"], ["--block", "12x"],
                  ["--bpm", "0"], ["--length", "0"], ["--length", "-1"], ["--length", "inf"], ["--tail", "-0.1"],
                  ["--velocity", "0"], ["--velocity", "0.003"], ["--velocity", "1.5"], ["--release-velocity", "-0.1"],
                  ["--channel", "0"], ["--channel", "17"], ["--notes", "H3"], ["--notes", "C3x"], ["--notes", "C10"],
                  ["--notes", "128"], ["--notes", "C3,,E3"], ["--notes", "C3,"], ["--notes", "C3,C3"], ["--notes", "Cb-1"], ["--notes", "a-1"],
                  ["--rate", "48000", "--rate", "44100"]]
    for extra in bad_values:
        run(cli, ["--preset", init, "--out", out] + extra, 4)
    for conflict in (["--notes", "C3"], ["--length", "1"], ["--velocity", "0.5"], ["--release-velocity", "0.5"], ["--channel", "2"]):
        run(cli, ["--preset", init, "--out", out, "--midi", work / "none.mid"] + conflict, 4)
    run(cli, ["--preset", work / "missing.vital", "--out", out], 4)
    run(cli, ["--preset", init, "--out", out, "--midi", work / "missing.mid"], 4)
    (work / "garbage.mid").write_bytes(b"MThd garbage")
    run(cli, ["--preset", init, "--out", out, "--midi", work / "garbage.mid"], 4)
    run(cli, ["--preset", init, "--out", work / "no_such_dir" / "x.wav", "--length", "0.1", "--tail", "0"], 4)
    # Note names: C3 = 48 (octave numbering as sloppy-render); numbers 0-127 pass through.
    rep = work / "notes.json"
    run(cli, ["--preset", init, "--out", out, "--notes", "C3, eb3,G#3,a0,0,127", "--length", "0.1", "--tail", "0", "--report", rep], 0)
    notes = json.loads(rep.read_text())["midi"]["notes"]
    check(notes == [48, 51, 56, 9, 0, 127], f"note parsing {notes}")
    r = json.loads(rep.read_text())
    check(r["midi"]["velocity_byte"] == 102 and r["midi"]["release_velocity_byte"] == 64, "JUCE velocity rounding 0.8->102, 0.5->64")

    # Import rejection: exit 2 and a report with the import errors.
    for name in ("version_2_0.vital",) + tuple(sorted(p.name for p in (fixtures / "malformed").glob("*.vital"))[:5]):
        path = fixtures / name if (fixtures / name).exists() else fixtures / "malformed" / name
        rep = work / f"rej_{Path(name).stem}.json"
        run(cli, ["--preset", path, "--out", work / "rej.wav", "--report", rep], 2)
        r = json.loads(rep.read_text())
        check(r["exit_code"] == 2 and r["import"]["ok"] is False and r["load_status"] == "rejected", f"{name}: rejection report")

    # Silence detection: a preset with every sound source off.
    doc = json.loads(run(preset_cli, ["default-document"]).stdout)
    doc["settings"]["osc_1_on"] = 0.0
    silent = work / "silent.vital"
    silent.write_text(json.dumps(doc))
    rep = work / "silent.json"
    run(cli, ["--preset", silent, "--out", out, "--length", "0.2", "--tail", "0.1", "--report", rep], 5)
    check(json.loads(rep.read_text())["render"]["silent"] is True, "silent flag")
    w = read_wav(out)
    check(w["frames"] == int(0.2 * 48000) + int(0.1 * 48000), "silent render still written")
    run(cli, ["--preset", silent, "--out", out, "--length", "0.2", "--tail", "0.1", "--allow-silence"], 0)

    # Level detection: the WAV is still written unmodified; exit 6.
    rep = work / "loud.json"
    run(cli, ["--preset", init, "--out", out, "--length", "0.3", "--tail", "0", "--max-peak-dbfs", "-40", "--report", rep], 6)
    r = json.loads(rep.read_text())
    finite, peak = stats(read_wav(out)["samples"])
    check(abs(peak - r["render"]["peak"]) < 1e-7 and peak > 0.01, "loud render written raw (not limited)")


def write_smf(path, events, ppq=480, tempo_us=500000):
    """Format-0 SMF from (tick, bytes) pairs."""
    body = bytearray(b"\x00\xff\x51\x03" + tempo_us.to_bytes(3, "big"))
    last = 0
    for tick, data in sorted(events, key=lambda e: e[0]):
        delta, last = tick - last, tick
        var = [delta & 0x7f]
        delta >>= 7
        while delta:
            var.insert(0, 0x80 | (delta & 0x7f))
            delta >>= 7
        body += bytes(var) + bytes(data)
    body += b"\x00\xff\x2f\x00"
    path.write_bytes(b"MThd" + struct.pack(">IHHH", 6, 0, 1, ppq) + b"MTrk" + struct.pack(">I", len(body)) + body)


def tmidi_events():
    """The scripted T-MIDI stream: every mapped message type (also used by the REF-A null test)."""
    q = TMIDI_PPQ
    ev = []
    for i, n in enumerate((48, 51, 55, 58)):                     # chord, staggered
        ev.append((i * 3, [0x90, n, 90 + i]))
    ev += [(q // 4, [0xa0, 48, 70]),                               # poly aftertouch
           (q // 3, [0xd0, 40]), (q // 3 + 1, [0xb0, 0x66, 12]),  # pressure + LSB
           (q // 2, [0xe0, 0, 0]), (q // 2 + 10, [0xe0, 0, 64]), (q // 2 + 20, [0xe0, 127, 127]),
           (q, [0xb0, 1, 100]),                                    # mod wheel
           (q + 5, [0xb0, 74, 90]), (q + 6, [0xb0, 0x6a, 3]),      # slide + LSB
           (q + 10, [0xb0, 64, 127]),                              # sustain on
           (q + 20, [0x80, 48, 40]), (q + 20, [0x90, 51, 0]),      # note offs (sustained)
           (q + 40, [0xb0, 66, 127]), (q + 50, [0xb0, 66, 0]),     # sostenuto
           (2 * q, [0xb0, 64, 0]),                                 # sustain off
           (2 * q + 5, [0xc0, 7]),                                 # program change (ignored)
           (2 * q + 6, [0xb0, 0, 1]), (2 * q + 7, [0xb0, 32, 2]),  # bank / folder (ignored)
           (2 * q + 8, [0xb0, 67, 127]),                           # soft pedal (ignored)
           (2 * q + 9, [0xb0, 7, 100]),                            # volume CC: unsupported, reported
           (2 * q + 10, [0x91, 60, 100]),                          # channel 2 note
           (2 * q + 100, [0xb1, 121, 0]),                          # reset controllers -> all notes off
           (2 * q + 200, [0x90, 67, 110]),
           (3 * q, [0xb0, 123, 0]),                                # all notes off
           (3 * q + 50, [0x90, 70, 100]),
           (3 * q + 100, [0xb0, 120, 0])]                          # all sound off
    return ev


TMIDI_PPQ = 480  # ticks per quarter; at 120 BPM one tick is 1/960 s = 50 samples at 48 kHz


def mode_midi(cli, preset_cli, fixtures, work):
    q = TMIDI_PPQ
    ev = tmidi_events()
    mid = work / "t_midi.mid"
    write_smf(mid, ev, ppq=q)
    wav, rep = work / "t_midi.wav", work / "t_midi.json"
    for block in (300, 128, 1):
        p = run(cli, ["--preset", fixtures / "init.vital", "--midi", mid, "--out", wav, "--report", rep,
                      "--tail", "1.0", "--block", block], 0)
        if p.returncode:
            return
        r = json.loads(rep.read_text())
        a = r["midi"]["adapter"]
        expected = {"note_on": 7, "note_off": 2, "poly_aftertouch": 1, "channel_pressure": 2, "pitch_bend": 3,
                    "mod_wheel": 1, "slide": 2, "sustain": 2, "sostenuto": 2, "all_notes_off": 2, "all_sounds_off": 1,
                    "ignored_program_change": 1, "ignored_bank_or_folder_select": 2, "ignored_soft_pedal": 1,
                    "unsupported_controller": 1, "unsupported_system": 0, "malformed": 0}
        for k, v in expected.items():
            check(a[k] == v, f"block {block}: adapter {k} = {a[k]}, expected {v}")
        check(r["midi"]["events_delivered"] == len(ev) and r["midi"]["events_after_end"] == 0, f"block {block}: delivery")
        w = read_wav(wav)
        end = round((3 * q + 100) / q * 0.5 * 48000)
        check(w["frames"] == end + 48000, f"block {block}: frames {w['frames']}, expected {end + 48000}")
        finite, peak = stats(w["samples"])
        check(finite and peak > 1e-3, f"block {block}: finite={finite} peak={peak}")
        # The report's "audible" threshold is 1e-6; a note attack crosses it within a few samples.
        # Exact sample-zero onset is asserted by host_timing; here: sound within 1 ms (before note 2).
        check(0 <= r["render"]["first_audible_frame"] < 48, f"block {block}: first audible {r['render']['first_audible_frame']}")
        if r["allocations"]["counting"] != "none":
            check(r["allocations"]["in_process_total"]["allocations"] == 0, f"block {block}: process allocations")
        check(r["host"]["events_offset_clamped"] == 0 and r["host"]["events_out_of_order"] == 0, f"block {block}: event offsets")
        # After all-sound-off at the last event the output must be silent (tail).
        tail = w["samples"][2 * (end + 4800):]
        check(max((abs(x) for x in tail), default=0.0) < 1e-6, f"block {block}: not silent after all-sound-off")
        print(f"T-MIDI real engine, block {block}: frames={w['frames']} peak={peak:.4f} adapter={a}")
    print("REF-A null comparison: not part of this test; it is the opt-in refa_null_midi test, which needs the "
          "external test-only reference build (reference/README.md)")


def wav_data_sha256(path):
    """SHA-256 of the WAV data chunk, found by walking the RIFF chunks here (not the renderer's)."""
    b = Path(path).read_bytes()
    pos = 12
    while pos + 8 <= len(b):
        cid, size = b[pos:pos + 4], struct.unpack_from("<I", b, pos + 4)[0]
        if cid == b"data":
            return hashlib.sha256(b[pos + 8:pos + 8 + size]).hexdigest()
        pos += 8 + size + (size & 1)
    raise AssertionError(f"{path}: no data chunk")


def mode_det(cli, preset_cli, fixtures, work):
    manifest = json.loads((fixtures / "manifest.json").read_text())
    chord = ["--notes", "C3,Eb3,G3,Bb3"]
    seed_sensitive = []
    for entry in manifest["valid"]:
        name = entry["file"]
        stem = Path(name).stem
        preset = fixtures / name
        hashes = []
        # Twice in fresh processes (default seeds: a fresh process starts upstream's counter at 0).
        for i in (1, 2):
            wav, rep = work / f"{stem}_fresh{i}.wav", work / f"{stem}_fresh{i}.json"
            run(cli, ["--preset", preset, "--out", wav, "--report", rep] + chord, 0)
            h = wav_data_sha256(wav)
            check(json.loads(rep.read_text())["determinism"]["wav_data_sha256"] == [h], f"{name}: report hash = file hash")
            hashes.append(h)
        check(hashes[0] == hashes[1], f"{name}: two fresh-process renders differ")
        # Twice in one process with --deterministic (each repetition a fresh EngineHost).
        wav, rep = work / f"{stem}_det.wav", work / f"{stem}_det.json"
        run(cli, ["--preset", preset, "--out", wav, "--report", rep, "--deterministic", "--repeat", "2"] + chord, 0)
        d = json.loads(rep.read_text())["determinism"]
        h = wav_data_sha256(wav)
        check(len(d["wav_data_sha256"]) == 2 and d["wav_data_sha256"][0] == d["wav_data_sha256"][1] == h and d["identical"] is True,
              f"{name}: two in-process --deterministic renders differ")
        check(d["in_process_allocations_after_warmup"] in ([0, 0], []) or json.loads(rep.read_text())["allocations"]["counting"] == "none",
              f"{name}: allocations after warm-up {d['in_process_allocations_after_warmup']}")
        # The same deterministic render in a fresh process equals the in-process repetitions.
        wav2 = work / f"{stem}_det_fresh.wav"
        run(cli, ["--preset", preset, "--out", wav2, "--deterministic"] + chord, 0)
        check(wav_data_sha256(wav2) == h, f"{name}: fresh-process --deterministic differs from in-process repetitions")
        # Informative: does this fixture consume random seeds at all? (seed base 0 vs 1)
        wav3 = work / f"{stem}_seed1.wav"
        run(cli, ["--preset", preset, "--out", wav3, "--deterministic", "--seed-base", "1"] + chord, 0)
        sensitive = wav_data_sha256(wav3) != h
        if sensitive:
            seed_sensitive.append(stem)
        print(f"T-DET {name}: fresh {hashes[0][:16]} x2 identical={hashes[0] == hashes[1]}; "
              f"deterministic {h[:16]} x2 identical={d['identical']}; seed-sensitive={sensitive}")
    print(f"T-DET: {len(manifest['valid'])} fixtures; seed-sensitive (output depends on --seed-base): "
          f"{len(seed_sensitive)}: {', '.join(seed_sensitive)}")
    check("random_phase" in seed_sensitive, "negative control: random_phase must depend on the seed base")

    # MIDI-file renders (every mapped message type) are deterministic too.
    smf = work / "det.mid"
    write_smf(smf, tmidi_events())
    for name in ("random_phase.vital", "fx_chain.vital", "mod_matrix.vital"):
        hs = []
        for i in (1, 2):
            wav = work / f"midi_{Path(name).stem}_{i}.wav"
            run(cli, ["--preset", fixtures / name, "--out", wav, "--midi", smf, "--tail", "1.0"], 0)
            hs.append(wav_data_sha256(wav))
        wav = work / f"midi_{Path(name).stem}_det.wav"
        p = run(cli, ["--preset", fixtures / name, "--out", wav, "--midi", smf, "--tail", "1.0", "--deterministic", "--repeat", "2"], 0)
        check(hs[0] == hs[1], f"{name} MIDI file: fresh-process renders differ")
        print(f"T-DET MIDI file {name}: fresh x2 identical={hs[0] == hs[1]}; in-process --deterministic x2 exit {p.returncode}")

    # Negative control: without --deterministic, a second build in the same process continues the
    # seed counter, so a random-phase preset must come out different (and the renderer must say so).
    p = run(cli, ["--preset", fixtures / "random_phase.vital", "--out", work / "neg.wav", "--repeat", "2"] + chord, 4)
    check("repeated renders in one process differ" in p.stderr, "negative control: in-process repeat without --deterministic")
    print("T-DET negative control (random_phase, --repeat 2 without --deterministic): exit", p.returncode,
          "-", p.stderr.strip().splitlines()[-1] if p.stderr.strip() else "")


def main():
    if len(sys.argv) != 6:
        print(__doc__)
        return 2
    mode, cli, preset_cli, fixtures, work = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4]), Path(sys.argv[5])
    work.mkdir(parents=True, exist_ok=True)
    {"fixtures": mode_fixtures, "cli": mode_cli, "midi": mode_midi, "det": mode_det}[mode](cli, preset_cli, fixtures, work)
    print(f"render_tests {mode}: {len(failures)} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
