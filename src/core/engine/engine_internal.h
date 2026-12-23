// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "JuceHeader.h"
#include "sound_engine.h"
#include "synth_parameters.h"
#include "wavetable_creator.h"
#include "modulation_connection_processor.h"
#include "sample_source.h"
#include "synth_oscillator.h"
#include "utils.h"
#include "tuning.h"
#include "vcompat/preset.h"
#include "json_bridge.h"
#include <array>
#include <mutex>
namespace vcompat {
struct BuiltEngine::Impl {
  Tuning tuning;
  std::unique_ptr<vital::SoundEngine> engine;
  std::array<std::unique_ptr<WavetableCreator>, vital::kNumOscillators> creators;
  json::Value metadata;
  double sampleRate = 48000;
};
struct EngineAccess {
  static std::unique_ptr<BuiltEngine> create() { return std::unique_ptr<BuiltEngine>(new BuiltEngine()); }
  static BuiltEngine::Impl& get(BuiltEngine& e) { return *e.impl_; }
};
std::mutex& constructionMutex();
// RAII also restores the caller's mode if an engine operation throws.
struct FpGuard {
  intptr_t saved = FloatVectorOperations::getFpStatusRegister();
  ~FpGuard() { FloatVectorOperations::setFpStatusRegister(saved); }
};
bool validBuildRate(double sampleRate);
// Both need constructionMutex() held. makeFreshEngine applies BuildOptions::deterministicSeeds.
void resetSeedCounterLocked(int seedBase);
std::unique_ptr<BuiltEngine> makeFreshEngine(const BuildOptions& options);
}
