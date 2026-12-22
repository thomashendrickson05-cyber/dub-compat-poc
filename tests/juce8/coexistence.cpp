// SPDX-License-Identifier: AGPL-3.0-only
//
// T-JUCE8 (handoff R6 and test catalog 5.1; milestone P7): one executable that links
// JUCE 8.0.6 (51a8a6d) juce_core, juce_audio_basics, juce_audio_processors and
// juce_audio_utils (DUB MACHINE's plug-in target links juce_audio_utils) together with
// vcompat_core and vcompat_upstream.
//
// Modes:
//   selftest FIXTURES VECTORS   JUCE API checks (String, Base64, MemoryOutputStream,
//                               FloatVectorOperations), the committed T-SHIM reference
//                               vectors still equal what JUCE produces, floating-point
//                               register nesting under juce::ScopedNoDenormals, two
//                               processor instances, allocation-free processBlock.
//   vectors OUT                 write the T-SHIM reference vectors (shim_vectors.cpp,
//                               tests/juce_vectors/juce806_shim_vectors.tsv).
//   render [options]            render a preset through a juce::AudioProcessor whose
//                               processBlock (ScopedNoDenormals, juce::MidiBuffer) drives
//                               vcompat::EngineHost; WAV written with juce::WavAudioFormat.
//                               tests/juce8/juce8_tests.py compares it with compat-render.
//
// The processor below is test code: it shows how a JUCE plug-in's processBlock can host
// the engine (as DUB MACHINE's would), without a GUI, a plug-in format or any change to
// DUB MACHINE.

#define VCOMPAT_DEFINE_COUNTING_ALLOCATOR
#include "counting_allocator.h"

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_events/juce_events.h>

#include "vcompat/engine_host.h"
#include "vcompat/preset.h"

#include "test_support.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "fp_register.h"  // tests/: MXCSR (x86-64) or FPCR (AArch64), P9

std::string namesCheckSummary();  // coexistence_names.cpp
std::string makeShimVectors(const std::string& source, const std::string& generatedBy);  // shim_vectors.cpp

static const char* const kVectorsSource =
    "JUCE 8.0.6 at 51a8a6d7aeae7326956d747737ccf1575e61e209 (DUB MACHINE's pin), via cmake/Juce8.cmake";
static const char* const kVectorsCommand = "juce8_coexistence vectors tests/juce_vectors/juce806_shim_vectors.tsv";

static_assert(JUCE_MAJOR_VERSION == 8 && JUCE_MINOR_VERSION == 0 && JUCE_BUILDNUMBER == 6,
              "T-JUCE8 must build against JUCE 8.0.6 (DUB MACHINE's pin)");

namespace {

  // Flush-to-zero bits: x86 MXCSR FTZ|DAZ (0x8040), AArch64 FPCR.FZ (bit 24); P9 added AArch64.
  constexpr std::uint64_t kFtzDaz = vtest::kFpFlushBits;
  using FpValue = std::uint64_t;

  // Read and written directly (JUCE 8 keeps its own accessors private), so the checks are
  // independent of both JUCE and the shim.
  FpValue fpRegister() { return vtest::readFpRegister(); }
  void setFpRegister(FpValue value) { vtest::writeFpRegister(value); }

  // ------------------------------------------------------------------ helpers
  std::vector<std::uint8_t> readFileBytes(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  }

  // ------------------------------------------------------------------ processor
  // A JUCE AudioProcessor that renders through vcompat::EngineHost. processBlock follows
  // the rules of EngineHost::process: no allocation, no lock, no file access. MIDI is
  // copied from the juce::MidiBuffer into a preallocated array of vcompat::MidiEvent.
  class CompatProcessor final : public juce::AudioProcessor {
    public:
      static constexpr int kMaxEventsPerBlock = 4096;

      explicit CompatProcessor(vcompat::EngineHost::Options options)
          : juce::AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
            host_(std::move(options)),
            events_(static_cast<size_t>(kMaxEventsPerBlock)) { }

      const juce::String getName() const override { return "vcompat JUCE 8 coexistence test"; }
      void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override {
        prepared_ = host_.prepare(sampleRate, maximumExpectedSamplesPerBlock);
      }
      void releaseResources() override { }
      bool isBusesLayoutSupported(const BusesLayout& layouts) const override {
        return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && layouts.inputBuses.isEmpty();
      }

