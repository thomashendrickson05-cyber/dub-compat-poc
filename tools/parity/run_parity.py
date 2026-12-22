#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""T-PARITY runner (specification section 4.13, milestone P8).

Renders every fixture listed under "valid" and "parity" in tests/fixtures/manifest.json
with the compatibility engine and with both test-only references, compares the renders
with compare.py, compares the loaded engine state with REF-A's (T-LOAD second half),
runs the T-DSP sanity checks, and writes one JSON file per fixture plus summary.json.

usage: run_parity.py --compat-upstream-fft BUILD_KISSUP/compat-render
                     --compat-default BUILD/compat-render --preset-cli BUILD/vcompat-preset
                     --preset-cli-upstream-fft BUILD_KISSUP/vcompat-preset
                     --ref-a REF_RENDER --ref-b SLOPPY_RENDER --fixtures tests/fixtures
                     --work WORK_DIR --out tests/data/parity [--jobs 4] [--only NAME ...]

Scenarios (all at 48 kHz, host block 128, 120 BPM; notes are MIDI numbers):
  chord   notes 48,51,55,58 (C3 Eb3 G3 Bb3), velocity 0.8, released after 3 s, 2 s tail
  note    note 60, the same timing (single-note fixture for pitch, specification metric 6)
  midi    the scripted T-MIDI file (tests/render/render_tests.py), REF-A only: REF-B has
          no MIDI-file option
Each render is a fresh process. "det" renders pass --deterministic (upstream's random
seed counter set right before the engine is built, in both engines: base 0 for midi_det,
base 2 for chord_det2 and the REF-B comparisons); "fresh" renders do not, so seeds come
from the process-wide counter as each program leaves it. Seed history differs between
programs (finding F34): a fresh compat-render process builds its playing engine at
seed 11 (the control catalog builds one SoundEngine first), a fresh REF-A process creates
upstream's RandomValues table lazily inside its engine construction (matching no seed
base), and a fresh REF-B process builds at seed 2. Presets with random elements therefore
differ between fresh processes of different programs; deterministic renders isolate this.

