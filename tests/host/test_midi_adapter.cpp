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

// EngineHost fades the old engine out before the new one starts (beginHandover ... replay).
void testHandover() {
  Adapter m;
  RecordingEngine before;
  send(m, before, {0x90, 60, 100}, 0);
  send(m, before, {0x90, 67, 90}, 0);
  m.advance(481);
  m.beginHandover(480);
  RecordingEngine old;
  send(m, old, {0x90, 64, 80}, 3);     // struck and still held at the change
  send(m, old, {0x90, 40, 70}, 4);     // struck after it, lower
  send(m, old, {0x90, 72, 60}, 5);     // struck and released: must not be lost
  send(m, old, {0x80, 72, 33}, 9);
  send(m, old, {0x80, 67, 11}, 10);    // held before, released: must not be struck again
  send(m, old, {0xe0, 0, 80}, 11);
  send(m, old, {0x90, 73, 50}, 12);    // struck, released, struck again: held
  send(m, old, {0x80, 73, 1}, 13);
  send(m, old, {0x90, 73, 55}, 14);
  expectCalls(old, {{"noteOff", 11 / kC, 0, 67, 10, 0}, {"setZonedPitchWheel", 2 * ((0 | (80 << 7)) / kH) - 1.0f, 0, 0, 0}},
              "the old engine gets no new notes");
  RecordingEngine next;
  m.replay(next);
  expectCalls(next, {{"setZonedPitchWheel", 2 * ((0 | (80 << 7)) / kH) - 1.0f, 0, 0, 0},
                     {"noteOn", 100 / kC, 0, 60, 0, 0}, {"noteOn", 80 / kC, 0, 64, 0, 0},
                     {"noteOn", 70 / kC, 0, 40, 0, 0}, {"noteOn", 60 / kC, 0, 72, 0, 0},
                     {"noteOn", 55 / kC, 0, 73, 0, 0}}, "held notes, then the new ones in their order");
  CHECK(m.starting());
  RecordingEngine first;               // still the chunk that struck them
  send(m, first, {0x90, 41, 20}, 7);   // straight to the new engine
  send(m, first, {0x80, 60, 5}, 8);    // held before the change: as usual
  send(m, first, {0x80, 64, 6}, 9);    // struck during it: released in the next chunk
  expectCalls(first, {{"noteOn", 20 / kC, 0, 41, 7, 0}, {"noteOff", 5 / kC, 0, 60, 8, 0}}, "the first chunk");
  RecordingEngine later;
  m.finishHandover(later);
  expectCalls(later, {{"noteOff", 6 / kC, 0, 64, 0, 0}, {"noteOff", 33 / kC, 0, 72, 0, 0}}, "short notes end one chunk later");
  CHECK(!m.starting());
  CHECK(m.heldNoteCount() == 3);
  RecordingEngine after;
  send(m, after, {0x80, 73, 2}, 1);
  expectCalls(after, {{"noteOff", 2 / kC, 0, 73, 1, 0}}, "then everything is as usual");
  // A short note under the pedal, which is lifted during the fade as well.
  m.advance(481);
  m.beginHandover(480);
  send(m, old, {0xb1, 64, 127}, 0);
  send(m, old, {0x91, 80, 90}, 1);
  send(m, old, {0x81, 80, 0}, 2);
  send(m, old, {0xb1, 64, 0}, 3);
  RecordingEngine struck, released;
  m.replay(struck);
  CHECK(struck.calls.back() == (Call{"noteOn", 90 / kC, 0, 80, 0, 1}));
  m.finishHandover(released);
  expectCalls(released, {{"noteOff", 0, 0, 80, 0, 1}}, "is not lost either");
  // The pedal is lifted only in the chunk that strikes the note: the note-off waits for the next one.
  m.beginHandover(480);
  send(m, old, {0xb1, 64, 127}, 0);
  send(m, old, {0x91, 81, 90}, 1);
  send(m, old, {0x81, 81, 0}, 2);
  RecordingEngine under, lifted, ended;
  m.replay(under);
  CHECK(under.calls[under.calls.size() - 2] == (Call{"noteOn", 90 / kC, 0, 81, 0, 1}) && under.calls.back().fn == "sustainOn");
  send(m, lifted, {0xb1, 64, 0}, 3);
  expectCalls(lifted, {{"sustainOff", 0, 0, 3, 1}}, "only the pedal");
  m.finishHandover(ended);
  expectCalls(ended, {{"noteOff", 0, 0, 81, 0, 1}}, "the note ends one chunk later");
  // Struck just before the change, released during the fade: the old engine is told, and the new
  // one plays the note as briefly as it can. A note that is a little older is over.
  RecordingEngine playing, fadingOut, brief, over;
  send(m, playing, {0x92, 30, 90}, 0);
  m.advance(100);
  send(m, playing, {0x92, 31, 90}, 0);
  m.advance(450);
  m.beginHandover(480);
  send(m, fadingOut, {0x82, 30, 7}, 5);
  send(m, fadingOut, {0x82, 31, 8}, 6);
  expectCalls(fadingOut, {{"noteOff", 7 / kC, 0, 30, 5, 2}, {"noteOff", 8 / kC, 0, 31, 6, 2}}, "the old engine hears both releases");
  m.replay(brief);
  int struckAgain = 0;
  for (const auto& c : brief.calls)
    if (c.fn == "noteOn" && c == Call{"noteOn", 90 / kC, 0, 31, 0, 2}) ++struckAgain;
    else CHECK(!(c == Call{"noteOn", 90 / kC, 0, 30, 0, 2}));
  CHECK(struckAgain == 1);
  m.finishHandover(over);
  expectCalls(over, {{"noteOff", 8 / kC, 0, 31, 0, 2}}, "and ends in the second chunk");
  // All notes off during the fade: nothing is struck, nothing is released later.
  for (const std::uint8_t number : {std::uint8_t(123), std::uint8_t(120)}) {
    m.advance(481);
    m.beginHandover(480);
    send(m, old, {0x90, 50, 80}, 0);
    send(m, old, {0x80, 50, 0}, 1);
    send(m, old, {0xb0, number, 0}, 2);
    RecordingEngine quiet;
    m.replay(quiet);
    for (const auto& c : quiet.calls) CHECK_MSG(c.fn != "noteOn", "nothing struck after all notes off during the fade");
    RecordingEngine silent;
    m.finishHandover(silent);
    CHECK(silent.calls.empty());
    CHECK(m.heldNoteCount() == 0);
  }
}

