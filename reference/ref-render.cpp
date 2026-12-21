// SPDX-License-Identifier: GPL-3.0-or-later
// ref-render: REF-A test-only reference renderer (specification section 4.13, REF-A).
//
// Renders a .vital preset through upstream Vital 1.0.6's own path: HeadlessSynth
// (SynthBase) loads it with SynthBase::loadFromFile (LoadSave), MIDI goes through
// SynthBase::processMidi -> MidiManager, and the block loop is the one in upstream
// SynthPlugin::processBlock (src/plugin/synth_plugin.cpp): per block,
// processModulationChanges, processKeyboardEvents, then for each chunk of at most
// kMaxBufferSize samples correctToTime, processMidi, processAudio. Prepare follows
// SynthPlugin::prepareToPlay. Denormals are disabled for processing as JUCE plug-in
// wrappers do (ScopedNoDenormals).
//
// The options and timing match compat-render, so the two outputs can be null-tested:
// --notes / --length / --tail / --velocity / --release-velocity / --channel, or --midi
// FILE (JUCE MidiFile; events placed at llround(seconds * rate)); --rate, --block, --bpm.
// Output: 32-bit float stereo WAV, unaltered.
//
// P8 additions (specification section 4.13: "accepts the same options as compat-render,
// including --midi and --deterministic, and has a state-dump mode for T-LOAD"):
// --deterministic [--seed-base N] pre-creates RandomValues and sets upstream's
// RandomGenerator::next_seed_ to N right before the engine is constructed, the same
// procedure as compat-render --deterministic (SynthBase's constructor creates the
// SoundEngine before anything else that draws a seed). --dump FILE writes the loaded
// engine's state as JSON with the keys of vcompat's dumpEngineState (controls,
// modulations, lfos, wavetables with per-frame SHA-256, sample with data SHA-256,
// sample_rate, oversampling), read through the same upstream accessors; --out may then be
// omitted. --frames N renders exactly N frames (as compat-render --frames).
//
// Test-only. Built only from reference/CMakeLists.txt against an external checkout
// (see reference/README.md); never shipped and never linked into a compatibility-engine
// target. Adapted from upstream Vital code (Copyright 2013-2019 Matt Tytel,
// GPL-3.0-or-later) and the sloppy-render front end of sloppy-synth 4ad82b2
// (GPL-3.0-or-later).
#include "JuceHeader.h"
#include "line_generator.h"
#include "midi_manager.h"
#include "modulation_connection_processor.h"
#include "sample_source.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "synth_oscillator.h"
#include "tuning.h"
#include "utils.h"
#include "wavetable.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>

namespace {
  struct Options {
    String preset, out, midi, notes = "C3";
    double rate = 48000.0, length = 3.0, tail = 2.0, velocity = 0.8, releaseVelocity = 0.5, bpm = 120.0;
    int block = 128, channel = 1, seedBase = 0;
    int64_t frames = -1;
    bool tailSet = false, deterministic = false;
    String dump;
  };

  const char* kUsage =
      "usage: ref-render --preset FILE.vital --out FILE.wav [--notes C3,Eb3 | --midi FILE.mid]\n"
      "                  [--rate 48000] [--block 128] [--bpm 120] [--length 3] [--tail 2]\n"
      "                  [--velocity 0.8] [--release-velocity 0.5] [--channel 1]\n"
      "                  [--deterministic [--seed-base 0]] [--frames N] [--dump STATE.json]\n";