Comparisons and pass rules (thresholds from 4.13, unchanged):
  REF-A (same FFT: compat-render built with -DVCOMPAT_FFT=kiss_upstream), tier 1:
    residual peak <= -90 dBFS with equal length and zero offset, for chord_det2,
    chord_fresh, note_fresh and midi_det. Bit-identical is expected. The fresh-process
    rows of presets with random elements are expected to fail (seed history, F34).
  REF-B (compat-render default build, kiss_fixed FFT; REF-B uses juce_dsp's FFT):
    spectral convergence <= 0.05, |delta LUFS| <= 0.5 LU, envelope correlation >= 0.99,
    and for the note scenario pitch error <= 1 cent where a pitch is measurable.
    Our render uses --deterministic --seed-base 2, REF-B's own fresh-process seed history
    (found by search: random_phase, note 60, matches to 2 LSB of 24 bits at base 2 only).
    Judged after passing our float render through REF-B's own 24-bit writer
    (compare.refb_writer: clip at full scale, 24-bit rounding), because REF-B cannot
    write samples above full scale; the raw comparison is recorded too. Both choices were
    made after seeing first results (osc_basic: residual peak -18.4 dBFS raw at a clipped
    sample, -128.9 dBFS through the writer; random_phase: seed history); the thresholds
    themselves are unchanged. See docs/PARITY_REPORT.md.
  T-DSP sanity rules are in dsp_checks() and were fixed before the first full run.
"""
import argparse
import concurrent.futures
import importlib.util
import json
import math
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import compare  # noqa: E402

import numpy as np  # noqa: E402
import soundfile as sf  # noqa: E402
from scipy import signal  # noqa: E402

REFA_LIMIT_DBFS = -90.0
REFB_SC, REFB_LUFS, REFB_ENV, REFB_CENTS = 0.05, 0.5, 0.99, 1.0
CHORD, NOTE = "48,51,55,58", "60"
REFB_SEED_BASE = 2  # REF-B's fresh-process seed history (F34)
COMMON = ["--rate", "48000", "--block", "128", "--bpm", "120", "--length", "3", "--tail", "2"]


def load_render_tests(root):
    spec = importlib.util.spec_from_file_location("render_tests", root / "tests" / "render" / "render_tests.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run(cmd, timeout=600):
    start = time.monotonic()
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
    return p.returncode, time.monotonic() - start, (p.stdout + p.stderr)[-2000:]


# ------------------------------------------------------------------ dumps (T-LOAD vs REF-A)
def dump_diff(a, b, path="", out=None):
    out = [] if out is None else out
    if isinstance(a, dict) and isinstance(b, dict):
        for k in sorted(set(a) | set(b)):
            if k not in a or k not in b:
                out.append(f"{path}/{k}: only in {'ours' if k in a else 'REF-A'}")
            else:
                dump_diff(a[k], b[k], f"{path}/{k}", out)
    elif isinstance(a, list) and isinstance(b, list):
        if len(a) != len(b):
            out.append(f"{path}: length {len(a)} vs {len(b)}")
        for i, (x, y) in enumerate(zip(a, b)):
            dump_diff(x, y, f"{path}/{i}", out)
    elif isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool) and not isinstance(b, bool):
        if a != b:
            out.append(f"{path}: {a!r} vs {b!r}")
    elif a != b:
        out.append(f"{path}: {a!r} vs {b!r}")
    return out


def load_compare(args, fixture, work, cli, tag):
    """Engine state after loading (vcompat-preset dump) versus REF-A's --dump. The decisive
    comparison uses the kiss_upstream build (REF-A's FFT): wavetable frames made through an
    FFT (file sources, frequency-domain modifiers) depend on the FFT backend (F38)."""
    ours, refa = work / f"dump_ours_{tag}.json", work / "dump_refa.json"
    p = subprocess.run([cli, "dump", str(fixture)], capture_output=True, timeout=600)
    if p.returncode != 0:
        return {"status": "ours_refused", "exit": p.returncode, "output": p.stderr.decode(errors="replace")[-500:]}
    ours.write_bytes(p.stdout)
    if not refa.exists():
        code, _, text = run([args.ref_a, "--preset", str(fixture), "--dump", str(refa)])
        if code != 0:
            refa.unlink(missing_ok=True)
            return {"status": "refa_refused", "exit": code, "output": text[-500:]}
    a, b = json.loads(ours.read_text()), json.loads(refa.read_text())
    a.pop("metadata", None)
    b.pop("metadata", None)
    diffs = dump_diff(a, b)
    return {"status": "identical" if not diffs else "different", "count": len(diffs), "differences": diffs[:40]}


# ------------------------------------------------------------------ renders
def renders(args, fixture, work):
    """Returns {name: {"path", "exit", "seconds", ...}}."""
    jobs = {}
    det2 = ["--deterministic", "--seed-base", str(REFB_SEED_BASE)]
    for scenario, notes in (("chord", CHORD), ("note", NOTE)):
        jobs[f"kissup_{scenario}_fresh"] = [args.compat_upstream_fft, "--preset", str(fixture), "--notes", notes, *COMMON]
        jobs[f"refa_{scenario}_fresh"] = [args.ref_a, "--preset", str(fixture), "--notes", notes, *COMMON]
        jobs[f"default_{scenario}_det2"] = [args.compat_default, "--preset", str(fixture), "--notes", notes, *COMMON, *det2]
        jobs[f"refb_{scenario}"] = [args.ref_b, str(fixture), "-n", notes, "-l", "3", "-t", "2", "-r", "48000", "-b", "128",
                                    "--bpm", "120", "--library", str(work / "refb_library")]
    jobs["kissup_chord_det2"] = [args.compat_upstream_fft, "--preset", str(fixture), "--notes", CHORD, *COMMON, *det2]
    jobs["refa_chord_det2"] = [args.ref_a, "--preset", str(fixture), "--notes", CHORD, *COMMON, *det2]
    jobs["kissup_midi_det"] = [args.compat_upstream_fft, "--preset", str(fixture), "--midi", str(args.midi_file),
                               "--rate", "48000", "--block", "128", "--bpm", "120", "--tail", "2", "--deterministic"]
    jobs["refa_midi_det"] = [args.ref_a, "--preset", str(fixture), "--midi", str(args.midi_file),
                             "--rate", "48000", "--block", "128", "--bpm", "120", "--tail", "2", "--deterministic"]
    out = {}
    for name, cmd in jobs.items():
        path = work / f"{name}.wav"
        if name.startswith("refb"):
            cmd = cmd[:2] + ["-o", str(path)] + cmd[2:]
            (work / "refb_library").mkdir(exist_ok=True)
        else:
            cmd = cmd + ["--out", str(path)]
            if not name.startswith("refa"):
                cmd += ["--allow-silence", "--report", str(work / f"{name}.json")]
        code, seconds, text = run(cmd)
        entry = {"exit": code, "seconds": round(seconds, 3), "path": str(path) if code == 0 and path.exists() else None}
        if code != 0:
            entry["output"] = text[-600:]
        report = work / f"{name}.json"
        if report.exists() and not name.startswith("refa"):
            r = json.loads(report.read_text())
            entry["build_seconds"] = r.get("build_seconds")
            entry["render"] = {k: r.get("render", {}).get(k) for k in ("realtime_factor", "seconds", "peak_dbfs", "finite", "frames")}
        out[name] = entry
    return out


KEEP = ["same_length", "error", "bit_identical", "sample_identical", "lag_frames", "residual_peak_dbfs", "residual_rms_dbfs",
        "a_peak_dbfs", "b_peak_dbfs", "finite", "spectral_convergence", "stft", "lsd_median_db", "lsd_p95_db", "lsd_frames",
        "lufs_a", "lufs_b", "delta_lufs", "envelope_correlation", "icc_a", "icc_b", "icc_delta", "pitch_a", "pitch_b",
        "pitch_error_cents", "a_through_refb_writer"]


def slim(result):
    out = {k: result[k] for k in KEEP if k in result}
    out["a_sha256"], out["b_sha256"] = result["a"]["data_sha256"], result["b"]["data_sha256"]
    if "clipped_samples" in result["a"]:
        out["a_clipped_samples"] = result["a"]["clipped_samples"]
    return out


def refa_pass(m):
    return bool(m.get("same_length") and m.get("lag_frames") == 0 and
                (m.get("bit_identical") or (m.get("residual_peak_dbfs") is not None and m["residual_peak_dbfs"] <= REFA_LIMIT_DBFS)))


def refb_judge(m, pitch_expected):
    failed = []
    if not m.get("same_length"):
        return False, ["length"]
    if m["spectral_convergence"] > REFB_SC: failed.append("spectral_convergence")
    if m["delta_lufs"] is None or abs(m["delta_lufs"]) > REFB_LUFS: failed.append("delta_lufs")
    if m["envelope_correlation"] < REFB_ENV: failed.append("envelope_correlation")
    if pitch_expected:
        if m.get("pitch_error_cents") is None: failed.append("pitch_unmeasured")
        elif abs(m["pitch_error_cents"]) > REFB_CENTS: failed.append("pitch")
    return not failed, failed


def pitch_measurable(result):
    """A pitch is 'measurable' when both renders show a spectral peak at the expected note
    at least 30 dB (factor 31.6) above the median of the +-100 cent band."""
    pa, pb = result.get("pitch_a"), result.get("pitch_b")
    return bool(pa and pb and pa["prominence"] >= 31.6 and pb["prominence"] >= 31.6)


# ------------------------------------------------------------------ T-DSP sanity checks
def read(path):
    data, rate = sf.read(path, dtype="float64", always_2d=True)
    return data, rate


def centroid_track(x, rate, start, end, win=0.1):
    out = []
    n = int(win * rate)
    for s in range(int(start * rate), int(end * rate) - n + 1, n):
        seg = x[s:s + n].mean(axis=1) * signal.get_window("hann", n, fftbins=True)
        mag = np.abs(np.fft.rfft(seg))
        freqs = np.fft.rfftfreq(n, 1 / rate)
        out.append(float(np.sum(freqs * mag) / np.sum(mag)) if np.sum(mag) > 0 else 0.0)
    return out


def envelope_rate(x, rate, start=0.25, end=2.95):
    w = int(0.01 * rate)
    seg = x[int(start * rate):int(end * rate)]
    n = len(seg) // w
    env = np.sqrt(np.mean((seg[:n * w] ** 2).reshape(n, w, -1), axis=(1, 2)))
    env = (env - env.mean()) * np.hanning(len(env))
    spec = np.abs(np.fft.rfft(env, 1 << 16))
    freqs = np.fft.rfftfreq(1 << 16, 0.01)
    band = (freqs >= 0.2) & (freqs <= 20)
    return float(freqs[band][np.argmax(spec[band])])


def rms_db(x, rate, start, end):
    seg = x[int(start * rate):int(end * rate)]
    v = float(np.sqrt(np.mean(seg ** 2))) if len(seg) else 0.0
    return compare.db(v)


DSP_RULES = {
    "pitch": "note-60 render (single voice): fundamental within +-1 cent of the expected note "
             "(A4 = 440 Hz; osc_pitch_level expects 48 + 0.37 semitones)",
    "stereo_width": "chord render with unison: inter-channel correlation below 0.999",
    "wavetable_centroid": "note render with an envelope sweeping the wavetable position 0 to 256 over 3 s: the "
                          "spectral centroid of consecutive 100 ms windows (0.1-2.9 s) never falls by more than 1 % "
                          "and the last window is at least 1.5x the first",
    "sample_correlation": "note render of the 44.1 kHz source played at its own pitch: Pearson correlation >= 0.9 "
                          "between the left channel (0-0.9 s) and the source resampled to 48 kHz (polyphase "
                          "160/147), best lag within +-480 frames",
    "filter_model": "chord render finite and non-silent (peak above -60 dBFS)",
    "filter_sweep": "note render, cutoff modulated by a 1 Hz LFO: spectral-centroid track (100 ms windows, "
                    "0.1-2.9 s) has max/min >= 1.2 and its dominant period is 1 s +-10 %",
    "lfo_rate": "note render: dominant frequency of the 10 ms RMS envelope within +-5 % of the LFO rate",
    "macro": "macro 1 at 1.0 versus 0.0 (filter cutoff routed): chord renders differ by >= 1 LU or the "
             "spectral centroid differs by >= 10 %",
    "fx_tail": "chord render: RMS 0.5-1.0 s after note-off at least 20 dB above the dry fixture (fx_dry) and "
               "higher than the RMS 1.5-2.0 s after note-off (the tail decays)",
    "fx_order": "fx_chain and fx_chain_reordered (effect_chain_order 0 vs 362879) chord renders differ "
                "(residual peak above -40 dBFS); each matches REF-A (null test)",
    "oversampling_cpu": "renders; parity met; real-time factor recorded",
}


def dsp_checks(name, entry, r, cache):
    """r: renders of this fixture. cache: shared dict for cross-fixture checks (filled later)."""
    out = {}
    tags = list(entry.get("dsp", []))
    if name in ("osc_basic", "osc_pitch_level"): tags.append("pitch")
    if name == "osc_three_unison": tags.append("stereo_width")
    if name.startswith("filter_model_") or name.startswith("filter_m") or name == "filters_each": tags.append("filter_model")
    if name == "mod_matrix": tags.append("lfo_rate")
    if name == "oversampling_4x": tags.append("oversampling_cpu")
    for tag in tags:
        res = {"rule": DSP_RULES.get(tag, "")}
        try:
            if tag == "pitch":
                x, rate = read(r["default_note_det2"]["path"])
                note = 60 - 12 + 0.37 if name == "osc_pitch_level" else 60
                expected = 440 * 2 ** ((note - 69) / 12)
                seg = x[int(.5 * rate):int(2.9 * rate)].mean(axis=1) * signal.get_window("hann", int(2.4 * rate), fftbins=False)
                size = 1 << 22
                spec = np.abs(np.fft.rfft(seg, size))
                freqs = np.fft.rfftfreq(size, 1 / rate)
                band = np.where((freqs > expected * 2 ** (-1 / 12)) & (freqs < expected * 2 ** (1 / 12)))[0]
                k = band[np.argmax(spec[band])]
                y0, y1, y2 = np.log(spec[k - 1:k + 2])
                f = (k + 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2)) * rate / size
                res.update(expected_hz=expected, measured_hz=float(f), cents=float(1200 * math.log2(f / expected)))
                res["pass"] = abs(res["cents"]) <= 1.0
            elif tag == "stereo_width":
                x, _ = read(r["default_chord_det2"]["path"])
                res["icc"] = compare.icc(x)
                res["pass"] = res["icc"] < 0.999
            elif tag == "wavetable_centroid":
                x, rate = read(r["default_note_det2"]["path"])
                track = centroid_track(x, rate, 0.1, 2.9)
                drops = [i for i in range(1, len(track)) if track[i] < track[i - 1] * 0.99]
                res.update(track_hz=[round(v, 1) for v in track], drops_over_1pct=len(drops),
                           ratio_last_first=track[-1] / track[0] if track[0] else None)
                res["pass"] = not drops and res["ratio_last_first"] is not None and res["ratio_last_first"] >= 1.5
            elif tag == "sample_correlation":
                x, rate = read(r["default_note_det2"]["path"])
                src = cache["sample_tone_source"]
                ref = signal.resample_poly(src, 160, 147)
                n = int(0.9 * rate)
                best = (-2.0, 0)
                for lag in range(-480, 481):
                    a = x[max(0, lag):max(0, lag) + n, 0]
                    b = ref[max(0, -lag):max(0, -lag) + n]
                    m = min(len(a), len(b))
                    c = float(np.corrcoef(a[:m], b[:m])[0, 1])
                    if c > best[0]: best = (c, lag)
                a0 = x[:n, 0]
                m0 = min(len(a0), len(ref))
                res.update(correlation=best[0], lag_frames=best[1],
                           correlation_lag0=float(np.corrcoef(a0[:m0], ref[:m0])[0, 1]))
                res["pass"] = best[0] >= 0.9
            elif tag == "filter_model":
                x, _ = read(r["default_chord_det2"]["path"])
                res["peak_dbfs"] = compare.db(float(np.max(np.abs(x))))
                res["finite"] = bool(np.all(np.isfinite(x)))
                res["pass"] = res["finite"] and res["peak_dbfs"] > -60
            elif tag == "filter_sweep":
                x, rate = read(r["default_note_det2"]["path"])
                track = np.array(centroid_track(x, rate, 0.1, 2.9))
                t = track - track.mean()
                spec = np.abs(np.fft.rfft(t * np.hanning(len(t)), 4096))
                freqs = np.fft.rfftfreq(4096, 0.1)
                band = (freqs >= 0.3) & (freqs <= 4.9)
                f = float(freqs[band][np.argmax(spec[band])])
                res.update(ratio_max_min=float(track.max() / track.min()), dominant_hz=f)
                res["pass"] = res["ratio_max_min"] >= 1.2 and abs(1 / f - 1.0) <= 0.1
            elif tag == "lfo_rate":
                x, rate = read(r["default_note_det2"]["path"])
                expected = 2.0 if name == "mod_lfo_rate" else 1.0
                f = envelope_rate(x, rate)
                res.update(expected_hz=expected, measured_hz=f)
                res["pass"] = abs(f / expected - 1) <= 0.05
            elif tag in ("macro", "fx_tail", "fx_order", "fx_dry"):
                res = None  # cross-fixture checks: finish_dsp()
            elif tag == "oversampling_cpu":
                rf = (r["default_chord_det2"].get("render") or {}).get("realtime_factor")
                res.update(realtime_factor=rf, render_seconds=r["default_chord_det2"]["seconds"],
                           refa_seconds=r["refa_chord_det2"]["seconds"])
                res["pass"] = r["default_chord_det2"]["exit"] == 0
        except Exception as error:  # a check that cannot run is a failed check, with the reason
            res.update(error=repr(error))
            res["pass"] = False
        if res is not None:
            out[tag] = res
    return out


def finish_dsp(results, work_root):
    def path(name, render):
        return (results.get(name) or {}).get("renders", {}).get(render, {}).get("path")
    # macro
    p0, p1 = path("mod_macro_0", "default_chord_det2"), path("mod_macro_1", "default_chord_det2")
    if p0 and p1:
        a, rate = read(p1)
        b, _ = read(p0)
        la, lb = compare.integrated_loudness(a, rate), compare.integrated_loudness(b, rate)
        ca = np.mean(centroid_track(a, rate, 0.1, 2.9)); cb = np.mean(centroid_track(b, rate, 0.1, 2.9))
        res = {"rule": DSP_RULES["macro"], "lufs_macro_1": la, "lufs_macro_0": lb, "delta_lu": la - lb,
               "centroid_ratio": float(ca / cb)}
        res["pass"] = abs(la - lb) >= 1.0 or abs(res["centroid_ratio"] - 1) >= 0.1
        for n in ("mod_macro_0", "mod_macro_1"):
            results[n]["dsp"]["macro"] = res
    # fx tail
    dry = path("fx_dry", "default_chord_det2")
    if dry:
        d, rate = read(dry)
        dry_db = rms_db(d, rate, 3.5, 4.0)
        for name, res_entry in results.items():
            if "fx_tail" in (res_entry.get("entry", {}).get("dsp") or []):
                p = path(name, "default_chord_det2")
                res = {"rule": DSP_RULES["fx_tail"], "dry_rms_dbfs_3_5_4_0": dry_db}
                if p:
                    x, _ = read(p)
                    early, late = rms_db(x, rate, 3.5, 4.0), rms_db(x, rate, 4.5, 5.0)
                    res.update(tail_rms_dbfs_3_5_4_0=early, tail_rms_dbfs_4_5_5_0=late)
                    res["pass"] = early >= dry_db + 20 and late < early
                else:
                    res["pass"] = False
                res_entry["dsp"]["fx_tail"] = res
    # fx order
    a, b = path("fx_chain", "default_chord_det2"), path("fx_chain_reordered", "default_chord_det2")
    if a and b:
        x, _ = read(a)
        y, _ = read(b)
        peak = compare.db(float(np.max(np.abs(x - y))))
        refa_ok = all(results[n]["refa"].get("chord_det2", {}).get("pass") for n in ("fx_chain", "fx_chain_reordered"))
        res = {"rule": DSP_RULES["fx_order"], "difference_peak_dbfs": peak, "both_match_refa": refa_ok}
        res["pass"] = peak > -40 and refa_ok
        for n in ("fx_chain", "fx_chain_reordered"):
            results[n]["dsp"]["fx_order"] = res


# ------------------------------------------------------------------ one fixture
def process(args, entry, category):
    name = Path(entry["file"]).stem
    fixture = args.fixtures / entry["file"]
    work = args.work / name
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    result = {"name": name, "category": category, "entry": entry}
    p = subprocess.run([args.preset_cli, "inspect", str(fixture)], capture_output=True, text=True)
    inspect = json.loads(p.stdout) if p.stdout.strip().startswith("{") else {}
    result["inspect"] = {"ok": inspect.get("ok"), "tier": inspect.get("tier"), "source_version": inspect.get("source_version"),
                         "issues": [i["code"] for i in inspect.get("issues", [])]}
    result["load_vs_refa"] = load_compare(args, fixture, work, args.preset_cli_upstream_fft, "kissup")
    informational = load_compare(args, fixture, work, args.preset_cli, "default")
    result["load_vs_refa_default_fft"] = {k: informational.get(k) for k in ("status", "count")}
    if informational.get("differences"):
        paths = sorted({d.split(":")[0].rsplit("/", 1)[0] for d in informational["differences"]})
        result["load_vs_refa_default_fft"]["differing_paths"] = paths[:10]
    r = renders(args, fixture, work)
    result["renders"] = r
    refa = {}
    for scenario, ours, ref in (("chord_det2", "kissup_chord_det2", "refa_chord_det2"),
                                ("chord_fresh", "kissup_chord_fresh", "refa_chord_fresh"),
                                ("note_fresh", "kissup_note_fresh", "refa_note_fresh"),
                                ("midi_det", "kissup_midi_det", "refa_midi_det")):
        if r[ours]["path"] and r[ref]["path"]:
            m = slim(compare.compare(r[ours]["path"], r[ref]["path"]))
            m["pass"] = refa_pass(m)
        else:
            m = {"pass": False, "not_compared": f"ours exit {r[ours]['exit']}, REF-A exit {r[ref]['exit']}"}
        refa[scenario] = m
    result["refa"] = refa
    # Seed sensitivity, judged by the reference alone: does REF-A's output change between
    # two seed histories (fresh process versus deterministic base 2)?
    a, b = r["refa_chord_fresh"].get("path"), r["refa_chord_det2"].get("path")
    if a and b:
        result["seed_sensitive"] = not np.array_equal(sf.read(a, dtype="float32")[0], sf.read(b, dtype="float32")[0])
    refb = {}
    for scenario, ours, ref, note in (("chord", "default_chord_det2", "refb_chord", None),
                                      ("note", "default_note_det2", "refb_note", 60)):
        if r[ours]["path"] and r[ref]["path"]:
            raw = slim(compare.compare(r[ours]["path"], r[ref]["path"], note))
            matched = slim(compare.compare(r[ours]["path"], r[ref]["path"], note, a_through_refb_writer=True))
            measurable = note is not None and pitch_measurable(matched)
            ok, failed = refb_judge(matched, measurable)
            refb[scenario] = {"raw": raw, "writer_matched": matched, "pitch_measurable": measurable, "pass": ok, "failed": failed}
        else:
            refb[scenario] = {"pass": False, "not_compared": f"ours exit {r[ours]['exit']}, REF-B exit {r[ref]['exit']}"}
    result["refb"] = refb
    # FFT backend isolation: our engine with kiss_fixed (default) versus kiss_upstream.
    if r["default_chord_det2"]["path"] and r["kissup_chord_det2"]["path"]:
        m = compare.compare(r["default_chord_det2"]["path"], r["kissup_chord_det2"]["path"])
        result["fft_backend_chord"] = {k: m.get(k) for k in ("bit_identical", "residual_peak_dbfs", "residual_rms_dbfs", "spectral_convergence")}
    cache = {}
    if name == "sample_tone":
        doc = json.loads(fixture.read_text())
        import base64, struct
        raw = base64.b64decode(doc["settings"]["sample"]["samples"])
        cache["sample_tone_source"] = np.array(struct.unpack("<" + "h" * (len(raw) // 2), raw), dtype=np.float64) / 32768.0
    result["dsp"] = dsp_checks(name, entry, r, cache)
    return result


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--compat-upstream-fft", required=True)
    ap.add_argument("--compat-default", required=True)
    ap.add_argument("--preset-cli", required=True, help="vcompat-preset of the default build (inspect, informational dump)")
    ap.add_argument("--preset-cli-upstream-fft", required=True, help="vcompat-preset of the kiss_upstream build (T-LOAD dump)")
    ap.add_argument("--ref-a", required=True)
    ap.add_argument("--ref-b", required=True)
    ap.add_argument("--fixtures", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--only", nargs="*")
    args = ap.parse_args()
    root = HERE.parent.parent
    for key in ("compat_upstream_fft", "compat_default", "preset_cli", "preset_cli_upstream_fft", "ref_a", "ref_b"):
        setattr(args, key, str(Path(getattr(args, key)).resolve()))
    args.fixtures, args.work, args.out = args.fixtures.resolve(), args.work.resolve(), args.out.resolve()
    args.work.mkdir(parents=True, exist_ok=True)
    rt = load_render_tests(root)
    args.midi_file = args.work / "tmidi.mid"
    rt.write_smf(args.midi_file, rt.tmidi_events(), ppq=rt.TMIDI_PPQ)
    manifest = json.loads((args.fixtures / "manifest.json").read_text())
    entries = [(e, "valid") for e in manifest["valid"]] + [(e, "parity") for e in manifest["parity"]]
    if args.only:
        entries = [(e, c) for e, c in entries if Path(e["file"]).stem in args.only]
    results = {}
    start = time.monotonic()
    with concurrent.futures.ProcessPoolExecutor(max_workers=args.jobs) as pool:
        futures = {pool.submit(process, args, e, c): Path(e["file"]).stem for e, c in entries}
        for future in concurrent.futures.as_completed(futures):
            name = futures[future]
            results[name] = future.result()
            print(f"{len(results)}/{len(entries)} {name}", flush=True)
    finish_dsp(results, args.work)
    args.out.mkdir(parents=True, exist_ok=True)
    summary = {"tool": "tools/parity/run_parity.py", "fixtures": len(results), "elapsed_seconds": round(time.monotonic() - start, 1),
               "thresholds": {"refa_residual_peak_dbfs_max": REFA_LIMIT_DBFS, "refb_spectral_convergence_max": REFB_SC,
                              "refb_delta_lufs_max": REFB_LUFS, "refb_envelope_correlation_min": REFB_ENV,
                              "refb_pitch_cents_max": REFB_CENTS},
               "dsp_rules": DSP_RULES, "rows": {}}
    for name in sorted(results):
        res = results[name]
        for render in res["renders"].values():
            render.pop("path", None)
        (args.out / f"{name}.json").write_text(json.dumps(res, indent=1, sort_keys=True, allow_nan=True) + "\n")
        summary["rows"][name] = {
            "category": res["category"], "tier": res["entry"]["tier"], "group": res["entry"].get("group"),
            "load_vs_refa": res["load_vs_refa"]["status"], "seed_sensitive": res.get("seed_sensitive"),
            "refa": {k: v.get("pass") for k, v in res["refa"].items()},
            "refa_bit_identical": {k: v.get("bit_identical") for k, v in res["refa"].items()},
            "refb": {k: v.get("pass") for k, v in res["refb"].items()},
            "refb_failed": {k: v.get("failed") for k, v in res["refb"].items()},
            "dsp": {k: v.get("pass") for k, v in res["dsp"].items()},
        }
    (args.out / "summary.json").write_text(json.dumps(summary, indent=1, sort_keys=True, allow_nan=True) + "\n")
    print(f"wrote {len(results)} fixture results to {args.out} in {summary['elapsed_seconds']} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
