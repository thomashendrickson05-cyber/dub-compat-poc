// SPDX-License-Identifier: AGPL-3.0-only
//
// Public: the real-time engine host (handoff section 4.10).
//
// Threads and what each may call:
//   * any non-audio thread: prepare (audio stopped), requestLoad, takeLoadOutcomes,
//     waitForBuilds, serviceRetired (one thread at a time), stats, liveRequestId
//   * exactly one "control" producer thread: setControl
//   * exactly one audio thread: process
// process() never allocates, frees, locks, blocks, touches files or destroys an
// engine. Engines are built on the host's builder thread, published through an
// atomic slot, changed over within 10 ms (the old engine fades out, then the new one
// starts and fades in; the two never render in the same chunk), handed to a bounded
// preallocated retire queue and destroyed by serviceRetired() (or by the builder
// thread if superseded before publication). See docs/DESIGN.md section 12.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "vcompat/import_report.h"
#include "vcompat/preset.h"

namespace vcompat {

  // One raw MIDI channel message (1-3 bytes) at a sample offset inside the block
  // passed to EngineHost::process. Events must be sorted by sampleOffset.
  struct MidiEvent {
    int sampleOffset = 0;
    std::uint8_t size = 0;
    std::uint8_t data[3] = {0, 0, 0};
  };

  inline MidiEvent makeMidiEvent(int offset, std::uint8_t status, std::uint8_t d1, std::uint8_t d2) {
    MidiEvent e;
    e.sampleOffset = offset;
    const int kind = status & 0xf0;
    e.size = static_cast<std::uint8_t>((kind == 0xc0 || kind == 0xd0) ? 2 : 3);
    e.data[0] = status;
    e.data[1] = d1;
    e.data[2] = d2;
    return e;
  }

  enum class LoadStatus {
    Built,       // built and published (the audio thread may or may not have taken it yet)
    Rejected,    // the import report contains an Error; nothing was published
    Skipped,     // a newer request was queued before this one started; never built
    Failed       // an exception escaped the build (report says why)
  };

  struct LoadOutcome {
    std::uint64_t requestId = 0;
    LoadStatus status = LoadStatus::Failed;
    ImportReport report;
    double buildSeconds = 0.0;
  };

  // Delivered to Options::lifetimeObserver on the thread that destroys an engine.
  struct EngineLifetimeEvent {
    enum class Destroyer { Builder, ServiceRetired, HostTeardown };
    std::uint64_t requestId = 0;
    Destroyer destroyer = Destroyer::Builder;
    std::thread::id thread;
    bool wasPublished = false;          // the audio thread took it
    std::uint64_t retiredAtEpoch = 0;   // audio epoch during the block that pushed it to retired_
    std::uint64_t epochAtDestruction = 0;
  };

  enum class ControlStatus {
    Queued,
    UnknownControl,  // index out of range
    NotFinite,
    OutOfRange,      // outside the catalog [min, max], or non-integer for an indexed control
    Structural,      // needs a rebuild through requestLoad (e.g. oversampling, polyphony)
    QueueFull,
    NotPrepared
  };

  struct HostStats {
    std::uint64_t audioEpoch = 0;            // completed process() calls
    std::uint64_t framesProcessed = 0;
    std::uint64_t chunksProcessed = 0;
    std::uint64_t silentFramesNoEngine = 0;  // frames output before any engine was live
    std::uint64_t eventsWithoutEngine = 0;   // MIDI events received while no engine was live (dropped)
    std::uint64_t swaps = 0;                 // engines taken from the pending slot
    std::uint64_t crossfadesCompleted = 0;
    std::uint64_t retirePushes = 0;
    std::uint64_t retireQueueFullBlocks = 0; // blocks in which a finished engine could not be pushed
    std::uint64_t swapDeferredBlocks = 0;    // blocks with a pending engine not yet taken
    std::uint64_t controlChangesApplied = 0;
    std::uint64_t controlChangesWithoutEngine = 0;
    std::uint64_t controlChangesUnsupported = 0;  // control missing from that engine
    std::uint64_t eventsOffsetClamped = 0;   // sampleOffset outside [0, numSamples)
    std::uint64_t eventsOutOfOrder = 0;      // offset smaller than its predecessor's
    std::uint64_t buildsStarted = 0;
    std::uint64_t buildsPublished = 0;
    std::uint64_t buildsRejected = 0;
    std::uint64_t buildsFailed = 0;
    std::uint64_t requestsSkipped = 0;
    std::uint64_t pendingSuperseded = 0;     // published but replaced before the audio thread took it
    std::uint64_t destroyedByBuilder = 0;
    std::uint64_t destroyedByService = 0;
    std::uint64_t destroyedAtTeardown = 0;
    std::uint64_t retireDeferredByEpoch = 0; // popped before the pushing block completed; kept
    std::uint64_t observedFpRegisterInProcess = 0;  // FP control register value seen inside process
    // MIDI adapter counters (see src/core/midi_adapter.h), copied after each block
    std::uint64_t midiNoteOn = 0, midiNoteOff = 0, midiPolyAftertouch = 0, midiChannelPressure = 0,
                  midiPitchBend = 0, midiModWheel = 0, midiSlide = 0, midiSustain = 0,
                  midiSostenuto = 0, midiAllNotesOff = 0, midiAllSoundsOff = 0,
                  midiIgnoredProgramChange = 0, midiIgnoredBankOrFolderSelect = 0,
                  midiIgnoredSoftPedal = 0, midiUnsupportedController = 0,
                  midiUnsupportedSystem = 0, midiMalformed = 0;
  };

