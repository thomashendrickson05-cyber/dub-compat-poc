// SPDX-License-Identifier: AGPL-3.0-only
//
// Names and ranges the loader needs from the engine, in standard types only.
// Implemented in src/core/engine/catalog.cpp (the only part that can see upstream
// headers); the values are read once from upstream's parameter table and from one
// SoundEngine built for that purpose, then cached. No decision is made there: the
// validator and normalizer (built without fast-math) do all comparisons.
#pragma once

#include <string>
#include <vector>

namespace vcompat {
namespace catalog {

  struct ControlSpec {
    std::string name;
    double min = 0.0;
    double max = 1.0;
    double defaultValue = 0.0;
    bool indexed = false;
    int versionAdded = 0;  // upstream encoding, e.g. 0x000407 = 0.4.7
  };

  // Every control of SoundEngine::getControls(), sorted by name.
  const std::vector<ControlSpec>& controls();
  const ControlSpec* findControl(const std::string& name);

  // Names in upstream's Parameters table (a superset of some engine controls; used
  // so that GUI-only parameters are not reported as unknown keys).
  bool isParameter(const std::string& name);

  // Modulation endpoint names the engine knows (SynthModule maps), sorted.
  const std::vector<std::string>& modulationSources();
  const std::vector<std::string>& modulationDestinations();
  bool isModulationSource(const std::string& name);
  bool isModulationDestination(const std::string& name);

  // Upstream constants the validator needs.
  int maxModulations();     // vital::kMaxModulationConnections (64)
  int numLfos();            // vital::kNumLfos (8)
  int numOscillators();     // vital::kNumOscillators (3)
  int numWaveFrames();      // vital::kNumOscillatorWaveFrames (257)
  int waveformSize();       // vital::WaveFrame::kWaveformSize (2048)
  int maxLinePoints();      // LineGenerator::kMaxPoints (100)

} // namespace catalog
} // namespace vcompat