  bool parse(int argc, char** argv, Options& o) {
    bool seedGiven = false;
    for (int i = 1; i < argc; ++i) {
      const String a(argv[i]);
      if (a == "--deterministic") { o.deterministic = true; continue; }
      if (i + 1 >= argc) return false;
      const String v(argv[++i]);
      if (a == "--preset") o.preset = v;
      else if (a == "--out") o.out = v;
      else if (a == "--midi") o.midi = v;
      else if (a == "--notes") o.notes = v;
      else if (a == "--rate") o.rate = v.getDoubleValue();
      else if (a == "--block") o.block = v.getIntValue();
      else if (a == "--bpm") o.bpm = v.getDoubleValue();
      else if (a == "--length") o.length = v.getDoubleValue();
      else if (a == "--tail") { o.tail = v.getDoubleValue(); o.tailSet = true; }
      else if (a == "--velocity") o.velocity = v.getDoubleValue();
      else if (a == "--release-velocity") o.releaseVelocity = v.getDoubleValue();
      else if (a == "--channel") o.channel = v.getIntValue();
      else if (a == "--seed-base") {
        if (!v.containsOnly("0123456789") || v.isEmpty() || v.length() > 10 || v.getLargeIntValue() > 2147483647)
          return false;
        o.seedBase = static_cast<int>(v.getLargeIntValue());
        seedGiven = true;
      }
      else if (a == "--frames") {
        if (!v.containsOnly("0123456789") || v.isEmpty() || v.length() > 12) return false;
        o.frames = v.getLargeIntValue();
      }
      else if (a == "--dump") o.dump = v;
      else return false;
    }
    if (seedGiven && !o.deterministic) return false;
    return o.preset.isNotEmpty() && (o.out.isNotEmpty() || o.dump.isNotEmpty()) && o.rate >= 1000.0 &&
           o.block >= 1 && o.channel >= 1 && o.channel <= 16;
  }

  struct Scheduled {
    int64_t sample;
    MidiMessage message;
  };

