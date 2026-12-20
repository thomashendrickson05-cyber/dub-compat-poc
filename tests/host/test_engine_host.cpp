// SPDX-License-Identifier: AGPL-3.0-only
// P4 EngineHost tests against the real engine. One executable, one mode per CTest:
//   lifecycle  prepare/process/load/reject/re-prepare, controls, BPM, FP register, variable blocks
//   timing     sample-accurate note onsets (127/128/129 in 300-frame blocks, other layouts)
//   crossfade  10 ms equal-power transition, held-note re-strike, no crossfade for the first engine
//   retire     T-RETIRE: destructor thread and audio epoch for every engine; superseded pending engines
//   saturation bounded retire queue full / control queue full behaviour
//   rapid N [coalesce] [small]   T-RAPID: N load requests while playing ("small": only the two
//                smallest fixtures, as the 1,000-request TSan run specifies)
//   alloc      T-ALLOC: every valid fixture, 1 s warm-up + 10 s measured, zero process allocations
//   multi [HOSTS] [REQUESTS_PER_LOADER] [small] [all]   T-MULTI ("all": build every request) (P5): four hosts, four audio threads,
//                four loader threads requesting at random (deterministic clause is P6)
//   loaders [ROUNDS]   two threads building wavetable presets concurrently, states compared
// Usage: test_engine_host MODE FIXTURE_DIR [args]
#define VCOMPAT_DEFINE_COUNTING_ALLOCATOR
#include "../../tools/common/counting_allocator.h"

#include <algorithm>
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

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

#include "chunk_scheduler.h"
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

    // FP control register: restored after process; FTZ/DAZ set inside (x86).
#if defined(__x86_64__) || defined(_M_X64)
    const unsigned saved = _mm_getcsr();
    for (unsigned mode : {0x1f80u, 0x1f80u | 0x6000u, 0x1f80u | 0x2000u}) {
      _mm_setcsr(mode);
      run(host, out, 0, 300);
      const unsigned after = _mm_getcsr();
      CHECK_MSG(after == mode, "MXCSR not restored");
      _mm_setcsr(saved);
      const auto observed = host.stats().observedFpRegisterInProcess;
      CHECK((observed & 0x8040u) == 0x8040u);  // FZ | DAZ while processing
    }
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
  else if (mode == "loaders") testLoaders(argc > 3 ? std::atoi(argv[3]) : 8);
  else if (mode == "alloc") {
    if (!vcompat_alloc::available()) {
      std::printf("T-ALLOC cannot run in this build: allocation counting is unavailable (mode none, TSan)\n");
      return 77;  // CTest SKIP_RETURN_CODE: reported as skipped, never as passed
    }
    testAlloc(argc > 3 ? argv[3] : "");
  }
  else {
    std::printf("unknown mode %s\n", mode.c_str());
    return 2;
  }
  return TEST_SUMMARY(("EngineHost " + mode).c_str());
}
