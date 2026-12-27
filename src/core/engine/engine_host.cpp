// SPDX-License-Identifier: AGPL-3.0-only
// EngineHost (handoff section 4.10). Design notes: docs/DESIGN.md section 12.
//
// Ownership of a Hosted engine moves strictly one way:
//   builder thread --(pending_ atomic exchange)--> audio thread
//   audio thread  --(retired_ SPSC queue)-------> serviceRetired thread
// or, if superseded in the pending slot, it stays with the builder, which destroys
// it. The audio thread never deletes and never allocates.
#include "engine_internal.h"
#include "vcompat/engine_host.h"
#include "host_checks.h"
#include "catalog.h"
#include "midi_adapter.h"
#include "spsc_queue.h"
#include "chunk_scheduler.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>

namespace vcompat {

namespace {
  struct Hosted {
    std::unique_ptr<BuiltEngine> built;
    vital::SoundEngine* engine = nullptr;
    std::vector<vital::Value*> controls;  // catalog order; nullptr if absent
    std::uint64_t requestId = 0;
    // Written by the audio thread before the hand-off through retired_, read after it.
    bool published = false;
    std::uint64_t retiredAtEpoch = 0;
  };

  struct ControlChange {
    int index = -1;
    float value = 0.0f;
  };

  using Counter = std::atomic<std::uint64_t>;
  inline void bump(Counter& c, std::uint64_t n = 1) { c.fetch_add(n, std::memory_order_relaxed); }
  inline std::uint64_t get(const Counter& c) { return c.load(std::memory_order_relaxed); }
} // namespace

struct EngineHost::Impl {
  explicit Impl(Options o)
      : options(std::move(o)), retired(std::max<std::size_t>(1, options.retireQueueCapacity)),
        controlQueue(std::max<std::size_t>(1, options.controlQueueCapacity)) {
    builder = std::thread([this] { builderLoop(); });
  }

  ~Impl() {
    {
      std::lock_guard<std::mutex> lock(jobsMutex);
      stopping = true;
    }
    jobsCv.notify_all();
    if (builder.joinable()) builder.join();
    destroyAllEngines();
  }

  // ---------------------------------------------------------------- non-audio side
  struct Job {
    std::uint64_t id = 0;
    std::vector<std::uint8_t> bytes;
  };

  Options options;
  std::thread builder;
  std::mutex jobsMutex;
  std::condition_variable jobsCv;
  std::condition_variable idleCv;
  std::deque<Job> jobs;
  bool building = false;
  bool stopping = false;
  std::vector<LoadOutcome> outcomes;    // guarded by jobsMutex
  std::vector<std::uint8_t> lastGoodBytes;  // guarded by jobsMutex
  std::atomic<std::uint64_t> nextRequestId{1};
  std::atomic<bool> prepared{false};
  std::atomic<double> rate{48000.0};
  std::atomic<int> blockLimit{512};
  std::atomic<double> bpm{120.0};
  std::mutex serviceMutex;
  std::vector<Hosted*> deferredRetired;  // guarded by serviceMutex; popped but block not yet complete

  // -------------------------------------------------------- shared (lock-free) state
  std::atomic<Hosted*> pending{nullptr};
  SpscQueue<Hosted*> retired;
  SpscQueue<ControlChange> controlQueue;
  std::atomic<std::uint64_t> audioEpoch{0};
  std::atomic<std::uint64_t> liveRequestId{0};
  std::atomic<bool> crossfading{false};

