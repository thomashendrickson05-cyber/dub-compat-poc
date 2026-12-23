#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only AND MIT
"""Audio comparison metrics for reference parity (specification section 4.13).

Usage: compare.py A.wav B.wav [--note MIDI] [--json OUT.json]

A is the compatibility engine's render, B the reference. Metrics, in the order of 4.13:

1. Null residual: peak and RMS of (A - B) in dBFS at zero offset, after checking equal
   length; the cross-correlation lag of the mono mixes is reported (search +-4800 frames).
   `bit_identical` compares the float32 samples exactly (both files float); with a 24-bit
   file `sample_identical` compares the decoded samples exactly instead. --refb-writer
   passes A through REF-B's own 24-bit output stage first (refb_writer()).
2. Multi-resolution STFT distance: FFT sizes 512, 1024, 2048, hop 25 %, Hann window, both
   channels; spectral convergence ||(|S_A| - |S_B|)||_F / ||S_B||_F and the mean absolute
   difference of natural-log magnitudes (log-magnitude L1). `sc` is the mean over the
   three resolutions.
3. Log-spectral distance per frame (FFT 2048, hop 512, Hann, both channels):
   sqrt(mean over bins of (10 log10(P_A / P_B))^2) in dB; median and 95th percentile over
   the frames whose reference level is above -100 dBFS RMS (frames of numerical silence
   in both renders carry no information and would make the statistic meaningless).
4. Loudness: ITU-R BS.1770-4 integrated loudness (K-weighting as analytic biquads, 400 ms
   blocks, 75 % overlap, -70 LUFS absolute and -10 LU relative gate); delta = A - B in LU.
5. Envelope: Pearson correlation of 10 ms RMS envelopes (non-overlapping windows, power
   averaged over both channels).
6. Pitch: fundamental frequency of each render (steady part, mono, Hann, zero-padded FFT,
   peak within +-100 cents of the expected note refined by parabolic interpolation on the
   log magnitude); error A vs B in cents, and each render vs the equal-tempered note
   (A4 = 440 Hz). Only with --note (single-note renders).
7. Stereo: inter-channel (L/R) Pearson correlation of each render and the difference.

No metric alters either file. Thresholds are applied by the caller (run_parity.py).
"""
import argparse
import hashlib
import json
import math
import sys

import numpy as np
import soundfile as sf
from scipy import signal

SILENCE_DB = -100.0


def db(x):
    return float(20.0 * math.log10(x)) if x > 0 else float("-inf")


def read(path):
    data, rate = sf.read(path, dtype="float64", always_2d=True)
    info = sf.info(path)
    exact = None
    if info.subtype == "FLOAT":
        exact, _ = sf.read(path, dtype="float32", always_2d=True)
    return data, rate, info.subtype, exact


def data_sha256(path):
    """SHA-256 of the WAV data chunk (the same digest compat-render's report gives)."""
    raw = open(path, "rb").read()
    pos = 12
    while pos + 8 <= len(raw):
        cid, size = raw[pos:pos + 4], int.from_bytes(raw[pos + 4:pos + 8], "little")
        if cid == b"data":
            return hashlib.sha256(raw[pos + 8:pos + 8 + size]).hexdigest()
        pos += 8 + size + (size & 1)
    return None


def xcorr_lag(a, b, max_lag=4800):
    ma, mb = a.mean(axis=1), b.mean(axis=1)
    if not np.any(ma) or not np.any(mb):
        return 0
    n = len(ma) + len(mb) - 1
    size = 1 << (n - 1).bit_length()
    c = np.fft.irfft(np.fft.rfft(ma, size) * np.conj(np.fft.rfft(mb, size)), size)
    lags = np.concatenate([c[:max_lag + 1], c[-max_lag:]])
    idx = int(np.argmax(np.abs(lags)))
    return idx if idx <= max_lag else idx - len(lags)


