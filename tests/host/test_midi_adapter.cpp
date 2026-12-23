// SPDX-License-Identifier: AGPL-3.0-only
// T-MIDI (mock half): MidiAdapter + the chunk scheduler driven against a recording
// engine. Every expected call, argument and in-chunk sample offset below is the
// mapping of handoff section 4.9 (verified against upstream midi_manager.cpp at
// 636ca0e). Floats are compared exactly: the adapter is instantiated here, in a
// TU built without fast-math, and the expected values use the same expressions.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "chunk_scheduler.h"
#include "midi_adapter.h"
#include "../test_support.h"

namespace {

struct Call {
  std::string fn;
  double a = 0, b = 0;
  int i1 = -1000, i2 = -1000, i3 = -1000;
  bool operator==(const Call& o) const {
    return fn == o.fn && a == o.a && b == o.b && i1 == o.i1 && i2 == o.i2 && i3 == o.i3;
  }
};

std::string show(const Call& c) {
  char buf[256];
  std::snprintf(buf, sizeof(buf), "%s(a=%.9g b=%.9g %d %d %d)", c.fn.c_str(), c.a, c.b, c.i1, c.i2, c.i3);
  return buf;
}

struct RecordingEngine {
  std::vector<Call> calls;
  void noteOn(int note, float velocity, int sample, int channel) { calls.push_back({"noteOn", velocity, 0, note, sample, channel}); }
  void noteOff(int note, float lift, int sample, int channel) { calls.push_back({"noteOff", lift, 0, note, sample, channel}); }
  void setAftertouch(float note, float value, int sample, int channel) { calls.push_back({"setAftertouch", note, value, sample, channel}); }
  void setChannelAftertouch(int channel, float value, int sample) { calls.push_back({"setChannelAftertouch", value, 0, channel, sample}); }
  void setZonedPitchWheel(float value, int from, int to) { calls.push_back({"setZonedPitchWheel", value, 0, from, to}); }
  void setChannelSlide(int channel, float value, int sample) { calls.push_back({"setChannelSlide", value, 0, channel, sample}); }
  void setModWheel(float value, int channel) { calls.push_back({"setModWheel", value, 0, channel}); }
  void sustainOn(int channel) { calls.push_back({"sustainOn", 0, 0, channel}); }
  void sustainOff(int sample, int channel) { calls.push_back({"sustainOff", 0, 0, sample, channel}); }
  void sostenutoOn(int channel) { calls.push_back({"sostenutoOn", 0, 0, channel}); }
  void sostenutoOff(int sample, int channel) { calls.push_back({"sostenutoOff", 0, 0, sample, channel}); }
  void allNotesOff(int sample, int channel) { calls.push_back({"allNotesOff", 0, 0, sample, channel}); }
  void allSoundsOff() { calls.push_back({"allSoundsOff"}); }
  // host-side calls (chunk scheduler tests)
  void correctToTime(double seconds) { calls.push_back({"correctToTime", seconds}); }
  void process(int n) { calls.push_back({"process", 0, 0, n}); }
};

using Adapter = vcompat::MidiAdapter<RecordingEngine>;

void send(Adapter& adapter, RecordingEngine& e, std::vector<std::uint8_t> bytes, int sample) {
  adapter.process(e, bytes.data(), static_cast<int>(bytes.size()), sample);
}

void expectCalls(const RecordingEngine& e, const std::vector<Call>& expected, const char* what) {
  CHECK_MSG(e.calls.size() == expected.size(), std::string(what) + ": call count " + std::to_string(e.calls.size()) +
                                                   " expected " + std::to_string(expected.size()));
  for (size_t i = 0; i < expected.size() && i < e.calls.size(); ++i)
    CHECK_MSG(e.calls[i] == expected[i], std::string(what) + ": got " + show(e.calls[i]) + " expected " + show(expected[i]));
}

const float kC = 127.0f;
const float kH = 16383.0f;

void testMappings() {
  RecordingEngine e;
  Adapter m;
  int s = 17;  // arbitrary in-chunk offset
  send(m, e, {0x90, 60, 100}, s);           // note on
  send(m, e, {0x90, 60, 0}, s);             // note on velocity 0 = note off
  send(m, e, {0x80, 61, 64}, s);            // note off with release velocity
  send(m, e, {0x9f, 62, 1}, s);             // channel 16 -> channel0 15
  send(m, e, {0xa0, 60, 90}, s);            // poly aftertouch
  send(m, e, {0xd0, 80}, s);                // channel pressure, no LSB yet
  send(m, e, {0xb0, 0x66, 5}, s);           // pressure LSB
  send(m, e, {0xd0, 81}, s);                // pressure MSB with LSB retained
  send(m, e, {0xe0, 0, 0}, s);              // pitch bend 0
  send(m, e, {0xe0, 0, 64}, s);             // pitch bend 8192
  send(m, e, {0xe0, 127, 127}, s);          // pitch bend 16383
  send(m, e, {0xb0, 1, 64}, s);             // mod wheel
  send(m, e, {0xb0, 64, 127}, s);           // sustain on
  send(m, e, {0xb0, 64, 64}, s);            // sustain on (threshold)
  send(m, e, {0xb0, 64, 63}, s);            // sustain off
  send(m, e, {0xb0, 66, 64}, s);            // sostenuto on
  send(m, e, {0xb0, 66, 0}, s);             // sostenuto off
  send(m, e, {0xb0, 74, 100}, s);           // slide MSB, no LSB
  send(m, e, {0xb0, 0x6a, 7}, s);           // slide LSB
  send(m, e, {0xb1, 120, 0}, s);            // all sound off (channel 2)
  send(m, e, {0xb2, 121, 0}, s);            // reset controllers -> allNotesOff (channel 3)
  send(m, e, {0xb3, 123, 0}, s);            // all notes off (channel 4)
  const std::vector<Call> expected = {
      {"noteOn", 100 / kC, 0, 60, s, 0},
      {"noteOff", 0 / kC, 0, 60, s, 0},
      {"noteOff", 64 / kC, 0, 61, s, 0},
      {"noteOn", 1 / kC, 0, 62, s, 15},
      {"setAftertouch", 60, 90 / kC, s, 0},
      {"setChannelAftertouch", 80 / kC, 0, 0, s},
      {"setChannelAftertouch", ((80 << 7) + 5) / kH, 0, 0, s},
      {"setChannelAftertouch", ((81 << 7) + 5) / kH, 0, 0, s},
      {"setZonedPitchWheel", 2 * (0 / kH) - 1.0f, 0, 0, 0},
      {"setZonedPitchWheel", 2 * (8192 / kH) - 1.0f, 0, 0, 0},
      {"setZonedPitchWheel", 2 * (16383 / kH) - 1.0f, 0, 0, 0},
      {"setModWheel", (1.0f * 64) / kC, 0, 0},
      {"sustainOn", 0, 0, 0},
      {"sustainOn", 0, 0, 0},
      {"sustainOff", 0, 0, s, 0},
      {"sostenutoOn", 0, 0, 0},
      {"sostenutoOff", 0, 0, s, 0},
      {"setChannelSlide", 100 / kC, 0, 0, s},
      {"setChannelSlide", ((100 << 7) + 7) / kH, 0, 0, s},
      {"allSoundsOff"},
      {"allNotesOff", 0, 0, s, 2},
      {"allNotesOff", 0, 0, s, 3},
  };
  expectCalls(e, expected, "mappings");
  CHECK(2 * (16383 / kH) - 1.0f == 1.0f);
  CHECK(2 * (0 / kH) - 1.0f == -1.0f);
  const auto& c = m.counters();
  CHECK(c.noteOn == 2 && c.noteOff == 2 && c.polyAftertouch == 1 && c.channelPressure == 3);
  CHECK(c.pitchBend == 3 && c.modWheel == 1 && c.sustain == 3 && c.sostenuto == 2 && c.slide == 2);
  CHECK(c.allSoundsOff == 1 && c.allNotesOff == 2);
}

void testIgnoredAndUnsupported() {
  RecordingEngine e;
  Adapter m;
  send(m, e, {0xc0, 5}, 0);          // program change: ignored (upstream returns)
  send(m, e, {0xb0, 0, 3}, 0);       // bank select: ignored
  send(m, e, {0xb0, 32, 3}, 0);      // folder select: ignored
  send(m, e, {0xb0, 67, 127}, 0);    // soft pedal: ignored (upstream TODO)
  send(m, e, {0xb0, 7, 100}, 0);     // volume: upstream MIDI-learn only -> unsupported
  send(m, e, {0xb0, 11, 100}, 0);    // expression: unsupported
  send(m, e, {0xb0, 38, 1}, 0);      // data entry LSB: unsupported (no RPN handling, as upstream)
  send(m, e, {0xf8}, 0);             // clock: system, unsupported
  send(m, e, {0xf0, 1}, 0);          // sysex fragment: system
  send(m, e, {0x90, 60}, 0);         // malformed: short note on
  send(m, e, {0x90, 60, 200}, 0);    // malformed: data byte >= 0x80
  send(m, e, {0x40, 60, 1}, 0);      // malformed: no status
  send(m, e, {0xd0, 1, 2}, 0);       // malformed: channel pressure is 2 bytes
  CHECK_MSG(e.calls.empty(), "ignored/unsupported/malformed messages must not reach the engine");
  const auto& c = m.counters();
  CHECK(c.ignoredProgramChange == 1);
  CHECK(c.ignoredBankOrFolderSelect == 2);
  CHECK(c.ignoredSoftPedal == 1);
  CHECK(c.unsupportedController == 3);
  CHECK(c.unsupportedSystem == 2);
  CHECK(c.malformed == 4);
}

// The scheduler exactly as EngineHost drives it, with the recording engine.
struct MockHost {
  RecordingEngine engine;
  Adapter midi;
  double seconds = 0;
  double sampleTime = 1.0 / 48000.0;
  vcompat::ChunkEventCounts counts;
  void block(int n, const std::vector<vcompat::MidiEvent>& events) {
    vcompat::scheduleChunks(n, events.data(), static_cast<int>(events.size()), 128, counts,
        [&](int, int) { engine.correctToTime(seconds); },
        [&](const vcompat::MidiEvent& e, int sample) { midi.process(engine, e.data, e.size, sample); },
        [&](int, int size) { engine.process(size); seconds += size * sampleTime; });
  }
};

void testChunkBoundaries() {
  MockHost h;
  using vcompat::makeMidiEvent;
  // 300-frame host blocks: chunks [0,128) [128,256) [256,300).
  h.block(300, {makeMidiEvent(127, 0x90, 60, 100), makeMidiEvent(128, 0x90, 64, 100), makeMidiEvent(129, 0x90, 67, 100)});
  const double t = 1.0 / 48000.0;
  double s1 = 0 + 128 * t, s2 = s1 + 128 * t, s3 = s2 + 44 * t;
  std::vector<Call> expected = {
      {"correctToTime", 0.0},
      {"noteOn", 100 / kC, 0, 60, 127, 0},
      {"process", 0, 0, 128},
      {"correctToTime", s1},
      {"noteOn", 100 / kC, 0, 64, 0, 0},
      {"noteOn", 100 / kC, 0, 67, 1, 0},
      {"process", 0, 0, 128},
      {"correctToTime", s2},
      {"process", 0, 0, 44},
  };
  expectCalls(h.engine, expected, "300-frame block, events at 127/128/129");
  // Second block: 255/256/257 and the last frame 299; time continues.
  h.engine.calls.clear();
  h.block(300, {makeMidiEvent(255, 0x80, 60, 0), makeMidiEvent(256, 0x80, 64, 0), makeMidiEvent(257, 0x80, 67, 0),
                makeMidiEvent(299, 0xb0, 64, 127)});
  double s4 = s3 + 128 * t, s5 = s4 + 128 * t;
  expected = {
      {"correctToTime", s3},
      {"process", 0, 0, 128},
      {"correctToTime", s4},
      {"noteOff", 0 / kC, 0, 60, 127, 0},
      {"process", 0, 0, 128},
      {"correctToTime", s5},
      {"noteOff", 0 / kC, 0, 64, 0, 0},
      {"noteOff", 0 / kC, 0, 67, 1, 0},
      {"sustainOn", 0, 0, 0},
      {"process", 0, 0, 44},
  };
  expectCalls(h.engine, expected, "second 300-frame block, events at 255/256/257/299");
  CHECK(h.counts.clamped == 0 && h.counts.outOfOrder == 0 && h.counts.chunks == 6);
}

void testOffsetEdgeCases() {
  MockHost h;
  using vcompat::makeMidiEvent;
  // Same-offset events keep their order; out-of-range offsets are clamped; an
  // out-of-order event is delivered at its predecessor's offset; all counted.
  h.block(100, {makeMidiEvent(-5, 0x90, 1, 1), makeMidiEvent(10, 0x90, 2, 1), makeMidiEvent(10, 0x90, 3, 1),
                makeMidiEvent(4, 0x90, 4, 1), makeMidiEvent(100, 0x90, 5, 1), makeMidiEvent(5000, 0x90, 6, 1)});
  std::vector<Call> expected = {
      {"correctToTime", 0.0},
      {"noteOn", 1 / kC, 0, 1, 0, 0},
      {"noteOn", 1 / kC, 0, 2, 10, 0},
      {"noteOn", 1 / kC, 0, 3, 10, 0},
      {"noteOn", 1 / kC, 0, 4, 10, 0},
      {"noteOn", 1 / kC, 0, 5, 99, 0},
      {"noteOn", 1 / kC, 0, 6, 99, 0},
      {"process", 0, 0, 100},
  };
  expectCalls(h.engine, expected, "offset clamping and ordering");
  CHECK(h.counts.clamped == 3);
  CHECK(h.counts.outOfOrder == 1);
  // Zero-length block: nothing processed, the event is dropped and counted.
  h.engine.calls.clear();
  h.block(0, {makeMidiEvent(0, 0x90, 7, 1)});
  CHECK(h.engine.calls.empty());
  CHECK(h.counts.clamped == 4);
  // Block sizes 1, 127, 128, 129, 256, 257 give ceil(n/128) chunks of <= 128.
  for (int n : {1, 127, 128, 129, 256, 257, 1000}) {
    MockHost k;
    k.block(n, {});
    int frames = 0, chunks = 0;
    for (const auto& c : k.engine.calls)
      if (c.fn == "process") {
        CHECK(c.i1 >= 1 && c.i1 <= 128);
        frames += c.i1;
        ++chunks;
      }
    CHECK(frames == n);
    CHECK(chunks == (n + 127) / 128);
  }
}

void testReplay() {
  RecordingEngine e;
  Adapter m;
  send(m, e, {0x90, 60, 100}, 0);
  send(m, e, {0x90, 64, 90}, 0);
  send(m, e, {0x91, 70, 80}, 0);
  send(m, e, {0xe0, 0, 80}, 0);      // bend on channel 0
  send(m, e, {0xb0, 1, 32}, 0);      // mod wheel
  send(m, e, {0xb0, 64, 127}, 0);    // sustain on channel 0
  send(m, e, {0x80, 64, 0}, 0);      // released while sustained -> still sounding
  send(m, e, {0x81, 70, 0}, 0);      // channel 1 not sustained -> gone
  RecordingEngine fresh;
  m.replay(fresh);
  const std::vector<Call> expected = {
      {"setZonedPitchWheel", 2 * ((0 | (80 << 7)) / kH) - 1.0f, 0, 0, 0},
      {"setModWheel", (1.0f * 32) / kC, 0, 0},
      {"noteOn", 100 / kC, 0, 60, 0, 0},
      {"noteOn", 90 / kC, 0, 64, 0, 0},
      {"sustainOn", 0, 0, 0},
      {"noteOff", 0.0, 0, 64, 0, 0},
  };
  expectCalls(fresh, expected, "replay of held notes and controllers");
  CHECK(m.heldNoteCount() == 2);
  // Sustain released: the sustained note is forgotten.
  send(m, e, {0xb0, 64, 0}, 0);
  CHECK(m.heldNoteCount() == 1);
  // Upstream all-notes-off (CC123 on channel 3) releases every channel (finding H1).
  send(m, e, {0x92, 50, 1}, 0);
  send(m, e, {0xb3, 123, 0}, 0);
  CHECK(m.heldNoteCount() == 0);
  RecordingEngine after;
  m.replay(after);
  for (const auto& c : after.calls) CHECK_MSG(c.fn != "noteOn", "no notes replayed after all-notes-off");
}

void testHighResolutionHelper() {
  CHECK(Adapter::toHighResolutionValue(127, -1) == 1.0f);
  CHECK(Adapter::toHighResolutionValue(0, -1) == 0.0f);
  CHECK(Adapter::toHighResolutionValue(127, 127) == 1.0f);
  CHECK(Adapter::toHighResolutionValue(64, 0) == (64 << 7) / kH);
}

} // namespace

int main() {
  testMappings();
  testIgnoredAndUnsupported();
  testChunkBoundaries();
  testOffsetEdgeCases();
  testReplay();
  testHighResolutionHelper();
  return TEST_SUMMARY("T-MIDI mock (adapter + chunk scheduler)");
}