  // ------------------------------------------------------------- audio-thread only
  Hosted* live = nullptr;
  Hosted* fading = nullptr;
  Hosted* finished = nullptr;  // fade complete, waiting for space in retired
  // A change of engine: the old one fades out for the first fadeOutLength frames, then the
  // new one starts and fades in until fadeLength. Never both in one chunk.
  int fadePos = 0;
  int fadeLength = 1;
  int fadeOutLength = 0;
  int fadeOutLimit = 0;        // with a steady block size the new engine starts at the latest here
  std::vector<float> fadeIn;   // equalPowerTable, 0..fadeLength - fadeOutLength
  std::vector<float> fadeOut;  // fadeOutTable, 0..fadeOutLength
  double seconds = 0.0;
  double sampleTime = 1.0 / 48000.0;
  MidiAdapter<vital::SoundEngine> midi;
  bool replayPending = false;
  bool leaving() const { return fading && fadePos < fadeOutLength; }

  // -------------------------------------------------------------------- statistics
  struct Stats {
    Counter framesProcessed{0}, chunksProcessed{0}, silentFramesNoEngine{0}, eventsWithoutEngine{0},
        swaps{0}, crossfadesCompleted{0}, retirePushes{0}, retireQueueFullBlocks{0},
        swapDeferredBlocks{0}, controlChangesApplied{0}, controlChangesWithoutEngine{0},
        controlChangesUnsupported{0}, eventsOffsetClamped{0}, eventsOutOfOrder{0}, buildsStarted{0},
        buildsPublished{0}, buildsRejected{0}, buildsFailed{0}, requestsSkipped{0},
        pendingSuperseded{0}, destroyedByBuilder{0}, destroyedByService{0}, destroyedAtTeardown{0},
        retireDeferredByEpoch{0}, observedFpRegister{0};
    Counter midi[17] = {};
  } stats;

  // ------------------------------------------------------------------- destruction
  void destroy(Hosted* h, EngineLifetimeEvent::Destroyer who) {
    if (!h) return;
    EngineLifetimeEvent event;
    event.requestId = h->requestId;
    event.destroyer = who;
    event.thread = std::this_thread::get_id();
    event.wasPublished = h->published;
    event.retiredAtEpoch = h->retiredAtEpoch;
    event.epochAtDestruction = audioEpoch.load(std::memory_order_acquire);
    {
      // Destruction is serialized with construction (shared upstream statics).
      std::lock_guard<std::mutex> lock(constructionMutex());
      FpGuard fp;
      delete h;
    }
    switch (who) {
      case EngineLifetimeEvent::Destroyer::Builder: bump(stats.destroyedByBuilder); break;
      case EngineLifetimeEvent::Destroyer::ServiceRetired: bump(stats.destroyedByService); break;
      case EngineLifetimeEvent::Destroyer::HostTeardown: bump(stats.destroyedAtTeardown); break;
    }
    if (options.lifetimeObserver) options.lifetimeObserver(event);
  }

  // Audio must be stopped (destructor, prepare).
  void destroyAllEngines() {
    using D = EngineLifetimeEvent::Destroyer;
    destroy(pending.exchange(nullptr, std::memory_order_acq_rel), D::HostTeardown);
    {
      std::lock_guard<std::mutex> lock(serviceMutex);
      Hosted* h = nullptr;
      while (retired.tryPop(h)) destroy(h, D::HostTeardown);
      for (Hosted* d : deferredRetired) destroy(d, D::HostTeardown);
      deferredRetired.clear();
    }
    destroy(finished, D::HostTeardown);
    destroy(fading, D::HostTeardown);
    destroy(live, D::HostTeardown);
    finished = fading = live = nullptr;
    liveRequestId.store(0, std::memory_order_release);
    crossfading.store(false, std::memory_order_release);
    ControlChange c;
    while (controlQueue.tryPop(c)) {}
  }

