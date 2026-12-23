// SPDX-License-Identifier: AGPL-3.0-only AND ISC
// Standard MIDI File reader/writer. Its event-ordering and running-status behaviour
// follows JUCE 6.0.5 MidiFile (juce_audio_basics/midi/juce_MidiFile.cpp, as bundled
// with Vital 636ca0e): note-offs sort before note-ons at the same tick, and running
// status survives meta and sysex events. Treated as adapted; JUCE's notice follows.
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
#include "midi_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vcompat {

namespace {
  struct Raw {
    std::uint32_t tick;
    int track;
    std::size_t order;
    std::uint8_t size;
    std::uint8_t data[3];
  };
  struct Tempo {
    std::uint32_t tick;
    std::uint32_t microsPerQuarter;
  };

  std::uint32_t be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
  }
  std::uint32_t be16(const std::uint8_t* p) { return (static_cast<std::uint32_t>(p[0]) << 8) | p[1]; }

  bool readVarLen(const std::uint8_t* d, std::size_t end, std::size_t& pos, std::uint32_t& value) {
    value = 0;
    for (int i = 0; i < 4; ++i) {
      if (pos >= end) return false;
      const std::uint8_t b = d[pos++];
      value = (value << 7) | (b & 0x7f);
      if (!(b & 0x80)) return true;
    }
    return false;  // more than 4 bytes
  }

  int dataBytesFor(std::uint8_t status) {
    switch (status & 0xf0) {
      case 0x80: case 0x90: case 0xa0: case 0xb0: case 0xe0: return 2;
      case 0xc0: case 0xd0: return 1;
      default: return -1;
    }
  }

  bool isNoteOff(const Raw& e) {
    const int kind = e.data[0] & 0xf0;
    return kind == 0x80 || (kind == 0x90 && e.data[2] == 0);
  }
  bool isNoteOn(const Raw& e) { return (e.data[0] & 0xf0) == 0x90 && e.data[2] != 0; }

  void putVarLen(std::vector<std::uint8_t>& o, std::uint32_t v) {
    std::uint8_t tmp[5];
    int n = 0;
    tmp[n++] = v & 0x7f;
    while (v >>= 7) tmp[n++] = static_cast<std::uint8_t>(0x80 | (v & 0x7f));
    while (n) o.push_back(tmp[--n]);
  }
} // namespace