// What the engine does with the calls: which notes sound, and which were cancelled because they
// ended in the chunk that struck them (a voice takes one event in each chunk).
struct SoundingEngine {
  bool fresh[16][128] = {}, cancelled[16][128] = {};
  void end(int c, int n) { if (sounding[c][n] && fresh[c][n]) cancelled[c][n] = true; sounding[c][n] = released[c][n] = false; }
  void chunk() { for (auto& c : fresh) for (bool& n : c) n = false; }
  bool pedal[16] = {}, sounding[16][128] = {}, released[16][128] = {};
  int struck[16][128] = {};
  void noteOn(int n, float, int, int c) { sounding[c][n] = fresh[c][n] = true; released[c][n] = cancelled[c][n] = false; ++struck[c][n]; }
  void noteOff(int n, float, int, int c) { if (pedal[c]) released[c][n] = true; else end(c, n); }
  void sustainOn(int c) { pedal[c] = true; }
  void sustainOff(int, int c) { pedal[c] = false; for (int n = 0; n < 128; ++n) if (released[c][n]) end(c, n); }
  void allNotesOff(int, int) {
    for (int c = 0; c < 16; ++c) for (int n = 0; n < 128; ++n) sounding[c][n] = released[c][n] = false;
  }
  void allSoundsOff() { allNotesOff(0, 0); }
  void setAftertouch(float, float, int, int) {}
  void setChannelAftertouch(int, float, int) {}
  void setZonedPitchWheel(float, int, int) {}
  void setChannelSlide(int, float, int) {}
  void setModWheel(float, int) {}
  void sostenutoOn(int) {}
  void sostenutoOff(int, int) {}
};