  // SHA-256 (FIPS 180-4), for the dump's frame and sample hashes; same digest as vcompat's
  // sha256Hex over the little-endian bytes of the floats.
  std::string sha256Hex(const std::vector<uint8_t>& data) {
    static const uint32_t k[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::vector<uint8_t> m(data);
    const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(static_cast<uint8_t>(bits >> (8 * i)));
    auto rotr = [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (size_t off = 0; off < m.size(); off += 64) {
      uint32_t w[64];
      for (int i = 0; i < 16; ++i)
        w[i] = (uint32_t(m[off + 4 * i]) << 24) | (uint32_t(m[off + 4 * i + 1]) << 16) |
               (uint32_t(m[off + 4 * i + 2]) << 8) | uint32_t(m[off + 4 * i + 3]);
      for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
      }
      uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
      for (int i = 0; i < 64; ++i) {
        const uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
        const uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
      }
      h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (uint32_t v : h)
      for (int i = 28; i >= 0; i -= 4) out.push_back(hex[(v >> i) & 0xf]);
    return out;
  }

  std::string hashFloats(const float* p, size_t count) {
    std::vector<uint8_t> bytes;
    bytes.reserve(count * 4);
    for (size_t i = 0; i < count; ++i) {
      uint32_t bits;
      std::memcpy(&bits, p + i, 4);
      for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<uint8_t>(bits >> shift));
    }
    return sha256Hex(bytes);
  }

  class RefSynth : public HeadlessSynth {
    public:
      // State dump with the keys and accessors of vcompat::dumpEngineState
      // (src/core/engine/dump.cpp); the loader metadata block is vcompat-only and omitted.
      json dumpState() {
        vital::SoundEngine& engine = *engine_;
        json out;
        json controls = json::object();
        for (const auto& c : engine.getControls())
          controls[c.first] = static_cast<double>(c.second->value());
        out["controls"] = controls;
        json mods = json::array();
        vital::ModulationConnectionBank& bank = engine.getModulationBank();
        for (int i = 0; i < vital::kMaxModulationConnections; ++i) {
          vital::ModulationConnection* connection = bank.atIndex(i);
          json m;
          m["slot"] = i + 1;
          m["source"] = connection->source_name;
          m["destination"] = connection->destination_name;
          m["amount"] = static_cast<double>(connection->modulation_processor->currentBaseValue());
          m["line_mapping"] = connection->modulation_processor->lineMapGenerator()->stateToJson();
          mods.push_back(m);
        }
        out["modulations"] = mods;
        json lfos = json::array();
        for (int i = 0; i < vital::kNumLfos; ++i)
          lfos.push_back(engine.getLfoSource(i)->stateToJson());
        out["lfos"] = lfos;
        json tables = json::array();
        for (int i = 0; i < vital::kNumOscillators; ++i) {
          vital::Wavetable* table = engine.getWavetable(i);
          json t, hashes = json::array();
          for (int frame = 0; frame < table->numFrames(); ++frame)
            hashes.push_back(hashFloats(table->getBuffer(frame), vital::WaveFrame::kWaveformSize));
          t["frames"] = table->numFrames();
          t["frame_sha256"] = hashes;
          t["name"] = table->getName();
          t["author"] = table->getAuthor();
          t["frequency_ratio"] = static_cast<double>(table->getAllData()->frequency_ratio);
          t["sample_rate"] = static_cast<double>(table->getAllData()->sample_rate);
          tables.push_back(t);
        }
        out["wavetables"] = tables;
        vital::Sample* source = engine.getSample();
        json sample;
        sample["length"] = source->originalLength();
        sample["sample_rate"] = source->sampleRate();
        sample["name"] = source->getName();
        source->markUsed();
        const float* left = source->getActiveLeftBuffer(vital::Sample::kUpsampleTimes) + vital::Sample::kBufferSamples;
        const float* right = source->getActiveRightBuffer(vital::Sample::kUpsampleTimes) + vital::Sample::kBufferSamples;
        sample["stereo"] = left != right;
        sample["left_sha256"] = hashFloats(left, static_cast<size_t>(source->originalLength()));
        sample["right_sha256"] = hashFloats(right, static_cast<size_t>(source->originalLength()));
        source->markUnused();
        out["sample"] = sample;
        out["sample_rate"] = static_cast<double>(engine.getSampleRate());
        out["oversampling"] = engine.getOversamplingAmount();
        return out;
      }

      void prepare(double rate) {  // SynthPlugin::prepareToPlay
        engine_->setSampleRate(static_cast<int>(rate));
        engine_->updateAllModulationSwitches();
        midi_manager_->setSampleRate(rate);
      }
      void setBpm(double bpm) { engine_->setBpm(static_cast<float>(bpm)); }

      // SynthPlugin::processBlock without a play head and without bypass.
      void processBlock(AudioSampleBuffer& buffer, MidiBuffer& midi, double sampleRate) {
        const int total = buffer.getNumSamples();
        processModulationChanges();
        if (total)
          processKeyboardEvents(midi, total);
        const double sampleTime = 1.0 / sampleRate;
        for (int offset = 0; offset < total;) {
          const int n = std::min<int>(total - offset, vital::kMaxBufferSize);
          engine_->correctToTime(seconds_);
          processMidi(midi, offset, offset + n);
          processAudio(&buffer, 2, n, offset);
          seconds_ += n * sampleTime;
          offset += n;
        }
      }

    private:
      double seconds_ = 0.0;
  };
} // namespace

int main(int argc, char** argv) {
  Options o;
  if (!parse(argc, argv, o)) {
    std::cerr << kUsage;
    return 4;
  }
  ScopedJuceInitialiser_GUI juce;  // MessageManager for juce_events users; no display needed

  std::vector<Scheduled> schedule;
  int64_t total = 0;
  const bool renderAudio = o.out.isNotEmpty();
  if (o.midi.isEmpty()) {
    StringArray tokens;
    tokens.addTokens(o.notes, ",", "");
    const int64_t off = static_cast<int64_t>(o.length * o.rate);  // as compat-render / sloppy-render
    total = off + static_cast<int64_t>(o.tail * o.rate);
    for (const String& t : tokens) {
      const String s = t.trim();
      const int note = s.containsOnly("0123456789") ? s.getIntValue() : Tuning::noteToMidiKey(s);
      if (note < 0 || note > 127) {
        std::cerr << "ref-render: invalid note " << s << "\n";
        return 4;
      }
      schedule.push_back({0, MidiMessage::noteOn(o.channel, note, static_cast<float>(o.velocity))});
      schedule.push_back({off, MidiMessage::noteOff(o.channel, note, static_cast<float>(o.releaseVelocity))});
    }
  }
  else {
    FileInputStream in{File(o.midi)};
    MidiFile file;
    if (!in.openedOk() || !file.readFrom(in)) {
      std::cerr << "ref-render: cannot read MIDI file\n";
      return 4;
    }
    file.convertTimestampTicksToSeconds();
    MidiMessageSequence merged;
    for (int t = 0; t < file.getNumTracks(); ++t)
      merged.addSequence(*file.getTrack(t), 0.0);
    for (int i = 0; i < merged.getNumEvents(); ++i) {
      const MidiMessage& m = merged.getEventPointer(i)->message;
      if (m.isMetaEvent() || m.isSysEx())
        continue;
      const int64_t s = std::llround(m.getTimeStamp() * o.rate);
      schedule.push_back({s, m});
    }
    // As compat-render: end of the file (last event, meta events included) plus the tail.
    total = std::llround(file.getLastTimestamp() * o.rate) + static_cast<int64_t>((o.tailSet ? o.tail : 2.0) * o.rate);
  }

  if (o.frames >= 0)
    total = o.frames;

  // Same procedure as vcompat's resetSeedCounterLocked (src/core/engine/builder.cpp), right
  // before the engine is constructed (SynthBase's constructor builds the SoundEngine first).
  if (o.deterministic) {
    vital::RandomValues::instance();
    vital::utils::RandomGenerator::next_seed_ = o.seedBase;
  }
  RefSynth synth;
  synth.prepare(o.rate);
  std::string error;
  if (!synth.loadFromFile(File(o.preset), error)) {
    std::cerr << "ref-render: load failed: " << error << "\n";
    return 2;
  }
  synth.setBpm(o.bpm);
  if (o.dump.isNotEmpty()) {
    std::ofstream dumpFile(o.dump.toStdString());
    dumpFile << synth.dumpState().dump() << "\n";
    if (!dumpFile) {
      std::cerr << "ref-render: cannot write dump\n";
      return 4;
    }
    if (!renderAudio)
      return 0;
  }

  std::vector<float> left(static_cast<size_t>(total)), right(static_cast<size_t>(total));
  AudioSampleBuffer buffer(2, o.block);
  MidiBuffer midi;
  size_t next = 0;
  std::stable_sort(schedule.begin(), schedule.end(),
                   [](const Scheduled& a, const Scheduled& b) { return a.sample < b.sample; });
  {
    ScopedNoDenormals noDenormals;
    for (int64_t pos = 0; pos < total; pos += o.block) {
      const int n = static_cast<int>(std::min<int64_t>(o.block, total - pos));
      buffer.setSize(2, n, false, false, true);
      buffer.clear();
      midi.clear();
      while (next < schedule.size() && schedule[next].sample < pos + n) {
        midi.addEvent(schedule[next].message, static_cast<int>(schedule[next].sample - pos));
        ++next;
      }
      synth.processBlock(buffer, midi, o.rate);
      std::copy(buffer.getReadPointer(0), buffer.getReadPointer(0) + n, left.begin() + pos);
      std::copy(buffer.getReadPointer(1), buffer.getReadPointer(1) + n, right.begin() + pos);
    }
  }

  // 32-bit float WAV (format 3), written directly so nothing is converted.
  File out(o.out);
  out.deleteFile();
  FileOutputStream os(out);
  if (!os.openedOk()) {
    std::cerr << "ref-render: cannot write output\n";
    return 4;
  }
  const uint32_t dataBytes = static_cast<uint32_t>(total) * 8;
  os.write("RIFF", 4);
  os.writeInt(static_cast<int>(36 + dataBytes));
  os.write("WAVEfmt ", 8);
  os.writeInt(16);
  os.writeShort(3);
  os.writeShort(2);
  os.writeInt(static_cast<int>(o.rate));
  os.writeInt(static_cast<int>(o.rate) * 8);
  os.writeShort(8);
  os.writeShort(32);
  os.write("data", 4);
  os.writeInt(static_cast<int>(dataBytes));
  bool finite = true;
  for (int64_t i = 0; i < total; ++i) {
    finite = finite && std::isfinite(left[i]) && std::isfinite(right[i]);
    os.writeFloat(left[i]);
    os.writeFloat(right[i]);
  }
  std::cerr << "ref-render: wrote " << total << " frames\n";
  return finite ? 0 : 3;
}