def stft_mag(x, n_fft):
    hop = n_fft // 4
    window = signal.get_window("hann", n_fft, fftbins=True)
    mags = []
    for ch in range(x.shape[1]):
        _, _, z = signal.stft(x[:, ch], nperseg=n_fft, noverlap=n_fft - hop, window=window,
                              boundary=None, padded=False)
        mags.append(np.abs(z))
    return np.stack(mags)


def stft_metrics(a, b):
    out = {}
    for n_fft in (512, 1024, 2048):
        ma, mb = stft_mag(a, n_fft), stft_mag(b, n_fft)
        denom = np.linalg.norm(mb)
        sc = float(np.linalg.norm(ma - mb) / denom) if denom > 0 else (0.0 if np.linalg.norm(ma) == 0 else float("inf"))
        l1 = float(np.mean(np.abs(np.log(ma + 1e-7) - np.log(mb + 1e-7))))
        out[str(n_fft)] = {"spectral_convergence": sc, "log_magnitude_l1": l1}
    sc_mean = float(np.mean([v["spectral_convergence"] for v in out.values()]))
    return out, sc_mean


def lsd(a, b, rate):
    n_fft, hop = 2048, 512
    pa, pb = stft_mag(a, n_fft) ** 2, stft_mag(b, n_fft) ** 2
    window = signal.get_window("hann", n_fft, fftbins=True)
    # Frame level of the reference in dBFS RMS (Parseval, Hann-weighted).
    frame_power = pb.sum(axis=(0, 1)) * 2 / (np.sum(window ** 2) * n_fft * b.shape[1])
    keep = 10 * np.log10(frame_power + 1e-30) > SILENCE_DB
    eps = 1e-20
    d = 10 * np.log10((pa + eps) / (pb + eps))
    per_frame = np.sqrt(np.mean(d ** 2, axis=(0, 1)))
    if not np.any(keep):
        return None, None, 0
    sel = per_frame[keep]
    return float(np.median(sel)), float(np.percentile(sel, 95)), int(np.sum(keep))


