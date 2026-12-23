// SPDX-License-Identifier: AGPL-3.0-only
// Strict Standard MIDI File reader for the offline renderer. Pure function on a
// byte buffer (no file access), built without fast-math.
//
// Supported: format 0 and 1, metrical (PPQ) time division, running status, tempo
// meta events (any track, merged into one tempo map). Sysex and other meta events
// are skipped and counted. Rejected with an error: format 2, SMPTE time division,
// truncated or oversized data, invalid status bytes, more than the configured
// number of events, or a playback length above the configured maximum.
//
// Event order: by tick; at the same tick, as JUCE's MidiFile track sorter does,
// note-offs (including note-on velocity 0) before note-ons; otherwise stable (track
// order, then file order). Sample position = round(seconds * sampleRate).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vcompat {

  struct MidiFileLimits {
    std::size_t maxBytes = 16u * 1024u * 1024u;
    std::size_t maxEvents = 1000000;
    int maxTracks = 256;
    double maxSeconds = 3600.0;
  };

  struct TimedMidiEvent {
    std::int64_t sample = 0;
    std::uint32_t tick = 0;
    std::uint8_t size = 0;
    std::uint8_t data[3] = {0, 0, 0};
  };

  struct MidiFileData {
    int format = 0;
    int tracks = 0;
    int ticksPerQuarter = 0;
    std::vector<TimedMidiEvent> events;     // channel messages only
    std::int64_t endSample = 0;             // latest end-of-track (or event) position
    double endSeconds = 0.0;
    int tempoChanges = 0;
    double firstTempoBpm = 120.0;
    std::uint64_t skippedMetaEvents = 0;    // excluding tempo and end-of-track
    std::uint64_t skippedSysexEvents = 0;
  };

  bool parseMidiFile(const std::uint8_t* data, std::size_t size, double sampleRate, MidiFileData& out,
                     std::string& error, const MidiFileLimits& limits = MidiFileLimits());

  // Writes a format-0 file (used to generate original test/demo MIDI files).
  struct MidiFileNote {
    std::uint32_t tick = 0;
    std::uint8_t status = 0;
    std::uint8_t d1 = 0;
    std::uint8_t d2 = 0;
  };
  std::vector<std::uint8_t> writeMidiFileFormat0(int ticksPerQuarter, double bpm,
                                                 std::vector<MidiFileNote> events);

} // namespace vcompat