  // ----------------------------------------------------------------------- builder
  void builderLoop() {
    for (;;) {
      Job job;
      double buildRate = 48000.0;
      {
        std::unique_lock<std::mutex> lock(jobsMutex);
        jobsCv.wait(lock, [this] { return stopping || !jobs.empty(); });
        if (stopping) return;
        if (options.coalesceQueuedRequests) {
          while (jobs.size() > 1) {
            LoadOutcome skipped;
            skipped.requestId = jobs.front().id;
            skipped.status = LoadStatus::Skipped;
            outcomes.push_back(std::move(skipped));
            bump(stats.requestsSkipped);
            jobs.pop_front();
          }
        }
        job = std::move(jobs.front());
        jobs.pop_front();
        building = true;
        buildRate = rate.load();
      }
      LoadOutcome outcome = build(job, buildRate);
      {
        std::lock_guard<std::mutex> lock(jobsMutex);
        if (outcome.status == LoadStatus::Built) lastGoodBytes = std::move(job.bytes);
        outcomes.push_back(std::move(outcome));
        building = false;
      }
      idleCv.notify_all();
    }
  }

  LoadOutcome build(const Job& job, double buildRate) {
    LoadOutcome outcome;
    outcome.requestId = job.id;
    bump(stats.buildsStarted);
    const auto start = std::chrono::steady_clock::now();
    try {
      auto document = readPreset(job.bytes.data(), job.bytes.size(), outcome.report, options.limits);
      std::unique_ptr<BuiltEngine> built;
      if (document) {
        BuildOptions buildOptions;
        buildOptions.sampleRate = buildRate;
        buildOptions.deterministicSeeds = options.deterministicSeeds;
        buildOptions.seedBase = options.seedBase;
        built = buildEngine(*document, outcome.report, buildOptions);
      }
      if (!built) {
        outcome.status = LoadStatus::Rejected;
        bump(stats.buildsRejected);
      }
      else {
        auto hosted = std::make_unique<Hosted>();
        hosted->requestId = job.id;
        hosted->engine = EngineAccess::get(*built).engine.get();
        hosted->built = std::move(built);
        {
          std::lock_guard<std::mutex> lock(constructionMutex());
          FpGuard fp;
          // Patch 0007: configure the output decimator now (it may resize a buffer)
          // instead of in the engine's first audio block on the audio thread.
          hosted->engine->prepareDecimator();
          vital::control_map map = hosted->engine->getControls();
          const auto& specs = catalog::controls();
          hosted->controls.assign(specs.size(), nullptr);
          for (size_t i = 0; i < specs.size(); ++i) {
            auto it = map.find(specs[i].name);
            if (it != map.end()) hosted->controls[i] = it->second;
          }
        }
        outcome.status = LoadStatus::Built;
        bump(stats.buildsPublished);
        Hosted* old = pending.exchange(hosted.release(), std::memory_order_acq_rel);
        if (old) {
          // Superseded before the audio thread took it: the builder owns it.
          bump(stats.pendingSuperseded);
          destroy(old, EngineLifetimeEvent::Destroyer::Builder);
        }
      }
    }
    catch (const std::exception& e) {
      outcome.status = LoadStatus::Failed;
      outcome.report.add(Severity::Error, "host.build_exception", "", e.what(), "build");
      bump(stats.buildsFailed);
    }
    catch (...) {
      outcome.status = LoadStatus::Failed;
      outcome.report.add(Severity::Error, "host.build_exception", "", "unknown exception", "build");
      bump(stats.buildsFailed);
    }
    outcome.buildSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return outcome;
  }

  // -------------------------------------------------------------------- audio side
  void swapIfReady() {
    if (finished) {
      if (retired.tryPush(finished)) {
        bump(stats.retirePushes);
        finished = nullptr;
      }
      else {
        bump(stats.retireQueueFullBlocks);
      }
    }
    if (fading || finished) {
      if (pending.load(std::memory_order_relaxed)) bump(stats.swapDeferredBlocks);
      return;
    }
    Hosted* next = pending.exchange(nullptr, std::memory_order_acq_rel);
    if (!next) return;
    next->published = true;
    bump(stats.swaps);
    if (live) {
      if (midi.starting()) midi.finishHandover(*live->engine);
      midi.beginHandover(fadeLength);
      fading = live;
      fadePos = 0;
      crossfading.store(true, std::memory_order_relaxed);
    }
    live = next;
    liveRequestId.store(next->requestId, std::memory_order_release);
    replayPending = true;
  }

