// SPDX-License-Identifier: AGPL-3.0-only AND GPL-3.0-or-later AND ISC
// compat-render: offline WAV renderer (handoff section 4.11). Renders a .vital preset
// through EngineHost exactly as a plug-in host would (blocks of --block frames, MIDI at
// sample positions) and writes the raw stereo output as a 32-bit float WAV.
//
// Exit codes: 0 OK, 2 import rejected, 3 non-finite output, 4 other error,
//             5 unexpected silence (notes sent, peak <= -120 dBFS; --allow-silence to accept),
//             6 peak above --max-peak-dbfs (default +12 dBFS).
// The WAV is never normalized, limited or otherwise altered.
//
// Adapted code (treated as adapted, see SOURCE_PROVENANCE.md):
//  - parseNote() follows Tuning::noteToMidiKey from Vital 1.0.6 (src/common/tuning.cpp),
//    Copyright 2013-2019 Matt Tytel, GPL-3.0-or-later.
//  - velocityByte() follows MidiMessage::floatValueToMidiByte from JUCE 6.0.5
//    (juce_audio_basics), Copyright Raw Material Software Limited, ISC licence.
//    JUCE's notice, reproduced verbatim:
//   ==============================================================================
//
//    This file is part of the JUCE library.
//    Copyright (c) 2020 - Raw Material Software Limited
//
//    JUCE is an open source library subject to commercial or open-source
//    licensing.
//
//    The code included in this file is provided under the terms of the ISC license
//    http://www.isc.org/downloads/software-support-policy/isc-license. Permission
//    To use, copy, modify, and/or distribute this software for any purpose with or
//    without fee is hereby granted provided that the above copyright notice and
//    this permission notice appear in all copies.
//
//    JUCE IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
//    EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
//    DISCLAIMED.
//
//   ==============================================================================
#define VCOMPAT_DEFINE_COUNTING_ALLOCATOR
#include "../common/counting_allocator.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "codec.h"
#include "midi_file.h"
#include "vcompat/engine_host.h"
#include "vcompat/preset.h"
#include "render_analysis.h"
#include "wav_writer.h"

namespace {

constexpr int kExitOk = 0, kExitRejected = 2, kExitNonFinite = 3, kExitError = 4, kExitSilent = 5,
              kExitTooLoud = 6;

const char* kUsage =
    "usage: compat-render --preset FILE.vital --out FILE.wav\n"
    "                     [--notes C3,Eb3,G3,Bb3 | --midi FILE.mid]\n"
    "                     [--rate 48000] [--block 128] [--bpm 120]\n"
    "                     [--length 3.0] [--tail 2.0] [--velocity 0.8] [--release-velocity 0.5]\n"
    "                     [--channel 1] [--fft kiss_fixed|kiss_upstream|vdsp] [--report FILE.json]\n"
    "                     [--allow-silence] [--max-peak-dbfs 12]\n"
    "                     [--deterministic [--seed-base 0]] [--repeat 1]\n"
    "       compat-render --preset FILE.vital --export OUT.vital\n"
    "                     [--rate 48000] [--deterministic [--seed-base 0]] [--fft ...] [--report FILE.json]\n"
    "  Defaults match sloppy-render: notes C3, note-ons at sample 0 on channel 1 with\n"
    "  velocity 0.8, note-offs after --length seconds with velocity 0.5, then --tail.\n"
    "  --midi plays a standard MIDI file (format 0/1) and cannot be combined with\n"
    "  --notes, --length, --velocity, --release-velocity or --channel.\n"
    "  Note names follow upstream Tuning::noteToMidiKey (as sloppy-render): C3 = 48,\n"
    "  C4 = 60, but A and B sit below C in the same octave (A3 = 45, B3 = 47).\n"
    "  MIDI numbers 0-127 are accepted and unambiguous.\n"
    "  --deterministic sets upstream's random seed counter to --seed-base (default 0)\n"
    "  immediately before the engine is built, so random phases and random LFOs do not\n"
    "  depend on what the process built before. Without it, seeds continue from the\n"
    "  process-wide counter as upstream does (a fresh process always starts at 0).\n"
    "  --repeat N renders N times in this process, each with a fresh engine host, and\n"
    "  fails (exit 4) unless all N renders are bit-identical; the first is written.\n"
    "  --export writes the built engine's state as a .vital preset (round trip: unknown\n"
    "  keys of the source are kept) and exits without rendering.\n"
    "  Exit: 0 ok, 2 import rejected, 3 non-finite output, 4 error, 5 unexpected silence,\n"
    "        6 peak above --max-peak-dbfs.\n";

struct Options {
  std::string preset, out, midi, report, fft;
  std::string notes = "C3";
  double rate = 48000, bpm = 120, length = 3.0, tail = 2.0, velocity = 0.8, releaseVelocity = 0.5,
         maxPeakDbfs = 12.0;
  int block = 128, channel = 1;
  bool allowSilence = false;
  bool deterministic = false;
  int seedBase = 0;
  int repeat = 1;
  std::string exportPath;
  std::map<std::string, bool> given;
};

std::string jsonEscape(const std::string& s) {
  std::string o;
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          o += buf;
        }
        else
          o += static_cast<char>(c);
    }
  }
  return o;
}

