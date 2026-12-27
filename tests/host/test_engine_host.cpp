// SPDX-License-Identifier: AGPL-3.0-only
// P4 EngineHost tests against the real engine. One executable, one mode per CTest:
//   lifecycle  prepare/process/load/reject/re-prepare, controls, BPM, FP register, variable blocks
//   timing     sample-accurate note onsets (127/128/129 in 300-frame blocks, other layouts)
//   crossfade  the 10 ms change of engine, held-note re-strike, no fade for the first engine
//   changeover the old engine fades out, then the new one starts: every sound after the change equals,
//              bit for bit, an engine started at that moment with the keys held then
//   changenotes  the delay of a note struck with a change, for many block sizes; random playing
//              over many changes leaves no note behind
//   retire     T-RETIRE: destructor thread and audio epoch for every engine; superseded pending engines
//   saturation bounded retire queue full / control queue full behaviour
//   rapid N [coalesce] [small]   T-RAPID: N load requests while playing ("small": only the two
//                smallest fixtures, as the 1,000-request TSan run specifies)
//   alloc      T-ALLOC: every valid fixture, 1 s warm-up + 10 s measured, zero process allocations
//   cycles     patch 0009: sounds whose modulations form a cycle (vibrato, crossed amounts): zero
//                process allocations from the first block until every voice has played
//   multi [HOSTS] [REQUESTS_PER_LOADER] [small] [all]   T-MULTI ("all": build every request) (P5): four hosts, four audio threads,
//                four loader threads requesting at random
//   multidet [ROUNDS] [REQUESTS_PER_LOADER] [small]   T-MULTI deterministic clause (P6): as multi, with
//                deterministic seeds; each host's final engine plays a script that must equal,
//                bit for bit, a single-instance render of the same preset; plus negative controls
//   denorm     T-DENORM (P6, x86): 30 s reverb/delay tail, per-block time, MXCSR around process()
//   loaders [ROUNDS]   two threads building wavetable presets concurrently, states compared
// Usage: test_engine_host MODE FIXTURE_DIR [args]
#define VCOMPAT_DEFINE_COUNTING_ALLOCATOR
#include "../../tools/common/counting_allocator.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <time.h>

#include "../fp_register.h"

#include "chunk_scheduler.h"
#include "json_value.h"
#include "vcompat/engine_host.h"
#include "vcompat/preset.h"
#include "../test_support.h"

