// SPDX-License-Identifier: AGPL-3.0-only
// Patch 0008: an oscillator copies its previous wave only while nothing the wave depends on has
// changed. For every spectral morph type, one engine plays a held chord while one of those things
// moves and its wavetable is edited in place (same address and same version, the one change that only the edit counter
// shows). It must sound exactly like a twin whose oscillators can copy nothing, because the twin
// counts an edit before every block; and it must sound different from a third engine that is not
// edited, or the edit was missed by both. In a build with VCOMPAT_VERIFY_WAVE_REUSE=ON every copied
// wave is calculated too, and a difference aborts the test.
#include "engine_internal.h"
#include "wave_frame.h"
#include "../test_support.h"
#include "../fp_register.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using namespace vcompat;

std::unique_ptr<BuiltEngine> build(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  ImportReport report;
  auto document = readPreset(reinterpret_cast<const std::uint8_t*>(text.data()), text.size(), report);
  if (!document) return nullptr;
  BuildOptions options;
  options.deterministicSeeds = true;
  return buildEngine(*document, report, options);
}

struct Player {
  std::unique_ptr<BuiltEngine> built;
  vital::SoundEngine& engine() { return *EngineAccess::get(*built).engine; }
  bool copies = true;
  // Only the counter moves, the samples stay.
  void countEdit() {
    for (int o = 0; o < vital::kNumOscillators; ++o)
      const_cast<vital::Wavetable::WavetableData*>(engine().getWavetable(o)->getAllData())->edits++;
  }
  void editTable(int step) {
    vital::WaveFrame frame;
    for (int i = 0; i < vital::WaveFrame::kWaveformSize; ++i)
      frame.time_domain[i] = 0.5f * std::sin(6.2831853f * float((step + 2) * i) / float(vital::WaveFrame::kWaveformSize));
    frame.toFrequencyDomain();
    auto* table = engine().getWavetable(0);
    for (int f = 0; f < table->numFrames(); ++f) table->loadWaveFrame(&frame, f);
  }
  void render(std::vector<float>& out, int blocks) {
    FpGuard fp;
    for (int b = 0; b < blocks; ++b) {
      if (!copies) countEdit();
      engine().process(vital::kMaxBufferSize);
      const auto* buffer = engine().output(0)->buffer;
      for (int i = 0; i < vital::kMaxBufferSize; ++i)
        for (int c = 0; c < 2; ++c) out.push_back(buffer[i][c]);
    }
  }
};

bool same(const std::vector<float>& a, const std::vector<float>& b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}
}  // namespace

// What changes while the chord is held, one step after another. Each one is something that a wave
// depends on; the last is nothing at all.
enum Moving { kAmount, kType, kFrame, kPitch, kUnison, kRounding, kStill, kNumMoving };
const char* const kMovingNames[] = {"amount", "type", "frame", "pitch", "unison", "rounding mode", "nothing"};

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const std::string path = std::string(argv[1]) + "/wavetable_custom.vital";
  for (int moving = 0; moving < kNumMoving; ++moving)
    for (int morph = 0; morph < vital::SynthOscillator::kNumSpectralMorphTypes; ++morph) {
      // 0 plays normally, 1 can copy nothing, 2 is never edited, 3 moves nothing.
      std::vector<float> audio[4];
      for (int k = 0; k < 4; ++k) {
        Player player;
        player.built = build(path);
        CHECK(player.built != nullptr);
        if (!player.built) return TEST_SUMMARY("wave reuse");
        player.copies = k != 1;
        auto controls = player.engine().getControls();
        auto set = [&](const char* name, float value) { controls.at(std::string("osc_1_") + name)->set(value); };
        set("spectral_morph_type", float(morph));
        set("spectral_morph_amount", 0.3f);
        set("random_phase", 0.0f);
        set("unison_voices", 3.0f);
        set("wave_frame", 40.0f);
        for (int note : {36, 43, 48, 51, 55}) player.engine().noteOn(note, 0.8f, 0, 0);
        for (int step = 0; step < 6; ++step) {
          if (k != 3 && step > 0) {
            if (moving == kAmount) set("spectral_morph_amount", 0.3f + 0.05f * float(step));
            if (moving == kType) set("spectral_morph_type", float((morph + step) % vital::SynthOscillator::kNumSpectralMorphTypes));
            if (moving == kFrame) set("wave_frame", 40.0f + 30.0f * float(step));
            if (moving == kPitch) player.engine().setPitchWheel(0.2f * float(step), 0);
            if (moving == kUnison) set("unison_voices", float(1 + (step * 3) % 8));
          }
          // A host can hand over the processor in another rounding mode; the engine keeps it.
          const auto host_mode = vtest::readFpRegister();
          if (moving == kRounding && k != 3) vtest::writeFpRegister(vtest::kFpHostModes[step % 3]);
          player.render(audio[k], 20);
          vtest::writeFpRegister(host_mode);
          if (step == 2 && k != 2) player.editTable(step);
        }
      }
      const std::string name = "morph " + std::to_string(morph) + ", moving " + kMovingNames[moving];
      CHECK_MSG(same(audio[0], audio[1]), (name + ": copying waves changes the sound").c_str());
      CHECK_MSG(!same(audio[0], audio[2]), (name + ": an edited wavetable still sounds like the old one").c_str());
      if (moving != kStill && !(moving == kAmount && morph == 0) && !(moving == kRounding && !VTEST_HAVE_FP_REGISTER))
        CHECK_MSG(!same(audio[0], audio[3]), (name + ": the change is not heard").c_str());
      CHECK_MSG(std::any_of(audio[0].begin(), audio[0].end(), [](float v) { return v != 0.0f; }), name.c_str());
      std::printf("%-34s %s\n", name.c_str(), same(audio[0], audio[1]) ? "identical with and without copying" : "DIFFERENT");
    }
  return TEST_SUMMARY("wave reuse");
}