  class EngineHost {
    public:
      struct Options {
        LoadLimits limits;
        std::size_t retireQueueCapacity = 8;      // handoff: SpscQueue<BuiltEngine*, 8>
        std::size_t controlQueueCapacity = 1024;
        // true: a request waiting behind a newer one is skipped (real-time default).
        // false: every request is built and published (stress tests).
        bool coalesceQueuedRequests = true;
        // P6: every build of this host sets upstream's seed counter to seedBase first
        // (BuildOptions::deterministicSeeds), so each engine's random behaviour is
        // independent of what this or any other host built before.
        bool deterministicSeeds = false;
        int seedBase = 0;
        // Called on the destroying (never the audio) thread. Must not call back
        // into the host except stats().
        std::function<void(const EngineLifetimeEvent&)> lifetimeObserver;
      };

      // A change of engine takes this long. Its first part is the fade-out of the old engine:
      // kFadeOutSeconds, rounded up to whole chunks of kChunk frames (128 frames at 44.1 and
      // 48 kHz), and with any steady block size at most half of kCrossfadeSeconds (from
      // 25.6 kHz on). A note struck in that part sounds as soon as the new engine starts, so
      // it can be late by as much.
      static constexpr double kCrossfadeSeconds = 0.010;
      static constexpr double kFadeOutSeconds = 0.0025;
      static constexpr int kChunk = 128;  // vital::kMaxBufferSize

      EngineHost();
      explicit EngineHost(Options options);
      // Stops the builder thread and destroys every engine on the calling thread.
      // Audio must have stopped. Never call from the audio thread.
      ~EngineHost();
      EngineHost(const EngineHost&) = delete;
      EngineHost& operator=(const EngineHost&) = delete;

      // Off the audio thread, with audio stopped. sampleRate must be an integer in
      // [1000, 384000]; maxBlock in [1, 1 << 20]. Discards every engine; if a
      // preset was loaded before, it is requested again at the new rate.
      bool prepare(double sampleRate, int maxBlock);

      // Queues a build; returns immediately with a request id (> 0), or 0 if the
      // host is not prepared. The bytes are read with Options::limits.
      std::uint64_t requestLoad(std::vector<std::uint8_t> presetBytes);

      // Blocks until the builder is idle (every queued request has an outcome).
      // Returns false on timeout.
      bool waitForBuilds(double timeoutSeconds = 60.0);

      std::vector<LoadOutcome> takeLoadOutcomes();

      // Audio thread. out[0] = left, out[1] = right, numSamples in [0, maxBlock].
      // Output is the raw engine output (no gain except while engines change).
      void process(float* const* out, int numSamples, const MidiEvent* events, int numEvents);

      // Destroys retired engines on the calling (non-audio) thread. Returns the number
      // destroyed. Only one thread may call it at a time (internally serialized).
      int serviceRetired();

      // Control index = position in vcompat::engineControls(). -1 if unknown.
      static int controlIndex(const std::string& name);
      static bool isStructuralControl(const std::string& name);
      ControlStatus setControl(int index, double value);

      // Any thread; applied at the next block (default 120). False (unchanged) unless
      // finite and in [1, 999].
      bool setBpm(double bpm);

      std::uint64_t liveRequestId() const;   // request id of the engine the audio thread renders
      std::uint64_t audioEpoch() const;
      bool crossfading() const;
      HostStats stats() const;
      double sampleRate() const;
      int maxBlock() const;

      struct Impl;
    private:
      std::unique_ptr<Impl> impl_;
  };

  const char* toString(LoadStatus status);
  const char* toString(ControlStatus status);

  // Which FFT the engine was compiled with: "vdsp", "kiss_fixed" or "kiss_upstream".
  const char* fftBackend();

} // namespace vcompat