def k_weighting(rate):
    # ITU-R BS.1770-4 K-weighting: pre-filter (high shelf) and RLB high-pass, in the
    # sample-rate-independent form of libebur128 (treated as adapted; its MIT notice
    # follows). At 48 kHz it reproduces the coefficients tabulated in BS.1770-4
    # (checked by self_test()).
    #
    #   libebur128: Copyright (c) 2011 Jan Kokemüller
    #   Permission is hereby granted, free of charge, to any person obtaining a copy of
    #   this software and associated documentation files (the "Software"), to deal in
    #   the Software without restriction, including without limitation the rights to
    #   use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
    #   the Software, and to permit persons to whom the Software is furnished to do so,
    #   subject to the following conditions: The above copyright notice and this
    #   permission notice shall be included in all copies or substantial portions of
    #   the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
    #   EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    #   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO
    #   EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
    #   OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
    #   FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
    #   THE SOFTWARE.
    f0, g, q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    k = math.tan(math.pi * f0 / rate)
    vh = 10 ** (g / 20)
    vb = vh ** 0.4996667741545416
    a0 = 1 + k / q + k * k
    b1 = np.array([(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0])
    a1 = np.array([1.0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0])
    f0, q = 38.13547087602444, 0.5003270373238773
    k = math.tan(math.pi * f0 / rate)
    a0 = 1 + k / q + k * k
    b2 = np.array([1.0, -2.0, 1.0])
    a2 = np.array([1.0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0])
    return (b1, a1), (b2, a2)


def self_test():
    """Checks the K-weighting coefficients at 48 kHz against the BS.1770-4 table, and that a
    997 Hz sine of amplitude 0.1 in both channels reads -20.0 LUFS (+-0.1)."""
    (b1, a1), (b2, a2) = k_weighting(48000)
    table_b1 = [1.53512485958697, -2.69169618940638, 1.19839281085285]
    table_a1 = [1.0, -1.69065929318241, 0.73248077421585]
    table_a2 = [1.0, -1.99004745483398, 0.99007225036621]
    ok = np.allclose(b1, table_b1, atol=1e-9) and np.allclose(a1, table_a1, atol=1e-9) and np.allclose(a2, table_a2, atol=1e-8)
    t = np.arange(10 * 48000) / 48000
    tone = 0.1 * np.sin(2 * math.pi * 997 * t)
    lufs = integrated_loudness(np.stack([tone, tone], axis=1), 48000)
    # -0.691 + 10 log10(2 channels * 0.005 mean square * K-gain(997 Hz)^2) = -20.0 LUFS.
    return ok and abs(lufs - (-20.0)) < 0.1, lufs


def integrated_loudness(x, rate):
    (b1, a1), (b2, a2) = k_weighting(rate)
    y = signal.lfilter(b2, a2, signal.lfilter(b1, a1, x, axis=0), axis=0)
    block, step = int(round(0.4 * rate)), int(round(0.1 * rate))
    if len(y) < block:
        return float("-inf")
    starts = range(0, len(y) - block + 1, step)
    z = np.array([np.mean(y[s:s + block] ** 2, axis=0) for s in starts])  # blocks x channels
    power = z.sum(axis=1)
    with np.errstate(divide="ignore"):
        lj = -0.691 + 10 * np.log10(power)
    gated = power[lj > -70.0]
    if len(gated) == 0:
        return float("-inf")
    relative = -0.691 + 10 * math.log10(gated.mean()) - 10.0
    final = power[(lj > -70.0) & (lj > relative)]
    if len(final) == 0:
        return float("-inf")
    return float(-0.691 + 10 * math.log10(final.mean()))


def envelope_corr(a, b, rate):
    w = int(round(0.01 * rate))
    n = min(len(a), len(b)) // w
    ea = np.sqrt(np.mean((a[:n * w] ** 2).reshape(n, w, -1), axis=(1, 2)))
    eb = np.sqrt(np.mean((b[:n * w] ** 2).reshape(n, w, -1), axis=(1, 2)))
    if np.std(ea) == 0 or np.std(eb) == 0:
        return 1.0 if np.array_equal(ea, eb) else 0.0
    return float(np.corrcoef(ea, eb)[0, 1])


def pitch(x, rate, note, start=0.5, end=2.9):
    expected = 440.0 * 2 ** ((note - 69) / 12)
    seg = x[int(start * rate):int(end * rate)].mean(axis=1)
    if len(seg) < 1024 or not np.any(seg):
        return None
    seg = seg * signal.get_window("hann", len(seg), fftbins=False)
    size = 1 << 21
    spec = np.abs(np.fft.rfft(seg, size))
    freqs = np.fft.rfftfreq(size, 1 / rate)
    lo, hi = expected * 2 ** (-100 / 1200), expected * 2 ** (100 / 1200)
    band = np.where((freqs >= lo) & (freqs <= hi))[0]
    k = band[np.argmax(spec[band])]
    prominence = float(spec[k] / (np.median(spec[band]) + 1e-30))
    y0, y1, y2 = np.log(spec[k - 1] + 1e-30), np.log(spec[k] + 1e-30), np.log(spec[k + 1] + 1e-30)
    delta = 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2) if (y0 - 2 * y1 + y2) != 0 else 0.0
    f = (k + delta) * rate / size
    return {"hz": float(f), "cents_from_note": float(1200 * math.log2(f / expected)), "prominence": prominence}


def icc(x):
    l, r = x[:, 0], x[:, 1]
    if np.std(l) == 0 or np.std(r) == 0:
        return 1.0 if np.array_equal(l, r) else 0.0
    return float(np.corrcoef(l, r)[0, 1])