bool parseMidiFile(const std::uint8_t* d, std::size_t size, double sampleRate, MidiFileData& out,
                   std::string& error, const MidiFileLimits& limits) {
  out = MidiFileData();
  if (!std::isfinite(sampleRate) || sampleRate < 1000.0 || sampleRate > 384000.0) {
    error = "invalid sample rate";
    return false;
  }
  if (!d || size < 14) { error = "file too short for a MIDI header"; return false; }
  if (size > limits.maxBytes) { error = "MIDI file exceeds the size limit"; return false; }
  if (std::memcmp(d, "MThd", 4) || be32(d + 4) < 6) { error = "missing MThd header"; return false; }
  const std::size_t headerLength = be32(d + 4);
  if (headerLength > size - 8) { error = "truncated MThd header"; return false; }
  out.format = static_cast<int>(be16(d + 8));
  out.tracks = static_cast<int>(be16(d + 10));
  const std::uint32_t division = be16(d + 12);
  if (out.format == 2) { error = "MIDI format 2 (independent sequences) is not supported"; return false; }
  if (out.format != 0 && out.format != 1) { error = "unknown MIDI file format"; return false; }
  if (division & 0x8000) { error = "SMPTE time division is not supported"; return false; }
  if (division == 0) { error = "zero ticks per quarter note"; return false; }
  if (out.tracks < 1 || out.tracks > limits.maxTracks) { error = "track count out of range"; return false; }
  if (out.format == 0 && out.tracks != 1) { error = "format 0 file must have exactly one track"; return false; }
  out.ticksPerQuarter = static_cast<int>(division);

  std::vector<Raw> events;
  std::vector<Tempo> tempos;
  std::uint32_t endTick = 0;
  std::size_t pos = 8 + headerLength;
  for (int track = 0; track < out.tracks; ++track) {
    if (size - pos < 8 || std::memcmp(d + pos, "MTrk", 4)) { error = "missing MTrk chunk"; return false; }
    const std::size_t length = be32(d + pos + 4);
    pos += 8;
    if (length > size - pos) { error = "truncated MTrk chunk"; return false; }
    const std::size_t end = pos + length;
    std::uint64_t tick = 0;
    std::uint8_t running = 0;
    bool ended = false;
    while (pos < end) {
      std::uint32_t delta = 0;
      if (!readVarLen(d, end, pos, delta)) { error = "invalid delta time"; return false; }
      tick += delta;
      if (tick > 0xffffffffull) { error = "tick position overflow"; return false; }
      if (pos >= end) { error = "event missing after delta time"; return false; }
      std::uint8_t status = d[pos];
      if (status == 0xff) {
        if (end - pos < 2) { error = "truncated meta event"; return false; }
        const std::uint8_t type = d[pos + 1];
        pos += 2;
        std::uint32_t len = 0;
        if (!readVarLen(d, end, pos, len) || len > end - pos) { error = "truncated meta event"; return false; }
        if (type == 0x51) {
          if (len != 3) { error = "tempo meta event must have 3 bytes"; return false; }
          const std::uint32_t us = (static_cast<std::uint32_t>(d[pos]) << 16) | (d[pos + 1] << 8) | d[pos + 2];
          if (us == 0) { error = "zero tempo"; return false; }
          tempos.push_back({static_cast<std::uint32_t>(tick), us});
        }
        else if (type == 0x2f) {
          ended = true;
        }
        else {
          ++out.skippedMetaEvents;
        }
        pos += len;
        // Running status is kept across meta and sysex events, as JUCE's MidiFile
        // reader does (the SMF text says they cancel it; real files rely on both).
        if (ended) break;
        continue;
      }
      if (status == 0xf0 || status == 0xf7) {
        ++pos;
        std::uint32_t len = 0;
        if (!readVarLen(d, end, pos, len) || len > end - pos) { error = "truncated sysex event"; return false; }
        pos += len;
        ++out.skippedSysexEvents;
        continue;
      }
      if (status >= 0xf1) { error = "invalid status byte in track data"; return false; }
      if (status & 0x80) {
        running = status;
        ++pos;
      }
      else if (!running) {
        error = "data byte without running status";
        return false;
      }
      status = running;
      const int count = dataBytesFor(status);
      if (count < 0 || static_cast<std::size_t>(count) > end - pos) { error = "truncated channel message"; return false; }
      Raw e{};
      e.tick = static_cast<std::uint32_t>(tick);
      e.track = track;
      e.order = events.size();
      e.size = static_cast<std::uint8_t>(count + 1);
      e.data[0] = status;
      for (int i = 0; i < count; ++i) {
        if (d[pos + static_cast<std::size_t>(i)] & 0x80) { error = "status byte where a data byte was expected"; return false; }
        e.data[1 + i] = d[pos + static_cast<std::size_t>(i)];
      }
      pos += static_cast<std::size_t>(count);
      events.push_back(e);
      if (events.size() > limits.maxEvents) { error = "MIDI file has too many events"; return false; }
    }
    if (!ended) { error = "track without end-of-track meta event"; return false; }
    pos = end;  // ignore any bytes after end-of-track inside the chunk
    endTick = std::max(endTick, static_cast<std::uint32_t>(tick));
  }

  std::stable_sort(tempos.begin(), tempos.end(), [](const Tempo& a, const Tempo& b) { return a.tick < b.tick; });
  out.tempoChanges = static_cast<int>(tempos.size());
  if (!tempos.empty() && tempos.front().tick == 0) out.firstTempoBpm = 60000000.0 / tempos.front().microsPerQuarter;

  std::stable_sort(events.begin(), events.end(), [](const Raw& a, const Raw& b) {
    if (a.tick != b.tick) return a.tick < b.tick;
    if (isNoteOff(a) && isNoteOn(b)) return true;
    if (isNoteOn(a) && isNoteOff(b)) return false;
    if (a.track != b.track) return a.track < b.track;
    return a.order < b.order;
  });

  // ticks -> seconds through the tempo map (default 120 BPM = 500000 us/quarter)
  auto secondsAt = [&](std::uint32_t tick) {
    double seconds = 0.0;
    std::uint32_t lastTick = 0;
    std::uint32_t us = 500000;
    for (const Tempo& t : tempos) {
      if (t.tick >= tick) break;
      seconds += (t.tick - lastTick) * (us / 1e6) / division;
      lastTick = t.tick;
      us = t.microsPerQuarter;
    }
    return seconds + (tick - lastTick) * (us / 1e6) / division;
  };
  out.endSeconds = secondsAt(endTick);
  if (out.endSeconds > limits.maxSeconds) { error = "MIDI file is longer than the maximum length"; return false; }
  out.endSample = std::llround(out.endSeconds * sampleRate);
  out.events.reserve(events.size());
  for (const Raw& e : events) {
    TimedMidiEvent t;
    t.tick = e.tick;
    t.sample = std::llround(secondsAt(e.tick) * sampleRate);
    t.size = e.size;
    std::memcpy(t.data, e.data, 3);
    out.events.push_back(t);
  }
  return true;
}

std::vector<std::uint8_t> writeMidiFileFormat0(int ticksPerQuarter, double bpm, std::vector<MidiFileNote> events) {
  std::stable_sort(events.begin(), events.end(),
                   [](const MidiFileNote& a, const MidiFileNote& b) { return a.tick < b.tick; });
  std::vector<std::uint8_t> track;
  const std::uint32_t us = static_cast<std::uint32_t>(std::llround(60000000.0 / bpm));
  track.insert(track.end(), {0x00, 0xff, 0x51, 0x03, static_cast<std::uint8_t>(us >> 16),
                             static_cast<std::uint8_t>(us >> 8), static_cast<std::uint8_t>(us)});
  std::uint32_t last = 0;
  for (const auto& e : events) {
    putVarLen(track, e.tick - last);
    last = e.tick;
    track.push_back(e.status);
    track.push_back(e.d1);
    if (dataBytesFor(e.status) == 2) track.push_back(e.d2);
  }
  track.insert(track.end(), {0x00, 0xff, 0x2f, 0x00});
  std::vector<std::uint8_t> out = {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1,
                                   static_cast<std::uint8_t>(ticksPerQuarter >> 8),
                                   static_cast<std::uint8_t>(ticksPerQuarter & 0xff),
                                   'M', 'T', 'r', 'k'};
  const std::uint32_t n = static_cast<std::uint32_t>(track.size());
  out.insert(out.end(), {static_cast<std::uint8_t>(n >> 24), static_cast<std::uint8_t>(n >> 16),
                         static_cast<std::uint8_t>(n >> 8), static_cast<std::uint8_t>(n)});
  out.insert(out.end(), track.begin(), track.end());
  return out;
}

} // namespace vcompat