std::string num(double v) {
  if (!std::isfinite(v)) return "null";
  char buf[64];
  std::snprintf(buf, sizeof(buf), "%.17g", v);
  return buf;
}

bool parseDouble(const std::string& text, double& out) {
  if (text.empty()) return false;
  char* end = nullptr;
  errno = 0;
  out = std::strtod(text.c_str(), &end);
  return end && *end == '\0' && errno == 0 && std::isfinite(out);
}

bool parseInt(const std::string& text, int& out) {
  if (text.empty()) return false;
  for (size_t i = 0; i < text.size(); ++i)
    if (!(std::isdigit(static_cast<unsigned char>(text[i])) || (i == 0 && text[i] == '-'))) return false;
  if (text.size() > 9) return false;
  out = std::stoi(text);
  return true;
}

// Strict version of upstream Tuning::noteToMidiKey, which sloppy-render also uses. Its
// octave numbers change at A, not C: C3 = 48 and C4 = 60 as usual, but A3 = 45 and
// B3 = 47 (A3 is the A *below* C3). MIDI numbers avoid the ambiguity.
// letter a-g (any case), optional '#' or 'b', optional '-', one octave digit; or a
// MIDI number 0-127. Anything else is an error (sloppy-render ignores it).
int parseNote(const std::string& token) {
  if (token.empty()) return -1;
  if (std::all_of(token.begin(), token.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
    if (token.size() > 3) return -1;
    const int n = std::stoi(token);
    return n <= 127 ? n : -1;
  }
  static const int kScale[7] = {-3, -1, 0, 2, 4, 5, 7};
  size_t i = 0;
  const char letter = static_cast<char>(std::tolower(static_cast<unsigned char>(token[i++])));
  if (letter < 'a' || letter > 'g') return -1;
  int offset = kScale[letter - 'a'];
  if (i < token.size() && token[i] == '#') { ++offset; ++i; }
  else if (i < token.size() && token[i] == 'b') { --offset; ++i; }
  bool negative = false;
  if (i < token.size() && token[i] == '-') { negative = true; ++i; }
  if (i + 1 != token.size() || !std::isdigit(static_cast<unsigned char>(token[i]))) return -1;
  int octave = token[i] - '0';
  if (negative) octave = -octave;
  const int note = 12 * (octave + 1) + offset;
  return note >= 0 && note <= 127 ? note : -1;
}

// JUCE MidiMessage::floatValueToMidiByte: roundToInt(v * 127.0f), clamped to 0..127.
int velocityByte(double v) {
  const float scaled = static_cast<float>(v) * 127.0f;
  int byte = static_cast<int>(std::lround(scaled));
  return std::min(127, std::max(0, byte));
}

bool readFile(const std::string& path, size_t maxBytes, std::vector<std::uint8_t>& out, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) { error = "cannot open " + path; return false; }
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  if (size < 0) { error = "cannot read " + path; return false; }
  if (static_cast<unsigned long long>(size) > maxBytes) { error = path + " exceeds the size limit"; return false; }
  in.seekg(0);
  out.resize(static_cast<size_t>(size));
  if (size && !in.read(reinterpret_cast<char*>(out.data()), size)) { error = "cannot read " + path; return false; }
  return true;
}