  void applyControls() {
    ControlChange change;
    while (controlQueue.tryPop(change)) {
      if (!live) {
        bump(stats.controlChangesWithoutEngine);
        continue;
      }
      vital::Value* value = live->controls[static_cast<size_t>(change.index)];
      if (!value) {
        bump(stats.controlChangesUnsupported);
        continue;
      }
      value->set(change.value);
      bump(stats.controlChangesApplied);
    }
  }

  void finishFadeIfDone() {
    if (!fading || fadePos < fadeLength) return;
    // Mark the epoch now: the push happens in this block (or a later retry, which
    // re-marks it), so the engine is freed only after a block has completed.
    fading->retiredAtEpoch = audioEpoch.load(std::memory_order_relaxed);
    bump(stats.crossfadesCompleted);
    crossfading.store(false, std::memory_order_relaxed);
    if (retired.tryPush(fading))
      bump(stats.retirePushes);
    else {
      bump(stats.retireQueueFullBlocks);
      finished = fading;
    }
    fading = nullptr;
  }

  // The engine that renders this chunk and receives its events. Only with a live engine.
  vital::SoundEngine& playing() { return *(leaving() ? fading : live)->engine; }

  void renderChunk(float* left, float* right, int size) {
    if (!live) {
      std::fill(left, left + size, 0.0f);
      std::fill(right, right + size, 0.0f);
      bump(stats.silentFramesNoEngine, static_cast<std::uint64_t>(size));
    }
    else {
      vital::SoundEngine& engine = playing();
      engine.process(size);
      const vital::poly_float* buffer = engine.output(0)->buffer;
      if (!fading) {
        for (int i = 0; i < size; ++i) {
          left[i] = buffer[i][0];
          right[i] = buffer[i][1];
        }
      }
      else if (leaving()) {
        // The last chunk of the fade-out is the one that reaches its length, or after which
        // another one of this size would go past the limit. The fade ends exactly with it.
        const int end = fadePos + size;
        const bool last = end >= fadeOutLength || end + size > fadeOutLimit;
        const float step = last ? static_cast<float>(fadeOutLength - fadePos) / static_cast<float>(size) : 1.0f;
        for (int i = 0; i < size; ++i) {
          const float at = static_cast<float>(fadePos) + step * static_cast<float>(i);
          const int k = std::min(static_cast<int>(at), fadeOutLength - 1);
          const float a = fadeOut[static_cast<size_t>(k)], b = fadeOut[static_cast<size_t>(k + 1)];
          const float gain = a + (at - static_cast<float>(k)) * (b - a);
          left[i] = gain * buffer[i][0];
          right[i] = gain * buffer[i][1];
        }
        fadePos = last ? fadeOutLength : end;
      }
      else {
        const int length = fadeLength - fadeOutLength;
        for (int i = 0; i < size; ++i) {
          const float gain = fadeIn[static_cast<size_t>(std::min(fadePos - fadeOutLength + i, length))];
          left[i] = gain * buffer[i][0];
          right[i] = gain * buffer[i][1];
        }
        fadePos = std::min(fadePos + size, fadeLength);
        finishFadeIfDone();
      }
    }
    seconds += size * sampleTime;
    midi.advance(size);
  }