      void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;  // as DUB MACHINE's processBlock (PluginProcessor.cpp:122)
        int count = 0;
        for (const auto meta : midi) {
          if (meta.numBytes < 1 || meta.numBytes > 3) { ++skippedLongMessages_; continue; }
          if (count == kMaxEventsPerBlock) { ++droppedEvents_; continue; }
          vcompat::MidiEvent& e = events_[static_cast<size_t>(count++)];
          e.sampleOffset = meta.samplePosition;
          e.size = static_cast<std::uint8_t>(meta.numBytes);
          e.data[0] = e.data[1] = e.data[2] = 0;
          std::memcpy(e.data, meta.data, static_cast<size_t>(meta.numBytes));
        }
        fpBeforeEngine_ = fpRegister();
        if (buffer.getNumChannels() == 2 && prepared_)
          host_.process(buffer.getArrayOfWritePointers(), buffer.getNumSamples(), events_.data(), count);
        else
          buffer.clear();
        fpAfterEngine_ = fpRegister();
      }
      using juce::AudioProcessor::processBlock;  // the double-precision overload stays JUCE's

      double getTailLengthSeconds() const override { return 0.0; }
      bool acceptsMidi() const override { return true; }
      bool producesMidi() const override { return false; }
      bool hasEditor() const override { return false; }  // no GUI (owner's restriction)
      juce::AudioProcessorEditor* createEditor() override { return nullptr; }
      int getNumPrograms() override { return 1; }
      int getCurrentProgram() override { return 0; }
      void setCurrentProgram(int) override { }
      const juce::String getProgramName(int) override { return {}; }
      void changeProgramName(int, const juce::String&) override { }
      void getStateInformation(juce::MemoryBlock&) override { }
      void setStateInformation(const void*, int) override { }

      vcompat::EngineHost& host() { return host_; }
      bool prepared() const { return prepared_; }
      FpValue fpBeforeEngine() const { return fpBeforeEngine_; }
      FpValue fpAfterEngine() const { return fpAfterEngine_; }
      std::uint64_t skippedLongMessages() const { return skippedLongMessages_; }
      std::uint64_t droppedEvents() const { return droppedEvents_; }

