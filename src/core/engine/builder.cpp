// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright 2013-2019 Matt Tytel
 * Adapted from SynthBase::SynthBase/createModulationChange/connectModulation and
 * LoadSave::loadControls/loadModulations/loadSample/loadWavetables/loadLfos at
 * upstream 636ca0ef517a4db087a6a08a6a8a5e704e21f836.
 * This program is free software under the GNU General Public License, version 3
 * or (at your option) any later version, without any warranty. See
 * third_party/vital/LICENSE and SOURCE_PROVENANCE.md.
 */
#include "engine_internal.h"
#include "document.h"
#include "finite_check.h"
#include <stdexcept>
namespace vcompat {
BuiltEngine::BuiltEngine() : impl_(std::make_unique<Impl>()) {}
BuiltEngine::~BuiltEngine() = default;
// Must be called with constructionMutex() held. RandomValues::instance() is a lazily
// created table (synth_oscillator.h) whose constructor makes one RandomGenerator (it then
// reseeds it with a fixed seed, so its contents never vary). Creating it here, before the
// counter is set, keeps it from consuming a seed in the middle of the first build of a
// process, which would make that build differ from every later one.
void resetSeedCounterLocked(int seedBase) {
  vital::RandomValues::instance();
  vital::utils::RandomGenerator::next_seed_.store(seedBase);
}
void resetSeedCounterForTesting(int seedBase) {
  std::lock_guard<std::mutex> lock(constructionMutex());
  resetSeedCounterLocked(seedBase);
}
int seedCounterForTesting() { return vital::utils::RandomGenerator::next_seed_.load(); }
std::unique_ptr<BuiltEngine> makeFreshEngine(const BuildOptions& options) {
  if (!validBuildRate(options.sampleRate)) throw std::invalid_argument("sample rate must be an integer in [1000,384000]");
  if (options.deterministicSeeds) resetSeedCounterLocked(options.seedBase);
  auto result = EngineAccess::create();
  auto& d = EngineAccess::get(*result);
  d.sampleRate = options.sampleRate;
  d.engine = std::make_unique<vital::SoundEngine>();
  d.engine->setTuning(&d.tuning);
  d.engine->setSampleRate(static_cast<int>(options.sampleRate));
  d.engine->updateAllModulationSwitches();
  for (int i = 0; i < vital::kNumOscillators; ++i) {
    d.creators[i] = std::make_unique<WavetableCreator>(d.engine->getWavetable(i));
    d.creators[i]->init();
  }
  return result;
}
std::unique_ptr<BuiltEngine> buildEngine(const PresetDocument& document, ImportReport& report,
                                       const BuildOptions& options) {
  if (!report.ok()) return nullptr;
  try {
    std::lock_guard<std::mutex> lock(constructionMutex());
    FpGuard fp;
    auto result = makeFreshEngine(options);
    auto& built = EngineAccess::get(*result);
    auto& engine = *built.engine;
    const auto& doc = DocumentAccess::get(document);
    EngineJson root = toEngineJson(doc.loadable);
    const auto& settings = root.at("settings");
    auto controls = engine.getControls();
    for (auto& control : controls) {
      float value = settings.count(control.first) ? settings.at(control.first).get<float>() :
                    vital::Parameters::getDetails(control.first).default_value;
      control.second->set(value);
    }
    engine.setModWheelAllChannels(controls.at("mod_wheel")->value());
    engine.disableUnnecessaryModSources();
    auto& bank = engine.getModulationBank();
    for (int i = 0; i < vital::kMaxModulationConnections; ++i)
      bank.atIndex(i)->modulation_processor->lineMapGenerator()->initLinear();
    if (settings.count("modulations")) {
      int i = 0;
      for (const auto& modulation : settings.at("modulations")) {
        auto* connection = bank.atIndex(i++);
        const auto source = modulation.at("source").get<std::string>();
        const auto destination = modulation.at("destination").get<std::string>();
        if (!engine.getModulationSource(source) || !engine.getMonoModulationDestination(destination)) continue;
        if (!source.empty() && !destination.empty()) {
          connection->source_name = source;
          connection->destination_name = destination;
          vital::modulation_change change{};
          change.source = engine.getModulationSource(source);
          change.mono_destination = engine.getMonoModulationDestination(destination);
          change.mono_modulation_switch = engine.getMonoModulationSwitch(destination);
          change.destination_scale = vital::Parameters::getParameterRange(destination);
          change.poly_modulation_switch = engine.getPolyModulationSwitch(destination);
          change.poly_destination = engine.getPolyModulationDestination(destination);
          change.modulation_processor = connection->modulation_processor.get();
          for (int slot = 0; slot < vital::kMaxModulationConnections; ++slot) {
            auto* other = bank.atIndex(slot);
            if (other->source_name == source && other->destination_name != destination &&
                !other->modulation_processor->isControlRate()) ++change.num_audio_rate;
          }
          if (change.poly_destination && change.poly_destination->router() == change.modulation_processor) {
            connection->source_name.clear();
            connection->destination_name.clear();
            report.add(Severity::Warning, "modulation.self_connection", "/settings/modulations/" + std::to_string(i - 1),
                       "self modulation is skipped, as upstream does", "build");
          } else engine.connectModulation(change);
        }
        auto* line = connection->modulation_processor->lineMapGenerator();
        if (modulation.count("line_mapping")) line->jsonToState(modulation.at("line_mapping"));
        else line->initLinear();
      }
    }
    if (doc.hasSample) engine.getSample()->jsonToState(settings.at("sample"));
    if (settings.count("wavetables")) {
      int i = 0;
      for (const auto& wavetable : settings.at("wavetables")) {
        built.creators[i]->jsonToState(wavetable);
        built.creators[i++]->render();
      }
    }
    if (settings.count("lfos")) {
      int i = 0;
      for (const auto& lfo : settings.at("lfos")) {
        auto* line = engine.getLfoSource(i++);
        line->jsonToState(lfo);
        line->render();
      }
    }
    built.metadata = json::Value::object();
    for (const auto& m : doc.loadable.members())
      if (m.first != "settings") built.metadata.set(m.first, m.second);
    engine.checkOversampling();
    engine.allSoundsOff();
    // Patch 0009: let every group of voices take over the modulation connections now. It would
    // otherwise do so in its first audio block, with allocations if the connections form a cycle.
    engine.prepareLocalProcessors();
    // Inspect the actual generated data, including spectral buffers read by DSP.
    for (int i = 0; i < vital::kNumOscillators; ++i) {
      auto* table = engine.getWavetable(i);
      const auto* data = table->getAllData();
      bool finite = finiteFloatBuffer(&data->frequency_ratio, 1) && finiteFloatBuffer(&data->sample_rate, 1);
      for (int frame = 0; frame < data->num_frames; ++frame) {
        const size_t size = vital::Wavetable::kPolyFrequencySize * vital::poly_float::kSize;
        finite = finiteFloatBuffer(data->wave_data[frame], vital::WaveFrame::kWaveformSize) &&
                 finiteFloatBuffer(data->frequency_amplitudes[frame], size) &&
                 finiteFloatBuffer(data->normalized_frequencies[frame], size) &&
                 finiteFloatBuffer(data->phases[frame], size) && finite;
      }
      if (!finite) {
        report.add(Severity::Error, "build.non_finite_wavetable", "/settings/wavetables/" + std::to_string(i),
                   "wavetable rendering produced NaN or infinity", "build");
        return nullptr;
      }
    }
    for (int i = 0; i < vital::kNumLfos + vital::kMaxModulationConnections; ++i) {
      auto* line = i < vital::kNumLfos ? engine.getLfoSource(i) :
        bank.atIndex(i - vital::kNumLfos)->modulation_processor->lineMapGenerator();
      if (!finiteFloatBuffer(line->getBuffer(), line->resolution())) {
        report.add(Severity::Error, "build.non_finite_line", "/settings",
                   "line rendering produced NaN or infinity", "build");
        return nullptr;
      }
    }
    return result;
  } catch (const std::exception& e) {
    report.add(Severity::Error, "build.failed", "/settings", e.what(), "build");
  } catch (...) {
    report.add(Severity::Error, "build.failed", "/settings", "unknown exception", "build");
  }
  return nullptr;
}
}