def refb_writer(x):
    """The output stage of REF-B (sloppy-render): JUCE 6.0.5 AudioFormatWriter with a 24-bit
    WavAudioFormat writer. convertFloatsToInts clips at +-1.0 and rounds INT_MAX * s with
    roundToInt (round half to even); AudioData::Int24::setAsInt32LE keeps value >> 8. The
    result is read back as int24 / 2^23, as soundfile reads REF-B's files. Applying this to
    the compatibility engine's float render gives exactly what REF-B would have written
    for the same engine output, so the engines are compared without the writer difference."""
    x = np.asarray(x, dtype=np.float32).astype(np.float64)
    i32 = np.where(x <= -1.0, -2147483648.0, np.where(x >= 1.0, 2147483647.0, np.rint(2147483647.0 * x)))
    i24 = np.floor_divide(i32.astype(np.int64), 256)
    return i24 / 8388608.0


def compare(path_a, path_b, note=None, a_through_refb_writer=False):
    a, rate_a, subtype_a, exact_a = read(path_a)
    b, rate_b, subtype_b, exact_b = read(path_b)
    out = {"a": {"path": path_a, "rate": rate_a, "subtype": subtype_a, "frames": len(a), "data_sha256": data_sha256(path_a)},
           "b": {"path": path_b, "rate": rate_b, "subtype": subtype_b, "frames": len(b), "data_sha256": data_sha256(path_b)}}
    if a_through_refb_writer:
        out["a"]["clipped_samples"] = int(np.sum(np.abs(a) >= 1.0))
        a = refb_writer(exact_a if exact_a is not None else a)
        exact_a = None
        out["a_through_refb_writer"] = True
    return compare_data(a, b, rate_a, rate_b, exact_a, exact_b, note, out)


def compare_data(a, b, rate_a, rate_b, exact_a, exact_b, note, out):
    out["same_length"] = len(a) == len(b) and rate_a == rate_b and a.shape[1] == b.shape[1] == 2
    if not out["same_length"]:
        out["error"] = "length, rate or channel count differ"
        return out
    rate = rate_a
    if exact_a is not None and exact_b is not None:
        out["bit_identical"] = bool(np.array_equal(exact_a, exact_b))
    else:
        out["sample_identical"] = bool(np.array_equal(a, b))
    out["lag_frames"] = int(xcorr_lag(a, b))
    diff = a - b
    out["residual_peak_dbfs"] = db(float(np.max(np.abs(diff))))
    out["residual_rms_dbfs"] = db(float(np.sqrt(np.mean(diff ** 2))))
    out["a_peak_dbfs"] = db(float(np.max(np.abs(a))))
    out["b_peak_dbfs"] = db(float(np.max(np.abs(b))))
    out["finite"] = bool(np.all(np.isfinite(a)) and np.all(np.isfinite(b)))
    out["stft"], out["spectral_convergence"] = stft_metrics(a, b)
    out["lsd_median_db"], out["lsd_p95_db"], out["lsd_frames"] = lsd(a, b, rate)
    out["lufs_a"], out["lufs_b"] = integrated_loudness(a, rate), integrated_loudness(b, rate)
    out["delta_lufs"] = (out["lufs_a"] - out["lufs_b"]) if math.isfinite(out["lufs_a"]) and math.isfinite(out["lufs_b"]) else None
    out["envelope_correlation"] = envelope_corr(a, b, rate)
    out["icc_a"], out["icc_b"] = icc(a), icc(b)
    out["icc_delta"] = out["icc_a"] - out["icc_b"]
    if note is not None:
        pa, pb = pitch(a, rate, note), pitch(b, rate, note)
        out["pitch_a"], out["pitch_b"] = pa, pb
        out["pitch_error_cents"] = float(1200 * math.log2(pa["hz"] / pb["hz"])) if pa and pb else None
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("a")
    p.add_argument("b")
    p.add_argument("--note", type=int)
    p.add_argument("--json")
    p.add_argument("--refb-writer", action="store_true", help="pass A through REF-B's 24-bit writer first")
    args = p.parse_args()
    result = compare(args.a, args.b, args.note, args.refb_writer)
    text = json.dumps(result, indent=1, sort_keys=True, allow_nan=True)
    if args.json:
        open(args.json, "w").write(text + "\n")
    print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