    private:
      vcompat::EngineHost host_;
      std::vector<vcompat::MidiEvent> events_;
      bool prepared_ = false;
      FpValue fpBeforeEngine_ = 0, fpAfterEngine_ = 0;
      std::uint64_t skippedLongMessages_ = 0, droppedEvents_ = 0;
  };

  struct TimedMessage {
    std::int64_t sample;
    juce::MidiMessage message;
  };

  // A C minor seventh chord, MIDI notes 48 51 55 58, on channel 1 at compat-render's default
  // velocities: note-ons at sample 0 with lround(0.8 * 127) = 102, note-offs after `length`
  // seconds with lround(0.5 * 127) = 64. juce8_tests.py gives compat-render the same notes
  // as numbers (--notes 48,51,55,58): compat-render's note names follow upstream
  // Tuning::noteToMidiKey, in which A and B sit below C of the same octave ("Bb3" is 46).
  std::vector<TimedMessage> chordEvents(double rate, double length) {
    std::vector<TimedMessage> events;
    const auto off = static_cast<std::int64_t>(length * rate);
    for (int note : {48, 51, 55, 58}) events.push_back({0, juce::MidiMessage::noteOn(1, note, static_cast<juce::uint8>(102))});
    for (int note : {48, 51, 55, 58}) events.push_back({off, juce::MidiMessage::noteOff(1, note, static_cast<juce::uint8>(64))});
    return events;
  }

  // Reads a standard MIDI file with juce::MidiFile. createMatchingNoteOffs = false: JUCE
  // would otherwise add note-offs for unmatched note-ons, which compat-render (and the
  // engine) never receive. Sample position = llround(seconds * rate), as compat-render.
  bool midiFileEvents(const std::string& path, double rate, std::vector<TimedMessage>& events, std::string& error) {
    juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(path)));
    juce::FileInputStream in(file);
    if (!in.openedOk()) { error = "cannot open " + path; return false; }
    juce::MidiFile midiFile;
    int format = 0;
    if (!midiFile.readFrom(in, false, &format)) { error = "juce::MidiFile cannot read " + path; return false; }
    midiFile.convertTimestampTicksToSeconds();
    for (int t = 0; t < midiFile.getNumTracks(); ++t) {
      const juce::MidiMessageSequence* track = midiFile.getTrack(t);
      for (int i = 0; i < track->getNumEvents(); ++i) {
        const juce::MidiMessage& m = track->getEventPointer(i)->message;
        if (m.isMetaEvent() || m.isSysEx()) continue;
        events.push_back({static_cast<std::int64_t>(std::llround(m.getTimeStamp() * rate)), m});
      }
    }
    std::stable_sort(events.begin(), events.end(), [](const TimedMessage& a, const TimedMessage& b) { return a.sample < b.sample; });
    return true;
  }

  struct RenderSettings {
    std::string preset, out, midi;
    double rate = 48000, bpm = 120, length = 3.0, tail = 2.0;
    int block = 128;
    std::int64_t frames = 0;  // required with --midi (from compat-render's report)
    bool deterministic = false;
    int seedBase = 0;
  };

  struct RenderResult {
    bool ok = false;
    std::string error;
    std::vector<float> left, right;
    std::uint64_t allocationsAfterWarmup = 0, freesAfterWarmup = 0, allocationsWarmup = 0;
    std::uint64_t juceMidiEvents = 0, blocks = 0, skippedLongMessages = 0, droppedEvents = 0;
    FpValue fpOutside = 0, fpInside = 0, fpAfterEngine = 0, fpAfterBlock = 0;
    bool fpNestingOk = true;
    vcompat::HostStats stats;
    std::string loadStatus;
    int tier = 0;
  };

  RenderResult renderThroughProcessor(const RenderSettings& s) {
    RenderResult r;
    std::vector<TimedMessage> events;
    std::int64_t frames = s.frames;
    if (s.midi.empty()) {
      events = chordEvents(s.rate, s.length);
      if (frames == 0) frames = static_cast<std::int64_t>(s.length * s.rate) + static_cast<std::int64_t>(s.tail * s.rate);
    }
    else if (!midiFileEvents(s.midi, s.rate, events, r.error)) {
      return r;
    }
    if (frames <= 0) { r.error = "nothing to render (give --frames with --midi)"; return r; }

    const std::vector<std::uint8_t> bytes = readFileBytes(s.preset);
    if (bytes.empty()) { r.error = "cannot read " + s.preset; return r; }

    vcompat::EngineHost::Options options;
    options.coalesceQueuedRequests = false;  // as compat-render
    options.deterministicSeeds = s.deterministic;
    options.seedBase = s.seedBase;
    CompatProcessor processor(options);
    processor.setPlayConfigDetails(0, 2, s.rate, s.block);
    processor.prepareToPlay(s.rate, s.block);
    if (!processor.prepared()) { r.error = "EngineHost::prepare failed"; return r; }
    processor.host().setBpm(s.bpm);
    const std::uint64_t id = processor.host().requestLoad(bytes);
    if (!id || !processor.host().waitForBuilds(600.0)) { r.error = "preset build did not complete"; return r; }
    const auto outcomes = processor.host().takeLoadOutcomes();
    if (outcomes.size() != 1) { r.error = "unexpected load outcome"; return r; }
    r.loadStatus = vcompat::toString(outcomes[0].status);
    r.tier = outcomes[0].report.tier;
    if (outcomes[0].status != vcompat::LoadStatus::Built) { r.error = "preset not built: " + r.loadStatus; return r; }

    r.left.assign(static_cast<size_t>(frames), 0.0f);
    r.right.assign(static_cast<size_t>(frames), 0.0f);
    juce::AudioBuffer<float> buffer(2, s.block);
    juce::MidiBuffer midi;
    midi.ensureSize(4096);
    size_t next = 0;
    const auto warmupFrames = static_cast<std::int64_t>(s.rate);
    vcompat_alloc::Snapshot atWarmup{}, start = vcompat_alloc::snapshot();
    bool warmupRecorded = false;
    for (std::int64_t pos = 0; pos < frames; pos += s.block) {
      const int n = static_cast<int>(std::min<std::int64_t>(s.block, frames - pos));
      buffer.setSize(2, n, false, false, true);  // keeps its allocation
      midi.clear();
      while (next < events.size() && events[next].sample < pos + n) {
        midi.addEvent(events[next].message, static_cast<int>(events[next].sample - pos));
        ++next;
        ++r.juceMidiEvents;
      }
      const FpValue outside = fpRegister();
      {
        vcompat_alloc::AudioScope scope;
        processor.processBlock(buffer, midi);
      }
      const FpValue afterBlock = fpRegister();
      if (r.blocks == 0) {
        r.fpOutside = outside;
        r.fpInside = processor.fpBeforeEngine();
        r.fpAfterEngine = processor.fpAfterEngine();
        r.fpAfterBlock = afterBlock;
      }
#if VTEST_HAVE_FP_REGISTER
      // ScopedNoDenormals sets FTZ|DAZ (AArch64: FZ); EngineHost must hand the register back
      // unchanged; ScopedNoDenormals restores the caller's value.
      if ((processor.fpBeforeEngine() & kFtzDaz) != kFtzDaz || processor.fpAfterEngine() != processor.fpBeforeEngine() ||
          afterBlock != outside)
        r.fpNestingOk = false;
#endif
      std::memcpy(r.left.data() + pos, buffer.getReadPointer(0), sizeof(float) * static_cast<size_t>(n));
      std::memcpy(r.right.data() + pos, buffer.getReadPointer(1), sizeof(float) * static_cast<size_t>(n));
      ++r.blocks;
      if (!warmupRecorded && pos + n >= warmupFrames) {
        atWarmup = vcompat_alloc::snapshot();
        warmupRecorded = true;
      }
    }
    const vcompat_alloc::Snapshot end = vcompat_alloc::snapshot();
    if (!warmupRecorded) atWarmup = end;
    r.allocationsWarmup = atWarmup.allocations - start.allocations;
    r.allocationsAfterWarmup = end.allocations - atWarmup.allocations;
    r.freesAfterWarmup = end.frees - atWarmup.frees;
    if (next != events.size())
      std::printf("note: %zu MIDI event(s) at or after the end of the render were not sent\n", events.size() - next);
    processor.host().serviceRetired();
    r.stats = processor.host().stats();
    r.skippedLongMessages = processor.skippedLongMessages();
    r.droppedEvents = processor.droppedEvents();
    r.ok = true;
    return r;
  }

  bool writeWavWithJuce(const std::string& path, const RenderResult& r, double rate, std::string& error) {
    juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(path)));
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (stream == nullptr) { error = "cannot create " + path; return false; }
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), rate, 2, 32, {}, 0));
    if (writer == nullptr) { error = "juce::WavAudioFormat cannot write 32-bit float"; return false; }
    stream.release();  // owned by the writer now
    const float* channels[2] = {r.left.data(), r.right.data()};
    if (!writer->writeFromFloatArrays(channels, 2, static_cast<int>(r.left.size()))) { error = "WAV write failed"; return false; }
    return true;
  }

  // ------------------------------------------------------------------ selftest
  void checkJuceApis() {
    std::printf("JUCE version: %s\n", juce::SystemStats::getJUCEVersion().toRawUTF8());
    CHECK(juce::SystemStats::getJUCEVersion() == "JUCE v8.0.6");

    // juce::String
    CHECK(juce::String("  Tuning  ").trim() == "Tuning");
    CHECK(juce::String("AbC").toLowerCase() == "abc");
    CHECK(juce::String(" 42x").getIntValue() == 42);
    CHECK(juce::String("1.5").getDoubleValue() == 1.5);
    CHECK(juce::String("1.0.6").upToLastOccurrenceOf(".", false, true) == "1.0");
    CHECK(juce::String("1.0.6").fromFirstOccurrenceOf(".", false, true) == "0.6");
    CHECK(juce::String::fromUTF8("\xc3\xa9t\xc3\xa9").length() == 3);  // code points

    // juce::Base64: RFC 4648 section 10 vectors, both directions.
    const char* plain[] = {"", "f", "fo", "foo", "foob", "fooba", "foobar"};
    const char* coded[] = {"", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"};
    for (int i = 0; i < 7; ++i) {
      CHECK(juce::Base64::toBase64(plain[i], std::strlen(plain[i])) == coded[i]);
      juce::MemoryOutputStream decoded;
      CHECK(juce::Base64::convertFromBase64(decoded, coded[i]));
      CHECK(decoded.getDataSize() == std::strlen(plain[i]));
      CHECK(std::memcmp(decoded.getData(), plain[i], decoded.getDataSize()) == 0);
    }
    {
      juce::MemoryOutputStream bad;
      CHECK(!juce::Base64::convertFromBase64(bad, "Zm9v!"));
    }

    // juce::MemoryOutputStream
    juce::MemoryOutputStream m;
    m.write("ab", 2);
    m.writeInt(0x04030201);  // little-endian
    CHECK(m.getDataSize() == 6);
    const auto* bytes = static_cast<const std::uint8_t*>(m.getData());
    CHECK(bytes[0] == 'a' && bytes[1] == 'b' && bytes[2] == 1 && bytes[3] == 2 && bytes[4] == 3 && bytes[5] == 4);

    // juce::FloatVectorOperations: arithmetic and the denormal switch.
    float a[37], b[37];
    for (int i = 0; i < 37; ++i) { a[i] = static_cast<float>(i); b[i] = 0.5f; }
    juce::FloatVectorOperations::add(a, b, 37);
    bool sumOk = true;
    for (int i = 0; i < 37; ++i) sumOk = sumOk && a[i] == static_cast<float>(i) + 0.5f;
    CHECK(sumOk);
#if VTEST_HAVE_FP_REGISTER
    const FpValue original = fpRegister();
    juce::FloatVectorOperations::disableDenormalisedNumberSupport(true);
    const FpValue disabled = fpRegister();
    juce::FloatVectorOperations::disableDenormalisedNumberSupport(false);
    const FpValue enabled = fpRegister();
    setFpRegister(original);
    std::printf("FloatVectorOperations: %s original 0x%04llX, disabled 0x%04llX, enabled 0x%04llX\n", VTEST_FP_REGISTER_NAME,
                (unsigned long long)original, (unsigned long long)disabled, (unsigned long long)enabled);
    CHECK((disabled & kFtzDaz) == kFtzDaz);  // the same mask the shim uses (compat/shim)
    CHECK((enabled & kFtzDaz) == 0);
    CHECK(fpRegister() == original);
    {
      // A denormal really is flushed while the switch is on.
      juce::ScopedNoDenormals guard;
      volatile float tiny = 1e-38f;
      volatile float r = tiny * 1e-5f;
      CHECK(r == 0.0f);
    }
    CHECK(fpRegister() == original);
#endif
  }

  void checkVectors(const std::string& path) {
    const std::vector<std::uint8_t> committed = readFileBytes(path);
    const std::string now = makeShimVectors(kVectorsSource, kVectorsCommand);
    const std::string old(committed.begin(), committed.end());
    std::printf("T-SHIM reference vectors: %zu bytes committed, %zu bytes from JUCE now\n", old.size(), now.size());
    if (old != now) {
      std::istringstream a(old), b(now);
      std::string la, lb;
      int line = 0;
      while (true) {
        ++line;
        const bool ga = static_cast<bool>(std::getline(a, la)), gb = static_cast<bool>(std::getline(b, lb));
        if (!ga && !gb) break;
        if (la != lb || ga != gb) {
          std::printf("first difference at line %d:\n  committed: %s\n  JUCE now:  %s\n", line, la.c_str(), lb.c_str());
          break;
        }
      }
    }
    CHECK_MSG(old == now, "committed T-SHIM vectors equal what JUCE 8.0.6 produces (regenerate with 'vectors')");
  }

  void checkProcessor(const std::string& fixtures) {
    RenderSettings s;
    s.preset = fixtures + "/fx_chain.vital";
    s.length = 1.5;
    s.tail = 1.0;
    s.deterministic = true;
    const RenderResult r = renderThroughProcessor(s);
    CHECK_MSG(r.ok, r.error);
    if (!r.ok) return;
    float peak = 0.0f;
    bool finite = true;
    for (size_t i = 0; i < r.left.size(); ++i) {
      finite = finite && std::isfinite(r.left[i]) && std::isfinite(r.right[i]);
      peak = std::max(peak, std::max(std::fabs(r.left[i]), std::fabs(r.right[i])));
    }
    std::printf("processor: fx_chain %zu frames in %llu blocks, peak %.4f, finite %s, tier %d, %llu JUCE MIDI events\n",
                r.left.size(), static_cast<unsigned long long>(r.blocks), peak, finite ? "yes" : "no", r.tier,
                static_cast<unsigned long long>(r.juceMidiEvents));
    CHECK(finite);
    CHECK(peak > 0.01f);
    CHECK(r.stats.midiNoteOn == 4 && r.stats.midiNoteOff == 4);
    std::printf("processor: FP register (%s) outside 0x%04llX, inside processBlock 0x%04llX, after EngineHost::process "
                "0x%04llX, after processBlock 0x%04llX; nesting %s\n", VTEST_FP_REGISTER_NAME,
                (unsigned long long)r.fpOutside, (unsigned long long)r.fpInside, (unsigned long long)r.fpAfterEngine,
                (unsigned long long)r.fpAfterBlock, r.fpNestingOk ? "ok in every block" : "BROKEN");
    CHECK(r.fpNestingOk);
    std::printf("processor: allocation counting %s; allocations in processBlock during warm-up %llu, after warm-up %llu "
                "(frees %llu)\n", vcompat_alloc::mode(), static_cast<unsigned long long>(r.allocationsWarmup),
                static_cast<unsigned long long>(r.allocationsAfterWarmup), static_cast<unsigned long long>(r.freesAfterWarmup));
    if (vcompat_alloc::available()) {
      CHECK(r.allocationsAfterWarmup == 0);
      CHECK(r.freesAfterWarmup == 0);
    }

    // The same with the host thread already in FTZ|DAZ (ScopedNoDenormals then changes
    // nothing, and the engine must still leave the register as it found it).
#if VTEST_HAVE_FP_REGISTER
    const FpValue original = fpRegister();
    juce::FloatVectorOperations::disableDenormalisedNumberSupport(true);
    const RenderResult r2 = renderThroughProcessor(s);
    const FpValue stillSet = fpRegister();
    setFpRegister(original);
    CHECK(r2.ok && r2.fpNestingOk);
    CHECK((stillSet & kFtzDaz) == kFtzDaz);
    CHECK(r2.ok && r2.left == r.left && r2.right == r.right);
    std::printf("processor: host thread already FTZ|DAZ: nesting %s, output identical %s\n", r2.fpNestingOk ? "ok" : "BROKEN",
                (r2.ok && r2.left == r.left && r2.right == r.right) ? "yes" : "no");
#endif

    // Two processor instances alive at once (two plug-in instances in one host), rendered
    // block-interleaved on one thread, deterministic: identical outputs.
    {
      vcompat::EngineHost::Options o;
      o.coalesceQueuedRequests = false;
      o.deterministicSeeds = true;
      CompatProcessor p1(o), p2(o);
      const auto bytes = readFileBytes(s.preset);
      for (CompatProcessor* p : {&p1, &p2}) {
        p->setPlayConfigDetails(0, 2, 48000, 256);
        p->prepareToPlay(48000, 256);
        p->host().requestLoad(bytes);
        CHECK(p->host().waitForBuilds(600.0));
        p->host().takeLoadOutcomes();
      }
      juce::AudioBuffer<float> b1(2, 256), b2(2, 256);
      juce::MidiBuffer m1, m2;
      bool same = true;
      for (int block = 0; block < 300; ++block) {
        m1.clear();
        m2.clear();
        if (block == 0)
          for (int note : {50, 57, 62}) { m1.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 17); m2.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 17); }
        if (block == 150)
          for (int note : {50, 57, 62}) { m1.addEvent(juce::MidiMessage::noteOff(1, note), 3); m2.addEvent(juce::MidiMessage::noteOff(1, note), 3); }
        p1.processBlock(b1, m1);
        p2.processBlock(b2, m2);
        for (int c = 0; c < 2; ++c)
          same = same && std::memcmp(b1.getReadPointer(c), b2.getReadPointer(c), sizeof(float) * 256) == 0;
      }
      std::printf("two processor instances, deterministic, interleaved: outputs identical %s\n", same ? "yes" : "no");
      CHECK(same);
    }
  }

  int usage() {
    std::printf("usage: juce8_coexistence selftest FIXTURES_DIR VECTORS_FILE\n"
                "       juce8_coexistence vectors OUT_FILE\n"
                "       juce8_coexistence render --preset P --out W.wav [--midi M.mid --frames N]\n"
                "                         [--rate 48000] [--block 128] [--bpm 120] [--length 3] [--tail 2]\n"
                "                         [--deterministic [--seed-base N]]\n");
    return 2;
  }

  int renderMain(int argc, char** argv) {
    RenderSettings s;
    for (int i = 2; i < argc; ++i) {
      const std::string a = argv[i];
      auto value = [&](const char* name) -> std::string {
        if (i + 1 >= argc) { std::printf("error: %s needs a value\n", name); std::exit(2); }
        return argv[++i];
      };
      if (a == "--preset") s.preset = value("--preset");
      else if (a == "--out") s.out = value("--out");
      else if (a == "--midi") s.midi = value("--midi");
      else if (a == "--frames") s.frames = std::stoll(value("--frames"));
      else if (a == "--rate") s.rate = std::stod(value("--rate"));
      else if (a == "--block") s.block = std::stoi(value("--block"));
      else if (a == "--bpm") s.bpm = std::stod(value("--bpm"));
      else if (a == "--length") s.length = std::stod(value("--length"));
      else if (a == "--tail") s.tail = std::stod(value("--tail"));
      else if (a == "--deterministic") s.deterministic = true;
      else if (a == "--seed-base") s.seedBase = std::stoi(value("--seed-base"));
      else { std::printf("error: unknown option %s\n", a.c_str()); return usage(); }
    }
    if (s.preset.empty() || s.out.empty() || s.block < 1 || s.block > 65536) return usage();
    const RenderResult r = renderThroughProcessor(s);
    if (!r.ok) { std::printf("error: %s\n", r.error.c_str()); return 1; }
    std::string error;
    if (!writeWavWithJuce(s.out, r, s.rate, error)) { std::printf("error: %s\n", error.c_str()); return 1; }
    bool finite = true;
    for (size_t i = 0; i < r.left.size(); ++i) finite = finite && std::isfinite(r.left[i]) && std::isfinite(r.right[i]);
    std::printf("juce8_coexistence render: %zu frames, block %d, %llu JUCE MIDI events, load %s (tier %d), finite %s, "
                "allocations in processBlock after warm-up %llu (%s), FP nesting %s, offsets clamped %llu, "
                "skipped long messages %llu, dropped %llu\n",
                r.left.size(), s.block, static_cast<unsigned long long>(r.juceMidiEvents), r.loadStatus.c_str(), r.tier,
                finite ? "yes" : "no", static_cast<unsigned long long>(r.allocationsAfterWarmup), vcompat_alloc::mode(),
                r.fpNestingOk ? "ok" : "BROKEN", static_cast<unsigned long long>(r.stats.eventsOffsetClamped),
                static_cast<unsigned long long>(r.skippedLongMessages), static_cast<unsigned long long>(r.droppedEvents));
    if (!finite || !r.fpNestingOk || r.droppedEvents != 0) return 1;
    if (vcompat_alloc::available() && (r.allocationsAfterWarmup != 0 || r.freesAfterWarmup != 0)) return 1;
    return 0;
  }

} // namespace

int main(int argc, char** argv) {
  // A plug-in runs with JUCE's message manager initialised; do the same.
  juce::ScopedJuceInitialiser_GUI juceInit;
  if (argc < 2) return usage();
  const std::string mode = argv[1];
  if (mode == "vectors" && argc == 3) {
    std::ofstream out(argv[2], std::ios::binary);
    const std::string text = makeShimVectors(kVectorsSource, kVectorsCommand);
    out << text;
    std::printf("wrote %zu bytes of T-SHIM reference vectors to %s\n", text.size(), argv[2]);
    return out ? 0 : 1;
  }
  if (mode == "selftest" && argc == 4) {
    std::printf("%s\n", namesCheckSummary().c_str());
    checkJuceApis();
    checkVectors(argv[3]);
    checkProcessor(argv[2]);
    return TEST_SUMMARY("juce8_coexistence selftest");
  }
  if (mode == "render") return renderMain(argc, argv);
  return usage();
}
