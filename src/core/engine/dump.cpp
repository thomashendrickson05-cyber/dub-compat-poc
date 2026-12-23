// SPDX-License-Identifier: AGPL-3.0-only
#include "engine_internal.h"
#include "codec.h"
#include <cstring>
namespace vcompat {
namespace {
std::string hashFloats(const float* data, size_t count) {
  std::vector<std::uint8_t> bytes;
  bytes.reserve(count * 4);
  for (size_t i = 0; i < count; ++i) {
    std::uint32_t bits;
    std::memcpy(&bits, data + i, 4);
    for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(bits >> shift));
  }
  return sha256Hex(bytes.data(), bytes.size());
}
}
std::string dumpEngineState(BuiltEngine& built, bool includeWaveData) {
  FpGuard fp;
  auto& d = EngineAccess::get(built);
  auto& engine = *d.engine;
  using json::Value;
  Value out = Value::object();
  Value controls = Value::object();
  for (const auto& c : engine.getControls()) controls.set(c.first, Value::number(c.second->value()));
  out.set("controls", std::move(controls));
  Value mods = Value::array();
  auto& bank = engine.getModulationBank();
  for (int i = 0; i < vital::kMaxModulationConnections; ++i) {
    auto* connection = bank.atIndex(i);
    Value m = Value::object();
    m.set("slot", Value::integer(i + 1));
    m.set("source", Value::string(connection->source_name));
    m.set("destination", Value::string(connection->destination_name));
    m.set("amount", Value::number(connection->modulation_processor->currentBaseValue()));
    m.set("line_mapping", fromEngineJson(connection->modulation_processor->lineMapGenerator()->stateToJson()));
    mods.push(std::move(m));
  }
  out.set("modulations", std::move(mods));
  Value lfos = Value::array();
  for (int i = 0; i < vital::kNumLfos; ++i) lfos.push(fromEngineJson(engine.getLfoSource(i)->stateToJson()));
  out.set("lfos", std::move(lfos));
  Value tables = Value::array();
  for (int i = 0; i < vital::kNumOscillators; ++i) {
    auto* table = engine.getWavetable(i);
    Value t = Value::object(), hashes = Value::array();
    for (int frame = 0; frame < table->numFrames(); ++frame)
      hashes.push(Value::string(hashFloats(table->getBuffer(frame), vital::WaveFrame::kWaveformSize)));
    t.set("frames", Value::integer(table->numFrames()));
    t.set("frame_sha256", std::move(hashes));
    t.set("name", Value::string(table->getName()));
    t.set("author", Value::string(table->getAuthor()));
    t.set("frequency_ratio", Value::number(table->getAllData()->frequency_ratio));
    t.set("sample_rate", Value::number(table->getAllData()->sample_rate));
    if (includeWaveData) {
      Value frames = Value::array();
      for (int frame = 0; frame < table->numFrames(); ++frame) {
        Value samples = Value::array();
        for (int s = 0; s < vital::WaveFrame::kWaveformSize; ++s)
          samples.push(Value::number(table->getBuffer(frame)[s]));
        frames.push(std::move(samples));
      }
      t.set("frame_data", std::move(frames));
    }
    tables.push(std::move(t));
  }
  out.set("wavetables", std::move(tables));
  auto sample = Value::object();
  auto* source = engine.getSample();
  sample.set("length", Value::integer(source->originalLength()));
  sample.set("sample_rate", Value::integer(source->sampleRate()));
  sample.set("name", Value::string(source->getName()));
  // Hash actual sample data rather than upstream's serializer, which starts at
  // the four leading guard samples and omits four trailing source samples.
  struct SampleUse {
    vital::Sample* sample;
    ~SampleUse() { sample->markUnused(); }
  } use{source};
  source->markUsed();
  const float* left = source->getActiveLeftBuffer(vital::Sample::kUpsampleTimes) + vital::Sample::kBufferSamples;
  const float* right = source->getActiveRightBuffer(vital::Sample::kUpsampleTimes) + vital::Sample::kBufferSamples;
  sample.set("stereo", Value::boolean(left != right));
  sample.set("left_sha256", Value::string(hashFloats(left, source->originalLength())));
  sample.set("right_sha256", Value::string(hashFloats(right, source->originalLength())));
  out.set("sample", std::move(sample));
  out.set("metadata", d.metadata);
  out.set("sample_rate", Value::number(d.sampleRate));
  out.set("oversampling", Value::integer(engine.getOversamplingAmount()));
  return json::writeCanonical(out);
}
}
