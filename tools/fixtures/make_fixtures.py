#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Generate original P3 presets; never reads factory or third-party assets.

Usage: make_fixtures.py CLI OUTPUT_DIRECTORY
No goldens are generated here. Tests independently compare these bytes and hashes.
"""
import base64
import copy
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import sys


def canonical(value):
    return (json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False, allow_nan=False) + "\n").encode()


def pcm(values):
    return base64.b64encode(struct.pack("<" + "h" * len(values), *values)).decode()


def wave(values):
    return base64.b64encode(struct.pack("<2048f", *values)).decode()


def line(points=None):
    points = points or [0.0, 1.0, 1.0, 0.0]
    return {"num_points": len(points) // 2, "points": points, "powers": [0.0] * (len(points) // 2),
            "smooth": False, "name": "Generated line"}


def generate(cli, output):
    output.mkdir(parents=True, exist_ok=True)
    base = json.loads(subprocess.check_output([cli, "default-document"]))
    # Replace engine-generated default noise with an original integer sequence.
    state = 9173
    noise = []
    for _ in range(512):
        state = (1664525 * state + 1013904223) & 0xFFFFFFFF
        noise.append((state >> 16) - 32768)
    base["settings"]["sample"] = {"name": "Generated noise", "length": 512, "sample_rate": 48000, "samples": pcm(noise)}
    base.update(author="Compatibility engine tests", comments="Original generated fixture; no commercial assets")
    fixtures, valid, malformed = {}, [], []

    def save(name, document, tier=1):
        document["preset_name"] = name
        fixtures[f"{name}.vital"] = canonical(document)
        valid.append({"file": f"{name}.vital", "tier": tier})

    def modified(name, controls=None, tier=1, version="1.0.6"):
        d = copy.deepcopy(base)
        d["synth_version"] = version
        d["settings"].update(controls or {})
        save(name, d, tier)
        return d

    modified("init")
    modified("osc_basic", {"osc_1_random_phase": 0.0, "osc_1_phase": 0.25})
    modified("osc_three_unison", {f"osc_{i}_{k}": v for i in range(1, 4)
                                for k, v in [("on", 1.0), ("unison_voices", 4.0), ("random_phase", 0.0)]})
    sine = [math.sin(2 * math.pi * i / 2048) for i in range(2048)]
    saw = [2 * i / 2047 - 1 for i in range(2048)]
    d = copy.deepcopy(base)
    wt = d["settings"]["wavetables"][0]
    wt["name"] = "Generated sine to saw"
    wt["groups"] = [{"components": [{"type": "Wave Source", "interpolation": 0, "interpolation_style": 1,
                                     "keyframes": [{"position": 0, "wave_data": wave(sine)},
                                                   {"position": 256, "wave_data": wave(saw)}]}]},
                    {"components": [{"type": "Line Source", "num_points": 3, "interpolation_style": 1,
                                     "keyframes": [{"position": 0, "pull_power": 0.0, "line": line([0, 1, .5, 0, 1, 1])},
                                                   {"position": 256, "pull_power": 0.0, "line": line([0, 1, .5, .5, 1, 0])}]}]}]
    save("wavetable_custom", d)
    custom = copy.deepcopy(d)
    d = copy.deepcopy(base)
    audio = pcm([int(12000 * math.sin(2 * math.pi * (i / 64 + i * i / 500000))) for i in range(8192)])
    component = {"type": "Audio File Source", "window_size": 1024.0, "normalize_gain": False,
                 "normalize_mult": True, "audio_file": audio, "audio_sample_rate": 48000, "fade_style": 0,
                 "phase_style": 0, "random_seed": 4, "interpolation_style": 1,
                 "keyframes": [{"position": p, "start_position": s, "window_fade": 1.0, "window_size": 1024.0}
                               for p, s in [(0, 0.0), (256, 4096.0)]]}
    d["settings"]["wavetables"][0]["groups"] = [{"components": [component]}]
    save("wavetable_filesource", d)
    filesource = copy.deepcopy(d)
    modified("sample_osc", {"osc_1_on": 0.0, "sample_on": 1.0, "sample_loop": 1.0,
                           "sample": {**base["settings"]["sample"], "samples_stereo": pcm(list(reversed(noise)))}})
    modified("filters_each", {"filter_1_on": 1.0, "filter_2_on": 1.0, "filter_fx_on": 1.0,
                              "filter_1_model": 0.0, "filter_2_model": 3.0, "filter_fx_model": 6.0})
    for model in range(7):
        modified(f"filter_model_{model}", {"filter_1_on": 1.0, "filter_1_model": float(model)})
    modified("mod_matrix", {"modulations": [{"source": "lfo_1", "destination": "osc_1_level", "line_mapping": line()},
                                            {"source": "env_2", "destination": "filter_1_cutoff"},
                                            {"source": "random_1", "destination": "osc_1_pan"}],
                            "modulation_1_amount": .4, "modulation_2_amount": .25, "modulation_3_amount": .1})
    modified("fx_chain", {f"{effect}_on": 1.0 for effect in ["chorus", "compressor", "delay", "distortion", "eq", "filter_fx", "flanger", "phaser", "reverb"]})
    modified("oversampling_4x", {"oversampling": 2.0})
    modified("random_phase", {"osc_1_random_phase": 1.0, "osc_1_unison_voices": 8.0})
    d = copy.deepcopy(base)
    d["synth_version"] = "0.7.0"
    d["settings"].update(osc_1_spectral_morph_type=9.0, osc_1_spectral_morph_amount=.2, flanger_center=0.0)
    for table in d["settings"]["wavetables"]: table["version"] = "0.7.0"
    save("version_0_x", d)
    modified("version_1_5", {"osc_1_stack_style": 5.0}, 2, "1.5.0")
    modified("version_1_6", {"custom_warps": [], "random_values": [{"seed": 4} for _ in range(8)],
                             "modulation_1_ramp_up": -10.0, "modulation_1_ramp_down": -10.0,
                             "osc_1_spectral_morph_phase": .5}, 2, "1.6.0")
    modified("tier_3", {"osc_1_stack_style": 4.0, "custom_warps": [{"original_test": True}],
                        "osc_1_spectral_morph_type": 100.0}, 3, "1.6.0")
    modified("normalize", {"oversampling": 30.0, "osc_1_unison_voices": 2.3, "osc_1_level": -1.0})

    d = copy.deepcopy(base)
    modifiers = []
    for kind, fields, frame in [
        ("Phase Shift", {"style": 0}, {"phase": .5, "mix": .5}),
        ("Wave Window", {"window_shape": 0}, {"left_position": .1, "right_position": .9}),
        ("Frequency Filter", {"style": 0, "normalize": True}, {"cutoff": 5.0, "shape": .5}),
        ("Slew Limiter", {}, {"up_run_rise": .1, "down_run_rise": .1}),
        ("Wave Folder", {}, {"fold_boost": 2.0}),
        ("Wave Warp", {"horizontal_asymmetric": False, "vertical_asymmetric": False}, {"horizontal_power": 1.0, "vertical_power": 1.0})]:
        modifiers.append({"type": kind, **fields, "keyframes": [{"position": 0, **frame}]})
    d["settings"]["wavetables"][0]["groups"][0]["components"].extend(modifiers)
    d["settings"]["wavetables"][1]["groups"][0]["components"][0]["type"] = "Shepard Tone Source"
    save("wavetable_modifiers", d)

    # P6 T-ROUNDTRIP: keys this engine does not know, at every level, must survive export
    # verbatim. Kept out of "valid" (no T-LOAD golden); listed under "roundtrip".
    d = copy.deepcopy(custom)
    d["preset_name"] = "unknown_keys"
    d["x_test_top_level"] = {"note": "unknown top-level key", "values": [1, 2.5, None, True, {"k": "v"}]}
    s = d["settings"]
    s["x_test_setting_number"] = 0.25
    s["x_test_setting_object"] = {"flag": False, "list": []}
    s["modulations"] = [{"source": "lfo_1", "destination": "filter_1_cutoff",
                         "line_mapping": line([0.0, 1.0, 0.5, 0.2, 1.0, 0.0]), "x_test_modulation": [1, 2, 3]},
                        {"source": "env_2", "destination": "osc_1_level", "line_mapping": line()}]
    s["modulations"][0]["line_mapping"]["x_test_line_mapping"] = "kept"
    s["modulation_1_amount"], s["modulation_2_amount"] = 0.3, 0.2
    s["lfos"][0]["x_test_lfo"] = "kept"
    s["sample"]["x_test_sample"] = {"n": 1}
    s["wavetables"][0]["x_test_wavetable"] = {"a": 1}
    s["wavetables"][0]["groups"][0]["x_test_group"] = 7
    s["wavetables"][0]["groups"][0]["components"][0]["x_test_component"] = None
    s["wavetables"][0]["groups"][0]["components"][0]["keyframes"][0]["x_test_keyframe"] = 1.5
    s["wavetables"][0]["groups"][1]["components"][0]["keyframes"][1]["line"]["x_test_nested_line"] = [0]
    unknown_paths = ["/x_test_top_level", "/settings/x_test_setting_number", "/settings/x_test_setting_object",
                     "/settings/modulations/0/x_test_modulation",
                     "/settings/modulations/0/line_mapping/x_test_line_mapping", "/settings/lfos/0/x_test_lfo",
                     "/settings/sample/x_test_sample", "/settings/wavetables/0/x_test_wavetable",
                     "/settings/wavetables/0/groups/0/x_test_group",
                     "/settings/wavetables/0/groups/0/components/0/x_test_component",
                     "/settings/wavetables/0/groups/0/components/0/keyframes/0/x_test_keyframe",
                     "/settings/wavetables/0/groups/1/components/0/keyframes/1/line/x_test_nested_line"]
    fixtures["roundtrip/unknown_keys.vital"] = canonical(d)
    roundtrip = [{"file": "roundtrip/unknown_keys.vital", "unknown_paths": unknown_paths,
                  "same_value_paths": ["/settings/modulations/1/line_mapping"]}]

    tiny = {"synth_version": "1.0.6", "settings": {}}
    def bad(name, code, path, change=None, source=tiny, raw=None, stage=None):
        doc = copy.deepcopy(source)
        if change: change(doc)
        file = f"malformed/{name}.vital"
        fixtures[file] = raw if raw is not None else canonical(doc)
        entry = {"file": file, "code": code, "path": path}
        if stage: entry["stage"] = stage
        malformed.append(entry)

    def setting(key, value):
        return lambda d: d["settings"].update({key: value})

    bad("not_object", "document.not_object", "", raw=b"[]")
    bad("missing_version", "version.missing", "/synth_version", lambda d: d.pop("synth_version"))
    bad("version_type", "version.not_string", "/synth_version", lambda d: d.update(synth_version=1))
    bad("version_malformed", "version.malformed", "/synth_version", lambda d: d.update(synth_version="1.0"))
    bad("version_2_0", "version.unsupported_future", "/synth_version", lambda d: d.update(synth_version="2.0.0"))
    # A separate tier-4 fixture is convenient for users of the CLI.
    fixtures["version_2_0.vital"] = fixtures["malformed/version_2_0.vital"]
    bad("settings_missing", "settings.missing", "/settings", lambda d: d.pop("settings"))
    bad("settings_type", "settings.not_object", "/settings", lambda d: d.update(settings=[]))
    bad("metadata_type", "metadata.field_type", "/author", lambda d: d.update(author=1))
    bad("metadata_long", "metadata.too_long", "/author", lambda d: d.update(author="a" * 65537))
    for name, raw, code in [("json", b"{", "json.syntax"), ("overflow", b"1e999", "json.number_overflow"),
                            ("negative_overflow", b"-1e999", "json.number_overflow"), ("nan", b"NaN", "json.non_finite_literal"),
                            ("infinity", b"Infinity", "json.non_finite_literal"), ("negative_infinity", b"-Infinity", "json.syntax")]:
        text = b'{"synth_version":"1.0.6","settings":{"osc_1_level":' + raw + b'}}' if name != "json" else raw
        bad(name, code, "", raw=text)
    bad("control_float_overflow", "control.out_of_float_range", "/settings/osc_1_level", setting("osc_1_level", 1e39))
    bad("control_boolean", "control.not_number", "/settings/osc_1_level", setting("osc_1_level", True))
    bad("duplicate_key", "json.duplicate_key", "", raw=b'{"synth_version":"1.0.6","synth_version":"1.0.6","settings":{}}')
    bad("bom", "json.bom", "", raw=b"\xef\xbb\xbf" + canonical(tiny))
    bad("invalid_utf8", "json.invalid_utf8", "", raw=b'{"synth_version":"1.0.6","settings":{},"author":"\xc0\xaf"}')
    bad("too_deep", "json.too_deep", "", raw=b"[" * 66 + b"0" + b"]" * 66)
    for key, limit, area in [("modulations", 64, "modulations"), ("lfos", 8, "lfos"), ("wavetables", 3, "wavetables")]:
        bad(key + "_type", area + ".not_array", "/settings/" + key, setting(key, {}))
        bad(key + "_excess", area + ".too_many", "/settings/" + key, setting(key, [{}] * (limit + 1)))
    bad("modulation_type", "modulation.not_object", "/settings/modulations/0", setting("modulations", [0]))
    bad("modulation_missing", "modulation.missing_field", "/settings/modulations/0/destination", setting("modulations", [{"source": "lfo_1"}]))
    bad("modulation_field_type", "modulation.field_type", "/settings/modulations/0/source", setting("modulations", [{"source": 1, "destination": ""}]))
    for n in [0, -1, 101]:
        bad(f"line_points_{n}", "line.num_points_range", "/settings/lfos/0/num_points", setting("lfos", [{**line(), "num_points": n}]))
    for key, val, code, suffix in [("points", [0], "line.points_length", "/points"),
                                  ("powers", [], "line.powers_length", "/powers"),
                                  ("points", [-1, 0, 1, 0], "line.x_range", "/points/0"),
                                  ("points", [1, 0, 0, 0], "line.x_order", "/points/2"),
                                  ("points", [0, 17, 1, 0], "line.y_range", "/points/1"),
                                  ("powers", [51, 0], "line.power_range", "/powers/0"),
                                  ("smooth", 1, "line.field_type", "/smooth")]:
        bad("line_" + code.split(".")[1], code, "/settings/lfos/0" + suffix, setting("lfos", [{**line(), key: val}]))
    sample = base["settings"]["sample"]
    for key, val, code in [("length", 10000001, "sample.field_range"), ("length", .5, "sample.not_integer"),
                          ("sample_rate", -1, "sample.field_range"), ("samples", "AAAA", "sample.decoded_length"),
                          ("samples_stereo", "", "sample.decoded_length"), ("samples", "!" * 1366 + "==", "sample.base64_invalid")]:
        bad("sample_" + key + "_" + code.split(".")[1], code, "/settings/sample/" + key, setting("sample", {**sample, key: val}))
    huge = {"name": "Budget test", "length": 2000000, "sample_rate": 48000, "samples": "AAAA" * 1333333 + "AA==", "samples_stereo": "AAAA" * 1333333 + "AA=="}
    bad("memory_budget", "resources.memory_budget", "/settings", setting("sample", huge))
    wp = "/settings/wavetables/0/groups/0/components/0"
    def table_change(key, value):
        return lambda d: d["settings"]["wavetables"][0]["groups"][0]["components"][0].update({key: value})
    bad("unknown_component", "wavetable.unknown_component_type", wp + "/type", table_change("type", "Unknown"), base)
    source = base["settings"]["wavetables"][0]["groups"][0]["components"][0]
    keyframe = source["keyframes"][0]
    for name, key, val, code in [("keyframe_position", "position", 300, "wavetable.keyframe_position_range"),
                                ("short_wave", "wave_data", "AAAA", "wavetable.wave_data.decoded_length"),
                                ("bad_padding", "wave_data", "=A" + keyframe["wave_data"][2:], "wavetable.wave_data.base64_invalid"),
                                ("bad_base64", "wave_data", "!" * 10923 + "=", "wavetable.wave_data.base64_invalid")]:
        bad(name, code, wp + "/keyframes/0/" + key, table_change("keyframes", [{**keyframe, key: val}]), base)
    for name, bits in [("embedded_nan", 0x7FC00000), ("embedded_inf", 0x7F800000), ("embedded_negative_inf", 0xFF800000)]:
        data = base64.b64encode(struct.pack("<I", bits) + b"\0" * 8188).decode()
        bad(name, "wavetable.wave_data.embedded_non_finite", wp + "/keyframes/0/wave_data", table_change("keyframes", [{**keyframe, "wave_data": data}]), base)
    bad("wave_magnitude", "wavetable.wave_data.embedded_out_of_range", wp + "/keyframes/0/wave_data",
        table_change("keyframes", [{**keyframe, "wave_data": wave([1e7] * 2048)}]), base)
    bad("duplicate_positions", "wavetable.keyframe_position_duplicate", wp + "/keyframes/1/position", table_change("keyframes", [keyframe, keyframe]), base)
    bad("keyframes_type", "wavetable.keyframes_not_array", wp + "/keyframes", table_change("keyframes", {}), base)
    bad("keyframes_excess", "wavetable.too_many_keyframes", wp + "/keyframes", table_change("keyframes", [keyframe] * 258), base)
    for name, key, val, code, source_doc in [("file_odd", "audio_file", "AA==", "wavetable.audio_file_odd_length", filesource),
                                            ("window_zero", "window_size", 0, "wavetable.field_range", filesource),
                                            ("phase_style", "phase_style", 3, "wavetable.field_range", filesource),
                                            ("groups_excess", None, None, "wavetable.too_many_groups", base)]:
        if key:
            bad(name, code, wp + "/" + key, table_change(key, val), source_doc)
        else:
            bad(name, code, "/settings/wavetables/0/groups", lambda d: d["settings"]["wavetables"][0].update(groups=[{}] * 17), base)
    for name, key, val, code in [("negative_start", "start_position", -1, "wavetable.field_range"),
                                ("index_overflow", "start_position", 1e8, "wavetable.file_source_index_overflow"),
                                ("fade_singularity", "window_fade", 1 / 2048, "wavetable.fade_singularity")]:
        comp = copy.deepcopy(component)
        comp["keyframes"][0][key] = val
        if name == "index_overflow": comp["window_size"] = .001
        bad(name, code, wp + "/keyframes/0/" + key, lambda d, comp=comp: d["settings"]["wavetables"][0]["groups"][0].update(components=[comp]), filesource)
    bad("legacy_wavetable", "wavetable.legacy_format_unsupported", "/settings/wavetables/0/version",
        lambda d: d["settings"]["wavetables"][0].update(version="0.3.8"), base)
    bad("legacy_line", "wavetable.legacy_line_source_unsupported", "/settings/wavetables/0/groups/1/components/0",
        lambda d: d["settings"]["wavetables"][0].update(version="0.7.0"), custom)
    d = copy.deepcopy(base)
    d["synth_version"] = "0.4.6"
    d["settings"].update(osc_1_distortion_type=8.0, osc_1_distortion_amount=-1.0)
    bad("post_upgrade_nan", "upgrade.non_finite", "/settings/osc_1_distortion_amount", source=d, stage="validate_upgraded")
    d = copy.deepcopy(base)
    d["synth_version"] = "0.4.9"
    d["settings"].update({key: 0.0 for key in ["sub_on", "sub_level", "sub_pan", "sub_transpose", "sub_tune", "sub_waveform", "sub_direct_out", "filter_1_sub_input", "filter_2_sub_input", "filter_1_osc1_input", "filter_2_osc1_input", "filter_1_osc2_input", "filter_2_osc2_input", "filter_1_sample_input", "filter_2_sample_input", "chorus_damping"]})
    bad("post_upgrade_four_tables", "wavetables.too_many", "/settings/wavetables", source=d, stage="validate_upgraded")
    bad("legacy_number", "upgrade.implausible_value", "/settings/filter_1_model", setting("filter_1_model", 1e8), {"synth_version": "0.7.0", "settings": {}})
    bad("legacy_negative_order", "upgrade.effect_chain_order_range", "/settings/effect_chain_order", setting("effect_chain_order", -1), {"synth_version": "0.3.0", "settings": {}})
    comp = copy.deepcopy(component)
    comp["keyframes"][0]["window_fade"] = 0.0
    comp["keyframes"][1]["window_fade"] = 0.1
    bad("interpolated_fade", "wavetable.fade_singularity", wp + "/keyframes",
        lambda d: d["settings"]["wavetables"][0]["groups"][0].update(components=[comp]), filesource)
    bad("future_wavetable", "wavetable.unsupported_future_version", "/settings/wavetables/0/version",
        lambda d: d["settings"]["wavetables"][0].update(version="2.0.0"), base)
    bad("sample_type", "sample.not_object", "/settings/sample", setting("sample", []))
    bad("sample_missing", "sample.missing_field", "/settings/sample/samples", setting("sample", {"length": 1, "sample_rate": 48000}))
    bad("line_type", "line.not_object", "/settings/lfos/0", setting("lfos", [0]))
    bad("line_missing", "line.missing_field", "/settings/lfos/0/points", setting("lfos", [{"num_points": 2, "powers": [0, 0]}]))
    bad("components_excess", "wavetable.too_many_components", "/settings/wavetables/0/groups/0/components",
        lambda d: d["settings"]["wavetables"][0]["groups"][0].update(components=[source] * 17), base)
    bad("line_count_mismatch", "wavetable.line_point_count_mismatch", "/settings/wavetables/0/groups/1/components/0/keyframes/0/line/num_points",
        lambda d: d["settings"]["wavetables"][0]["groups"][1]["components"][0]["keyframes"][0].update(line=line()), custom)
    for kind, fields, key, value in [("Phase Shift", {"style": 0}, "mix", 1000),
                                      ("Frequency Filter", {"style": 0, "normalize": True}, "shape", 1000)]:
        comp = {"type": kind, **fields, "keyframes": [{"position": 0, "phase": 0, "mix": 1, "shape": .5, "cutoff": 4, key: value}]}
        bad("unsafe_" + key, "wavetable.field_range", wp + "/keyframes/0/" + key,
            lambda d, comp=comp: d["settings"]["wavetables"][0]["groups"][0].update(components=[comp]), base)
    # P8 T-PARITY / T-DSP: original fixtures that cover each engine area separately, kept
    # under parity/ and listed under "parity" (not "valid", so the P3-P7 goldens and suites
    # are unchanged). Fixed oscillator phases (random_phase 0) unless randomness is the
    # feature under test; seeds are controlled by --deterministic in the comparisons.
    parity = []
    pbase = copy.deepcopy(base)
    pbase["settings"].update({f"osc_{i}_random_phase": 0.0 for i in range(1, 4)})

    def par(name, group, controls=None, source=None, dsp=None, tier=1, version="1.0.6"):
        d = copy.deepcopy(source if source is not None else pbase)
        d["synth_version"] = version
        d["settings"].update(controls or {})
        d["preset_name"] = name
        file = f"parity/{name}.vital"
        fixtures[file] = canonical(d)
        entry = {"file": file, "tier": tier, "group": group}
        if dsp: entry["dsp"] = dsp
        parity.append(entry)
        return d

    def connections(pairs):
        mods = [{"source": src, "destination": dst} for src, dst, _ in pairs]
        amounts = {f"modulation_{i + 1}_amount": amount for i, (_, _, amount) in enumerate(pairs)}
        return {"modulations": mods, **amounts}

    # Oscillator: every spectral morph, every phase-distortion (warp) type, every unison stack.
    for t in range(1, 12):
        par(f"osc_morph_{t}", "osc", {"osc_1_spectral_morph_type": float(t), "osc_1_spectral_morph_amount": .6})
    for t in range(1, 13):
        extra = {"osc_2_on": 1.0, "osc_2_level": .5, "osc_2_transpose": 7.0, "osc_3_on": 1.0, "osc_3_level": .4,
                 "osc_3_transpose": -12.0} if t in (7, 8, 10, 11) else {}
        if t in (9, 12): extra = {"sample_on": 1.0, "sample_level": .5}
        par(f"osc_warp_{t}", "osc", {"osc_1_distortion_type": float(t), "osc_1_distortion_amount": .6, **extra})
    for style in range(1, 11):
        par(f"osc_stack_{style}", "osc", {"osc_1_unison_voices": 4.0, "osc_1_stack_style": float(style)})
    par("osc_unison_16", "osc", {"osc_1_unison_voices": 16.0, "osc_1_unison_detune": 6.0, "osc_1_spectral_unison": 0.0,
                                 "osc_1_unison_blend": .4, "osc_1_stereo_spread": .8, "osc_1_detune_power": -2.0})
    par("osc_pitch_level", "osc", {"osc_1_transpose": -12.0, "osc_1_tune": .37, "osc_1_pan": -.5, "osc_1_level": .5,
                                   "osc_1_phase": .1}, dsp=["pitch"])
    par("osc_fixed_pitch", "osc", {"osc_1_midi_track": 0.0, "osc_1_transpose": 5.0})
    for dest in (1, 2, 3, 4):
        par(f"osc_destination_{dest}", "osc", {"osc_1_destination": float(dest), "filter_1_on": 1.0, "filter_2_on": 1.0,
                                               "filter_2_model": 2.0, "filter_1_cutoff": 70.0, "filter_2_cutoff": 80.0,
                                               "delay_on": 1.0})
    par("osc_three_mix", "osc", {"osc_2_on": 1.0, "osc_2_transpose": 7.0, "osc_2_tune": .05, "osc_2_spectral_morph_type": 2.0,
                                 "osc_3_on": 1.0, "osc_3_transpose": -12.0, "osc_3_distortion_type": 4.0, "osc_3_level": .5})
    # Wavetables: frame position, spread and interpolation over the original sine-to-saw table.
    par("wt_frame", "wavetable", {"osc_1_wave_frame": 128.0}, custom)
    par("wt_frame_spread", "wavetable", {"osc_1_unison_voices": 4.0, "osc_1_frame_spread": 40.0, "osc_1_wave_frame": 60.0}, custom)
    par("wt_smooth_interpolation", "wavetable", {"osc_1_smooth_interpolation": 1.0, "osc_1_wave_frame": 100.0}, custom)
    sweep = {"env_2_attack": 1.316, "env_2_attack_power": 0.0, "env_2_sustain": 1.0, "osc_1_random_phase": 0.0,
             **connections([("env_2", "osc_1_wave_frame", 1.0)])}
    par("wt_position_sweep", "wavetable", sweep, custom, dsp=["wavetable_centroid"])
    par("wt_filesource_sweep", "wavetable", sweep, filesource, dsp=["wavetable_centroid"])
    d = copy.deepcopy(filesource)
    for style_key, value in [("phase_style", 1), ("fade_style", 1)]:
        d["settings"]["wavetables"][0]["groups"][0]["components"][0][style_key] = value
    d["settings"]["osc_1_random_phase"] = 0.0
    par("wt_filesource_styles", "wavetable", {"osc_1_wave_frame": 200.0}, d)
    # Filters: every model and style (synth filter 1), and a cutoff sweep per model.
    styles = {0: 5, 1: 5, 2: 5, 3: 5, 4: 2, 5: 3, 6: 6, 7: 2}
    for model, count in styles.items():
        for style in range(count):
            par(f"filter_m{model}_s{style}", "filter", {"filter_1_on": 1.0, "filter_1_model": float(model),
                                                        "filter_1_style": float(style), "filter_1_cutoff": 72.0,
                                                        "filter_1_resonance": .6, "filter_1_drive": 6.0, "filter_1_blend": .7,
                                                        "filter_1_keytrack": .3, "filter_1_formant_x": .3,
                                                        "filter_1_formant_y": .7, "filter_1_formant_transpose": 3.0,
                                                        "filter_1_formant_spread": .2})
    for model in range(8):
        par(f"filter_sweep_m{model}", "filter", {"filter_1_on": 1.0, "filter_1_model": float(model), "filter_1_cutoff": 64.0,
                                                 "filter_1_resonance": .4, "lfo_1_sync": 0.0, "lfo_1_frequency": 0.0,
                                                 **connections([("lfo_1", "filter_1_cutoff", .5)])}, dsp=["filter_sweep"])
    par("filter_serial", "filter", {"filter_1_on": 1.0, "filter_2_on": 1.0, "filter_2_filter_input": 1.0, "filter_1_model": 1.0,
                                    "filter_2_model": 2.0, "filter_2_style": 1.0, "filter_1_cutoff": 90.0, "filter_2_cutoff": 70.0})
    # Modulation: rate, macros, every source family, mapping options and envelopes.
    par("mod_lfo_rate", "mod", {"lfo_1_sync": 0.0, "lfo_1_frequency": 1.0, **connections([("lfo_1", "osc_1_level", .5)])},
        dsp=["lfo_rate"])
    for value in (0, 1):
        par(f"mod_macro_{value}", "mod", {"filter_1_on": 1.0, "filter_1_cutoff": 40.0, "macro_control_1": float(value),
                                          **connections([("macro_control_1", "filter_1_cutoff", .6)])}, dsp=["macro"])
    sources = [f"env_{i}" for i in range(2, 7)] + [f"lfo_{i}" for i in range(1, 9)] + [f"random_{i}" for i in range(1, 5)] + \
              [f"macro_control_{i}" for i in range(1, 5)] + ["velocity", "note", "note_in_octave", "aftertouch", "slide", "lift",
                                                            "mod_wheel", "pitch_wheel", "random", "stereo"]
    targets = ["osc_1_level", "osc_1_pan", "osc_1_tune", "osc_1_wave_frame", "osc_1_spectral_morph_amount",
               "osc_1_distortion_amount", "osc_2_level", "filter_1_cutoff", "filter_1_resonance", "filter_1_drive",
               "filter_2_cutoff", "delay_dry_wet", "reverb_dry_wet", "chorus_dry_wet", "osc_2_tune", "osc_1_unison_detune"]
    pairs = [(src, targets[i % len(targets)], round(.1 + .05 * (i % 5), 2)) for i, src in enumerate(sources)]
    controls = {"osc_1_spectral_morph_type": 1.0, "osc_1_distortion_type": 4.0, "osc_2_on": 1.0, "osc_2_level": .3,
                "filter_1_on": 1.0, "filter_2_on": 1.0, "delay_on": 1.0, "reverb_on": 1.0, "chorus_on": 1.0,
                "macro_control_1": .3, "macro_control_2": .6, "macro_control_3": .9, "macro_control_4": .1,
                **{f"lfo_{i}_sync_type": float(i % 6) for i in range(1, 7)}, "lfo_7_sync": 4.0, "lfo_8_sync": 2.0,
                **{f"random_{i}_style": float(i - 1) for i in range(1, 5)}, "random_2_stereo": 1.0,
                **{f"env_{i}_attack": .2 * i for i in range(2, 7)}, **connections(pairs)}
    d = par("mod_sources", "mod", controls)
    lfo_shapes = [[0, 1, 1, 0], [0, 0, .5, 0, .5, 1, 1, 1], [0, 1, .25, 0, .5, .5, .75, .2, 1, 1]]
    for i, points in enumerate(lfo_shapes):
        d["settings"]["lfos"][i + 1] = {**line(points), "smooth": i == 2, "powers": [float(i - 1)] * (len(points) // 2)}
    fixtures["parity/mod_sources.vital"] = canonical(d)
    mapping = connections([("lfo_1", "filter_1_cutoff", .5), ("env_2", "osc_1_level", -.4), ("lfo_2", "osc_1_pan", .7),
                           ("lfo_3", "modulation_1_amount", .5), ("env_3", "osc_1_tune", .3)])
    mapping["modulations"][0]["line_mapping"] = line([0.0, 1.0, .3, .2, 1.0, .6])
    mapping.update({"modulation_1_bipolar": 1.0, "modulation_1_power": 3.0, "modulation_2_power": -4.0,
                    "modulation_3_stereo": 1.0, "modulation_5_bypass": 1.0, "filter_1_on": 1.0})
    par("mod_mapping", "mod", mapping)
    par("mod_envelopes", "mod", {"env_1_delay": .3, "env_1_hold": .4, "env_1_attack": .5, "env_1_attack_power": 3.0,
                                 "env_1_decay": .9, "env_1_decay_power": -4.0, "env_1_sustain": .4, "env_1_release": .9,
                                 "env_1_release_power": 2.0, "env_2_delay": .2, "env_2_hold": .3, "filter_1_on": 1.0,
                                 **connections([("env_2", "filter_1_cutoff", .5)])})
    # Effects, each alone with non-default settings; then the full chain in another order.
    par("fx_dry", "fx", {}, dsp=["fx_dry"])
    par("fx_chorus", "fx", {"chorus_on": 1.0, "chorus_feedback": .6, "chorus_dry_wet": .6, "chorus_sync": 0.0,
                            "chorus_frequency": -2.0, "chorus_voices": 3.0})
    for bands in range(4):
        par(f"fx_compressor_b{bands}", "fx", {"compressor_on": 1.0, "compressor_enabled_bands": float(bands),
                                              "compressor_attack": .3, "compressor_release": .6})
    for style in range(4):
        par(f"fx_delay_s{style}", "fx", {"delay_on": 1.0, "delay_style": float(style), "delay_feedback": .6,
                                         "delay_dry_wet": .5, "delay_tempo": 7.0}, dsp=["fx_tail"])
    for kind in range(6):
        par(f"fx_distortion_t{kind}", "fx", {"distortion_on": 1.0, "distortion_type": float(kind), "distortion_drive": 12.0,
                                             "distortion_filter_order": float(kind % 3), "distortion_mix": .8})
    par("fx_eq", "fx", {"eq_on": 1.0, "eq_low_mode": 1.0, "eq_low_cutoff": 50.0, "eq_band_gain": 9.0, "eq_band_cutoff": 75.0,
                        "eq_high_mode": 1.0, "eq_high_cutoff": 110.0, "eq_high_gain": -6.0})
    for model in range(8):
        par(f"fx_filter_m{model}", "fx", {"filter_fx_on": 1.0, "filter_fx_model": float(model), "filter_fx_cutoff": 70.0,
                                          "filter_fx_resonance": .6})
    par("fx_flanger", "fx", {"flanger_on": 1.0, "flanger_feedback": .7, "flanger_sync": 0.0, "flanger_frequency": -1.0})
    par("fx_phaser", "fx", {"phaser_on": 1.0, "phaser_feedback": .7, "phaser_sync": 0.0, "phaser_frequency": -1.0})
    par("fx_reverb", "fx", {"reverb_on": 1.0, "reverb_size": .8, "reverb_decay_time": 1.0, "reverb_dry_wet": .5}, dsp=["fx_tail"])
    all_fx = {f"{effect}_on": 1.0 for effect in ["chorus", "compressor", "delay", "distortion", "eq", "filter_fx", "flanger", "phaser", "reverb"]}
    par("fx_chain_reordered", "fx", {**all_fx, "effect_chain_order": 362879.0}, dsp=["fx_order"])
    # Samples: a generated 44.1 kHz stereo tone at its own pitch (resampled to 48 kHz by the
    # engine), and a key-tracked, bouncing loop.
    tone_l, tone_r = [], []
    for i in range(44100):
        t = i / 44100
        env = math.exp(-2.5 * t)
        tone_l.append(int(16000 * env * (math.sin(2 * math.pi * 220 * t) + .5 * math.sin(2 * math.pi * 660 * t))))
        tone_r.append(int(16000 * env * (math.sin(2 * math.pi * 220 * t + .3) + .3 * math.sin(2 * math.pi * 440 * t))))
    tone = {"name": "Generated tone", "length": 44100, "sample_rate": 44100, "samples": pcm(tone_l), "samples_stereo": pcm(tone_r)}
    sample_controls = {"osc_1_on": 0.0, "sample_on": 1.0, "sample": tone, "env_1_attack": 0.0, "env_1_sustain": 1.0}
    par("sample_tone", "sample", {**sample_controls, "sample_loop": 0.0, "sample_keytrack": 0.0}, dsp=["sample_correlation"])
    par("sample_keytrack", "sample", {**sample_controls, "sample_keytrack": 1.0, "sample_transpose": 12.0, "sample_bounce": 1.0,
                                      "sample_loop": 1.0, "sample_destination": 0.0, "filter_1_on": 1.0})
    # Oversampling off and 8x (4x is the valid fixture oversampling_4x); 2x is the default.
    par("os_1x", "os", {"oversampling": 0.0})
    par("os_8x", "os", {"oversampling": 3.0}, dsp=["oversampling_cpu"])
    # Voice handling with a four-note chord: mono legato glide, voice stealing, velocity.
    par("voice_mono_legato", "voice", {"polyphony": 1.0, "legato": 1.0, "portamento_time": -2.0, "portamento_slope": 2.0})
    par("voice_steal", "voice", {"polyphony": 2.0, "voice_priority": 2.0})
    par("voice_velocity", "voice", {"velocity_track": 1.0, "voice_tune": .2, "voice_transpose": -5.0, "voice_amplitude": .7,
                                    "stereo_mode": 1.0})
    # Newer 1.x presets (tier 2 and 3; REF-A refuses them, REF-B loads them): every 1.5-era
    # unison stack style with four voices, so the renumbering and the two approximations
    # (Octave + 7, Sub Harmonics) are audible, and a complex preset saved as 1.5.0.
    for style in range(13):
        par(f"v15_stack_{style}", "newer", {"osc_1_unison_voices": 4.0, "osc_1_stack_style": float(style)},
            tier=3 if style in (4, 12) else 2, version="1.5.0")
    par("v16_complex", "newer", {"osc_1_unison_voices": 3.0, "osc_1_stack_style": 6.0, "osc_2_on": 1.0, "osc_2_transpose": 12.0,
                                 "osc_2_level": .3, "filter_1_on": 1.0, "filter_1_cutoff": 60.0, "delay_on": 1.0,
                                 "reverb_on": 1.0, "reverb_dry_wet": .3, "random_values": [{"seed": 4} for _ in range(8)],
                                 "custom_warps": [], **connections([("env_2", "filter_1_cutoff", .3)])}, tier=2, version="1.6.0")
    # Complex original presets combining the areas above.
    par("complex_dub_chord", "complex", {"osc_1_unison_voices": 3.0, "osc_1_unison_detune": 2.0, "osc_2_on": 1.0,
                                         "osc_2_transpose": 12.0, "osc_2_level": .3, "osc_2_spectral_morph_type": 7.0,
                                         "filter_1_on": 1.0, "filter_1_style": 1.0, "filter_1_cutoff": 55.0,
                                         "filter_1_resonance": .5, "env_2_attack": .1, "env_2_decay": .7, "env_2_sustain": .2,
                                         "delay_on": 1.0, "delay_style": 2.0, "delay_sync": 2.0, "delay_tempo": 9.0,
                                         "delay_feedback": .6, "delay_dry_wet": .35, "reverb_on": 1.0, "reverb_size": .7,
                                         "reverb_dry_wet": .3, "chorus_on": 1.0, "chorus_dry_wet": .3, "eq_on": 1.0,
                                         "eq_low_mode": 1.0, "lfo_2_sync": 0.0, "lfo_2_frequency": -2.0,
                                         **connections([("env_2", "filter_1_cutoff", .35), ("lfo_2", "filter_1_cutoff", .1)])})
    par("complex_pad", "complex", {**{f"osc_{i}_{k}": v for i in range(1, 4) for k, v in
                                      [("on", 1.0), ("unison_voices", 8.0), ("level", .4)]},
                                   "osc_1_spectral_morph_type": 2.0, "osc_2_stack_style": 3.0, "osc_2_transpose": 7.0,
                                   "osc_3_frame_spread": 20.0, "osc_3_transpose": -12.0, "filter_1_on": 1.0,
                                   "filter_1_model": 2.0, "filter_1_cutoff": 80.0, "env_1_attack": 1.0, "env_1_release": 1.2,
                                   "reverb_on": 1.0, "reverb_decay_time": 2.0, "reverb_dry_wet": .5, "phaser_on": 1.0,
                                   "phaser_dry_wet": .4, **connections([("random_1", "osc_1_pan", .3), ("lfo_1", "osc_2_wave_frame", .2)])})
    par("complex_fm_bass", "complex", {"osc_1_distortion_type": 7.0, "osc_1_distortion_amount": .5, "osc_2_on": 1.0,
                                       "osc_2_level": 0.0, "osc_2_transpose": 12.0, "osc_1_transpose": -12.0, "polyphony": 1.0,
                                       "legato": 1.0, "distortion_on": 1.0, "distortion_type": 1.0, "distortion_drive": 6.0,
                                       "compressor_on": 1.0, "filter_1_on": 1.0, "filter_1_model": 1.0, "filter_1_cutoff": 60.0,
                                       **connections([("env_2", "osc_1_distortion_amount", .4), ("env_3", "filter_1_cutoff", .3)])})
    d = copy.deepcopy(custom)
    d["settings"]["wavetables"][1] = copy.deepcopy(filesource["settings"]["wavetables"][0])
    d["settings"]["osc_1_random_phase"] = 0.0
    par("complex_wavetable_lead", "complex", {"osc_2_on": 1.0, "osc_2_random_phase": 0.0, "osc_2_level": .5,
                                              "osc_1_distortion_type": 4.0, "osc_1_distortion_amount": .3, "flanger_on": 1.0,
                                              "flanger_dry_wet": .3, "delay_on": 1.0, "delay_dry_wet": .25,
                                              "macro_control_2": .7,
                                              **connections([("macro_control_2", "osc_1_wave_frame", .8),
                                                             ("lfo_1", "osc_2_wave_frame", .5),
                                                             ("velocity", "filter_fx_cutoff", .3)])}, d)

    manifest = {"valid": valid, "malformed": malformed, "tier4": "version_2_0.vital", "roundtrip": roundtrip, "parity": parity}
    fixtures["manifest.json"] = canonical(manifest)
    for name, data in fixtures.items():
        path = output / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    sums = "".join(f"{hashlib.sha256(data).hexdigest()}  {name}\n" for name, data in sorted(fixtures.items()))
    (output / "SHA256SUMS").write_text(sums)
    print(f"generated {len(valid)} valid, {len(malformed)} malformed, tier-4 and {len(parity)} parity fixtures")


if __name__ == "__main__":
    generate(str(Path(sys.argv[1]).resolve()), Path(sys.argv[2]))
