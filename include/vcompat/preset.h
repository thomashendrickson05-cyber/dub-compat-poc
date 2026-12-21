// SPDX-License-Identifier: AGPL-3.0-only
//
// Public: load a .vital preset into a fresh, not-yet-live compatibility engine.
//
//   bytes -> read (size cap, strict JSON) -> validate (schema, ranges, decoded sizes,
//   finite numbers, resource budget) -> classify (tier 1-4) -> upgrade (upstream
//   updateFromOldVersion for < 1.0.6; 1.x compatibility layer for 1.5/1.6)
//   -> validate again -> normalize (clamp/snap/reset controls, each change reported)
//   -> build (fresh engine, mirrors upstream LoadSave::jsonToState)
//
// readPreset and buildEngine catch engine/parser exceptions and report rejection.
// String-producing inspection functions may throw (e.g. on allocation failure).
// None of this may be called on an audio thread (it allocates).
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "vcompat/import_report.h"

namespace vcompat {

  // Hard limits applied before and during validation. Defaults follow the handoff
  // (R1 mitigation) and the provisional 128 MiB-per-engine memory ceiling (G9).
  struct LoadLimits {
    size_t maxFileBytes = 64u * 1024u * 1024u;
    size_t maxJsonDepth = 64;
    size_t maxJsonValues = 2000000;
    int maxSampleFrames = 10000000;
    int minSampleRate = 1000;
    int maxSampleRate = 384000;
    int maxGroupsPerWavetable = 16;
    int maxComponentsPerGroup = 16;
    int maxKeyframesPerComponent = 257;
    int maxAudioFileSamples = 10000000;
    size_t maxEstimatedMemoryBytes = 128u * 1024u * 1024u;
    size_t maxMetadataStringBytes = 64u * 1024u;
  };

  class PresetDocument {
    public:
      ~PresetDocument();
      PresetDocument(const PresetDocument&) = delete;
      PresetDocument& operator=(const PresetDocument&) = delete;
    private:
      PresetDocument();
      struct Impl;
      std::unique_ptr<Impl> impl_;
      friend struct DocumentAccess;
  };

  // Runs read -> validate -> classify -> upgrade -> validate -> normalize.
  // Returns nullptr if the report contains any Error (the report says why).
  std::unique_ptr<PresetDocument> readPreset(const std::uint8_t* data, size_t size,
                                             ImportReport& report,
                                             const LoadLimits& limits = LoadLimits());

  // Canonical JSON of the document as read, and after upgrade + normalization.
  std::string originalDocumentJson(const PresetDocument& document);
  std::string loadableDocumentJson(const PresetDocument& document);

  struct BuildOptions {
    double sampleRate = 48000.0;
    // Deterministic seeds (P6, handoff R8): under the process-wide builder lock and
    // immediately before the engine is constructed, upstream's process-wide
    // RandomGenerator seed counter is set to seedBase. Every generator the build
    // constructs then gets seedBase, seedBase + 1, ... in construction order, so an
    // engine's random behaviour no longer depends on how many engines the process built
    // before (or concurrently, on other threads). Off by default: then seeds continue
    // from the process-wide counter, exactly as upstream (a fresh process starts at 0).
    bool deterministicSeeds = false;
    int seedBase = 0;
  };

  class BuiltEngine {
    public:
      ~BuiltEngine();
      BuiltEngine(const BuiltEngine&) = delete;
      BuiltEngine& operator=(const BuiltEngine&) = delete;
    private:
      BuiltEngine();
      struct Impl;
      std::unique_ptr<Impl> impl_;
      friend struct EngineAccess;
  };

  // Builds a fresh engine from a document returned by readPreset. Returns nullptr
  // (with an Error in the report) if building failed. Runs under a process-wide
  // builder lock.
  std::unique_ptr<BuiltEngine> buildEngine(const PresetDocument& document, ImportReport& report,
                                           const BuildOptions& options = BuildOptions());

  // Sets upstream's process-wide seed counter (RandomGenerator::next_seed_) to seedBase
  // under the builder lock, after initializing the one lazily created table that would
  // otherwise consume a seed during the first build of a process (RandomValues, whose
  // contents use a fixed seed). For tests only: another thread's build can run between
  // this call and yours. Use BuildOptions::deterministicSeeds for race-free control.
  void resetSeedCounterForTesting(int seedBase);
  int seedCounterForTesting();

  // Round-trip export (P6, T-ROUNDTRIP). Mirrors upstream LoadSave::stateToJson for the
  // built engine's current state (every control, sample, 64 modulation slots, three
  // wavetables, eight LFOs; synth_version "1.0.6"; preset name, author, comments, style
  // and macro names from the source document) and writes it INTO the source document as
  // read, so keys the engine does not know (unknown top-level and settings keys, and
  // unknown keys inside nested objects) survive verbatim. Keys the engine knows but
  // chose to omit (for example a linear modulation line_mapping) are not carried over.
  // Returns canonical JSON, or an empty string with an Error in the report. Each kept
  // unknown key, dropped entry and version relabelling is reported (stage "export").
  // The engine must not be live in an EngineHost.
  std::string exportPreset(BuiltEngine& engine, const PresetDocument& source, ImportReport& report);

  // Canonical JSON of the built engine's state (T-LOAD): every control value,
  // modulation slots, LFO shapes, wavetable data hashes, sample metadata and hash.
  std::string dumpEngineState(BuiltEngine& engine, bool includeWaveData = false);

  // A minimal P3 smoke render (NOT the P4 compat-render / EngineHost): note-ons at
  // sample 0, note-offs after `seconds`, then `tail` seconds; blocks of 128 samples.
  // Saves and restores the FP control register around processing.
  struct RenderCheck {
    bool finite = true;
    double peak = 0.0;
    double rms = 0.0;
    long long samples = 0;
    long long firstNonFiniteSample = -1;
  };
  RenderCheck renderCheck(BuiltEngine& engine, const std::vector<int>& notes, double seconds,
                          double tail, float velocity = 0.8f);

  // The document a fresh engine would save (mirror of upstream LoadSave::stateToJson
  // for a default engine). Used by tools/fixtures/make_fixtures.py as its base.
  std::string defaultDocumentJson(const BuildOptions& options = BuildOptions());

  // Names and ranges of every engine control (for tools and tests).
  struct ControlInfo {
    std::string name;
    double min = 0.0;
    double max = 1.0;
    double defaultValue = 0.0;
    bool indexed = false;
    int versionAdded = 0;
  };
  std::vector<ControlInfo> engineControls();

} // namespace vcompat
