// SPDX-License-Identifier: GPL-3.0-or-later
/* Copyright 2013-2019 Matt Tytel
 * Adapted from LoadSave::stateToJson (src/common/load_save.cpp lines 94-151) at upstream
 * 636ca0ef517a4db087a6a08a6a8a5e704e21f836. This program is free software under the GNU
 * General Public License, version 3 or (at your option) any later version, without any
 * warranty. See third_party/vital/LICENSE and SOURCE_PROVENANCE.md.
 *
 * Round-trip export (P6, T-ROUNDTRIP): the engine's state in upstream's save format,
 * written into the source document as read (export_merge.cpp, AGPL-3.0-only).
 */
#include "engine_internal.h"
#include "document.h"
#include "export_merge.h"
#include "codec.h"
#include "file_source.h"
#include "wavetable_component_factory.h"
#include "wavetable_group.h"
#include <algorithm>
#include <stdexcept>
namespace vcompat {
namespace {
// Upstream SynthBase keeps preset name, author, comments, style and macro names outside
// the engine; this port keeps them in BuiltEngine::Impl::metadata (from the loadable
// document). Missing or non-string values get SynthBase's defaults.
std::string metadataString(const json::Value& metadata, const std::string& key, const std::string& fallback) {
  const json::Value* v = metadata.isObject() ? metadata.find(key) : nullptr;
  return v && v->isString() ? v->asString() : fallback;
}

// Upstream's Sample::stateToJson serializes from the buffer start, i.e. the four guard
// values, and drops the last four samples (F11), and its PCM encoder truncates (F25). The
// export writes the sample's actual data with the exact inverse of upstream's decoder.
std::string exactPcmBase64(const float* data, int count, size_t& inexact) {
  std::vector<std::int16_t> pcm;
  pcm16FromFloats(data, static_cast<size_t>(std::max(count, 0)), pcm, inexact);
  return Base64::toBase64(pcm.data(), pcm.size() * sizeof(std::int16_t)).toStdString();
}

bool sourceHasLineMapping(const json::Value* source, int slot) {
  if (!source || !source->isObject()) return false;
  const json::Value* settings = source->find("settings");
  const json::Value* mods = settings && settings->isObject() ? settings->find("modulations") : nullptr;
  if (!mods || !mods->isArray() || slot >= static_cast<int>(mods->items().size())) return false;
  const json::Value& entry = mods->items()[static_cast<size_t>(slot)];
  return entry.isObject() && entry.has("line_mapping");
}
}  // namespace

json::Value engineStateDocument(BuiltEngine& built, const json::Value* source, ImportReport& report) {
  auto& d = EngineAccess::get(built);
  auto& engine = *d.engine;
  size_t inexact = 0;
  EngineJson settings = EngineJson::object();
  for (const auto& control : engine.getControls()) settings[control.first] = control.second->value();
  if (vital::Sample* sample = engine.getSample()) {
    EngineJson state = sample->stateToJson();
    struct SampleUse {
      vital::Sample* sample;
      ~SampleUse() { sample->markUnused(); }
    } use{sample};
    sample->markUsed();
    const int length = sample->originalLength();
    const float* left = sample->getActiveLeftBuffer(vital::Sample::kUpsampleTimes) + vital::Sample::kBufferSamples;
    const float* right = sample->getActiveRightBuffer(vital::Sample::kUpsampleTimes) + vital::Sample::kBufferSamples;
    state["samples"] = exactPcmBase64(left, length, inexact);
    if (state.count("samples_stereo")) state["samples_stereo"] = exactPcmBase64(right, length, inexact);
    settings["sample"] = state;
  }
  EngineJson modulations = EngineJson::array();
  auto& bank = engine.getModulationBank();
  for (int i = 0; i < vital::kMaxModulationConnections; ++i) {
    vital::ModulationConnection* connection = bank.atIndex(i);
    EngineJson modulation;
    modulation["source"] = connection->source_name;
    modulation["destination"] = connection->destination_name;
    LineGenerator* line = connection->modulation_processor->lineMapGenerator();
    if (!line->linear() || sourceHasLineMapping(source, i)) modulation["line_mapping"] = line->stateToJson();
    modulations.push_back(modulation);
  }
  settings["modulations"] = modulations;
  EngineJson wavetables = EngineJson::array();
  for (int i = 0; i < vital::kNumOscillators; ++i) {
    WavetableCreator* creator = d.creators[i].get();
    EngineJson table = creator->stateToJson();
    // Audio-file sources: keep upstream's choice of how many samples to save, but encode
    // them exactly (F25).
    for (int g = 0; g < creator->numGroups(); ++g) {
      WavetableGroup* group = creator->getGroup(g);
      for (int c = 0; c < group->numComponents(); ++c) {
        WavetableComponent* component = group->getComponent(c);
        if (component->getType() != WavetableComponentFactory::kFileSource) continue;
        auto* file = static_cast<FileSource*>(component);
        EngineJson& entry = table["groups"][static_cast<size_t>(g)]["components"][static_cast<size_t>(c)];
        size_t bytes = 0;
        const std::string upstreamAudio = entry.value("audio_file", std::string());
        if (file->getDataBuffer() && base64DecodedSize(upstreamAudio, bytes) && bytes >= 2)
          entry["audio_file"] = exactPcmBase64(file->getDataBuffer(), static_cast<int>(bytes / 2), inexact);
      }
    }
    wavetables.push_back(table);
  }
  settings["wavetables"] = wavetables;
  EngineJson lfos = EngineJson::array();
  for (int i = 0; i < vital::kNumLfos; ++i) lfos.push_back(engine.getLfoSource(i)->stateToJson());
  settings["lfos"] = lfos;
  if (inexact)
    report.add(Severity::Info, "export.pcm_rounded", "/settings",
               std::to_string(inexact) + " audio value(s) had no exact 16-bit representation (data not loaded "
               "from PCM, e.g. the engine's default sample) and were rounded to the nearest step", "export");

  EngineJson root;
  root["synth_version"] = "1.0.6";  // ProjectInfo::versionString of the engine's format
  root["preset_name"] = metadataString(d.metadata, "preset_name", "");
  root["author"] = metadataString(d.metadata, "author", "");
  root["comments"] = metadataString(d.metadata, "comments", "");
  root["preset_style"] = metadataString(d.metadata, "preset_style", "");
  for (int i = 0; i < vital::kNumMacros; ++i) {
    const std::string key = "macro" + std::to_string(i + 1);
    root[key] = metadataString(d.metadata, key, "MACRO " + std::to_string(i + 1));
  }
  root["settings"] = settings;
  return fromEngineJson(root);
}

std::string exportPreset(BuiltEngine& engine, const PresetDocument& source, ImportReport& report) {
  try {
    FpGuard fp;
    const auto& doc = DocumentAccess::get(source);
    json::Value state = engineStateDocument(engine, &doc.original, report);
    json::Value merged = mergeIntoOriginal(doc.original, state, report);
    return json::writeCanonical(merged);
  } catch (const std::exception& e) {
    report.add(Severity::Error, "export.failed", "", e.what(), "export");
  } catch (...) {
    report.add(Severity::Error, "export.failed", "", "unknown exception", "export");
  }
  return std::string();
}
}  // namespace vcompat