  void process(float* const* out, int numSamples, const MidiEvent* events, int numEvents) {
    const intptr_t savedFp = FloatVectorOperations::getFpStatusRegister();
    FloatVectorOperations::disableDenormalisedNumberSupport(true);
    stats.observedFpRegister.store(static_cast<std::uint64_t>(FloatVectorOperations::getFpStatusRegister()),
                                   std::memory_order_relaxed);
    if (finished) finished->retiredAtEpoch = audioEpoch.load(std::memory_order_relaxed);
    swapIfReady();
    const float bpmValue = static_cast<float>(bpm.load(std::memory_order_relaxed));
    if (live) live->engine->setBpm(bpmValue);
    if (fading) fading->engine->setBpm(bpmValue);

    float* left = out[0];
    float* right = out[1];
    ChunkEventCounts counts;
    scheduleChunks(numSamples, events, numEvents, kChunk, counts,
      [&](int, int) {
        applyControls();
        if (!live) return;
        playing().correctToTime(seconds);
        if (leaving()) return;
        if (replayPending) {
          midi.replay(*live->engine);
          replayPending = false;
        }
        else if (midi.starting())
          midi.finishHandover(*live->engine);
      },
      [&](const MidiEvent& e, int sampleInChunk) {
        if (live)
          midi.process(playing(), e.data, std::min<int>(e.size, 3), sampleInChunk);
        else
          bump(stats.eventsWithoutEngine);
      },
      [&](int start, int size) { renderChunk(left + start, right + start, size); });
    bump(stats.eventsOffsetClamped, counts.clamped);
    bump(stats.eventsOutOfOrder, counts.outOfOrder);
    bump(stats.chunksProcessed, counts.chunks);
    bump(stats.framesProcessed, static_cast<std::uint64_t>(std::max(numSamples, 0)));
    publishMidiCounters();
    audioEpoch.fetch_add(1, std::memory_order_acq_rel);
    FloatVectorOperations::setFpStatusRegister(savedFp);
  }