// Random playing over many changes of engine: no note hangs, none is missing and none that was
// struck during a fade or just before it is lost, compared with a plain model of the keys and pedals.
void testRandomHandovers() {
  std::uint32_t state = 12345;
  const auto random = [&](int n) { state = state * 1664525u + 1013904223u; return static_cast<int>((state >> 8) % static_cast<std::uint32_t>(n)); };
  long changes = 0, struckInFade = 0, struckBefore = 0, pedalInFirstChunk = 0;
  for (int run = 0; run < 1000; ++run) {
    vcompat::MidiAdapter<SoundingEngine> m;
    SoundingEngine engines[2];
    int now = 0;
    bool fading = false, fresh = false;
    bool key[2][128] = {}, pedal[2] = {}, ringing[2][128] = {};
    bool wanted[2][128] = {}, brief[2][128] = {};
    long time = 0, struckAt[2][128] = {};
    const int recent = 480;
    // A note shorter than the fade is released a chunk after the change. A pedal that went
    // down in between, within the same few milliseconds, keeps it until the pedal is up.
    const auto lateReleases = [&] {
      if (fresh)
        for (int k = 0; k < 2; ++k)
          for (int i = 0; i < 128; ++i)
            CHECK_MSG(!wanted[k][i] || !engines[now].cancelled[k][i], "a note struck during the fade is not cancelled");
      engines[now].chunk();
      if (m.starting()) m.finishHandover(engines[now]);
      for (int k = 0; k < 2; ++k)
        for (int i = 0; i < 128; ++i) {
          if (brief[k][i] && !key[k][i] && pedal[k]) ringing[k][i] = true;
          brief[k][i] = false;
        }
    };
    for (int step = 0; step < 400; ++step) {
      const int passed = random(60);
      time += passed;
      m.advance(passed);
      const int action = random(20), c = random(2), n = 50 + random(6);
      std::uint8_t b[3] = {0, static_cast<std::uint8_t>(n), static_cast<std::uint8_t>(1 + random(127))};
      if (action < 8) {
        b[0] = static_cast<std::uint8_t>(0x90 | c);
        key[c][n] = true; ringing[c][n] = brief[c][n] = false; struckAt[c][n] = time;
        if (fading) { wanted[c][n] = true; ++struckInFade; }
      }
      else if (action < 15) {
        b[0] = static_cast<std::uint8_t>(0x80 | c);
        if (key[c][n] && pedal[c]) ringing[c][n] = true;
        if (key[c][n] && (fresh || (fading && !pedal[c])) && wanted[c][n]) brief[c][n] = true;
        key[c][n] = false;
      }
      else if (action < 17) {
        pedal[c] = !pedal[c];
        b[0] = static_cast<std::uint8_t>(0xb0 | c); b[1] = 64; b[2] = pedal[c] ? 127 : 0;
        if (!pedal[c])
          for (int i = 0; i < 128; ++i) {
            if ((fading || fresh) && wanted[c][i] && ringing[c][i]) brief[c][i] = true;
            if (fresh && wanted[c][i] && ringing[c][i]) ++pedalInFirstChunk;
            ringing[c][i] = false;
          }
      }
      else if (action == 17 && !random(6)) {
        b[0] = 0xb0; b[1] = random(2) ? 123 : 120; b[2] = 0;
        for (int k = 0; k < 2; ++k) for (int i = 0; i < 128; ++i) key[k][i] = ringing[k][i] = wanted[k][i] = brief[k][i] = false;
      }
      else {
        // The host's next step: begin a change, or finish the one that runs.
        if (!fading) {
          lateReleases();
          fresh = false;
          if (random(2)) {
            m.beginHandover(recent);
            fading = true;
            for (int k = 0; k < 2; ++k)
              for (int i = 0; i < 128; ++i) {
                wanted[k][i] = (key[k][i] || ringing[k][i]) && time - struckAt[k][i] <= recent;
                struckBefore += wanted[k][i];
              }
          }
        }
        else {
          now ^= 1;
          engines[now] = SoundingEngine();
          m.replay(engines[now]);
          fading = false; fresh = true; ++changes;
          for (int k = 0; k < 2; ++k)
            for (int i = 0; i < 128; ++i) {
              CHECK_MSG(!wanted[k][i] || engines[now].struck[k][i] == 1, "a note struck during the fade is played once");

            }
        }
        if (!fading && !fresh)
          for (int k = 0; k < 2; ++k)
            for (int i = 0; i < 128; ++i) {
              const bool should = key[k][i] || ringing[k][i];
              CHECK_MSG(engines[now].sounding[k][i] == should, std::string("run ") + std::to_string(run) + " note " + std::to_string(i) + (should ? " is missing" : " hangs"));
            }
        continue;
      }
      m.process(engines[now], b, 3, 0);
    }
  }
  std::printf("random hand-overs: %ld changes, %ld notes struck during a fade, %ld just before it, %ld ended by the pedal in the first chunk\n",
              changes, struckInFade, struckBefore, pedalInFirstChunk);
  CHECK(changes > 1000 && struckInFade > 1000 && struckBefore > 1000 && pedalInFirstChunk > 1000);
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
  testHandover();
  testRandomHandovers();
  testHighResolutionHelper();
  return TEST_SUMMARY("T-MIDI mock (adapter + chunk scheduler)");
}
