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
// Test-only. Built only from reference/CMakeLists.txt against an external checkout
// (see reference/README.md); never shipped and never linked into a compatibility-engine
// target. Adapted from upstream Vital code (Copyright 2013-2019 Matt Tytel,
// GPL-3.0-or-later) and the sloppy-render front end of sloppy-synth 4ad82b2
// (GPL-3.0-or-later).
#include "JuceHeader.h"
#include "midi_manager.h"
#include "sound_engine.h"
#include "synth_base.h"
#include "tuning.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <vector>

namespace {
  struct Options {
    String preset, out, midi, notes = "C3";
    double rate = 48000.0, length = 3.0, tail = 2.0, velocity = 0.8, releaseVelocity = 0.5, bpm = 120.0;
    int block = 128, channel = 1;
    bool tailSet = false;
  };

  const char* kUsage =
      "usage: ref-render --preset FILE.vital --out FILE.wav [--notes C3,Eb3 | --midi FILE.mid]\n"
      "                  [--rate 48000] [--block 128] [--bpm 120] [--length 3] [--tail 2]\n"
      "                  [--velocity 0.8] [--release-velocity 0.5] [--channel 1]\n";

  bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
      const String a(argv[i]);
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
      else return false;
    }
    return o.preset.isNotEmpty() && o.out.isNotEmpty() && o.rate >= 1000.0 && o.block >= 1 &&
           o.channel >= 1 && o.channel <= 16;
  }

  struct Scheduled {
    int64_t sample;
    MidiMessage message;
  };

  class RefSynth : public HeadlessSynth {
    public:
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

  RefSynth synth;
  synth.prepare(o.rate);
  std::string error;
  if (!synth.loadFromFile(File(o.preset), error)) {
    std::cerr << "ref-render: load failed: " << error << "\n";
    return 2;
  }
  synth.setBpm(o.bpm);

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
