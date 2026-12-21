// SPDX-License-Identifier: AGPL-3.0-only
//
// Round-trip export, safe half (P6): writes the engine's state document into the source
// document as read, keeping keys the engine does not know. No engine code, no fast-math.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "json_value.h"
#include "vcompat/import_report.h"

namespace vcompat {

  // `state` is upstream's save format for the built engine (engineStateDocument). Rules:
  //  * Every value the engine wrote replaces the original's value at that path.
  //  * Objects: an original key the engine did not write is kept verbatim (reported as
  //    Info export.kept_unknown_key), unless the engine knows the key and omitted it on
  //    purpose: "line_mapping" of a modulation slot (upstream writes it only when the
  //    mapping is not linear) and "samples_stereo" of the sample (written only for a
  //    stereo sample). Those are dropped (Info export.dropped_omitted_key).
  //  * Arrays are merged element by element (upstream loads modulations, wavetables,
  //    groups, components, keyframes and LFOs by index). Original elements beyond the
  //    engine's count are dropped (Info export.dropped_entries).
  //  * Original synth_version other than "1.0.6" is relabelled (Info for older versions,
  //    which the engine upgraded; Warning for newer ones, whose extra keys are kept but
  //    were not used by this engine).
  json::Value mergeIntoOriginal(const json::Value& original, const json::Value& state, ImportReport& report);

  // Exact inverse of upstream's PCM decoder (utils::pcmToFloatData: value = pcm * (1/32767)).
  // Upstream's encoder (floatToPcmData) truncates toward zero and clamps to +-32767, so a
  // save/load cycle can change a sample by one step and turns -32768 into -32767 (F25).
  // Here each float becomes the int16 that decodes back to exactly that float; values
  // with no such int16 (data that never came from PCM, such as the engine's default
  // noise sample) are rounded to the nearest step and counted in `inexact`.
  void pcm16FromFloats(const float* data, size_t count, std::vector<std::int16_t>& out, size_t& inexact);

  // The engine-side half (src/core/engine/preset_writer.cpp, GPL-3.0-or-later). With a
  // source document, a modulation slot whose source entry has a "line_mapping" keeps it
  // (written from the engine's state) even when the mapping is linear, where upstream's
  // stateToJson would omit it and lose its name.
  class BuiltEngine;
  json::Value engineStateDocument(BuiltEngine& engine, const json::Value* source, ImportReport& report);

} // namespace vcompat
