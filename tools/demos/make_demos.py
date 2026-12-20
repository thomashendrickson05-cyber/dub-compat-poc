#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Generate and render the P4 listening demonstrations (owner request).

Every sound comes from the compatibility engine through compat-render. This script
only writes original presets (edits of the engine's own default document, built by
`vcompat-preset default-document`), original MIDI files and original single-cycle
waveforms computed here. It reads no factory, commercial or third-party presets,
wavetables or samples, and no recordings.

usage: make_demos.py VCOMPAT_PRESET COMPAT_RENDER OUTPUT_DIR

OUTPUT_DIR receives:
  presets/*.vital             the generated presets
  midi/*.mid                  the generated MIDI files
  technical/*.wav, *.json     untouched compat-render output (32-bit float, 48 kHz stereo)
                              and its render report: the raw engine output, never altered
  listening_safe/*.wav        copies scaled by one constant gain each so the peak is
                              -6 dBFS, written as 24-bit PCM; for comfortable listening
                              only, NOT for accuracy work
  COMMANDS.txt                the exact compat-render commands used
  README.txt                  what each demo is and how it was made
  SHA256SUMS                  hashes of everything above
"""
import copy
import hashlib
import json
import math
import struct
import subprocess
import sys
from array import array
from pathlib import Path
import base64

RATE = 48000
BPM = 120.0


# ------------------------------------------------------------------ helpers
def canonical(value):
    return (json.dumps(value, sort_keys=True, indent=1, ensure_ascii=False, allow_nan=False) + "\n").encode()


def wave(values):
    peak = max(abs(v) for v in values) or 1.0
    return base64.b64encode(struct.pack("<2048f", *[v / peak for v in values])).decode()


def additive(harmonics):
    """One 2048-sample cycle from (harmonic, amplitude) pairs."""
    return [sum(a * math.sin(2 * math.pi * h * i / 2048) for h, a in harmonics) for i in range(2048)]


SAW = [2 * i / 2047 - 1 for i in range(2048)]
SINE = additive([(1, 1.0)])
# Original keyframes for the sweep: sine -> soft "hollow" odd harmonics -> bright
# vocal-like cluster -> saw.
HOLLOW = additive([(1, 1.0), (3, 0.45), (5, 0.25), (7, 0.12), (9, 0.06)])
CLUSTER = additive([(1, 0.6), (2, 0.2), (5, 0.7), (6, 0.9), (7, 0.6), (11, 0.3), (12, 0.25)])


def wavetable(name, frames):
    return {"author": "", "full_normalize": True, "remove_all_dc": True, "version": "1.0.6", "name": name,
            "groups": [{"components": [{"type": "Wave Source", "interpolation": 1, "interpolation_style": 1,
                                        "keyframes": [{"position": p, "wave_data": wave(w)} for p, w in frames]}]}]}


def seconds(t):
    """Envelope stage value for a time in seconds (upstream quartic scale: time = value^4)."""
    return t ** 0.25


class Preset:
    def __init__(self, base, name, comment):
        self.d = copy.deepcopy(base)
        self.d.update(preset_name=name, author="Compatibility engine demos", preset_style="",
                      comments="Original generated demonstration preset; no commercial assets. " + comment)
        self.s = self.d["settings"]
        self.slot = 0
        self.s["wavetables"] = [wavetable("Generated saw", [(0, SAW)]) for _ in range(3)]

    def set(self, **values):
        for k, v in values.items():
            if k not in self.s:
                raise KeyError(f"unknown setting {k}")
            self.s[k] = float(v)
        return self

    def route(self, source, destination, amount, bipolar=False):
        if destination not in self.s:
            raise KeyError(f"unknown destination {destination}")
        self.slot += 1
        self.s["modulations"][self.slot - 1] = {"source": source, "destination": destination}
        self.s[f"modulation_{self.slot}_amount"] = float(amount)
        self.s[f"modulation_{self.slot}_bipolar"] = 1.0 if bipolar else 0.0
        return self

    def smooth_lfo(self, index):
        self.s["lfos"][index - 1] = {"name": "Generated sine", "num_points": 3, "points": [0.0, 1.0, 0.5, 0.0, 1.0, 1.0],
                                     "powers": [0.0, 0.0, 0.0], "smooth": True}
        return self


def write_smf(path, events, ppq=480, bpm=BPM):
    """Format-0 SMF. events: (tick, [bytes]); note-offs sort before note-ons at a tick."""
    tempo = round(60_000_000 / bpm)
    body = bytearray(b"\x00\xff\x51\x03" + tempo.to_bytes(3, "big"))
    last = 0
    for tick, data in sorted(events, key=lambda e: (e[0], 0 if (e[1][0] & 0xF0) == 0x80 else 1)):
        delta, last = tick - last, tick
        var = [delta & 0x7F]
        delta >>= 7
        while delta:
            var.insert(0, 0x80 | (delta & 0x7F))
            delta >>= 7
        body += bytes(var) + bytes(data)
    body += b"\x00\xff\x2f\x00"
    path.write_bytes(b"MThd" + struct.pack(">IHHH", 6, 0, 1, ppq) + b"MTrk" + struct.pack(">I", len(body)) + body)


def chord_events(chords, ppq=480):
    """chords: (start_beat, length_beats, [notes], velocity)."""
    ev = []
    for start, length, notes, vel in chords:
        on, off = round(start * ppq), round((start + length) * ppq)
        for n in notes:
            ev.append((on, [0x90, n, vel]))
            ev.append((off, [0x80, n, 64]))
    return ev


def read_float_wav(path):
    b = Path(path).read_bytes()
    pos, data, channels = 12, None, 2
    while pos + 8 <= len(b):
        cid, size = b[pos:pos + 4], struct.unpack_from("<I", b, pos + 4)[0]
        if cid == b"fmt ":
            tag, channels = struct.unpack_from("<HH", b, pos + 8)
            assert tag == 3
        if cid == b"data":
            data = b[pos + 8:pos + 8 + size]
        pos += 8 + size + (size & 1)
    a = array("f")
    a.frombytes(data)
    return a, channels


def write_pcm24(path, samples, channels, gain):
    out = bytearray()
    for x in samples:
        v = max(-8388608, min(8388607, round(x * gain * 8388607)))
        out += struct.pack("<i", v)[:3]
    fmt = struct.pack("<HHIIHH", 1, channels, RATE, RATE * channels * 3, channels * 3, 24)
    Path(path).write_bytes(b"RIFF" + struct.pack("<I", 4 + 8 + len(fmt) + 8 + len(out)) + b"WAVE" +
                           b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"data" + struct.pack("<I", len(out)) + out)


# ------------------------------------------------------------------ demos
def build_demos(base, midi_dir):
    demos = []

    # 1. Basic sawtooth: one generated saw cycle, no filter, no effects.
    p = Preset(base, "Demo 1 Basic Saw", "A single generated saw wave, filter and effects off.")
    p.set(osc_1_random_phase=0, osc_1_phase=0, osc_1_unison_voices=1,
          env_1_attack=seconds(0.005), env_1_decay=seconds(1.0), env_1_sustain=1.0, env_1_release=seconds(0.25))
    demos.append(("01_basic_saw", p, ["--notes", "45", "--length", "2.0", "--tail", "1.0"],
                  "A single generated sawtooth cycle on oscillator 1, MIDI note 45 (A2, 110 Hz) for 2 s. No filter or effects."))

    # 2. Filtered minor-seventh dub chord stab: plucked low-pass + dotted-eighth ping-pong
    #    echo into a dark reverb. Original offbeat pattern on C minor 7.
    p = Preset(base, "Demo 2 Dub Chord Stab", "Filtered minor-seventh stab with filtered echoes.")
    p.set(osc_1_unison_voices=3, osc_1_unison_detune=1.6, osc_1_stereo_spread=0.6, osc_1_level=0.6,
          filter_1_on=1, filter_1_model=0, filter_1_style=1, filter_1_cutoff=50, filter_1_resonance=0.35,
          filter_1_keytrack=0.25,
          env_1_attack=seconds(0.002), env_1_decay=seconds(0.32), env_1_sustain=0.0, env_1_release=seconds(0.25),
          env_2_attack=seconds(0.001), env_2_decay=seconds(0.16), env_2_sustain=0.0, env_2_release=seconds(0.2),
          delay_on=1, delay_style=2, delay_sync=2, delay_tempo=9, delay_feedback=0.62, delay_dry_wet=0.38,
          delay_filter_cutoff=72, delay_filter_spread=0.55,
          reverb_on=1, reverb_dry_wet=0.22, reverb_decay_time=1.6, reverb_size=0.65, reverb_high_shelf_gain=-4,
          chorus_on=1, chorus_dry_wet=0.25, chorus_voices=2)
    p.route("env_2", "filter_1_cutoff", 0.27)
    stab = [60 - 12, 63 - 12, 67 - 12, 70 - 12]  # C3 Eb3 G3 Bb3
    pattern = [(bar * 4 + beat + 0.5, 0.18, stab, 96 if beat % 2 else 84) for bar in range(4) for beat in range(4)
               if (bar, beat) not in ((1, 3), (3, 1))]
    mid = midi_dir / "02_dub_chord_stab.mid"
    write_smf(mid, chord_events(pattern))
    demos.append(("02_dub_chord_stab", p, ["--midi", mid, "--tail", "4.0"],
                  "C minor 7 (C3 Eb3 G3 Bb3) offbeat stabs over 4 bars at 120 BPM: plucked low-pass filter "
                  "driven by envelope 2, dotted-eighth ping-pong delay with a dark delay filter, reverb and "
                  "light chorus."))

    # 3. Warm sustained pad: two detuned saw stacks, slow attack, slow filter drift, chorus + reverb.
    p = Preset(base, "Demo 3 Warm Pad", "Slow two-oscillator pad with chorus and reverb.")
    p.set(osc_1_unison_voices=6, osc_1_unison_detune=2.2, osc_1_stereo_spread=0.9, osc_1_level=0.45,
          osc_2_on=1, osc_2_transpose=-12, osc_2_unison_voices=4, osc_2_unison_detune=1.4, osc_2_level=0.35,
          osc_2_destination=0,
          filter_1_on=1, filter_1_model=0, filter_1_style=1, filter_1_cutoff=66, filter_1_resonance=0.2,
          env_1_attack=seconds(1.6), env_1_decay=seconds(2.0), env_1_sustain=1.0, env_1_release=seconds(3.0),
          lfo_1_sync=0, lfo_1_frequency=math.log2(0.12), lfo_1_sync_type=1,
          chorus_on=1, chorus_dry_wet=0.45, chorus_mod_depth=0.6,
          reverb_on=1, reverb_dry_wet=0.38, reverb_decay_time=2.4, reverb_size=0.85, reverb_high_shelf_gain=-3)
    p.smooth_lfo(1).route("lfo_1", "filter_1_cutoff", 0.08, bipolar=True)
    demos.append(("03_warm_pad", p, ["--notes", "45,52,55,59,60", "--length", "7.0", "--tail", "5.0",
                                     "--velocity", "0.7"],
                  "A minor 9 voicing (MIDI 45 52 55 59 60 = A2 E3 G3 B3 C4) held 7 s: two saw unison stacks (one an octave down), "
                  "1.6 s attack, slow LFO filter drift, chorus and a long reverb."))

    # 4. Three-oscillator unison.
    p = Preset(base, "Demo 4 Three Osc Unison", "Three saw unison stacks at -12, 0 and +7 semitones.")
    for i, (tr, voices, det, lvl) in enumerate([(-12, 5, 1.8, 0.4), (0, 7, 2.6, 0.4), (7, 5, 1.2, 0.25)], start=1):
        p.set(**{f"osc_{i}_on": 1, f"osc_{i}_transpose": tr, f"osc_{i}_unison_voices": voices,
                 f"osc_{i}_unison_detune": det, f"osc_{i}_level": lvl, f"osc_{i}_stereo_spread": 1.0,
                 f"osc_{i}_destination": 0})
    p.set(filter_1_on=1, filter_1_model=2, filter_1_style=1, filter_1_cutoff=84, filter_1_resonance=0.25,
          env_1_attack=seconds(0.02), env_1_release=seconds(0.8))
    demos.append(("04_three_osc_unison", p, ["--notes", "50", "--length", "3.0", "--tail", "1.5"],
                  "Three oscillators, each a saw unison stack (5, 7 and 5 voices) at -12, 0 and +7 semitones, "
                  "through the ladder low-pass filter. MIDI note 50 (D3) for 3 s."))

    # 5. Custom wavetable sweep: four original keyframes scanned by a slow LFO.
    p = Preset(base, "Demo 5 Wavetable Sweep", "Original four-frame wavetable scanned by an LFO.")
    p.s["wavetables"][0] = wavetable("Generated sweep", [(0, SINE), (85, HOLLOW), (170, CLUSTER), (256, SAW)])
    p.set(osc_1_wave_frame=0, osc_1_unison_voices=2, osc_1_unison_detune=0.8, osc_1_level=0.6,
          env_1_attack=seconds(0.3), env_1_release=seconds(1.5),
          lfo_1_sync=0, lfo_1_frequency=math.log2(0.125), lfo_1_sync_type=0,
          reverb_on=1, reverb_dry_wet=0.2, reverb_decay_time=1.5)
    p.smooth_lfo(1).route("lfo_1", "osc_1_wave_frame", 1.0)
    demos.append(("05_wavetable_sweep", p, ["--notes", "36,48", "--length", "8.0", "--tail", "2.5"],
                  "A custom wavetable computed by this script (sine, hollow odd-harmonic, vocal-like cluster, saw "
                  "keyframes) swept by a 0.125 Hz LFO over one full cycle, octave C2+C3 (MIDI 36+48), light reverb."))

    # 6. Modulated chord: LFO filter movement, LFO pan, envelope on cutoff.
    p = Preset(base, "Demo 6 Modulated Chord", "Minor 9 chord with LFO filter and stereo motion.")
    p.set(osc_1_unison_voices=4, osc_1_unison_detune=1.8, osc_1_level=0.55,
          osc_2_on=1, osc_2_unison_voices=2, osc_2_transpose=12, osc_2_level=0.18, osc_2_destination=0,
          filter_1_on=1, filter_1_model=0, filter_1_style=1, filter_1_cutoff=58, filter_1_resonance=0.45,
          env_1_attack=seconds(0.15), env_1_release=seconds(2.0),
          env_2_attack=seconds(1.5), env_2_decay=seconds(3.0), env_2_sustain=0.3,
          lfo_1_sync=1, lfo_1_tempo=6, lfo_1_sync_type=0, lfo_2_sync=0, lfo_2_frequency=math.log2(0.3),
          chorus_on=1, chorus_dry_wet=0.3,
          delay_on=1, delay_style=2, delay_sync=1, delay_tempo=8, delay_feedback=0.4, delay_dry_wet=0.2,
          delay_filter_cutoff=70,
          reverb_on=1, reverb_dry_wet=0.28, reverb_decay_time=2.0, reverb_size=0.7)
    p.smooth_lfo(1).smooth_lfo(2)
    p.route("lfo_1", "filter_1_cutoff", 0.12, bipolar=True)
    p.route("env_2", "filter_1_cutoff", 0.15)
    p.route("lfo_2", "osc_1_pan", 0.6, bipolar=True)
    p.route("lfo_2", "osc_2_pan", -0.6, bipolar=True)
    demos.append(("06_modulated_chord", p, ["--notes", "41,44,51,55,60", "--length", "8.0", "--tail", "4.0",
                                            "--velocity", "0.75"],
                  "F minor 9 (MIDI 41 44 51 55 60 = F2 Ab2 Eb3 G3 C4) held 8 s: tempo-synced LFO (1 bar) on filter cutoff, a slow "
                  "envelope opening the filter, a second LFO panning the two oscillators in opposite "
                  "directions, quarter-note delay, chorus and reverb."))

    # 7. Delay and reverb: sparse muted plucks into long filtered echoes and a big reverb.
    p = Preset(base, "Demo 7 Echo Space", "Sparse plucks into long filtered echoes and reverb.")
    p.set(osc_1_unison_voices=2, osc_1_unison_detune=1.0, osc_1_level=0.6,
          filter_1_on=1, filter_1_model=0, filter_1_style=1, filter_1_cutoff=56, filter_1_resonance=0.5,
          env_1_attack=seconds(0.002), env_1_decay=seconds(0.22), env_1_sustain=0.0, env_1_release=seconds(0.2),
          env_2_attack=seconds(0.001), env_2_decay=seconds(0.12), env_2_sustain=0.0,
          delay_on=1, delay_style=2, delay_sync=2, delay_tempo=8, delay_feedback=0.74, delay_dry_wet=0.48,
          delay_filter_cutoff=64, delay_filter_spread=0.7,
          reverb_on=1, reverb_dry_wet=0.42, reverb_decay_time=3.0, reverb_size=0.95,
          reverb_high_shelf_gain=-5, reverb_pre_high_cutoff=96)
    p.route("env_2", "filter_1_cutoff", 0.3)
    hits = [(0.0, [55, 62, 65]), (3.5, [53, 60, 63]), (8.0, [55, 62, 65]), (11.5, [51, 58, 62])]
    mid = midi_dir / "07_echo_space.mid"
    write_smf(mid, chord_events([(b, 0.15, n, 100) for b, n in hits]))
    demos.append(("07_delay_reverb", p, ["--midi", mid, "--tail", "9.0"],
                  "Four sparse muted chord plucks (G minor colour) into a dotted-quarter ping-pong delay with "
                  "high feedback and a darkened filter, and a large reverb; the long tail is the effects."))

    # 8. Original MIDI chord progression with a deep-house style chord voice.
    p = Preset(base, "Demo 8 Progression", "Rounded deep chord voice for an original progression.")
    p.set(osc_1_unison_voices=3, osc_1_unison_detune=1.5, osc_1_level=0.5,
          osc_2_on=1, osc_2_transpose=-12, osc_2_level=0.2, osc_2_destination=0,
          filter_1_on=1, filter_1_model=0, filter_1_style=1, filter_1_cutoff=60, filter_1_resonance=0.3,
          env_1_attack=seconds(0.004), env_1_decay=seconds(0.6), env_1_sustain=0.35, env_1_release=seconds(0.35),
          env_2_attack=seconds(0.002), env_2_decay=seconds(0.35), env_2_sustain=0.1,
          chorus_on=1, chorus_dry_wet=0.35,
          delay_on=1, delay_style=2, delay_sync=2, delay_tempo=9, delay_feedback=0.45, delay_dry_wet=0.25,
          delay_filter_cutoff=74,
          reverb_on=1, reverb_dry_wet=0.25, reverb_decay_time=1.8, reverb_size=0.7)
    p.route("env_2", "filter_1_cutoff", 0.22)
    p.route("velocity", "filter_1_cutoff", 0.08)
    # Original 8-bar progression: Am9 - Fmaj7 - Dm9 - Em7(b5 colour avoided -> Em7), twice, with a
    # syncopated rhythm (beats 1, 2.5 and 4 of each bar; last bar sustained).
    voicings = [[45, 55, 59, 60, 64], [41, 52, 55, 57, 60], [38, 53, 57, 60, 64], [40, 50, 55, 59, 62]]
    chords = []
    for bar in range(8):
        v = voicings[bar % 4]
        if bar == 7:
            chords.append((bar * 4, 3.5, v, 92))
            continue
        for beat, length, vel in [(0.0, 0.4, 100), (1.5, 0.3, 82), (3.0, 0.7, 90)]:
            chords.append((bar * 4 + beat, length, v, vel))
    mid = midi_dir / "08_chord_progression.mid"
    write_smf(mid, chord_events(chords))
    demos.append(("08_chord_progression", p, ["--midi", mid, "--tail", "4.0"],
                  "An original 8-bar progression (A minor 9, F major 7, D minor 9, E minor 7, twice) at "
                  "120 BPM with a syncopated rhythm, played by a rounded chord voice with velocity-sensitive "
                  "filter, dotted-eighth delay, chorus and reverb."))
    return demos


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    preset_cli, render_cli, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    for sub in ("presets", "midi", "technical", "listening_safe"):
        (out / sub).mkdir(parents=True, exist_ok=True)
    base = json.loads(subprocess.check_output([str(preset_cli), "default-document"]))
    demos = build_demos(base, out / "midi")
    commands, readme, failures = [], [], 0
    readme.append("Compatibility engine listening demonstrations (P4)\n" + "=" * 52 + "\n\n"
                  "Every sound was rendered by the compatibility engine (compat-render) from presets and MIDI\n"
                  "files generated by tools/demos/make_demos.py. No other synthesizer, sample or recording\n"
                  "was used, and no factory or third-party preset was read.\n\n"
                  "technical/       untouched engine output: 32-bit float WAV, 48 kHz stereo. Peaks above\n"
                  "                 0 dBFS are possible (the engine clamps at +/-2.1) and are kept as rendered.\n"
                  "listening_safe/  the same audio multiplied by one constant per file so its peak is -6 dBFS,\n"
                  "                 saved as 24-bit PCM. Only the level differs; use these to listen.\n\n"
                  "Audio accuracy against the original synthesizer has NOT been verified (no reference\n"
                  "comparison was performed). These files show that the engine renders sound.\n\n"
                  "Pitches use standard MIDI numbering (60 = middle C = C4, 69 = A4 = 440 Hz). Notes are\n"
                  "given to compat-render as MIDI numbers because its note *names* follow the upstream\n"
                  "convention in which A and B sit below C in the same octave (A3 = 45).\n\n")
    for name, preset, args, description in demos:
        vital = out / "presets" / f"{name}.vital"
        vital.write_bytes(canonical(preset.d))
        wav, rep = out / "technical" / f"{name}.wav", out / "technical" / f"{name}.json"
        cmd = [str(render_cli), "--preset", vital, "--out", wav, "--report", rep, "--rate", str(RATE),
               "--bpm", str(int(BPM))] + [str(a) for a in args]
        shown = ["compat-render"] + [str(Path(c).relative_to(out)) if isinstance(c, Path) else
                                     (str(Path(c).relative_to(out)) if str(c).startswith(str(out)) else c) for c in cmd[1:]]
        commands.append(" ".join(shown))
        p = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
        if p.returncode != 0:
            failures += 1
            print(f"{name}: compat-render exit {p.returncode}: {p.stderr.strip()}")
            continue
        r = json.loads(rep.read_text())
        samples, channels = read_float_wav(wav)
        peak = max(abs(x) for x in samples)
        gain = 10 ** (-6 / 20) / peak
        write_pcm24(out / "listening_safe" / f"{name}_listening_safe.wav", samples, channels, gain)
        line = (f"{name}: {r['render']['frames'] / RATE:.2f} s, peak {r['render']['peak_dbfs']:+.1f} dBFS, "
                f"RMS {r['render']['rms_dbfs']:+.1f} dBFS, listening-safe gain {20 * math.log10(gain):+.1f} dB, "
                f"realtime x{r['render']['realtime_factor']:.1f}, finite={r['render']['finite']}")
        print(line)
        readme.append(f"{name}\n  {description}\n  {line}\n\n")
    (out / "COMMANDS.txt").write_text("# Run from this folder; compat-render is built from the repository "
                                      "(cmake --build build).\n# Presets and MIDI files were generated by "
                                      "tools/demos/make_demos.py.\n" + "\n".join(commands) + "\n")
    (out / "README.txt").write_text("".join(readme))
    sums = []
    for f in sorted(out.rglob("*")):
        if f.is_file() and f.name != "SHA256SUMS":
            sums.append(f"{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.relative_to(out)}")
    (out / "SHA256SUMS").write_text("\n".join(sums) + "\n")
    print(f"demos: {len(demos) - failures} rendered, {failures} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