namespace {

using vcompat::EngineHost;
using vcompat::MidiEvent;
using vcompat::makeMidiEvent;
using Clock = std::chrono::steady_clock;

std::string gFixtures;

std::vector<std::uint8_t> readBytes(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
std::vector<std::uint8_t> fixture(const std::string& name) {
  auto bytes = readBytes(gFixtures + "/" + name);
  if (bytes.empty()) std::printf("FATAL: cannot read fixture %s\n", name.c_str());
  return bytes;
}

std::vector<std::string> validFixtures() {
  // manifest.json "valid" entries; tiny scan without a JSON dependency
  auto text = readBytes(gFixtures + "/manifest.json");
  std::string s(text.begin(), text.end());
  std::vector<std::string> names;
  const auto validPos = s.find("\"valid\"");
  for (size_t p = s.find("\"file\"", validPos); p != std::string::npos; p = s.find("\"file\"", p + 1)) {
    const auto a = s.find('"', s.find(':', p) + 1), b = s.find('"', a + 1);
    names.push_back(s.substr(a + 1, b - a - 1));
  }
  return names;
}

struct Stereo {
  std::vector<float> l, r;
  void resize(size_t n) { l.assign(n, 0.0f); r.assign(n, 0.0f); }
};

// Allocation assertions. Under TSan nothing can be counted (counting_allocator.h):
// the condition is then reported as "not measured" and neither passes nor fails.
#define ALLOC_CHECK(cond, msg)                                                         \
  do {                                                                                 \
    if (vcompat_alloc::available()) CHECK_MSG(cond, msg);                              \
    else std::printf("allocation check not measured (counting mode none): %s\n", msg); \
  } while (0)

// Process `n` frames at `pos` of `out` (counting allocations in the call).
void run(EngineHost& host, Stereo& out, size_t pos, int n, const std::vector<MidiEvent>& events = {}) {
  float* ptrs[2] = {out.l.data() + pos, out.r.data() + pos};
  vcompat_alloc::AudioScope scope;
  host.process(ptrs, n, events.data(), static_cast<int>(events.size()));
}

bool loadAndWait(EngineHost& host, const std::vector<std::uint8_t>& bytes, std::uint64_t* idOut = nullptr,
                 vcompat::LoadStatus expect = vcompat::LoadStatus::Built) {
  const auto id = host.requestLoad(bytes);
  if (idOut) *idOut = id;
  if (!id || !host.waitForBuilds(120)) return false;
  bool ok = false;
  for (const auto& o : host.takeLoadOutcomes())
    if (o.requestId == id) ok = o.status == expect;
  return ok;
}

bool allFinite(const Stereo& s, size_t from = 0, size_t to = SIZE_MAX) {
  to = std::min(to, s.l.size());
  for (size_t i = from; i < to; ++i)
    if (!std::isfinite(s.l[i]) || !std::isfinite(s.r[i])) return false;
  return true;
}
double rms(const Stereo& s, size_t from, size_t to) {
  double sum = 0;
  for (size_t i = from; i < to; ++i) sum += double(s.l[i]) * s.l[i] + double(s.r[i]) * s.r[i];
  return to > from ? std::sqrt(sum / (2.0 * double(to - from))) : 0.0;
}
// First frame that is not exactly zero (the engine is exactly silent before the
// first note; a level threshold would depend on the oscillator phase at onset).
long firstAudible(const Stereo& s, size_t from = 0) {
  for (size_t i = from; i < s.l.size(); ++i)
    if (s.l[i] != 0.0f || s.r[i] != 0.0f) return static_cast<long>(i);
  return -1;
}

// ------------------------------------------------------------------ lifecycle
void testLifecycle() {
  std::vector<vcompat::EngineLifetimeEvent> events;
  std::mutex eventsMutex;
  EngineHost::Options options;
  options.controlQueueCapacity = 4;
  options.lifetimeObserver = [&](const vcompat::EngineLifetimeEvent& e) {
    std::lock_guard<std::mutex> lock(eventsMutex);
    events.push_back(e);
  };
  {
    EngineHost host(options);
    Stereo out;
    out.resize(4096);
    out.l[0] = out.r[0] = 1.0f;
    // Not prepared: silence, refusals.
    run(host, out, 0, 256);
    CHECK(out.l[0] == 0.0f && out.r[0] == 0.0f);
    CHECK(host.requestLoad(fixture("init.vital")) == 0);
    CHECK(host.setControl(0, 0.5) == vcompat::ControlStatus::NotPrepared);
    CHECK(!host.prepare(0, 512));
    CHECK(!host.prepare(44100.5, 512));
    CHECK(!host.prepare(500, 512));
    CHECK(!host.prepare(48000, 0));
    CHECK(!host.prepare(std::nan(""), 512));
    CHECK(host.prepare(48000, 512));
    CHECK(host.sampleRate() == 48000 && host.maxBlock() == 512);
    // Prepared, no engine: silence, counted.
    run(host, out, 0, 300, {makeMidiEvent(10, 0x90, 60, 100)});
    auto st = host.stats();
    CHECK(st.silentFramesNoEngine == 300 && st.eventsWithoutEngine == 1 && st.audioEpoch == 1);
    CHECK(host.liveRequestId() == 0);

    std::uint64_t idA = 0;
    CHECK(loadAndWait(host, fixture("init.vital"), &idA));
    CHECK(host.liveRequestId() == 0);  // not taken until the next process()
    run(host, out, 0, 512, {makeMidiEvent(0, 0x90, 60, 100)});
    CHECK(host.liveRequestId() == idA);
    CHECK(!host.crossfading());  // the first engine is not crossfaded in
    CHECK(host.stats().swaps == 1);
    run(host, out, 512, 512);
    CHECK(rms(out, 0, 1024) > 1e-3);
    CHECK(allFinite(out, 0, 1024));

    // Rejected presets never replace the live engine.
    std::uint64_t idBad = 0;
    CHECK(loadAndWait(host, fixture("version_2_0.vital"), &idBad, vcompat::LoadStatus::Rejected));
    std::vector<std::uint8_t> garbage = {'{', 'x'};
    CHECK(loadAndWait(host, garbage, nullptr, vcompat::LoadStatus::Rejected));
    run(host, out, 0, 512);
    CHECK(host.liveRequestId() == idA);
    CHECK(host.stats().buildsRejected == 2);

    // Controls: validation on the producer side, application at chunk boundaries.
    const int volume = EngineHost::controlIndex("volume");
    const int oversampling = EngineHost::controlIndex("oversampling");
    const int polyphony = EngineHost::controlIndex("polyphony");
    const int model = EngineHost::controlIndex("filter_1_model");
    CHECK(volume >= 0 && oversampling >= 0 && polyphony >= 0 && model >= 0);
    CHECK(EngineHost::controlIndex("no_such_control") == -1);
    CHECK(host.setControl(-1, 0) == vcompat::ControlStatus::UnknownControl);
    CHECK(host.setControl(1 << 20, 0) == vcompat::ControlStatus::UnknownControl);
    CHECK(host.setControl(volume, std::nan("")) == vcompat::ControlStatus::NotFinite);
    CHECK(host.setControl(volume, INFINITY) == vcompat::ControlStatus::NotFinite);
    CHECK(host.setControl(volume, 1e9) == vcompat::ControlStatus::OutOfRange);
    CHECK(host.setControl(oversampling, 1) == vcompat::ControlStatus::Structural);
    CHECK(host.setControl(polyphony, 4) == vcompat::ControlStatus::Structural);
    CHECK(host.setControl(model, 1.5) == vcompat::ControlStatus::OutOfRange);
    const auto applied0 = host.stats().controlChangesApplied;
    CHECK(host.setControl(volume, 0.0) == vcompat::ControlStatus::Queued);
    CHECK(host.setControl(model, 2) == vcompat::ControlStatus::Queued);
    CHECK(host.setControl(volume, 0.0) == vcompat::ControlStatus::Queued);
    CHECK(host.setControl(volume, 0.0) == vcompat::ControlStatus::Queued);
    CHECK(host.setControl(volume, 0.0) == vcompat::ControlStatus::QueueFull);  // capacity 4
    run(host, out, 0, 512);
    CHECK(host.stats().controlChangesApplied == applied0 + 4);
    CHECK(host.setControl(volume, 0.0) == vcompat::ControlStatus::Queued);  // drained

    // BPM
    CHECK(!host.setBpm(0));
    CHECK(!host.setBpm(std::nan("")));
    CHECK(!host.setBpm(5000));
    CHECK(host.setBpm(90));

    // FP control register: restored after process; flush-to-zero set inside
    // (x86 MXCSR FTZ|DAZ, AArch64 FPCR.FZ; tests/fp_register.h).
#if VTEST_HAVE_FP_REGISTER
    const std::uint64_t saved = vtest::readFpRegister();
    for (std::uint64_t mode : vtest::kFpHostModes) {
      vtest::writeFpRegister(mode);
      run(host, out, 0, 300);
      const std::uint64_t after = vtest::readFpRegister();
      CHECK_MSG(after == mode, VTEST_FP_REGISTER_NAME " not restored");
      vtest::writeFpRegister(saved);
      const auto observed = host.stats().observedFpRegisterInProcess;
      CHECK((observed & vtest::kFpFlushBits) == vtest::kFpFlushBits);  // flush-to-zero while processing
      // The host's other control bits (rounding mode) are kept inside process().
      constexpr std::uint64_t kIgnore = vtest::kFpFlushBits | vtest::kFpStatusFlagBits;
      CHECK((observed & ~kIgnore & 0xFFFFFFFFu) == (mode & ~kIgnore & 0xFFFFFFFFu));
    }
    std::printf("lifecycle: %s restored after process() for 3 host modes; flush bits 0x%llX set inside\n",
                VTEST_FP_REGISTER_NAME, (unsigned long long)vtest::kFpFlushBits);
#endif

    // Variable host block sizes, including 0, 1, the 128 boundary and > maxBlock.
    const auto before = host.stats();
    std::mt19937 rng(1234);
    std::vector<int> sizes = {0, 1, 127, 128, 129, 255, 256, 257, 300, 511, 512, 4096};
    for (int i = 0; i < 200; ++i) sizes.push_back(static_cast<int>(rng() % 1500));
    std::uint64_t frames = 0;
    Stereo big;
    big.resize(4096);
    for (int n : sizes) {
      run(host, big, 0, n);
      frames += static_cast<std::uint64_t>(n);
      CHECK(allFinite(big, 0, static_cast<size_t>(n)));
    }
    const auto afterVar = host.stats();
    CHECK(afterVar.framesProcessed - before.framesProcessed == frames);
    CHECK(afterVar.audioEpoch - before.audioEpoch == sizes.size());

    // Re-prepare at a new rate: engines discarded, last good preset rebuilt.
    CHECK(host.prepare(44100, 256));
    CHECK(host.waitForBuilds(120));
    auto outcomes = host.takeLoadOutcomes();
    CHECK(outcomes.size() == 1 && outcomes[0].status == vcompat::LoadStatus::Built);
    run(host, out, 0, 256);
    CHECK(!outcomes.empty() && host.liveRequestId() == outcomes[0].requestId);
    CHECK(host.liveRequestId() != idA);
    // Leave one engine pending at teardown.
    CHECK(loadAndWait(host, fixture("osc_basic.vital")));
  }
  int teardown = 0;
  for (const auto& e : events) teardown += e.destroyer == vcompat::EngineLifetimeEvent::Destroyer::HostTeardown;
  CHECK(events.size() == 3);  // idA (prepare), the rebuilt engine and the pending one
  CHECK(teardown == 3);
}

// ---------------------------------------------------------------------- timing
void testTiming() {
  // init.vital: a note-on at absolute frame P must become audible at P + d for
  // the same small constant d, whatever the host block layout.
  const auto preset = fixture("init.vital");
  struct Layout { const char* name; std::vector<int> blocks; };
  std::vector<Layout> layouts = {{"300", {300}}, {"128", {128}}, {"64", {64}}, {"1000", {1000}},
                                 {"129", {129}}, {"mixed", {1, 127, 300, 129, 64, 1000, 7}}};
  std::vector<long> positions = {127, 128, 129, 300 + 127, 300 + 128, 300 + 129, 600 + 299, 4321};
  long delta = -1000;
  for (const auto& layout : layouts) {
    for (long p : positions) {
      EngineHost host;
      CHECK(host.prepare(48000, 1024));
      CHECK(loadAndWait(host, preset));
      const size_t total = 6000;
      Stereo out;
      out.resize(total);
      size_t pos = 0;
      size_t bi = 0;
      while (pos < total) {
        const int n = static_cast<int>(std::min<size_t>(layout.blocks[bi++ % layout.blocks.size()], total - pos));
        std::vector<MidiEvent> ev;
        if (p >= static_cast<long>(pos) && p < static_cast<long>(pos) + n)
          ev.push_back(makeMidiEvent(static_cast<int>(p - static_cast<long>(pos)), 0x90, 60, 100));
        run(host, out, pos, n, ev);
        pos += static_cast<size_t>(n);
      }
      const long onset = firstAudible(out);
      CHECK_MSG(onset >= p, std::string("layout ") + layout.name + " onset before note at " + std::to_string(p));
      if (delta == -1000) delta = onset - p;
      CHECK_MSG(onset - p == delta, std::string("layout ") + layout.name + ": onset " + std::to_string(onset) +
                                        " for note at " + std::to_string(p) + ", expected delay " + std::to_string(delta));
    }
  }
  std::printf("timing: note-on onset delay %ld frame(s), identical for all %zu layouts x %zu positions\n", delta,
              layouts.size(), positions.size());
  CHECK(delta >= 0 && delta <= 2);
}

// ------------------------------------------------------------------- crossfade
void testCrossfade() {
  // Gain table: equal power, exact ends, monotonic.
  const int length = static_cast<int>(std::lround(EngineHost::kCrossfadeSeconds * 48000));
  CHECK(length == 480);
  std::vector<float> table(static_cast<size_t>(length) + 1);
  vcompat::equalPowerTable(table.data(), length);
  CHECK(table[0] == 0.0f && table[static_cast<size_t>(length)] == 1.0f);
  for (int k = 0; k <= length; ++k) {
    const double in = table[static_cast<size_t>(k)], outGain = table[static_cast<size_t>(length - k)];
    CHECK(std::fabs(in * in + outGain * outGain - 1.0) < 1e-6);
    if (k) CHECK(table[static_cast<size_t>(k)] >= table[static_cast<size_t>(k - 1)]);
  }

  EngineHost host;
  CHECK(host.prepare(48000, 64));
  CHECK(loadAndWait(host, fixture("init.vital")));
  Stereo out;
  out.resize(48000 * 2);
  size_t pos = 0;
  run(host, out, pos, 64, {makeMidiEvent(0, 0x90, 48, 100), makeMidiEvent(0, 0x90, 55, 100)});
  pos += 64;
  for (int i = 0; i < 100; ++i, pos += 64) run(host, out, pos, 64);
  std::uint64_t idB = 0;
  CHECK(loadAndWait(host, fixture("osc_basic.vital"), &idB));
  run(host, out, pos, 64);
  pos += 64;
  CHECK(host.liveRequestId() == idB);
  CHECK(host.crossfading());
  // 480 frames = 7.5 blocks of 64: still fading after 7 blocks in total, done after 8.
  for (int i = 0; i < 6; ++i, pos += 64) run(host, out, pos, 64);
  CHECK(host.crossfading());
  run(host, out, pos, 64);
  pos += 64;
  CHECK(!host.crossfading());
  CHECK(host.stats().crossfadesCompleted == 1);
  // Held notes were re-struck on the new engine: it keeps sounding.
  const size_t after = pos;
  for (int i = 0; i < 400; ++i, pos += 64) run(host, out, pos, 64);
  CHECK(rms(out, after + 64 * 100, pos) > 1e-3);
  CHECK(allFinite(out, 0, pos));
  // Release and swap with no notes held: nothing is re-struck; output decays to silence.
  run(host, out, pos, 64, {makeMidiEvent(0, 0x80, 48, 0), makeMidiEvent(0, 0x80, 55, 0)});
  pos += 64;
  for (int i = 0; i < 200; ++i, pos += 64) run(host, out, pos, 64);
  CHECK(loadAndWait(host, fixture("init.vital")));
  const size_t swapAt = pos;
  for (int i = 0; i < 100; ++i, pos += 64) run(host, out, pos, 64);
  CHECK(rms(out, swapAt + 960, pos) < 1e-5);
  CHECK(host.serviceRetired() == 2);
}

// ------------------------------------------------------------------ changeover
struct TimedEvent {
  long at = 0;
  std::uint8_t status = 0, d1 = 0, d2 = 0;
};

// Renders [cuts[0], cuts.back()) in blocks from cut to cut, with events at absolute positions.
void renderCuts(EngineHost& host, Stereo& out, const std::vector<long>& cuts, const std::vector<TimedEvent>& events) {
  for (size_t i = 0; i + 1 < cuts.size(); ++i) {
    std::vector<MidiEvent> block;
    for (const auto& e : events)
      if (e.at >= cuts[i] && e.at < cuts[i + 1]) block.push_back(makeMidiEvent(static_cast<int>(e.at - cuts[i]), e.status, e.d1, e.d2));
    run(host, out, static_cast<size_t>(cuts[i]), static_cast<int>(cuts[i + 1] - cuts[i]), block);
  }
}
std::vector<long> steadyCuts(long from, long to, long block) {
  std::vector<long> cuts;
  for (long p = from; p < to; p += block) cuts.push_back(p);
  cuts.push_back(to);
  return cuts;
}
// The next position after `at` at which the host starts an engine chunk (at most 128 frames,
// counted from the start of the block).
long nextChunk(long at, long origin, long block) {
  const long start = origin + (at - origin) / block * block;
  return std::min(start + ((at - start) / 128 + 1) * 128, start + block);
}

EngineHost::Options repeatable() {
  EngineHost::Options options;
  options.deterministicSeeds = true;
  return options;
}

struct ChangeCase {
  const char* name;
  std::vector<TimedEvent> before;     // absolute
  std::vector<TimedEvent> during;     // from the change on, in the first frames (negative: just before it)
  std::vector<TimedEvent> expected;   // what the new engine must behave as if it had received at its start
  std::vector<TimedEvent> expectedNext = {};  // ... and at its second chunk
  std::vector<TimedEvent> first = {};  // from the start of the new engine on, in its first chunk
};

// A fixture, or a sound that runs with the time line: "synced" by an LFO, which asks for the time when a note starts,
// "synced random" by a random source, which stands still if a chunk does not tell it the time.
using Route = std::pair<std::string, std::string>;
std::vector<std::uint8_t> withModulations(const std::vector<Route>& routes, const std::vector<std::pair<std::string, double>>& settings = {});
std::vector<std::uint8_t> changeSound(const std::string& name) {
  if (name == "synced random")
    return withModulations({{"random_1", "osc_1_level"}}, {{"random_1_sync_type", 1}, {"random_1_sync", 0}, {"random_1_frequency", 4}, {"modulation_1_amount", 0.9}});
  if (name != "synced") return fixture(name);
  return withModulations({{"lfo_1", "osc_1_level"}}, {{"lfo_1_sync_type", 1}, {"lfo_1_sync", 0}, {"lfo_1_frequency", 2.3}, {"modulation_1_amount", 0.6}});
}

void checkChange(const ChangeCase& c, const char* from, const char* to, double rate, long block, bool print) {
  const std::string name = std::string(c.name) + " (" + from + " to " + to + ", " + std::to_string(int(rate)) + " Hz, blocks of " + std::to_string(block) + ")";
  const long change = (static_cast<long>(rate) / 5 / block + 1) * block, end = change + (static_cast<long>(rate) / 2 / block + 1) * block;
  const long full = std::lround(EngineHost::kCrossfadeSeconds * rate);
  const long outLength = std::min((static_cast<long>(EngineHost::kFadeOutSeconds * rate) + 127) / 128 * 128, full / 2);
  // The documented rule: whole chunks, until the length is reached or one more of the same
  // size would pass half of the change.
  long start = change, size = 0;
  do {
    const long next = nextChunk(start, change, block);
    size = next - start;
    start = next;
  } while (start - change < outLength && start - change + size <= full / 2);
  CHECK_MSG(start - change <= full / 2, name + ": the new engine starts within half of the change");

  std::vector<TimedEvent> common = {{start + full + 700, 0x90, 52, 90}, {start + full + 3000, 0x80, 52, 40},
                                    {start + full + 3100, 0xb0, 64, 0}, {start + full + 3200, 0x90, 59, 70}};
  std::vector<TimedEvent> played = c.before, oldOnly = c.before, fresh;
  for (auto e : c.during) {
    e.at += change;
    CHECK_MSG(e.at < start, name + ": the test's event lies in the fade-out");
    played.push_back(e);
    if ((e.status & 0xf0) != 0x90 || e.at < change) oldOnly.push_back(e);  // the old engine gets no new notes
  }
  for (auto e : c.first) {
    e.at += start;
    CHECK_MSG(e.at < nextChunk(start, change, block), name + ": the test's event lies in the first chunk");
    played.push_back(e);
  }
  for (auto e : c.expected) { e.at = start; fresh.push_back(e); }
  for (auto e : c.expectedNext) { e.at = nextChunk(start, change, block); fresh.push_back(e); }
  played.insert(played.end(), common.begin(), common.end());
  fresh.insert(fresh.end(), common.begin(), common.end());

  Stereo out, old, next;
  for (Stereo* s : {&out, &old, &next}) s->resize(static_cast<size_t>(end));
  {
    EngineHost host(repeatable());
    CHECK(host.prepare(rate, 1024) && loadAndWait(host, changeSound(from)));
    renderCuts(host, out, steadyCuts(0, change, block), played);
    CHECK_MSG(loadAndWait(host, changeSound(to)), name);
    renderCuts(host, out, steadyCuts(change, end, block), played);
    CHECK(!host.crossfading() && host.stats().crossfadesCompleted == 1 && host.stats().swaps == 2);
  }
  {
    EngineHost host(repeatable());
    CHECK(host.prepare(rate, 1024) && loadAndWait(host, changeSound(from)));
    renderCuts(host, old, steadyCuts(0, change + (start - change + block - 1) / block * block, block), oldOnly);
  }
  {
    // The same time line without any engine until the moment the new one starts.
    EngineHost host(repeatable());
    CHECK(host.prepare(rate, 1024));
    std::vector<long> silent = steadyCuts(0, change, block), rest;
    for (long p = change; p < start;) silent.push_back(p = std::min(start, p + block));
    renderCuts(host, next, silent, {});
    CHECK_MSG(loadAndWait(host, changeSound(to)), name);
    const long boundary = change + (start - change + block - 1) / block * block;
    rest.push_back(start);
    if (boundary > start) rest.push_back(boundary);
    for (long p = boundary; p < end;) rest.push_back(p += block);
    renderCuts(host, next, rest, fresh);
  }

  double peak = 0;
  for (size_t i = 0; i < out.l.size(); ++i) peak = std::max({peak, std::fabs(double(out.l[i])), std::fabs(double(old.l[i])), std::fabs(double(next.l[i]))});
  long beforeDiffers = 0, afterDiffers = 0;
  double fadeOutError = 0, fadeInError = 0, last = 1;
  const long lastStart = [&] { long p = change; while (nextChunk(p, change, block) < start) p = nextChunk(p, change, block); return p; }();
  const long inLength = full - outLength;
  for (long i = 0; i < end; ++i) {
    const size_t k = static_cast<size_t>(i);
    for (const auto& ch : {std::array<const std::vector<float>*, 3>{&out.l, &old.l, &next.l}, {&out.r, &old.r, &next.r}}) {
      const double x = (*ch[0])[k], o = (*ch[1])[k], n = (*ch[2])[k];
      if (i < change) beforeDiffers += x != o;
      else if (i < start) {
        const double at = i < lastStart ? double(i - change) : double(lastStart - change) + double(outLength - (lastStart - change)) * double(i - lastStart) / double(start - lastStart);
        const double gain = 0.5 + 0.5 * std::cos(3.14159265358979323846 * at / double(outLength));
        CHECK_MSG(gain <= last + 1e-12, name + ": the fade-out never rises");
        last = gain;
        fadeOutError = std::max(fadeOutError, std::fabs(x - gain * o));
      }
      else if (i < start + inLength)
        fadeInError = std::max(fadeInError, std::fabs(x - std::sin(1.57079632679489661923 * double(i - start) / double(inLength)) * n));
      else
        afterDiffers += x != n;
    }
  }
  CHECK_MSG(beforeDiffers == 0, name + ": identical before the change");
  CHECK_MSG(fadeOutError <= 2e-4 * peak, name + ": the fade-out is the old engine alone, error " + std::to_string(fadeOutError));
  CHECK_MSG(fadeInError <= 2e-6 * std::max(peak, 1.0), name + ": the fade-in is the new engine alone, error " + std::to_string(fadeInError));
  CHECK_MSG(afterDiffers == 0, name + ": identical after the change, " + std::to_string(afterDiffers) + " values differ");
  CHECK_MSG(rms(next, static_cast<size_t>(start + full + 1000), static_cast<size_t>(end)) > 1e-4, name + ": the test is not silent");
  if (print) std::printf("changeover: %s: new engine after %.2f ms\n", name.c_str(), 1000.0 * double(start - change) / rate);
}

void testChangeover() {
  // Table: exact ends, never rising.
  for (const int length : {1, 5, 128, 256, 512}) {
    std::vector<float> table(static_cast<size_t>(length) + 1);
    vcompat::fadeOutTable(table.data(), length);
    CHECK(table[0] == 1.0f && table[static_cast<size_t>(length)] == 0.0f);
    for (int k = 1; k <= length; ++k) CHECK(table[static_cast<size_t>(k)] <= table[static_cast<size_t>(k - 1)]);
  }
  const auto allocBefore = vcompat_alloc::snapshot();
  const std::vector<TimedEvent> chord = {{10, 0x90, 48, 100}, {11, 0x90, 55, 90}, {12, 0x90, 60, 80}};
  std::vector<TimedEvent> pedalled = chord;
  pedalled.insert(pedalled.end(), {{500, 0xb0, 64, 127}, {600, 0x80, 55, 0}});
  const std::vector<ChangeCase> cases = {
      {"a held chord", chord, {}, {{0, 0x90, 48, 100}, {0, 0x90, 55, 90}, {0, 0x90, 60, 80}}, {}},
      {"no key held", {{10, 0x90, 48, 100}, {4000, 0x80, 48, 0}}, {}, {}, {}},
      {"a chord struck in the fade", {}, {{0, 0x90, 60, 100}, {0, 0x90, 43, 90}, {5, 0x90, 67, 80}},
       {{0, 0x90, 60, 100}, {0, 0x90, 43, 90}, {0, 0x90, 67, 80}}, {}},
      {"a chord change in the fade", chord, {{3, 0x80, 48, 10}, {3, 0x80, 55, 10}, {3, 0x80, 60, 10}, {4, 0x90, 50, 100}, {4, 0x90, 57, 99}},
       {{0, 0x90, 50, 100}, {0, 0x90, 57, 99}}, {}},
      {"a note shorter than the fade", chord, {{2, 0x90, 72, 110}, {70, 0x80, 72, 50}},
       {{0, 0x90, 48, 100}, {0, 0x90, 55, 90}, {0, 0x90, 60, 80}, {0, 0x90, 72, 110}}, {{0, 0x80, 72, 50}}},
      {"a note released right after the fade", chord, {{2, 0x90, 72, 110}, {5, 0x90, 74, 100}},
       {{0, 0x90, 48, 100}, {0, 0x90, 55, 90}, {0, 0x90, 60, 80}, {0, 0x90, 72, 110}, {0, 0x90, 74, 100}}, {{0, 0x80, 72, 50}}, {{25, 0x80, 72, 50}}},
      {"a short note under the pedal, both over within the fade", {}, {{1, 0xb0, 64, 127}, {2, 0x90, 72, 110}, {9, 0x80, 72, 0}, {12, 0xb0, 64, 0}},
       {{0, 0x90, 72, 110}}, {{0, 0x80, 72, 0}}},
      {"a short note under the pedal, which is lifted in the new engine's first chunk", chord, {{1, 0xb0, 64, 127}, {2, 0x90, 72, 110}, {9, 0x80, 72, 0}},
       {{0, 0x90, 48, 100}, {0, 0x90, 55, 90}, {0, 0x90, 60, 80}, {0, 0x90, 72, 110}, {0, 0xb0, 64, 127}, {0, 0xb0, 64, 0}}, {{0, 0x80, 72, 0}}, {{5, 0xb0, 64, 0}}},
      {"a note struck in the fade, its key and then the pedal lifted in the first chunk", {}, {{1, 0xb0, 64, 127}, {2, 0x90, 72, 110}},
       {{0, 0x90, 72, 110}}, {{0, 0x80, 72, 9}}, {{3, 0x80, 72, 9}, {5, 0xb0, 64, 0}}},
      {"a short note with the sostenuto pedal down", {}, {{1, 0xb0, 66, 127}, {2, 0x90, 72, 110}, {9, 0x80, 72, 0}},
       {{0, 0x90, 72, 110}, {0, 0xb0, 66, 127}}, {{0, 0x80, 72, 0}}},
      {"a note struck just before the change, released in the fade", chord, {{-40, 0x90, 72, 110}, {30, 0x80, 72, 50}, {31, 0x80, 48, 0}},
       {{0, 0x90, 55, 90}, {0, 0x90, 60, 80}, {0, 0x90, 72, 110}}, {{0, 0x80, 72, 50}}},
      {"a note struck just before the change, released right after the fade", chord, {{-40, 0x90, 72, 110}},
       {{0, 0x90, 48, 100}, {0, 0x90, 55, 90}, {0, 0x90, 60, 80}, {0, 0x90, 72, 110}}, {{0, 0x80, 72, 50}}, {{4, 0x80, 72, 50}}},
      {"notes held by the pedal", pedalled, {}, {{0, 0x90, 48, 100}, {0, 0x90, 55, 90}, {0, 0x90, 60, 80}, {0, 0xb0, 64, 127}, {0, 0x80, 55, 0}}, {}},
      {"the pedal lifted in the fade", pedalled, {{20, 0xb0, 64, 0}}, {{0, 0x90, 48, 100}, {0, 0x90, 60, 80}}, {}},
      {"the pedal pressed, a key released in the fade", chord, {{20, 0xb0, 64, 127}, {30, 0x80, 60, 0}},
       {{0, 0x90, 48, 100}, {0, 0x90, 55, 90}, {0, 0x90, 60, 80}, {0, 0xb0, 64, 127}, {0, 0x80, 60, 0}}, {}},
      {"wheel, bend, pressure and slide in the fade", chord, {{1, 0xe0, 0, 90}, {2, 0xb0, 1, 77}, {3, 0xd0, 66, 0}, {4, 0xb0, 74, 55}},
       {{0, 0xe0, 0, 90}, {0, 0xb0, 1, 77}, {0, 0xd0, 66, 0}, {0, 0xb0, 74, 55}, {0, 0x90, 48, 100}, {0, 0x90, 55, 90}, {0, 0x90, 60, 80}}, {}},
      {"all notes off in the fade", chord, {{5, 0xb0, 123, 0}}, {}, {}},
      {"all sound off in the fade", chord, {{5, 0x90, 70, 100}, {6, 0xb0, 120, 0}}, {}, {}},
      {"a held key struck again in the fade", chord, {{9, 0x90, 55, 33}}, {{0, 0x90, 48, 100}, {0, 0x90, 60, 80}, {0, 0x90, 55, 33}}, {}},
  };
  for (const auto& c : cases) {
    checkChange(c, "osc_basic.vital", "osc_three_unison.vital", 48000, 128, false);
    checkChange(c, "fx_chain.vital", "mod_matrix.vital", 48000, 32, false);
  }
  for (const double rate : {44100.0, 48000.0, 96000.0})
    for (const long block : {16L, 64L, 100L, 127L, 128L, 200L, 480L, 512L, 1024L})
      checkChange(cases[block % 3 == 0 ? 7 : 3], "osc_basic.vital", "random_phase.vital", rate, block, true);
  for (const char* to : {"wavetable_modifiers.vital", "filters_each.vital", "fx_chain.vital", "oversampling_4x.vital", "sample_osc.vital"})
    checkChange(cases[3], "osc_three_unison.vital", to, 48000, 256, false);
  checkChange(cases[3], "synced", "synced", 48000, 64, false);
  checkChange(cases[3], "synced random", "synced random", 48000, 64, false);
  const auto allocAfter = vcompat_alloc::snapshot();
  ALLOC_CHECK(allocAfter.allocations == allocBefore.allocations && allocAfter.frees == allocBefore.frees, "changeover: allocations/frees in process");
}

void testChangeNotes() {
  const auto allocBefore = vcompat_alloc::snapshot();
  // How late is a note struck together with the change? With every steady block size at most 5 ms.
  double latest = 0;
  for (const double rate : {44100.0, 48000.0, 96000.0}) {
    EngineHost host;
    CHECK(host.prepare(rate, 1024) && loadAndWait(host, fixture("init.vital")));
    Stereo first;
    first.resize(1024);
    run(host, first, 0, 1024);
    for (const int block : {1, 7, 16, 31, 32, 48, 63, 64, 65, 96, 100, 110, 111, 113, 120, 127, 128, 129, 192, 200, 220, 256, 300, 441, 480, 512, 1000, 1024}) {
      Stereo out;
      out.resize(static_cast<size_t>(block) * static_cast<size_t>(2 + 2000 / block));
      CHECK(loadAndWait(host, fixture("init.vital")));
      for (size_t at = 0; at < out.l.size(); at += static_cast<size_t>(block))
        run(host, out, at, block, at ? std::vector<MidiEvent>{} : std::vector<MidiEvent>{makeMidiEvent(0, 0x90, 60, 127)});
      const long heard = firstAudible(out);
      latest = std::max(latest, 1000.0 * double(heard) / rate);
      CHECK_MSG(heard > 0 && double(heard) <= 0.005 * rate + 4, "blocks of " + std::to_string(block) + " at " + std::to_string(int(rate)) + " Hz: heard after " + std::to_string(heard) + " frames");
      Stereo tail;
      tail.resize(1024);
      for (int k = 0; k < 40; ++k) run(host, tail, 0, 1024, k ? std::vector<MidiEvent>{} : std::vector<MidiEvent>{makeMidiEvent(0, 0x80, 60, 0)});
      host.serviceRetired();
    }
  }
  std::printf("changenotes: a note struck with the change is heard after at most %.2f ms\n", latest);

  // A note of at least one chunk (2.7 ms) is heard wherever it falls around a change.
  {
    EngineHost host;
    CHECK(host.prepare(48000, 1024) && loadAndWait(host, fixture("init.vital")));
    int notes = 0;
    for (const long block : {32L, 128L, 480L})
      for (const long length : {128L, 150L, 250L})
        for (long at = 0; at < 560; at += 43) {
          CHECK(loadAndWait(host, fixture("init.vital")));
          Stereo out;
          out.resize(static_cast<size_t>(block * (3840 / block)));
          renderCuts(host, out, steadyCuts(0, static_cast<long>(out.l.size()), block), {{at, 0x90, 60, 127}, {at + length, 0x80, 60, 0}});
          CHECK_MSG(rms(out, 0, out.l.size()) > 1e-4, "a note of " + std::to_string(length) + " frames, struck " + std::to_string(at) + " frames after the change, blocks of " + std::to_string(block));
          Stereo tail;
          tail.resize(1024);
          for (int k = 0; k < 40; ++k) run(host, tail, 0, 1024);
          CHECK(firstAudible(tail, 1000) < 0);
          host.serviceRetired();
          ++notes;
        }
    std::printf("changenotes: %d short notes around changes\n", notes);
  }

  // A key that is down at the change, or a note that a pedal holds then, struck so shortly before
  // that the old engine has hardly played it: the new one plays it however soon it ends.
  {
    int notes = 0;
    double quietest = 1;
    for (const bool pedal : {false, true})
      for (const long block : {32L, 128L, 480L})
        for (const long before : {1L, 100L, 450L})
          for (const long after : {5L, 127L, 158L, 254L, 300L}) {
            EngineHost host;
            CHECK(host.prepare(48000, 1024) && loadAndWait(host, fixture("init.vital")));
            Stereo out;
            out.resize(960 + 3840);
            // The key goes up with the pedal down, then the pedal.
            std::vector<TimedEvent> events = {{960 - before, 0x90, 60, 127}, {960 + after, 0x80, 60, 0}};
            if (pedal) events = {{10, 0xb0, 64, 127}, {960 - before, 0x90, 60, 127}, {960 + after / 2, 0x80, 60, 0}, {960 + after, 0xb0, 64, 0}};
            renderCuts(host, out, steadyCuts(0, 960, block), events);
            CHECK(loadAndWait(host, fixture("init.vital")));
            renderCuts(host, out, steadyCuts(960, 960 + 3840, block), events);
            const double heard = rms(out, 960 + 240, 960 + 1200);
            quietest = std::min(quietest, heard);
            CHECK_MSG(heard > 0.01, std::string(pedal ? "pedal, " : "") + "struck " + std::to_string(before) + " before and ended " + std::to_string(after) + " after the change, blocks of " + std::to_string(block) + ": " + std::to_string(heard));
            for (int k = 0; k < 40; ++k) { Stereo tail; tail.resize(1024); run(host, tail, 0, 1024); if (k == 39) CHECK(rms(tail, 0, 1024) < 1e-6); }
            ++notes;
          }
    std::printf("changenotes: %d notes struck just before a change, quietest rms %.3f\n", notes, quietest);
  }

  // At low rates a change can be over before the release of a note shorter than its fade was
  // sent. The next change must not strike that note again.
  {
    EngineHost host;
    CHECK(host.prepare(8000, 64) && loadAndWait(host, fixture("init.vital")));
    Stereo out;
    out.resize(64 * 40);
    run(host, out, 0, 64);
    CHECK(loadAndWait(host, fixture("osc_basic.vital")));
    run(host, out, 64, 64, {makeMidiEvent(1, 0x90, 60, 100), makeMidiEvent(9, 0x80, 60, 0)});
    CHECK(loadAndWait(host, fixture("init.vital")));
    run(host, out, 128, 64);
    CHECK(host.stats().crossfadesCompleted == 1);
    CHECK_MSG(rms(out, 128, 192) > 1e-3, "the short note sounds in the engine that started then");
    for (size_t at = 192; at < out.l.size(); at += 64) run(host, out, at, 64);
    CHECK(host.stats().swaps == 3);
    CHECK_MSG(firstAudible(out, 256) < 0, "and not once more in the next one");
  }

  // Random playing and block sizes over many changes; at the end every key and pedal is up.
  std::mt19937 random(7);
  const auto pick = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
  int changes = 0;
  for (int round = 0; round < 12; ++round) {
    EngineHost host;
    CHECK(host.prepare(round % 3 == 2 ? 8000 : 48000, 1024) && loadAndWait(host, fixture("init.vital")));
    Stereo out;
    out.resize(1024);
    const auto play = [&](int n, const std::vector<MidiEvent>& events) { run(host, out, 0, n, events); CHECK(allFinite(out)); };
    for (int change = 0; change < 12; ++change) {
      CHECK(loadAndWait(host, fixture(std::array<const char*, 3>{"init.vital", "osc_basic.vital", "osc_three_unison.vital"}[static_cast<size_t>(pick(3))])));
      for (int b = 0; b < 12; ++b) {
        const int n = 1 + pick(b < 8 ? 90 : 600);
        std::vector<MidiEvent> events;
        for (int e = pick(4), at = 0; e > 0; --e) {
          at = std::min(n - 1, at + pick(n));
          const auto note = static_cast<std::uint8_t>(48 + pick(5));
          const int kind = pick(12);
          events.push_back(kind < 6 ? makeMidiEvent(at, 0x90, note, 100) : kind < 11 ? makeMidiEvent(at, 0x80, note, 0) : makeMidiEvent(at, 0xb0, 64, pick(2) ? 127 : 0));
        }
        play(n, events);
      }
      host.serviceRetired();
    }
    std::vector<MidiEvent> up = {makeMidiEvent(0, 0xb0, 64, 0)};
    for (int n = 48; n < 53; ++n) up.push_back(makeMidiEvent(0, 0x80, static_cast<std::uint8_t>(n), 0));
    play(1024, up);
    for (int k = 0; k < 150; ++k) play(1024, {});
    CHECK_MSG(rms(out, 0, 1024) < 1e-6, "round " + std::to_string(round) + ": nothing sounds once every key is up");
    changes += static_cast<int>(host.stats().crossfadesCompleted);
  }
  std::printf("changenotes: %d changes with random playing\n", changes);
  CHECK(changes >= 12 * 10);
  const auto allocAfter = vcompat_alloc::snapshot();
  ALLOC_CHECK(allocAfter.allocations == allocBefore.allocations && allocAfter.frees == allocBefore.frees, "changenotes: allocations/frees in process");
}

// ---------------------------------------------------------------------- retire
struct AudioThread {
  EngineHost& host;
  std::atomic<bool> stop{false};
  std::atomic<bool> paused{false};
  std::atomic<bool> parked{false};
  std::atomic<std::uint64_t> calls{0};
  std::atomic<std::uint64_t> nonFinite{0};
  std::atomic<std::uint64_t> epochMismatch{0};
  std::thread::id id;
  std::thread thread;
  int block;
  bool playNotes;
  explicit AudioThread(EngineHost& h, int blockSize = 128, bool notes = true) : host(h), block(blockSize), playNotes(notes) {}
  void start() {
    std::atomic<bool> ready{false};
    thread = std::thread([this, &ready] {
      id = std::this_thread::get_id();
      ready = true;
      loop();
    });
    while (!ready) std::this_thread::yield();
  }
  void join() { stop = true; thread.join(); }
  void loop() {
    std::vector<float> l(static_cast<size_t>(block)), r(static_cast<size_t>(block));
    std::vector<MidiEvent> ev;
    ev.reserve(64);
    float* ptrs[2] = {l.data(), r.data()};
    std::uint64_t n = 0;
    while (!stop) {
      if (paused) {
        parked = true;
        std::this_thread::sleep_for(std::chrono::microseconds(200));
        continue;
      }
      parked = false;
      ev.clear();
      if (playNotes) {
        const std::uint64_t phase = n % 200;
        if (phase == 0)
          for (int k = 0; k < 16; ++k) ev.push_back(makeMidiEvent(k, 0x90, static_cast<std::uint8_t>(40 + 2 * k), 90));
        if (phase == 20) ev.push_back(makeMidiEvent(5, 0xb0, 64, 127));
        if (phase == 30) ev.push_back(makeMidiEvent(1, 0xe0, 0, static_cast<std::uint8_t>(n % 128)));
        if (phase == 40) ev.push_back(makeMidiEvent(2, 0xb0, 1, static_cast<std::uint8_t>(n % 128)));
        if (phase == 50) ev.push_back(makeMidiEvent(3, 0xd0, 70, 0));
        if (phase == 60) ev.push_back(makeMidiEvent(4, 0xa0, 40, 60));
        if (phase == 100)
          for (int k = 0; k < 16; ++k) ev.push_back(makeMidiEvent(k, 0x80, static_cast<std::uint8_t>(40 + 2 * k), 30));
        if (phase == 120) ev.push_back(makeMidiEvent(0, 0xb0, 64, 0));
      }
      const std::uint64_t epochBefore = host.audioEpoch();
      {
        vcompat_alloc::AudioScope scope;
        host.process(ptrs, block, ev.data(), static_cast<int>(ev.size()));
      }
      if (host.audioEpoch() != epochBefore + 1) ++epochMismatch;
      for (int i = 0; i < block; ++i)
        if (!std::isfinite(l[static_cast<size_t>(i)]) || !std::isfinite(r[static_cast<size_t>(i)])) ++nonFinite;
      ++n;
      calls = n;
      std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
  }
  void pause() { paused = true; while (!parked) std::this_thread::yield(); }
  void resume() { paused = false; }
};

bool waitLive(EngineHost& host, std::uint64_t id, double seconds = 60) {
  const auto end = Clock::now() + std::chrono::duration<double>(seconds);
  while (host.liveRequestId() != id) {
    if (Clock::now() > end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return true;
}

void testRetire() {
  std::mutex m;
  std::vector<vcompat::EngineLifetimeEvent> events;
  EngineHost::Options options;
  options.coalesceQueuedRequests = false;
  options.lifetimeObserver = [&](const vcompat::EngineLifetimeEvent& e) {
    std::lock_guard<std::mutex> lock(m);
    events.push_back(e);
  };
  std::set<std::uint64_t> built;
  std::thread::id audioId, serviceId, builderSeen;
  const auto allocBefore = vcompat_alloc::snapshot();
  std::uint64_t allocAfterWarmup = 0;
  {
    EngineHost host(options);
    CHECK(host.prepare(48000, 128));
    AudioThread audio(host);
    audio.start();
    audioId = audio.id;
    std::atomic<bool> stopService{false};
    std::thread service([&] {
      while (!stopService) {
        host.serviceRetired();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      host.serviceRetired();
    });
    serviceId = service.get_id();
    std::uint64_t id = 0;
    CHECK(loadAndWait(host, fixture("init.vital"), &id));  // A
    built.insert(id);
    CHECK(waitLive(host, id));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const auto warm = vcompat_alloc::snapshot();
    for (const char* name : {"osc_basic.vital", "filters_each.vital", "init.vital"}) {  // B, C, D
      CHECK(loadAndWait(host, fixture(name), &id));
      built.insert(id);
      CHECK(waitLive(host, id));
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    // Superseded pending engines: audio paused, two loads; the first is replaced in
    // the pending slot and must be destroyed by the builder without ever playing.
    audio.pause();
    std::uint64_t idE = 0, idF = 0;
    CHECK(loadAndWait(host, fixture("osc_basic.vital"), &idE));
    CHECK(loadAndWait(host, fixture("init.vital"), &idF));
    built.insert(idE);
    built.insert(idF);
    audio.resume();
    CHECK(waitLive(host, idF));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    allocAfterWarmup = vcompat_alloc::snapshot().allocations - warm.allocations;
    const auto freesAfterWarmup = vcompat_alloc::snapshot().frees - warm.frees;
    stopService = true;
    service.join();
    audio.join();
    CHECK(audio.nonFinite == 0);
    CHECK(audio.epochMismatch == 0);
    ALLOC_CHECK(allocAfterWarmup == 0 && freesAfterWarmup == 0,
                ("audio-thread allocations/frees in process after warm-up: " + std::to_string(allocAfterWarmup) + "/" +
                 std::to_string(freesAfterWarmup)).c_str());
    const auto st = host.stats();
    CHECK(st.pendingSuperseded == 1);
    CHECK(st.destroyedByBuilder == 1);
    CHECK(st.destroyedByService == 4);  // A, B, C, D (F is live, E superseded)
    std::printf("retire: swaps=%llu crossfades=%llu retirePushes=%llu deferredByEpoch=%llu warmupAllocations=%llu\n",
                (unsigned long long)st.swaps, (unsigned long long)st.crossfadesCompleted,
                (unsigned long long)st.retirePushes, (unsigned long long)st.retireDeferredByEpoch,
                (unsigned long long)(warm.allocations - allocBefore.allocations));
  }
  std::set<std::uint64_t> destroyed;
  for (const auto& e : events) {
    destroyed.insert(e.requestId);
    CHECK_MSG(e.thread != audioId, "engine destroyed on the audio thread");
    switch (e.destroyer) {
      case vcompat::EngineLifetimeEvent::Destroyer::ServiceRetired:
        CHECK(e.thread == serviceId);
        CHECK(e.wasPublished);
        CHECK_MSG(e.epochAtDestruction > e.retiredAtEpoch, "destroyed before the pushing block completed");
        break;
      case vcompat::EngineLifetimeEvent::Destroyer::Builder:
        CHECK(!e.wasPublished);
        CHECK(e.thread != serviceId);
        break;
      case vcompat::EngineLifetimeEvent::Destroyer::HostTeardown:
        CHECK(e.wasPublished);  // only F, the live engine
        break;
    }
  }
  CHECK_MSG(destroyed == built, "every built engine is destroyed exactly once");
  CHECK(events.size() == built.size());
}

// ------------------------------------------------------------------ saturation
void testSaturation() {
  EngineHost::Options options;
  options.retireQueueCapacity = 1;
  options.coalesceQueuedRequests = false;
  std::vector<vcompat::EngineLifetimeEvent> events;
  options.lifetimeObserver = [&](const vcompat::EngineLifetimeEvent& e) { events.push_back(e); };
  {
    EngineHost host(options);
    CHECK(host.prepare(48000, 128));
    Stereo out;
    out.resize(128);
    const auto preset = fixture("osc_basic.vital");
    std::uint64_t last = 0;
    CHECK(loadAndWait(host, preset, &last));
    run(host, out, 0, 128, {makeMidiEvent(0, 0x90, 60, 100)});
    const auto warm = vcompat_alloc::snapshot();
    // No serviceRetired: the first retired engine fills the queue (capacity 1).
    for (int i = 0; i < 3; ++i) {
      CHECK(loadAndWait(host, preset, &last));
      for (int b = 0; b < 10; ++b) run(host, out, 0, 128);
      CHECK(allFinite(out));
    }
    auto st = host.stats();
    CHECK(st.retirePushes == 1);           // A pushed, B finished but held
    CHECK(st.retireQueueFullBlocks > 0);
    CHECK(st.swapDeferredBlocks > 0);      // C and D wait: no new swap while an engine is held
    CHECK(host.liveRequestId() != last);
    ALLOC_CHECK(vcompat_alloc::snapshot().allocations == warm.allocations, "saturation: no process allocations");
    // Draining resumes the hand-off; the last request wins.
    for (int i = 0; i < 20 && host.liveRequestId() != last; ++i) {
      host.serviceRetired();
      for (int b = 0; b < 10; ++b) run(host, out, 0, 128);
    }
    CHECK(host.liveRequestId() == last);
    ALLOC_CHECK(vcompat_alloc::snapshot().allocations == warm.allocations, "saturation: no process allocations");
    host.serviceRetired();
    for (int b = 0; b < 10; ++b) run(host, out, 0, 128);
    host.serviceRetired();
    st = host.stats();
    std::printf("saturation: swaps=%llu retirePushes=%llu fullBlocks=%llu deferredSwaps=%llu superseded=%llu\n",
                (unsigned long long)st.swaps, (unsigned long long)st.retirePushes,
                (unsigned long long)st.retireQueueFullBlocks, (unsigned long long)st.swapDeferredBlocks,
                (unsigned long long)st.pendingSuperseded);
    CHECK(st.destroyedByService + st.destroyedByBuilder == 3);
  }
  CHECK(events.size() == 4);
}

// ----------------------------------------------------------------------- rapid
void testRapid(int requests, bool coalesce, bool small) {
  EngineHost::Options options;
  options.coalesceQueuedRequests = coalesce;
  std::atomic<std::uint64_t> destroyedOnAudio{0};
  std::thread::id audioId;
  options.lifetimeObserver = [&](const vcompat::EngineLifetimeEvent& e) {
    if (e.thread == audioId) ++destroyedOnAudio;
  };
  std::vector<std::vector<std::uint8_t>> presets = {fixture("osc_basic.vital"), fixture("init.vital")};
  if (!small) {
    presets.push_back(fixture("oversampling_4x.vital"));
    presets.push_back(fixture("filter_model_2.vital"));
  }
  std::uint64_t lastId = 0, allocs = 0, frees = 0;
  std::uint64_t built = 0, skipped = 0, other = 0;
  {
    EngineHost host(options);
    CHECK(host.prepare(48000, 128));
    AudioThread audio(host, 128, true);
    audio.start();
    audioId = audio.id;
    std::atomic<bool> stopService{false};
    std::thread service([&] {
      while (!stopService) {
        host.serviceRetired();
        std::this_thread::sleep_for(std::chrono::microseconds(500));
      }
    });
    std::uint64_t first = 0;
    CHECK(loadAndWait(host, presets[0], &first));
    CHECK(waitLive(host, first));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const auto warm = vcompat_alloc::snapshot();
    const auto t0 = Clock::now();
    std::thread loader([&] {
      for (int i = 0; i < requests; ++i) lastId = host.requestLoad(presets[static_cast<size_t>(i) % presets.size()]);
    });
    loader.join();
    CHECK(host.waitForBuilds(3600));
    CHECK(waitLive(host, lastId, 120));
    const double seconds = std::chrono::duration<double>(Clock::now() - t0).count();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    allocs = vcompat_alloc::snapshot().allocations - warm.allocations;
    frees = vcompat_alloc::snapshot().frees - warm.frees;
    stopService = true;
    service.join();
    audio.join();
    for (const auto& o : host.takeLoadOutcomes()) {
      if (o.status == vcompat::LoadStatus::Built) ++built;
      else if (o.status == vcompat::LoadStatus::Skipped) ++skipped;
      else ++other;
    }
    const auto st = host.stats();
    std::printf("rapid: %d requests (coalesce=%d) in %.2f s: built=%llu skipped=%llu other=%llu swaps=%llu "
                "superseded=%llu crossfades=%llu blocks=%llu nonfinite=%llu allocs=%llu frees=%llu (%s)\n",
                requests, coalesce ? 1 : 0, seconds, (unsigned long long)built, (unsigned long long)skipped,
                (unsigned long long)other, (unsigned long long)st.swaps, (unsigned long long)st.pendingSuperseded,
                (unsigned long long)st.crossfadesCompleted, (unsigned long long)audio.calls.load(),
                (unsigned long long)audio.nonFinite.load(), (unsigned long long)allocs, (unsigned long long)frees,
                vcompat_alloc::mode());
    CHECK(host.liveRequestId() == lastId);
    CHECK(audio.nonFinite == 0);
    CHECK(audio.epochMismatch == 0);
    CHECK(st.audioEpoch == audio.calls.load());
    CHECK(st.framesProcessed == audio.calls.load() * 128);
    CHECK(other == 0);
    CHECK(built + skipped == static_cast<std::uint64_t>(requests));
    if (!coalesce) CHECK(skipped == 0);
    ALLOC_CHECK(allocs == 0 && frees == 0, "audio-thread allocations/frees during rapid loads");
  }
  CHECK(destroyedOnAudio == 0);
}

// ----------------------------------------------------------------------- multi
// T-MULTI (P5, run under T-TSAN): four EngineHost instances in one process, each with
// its own simulated audio thread and retire-service thread, while four loader threads
// send load requests to random hosts at random times. Checks: no audio-thread
// allocation (when countable), no engine destroyed on any audio thread, finite audio,
// no skipped blocks, and each host ends on the newest request it received (largest
// id) with the bytes of that request. The deterministic-render clause of T-MULTI
// (seed history independence) belongs to P6 and is not tested here.
void testMulti(int hosts, int requestsPerLoader, bool small, bool coalesce) {
  std::vector<std::vector<std::uint8_t>> presets = {fixture("osc_basic.vital"), fixture("init.vital")};
  if (!small) {
    presets.push_back(fixture("wavetable_custom.vital"));
    presets.push_back(fixture("filter_model_2.vital"));
    presets.push_back(fixture("fx_chain.vital"));
    presets.push_back(fixture("oversampling_4x.vital"));
  }
  std::vector<std::string> presetSha;
  for (const auto& p : presets) {
    vcompat::ImportReport report;
    CHECK(vcompat::readPreset(p.data(), p.size(), report) != nullptr);
    presetSha.push_back(report.sha256);
  }
  std::mutex audioIdsMutex;
  std::set<std::thread::id> audioIds;
  std::atomic<std::uint64_t> destroyedOnAudio{0}, destroyedTotal{0};
  EngineHost::Options options;
  options.coalesceQueuedRequests = coalesce;
  options.lifetimeObserver = [&](const vcompat::EngineLifetimeEvent& e) {
    ++destroyedTotal;
    std::lock_guard<std::mutex> lock(audioIdsMutex);
    if (audioIds.count(e.thread)) ++destroyedOnAudio;
  };
  std::vector<std::unique_ptr<EngineHost>> instances;
  std::vector<std::unique_ptr<AudioThread>> audio;
  for (int h = 0; h < hosts; ++h) {
    instances.push_back(std::make_unique<EngineHost>(options));
    CHECK(instances.back()->prepare(48000, 128));
  }
  for (int h = 0; h < hosts; ++h) {
    audio.push_back(std::make_unique<AudioThread>(*instances[static_cast<size_t>(h)], 128, true));
    audio.back()->start();
    std::lock_guard<std::mutex> lock(audioIdsMutex);
    audioIds.insert(audio.back()->id);
  }
  std::atomic<bool> stopService{false};
  std::vector<std::thread> service;
  for (int h = 0; h < hosts; ++h)
    service.emplace_back([&, h] {
      while (!stopService) {
        instances[static_cast<size_t>(h)]->serviceRetired();
        std::this_thread::sleep_for(std::chrono::microseconds(500));
      }
    });
  // First engine everywhere, then measure from a warm state.
  for (int h = 0; h < hosts; ++h) {
    std::uint64_t id = 0;
    CHECK(loadAndWait(*instances[static_cast<size_t>(h)], presets[0], &id));
    CHECK(waitLive(*instances[static_cast<size_t>(h)], id));
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  const auto warm = vcompat_alloc::snapshot();
  std::vector<std::uint64_t> blocksBefore;
  for (auto& a : audio) blocksBefore.push_back(a->calls.load());
  // requested[h][id] = preset index; ids per host are queue-ordered (F19).
  std::mutex requestedMutex;
  std::vector<std::map<std::uint64_t, size_t>> requested(static_cast<size_t>(hosts));
  const auto t0 = Clock::now();
  std::vector<std::thread> loaders;
  for (int t = 0; t < 4; ++t)
    loaders.emplace_back([&, t] {
      std::mt19937 rng(1234u + static_cast<unsigned>(t));
      for (int i = 0; i < requestsPerLoader; ++i) {
        const size_t h = rng() % static_cast<unsigned>(hosts);
        const size_t p = rng() % presets.size();
        const auto id = instances[h]->requestLoad(presets[p]);
        {
          std::lock_guard<std::mutex> lock(requestedMutex);
          requested[h][id] = p;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(rng() % 20000));
      }
    });
  for (auto& l : loaders) l.join();
  std::uint64_t built = 0, skipped = 0, other = 0;
  for (int h = 0; h < hosts; ++h) {
    auto& host = *instances[static_cast<size_t>(h)];
    CHECK(host.waitForBuilds(3600));
    const auto& map = requested[static_cast<size_t>(h)];
    if (map.empty()) continue;
    const std::uint64_t lastId = map.rbegin()->first;
    CHECK_MSG(waitLive(host, lastId, 120), "host ends on its newest request");
    for (const auto& o : host.takeLoadOutcomes()) {
      if (o.status == vcompat::LoadStatus::Built) ++built;
      else if (o.status == vcompat::LoadStatus::Skipped) ++skipped;
      else ++other;
      if (o.requestId == lastId) {
        CHECK(o.status == vcompat::LoadStatus::Built);
        CHECK_MSG(o.report.sha256 == presetSha[map.rbegin()->second], "live engine was built from the last request's bytes");
      }
    }
  }
  const double seconds = std::chrono::duration<double>(Clock::now() - t0).count();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  const auto allocs = vcompat_alloc::snapshot().allocations - warm.allocations;
  const auto frees = vcompat_alloc::snapshot().frees - warm.frees;
  stopService = true;
  for (auto& t : service) t.join();
  std::uint64_t blocks = 0, nonFinite = 0, epochMismatch = 0;
  for (int h = 0; h < hosts; ++h) {
    auto& a = *audio[static_cast<size_t>(h)];
    a.join();
    const auto st = instances[static_cast<size_t>(h)]->stats();
    CHECK(st.audioEpoch == a.calls.load());
    CHECK(st.framesProcessed == a.calls.load() * 128);
    CHECK(a.calls.load() > blocksBefore[static_cast<size_t>(h)]);
    blocks += a.calls.load();
    nonFinite += a.nonFinite.load();
    epochMismatch += a.epochMismatch.load();
    std::printf("multi: host %d requests=%zu live=%llu swaps=%llu crossfades=%llu blocks=%llu\n", h,
                requested[static_cast<size_t>(h)].size(), (unsigned long long)instances[static_cast<size_t>(h)]->liveRequestId(),
                (unsigned long long)st.swaps, (unsigned long long)st.crossfadesCompleted, (unsigned long long)a.calls.load());
  }
  std::printf("multi: %d hosts, %d loader threads x %d requests (coalesce=%d) in %.2f s: built=%llu skipped=%llu other=%llu "
              "blocks=%llu nonfinite=%llu allocs=%llu frees=%llu (%s)\n",
              hosts, 4, requestsPerLoader, coalesce ? 1 : 0, seconds, (unsigned long long)built, (unsigned long long)skipped,
              (unsigned long long)other, (unsigned long long)blocks, (unsigned long long)nonFinite,
              (unsigned long long)allocs, (unsigned long long)frees, vcompat_alloc::mode());
  CHECK(other == 0);
  CHECK(built + skipped == static_cast<std::uint64_t>(4 * requestsPerLoader));
  if (!coalesce) CHECK(skipped == 0);
  CHECK(nonFinite == 0);
  CHECK(epochMismatch == 0);
  ALLOC_CHECK(allocs == 0 && frees == 0, "audio-thread allocations/frees across four hosts");
  instances.clear();  // teardown destroys the remaining engines on this thread
  CHECK(destroyedOnAudio == 0);
  std::printf("multi: engines destroyed %llu, on an audio thread %llu\n", (unsigned long long)destroyedTotal.load(),
              (unsigned long long)destroyedOnAudio.load());
}

// -------------------------------------------------------------------- multidet
// T-MULTI deterministic clause (handoff 5.1): "In deterministic mode, each instance's render
// equals a single-instance render of the same preset (proves seeds are history-independent)."
//
// Each round: four fresh hosts with deterministicSeeds, each with its own (real-time paced)
// audio thread; four loader threads request random presets on random hosts while two more
// threads build engines without deterministic seeds (advancing upstream's process-wide seed
// counter from other threads). Every audio thread logs the host frame at which each engine
// became live. When every host renders its newest request and no crossfade is running, each
// audio thread plays the same MIDI script and records it.
//
// The single-instance reference for a host is a fresh host with the same options: silent blocks
// with no engine up to the frame F at which the final engine became live in the multi run, a
// load, silent blocks up to the script start S, then the script. The engine therefore sees the
// same transport time and the same blocks as in the multi run. The script output must be
// bit-identical.
//
// Negative controls: the same reference with seed base 1 must differ for seed-sensitive presets
// (the comparison can detect a seed difference), and one round without deterministic seeds must
// produce at least one mismatch.
constexpr int kDetBlock = 128;
constexpr int kDetScriptBlocks = 300;  // 0.8 s at 48 kHz

void detScriptEvents(int block, std::vector<MidiEvent>& ev) {
  if (block == 0) {
    const std::uint8_t chord[4] = {48, 51, 55, 58};
    for (int k = 0; k < 4; ++k) ev.push_back(makeMidiEvent(k, 0x90, chord[k], static_cast<std::uint8_t>(90 + k)));
  }
  if (block == 40) ev.push_back(makeMidiEvent(17, 0xb0, 1, 70));            // mod wheel
  if (block == 60) ev.push_back(makeMidiEvent(33, 0xe0, 0x10, 0x50));       // pitch bend
  if (block == 80) ev.push_back(makeMidiEvent(5, 0xd0, 60, 0));             // channel pressure
  if (block == 150) {
    const std::uint8_t chord[4] = {48, 51, 55, 58};
    for (int k = 0; k < 4; ++k) ev.push_back(makeMidiEvent(64 + k, 0x80, chord[k], 40));
  }
}

struct DetAudio {
  static constexpr int kMaxSwaps = 512;
  EngineHost& host;
  std::atomic<bool> stop{false}, playScript{false}, scriptDone{false};
  std::atomic<std::uint64_t> calls{0}, nonFinite{0};
  std::atomic<std::int64_t> scriptStart{-1};
  std::array<std::uint64_t, kMaxSwaps> swapId{}, swapFrame{};
  int swapCount = 0;  // written by the audio thread, read after join()
  Stereo script;
  std::thread thread;
  std::thread::id id;
  explicit DetAudio(EngineHost& h) : host(h) { script.resize(static_cast<size_t>(kDetScriptBlocks) * kDetBlock); }
  void start() {
    std::atomic<bool> ready{false};
    thread = std::thread([this, &ready] {
      id = std::this_thread::get_id();
      ready = true;
      loop();
    });
    while (!ready) std::this_thread::yield();
  }
  void join() { stop = true; thread.join(); }
  void loop() {
    std::vector<float> l(kDetBlock), r(kDetBlock);
    std::vector<MidiEvent> ev;
    ev.reserve(16);
    std::uint64_t frame = 0, lastLive = 0;
    int scriptBlock = -1;
    const auto period = std::chrono::nanoseconds(1000000000LL * kDetBlock / 48000);
    auto deadline = Clock::now();
    while (!stop) {
      ev.clear();
      if (scriptBlock < 0 && playScript.load(std::memory_order_acquire)) {
        scriptBlock = 0;
        scriptStart = static_cast<std::int64_t>(frame);
      }
      const bool inScript = scriptBlock >= 0 && scriptBlock < kDetScriptBlocks;
      if (inScript) detScriptEvents(scriptBlock, ev);
      const size_t at = inScript ? static_cast<size_t>(scriptBlock) * kDetBlock : 0;
      float* ptrs[2] = {inScript ? script.l.data() + at : l.data(), inScript ? script.r.data() + at : r.data()};
      {
        vcompat_alloc::AudioScope scope;
        host.process(ptrs, kDetBlock, ev.data(), static_cast<int>(ev.size()));
      }
      for (int i = 0; i < kDetBlock; ++i)
        if (!std::isfinite(ptrs[0][i]) || !std::isfinite(ptrs[1][i])) ++nonFinite;
      const std::uint64_t live = host.liveRequestId();
      if (live != lastLive && swapCount < kMaxSwaps) {
        // swapIfReady() runs at the start of process(): this block was the new engine's first.
        swapId[static_cast<size_t>(swapCount)] = live;
        swapFrame[static_cast<size_t>(swapCount)] = frame;
        ++swapCount;
        lastLive = live;
      }
      frame += kDetBlock;
      calls = calls.load(std::memory_order_relaxed) + 1;
      if (inScript && ++scriptBlock == kDetScriptBlocks) scriptDone = true;
      deadline += period;  // real-time pacing (runs as fast as it can when behind)
      const auto now = Clock::now();
      if (deadline > now) std::this_thread::sleep_until(deadline);
      else deadline = now;
    }
  }
};

// Single-instance reference: fresh host, same frames, same script.
bool detReference(const std::vector<std::uint8_t>& preset, bool deterministic, int seedBase, std::uint64_t swapFrame,
                  std::uint64_t scriptStart, Stereo& out) {
  EngineHost::Options options;
  options.deterministicSeeds = deterministic;
  options.seedBase = seedBase;
  EngineHost host(options);
  if (!host.prepare(48000, kDetBlock)) return false;
  std::vector<float> l(kDetBlock), r(kDetBlock);
  float* ptrs[2] = {l.data(), r.data()};
  std::uint64_t frame = 0;
  for (; frame < swapFrame; frame += kDetBlock) host.process(ptrs, kDetBlock, nullptr, 0);
  if (!loadAndWait(host, preset)) return false;
  for (; frame < scriptStart; frame += kDetBlock) host.process(ptrs, kDetBlock, nullptr, 0);
  if (host.stats().swaps != 1 || host.stats().silentFramesNoEngine != swapFrame) return false;
  out.resize(static_cast<size_t>(kDetScriptBlocks) * kDetBlock);
  std::vector<MidiEvent> ev;
  for (int b = 0; b < kDetScriptBlocks; ++b) {
    ev.clear();
    detScriptEvents(b, ev);
    float* o[2] = {out.l.data() + static_cast<size_t>(b) * kDetBlock, out.r.data() + static_cast<size_t>(b) * kDetBlock};
    host.process(o, kDetBlock, ev.data(), static_cast<int>(ev.size()));
  }
  return true;
}

bool sameAudio(const Stereo& a, const Stereo& b) {
  return a.l.size() == b.l.size() && std::memcmp(a.l.data(), b.l.data(), a.l.size() * sizeof(float)) == 0 &&
         std::memcmp(a.r.data(), b.r.data(), a.r.size() * sizeof(float)) == 0;
}

struct DetRoundResult {
  int compared = 0, equal = 0, seedSensitive = 0, controlDiffered = 0;
};

DetRoundResult detRound(int round, bool deterministic, int requestsPerLoader,
                        const std::vector<std::string>& names, const std::vector<std::vector<std::uint8_t>>& presets) {
  constexpr int kHosts = 4;
  DetRoundResult result;
  std::mutex audioIdsMutex;
  std::set<std::thread::id> audioIds;
  std::atomic<std::uint64_t> destroyedOnAudio{0};
  EngineHost::Options options;
  options.deterministicSeeds = deterministic;
  options.seedBase = 0;
  options.lifetimeObserver = [&](const vcompat::EngineLifetimeEvent& e) {
    std::lock_guard<std::mutex> lock(audioIdsMutex);
    if (audioIds.count(e.thread)) ++destroyedOnAudio;
  };
  std::vector<std::unique_ptr<EngineHost>> hosts;
  std::vector<std::unique_ptr<DetAudio>> audio;
  for (int h = 0; h < kHosts; ++h) {
    hosts.push_back(std::make_unique<EngineHost>(options));
    CHECK(hosts.back()->prepare(48000, kDetBlock));
  }
  const auto allocBefore = vcompat_alloc::snapshot();
  for (int h = 0; h < kHosts; ++h) {
    audio.push_back(std::make_unique<DetAudio>(*hosts[static_cast<size_t>(h)]));
    audio.back()->start();
    std::lock_guard<std::mutex> lock(audioIdsMutex);
    audioIds.insert(audio.back()->id);
  }
  std::atomic<bool> stopService{false}, stopDistractors{false};
  std::vector<std::thread> service;
  for (int h = 0; h < kHosts; ++h)
    service.emplace_back([&, h] {
      while (!stopService) {
        hosts[static_cast<size_t>(h)]->serviceRetired();
        std::this_thread::sleep_for(std::chrono::microseconds(500));
      }
    });
  std::atomic<int> distractorBuilds{0}, distractorFailures{0};
  std::vector<std::thread> distractors;
  for (int t = 0; t < 2; ++t)
    distractors.emplace_back([&, t] {
      std::mt19937 rng(777u + static_cast<unsigned>(round * 10 + t));
      while (!stopDistractors) {
        const auto& bytes = presets[rng() % presets.size()];
        vcompat::ImportReport report;
        auto doc = vcompat::readPreset(bytes.data(), bytes.size(), report);
        auto engine = doc ? vcompat::buildEngine(*doc, report) : nullptr;  // not deterministic
        // CHECK() counts into a plain global, so only the main thread may call it (TSan found
        // this in CI); failures are counted here and checked after join().
        if (!engine) ++distractorFailures;
        ++distractorBuilds;
      }
    });
  std::mutex requestedMutex;
  std::vector<std::map<std::uint64_t, size_t>> requested(kHosts);
  std::vector<std::thread> loaders;
  for (int t = 0; t < 4; ++t)
    loaders.emplace_back([&, t] {
      std::mt19937 rng(4242u + static_cast<unsigned>(round * 100 + t));
      for (int i = 0; i < requestsPerLoader; ++i) {
        const size_t h = rng() % kHosts;
        const size_t p = rng() % presets.size();
        const auto id = hosts[h]->requestLoad(presets[p]);
        {
          std::lock_guard<std::mutex> lock(requestedMutex);
          requested[h][id] = p;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(rng() % 30000));
      }
    });
  for (auto& l : loaders) l.join();
  // Every host must get at least one request; give an idle host one so all four are compared.
  for (int h = 0; h < kHosts; ++h)
    if (requested[static_cast<size_t>(h)].empty()) {
      const size_t p = static_cast<size_t>(h + round) % presets.size();
      requested[static_cast<size_t>(h)][hosts[static_cast<size_t>(h)]->requestLoad(presets[p])] = p;
    }
  for (int h = 0; h < kHosts; ++h) {
    auto& host = *hosts[static_cast<size_t>(h)];
    CHECK(host.waitForBuilds(3600));
    const std::uint64_t lastId = requested[static_cast<size_t>(h)].rbegin()->first;
    CHECK_MSG(waitLive(host, lastId, 600), "host ends on its newest request");
    for (const auto& o : host.takeLoadOutcomes())
      CHECK(o.status == vcompat::LoadStatus::Built || o.status == vcompat::LoadStatus::Skipped);
  }
  stopDistractors = true;
  for (auto& t : distractors) t.join();
  CHECK_MSG(distractorFailures == 0, "non-deterministic builds on other threads succeeded");
  // No crossfade may still be running when the script starts (every swap after the first fades).
  for (int h = 0; h < kHosts; ++h) {
    const auto end = Clock::now() + std::chrono::seconds(60);
    while (Clock::now() < end) {
      const auto st = hosts[static_cast<size_t>(h)]->stats();
      if (st.swaps >= 1 && st.crossfadesCompleted == st.swaps - 1) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto st = hosts[static_cast<size_t>(h)]->stats();
    CHECK_MSG(st.crossfadesCompleted == st.swaps - 1, "crossfades finished before the script");
  }
  for (auto& a : audio) a->playScript.store(true, std::memory_order_release);
  for (auto& a : audio) {
    const auto end = Clock::now() + std::chrono::seconds(600);
    while (!a->scriptDone && Clock::now() < end) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK_MSG(a->scriptDone.load(), "script played");
  }
  for (auto& a : audio) a->join();
  const auto allocAfter = vcompat_alloc::snapshot();
  stopService = true;
  for (auto& t : service) t.join();
  ALLOC_CHECK(allocAfter.allocations == allocBefore.allocations && allocAfter.frees == allocBefore.frees,
              "multidet: audio-thread allocations/frees (whole round, including every swap)");
  std::uint64_t nonFinite = 0;
  for (auto& a : audio) nonFinite += a->nonFinite.load();
  CHECK(nonFinite == 0);

  for (int h = 0; h < kHosts; ++h) {
    const auto& a = *audio[static_cast<size_t>(h)];
    const auto& map = requested[static_cast<size_t>(h)];
    const std::uint64_t lastId = map.rbegin()->first;
    const size_t p = map.rbegin()->second;
    CHECK(a.swapCount > 0 && a.swapCount < DetAudio::kMaxSwaps);
    if (a.swapCount <= 0) continue;
    const std::uint64_t finalId = a.swapId[static_cast<size_t>(a.swapCount - 1)];
    // An engine that replaces another one starts when the old one has faded out: one chunk later at 48 kHz.
    // Free-running effects (fx_chain.vital) hear the difference, so the reference starts at that frame too.
    static_assert(kDetBlock == EngineHost::kChunk && EngineHost::kFadeOutSeconds * 48000 <= kDetBlock, "one block");
    const std::uint64_t swapFrame = a.swapFrame[static_cast<size_t>(a.swapCount - 1)] + (a.swapCount > 1 ? kDetBlock : 0);
    CHECK_MSG(finalId == lastId, "the last engine to become live is the newest request");
    const auto scriptStart = static_cast<std::uint64_t>(a.scriptStart.load());
    Stereo reference, control;
    CHECK(detReference(presets[p], deterministic, 0, swapFrame, scriptStart, reference));
    const bool equal = sameAudio(a.script, reference);
    ++result.compared;
    if (equal) ++result.equal;
    bool sensitive = false;
    if (deterministic) {
      CHECK(detReference(presets[p], true, 1, swapFrame, scriptStart, control));
      sensitive = !sameAudio(control, reference);
      if (sensitive) ++result.seedSensitive;
      CHECK_MSG(equal, "deterministic: instance render equals the single-instance render");
    }
    else if (!equal) {
      ++result.controlDiffered;
    }
    CHECK(allFinite(a.script) && rms(a.script, 0, a.script.l.size()) > 1e-4);
    std::printf("multidet round %d (%s): host %d requests=%zu final=%s swaps=%d plays-from-frame=%llu script-at-frame=%llu "
                "single-instance-equal=%s seed-sensitive=%s rms=%.4f\n",
                round, deterministic ? "deterministic" : "NOT deterministic, negative control", h, map.size(),
                names[p].c_str(), a.swapCount, (unsigned long long)swapFrame, (unsigned long long)scriptStart,
                equal ? "yes" : "NO", deterministic ? (sensitive ? "yes" : "no") : "n/a", rms(a.script, 0, a.script.l.size()));
  }
  hosts.clear();
  CHECK(destroyedOnAudio == 0);
  std::printf("multidet round %d: distractor builds (non-deterministic, other threads) %d, audio-thread allocations %llu "
              "frees %llu (%s), engines destroyed on an audio thread %llu\n",
              round, distractorBuilds.load(), (unsigned long long)(allocAfter.allocations - allocBefore.allocations),
              (unsigned long long)(allocAfter.frees - allocBefore.frees), vcompat_alloc::mode(),
              (unsigned long long)destroyedOnAudio.load());
  return result;
}

void testMultiDeterministic(int rounds, int requestsPerLoader, bool small) {
  std::vector<std::string> names = {"random_phase.vital", "init.vital", "osc_basic.vital"};
  if (!small)
    for (const char* n : {"mod_matrix.vital", "fx_chain.vital", "wavetable_custom.vital", "filter_model_2.vital"})
      names.push_back(n);
  std::vector<std::vector<std::uint8_t>> presets;
  for (const auto& n : names) presets.push_back(fixture(n));
  DetRoundResult total;
  for (int round = 0; round < rounds; ++round) {
    const auto r = detRound(round, true, requestsPerLoader, names, presets);
    total.compared += r.compared;
    total.equal += r.equal;
    total.seedSensitive += r.seedSensitive;
  }
  // Negative control: without deterministic seeds the same procedure must find a difference
  // (only seed-sensitive presets, so a difference is expected on every host).
  const std::vector<std::string> negNames = {"random_phase.vital", "init.vital"};
  const std::vector<std::vector<std::uint8_t>> negPresets = {fixture(negNames[0]), fixture(negNames[1])};
  const auto neg = detRound(rounds, false, std::max(2, requestsPerLoader / 2), negNames, negPresets);
  std::printf("multidet: deterministic rounds %d, instances compared %d, equal to single-instance render %d, "
              "seed-sensitive (seed base 1 differs) %d; negative control without deterministic seeds: %d of %d differ\n",
              rounds, total.compared, total.equal, total.seedSensitive, neg.controlDiffered, neg.compared);
  CHECK(total.compared == 4 * rounds);
  CHECK(total.equal == total.compared);
  CHECK_MSG(total.seedSensitive > 0, "at least one compared preset depends on the seed");
  CHECK_MSG(neg.controlDiffered > 0, "negative control: non-deterministic instances differ from a single-instance render");
}

// ---------------------------------------------------------------------- denorm
// T-DENORM (handoff 5.1, x86): a long reverb/delay tail decaying into silence for 30 s;
// per-block render time; FP control register read before and after process().
// Pass rule (spec): per-block time in the last 10 s <= 1.5 x the median of the first 2 s; host FP
// control register unchanged after process(); FZ set during processing.
//
// Measurement. The time is the audio thread's CPU time per process() call
// (CLOCK_THREAD_CPUTIME_ID); wall time is reported too. The 30 s tail is rendered three times,
// each by a fresh host with deterministic seeds, so the three renders process the same signal
// (checked: bit-identical output). The per-block time used for the rule is the minimum over the
// three renders of the same block. A denormal slowdown depends on the signal and would appear at
// the same blocks in every render; interference from the machine (timer interrupts, other
// virtual machines on the host, frequency changes) appears at different times in each render
// and is removed by the minimum. The first render's own statistics are printed as well.
// Statistic required: the median and the 90th percentile of the last 10 s of the per-block
// minimum must each be <= 1.5 x the median of the first 2 s. The maximum and the number of
// blocks above the limit (the literal every-block reading) are reported, not required.
//
// Changes after seeing results, recorded as the handoff's evidence rules require:
// 1. Percentile: the rule written before the first run used the 99th percentile. The first runs
//    (2026-12-21, GCC, this VM: kernel CONFIG_HZ=250) showed one block in about 35 hit by the
//    4 ms timer interrupt (~50 us charged to the thread), which put the 99th percentile on
//    interrupt-hit blocks in both windows (first 2 s: p99 = 1.69 x its own median) while
//    per-second medians stayed flat. Now: 90th percentile.
// 2. Single render -> per-block minimum of three renders: the UBSan suite on 0458498 failed
//    (p90 = 1.804 x) with per-second medians varying from 228 to 441 us inside one render,
//    including at 3-4 s where the output is still at -209 dBFS (far above the denormal range),
//    while the same build had passed on 4f1cc0b. Log kept:
//    docs/evidence/p6/ctest_build-ubsan-0458498-denorm-failure.log.
//
// No negative control (denormals not flushed) is possible: upstream SoundEngine::process calls
// FloatVectorOperations::disableDenormalisedNumberSupport() itself (sound_engine.cpp:250).
std::vector<std::pair<std::string, double>> gDenormOverrides;
std::string gDenormDump;

#if VTEST_HAVE_FP_REGISTER
double threadCpuSeconds() {
  timespec ts{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
  return double(ts.tv_sec) + double(ts.tv_nsec) * 1e-9;
}

double percentile(std::vector<double> v, double q) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  const size_t i = std::min(v.size() - 1, static_cast<size_t>(q * double(v.size() - 1) + 0.5));
  return v[i];
}

struct TailRun {
  std::vector<double> cpu, wall, rmsPerSecond;
  Stereo out;
  std::uint64_t registerChanged = 0, ftzMissing = 0, nonFinite = 0;
  std::uint64_t observed = 0, changedBits = 0, changedBefore = 0, changedAfter = 0;
};

constexpr int kDenormBlock = 128;
constexpr double kDenormRate = 48000;
constexpr int kDenormBlocksPerSecond = static_cast<int>(kDenormRate / kDenormBlock);  // 375
constexpr int kDenormTailBlocks = 30 * kDenormBlocksPerSecond;
// Default; host already has flush-to-zero (x86 FTZ+DAZ, AArch64 FZ).
constexpr std::uint64_t kDenormHostStates[2] = {vtest::kFpDefault, vtest::kFpDefault | vtest::kFpFlushBits};

TailRun renderTail() {
  TailRun run;
  EngineHost::Options options;
  options.deterministicSeeds = true;  // the three renders must process the same signal
  EngineHost host(options);
  CHECK(host.prepare(kDenormRate, kDenormBlock));
  CHECK(loadAndWait(host, fixture("fx_chain.vital")));
  // fx_chain has every effect on (chorus, delay, distortion, EQ, filter, flanger, phaser,
  // reverb). The compressor (upward compression, +16 dB band gains) is switched off so the tail
  // can decay; reverb decay 2^-1 s and delay feedback 0.2 take the output from about -56 dBFS to
  // below -650 dBFS within 16 s (near the smallest normal float, -758 dBFS), so the last 10 s are
  // where denormals would occur if they were not flushed. (Chosen from runs with 2^1 s / 0.6,
  // 2^0 s / 0.3 and 2^-2 s / 0.1, whose tails stayed above -640 dBFS or behaved the same.)
  const std::pair<const char*, double> controls[] = {{"compressor_on", 0.0}, {"reverb_decay_time", -1.0},
                                                     {"reverb_dry_wet", 0.5}, {"delay_feedback", 0.2},
                                                     {"env_1_release", 0.3}};
  for (const auto& c : controls) {
    const int index = EngineHost::controlIndex(c.first);
    CHECK_MSG(index >= 0, c.first);
    if (index >= 0) CHECK(host.setControl(index, c.second) == vcompat::ControlStatus::Queued);
  }
  for (const auto& o : gDenormOverrides) {  // exploration only: NAME=VALUE arguments
    const int index = EngineHost::controlIndex(o.first);
    CHECK_MSG(index >= 0 && host.setControl(index, o.second) == vcompat::ControlStatus::Queued, o.first.c_str());
  }
  Stereo buf;
  buf.resize(kDenormBlock);
  float* ptrs[2] = {buf.l.data(), buf.r.data()};
  auto block = [&](const std::vector<MidiEvent>& ev) {
    host.process(ptrs, kDenormBlock, ev.data(), static_cast<int>(ev.size()));
  };
  // 0.5 s chord, then note-off; timing starts 0.5 s after the note-off (voices released).
  std::vector<MidiEvent> on, off, none;
  for (std::uint8_t n : {48, 51, 55, 58, 62}) {
    on.push_back(makeMidiEvent(0, 0x90, n, 110));
    off.push_back(makeMidiEvent(0, 0x80, n, 64));
  }
  block(on);
  for (int b = 1; b < kDenormBlocksPerSecond / 2; ++b) block(none);
  block(off);
  for (int b = 1; b < kDenormBlocksPerSecond / 2; ++b) block(none);

  run.cpu.assign(kDenormTailBlocks, 0.0);
  run.wall.assign(kDenormTailBlocks, 0.0);
  run.rmsPerSecond.assign(30, 0.0);
  run.out.resize(static_cast<size_t>(kDenormTailBlocks) * kDenormBlock);
  const std::uint64_t original = vtest::readFpRegister();
  for (int b = 0; b < kDenormTailBlocks; ++b) {
    const std::uint64_t hostState = kDenormHostStates[(b / kDenormBlocksPerSecond) % 2];  // alternate every second
    vtest::writeFpRegister(hostState);
    const auto w0 = Clock::now();
    double c0 = threadCpuSeconds();
    // Read the register right next to process(): the timing arithmetic above and below sets the
    // (sticky) inexact flag itself. The empty asm takes c0 as an operand, so its arithmetic is
    // finished before the read: without it Clang 18 placed the read between the multiply and the
    // add of threadCpuSeconds(), and an inexact add after the read was then (correctly) preserved
    // by process() and seen as a change (CI push run 50937147386; docs/UB_REPORT.md F42).
    // (AArch64 FPCR has no exception flags; the barrier is kept for the same ordering.)
    VTEST_FP_VALUE_BARRIER(c0);
    const std::uint64_t before = vtest::readFpRegister();
    host.process(ptrs, kDenormBlock, nullptr, 0);
    const std::uint64_t after = vtest::readFpRegister();
    const double c1 = threadCpuSeconds();
    const auto w1 = Clock::now();
    if (after != before) {
      ++run.registerChanged;
      run.changedBits |= after ^ before;
      run.changedBefore = before;
      run.changedAfter = after;
    }
    const std::uint64_t observed = host.stats().observedFpRegisterInProcess;
    if ((observed & vtest::kFpFlushBits) != vtest::kFpFlushBits) ++run.ftzMissing;
    run.observed = observed;
    run.cpu[static_cast<size_t>(b)] = c1 - c0;
    run.wall[static_cast<size_t>(b)] = std::chrono::duration<double>(w1 - w0).count();
    const size_t at = static_cast<size_t>(b) * kDenormBlock;
    for (int i = 0; i < kDenormBlock; ++i) {
      const float l = buf.l[static_cast<size_t>(i)], r = buf.r[static_cast<size_t>(i)];
      if (!std::isfinite(l) || !std::isfinite(r)) ++run.nonFinite;
      run.out.l[at + static_cast<size_t>(i)] = l;
      run.out.r[at + static_cast<size_t>(i)] = r;
      run.rmsPerSecond[static_cast<size_t>(b / kDenormBlocksPerSecond)] += double(l) * l + double(r) * r;
    }
  }
  vtest::writeFpRegister(original);
  return run;
}

struct WindowStats {
  double base, lastMedian, lastP90, lastP99, lastMax, firstP90, firstP99, firstMax;
  size_t aboveFirst, aboveLast;
};

WindowStats windowStats(const std::vector<double>& t) {
  const std::vector<double> first(t.begin(), t.begin() + 2 * kDenormBlocksPerSecond);
  const std::vector<double> last(t.end() - 10 * kDenormBlocksPerSecond, t.end());
  WindowStats w{};
  w.base = percentile(first, 0.5);
  w.lastMedian = percentile(last, 0.5);
  w.lastP90 = percentile(last, 0.90);
  w.lastP99 = percentile(last, 0.99);
  w.lastMax = percentile(last, 1.0);
  w.firstP90 = percentile(first, 0.90);
  w.firstP99 = percentile(first, 0.99);
  w.firstMax = percentile(first, 1.0);
  for (double v : first) w.aboveFirst += v > 1.5 * w.base;
  for (double v : last) w.aboveLast += v > 1.5 * w.base;
  return w;
}

void printWindowStats(const char* label, const WindowStats& w) {
  std::printf("T-DENORM %s: first 2 s median %.2f us; last 10 s median %.2f us (%.3fx), p90 %.2f us (%.3fx), "
              "p99 %.2f us (%.3fx), max %.2f us (%.3fx); limit 1.5x = %.2f us\n",
              label, w.base * 1e6, w.lastMedian * 1e6, w.lastMedian / w.base, w.lastP90 * 1e6, w.lastP90 / w.base,
              w.lastP99 * 1e6, w.lastP99 / w.base, w.lastMax * 1e6, w.lastMax / w.base, 1.5 * w.base * 1e6);
  std::printf("T-DENORM %s: first 2 s p90 %.2f us, p99 %.2f us, max %.2f us; blocks above the limit: first 2 s %zu of %d "
              "(%.1f%%), last 10 s %zu of %d (%.1f%%)\n",
              label, w.firstP90 * 1e6, w.firstP99 * 1e6, w.firstMax * 1e6, w.aboveFirst, 2 * kDenormBlocksPerSecond,
              100.0 * double(w.aboveFirst) / (2.0 * kDenormBlocksPerSecond), w.aboveLast, 10 * kDenormBlocksPerSecond,
              100.0 * double(w.aboveLast) / (10.0 * kDenormBlocksPerSecond));
}

void printPerSecond(const char* label, const std::vector<double>& t) {
  std::printf("T-DENORM %s: per-second median CPU time (us):", label);
  for (int sec = 0; sec < 30; ++sec)
    std::printf(" %.0f", percentile(std::vector<double>(t.begin() + sec * kDenormBlocksPerSecond,
                                                         t.begin() + (sec + 1) * kDenormBlocksPerSecond), 0.5) * 1e6);
  std::printf("\n");
}
#endif

int testDenorm() {
#if VTEST_HAVE_FP_REGISTER
  constexpr int kRenders = 3;
  std::vector<TailRun> runs;
  for (int r = 0; r < kRenders; ++r) runs.push_back(renderTail());
  std::vector<double> minCpu(kDenormTailBlocks), minWall(kDenormTailBlocks);
  for (int b = 0; b < kDenormTailBlocks; ++b) {
    minCpu[static_cast<size_t>(b)] = runs[0].cpu[static_cast<size_t>(b)];
    minWall[static_cast<size_t>(b)] = runs[0].wall[static_cast<size_t>(b)];
    for (const auto& run : runs) {
      minCpu[static_cast<size_t>(b)] = std::min(minCpu[static_cast<size_t>(b)], run.cpu[static_cast<size_t>(b)]);
      minWall[static_cast<size_t>(b)] = std::min(minWall[static_cast<size_t>(b)], run.wall[static_cast<size_t>(b)]);
    }
  }
  if (!gDenormDump.empty()) {
    std::FILE* f = std::fopen(gDenormDump.c_str(), "w");
    if (f) {
      for (int b = 0; b < kDenormTailBlocks; ++b) {
        std::fprintf(f, "%d", b);
        for (const auto& run : runs) std::fprintf(f, " %.9f", run.cpu[static_cast<size_t>(b)]);
        std::fprintf(f, "\n");
      }
      std::fclose(f);
    }
  }
  bool identical = true;
  std::uint64_t registerChanged = 0, ftzMissing = 0, nonFinite = 0;
  std::uint64_t changedBits = 0, changedBefore = 0, changedAfter = 0;
  for (const auto& run : runs) {
    identical = identical && sameAudio(run.out, runs[0].out);
    registerChanged += run.registerChanged;
    changedBits |= run.changedBits;
    if (run.registerChanged) {
      changedBefore = run.changedBefore;
      changedAfter = run.changedAfter;
    }
    ftzMissing += run.ftzMissing;
    nonFinite += run.nonFinite;
  }
  std::printf("T-DENORM: fx_chain tail, 30 s = %d blocks of %d at %.0f Hz, rendered %d times by fresh hosts "
              "(deterministic seeds); outputs bit-identical: %s\n",
              kDenormTailBlocks, kDenormBlock, kDenormRate, kRenders, identical ? "yes" : "NO");
  const WindowStats w = windowStats(minCpu);
  printWindowStats("per-block minimum of 3 renders (rule)", w);
  printPerSecond("per-block minimum", minCpu);
  for (int r = 0; r < kRenders; ++r) {
    const std::string label = "render " + std::to_string(r + 1) + " alone (reported)";
    const WindowStats single = windowStats(runs[static_cast<size_t>(r)].cpu);
    std::printf("T-DENORM %s: last 10 s median %.3fx, p90 %.3fx, p99 %.3fx of its first-2-s median %.2f us\n",
                label.c_str(), single.lastMedian / single.base, single.lastP90 / single.base, single.lastP99 / single.base,
                single.base * 1e6);
  }
  printPerSecond("render 1 alone", runs[0].cpu);
  {
    const std::vector<double> firstWall(minWall.begin(), minWall.begin() + 2 * kDenormBlocksPerSecond);
    const std::vector<double> lastWall(minWall.end() - 10 * kDenormBlocksPerSecond, minWall.end());
    std::printf("T-DENORM: wall time (per-block minimum): first 2 s median %.2f us; last 10 s median %.2f us, p90 %.2f us, "
                "p99 %.2f us, max %.2f us\n",
                percentile(firstWall, 0.5) * 1e6, percentile(lastWall, 0.5) * 1e6, percentile(lastWall, 0.9) * 1e6,
                percentile(lastWall, 0.99) * 1e6, percentile(lastWall, 1.0) * 1e6);
  }
  std::printf("T-DENORM: output RMS per second of the tail (dBFS):");
  for (int sec = 0; sec < 30; ++sec) {
    const double v = std::sqrt(runs[0].rmsPerSecond[static_cast<size_t>(sec)] / (2.0 * kDenormBlock * kDenormBlocksPerSecond));
    if (v > 0) std::printf(" %d:%.1f", sec, 20 * std::log10(v));
    else std::printf(" %d:silent", sec);
  }
  std::printf("\nT-DENORM: FP register (%s): changed by process() in %llu of %d blocks (host states 0x%04llX and 0x%04llX); "
              "flush bits 0x%llX missing inside process() in %llu blocks; observed in process 0x%04llX\n",
              VTEST_FP_REGISTER_NAME, (unsigned long long)registerChanged, kRenders * kDenormTailBlocks,
              (unsigned long long)kDenormHostStates[0], (unsigned long long)kDenormHostStates[1],
              (unsigned long long)vtest::kFpFlushBits, (unsigned long long)ftzMissing, (unsigned long long)runs[0].observed);
  if (registerChanged)
    std::printf("T-DENORM: FP register differences: bits 0x%04llX (last change: before 0x%04llX, after 0x%04llX)\n",
                (unsigned long long)changedBits, (unsigned long long)changedBefore, (unsigned long long)changedAfter);
  CHECK(nonFinite == 0);
  CHECK_MSG(identical, "the three tail renders are bit-identical (same signal measured)");
  CHECK_MSG(registerChanged == 0, "host FP control register unchanged after process()");
  CHECK_MSG(ftzMissing == 0, "flush-to-zero (x86 FTZ+DAZ, AArch64 FZ) set during processing");
  CHECK_MSG(w.lastMedian <= 1.5 * w.base, "median block time in the last 10 s <= 1.5 x median of the first 2 s");
  CHECK_MSG(w.lastP90 <= 1.5 * w.base, "90th percentile block time in the last 10 s <= 1.5 x median of the first 2 s");
  return 0;
#else
  std::printf("T-DENORM needs MXCSR (x86-64) or FPCR (AArch64) access; not run on this architecture\n");
  return 77;
#endif
}

// --------------------------------------------------------------------- loaders
// T-TSAN "concurrent wavetable rendering from two loader threads": two threads each
// read and build the wavetable fixtures repeatedly (readPreset runs concurrently;
// buildEngine serializes on the process-wide builder lock, handoff R2 mitigation 1)
// and compare each built engine's full state, including every wavetable frame hash,
// with a single-threaded reference built first.
void testLoaders(int rounds) {
  const std::vector<std::string> names = {"wavetable_custom.vital", "wavetable_filesource.vital",
                                          "wavetable_modifiers.vital", "osc_basic.vital"};
  std::vector<std::vector<std::uint8_t>> bytes;
  std::vector<std::string> reference;
  for (const auto& n : names) {
    bytes.push_back(fixture(n));
    vcompat::ImportReport report;
    auto doc = vcompat::readPreset(bytes.back().data(), bytes.back().size(), report);
    CHECK(doc != nullptr);
    auto engine = doc ? vcompat::buildEngine(*doc, report) : nullptr;
    CHECK(engine != nullptr);
    reference.push_back(engine ? vcompat::dumpEngineState(*engine, true) : std::string());
  }
  std::atomic<int> mismatches{0}, builds{0};
  auto worker = [&](unsigned seed) {
    std::mt19937 rng(seed);
    for (int r = 0; r < rounds; ++r) {
      const size_t i = rng() % names.size();
      vcompat::ImportReport report;
      auto doc = vcompat::readPreset(bytes[i].data(), bytes[i].size(), report);
      auto engine = doc ? vcompat::buildEngine(*doc, report) : nullptr;
      if (!engine || vcompat::dumpEngineState(*engine, true) != reference[i]) ++mismatches;
      ++builds;
    }
  };
  std::thread a(worker, 11u), b(worker, 22u);
  a.join();
  b.join();
  std::printf("loaders: 2 threads x %d builds, %d mismatching states\n", rounds, mismatches.load());
  CHECK(builds == 2 * rounds);
  CHECK(mismatches == 0);
}

// ----------------------------------------------------------------------- alloc
void testAlloc(const std::string& only) {
  const auto& controls = vcompat::engineControls();
  std::vector<int> numeric;
  for (size_t i = 0; i < controls.size(); ++i)
    if (!EngineHost::isStructuralControl(controls[i].name)) numeric.push_back(static_cast<int>(i));
  const int rate = 48000, block = 256;
  int failures = 0;
  for (const auto& name : validFixtures()) {
    if (!only.empty() && name != only) continue;
    EngineHost host;
    CHECK(host.prepare(rate, block));
    CHECK(loadAndWait(host, fixture(name)));
    std::vector<float> l(block), r(block);
    float* ptrs[2] = {l.data(), r.data()};
    std::mt19937 rng(42);
    auto processBlock = [&](const std::vector<MidiEvent>& ev) {
      vcompat_alloc::AudioScope scope;
      host.process(ptrs, block, ev.data(), static_cast<int>(ev.size()));
    };
    std::uint64_t nonFinite = 0;
    auto checkFinite = [&] {
      for (int i = 0; i < block; ++i) nonFinite += !std::isfinite(l[size_t(i)]) || !std::isfinite(r[size_t(i)]);
    };
    // Warm-up: 1 s with a note and a chord.
    const auto w0 = vcompat_alloc::snapshot();
    const int warmBlocks = rate / block + 1;
    for (int b = 0; b < warmBlocks; ++b) {
      std::vector<MidiEvent> ev;
      if (b == 0) ev = {makeMidiEvent(0, 0x90, 60, 100)};
      if (b == warmBlocks / 2) ev = {makeMidiEvent(0, 0x80, 60, 0), makeMidiEvent(1, 0x90, 48, 90), makeMidiEvent(1, 0x90, 52, 90)};
      if (b == warmBlocks - 1) ev = {makeMidiEvent(0, 0x80, 48, 0), makeMidiEvent(0, 0x80, 52, 0)};
      processBlock(ev);
      checkFinite();
    }
    const auto w1 = vcompat_alloc::snapshot();
    // Measured: 10 s of MIDI and numeric control changes.
    const int measuredBlocks = 10 * rate / block;
    std::vector<MidiEvent> ev;
    ev.reserve(64);
    std::uint64_t controlChanges = 0, controlRefused = 0;
    for (int b = 0; b < measuredBlocks; ++b) {
      ev.clear();
      const int phase = b % 188;  // ~1 s cycle
      if (phase == 0)
        for (int k = 0; k < 16; ++k) ev.push_back(makeMidiEvent(k * 3, 0x90, static_cast<std::uint8_t>(36 + 3 * k), static_cast<std::uint8_t>(60 + k)));
      if (phase == 30) ev.push_back(makeMidiEvent(10, 0xb0, 64, 127));
      if (phase == 40)
        for (int k = 0; k < 16; ++k) ev.push_back(makeMidiEvent(k, 0x80, static_cast<std::uint8_t>(36 + 3 * k), 40));
      if (phase == 60) ev.push_back(makeMidiEvent(0, 0xb0, 64, 0));
      if (phase == 70) { ev.push_back(makeMidiEvent(0, 0x90, 72, 110)); ev.push_back(makeMidiEvent(5, 0xb0, 66, 127)); }
      if (phase == 90) { ev.push_back(makeMidiEvent(0, 0x80, 72, 0)); ev.push_back(makeMidiEvent(9, 0xb0, 66, 0)); }
      if (phase % 4 == 1) ev.push_back(makeMidiEvent(phase % block, 0xe0, static_cast<std::uint8_t>(rng() & 127), static_cast<std::uint8_t>(rng() & 127)));
      if (phase % 5 == 2) ev.push_back(makeMidiEvent(17, 0xb0, 1, static_cast<std::uint8_t>(rng() & 127)));
      if (phase % 6 == 3) { ev.push_back(makeMidiEvent(20, 0xd0, static_cast<std::uint8_t>(rng() & 127), 0)); ev.push_back(makeMidiEvent(21, 0xb0, 0x66, static_cast<std::uint8_t>(rng() & 127))); }
      if (phase % 7 == 4 && phase < 40) ev.push_back(makeMidiEvent(30, 0xa0, static_cast<std::uint8_t>(36 + 3 * (rng() % 16)), static_cast<std::uint8_t>(rng() & 127)));
      if (phase % 8 == 5) ev.push_back(makeMidiEvent(40, 0xb0, 74, static_cast<std::uint8_t>(rng() & 127)));
      if (phase == 120) { ev.push_back(makeMidiEvent(0, 0x90, 50, 100)); ev.push_back(makeMidiEvent(100, 0xb0, 123, 0)); }
      if (phase == 150 && b > 188 * 8) ev.push_back(makeMidiEvent(0, 0xb0, 120, 0));
      std::sort(ev.begin(), ev.end(), [](const MidiEvent& a, const MidiEvent& c) { return a.sampleOffset < c.sampleOffset; });
      // Numeric control changes through the queue (producer side may allocate; it is
      // not the audio thread). Random control, random in-range value.
      for (int c = 0; c < 2; ++c) {
        const int index = numeric[rng() % numeric.size()];
        const auto& spec = controls[static_cast<size_t>(index)];
        double value = spec.min + (spec.max - spec.min) * (double(rng()) / double(rng.max()));
        if (spec.indexed) value = std::round(value);
        if (host.setControl(index, value) == vcompat::ControlStatus::Queued) ++controlChanges;
        else ++controlRefused;
      }
      processBlock(ev);
      checkFinite();
    }
    const auto w2 = vcompat_alloc::snapshot();
    const auto st = host.stats();
    const auto measuredAllocs = w2.allocations - w1.allocations, measuredFrees = w2.frees - w1.frees;
    std::printf("alloc %-28s warm-up allocs=%llu frees=%llu bytes=%llu | measured allocs=%llu frees=%llu | "
                "controls applied=%llu refused=%llu | notes on=%llu | nonfinite=%llu\n",
                name.c_str(), (unsigned long long)(w1.allocations - w0.allocations),
                (unsigned long long)(w1.frees - w0.frees), (unsigned long long)(w1.bytes - w0.bytes),
                (unsigned long long)measuredAllocs, (unsigned long long)measuredFrees,
                (unsigned long long)st.controlChangesApplied, (unsigned long long)controlRefused,
                (unsigned long long)st.midiNoteOn, (unsigned long long)nonFinite);
    ALLOC_CHECK(measuredAllocs == 0 && measuredFrees == 0, (name + ": allocations/frees in process after warm-up").c_str());
    // Stricter than the handoff rule: since patch 0007 the warm-up (including the
    // engine's first block) is allocation-free as well.
    ALLOC_CHECK(w1.allocations == w0.allocations && w1.frees == w0.frees, (name + ": allocations/frees during warm-up").c_str());
    CHECK(controlChanges > 0);
    if (measuredAllocs || measuredFrees) ++failures;
  }
  std::printf("alloc: counting mode %s; fixtures with measured allocations: %d\n", vcompat_alloc::mode(), failures);
}

// ----------------------------------------------------------------------- cycles
// osc_basic with the given modulations (source, destination), made here from the fixture.
std::vector<std::uint8_t> withModulations(const std::vector<Route>& routes, const std::vector<std::pair<std::string, double>>& extra) {
  namespace json = vcompat::json;
  const auto bytes = fixture("osc_basic.vital");
  json::Value root;
  json::ParseError error;
  if (!json::parse(reinterpret_cast<const char*>(bytes.data()), bytes.size(), root, error)) return {};
  auto* settings = root.find("settings");
  auto list = json::Value::array();
  for (size_t i = 0; i < 64; ++i) {
    auto one = json::Value::object();
    one.set("destination", json::Value::string(i < routes.size() ? routes[i].second : ""));
    one.set("source", json::Value::string(i < routes.size() ? routes[i].first : ""));
    list.push(one);
    if (i < routes.size()) settings->set("modulation_" + std::to_string(i + 1) + "_amount", json::Value::number(0.1));
  }
  settings->set("modulations", list);
  settings->set("polyphony", json::Value::number(32));
  for (const auto& one : extra) settings->set(one.first, json::Value::number(one.second));
  const auto text = json::writeCanonical(root);
  return std::vector<std::uint8_t>(text.begin(), text.end());
}

void testCycles() {
  std::vector<std::vector<Route>> sounds;
  for (const char* source : {"lfo_1", "random_1", "note", "env_2"})
    for (const char* destination : {"voice_transpose", "voice_tune", "portamento_time", "portamento_slope", "pitch_bend_range"})
      sounds.push_back({{source, destination}});
  sounds.push_back({{"lfo_1", "osc_1_tune"}});
  sounds.push_back({{"lfo_1", "osc_1_level"}, {"lfo_2", "modulation_1_amount"}});
  sounds.push_back({{"lfo_1", "modulation_2_amount"}, {"lfo_2", "modulation_1_amount"}});
  sounds.push_back({{"lfo_1", "modulation_2_power"}, {"lfo_2", "modulation_1_power"}});
  sounds.push_back({{"lfo_1", "lfo_2_frequency"}, {"lfo_2", "lfo_1_frequency"}});
  sounds.push_back({{"lfo_1", "voice_tune"}, {"random_1", "voice_transpose"}, {"lfo_2", "modulation_4_amount"}, {"lfo_3", "modulation_3_amount"}});
  const int block = 128;
  for (const auto& sound : sounds) {
    std::string name;
    for (const auto& route : sound) name += (name.empty() ? "" : ", ") + route.first + " to " + route.second;
    EngineHost host;
    CHECK(host.prepare(48000, block));
    CHECK_MSG(loadAndWait(host, withModulations(sound)), name.c_str());
    Stereo out;
    out.resize(size_t(block) * 80);
    const auto before = vcompat_alloc::snapshot();
    // A few silent blocks, then one more note every second block until 33 keys are held.
    for (int b = 0; b < 80; ++b) {
      std::vector<MidiEvent> events;
      if (b >= 4 && b % 2 == 0 && (b - 4) / 2 < 33) events = {makeMidiEvent(b, 0x90, std::uint8_t(36 + (b - 4) / 2), 90)};
      run(host, out, size_t(b) * block, block, events);
    }
    const auto after = vcompat_alloc::snapshot();
    std::printf("cycles %-110s allocs=%llu frees=%llu\n", name.c_str(), (unsigned long long)(after.allocations - before.allocations),
                (unsigned long long)(after.frees - before.frees));
    ALLOC_CHECK(after.allocations == before.allocations && after.frees == before.frees, (name + ": allocations/frees in process").c_str());
    CHECK_MSG(allFinite(out), name.c_str());
    CHECK_MSG(rms(out, out.l.size() / 2, out.l.size()) > 1e-4, name.c_str());
  }
}

} // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: test_engine_host MODE FIXTURE_DIR [args]\n");
    return 2;
  }
  const std::string mode = argv[1];
  gFixtures = argv[2];
  std::printf("counting allocator: %s\n", vcompat_alloc::mode());
  if (mode == "lifecycle") testLifecycle();
  else if (mode == "timing") testTiming();
  else if (mode == "crossfade") testCrossfade();
  else if (mode == "changeover") testChangeover();
  else if (mode == "changenotes") testChangeNotes();
  else if (mode == "retire") testRetire();
  else if (mode == "saturation") testSaturation();
  else if (mode == "rapid") {
    bool coalesce = false, small = false;
    for (int i = 4; i < argc; ++i) {
      const std::string flag = argv[i];
      if (flag == "coalesce") coalesce = true;
      else if (flag == "small") small = true;
      else {
        std::printf("unknown rapid flag %s\n", flag.c_str());
        return 2;
      }
    }
    testRapid(argc > 3 ? std::atoi(argv[3]) : 100, coalesce, small);
  }
  else if (mode == "multi") {
    const int hosts = argc > 3 ? std::atoi(argv[3]) : 4;
    const int perLoader = argc > 4 ? std::atoi(argv[4]) : 25;
    bool small = false, coalesce = true;
    for (int i = 5; i < argc; ++i) {
      const std::string flag = argv[i];
      if (flag == "small") small = true;
      else if (flag == "all") coalesce = false;  // build every request
      else {
        std::printf("unknown multi flag %s\n", flag.c_str());
        return 2;
      }
    }
    testMulti(hosts, perLoader, small, coalesce);
  }
  else if (mode == "multidet") {
    bool small = false;
    for (int i = 5; i < argc; ++i) {
      const std::string flag = argv[i];
      if (flag == "small") small = true;
      else {
        std::printf("unknown multidet flag %s\n", flag.c_str());
        return 2;
      }
    }
    testMultiDeterministic(argc > 3 ? std::atoi(argv[3]) : 3, argc > 4 ? std::atoi(argv[4]) : 6, small);
  }
  else if (mode == "denorm") {
    for (int i = 3; i < argc; ++i) {  // exploration only: NAME=VALUE control overrides, dump=FILE
      const std::string arg = argv[i];
      const auto eq = arg.find('=');
      if (eq == std::string::npos) { std::printf("bad denorm argument %s\n", arg.c_str()); return 2; }
      if (arg.substr(0, eq) == "dump") gDenormDump = arg.substr(eq + 1);
      else gDenormOverrides.emplace_back(arg.substr(0, eq), std::atof(arg.c_str() + eq + 1));
    }
    if (testDenorm() == 77) return 77;
  }
  else if (mode == "loaders") testLoaders(argc > 3 ? std::atoi(argv[3]) : 8);
  else if (mode == "alloc") {
    if (!vcompat_alloc::available()) {
      std::printf("T-ALLOC cannot run in this build: allocation counting is unavailable (mode none, TSan)\n");
      return 77;  // CTest SKIP_RETURN_CODE: reported as skipped, never as passed
    }
    testAlloc(argc > 3 ? argv[3] : "");
  }
  else if (mode == "cycles") {
    if (!vcompat_alloc::available()) {
      std::printf("cycles cannot run in this build: allocation counting is unavailable (mode none, TSan)\n");
      return 77;
    }
    testCycles();
  }
  else {
    std::printf("unknown mode %s\n", mode.c_str());
    return 2;
  }
  return TEST_SUMMARY(("EngineHost " + mode).c_str());
}