  void publishMidiCounters() {
    const MidiCounters& c = midi.counters();
    const std::uint64_t values[17] = {c.noteOn, c.noteOff, c.polyAftertouch, c.channelPressure,
        c.pitchBend, c.modWheel, c.slide, c.sustain, c.sostenuto, c.allNotesOff, c.allSoundsOff,
        c.ignoredProgramChange, c.ignoredBankOrFolderSelect, c.ignoredSoftPedal,
        c.unsupportedController, c.unsupportedSystem, c.malformed};
    for (int i = 0; i < 17; ++i) stats.midi[i].store(values[i], std::memory_order_relaxed);
  }
};

EngineHost::EngineHost() : EngineHost(Options()) {}
EngineHost::EngineHost(Options options) : impl_(std::make_unique<Impl>(std::move(options))) {}
EngineHost::~EngineHost() = default;

bool EngineHost::prepare(double sampleRate, int maxBlock) {
  if (!hostcheck::validPrepare(sampleRate, maxBlock)) return false;
  auto& d = *impl_;
  waitForBuilds();
  d.prepared.store(false, std::memory_order_release);
  d.destroyAllEngines();
  std::vector<std::uint8_t> reload;
  {
    std::lock_guard<std::mutex> lock(d.jobsMutex);
    d.rate.store(sampleRate);
    reload = d.lastGoodBytes;
  }
  d.blockLimit.store(maxBlock);
  d.fadeLength = std::max(1, static_cast<int>(std::lround(kCrossfadeSeconds * sampleRate)));
  // 2.5 ms rounded up to whole chunks: 128 frames at 44.1 and 48 kHz. The new engine can
  // only start with a chunk, so a length in between would only add silence.
  d.fadeOutLimit = d.fadeLength / 2;
  d.fadeOutLength = std::min((static_cast<int>(kFadeOutSeconds * sampleRate) + kChunk - 1) / kChunk * kChunk, d.fadeOutLimit);
  d.fadeOut.assign(static_cast<size_t>(d.fadeOutLength) + 1, 0.0f);
  if (d.fadeOutLength) fadeOutTable(d.fadeOut.data(), d.fadeOutLength);
  d.fadeIn.assign(static_cast<size_t>(d.fadeLength - d.fadeOutLength) + 1, 0.0f);
  equalPowerTable(d.fadeIn.data(), d.fadeLength - d.fadeOutLength);
  d.fadePos = 0;
  d.seconds = 0.0;
  d.sampleTime = 1.0 / sampleRate;
  d.midi.reset();
  d.replayPending = false;
  d.prepared.store(true, std::memory_order_release);
  if (!reload.empty()) requestLoad(std::move(reload));
  return true;
}

std::uint64_t EngineHost::requestLoad(std::vector<std::uint8_t> presetBytes) {
  auto& d = *impl_;
  if (!d.prepared.load(std::memory_order_acquire)) return 0;
  std::uint64_t id = 0;
  {
    // The id is taken under the queue lock so that, with several requesting threads,
    // a larger id is always queued later: "newest request wins" then means the
    // largest id (P5 finding F19; before, two racing callers could queue out of order).
    std::lock_guard<std::mutex> lock(d.jobsMutex);
    id = d.nextRequestId.fetch_add(1, std::memory_order_relaxed);
    d.jobs.push_back({id, std::move(presetBytes)});
  }
  d.jobsCv.notify_one();
  return id;
}

bool EngineHost::waitForBuilds(double timeoutSeconds) {
  auto& d = *impl_;
  std::unique_lock<std::mutex> lock(d.jobsMutex);
  return d.idleCv.wait_for(lock, std::chrono::duration<double>(timeoutSeconds),
                           [&d] { return d.jobs.empty() && !d.building; });
}

std::vector<LoadOutcome> EngineHost::takeLoadOutcomes() {
  std::lock_guard<std::mutex> lock(impl_->jobsMutex);
  std::vector<LoadOutcome> result;
  result.swap(impl_->outcomes);
  return result;
}

void EngineHost::process(float* const* out, int numSamples, const MidiEvent* events, int numEvents) {
  if (numSamples < 0) numSamples = 0;
  if (!impl_->prepared.load(std::memory_order_acquire)) {
    for (int c = 0; c < 2; ++c)
      if (out && out[c]) std::fill(out[c], out[c] + numSamples, 0.0f);
    return;
  }
  impl_->process(out, numSamples, events, events ? numEvents : 0);
}

int EngineHost::serviceRetired() {
  auto& d = *impl_;
  std::lock_guard<std::mutex> lock(d.serviceMutex);
  Hosted* h = nullptr;
  while (d.retired.tryPop(h)) d.deferredRetired.push_back(h);
  int destroyed = 0;
  const std::uint64_t epoch = d.audioEpoch.load(std::memory_order_acquire);
  auto keep = d.deferredRetired.begin();
  for (Hosted* r : d.deferredRetired) {
    if (epoch > r->retiredAtEpoch) {
      d.destroy(r, EngineLifetimeEvent::Destroyer::ServiceRetired);
      ++destroyed;
    }
    else {
      bump(d.stats.retireDeferredByEpoch);
      *keep++ = r;
    }
  }
  d.deferredRetired.erase(keep, d.deferredRetired.end());
  return destroyed;
}

int EngineHost::controlIndex(const std::string& name) { return hostcheck::controlIndex(name); }
bool EngineHost::isStructuralControl(const std::string& name) { return hostcheck::isStructural(name); }

ControlStatus EngineHost::setControl(int index, double value) {
  auto& d = *impl_;
  if (!d.prepared.load(std::memory_order_acquire)) return ControlStatus::NotPrepared;
  const ControlStatus status = hostcheck::checkControl(index, value);
  if (status != ControlStatus::Queued) return status;
  ControlChange change;
  change.index = index;
  change.value = static_cast<float>(value);
  return d.controlQueue.tryPush(change) ? ControlStatus::Queued : ControlStatus::QueueFull;
}

bool EngineHost::setBpm(double bpm) {
  if (!hostcheck::validBpm(bpm)) return false;
  impl_->bpm.store(bpm, std::memory_order_relaxed);
  return true;
}

std::uint64_t EngineHost::liveRequestId() const { return impl_->liveRequestId.load(std::memory_order_acquire); }
std::uint64_t EngineHost::audioEpoch() const { return impl_->audioEpoch.load(std::memory_order_acquire); }
bool EngineHost::crossfading() const { return impl_->crossfading.load(std::memory_order_relaxed); }
double EngineHost::sampleRate() const { return impl_->rate.load(); }
int EngineHost::maxBlock() const { return impl_->blockLimit.load(); }

HostStats EngineHost::stats() const {
  const auto& s = impl_->stats;
  HostStats r;
  r.audioEpoch = audioEpoch();
  r.framesProcessed = get(s.framesProcessed);
  r.chunksProcessed = get(s.chunksProcessed);
  r.silentFramesNoEngine = get(s.silentFramesNoEngine);
  r.eventsWithoutEngine = get(s.eventsWithoutEngine);
  r.swaps = get(s.swaps);
  r.crossfadesCompleted = get(s.crossfadesCompleted);
  r.retirePushes = get(s.retirePushes);
  r.retireQueueFullBlocks = get(s.retireQueueFullBlocks);
  r.swapDeferredBlocks = get(s.swapDeferredBlocks);
  r.controlChangesApplied = get(s.controlChangesApplied);
  r.controlChangesWithoutEngine = get(s.controlChangesWithoutEngine);
  r.controlChangesUnsupported = get(s.controlChangesUnsupported);
  r.eventsOffsetClamped = get(s.eventsOffsetClamped);
  r.eventsOutOfOrder = get(s.eventsOutOfOrder);
  r.buildsStarted = get(s.buildsStarted);
  r.buildsPublished = get(s.buildsPublished);
  r.buildsRejected = get(s.buildsRejected);
  r.buildsFailed = get(s.buildsFailed);
  r.requestsSkipped = get(s.requestsSkipped);
  r.pendingSuperseded = get(s.pendingSuperseded);
  r.destroyedByBuilder = get(s.destroyedByBuilder);
  r.destroyedByService = get(s.destroyedByService);
  r.destroyedAtTeardown = get(s.destroyedAtTeardown);
  r.retireDeferredByEpoch = get(s.retireDeferredByEpoch);
  r.observedFpRegisterInProcess = get(s.observedFpRegister);
  std::uint64_t* midi[17] = {&r.midiNoteOn, &r.midiNoteOff, &r.midiPolyAftertouch,
      &r.midiChannelPressure, &r.midiPitchBend, &r.midiModWheel, &r.midiSlide, &r.midiSustain,
      &r.midiSostenuto, &r.midiAllNotesOff, &r.midiAllSoundsOff, &r.midiIgnoredProgramChange,
      &r.midiIgnoredBankOrFolderSelect, &r.midiIgnoredSoftPedal, &r.midiUnsupportedController,
      &r.midiUnsupportedSystem, &r.midiMalformed};
  for (int i = 0; i < 17; ++i) *midi[i] = get(s.midi[i]);
  return r;
}

const char* toString(LoadStatus status) {
  switch (status) {
    case LoadStatus::Built: return "built";
    case LoadStatus::Rejected: return "rejected";
    case LoadStatus::Skipped: return "skipped";
    case LoadStatus::Failed: return "failed";
  }
  return "unknown";
}

const char* toString(ControlStatus status) {
  switch (status) {
    case ControlStatus::Queued: return "queued";
    case ControlStatus::UnknownControl: return "unknown_control";
    case ControlStatus::NotFinite: return "not_finite";
    case ControlStatus::OutOfRange: return "out_of_range";
    case ControlStatus::Structural: return "structural";
    case ControlStatus::QueueFull: return "queue_full";
    case ControlStatus::NotPrepared: return "not_prepared";
  }
  return "unknown";
}

const char* fftBackend() {
#if VCOMPAT_FFT_FORCE_KISS
#if VCOMPAT_FFT_KISS_FIXED
  return "kiss_fixed";
#else
  return "kiss_upstream";
#endif
#elif defined(__APPLE__)
  return "vdsp";
#else
  return "kiss_upstream";
#endif
}

} // namespace vcompat