int parseArgs(int argc, char** argv, Options& o, std::string& error) {
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto value = [&](std::string& dst) {
      if (i + 1 >= argc) { error = a + " needs a value"; return false; }
      dst = argv[++i];
      return true;
    };
    auto mark = [&](const std::string& name) {
      if (o.given[name]) { error = name + " given twice"; return false; }
      o.given[name] = true;
      return true;
    };
    std::string v;
    if (a == "--help" || a == "-h") { std::cout << kUsage; return -1; }
    if (!mark(a)) return kExitError;
    if (a == "--allow-silence") { o.allowSilence = true; continue; }
    if (a == "--deterministic") { o.deterministic = true; continue; }
    if (a == "--seed-base") {
      if (!value(v)) return kExitError;
      if (v.empty() || v.size() > 10 || !std::all_of(v.begin(), v.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }) ||
          std::stoll(v) > 2147483647LL) {
        error = "--seed-base must be an integer in [0, 2147483647]";
        return kExitError;
      }
      o.seedBase = static_cast<int>(std::stoll(v));
      continue;
    }
    if (a == "--preset" || a == "--out" || a == "--midi" || a == "--report" || a == "--notes" || a == "--fft" ||
        a == "--export") {
      if (!value(v)) return kExitError;
      if (v.empty()) { error = a + " must not be empty"; return kExitError; }
      if (a == "--preset") o.preset = v;
      else if (a == "--out") o.out = v;
      else if (a == "--midi") o.midi = v;
      else if (a == "--report") o.report = v;
      else if (a == "--notes") o.notes = v;
      else if (a == "--export") o.exportPath = v;
      else o.fft = v;
      continue;
    }
    if (a == "--rate" || a == "--bpm" || a == "--length" || a == "--tail" || a == "--velocity" ||
        a == "--release-velocity" || a == "--max-peak-dbfs") {
      double d = 0;
      if (!value(v) || !parseDouble(v, d)) { if (error.empty()) error = a + " needs a finite number"; return kExitError; }
      if (a == "--rate") o.rate = d;
      else if (a == "--bpm") o.bpm = d;
      else if (a == "--length") o.length = d;
      else if (a == "--tail") o.tail = d;
      else if (a == "--velocity") o.velocity = d;
      else if (a == "--release-velocity") o.releaseVelocity = d;
      else o.maxPeakDbfs = d;
      continue;
    }
    if (a == "--block" || a == "--channel" || a == "--repeat") {
      int n = 0;
      if (!value(v) || !parseInt(v, n)) { if (error.empty()) error = a + " needs an integer"; return kExitError; }
      if (a == "--block") o.block = n;
      else if (a == "--repeat") o.repeat = n;
      else o.channel = n;
      continue;
    }
    error = "unknown argument: " + a;
    return kExitError;
  }
  if (o.given["--seed-base"] && !o.deterministic) { error = "--seed-base needs --deterministic"; return kExitError; }
  if (!o.exportPath.empty()) {
    for (const char* c : {"--out", "--notes", "--midi", "--block", "--bpm", "--length", "--tail", "--velocity",
                          "--release-velocity", "--channel", "--allow-silence", "--max-peak-dbfs", "--repeat"})
      if (o.given[c]) { error = std::string(c) + " cannot be combined with --export (export exits before rendering)"; return kExitError; }
    if (o.preset.empty()) { error = "--preset is required"; return kExitError; }
  }
  else if (o.preset.empty() || o.out.empty()) { error = "--preset and --out are required"; return kExitError; }
  if (o.repeat < 1 || o.repeat > 16) { error = "--repeat must be in [1, 16]"; return kExitError; }
  if (!o.midi.empty())
    for (const char* c : {"--notes", "--length", "--velocity", "--release-velocity", "--channel"})
      if (o.given[c]) { error = std::string(c) + " cannot be combined with --midi"; return kExitError; }
  if (!(o.rate >= 1000 && o.rate <= 384000 && std::floor(o.rate) == o.rate)) { error = "--rate must be an integer in [1000, 384000]"; return kExitError; }
  if (o.block < 1 || o.block > 65536) { error = "--block must be in [1, 65536]"; return kExitError; }
  if (!(o.bpm >= 1 && o.bpm <= 999)) { error = "--bpm must be in [1, 999]"; return kExitError; }
  if (!(o.length > 0 && o.length <= 600)) { error = "--length must be in (0, 600] seconds"; return kExitError; }
  if (!(o.tail >= 0 && o.tail <= 600)) { error = "--tail must be in [0, 600] seconds"; return kExitError; }
  if (!(o.velocity > 0 && o.velocity <= 1) || velocityByte(o.velocity) < 1) { error = "--velocity must be in (0, 1] and round to a MIDI velocity >= 1"; return kExitError; }
  if (!(o.releaseVelocity >= 0 && o.releaseVelocity <= 1)) { error = "--release-velocity must be in [0, 1]"; return kExitError; }
  if (o.channel < 1 || o.channel > 16) { error = "--channel must be in [1, 16]"; return kExitError; }
  if (!o.fft.empty() && o.fft != "kiss_fixed" && o.fft != "kiss_upstream" && o.fft != "vdsp") { error = "--fft must be kiss_fixed, kiss_upstream or vdsp"; return kExitError; }
  if (!o.fft.empty() && o.fft != vcompat::fftBackend()) {
    error = "--fft " + o.fft + " does not match this build (" + vcompat::fftBackend() + "); rebuild with -DVCOMPAT_FFT=" + o.fft;
    return kExitError;
  }
  return kExitOk;
}

struct Result {
  int exitCode = kExitOk;
  std::vector<std::string> errors, warnings;
  std::string loadStatus = "not_loaded";
  std::string importJson = "null";
  double buildSeconds = 0;
  // render
  std::int64_t frames = 0;
  double peak = 0, rms = 0, wallSeconds = 0;
  bool finite = true, silent = false;
  std::int64_t firstNonFinite = -1;
  std::int64_t firstAudible = -1;
  // midi
  std::string midiSource = "notes";
  std::vector<int> notes;
  int velocityByte = 0, releaseByte = 0;
  std::uint64_t eventsScheduled = 0, eventsDelivered = 0, eventsAfterEnd = 0, noteOnsDelivered = 0;
  vcompat::MidiFileData midiFile;
  // allocation
  std::uint64_t processCalls = 0, warmupCalls = 0;
  vcompat_alloc::Snapshot allocAll, allocWarmup;
  vcompat::HostStats host;
  std::uint64_t wavBytes = 0;
  // determinism (P6)
  std::vector<std::string> repeatHashes;            // SHA-256 of each repetition's WAV data chunk
  std::vector<std::uint64_t> repeatAllocsAfterWarmup;
  bool repeatsIdentical = true;
  // export (P6)
  std::uint64_t exportBytes = 0;
  std::string exportSha256;
};

