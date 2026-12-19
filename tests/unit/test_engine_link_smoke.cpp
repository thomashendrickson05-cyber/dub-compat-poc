// SPDX-License-Identifier: AGPL-3.0-only
//
// Link and smoke test for milestone P2 (T-BUILD). A static library compiles even
// when symbols are missing; only a link shows that the JUCE-free closure is
// complete. This program links libvcompat_upstream into an executable, constructs
// the upstream engine with its default settings, renders one silent block and
// checks the output is finite.
//
// It is NOT a fidelity, real-time or preset test: no preset is loaded (milestone
// P3), no host or MIDI adapter exists yet (P4), and no notes are played.

#include "JuceHeader.h"
#include "sound_engine.h"
#include "synth_parameters.h"
#include "wavetable_creator.h"

#include "../test_support.h"

#include <cmath>

int main() {
  intptr_t fp_before = FloatVectorOperations::getFpStatusRegister();

  vital::SoundEngine engine;
  engine.setSampleRate(48000);

  // The control table the future loader will fill (handoff 2.4 counts 794 entries).
  int controls = static_cast<int>(engine.getControls().size());
  std::printf("engine controls: %d, parameter table entries: %d\n", controls, vital::Parameters::getNumParameters());
  CHECK(controls > 700);

  // Wavetable rendering path (uses the thread-local FFT singleton, patch 0004).
  WavetableCreator creator(engine.getWavetable(0));
  creator.init();
  creator.render();

  engine.process(vital::kMaxBufferSize);
  const vital::poly_float* out = engine.output(0)->buffer;
  bool finite = true;
  float peak = 0.0f;
  for (int i = 0; i < vital::kMaxBufferSize; ++i) {
    for (int c = 0; c < 2; ++c) {
      float v = out[i][c];
      finite = finite && std::isfinite(v);
      peak = std::max(peak, std::abs(v));
    }
  }
  CHECK(finite);
  CHECK(peak == 0.0f);   // no notes: silence
  std::printf("rendered %d silent samples, peak %g\n", vital::kMaxBufferSize, peak);

  // Upstream SoundEngine::process switches denormals off and does not restore the
  // caller's mode (handoff R7). Recorded here; the engine host (P4) must save and
  // restore it.
  intptr_t fp_after = FloatVectorOperations::getFpStatusRegister();
  std::printf("FP control register before 0x%lx, after process 0x%lx%s\n", (long)fp_before, (long)fp_after,
              fp_before != fp_after ? " (changed by upstream; host must restore it)" : "");
  FloatVectorOperations::setFpStatusRegister(fp_before);
  return TEST_SUMMARY("engine link smoke");
}
