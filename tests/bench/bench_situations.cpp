// SPDX-License-Identifier: AGPL-3.0-only
// Time per audio block of an engine build in musical situations: bench_situations SECONDS [ONLY]
// Every sound is made from the engine's default document. 48 kHz, 128 frames unless the name says otherwise.
#include "json_value.h"
#include "vcompat/engine_host.h"
#include "vcompat/preset.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
using namespace vcompat; using Settings = std::vector<std::pair<std::string, double>>;
struct Route { std::string source, destination; double amount; };
static std::vector<std::uint8_t> sound(const Settings& set, const std::vector<Route>& routes) {
  const std::string text = defaultDocumentJson(); json::Value root; json::ParseError e; json::parse(text.data(), text.size(), root, e); auto* s = root.find("settings");
  for (auto& kv : set) { if (!s->find(kv.first)) { std::printf("unknown %s\n", kv.first.c_str()); std::exit(2); } s->set(kv.first, json::Value::number(kv.second)); }
  auto list = json::Value::array();
  for (size_t i = 0; i < 64; ++i) { auto one = json::Value::object(); one.set("destination", json::Value::string(i < routes.size() ? routes[i].destination : "")); one.set("source", json::Value::string(i < routes.size() ? routes[i].source : "")); list.push(one);
    if (i < routes.size()) s->set("modulation_" + std::to_string(i + 1) + "_amount", json::Value::number(routes[i].amount)); }
  s->set("modulations", list); const auto o = json::writeCanonical(root); return {o.begin(), o.end()};
}
static Settings effects(Settings s) { for (const char* k : {"chorus_on","compressor_on","delay_on","distortion_on","eq_on","filter_fx_on","flanger_on","phaser_on","reverb_on"}) s.push_back({k, 1}); return s; }
static Settings oscillators(int count, int unison, double morph, bool spread) { Settings s{{"filter_1_on", 1}, {"filter_2_on", 1}}; for (int o = 1; o <= count; ++o) { const std::string p = "osc_" + std::to_string(o) + "_"; s.push_back({p + "on", 1}); s.push_back({p + "unison_voices", double(unison)}); s.push_back({p + "spectral_morph_type", morph}); s.push_back({p + "spectral_morph_amount", .35}); if (spread) s.push_back({p + "spectral_morph_spread", .3}); } return s; }
struct Case { std::string name; std::vector<std::uint8_t> preset; int notes; int stab; /* blocks between chords, 0 = held */ const char* automated; };
int main(int argc, char** argv) {
  if (argc < 2) { std::printf("bench_situations SECONDS [PART OF A NAME]\n"); return 2; }
  const double seconds = std::atof(argv[1]); const std::string only = argc > 2 ? argv[2] : ""; const int rate = 48000, block = 128;
  const char* morphs[] = {"none", "vocode", "form_scale", "harmonic_stretch", "inharmonic", "smear", "random", "low_pass", "high_pass", "phase", "shepard", "skew"};
  std::vector<Case> cases; const auto plain = oscillators(1, 1, 0, false), full = effects(oscillators(3, 8, 0, false));
  cases.push_back({"one oscillator, held chord", sound(plain, {}), 8, 0, nullptr});
  cases.push_back({"three oscillators, 8 unison, all effects, held chord", sound(full, {}), 8, 0, nullptr});
  cases.push_back({"the same, chord stabs four times a second", sound(full, {}), 8, 94, nullptr});
  cases.push_back({"the same, filter automated", sound(full, {}), 8, 0, "filter_1_cutoff"});
  cases.push_back({"the same, morph automated", sound(effects(oscillators(3, 8, 9, false)), {}), 8, 0, "osc_1_spectral_morph_amount"});
  cases.push_back({"the same, vibrato on all voices", sound(full, {{"lfo_1", "voice_tune", .1}}), 8, 0, nullptr});
  cases.push_back({"the same, slow LFOs on filter, level, pan", sound(full, {{"lfo_1", "filter_1_cutoff", .3}, {"lfo_2", "osc_1_level", .3}, {"lfo_3", "osc_2_pan", .5}}), 8, 0, nullptr});
  cases.push_back({"the same, LFOs on wave position and morph", sound(effects(oscillators(3, 8, 7, false)), {{"lfo_1", "osc_1_wave_frame", .5}, {"lfo_2", "osc_2_spectral_morph_amount", .5}, {"lfo_3", "osc_3_spectral_morph_amount", .5}}), 8, 0, nullptr});
  { auto s = full; s.push_back({"polyphony", 16}); cases.push_back({"the same, 16 notes", sound(s, {}), 16, 0, nullptr}); }
  for (int m = 1; m < 12; ++m) cases.push_back({std::string("two oscillators, 8 unison, spread morph ") + morphs[m], sound(oscillators(2, 8, m, true), {}), 8, 0, nullptr});
  for (auto& c : cases) {
    if (!only.empty() && c.name.find(only) == std::string::npos) continue;
    EngineHost host; host.prepare(rate, block); host.requestLoad(c.preset); if (!host.waitForBuilds(300)) return 1;
    for (auto& o : host.takeLoadOutcomes()) if (o.status != LoadStatus::Built) { std::printf("%s refused\n", c.name.c_str()); return 1; }
    int control = -1; const auto& all = engineControls(); if (c.automated) for (size_t i = 0; i < all.size(); ++i) if (std::string(all[i].name) == c.automated) control = int(i);
    std::vector<float> l(block), r(block); float* p[2] = {l.data(), r.data()}; std::vector<double> t; const int warm = rate / block, blocks = warm + int(seconds * rate / block); double energy = 0;
    for (int b = 0; b < blocks; ++b) {
      std::vector<MidiEvent> ev;
      if (b == 0 || (c.stab && b % c.stab == 0)) for (int n = 0; n < c.notes; ++n) ev.push_back(makeMidiEvent(0, 0x90, std::uint8_t(36 + 3 * n), 100));
      if (c.stab && b % c.stab == c.stab / 3) for (int n = 0; n < c.notes; ++n) ev.push_back(makeMidiEvent(0, 0x80, std::uint8_t(36 + 3 * n), 0));
      if (control >= 0) { const auto& k = all[size_t(control)]; host.setControl(control, k.min + (k.max - k.min) * (.5 + .4 * std::sin(b * .02))); }
      const auto a = std::chrono::steady_clock::now(); host.process(p, block, ev.data(), int(ev.size())); const auto z = std::chrono::steady_clock::now();
      if (b >= warm) t.push_back(std::chrono::duration<double>(z - a).count() / (double(block) / rate) * 100);
      for (float v : l) energy += double(v) * v;
    }
    double sum = 0; for (double v : t) sum += v; std::sort(t.begin(), t.end());
    std::printf("%s\t%.2f\t%.2f\t%.2f\t%s\n", c.name.c_str(), sum / double(t.size()), t[size_t(.99 * double(t.size() - 1) + .5)], t.back(), energy > 0 ? "sounds" : "SILENT"); std::fflush(stdout);
  }
}