std::string toDb(double v) { return v > 0 ? num(20.0 * std::log10(v)) : "null"; }

std::string reportJson(const Options& o, const Result& r) {
  std::ostringstream j;
  const auto& h = r.host;
  j << "{\n  \"tool\": \"compat-render\",\n  \"exit_code\": " << r.exitCode << ",\n  \"errors\": [";
  for (size_t i = 0; i < r.errors.size(); ++i) j << (i ? ", " : "") << '"' << jsonEscape(r.errors[i]) << '"';
  j << "],\n  \"warnings\": [";
  for (size_t i = 0; i < r.warnings.size(); ++i) j << (i ? ", " : "") << '"' << jsonEscape(r.warnings[i]) << '"';
  j << "],\n  \"fft_backend\": \"" << vcompat::fftBackend() << "\",\n";
  j << "  \"options\": {\"preset\": \"" << jsonEscape(o.preset) << "\", \"out\": \"" << jsonEscape(o.out)
    << "\", \"midi\": " << (o.midi.empty() ? "null" : "\"" + jsonEscape(o.midi) + "\"")
    << ", \"notes\": " << (o.midi.empty() ? "\"" + jsonEscape(o.notes) + "\"" : "null")
    << ", \"rate\": " << num(o.rate) << ", \"block\": " << o.block << ", \"bpm\": " << num(o.bpm)
    << ", \"length\": " << (o.midi.empty() ? num(o.length) : "null") << ", \"tail\": " << num(o.tail)
    << ", \"velocity\": " << (o.midi.empty() ? num(o.velocity) : "null")
    << ", \"release_velocity\": " << (o.midi.empty() ? num(o.releaseVelocity) : "null")
    << ", \"channel\": " << (o.midi.empty() ? std::to_string(o.channel) : "null")
    << ", \"allow_silence\": " << (o.allowSilence ? "true" : "false")
    << ", \"max_peak_dbfs\": " << num(o.maxPeakDbfs)
    << ", \"export\": " << (o.exportPath.empty() ? "null" : "\"" + jsonEscape(o.exportPath) + "\"") << "},\n";
  j << "  \"determinism\": {\"deterministic_seeds\": " << (o.deterministic ? "true" : "false")
    << ", \"seed_base\": " << (o.deterministic ? std::to_string(o.seedBase) : "null")
    << ", \"repeat\": " << o.repeat << ", \"wav_data_sha256\": [";
  for (size_t i = 0; i < r.repeatHashes.size(); ++i) j << (i ? ", " : "") << '"' << r.repeatHashes[i] << '"';
  j << "], \"in_process_allocations_after_warmup\": [";
  for (size_t i = 0; i < r.repeatAllocsAfterWarmup.size(); ++i) j << (i ? ", " : "") << r.repeatAllocsAfterWarmup[i];
  j << "], \"identical\": " << (r.repeatHashes.size() < 2 ? "null" : (r.repeatsIdentical ? "true" : "false")) << "},\n";
  if (!o.exportPath.empty())
    j << "  \"export\": {\"bytes\": " << r.exportBytes << ", \"sha256\": "
      << (r.exportSha256.empty() ? "null" : "\"" + r.exportSha256 + "\"") << "},\n";
  j << "  \"load_status\": \"" << r.loadStatus << "\",\n  \"build_seconds\": " << num(r.buildSeconds)
    << ",\n  \"import\": " << r.importJson << ",\n";
  j << "  \"render\": {\"frames\": " << r.frames << ", \"sample_rate\": " << num(o.rate)
    << ", \"channels\": 2, \"format\": \"wav_float32\", \"seconds\": " << num(r.frames / o.rate)
    << ", \"peak\": " << num(r.peak) << ", \"peak_dbfs\": " << toDb(r.peak) << ", \"rms\": " << num(r.rms)
    << ", \"rms_dbfs\": " << toDb(r.rms) << ", \"finite\": " << (r.finite ? "true" : "false")
    << ", \"first_non_finite_frame\": " << r.firstNonFinite << ", \"first_audible_frame\": " << r.firstAudible << ", \"silent\": " << (r.silent ? "true" : "false")
    << ", \"wall_seconds\": " << num(r.wallSeconds)
    << ", \"realtime_factor\": " << (r.wallSeconds > 0 ? num((r.frames / o.rate) / r.wallSeconds) : "null")
    << ", \"normalized\": false, \"wav_bytes\": " << r.wavBytes << "},\n";
  j << "  \"midi\": {\"source\": \"" << r.midiSource << "\", \"notes\": [";
  for (size_t i = 0; i < r.notes.size(); ++i) j << (i ? ", " : "") << r.notes[i];
  j << "], \"velocity_byte\": " << r.velocityByte << ", \"release_velocity_byte\": " << r.releaseByte
    << ", \"events_scheduled\": " << r.eventsScheduled << ", \"events_delivered\": " << r.eventsDelivered
    << ", \"events_after_end\": " << r.eventsAfterEnd;
  if (r.midiSource == "file")
    j << ", \"file\": {\"format\": " << r.midiFile.format << ", \"tracks\": " << r.midiFile.tracks
      << ", \"ticks_per_quarter\": " << r.midiFile.ticksPerQuarter << ", \"tempo_changes\": "
      << r.midiFile.tempoChanges << ", \"end_seconds\": " << num(r.midiFile.endSeconds)
      << ", \"skipped_meta_events\": " << r.midiFile.skippedMetaEvents << ", \"skipped_sysex_events\": "
      << r.midiFile.skippedSysexEvents << "}";
  j << ", \"adapter\": {\"note_on\": " << h.midiNoteOn << ", \"note_off\": " << h.midiNoteOff
    << ", \"poly_aftertouch\": " << h.midiPolyAftertouch << ", \"channel_pressure\": " << h.midiChannelPressure
    << ", \"pitch_bend\": " << h.midiPitchBend << ", \"mod_wheel\": " << h.midiModWheel
    << ", \"slide\": " << h.midiSlide << ", \"sustain\": " << h.midiSustain << ", \"sostenuto\": " << h.midiSostenuto
    << ", \"all_notes_off\": " << h.midiAllNotesOff << ", \"all_sounds_off\": " << h.midiAllSoundsOff
    << ", \"ignored_program_change\": " << h.midiIgnoredProgramChange
    << ", \"ignored_bank_or_folder_select\": " << h.midiIgnoredBankOrFolderSelect
    << ", \"ignored_soft_pedal\": " << h.midiIgnoredSoftPedal
    << ", \"unsupported_controller\": " << h.midiUnsupportedController
    << ", \"unsupported_system\": " << h.midiUnsupportedSystem << ", \"malformed\": " << h.midiMalformed << "}},\n";
  j << "  \"allocations\": {\"counting\": \"" << vcompat_alloc::mode() << "\", \"process_calls\": " << r.processCalls
    << ", \"warmup_seconds\": 1.0, \"warmup_process_calls\": " << r.warmupCalls
    << ", \"in_process_total\": {\"allocations\": " << r.allocAll.allocations << ", \"frees\": " << r.allocAll.frees
    << ", \"bytes\": " << r.allocAll.bytes << "}, \"in_process_warmup\": {\"allocations\": "
    << r.allocWarmup.allocations << ", \"frees\": " << r.allocWarmup.frees << ", \"bytes\": " << r.allocWarmup.bytes
    << "}, \"in_process_after_warmup\": {\"allocations\": " << (r.allocAll.allocations - r.allocWarmup.allocations)
    << ", \"frees\": " << (r.allocAll.frees - r.allocWarmup.frees) << "}},\n";
  j << "  \"host\": {\"audio_epoch\": " << h.audioEpoch << ", \"frames_processed\": " << h.framesProcessed
    << ", \"chunks_processed\": " << h.chunksProcessed << ", \"silent_frames_no_engine\": " << h.silentFramesNoEngine
    << ", \"events_without_engine\": " << h.eventsWithoutEngine << ", \"swaps\": " << h.swaps
    << ", \"events_offset_clamped\": " << h.eventsOffsetClamped << ", \"events_out_of_order\": " << h.eventsOutOfOrder
    << ", \"builds_published\": " << h.buildsPublished << ", \"builds_rejected\": " << h.buildsRejected << "}\n}\n";
  return j.str();
}

