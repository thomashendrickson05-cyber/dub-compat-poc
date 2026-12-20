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
  int fadePos = 0;
  int fadeLength = 1;
  std::vector<float> fadeIn;   // sin(t * pi / 2), t = k / fadeLength, k = 0..fadeLength
  double seconds = 0.0;
  double sampleTime = 1.0 / 48000.0;
  MidiAdapter<vital::SoundEngine> midi;
  bool replayPending = false;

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
    int eventIndex = 0;
    int lastOffset = 0;
    for (int start = 0; start < numSamples; start += kChunk) {
      const int size = std::min(kChunk, numSamples - start);
      const int end = start + size;
      applyControls();
      if (live) live->engine->correctToTime(seconds);
      if (fading) fading->engine->correctToTime(seconds);
      if (replayPending && live) {
        midi.replay(*live->engine);
        replayPending = false;
      }

      while (eventIndex < numEvents) {
        const MidiEvent& e = events[eventIndex];
        int offset = e.sampleOffset;
        if (offset < 0 || offset >= numSamples) {
          bump(stats.eventsOffsetClamped);
          offset = std::min(std::max(offset, 0), numSamples - 1);
        }
        if (offset < lastOffset) {
          bump(stats.eventsOutOfOrder);
          offset = lastOffset;
        }
        if (offset >= end) break;
        lastOffset = offset;
        if (live)
          midi.process(*live->engine, e.data, std::min<int>(e.size, 3), offset - start);
        else
          bump(stats.eventsWithoutEngine);
        ++eventIndex;
      }

      if (!live) {
        std::fill(left + start, left + end, 0.0f);
        std::fill(right + start, right + end, 0.0f);
        bump(stats.silentFramesNoEngine, static_cast<std::uint64_t>(size));
      }
      else {
        live->engine->process(size);
        const vital::poly_float* buffer = live->engine->output(0)->buffer;
        if (!fading) {
          for (int i = 0; i < size; ++i) {
            left[start + i] = buffer[i][0];
            right[start + i] = buffer[i][1];
          }
        }
        else {
          fading->engine->process(size);
          const vital::poly_float* old = fading->engine->output(0)->buffer;
          for (int i = 0; i < size; ++i) {
            const int k = std::min(fadePos + i, fadeLength);
            const float gainIn = fadeIn[static_cast<size_t>(k)];
            const float gainOut = fadeIn[static_cast<size_t>(fadeLength - k)];
            left[start + i] = gainIn * buffer[i][0] + gainOut * old[i][0];
            right[start + i] = gainIn * buffer[i][1] + gainOut * old[i][1];
          }
          fadePos = std::min(fadePos + size, fadeLength);
          finishFadeIfDone();
        }
      }
      seconds += size * sampleTime;
      bump(stats.chunksProcessed);
    }
    // Events at or beyond the end were clamped into the last chunk above; any
    // remaining (only possible for numSamples == 0) are dropped and counted.
    for (; eventIndex < numEvents; ++eventIndex) bump(stats.eventsOffsetClamped);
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
  d.fadeIn.assign(static_cast<size_t>(d.fadeLength) + 1, 0.0f);
  const double halfPi = 1.57079632679489661923;
  for (int k = 0; k <= d.fadeLength; ++k)
    d.fadeIn[static_cast<size_t>(k)] = static_cast<float>(std::sin(halfPi * k / d.fadeLength));
  d.fadeIn[0] = 0.0f;
  d.fadeIn[static_cast<size_t>(d.fadeLength)] = 1.0f;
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
  const std::uint64_t id = d.nextRequestId.fetch_add(1);
  {
    std::lock_guard<std::mutex> lock(d.jobsMutex);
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
