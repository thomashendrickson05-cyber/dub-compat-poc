// SPDX-License-Identifier: AGPL-3.0-only
// Unit tests for the renderer's safe-half helpers: WAV float32 encoder/inspector,
// Standard MIDI File reader/writer, and output analysis (non-finite, peak, silence).
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "midi_file.h"
#include "render_analysis.h"
#include "wav_writer.h"
#include "../test_support.h"

namespace {

using Bytes = std::vector<std::uint8_t>;

std::uint32_t le32(const Bytes& b, size_t o) { return b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (std::uint32_t(b[o + 3]) << 24); }

void testWav() {
  std::vector<float> l = {0.0f, 1.0f, -1.0f, 2.5f, -0.0f, 1e-30f, std::numeric_limits<float>::quiet_NaN()};
  std::vector<float> r = {0.5f, -0.5f, 0.25f, -2.5f, 3.0f, -1e-30f, std::numeric_limits<float>::infinity()};
  const float* ch[2] = {l.data(), r.data()};
  Bytes wav;
  std::string error;
  CHECK(vcompat::encodeWavFloat32(ch, 2, l.size(), 48000, wav, error));
  CHECK(wav.size() == 58 + l.size() * 8);
  CHECK(std::memcmp(wav.data(), "RIFF", 4) == 0 && std::memcmp(wav.data() + 8, "WAVE", 4) == 0);
  CHECK(le32(wav, 4) == wav.size() - 8);
  CHECK(le32(wav, 16) == 18);                         // fmt size
  CHECK((wav[20] | (wav[21] << 8)) == 3);             // IEEE float
  CHECK((wav[22] | (wav[23] << 8)) == 2);             // channels
  CHECK(le32(wav, 24) == 48000 && le32(wav, 28) == 48000 * 8);
  CHECK((wav[32] | (wav[33] << 8)) == 8 && (wav[34] | (wav[35] << 8)) == 32);
  CHECK(le32(wav, 46) == l.size());                   // fact frames
  CHECK(le32(wav, 54) == l.size() * 8);               // data bytes
  // Samples are stored bit-exactly, interleaved L R, including NaN/Inf/-0/denormal-range values.
  for (size_t i = 0; i < l.size(); ++i) {
    std::uint32_t a, b;
    std::memcpy(&a, &l[i], 4);
    std::memcpy(&b, &r[i], 4);
    CHECK(le32(wav, 58 + 8 * i) == a);
    CHECK(le32(wav, 62 + 8 * i) == b);
  }
  vcompat::WavInfo info;
  CHECK(vcompat::inspectWavFloat32(wav.data(), wav.size(), info, error));
  CHECK(info.channels == 2 && info.sampleRate == 48000 && info.frames == l.size() && info.formatTag == 3 &&
        info.bitsPerSample == 32 && info.dataOffset == 58);
  // Mono and empty files.
  CHECK(vcompat::encodeWavFloat32(ch, 1, 3, 44100, wav, error));
  CHECK(vcompat::inspectWavFloat32(wav.data(), wav.size(), info, error) && info.channels == 1 && info.frames == 3);
  CHECK(vcompat::encodeWavFloat32(ch, 2, 0, 44100, wav, error));
  CHECK(vcompat::inspectWavFloat32(wav.data(), wav.size(), info, error) && info.frames == 0);
  // Invalid arguments.
  CHECK(!vcompat::encodeWavFloat32(ch, 3, 1, 48000, wav, error));
  CHECK(!vcompat::encodeWavFloat32(ch, 2, 1, 0, wav, error));
  CHECK(!vcompat::encodeWavFloat32(nullptr, 2, 1, 48000, wav, error));
  CHECK(!vcompat::encodeWavFloat32(ch, 2, (size_t(1) << 29) + 10, 48000, wav, error));  // > 4 GiB
  // Corrupted files are rejected by the inspector.
  CHECK(vcompat::encodeWavFloat32(ch, 2, 2, 48000, wav, error));
  for (size_t offset : {0, 4, 8, 16, 20, 22, 28, 32, 34, 38, 46, 50, 54}) {
    Bytes bad = wav;
    bad[offset] ^= 0x01;
    CHECK_MSG(!vcompat::inspectWavFloat32(bad.data(), bad.size(), info, error), "corruption at " + std::to_string(offset));
  }
  Bytes truncated(wav.begin(), wav.end() - 1);
  CHECK(!vcompat::inspectWavFloat32(truncated.data(), truncated.size(), info, error));
}

Bytes header(int format, int tracks, int division) {
  return {'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, std::uint8_t(format), 0, std::uint8_t(tracks),
          std::uint8_t(division >> 8), std::uint8_t(division & 0xff)};
}
void addTrack(Bytes& f, const Bytes& body) {
  f.insert(f.end(), {'M', 'T', 'r', 'k', std::uint8_t(body.size() >> 24), std::uint8_t(body.size() >> 16),
                     std::uint8_t(body.size() >> 8), std::uint8_t(body.size())});
  f.insert(f.end(), body.begin(), body.end());
}

void testMidiFile() {
  std::string error;
  vcompat::MidiFileData d;
  // Format 1: tempo track (120 -> 60 BPM at tick 960) + a note track with running status.
  Bytes f = header(1, 2, 480);
  addTrack(f, {0x00, 0xff, 0x51, 0x03, 0x07, 0xa1, 0x20,     // 500000 us/quarter
               0x87, 0x40, 0xff, 0x51, 0x03, 0x0f, 0x42, 0x40,  // delta 960: 1000000 us/quarter
               0x00, 0xff, 0x2f, 0x00});
  addTrack(f, {0x00, 0xff, 0x03, 0x02, 'h', 'i',            // track name (skipped meta)
               0x00, 0x90, 60, 100,                         // note on at tick 0
               0x00, 64, 90,                                // running status: note on 64
               0x83, 0x60, 0x80, 60, 0,                     // delta 480: note off 60 (tick 480 = 0.5 s)
               0x00, 0xf0, 0x03, 0x7e, 0x01, 0xf7,          // sysex (skipped)
               0x00, 0x90, 60, 0,                           // tick 480: note-on vel 0 (note off)
               0x87, 0x40, 0x80, 64, 0,                     // delta 960 -> tick 1440: 1.0 s + 480 ticks at 60 BPM = 2.0 s
               0x00, 0xe0, 0x00, 0x40,                      // pitch bend
               0x00, 0xd0, 0x30,                            // channel pressure (2 bytes)
               0x00, 0xff, 0x2f, 0x00});
  CHECK(vcompat::parseMidiFile(f.data(), f.size(), 48000, d, error));
  CHECK_MSG(error.empty(), error);
  CHECK(d.format == 1 && d.tracks == 2 && d.ticksPerQuarter == 480);
  CHECK(d.tempoChanges == 2 && d.firstTempoBpm == 120.0);
  CHECK(d.skippedMetaEvents == 1 && d.skippedSysexEvents == 1);
  CHECK(d.events.size() == 7);
  if (d.events.size() == 7) {
    CHECK(d.events[0].sample == 0 && d.events[0].data[1] == 60 && d.events[0].size == 3);
    CHECK(d.events[1].sample == 0 && d.events[1].data[0] == 0x90 && d.events[1].data[1] == 64);
    // tick 480: note-offs, in file order (both are offs)
    CHECK(d.events[2].sample == 24000 && d.events[2].data[0] == 0x80);
    CHECK(d.events[3].sample == 24000 && d.events[3].data[0] == 0x90 && d.events[3].data[2] == 0);
    CHECK(d.events[4].sample == 96000 && d.events[4].data[1] == 64);   // 2.0 s
    CHECK(d.events[5].data[0] == 0xe0 && d.events[5].size == 3);
    CHECK(d.events[6].data[0] == 0xd0 && d.events[6].size == 2 && d.events[6].data[1] == 0x30);
  }
  CHECK(d.endSample == 96000 && std::fabs(d.endSeconds - 2.0) < 1e-12);

  // At the same tick, note-offs sort before note-ons (as JUCE's MidiFile sorter).
  Bytes g = header(0, 1, 96);
  addTrack(g, {0x00, 0x90, 60, 100, 0x60, 0x90, 62, 100, 0x00, 0x80, 60, 0, 0x00, 0xff, 0x2f, 0x00});
  CHECK(vcompat::parseMidiFile(g.data(), g.size(), 48000, d, error));
  CHECK(d.events.size() == 3 && d.events[1].data[0] == 0x80 && d.events[2].data[1] == 62);

  // Writer round trip.
  auto w = vcompat::writeMidiFileFormat0(480, 90.0, {{0, 0x90, 60, 100}, {480, 0x80, 60, 0}, {480, 0xb0, 64, 127}, {960, 0xc0, 3, 0}});
  CHECK(vcompat::parseMidiFile(w.data(), w.size(), 44100, d, error));
  CHECK(d.events.size() == 4 && d.tempoChanges == 1 && std::fabs(d.firstTempoBpm - 90.0) < 1e-3);
  CHECK(d.events.size() == 4 && d.events[3].size == 2 && d.events[1].sample == std::llround(60.0 / 90.0 * 44100));

  // Rejections.
  auto rejects = [&](Bytes bytes, const char* what) {
    vcompat::MidiFileData x;
    std::string e;
    CHECK_MSG(!vcompat::parseMidiFile(bytes.data(), bytes.size(), 48000, x, e), what);
    CHECK_MSG(!e.empty(), what);
  };
  Bytes base = header(0, 1, 96);
  rejects({}, "empty");
  rejects({'M', 'T', 'h', 'd'}, "short header");
  { Bytes x = header(2, 1, 96); addTrack(x, {0x00, 0xff, 0x2f, 0x00}); rejects(x, "format 2"); }
  { Bytes x = header(0, 1, 0xE728); addTrack(x, {0x00, 0xff, 0x2f, 0x00}); rejects(x, "SMPTE division"); }
  { Bytes x = header(0, 1, 0); addTrack(x, {0x00, 0xff, 0x2f, 0x00}); rejects(x, "zero division"); }
  { Bytes x = header(0, 2, 96); addTrack(x, {0x00, 0xff, 0x2f, 0x00}); addTrack(x, {0x00, 0xff, 0x2f, 0x00}); rejects(x, "format 0 with 2 tracks"); }
  { Bytes x = base; addTrack(x, {0x00, 0x90, 60, 100}); rejects(x, "missing end of track"); }
  { Bytes x = base; addTrack(x, {0x00, 0x3c, 0x40, 0x00, 0xff, 0x2f, 0x00}); rejects(x, "data byte without running status"); }
  { Bytes x = base; addTrack(x, {0x00, 0x90, 60, 0x80, 0x00, 0xff, 0x2f, 0x00}); rejects(x, "status byte as data"); }
  { Bytes x = base; addTrack(x, {0x00, 0xf8, 0x00, 0xff, 0x2f, 0x00}); rejects(x, "realtime status in file"); }
  { Bytes x = base; addTrack(x, {0x00, 0xff, 0x51, 0x02, 0x07, 0xa1, 0x00, 0xff, 0x2f, 0x00}); rejects(x, "bad tempo length"); }
  { Bytes x = base; addTrack(x, {0x00, 0xff, 0x51, 0x03, 0, 0, 0, 0x00, 0xff, 0x2f, 0x00}); rejects(x, "zero tempo"); }
  { Bytes x = base; addTrack(x, {0xff, 0xff, 0xff, 0xff, 0x7f, 0x90, 60, 1, 0x00, 0xff, 0x2f, 0x00}); rejects(x, "5-byte delta"); }
  { Bytes x = base; x.insert(x.end(), {'M', 'T', 'r', 'k', 0, 0, 1, 0, 0x00}); rejects(x, "truncated track"); }
  { Bytes x = base; addTrack(x, {0x00, 0x90, 60}); rejects(x, "truncated message"); }
  {  // too long: 2 hours at 120 BPM
    Bytes x = base;
    Bytes body;
    for (int i = 0; i < 30; ++i) body.insert(body.end(), {0x8f, 0xff, 0xff, 0x7f, 0x90, 60, 1});
    body.insert(body.end(), {0x00, 0xff, 0x2f, 0x00});
    addTrack(x, body);
    rejects(x, "longer than the maximum");
  }
  {  // event-count limit
    vcompat::MidiFileLimits limits;
    limits.maxEvents = 2;
    Bytes x = base;
    addTrack(x, {0x00, 0x90, 60, 1, 0x00, 0x90, 61, 1, 0x00, 0x90, 62, 1, 0x00, 0xff, 0x2f, 0x00});
    vcompat::MidiFileData y;
    std::string e;
    CHECK(!vcompat::parseMidiFile(x.data(), x.size(), 48000, y, e, limits));
  }
  CHECK(!vcompat::parseMidiFile(f.data(), f.size(), 0, d, error));
  CHECK(!vcompat::parseMidiFile(f.data(), f.size(), std::nan(""), d, error));
}

void testAnalysis() {
  std::vector<float> l(100, 0.0f), r(100, 0.0f);
  auto a = vcompat::analyzeStereo(l.data(), r.data(), l.size());
  CHECK(a.finite && a.peak == 0.0 && a.rms == 0.0 && a.firstAudibleFrame == -1 && a.firstNonFiniteFrame == -1);
  l[10] = 0.5f;
  r[20] = -2.0f;
  a = vcompat::analyzeStereo(l.data(), r.data(), l.size());
  CHECK(a.finite && a.peak == 2.0 && a.firstAudibleFrame == 10);
  CHECK(std::fabs(a.rms - std::sqrt((0.25 + 4.0) / 200.0)) < 1e-12);
  l[30] = std::numeric_limits<float>::quiet_NaN();
  r[40] = -std::numeric_limits<float>::infinity();
  l[50] = std::numeric_limits<float>::infinity();
  a = vcompat::analyzeStereo(l.data(), r.data(), l.size());
  CHECK(!a.finite && a.firstNonFiniteFrame == 30 && a.nonFiniteSamples == 3 && a.peak == 2.0);
  // Below-threshold output is "silent" for the first-audible measure.
  std::vector<float> q(10, 1e-7f);
  a = vcompat::analyzeStereo(q.data(), q.data(), q.size());
  CHECK(a.firstAudibleFrame == -1 && a.peak > 0.0);
}

} // namespace

int main() {
  testWav();
  testMidiFile();
  testAnalysis();
  return TEST_SUMMARY("renderer formats (WAV, MIDI file, analysis)");
}