int finish(const Options& o, Result& r, int code, const std::string& error = "") {
  if (!error.empty()) r.errors.push_back(error);
  if (code != kExitOk && (r.exitCode == kExitOk)) r.exitCode = code;
  for (const auto& e : r.errors) std::cerr << "compat-render: error: " << e << "\n";
  for (const auto& w : r.warnings) std::cerr << "compat-render: warning: " << w << "\n";
  if (!o.report.empty()) {
    std::ofstream rep(o.report, std::ios::binary);
    const std::string text = reportJson(o, r);
    if (!rep || !rep.write(text.data(), static_cast<std::streamsize>(text.size()))) {
      std::cerr << "compat-render: error: cannot write report " << o.report << "\n";
      if (r.exitCode == kExitOk) r.exitCode = kExitError;
    }
  }
  return r.exitCode;
}

} // namespace

int main(int argc, char** argv) {
  Options o;
  Result r;
  std::string error;
  const int parsed = parseArgs(argc, argv, o, error);
  if (parsed == -1) return 0;
  if (parsed != kExitOk) {
    std::cerr << "compat-render: error: " << error << "\n" << kUsage;
    return parsed;
  }

  // ---------------------------------------------------------------- events
  struct Scheduled { std::int64_t sample; vcompat::MidiEvent event; };
  std::vector<Scheduled> schedule;
  std::int64_t totalFrames = 0;
  if (o.midi.empty()) {
    std::stringstream list(o.notes);
    std::string token;
    while (std::getline(list, token, ',')) {
      const auto b = token.find_first_not_of(" \t"), e = token.find_last_not_of(" \t");
      token = b == std::string::npos ? "" : token.substr(b, e - b + 1);
      const int note = parseNote(token);
      if (note < 0) return finish(o, r, kExitError, "invalid note '" + token + "' (use a name like C3, Eb3, F#-1 or a MIDI number 0-127)");
      if (std::find(r.notes.begin(), r.notes.end(), note) != r.notes.end())
        return finish(o, r, kExitError, "duplicate note '" + token + "'");
      r.notes.push_back(note);
    }
    if (r.notes.empty() || o.notes.back() == ',') return finish(o, r, kExitError, "--notes must list at least one note, without empty entries");
    r.velocityByte = velocityByte(o.velocity);
    r.releaseByte = velocityByte(o.releaseVelocity);
    const std::int64_t off = static_cast<std::int64_t>(o.length * o.rate);   // as sloppy-render
    totalFrames = off + static_cast<std::int64_t>(o.tail * o.rate);
    const auto ch = static_cast<std::uint8_t>(o.channel - 1);
    for (int note : r.notes)
      schedule.push_back({0, vcompat::makeMidiEvent(0, 0x90 | ch, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(r.velocityByte))});
    for (int note : r.notes)
      schedule.push_back({off, vcompat::makeMidiEvent(0, 0x80 | ch, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(r.releaseByte))});
  }
  else {
    r.midiSource = "file";
    std::vector<std::uint8_t> bytes;
    if (!readFile(o.midi, vcompat::MidiFileLimits().maxBytes, bytes, error)) return finish(o, r, kExitError, error);
    if (!vcompat::parseMidiFile(bytes.data(), bytes.size(), o.rate, r.midiFile, error))
      return finish(o, r, kExitError, "invalid MIDI file: " + error);
    for (const auto& e : r.midiFile.events) {
      vcompat::MidiEvent m;
      m.size = e.size;
      std::memcpy(m.data, e.data, 3);
      schedule.push_back({e.sample, m});
    }
    totalFrames = r.midiFile.endSample + static_cast<std::int64_t>(o.tail * o.rate);
    if (r.midiFile.tempoChanges && !o.given["--bpm"])
      r.warnings.push_back("the MIDI file's tempo map positions events; engine tempo (--bpm) stays " + num(o.bpm));
  }
  r.eventsScheduled = schedule.size();
  if (totalFrames <= 0) return finish(o, r, kExitError, "nothing to render (zero length)");

  // ---------------------------------------------------------------- load
  std::vector<std::uint8_t> presetBytes;
  vcompat::LoadLimits limits;
  if (!readFile(o.preset, limits.maxFileBytes, presetBytes, error)) return finish(o, r, kExitError, error);

  auto recordImport = [&](vcompat::LoadStatus status, const vcompat::ImportReport& report, double seconds) {
    r.loadStatus = vcompat::toString(status);
    r.importJson = report.toJson();
    r.buildSeconds = seconds;
    for (const auto& issue : report.issues)
      if (issue.severity == vcompat::Severity::Warning)
        r.warnings.push_back("import: " + issue.code + " at " + issue.jsonPath + ": " + issue.message);
    if (status == vcompat::LoadStatus::Built && report.tier >= 2)
      r.warnings.push_back("fidelity tier " + std::to_string(report.tier) + ": " + report.tierReason);
  };

  // ---------------------------------------------------------------- export (P6 round trip; no rendering)
  if (!o.exportPath.empty()) {
    vcompat::ImportReport report;
    const auto t0 = std::chrono::steady_clock::now();
    auto document = vcompat::readPreset(presetBytes.data(), presetBytes.size(), report, limits);
    std::unique_ptr<vcompat::BuiltEngine> engine;
    if (document) {
      vcompat::BuildOptions buildOptions;
      buildOptions.sampleRate = o.rate;
      buildOptions.deterministicSeeds = o.deterministic;
      buildOptions.seedBase = o.seedBase;
      engine = vcompat::buildEngine(*document, report, buildOptions);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (!document) {
      recordImport(vcompat::LoadStatus::Rejected, report, seconds);
      return finish(o, r, kExitRejected, "preset rejected (see import report)");
    }
    if (!engine) {
      recordImport(vcompat::LoadStatus::Failed, report, seconds);
      return finish(o, r, kExitError, "preset build failed (see import report)");
    }
    const std::string text = vcompat::exportPreset(*engine, *document, report);
    recordImport(vcompat::LoadStatus::Built, report, seconds);
    for (const auto& issue : report.issues)
      if (issue.severity == vcompat::Severity::Error) return finish(o, r, kExitError, "export failed: " + issue.message);
    if (text.empty()) return finish(o, r, kExitError, "export produced no output");
    std::ofstream out(o.exportPath, std::ios::binary);
    if (!out || !out.write(text.data(), static_cast<std::streamsize>(text.size())))
      return finish(o, r, kExitError, "cannot write " + o.exportPath);
    r.exportBytes = text.size();
    r.exportSha256 = vcompat::sha256Hex(text);
    std::cout << "compat-render: exported " << text.size() << " bytes to " << o.exportPath << " (sha256 "
              << r.exportSha256 << ")\n";
    return finish(o, r, kExitOk);
  }

  // ---------------------------------------------------------------- render (each repetition: fresh host)
  std::vector<float> left(static_cast<size_t>(totalFrames)), right(static_cast<size_t>(totalFrames));
  std::vector<float> repLeft, repRight;
  std::vector<vcompat::MidiEvent> blockEvents;
  blockEvents.reserve(schedule.size() + 1);
  std::stable_sort(schedule.begin(), schedule.end(), [](const Scheduled& a, const Scheduled& b) { return a.sample < b.sample; });
  const std::int64_t warmupFrames = static_cast<std::int64_t>(o.rate);
  std::vector<std::uint8_t> wav;

  for (int rep = 0; rep < o.repeat; ++rep) {
    const bool first = rep == 0;
    std::vector<float>& L = first ? left : repLeft;
    std::vector<float>& R = first ? right : repRight;
    if (!first) { L.assign(static_cast<size_t>(totalFrames), 0.0f); R.assign(static_cast<size_t>(totalFrames), 0.0f); }

    vcompat::EngineHost::Options hostOptions;
    hostOptions.limits = limits;
    hostOptions.coalesceQueuedRequests = false;
    hostOptions.deterministicSeeds = o.deterministic;
    hostOptions.seedBase = o.seedBase;
    vcompat::EngineHost host(hostOptions);
    if (!host.prepare(o.rate, o.block)) return finish(o, r, kExitError, "EngineHost::prepare failed");
    host.setBpm(o.bpm);
    const std::uint64_t id = host.requestLoad(std::vector<std::uint8_t>(presetBytes));
    if (!id || !host.waitForBuilds(600.0)) return finish(o, r, kExitError, "preset build did not complete");
    auto outcomes = host.takeLoadOutcomes();
    if (outcomes.size() != 1 || outcomes[0].requestId != id) return finish(o, r, kExitError, "unexpected load outcome");
    const auto& outcome = outcomes[0];
    if (first) {
      recordImport(outcome.status, outcome.report, outcome.buildSeconds);
      if (outcome.status == vcompat::LoadStatus::Rejected) return finish(o, r, kExitRejected, "preset rejected (see import report)");
      if (outcome.status != vcompat::LoadStatus::Built) return finish(o, r, kExitError, "preset build failed (see import report)");
    }
    else if (outcome.status != vcompat::LoadStatus::Built) {
      return finish(o, r, kExitError, "repetition " + std::to_string(rep + 1) + ": preset build failed");
    }

    size_t next = 0;
    bool warmupRecorded = false;
    std::uint64_t calls = 0, noteOns = 0, delivered = 0;
    const vcompat_alloc::Snapshot before = vcompat_alloc::snapshot();
    vcompat_alloc::Snapshot atWarmup = before;
    const auto start = std::chrono::steady_clock::now();
    for (std::int64_t pos = 0; pos < totalFrames; pos += o.block) {
      const int n = static_cast<int>(std::min<std::int64_t>(o.block, totalFrames - pos));
      blockEvents.clear();
      while (next < schedule.size() && schedule[next].sample < pos + n) {
        vcompat::MidiEvent e = schedule[next].event;
        e.sampleOffset = static_cast<int>(schedule[next].sample - pos);
        blockEvents.push_back(e);
        if ((e.data[0] & 0xf0) == 0x90 && e.data[2]) ++noteOns;
        ++next;
      }
      delivered += blockEvents.size();
      float* outs[2] = {L.data() + pos, R.data() + pos};
      {
        vcompat_alloc::AudioScope scope;
        host.process(outs, n, blockEvents.data(), static_cast<int>(blockEvents.size()));
      }
      ++calls;
      if (!warmupRecorded && pos + n >= warmupFrames) {
        atWarmup = vcompat_alloc::snapshot();
        if (first) r.warmupCalls = calls;
        warmupRecorded = true;
      }
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const vcompat_alloc::Snapshot after = vcompat_alloc::snapshot();
    if (!warmupRecorded) { atWarmup = after; if (first) r.warmupCalls = calls; }
    host.serviceRetired();
    r.repeatAllocsAfterWarmup.push_back(after.allocations - atWarmup.allocations);

    if (first) {
      r.wallSeconds = wall;
      r.processCalls = calls;
      r.noteOnsDelivered = noteOns;
      r.eventsDelivered = delivered;
      // In-process counters are cumulative for the whole process; repetition 1 starts with zero
      // audio-scope counts, so these are exactly its own.
      r.allocAll = after;
      r.allocWarmup = atWarmup;
      r.eventsAfterEnd = schedule.size() - next;
      if (r.eventsAfterEnd)
        r.warnings.push_back(std::to_string(r.eventsAfterEnd) + " scheduled MIDI event(s) fall at or after the end of the render and were not sent");
      r.host = host.stats();
      r.frames = totalFrames;
    }

    // Hash the WAV data chunk (the bytes T-DET compares) of this repetition.
    const float* channels[2] = {L.data(), R.data()};
    std::vector<std::uint8_t> encoded;
    if (!vcompat::encodeWavFloat32(channels, 2, static_cast<size_t>(totalFrames), static_cast<int>(o.rate), encoded, error))
      return finish(o, r, kExitError, "WAV encoding failed: " + error);
    vcompat::WavInfo info;
    if (!vcompat::inspectWavFloat32(encoded.data(), encoded.size(), info, error) || info.frames != static_cast<std::uint64_t>(totalFrames))
      return finish(o, r, kExitError, "WAV self-check failed: " + error);
    r.repeatHashes.push_back(vcompat::sha256Hex(encoded.data() + info.dataOffset, encoded.size() - info.dataOffset));
    if (first) wav = std::move(encoded);
    else if (r.repeatHashes.back() != r.repeatHashes.front()) r.repeatsIdentical = false;
  }

  // ---------------------------------------------------------------- analyse (no changes to the audio)
  const vcompat::RenderAnalysis analysis = vcompat::analyzeStereo(left.data(), right.data(), static_cast<size_t>(totalFrames));
  r.finite = analysis.finite;
  r.firstNonFinite = analysis.firstNonFiniteFrame;
  r.peak = analysis.peak;
  r.rms = analysis.rms;
  r.firstAudible = analysis.firstAudibleFrame;

  // ---------------------------------------------------------------- write (repetition 1)
  {
    std::ofstream out(o.out, std::ios::binary);
    if (!out || !out.write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size())))
      return finish(o, r, kExitError, "cannot write " + o.out);
  }
  r.wavBytes = wav.size();

  std::cout << "compat-render: " << totalFrames << " frames, " << o.rate << " Hz, block " << o.block
            << ", fft " << vcompat::fftBackend() << ", peak " << r.peak << " (" << toDb(r.peak)
            << " dBFS), rms " << r.rms << ", realtime x" << ((totalFrames / o.rate) / std::max(r.wallSeconds, 1e-9))
            << ", allocations in process after warm-up " << (r.allocAll.allocations - r.allocWarmup.allocations)
            << " (" << vcompat_alloc::mode() << ")";
  if (o.deterministic) std::cout << ", deterministic seed base " << o.seedBase;
  std::cout << ", wav data sha256 " << r.repeatHashes.front() << "\n";
  if (o.repeat > 1)
    std::cout << "compat-render: " << o.repeat << " repetitions in this process: "
              << (r.repeatsIdentical ? "all bit-identical" : "DIFFER") << "\n";

  if (!r.finite)
    return finish(o, r, kExitNonFinite, "non-finite output starting at frame " + std::to_string(r.firstNonFinite));
  if (!r.repeatsIdentical) {
    std::string list;
    for (size_t i = 0; i < r.repeatHashes.size(); ++i) list += (i ? ", " : "") + r.repeatHashes[i].substr(0, 16);
    return finish(o, r, kExitError,
                  "repeated renders in one process differ (WAV data sha256 " + list + ")" +
                      (o.deterministic ? "" : "; without --deterministic, random seeds continue across builds"));
  }
  if (r.peak > 1.0) r.warnings.push_back("peak " + toDb(r.peak) + " dBFS exceeds 0 dBFS (raw output kept)");
  if (r.peak > std::pow(10.0, o.maxPeakDbfs / 20.0))
    return finish(o, r, kExitTooLoud, "peak " + toDb(r.peak) + " dBFS exceeds --max-peak-dbfs " + num(o.maxPeakDbfs));
  r.silent = r.peak <= 1e-6;
  if (r.silent && r.noteOnsDelivered && !o.allowSilence)
    return finish(o, r, kExitSilent, "output is silent (peak <= -120 dBFS) although notes were played");
  if (r.silent) r.warnings.push_back("output is silent");
  return finish(o, r, kExitOk);
}
